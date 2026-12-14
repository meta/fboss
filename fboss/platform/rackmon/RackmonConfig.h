// Copyright (c) Meta Platforms, Inc. and affiliates.
#include <string>
#include <vector>

namespace rackmonsvc {
const std::string getInterfaceConfig();
const std::string getRackmonPlsConfig();
const std::vector<std::string> getRegisterMapConfig();
} // namespace rackmonsvc
