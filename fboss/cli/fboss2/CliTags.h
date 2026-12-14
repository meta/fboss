// Copyright (c) Meta Platforms, Inc. and affiliates.

#pragma once

#include <array>
#include <string_view>

namespace facebook::fboss {

// Groups commands on the generated CLI reference pages. The first tag in a
// command's list is its primary tag.
enum class CliTag {
  Forwarding,
  Phy,
  Bgp,
  Platform,
  System,
  Openr,
};

constexpr std::string_view cliTagName(CliTag tag) {
  switch (tag) {
    case CliTag::Forwarding:
      return "forwarding";
    case CliTag::Phy:
      return "phy";
    case CliTag::Bgp:
      return "bgp";
    case CliTag::Platform:
      return "platform";
    case CliTag::System:
      return "system";
    case CliTag::Openr:
      return "openr";
  }
  return "";
}

// Declared on a command's Traits: `using Tags = CliTags<CliTag::Phy>;`
template <CliTag... Ts>
struct CliTags {
  static_assert(sizeof...(Ts) > 0, "CliTags needs at least one tag");
  static constexpr std::array<CliTag, sizeof...(Ts)> values{Ts...};
};

// Tag a read command's Traits with this base to defer declaring CLI tags.
struct CliTagsExempt {};

} // namespace facebook::fboss
