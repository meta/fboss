// Copyright 2004-present Facebook. All Rights Reserved.

#include "fboss/fsdb/client/FsdbStreamClient.h"
#include "common/time/Time.h"
#include "fboss/lib/thrift_service_client/ConnectionOptions.h"
#include "fboss/lib/thrift_service_client/ThriftServiceClient.h"

#include <folly/logging/xlog.h>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string_view>

DEFINE_int32(
    fsdb_reconnect_ms,
    1000,
    "reconnect to fsdb timer in milliseconds"); // TODO: clean up after
                                                // migrating to exponential
                                                // backoff
DEFINE_int32(
    fsdb_initial_backoff_reconnect_ms,
    1000,
    "reconnect to fsdb timer in milliseconds");
DEFINE_int32(
    fsdb_max_backoff_reconnect_ms,
    1000,
    "reconnect to fsdb timer in milliseconds");
DEFINE_int32(
    fsdb_state_chunk_timeout,
    0, // disabled by default for now
    "Chunk timeout in seconds for FSDB State streams");
DEFINE_int32(
    fsdb_stat_chunk_timeout,
    0, // disabled by default for now
    "Chunk timeout in seconds for FSDB Stat streams");

namespace facebook::fboss::fsdb {
namespace {
constexpr auto kConnectErrorLogInterval = std::chrono::seconds(60);

std::string_view streamPhase(bool streamEstablished) {
  return streamEstablished ? "established" : "connect";
}
} // namespace

FsdbStreamClient::FsdbStreamClient(
    const std::string& clientId,
    folly::EventBase* streamEvb,
    folly::EventBase* connRetryEvb,
    const std::string& counterPrefix,
    bool isStats,
    StreamStateChangeCb stateChangeCb,
    int fsdbInitialBackoffReconnectMs,
    int fsdbMaxBackoffReconnectMs)
    : ReconnectingThriftClient(
          clientId,
          streamEvb,
          connRetryEvb,
          counterPrefix,
          "fsdb_streams",
          std::move(stateChangeCb),
          fsdbInitialBackoffReconnectMs,
          fsdbMaxBackoffReconnectMs),
      streamEvb_(streamEvb),
      isStats_(isStats) {
  if (isStats && FLAGS_fsdb_stat_chunk_timeout) {
    rpcOptions_.setChunkTimeout(
        std::chrono::seconds(FLAGS_fsdb_stat_chunk_timeout));
  } else if (!isStats && FLAGS_fsdb_state_chunk_timeout) {
    rpcOptions_.setChunkTimeout(
        std::chrono::seconds(FLAGS_fsdb_state_chunk_timeout));
  }
  scheduleTimeout();
}

FsdbStreamClient::~FsdbStreamClient() {
  STREAM_XLOG(DBG2) << "Destroying FsdbStreamClient";
  CHECK(isCancelled());
}

void FsdbStreamClient::connectToServer(
    const utils::ConnectionOptions& options) {
  CHECK(getState() == State::DISCONNECTED);
  streamEvb_->runImmediatelyOrRunInEventBaseThreadAndWait([this, &options]() {
    try {
      createClient(options);
      setState(State::CONNECTING);
    } catch (const std::exception& ex) {
      STREAM_XLOG(ERR) << "Connect to server failed with ex: " << ex.what();
      setState(State::DISCONNECTED);
    }
  });
}

#if FOLLY_HAS_COROUTINES
folly::coro::Task<void> FsdbStreamClient::serviceLoopWrapper() {
  STREAM_XLOG(INFO) << "Service loop started";
  serviceLoopRunning_.store(true);
  SCOPE_EXIT {
    STREAM_XLOG(INFO) << "Service loop done";
    serviceLoopRunning_.store(false);
  };
  const auto generation = serviceLoopGeneration_;
  bool streamEstablished = false;
  try {
    auto stream = co_await setupStream();
    setState(State::CONNECTED);
    streamEstablished = true;
    consecutiveConnectErrors_ = 0;
    co_await serveStream(std::move(stream));
  } catch (const folly::OperationCancelled&) {
    STREAM_XLOG(DBG2) << "Service loop cancelled";
  } catch (const apache::thrift::SinkThrew& ex) {
    if (ex.getMessage().find("FsdbClientGRDisconnectException") !=
        std::string::npos) {
      STREAM_XLOG(INFO)
          << "Service loop exited with FsdbClientGRDisconnectException";
    } else {
      STREAM_XLOG(ERR) << "Disconnected: reason=DISCONNECTED, phase="
                       << streamPhase(streamEstablished)
                       << ", SinkThrew: " << ex.getMessage();
      setStateDisconnectedWithReason(FsdbErrorCode::DISCONNECTED);
    }
  } catch (const FsdbException& ef) {
    STREAM_XLOG(ERR) << "Disconnected: reason="
                     << apache::thrift::util::enumNameSafe(
                            folly::copy(ef.errorCode().value()))
                     << ", phase=" << streamPhase(streamEstablished)
                     << ", FsdbException: " << ef.message().value();
    setStateDisconnectedWithReason(ef.errorCode().value());
  } catch (const apache::thrift::transport::TTransportException& et) {
    onTransportError(
        et, streamEstablished, generation != serviceLoopGeneration_);
  } catch (const std::exception& ex) {
    STREAM_XLOG(ERR) << "Disconnected: reason=DISCONNECTED, phase="
                     << streamPhase(streamEstablished)
                     << ", error: " << folly::exceptionStr(ex);
    setStateDisconnectedWithReason(FsdbErrorCode::DISCONNECTED);
  }
  notifyGracefulServiceLoopCompletion();
  co_return;
}
#endif

void FsdbStreamClient::onTransportError(
    const apache::thrift::transport::TTransportException& ex,
    bool streamEstablished,
    bool staleLoop) {
  auto reason = ex.getType() ==
          apache::thrift::transport::TTransportException::
              TTransportExceptionType::TIMED_OUT
      ? FsdbErrorCode::CLIENT_CHUNK_TIMEOUT
      : FsdbErrorCode::CLIENT_TRANSPORT_EXCEPTION;
  auto reasonStr = apache::thrift::util::enumNameSafe(reason);
  if (staleLoop) {
    // reconnect() already set the state and reason; a replacement loop may be
    // running.
    STREAM_XLOG(DBG2) << "Service loop replaced by reconnect exited, phase="
                      << streamPhase(streamEstablished)
                      << ", TTransportException: " << ex.what();
    return;
  }
  if (streamEstablished) {
    if (reason == FsdbErrorCode::CLIENT_TRANSPORT_EXCEPTION) {
      disconnectReasonStreamTransportError_.add(1);
    }
    STREAM_XLOG(WARNING) << "Disconnected: reason=" << reasonStr
                         << ", phase=" << streamPhase(streamEstablished)
                         << ", TTransportException: " << ex.what();
  } else {
    disconnectReasonConnectError_.add(1);
    // Retries run on every backoff tick while the server is unreachable.
    auto now = std::chrono::steady_clock::now();
    if (consecutiveConnectErrors_++ == 0 ||
        now - lastConnectErrorLogTime_ >= kConnectErrorLogInterval) {
      lastConnectErrorLogTime_ = now;
      STREAM_XLOG(WARNING) << "Disconnected: reason=" << reasonStr
                           << ", phase=" << streamPhase(streamEstablished)
                           << ", consecutiveConnectErrors="
                           << consecutiveConnectErrors_
                           << ", TTransportException: " << ex.what();
    }
  }
  setStateDisconnectedWithReason(reason);
}

void FsdbStreamClient::reconnect(bool noGR) {
  STREAM_XLOG(INFO) << "Forced reconnect requested (noGR="
                    << (noGR ? "true" : "false") << ")";
  streamEvb_->runInEventBaseThread([this]() {
    if (getState() == State::CANCELLED) {
      return;
    }
    if (getState() != State::CONNECTED && getState() != State::CONNECTING) {
      return;
    }
    ++serviceLoopGeneration_;
    setStateDisconnectedWithReason(FsdbErrorCode::USER_REQUESTED_RECONNECT);
    resetClient();
    // Trigger an immediate reconnect attempt instead of waiting for the
    // next backoff tick.
    connRetryEvb_->runInEventBaseThread([this]() {
      if (getState() == State::CANCELLED) {
        return;
      }
      timer_->cancelTimeout();
      backoff_.reportSuccess();
      timer_->scheduleTimeout(backoff_.getCurTimeout());
    });
  });
}

void FsdbStreamClient::resetClient() {
  CHECK(streamEvb_->getEventBase()->isInEventBaseThread());
  client_.reset();
}

void FsdbStreamClient::createClient(const utils::ConnectionOptions& options) {
  CHECK(streamEvb_->getEventBase()->isInEventBaseThread());
  resetClient();

  client_ = createFsdbClient(options, streamEvb_);
}

} // namespace facebook::fboss::fsdb
