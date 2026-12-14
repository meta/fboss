// Copyright (c) Meta Platforms, Inc. and affiliates.

#include <fb303/FollyLoggingHandler.h>
#include <folly/logging/Init.h>

#include "fboss/platform/helpers/Init.h"
#include "fboss/platform/rackmon/RackmonThriftHandler.h"

using namespace facebook;
using namespace facebook::fboss::platform;

FOLLY_INIT_LOGGING_CONFIG("fboss=DBG2; default:async=true");

DEFINE_int32(port, 5973, "Port for the thrift service");

int main(int argc, char** argv) {
  helpers::init(&argc, &argv);
  fb303::registerFollyLoggingOptionHandlers();

  auto server = std::make_shared<apache::thrift::ThriftServer>();
  auto handler = std::make_shared<rackmonsvc::ThriftHandler>();

  helpers::runThriftService(server, handler, "Rackmon", FLAGS_port);

  return 0;
}
