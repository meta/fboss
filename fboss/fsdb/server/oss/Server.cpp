#include "fboss/fsdb/server/Server.h"
#include <fb303/ThreadCachedServiceData.h>
#include <thrift/lib/cpp2/server/ThriftServer.h>

namespace facebook::fboss::fsdb {

void setVersionString() {}

void startThriftServer(
    std::shared_ptr<FsdbConfig> fsdbConfig,
    bool /*enableConfigControl*/) {
  facebook::fb303::ThreadCachedServiceData::get()->startPublishThread(
      std::chrono::milliseconds(1000));

  auto handler = createThriftHandler(fsdbConfig);
  auto server = createThriftServer(fsdbConfig, handler, handler);
  handler->setThriftServer(server);
  auto evbThread =
      std::make_shared<folly::ScopedEventBaseThread>("fsdbSigHandlerThread");
  SignalHandler signalHandler(
      evbThread->getEventBase(), [server]() { server->stop(); });
  facebook::fb303::ThreadCachedServiceData::get()->startPublishThread(
      std::chrono::milliseconds(FLAGS_stat_publish_interval_ms));
  server->serve();
}

} // namespace facebook::fboss::fsdb
