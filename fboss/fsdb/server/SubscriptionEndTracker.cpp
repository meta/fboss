// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/fsdb/server/SubscriptionEndTracker.h"

#include <folly/OperationCancelled.h>
#include <folly/String.h>
#include <thrift/lib/cpp/util/EnumUtils.h>

namespace facebook::fboss::fsdb {

std::string subscriptionEndReasonToString(SubscriptionEndReason reason) {
  auto name = apache::thrift::util::enumNameSafe(reason);
  folly::toLowerAscii(name);
  return name;
}

void SubscriptionEndState::setServerClosed() {
  if (!reason) {
    reason = SubscriptionEndReason::SERVER_CLOSED;
  }
}

void SubscriptionEndState::setException(const folly::exception_wrapper& ew) {
  if (reason) {
    return;
  }
  if (const auto* fsdbEx = ew.get_exception<FsdbException>()) {
    errorCode = folly::copy(fsdbEx->errorCode().value());
    errorMessage = fsdbEx->message().value();
  } else {
    errorMessage = ew.what().toStdString();
  }
  if (errorCode == FsdbErrorCode::SUBSCRIPTION_SERVE_QUEUE_FULL) {
    reason = SubscriptionEndReason::SERVE_QUEUE_FULL;
  } else if (
      errorCode == FsdbErrorCode::ALL_PUBLISHERS_GONE ||
      errorCode == FsdbErrorCode::PUBLISHER_GR_DISCONNECT) {
    reason = SubscriptionEndReason::PUBLISHERS_GONE;
  } else if (ew.is_compatible_with<folly::OperationCancelled>()) {
    reason = SubscriptionEndReason::CLIENT_CANCELLED;
  } else {
    reason = SubscriptionEndReason::ERROR;
  }
}

} // namespace facebook::fboss::fsdb
