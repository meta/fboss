// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/cli/fboss2/commands/show/vrf/CmdShowVrf.h"
#include "fboss/cli/fboss2/CmdHandler.cpp"

#include <folly/String.h>
#include <algorithm>
#include "fboss/cli/fboss2/utils/CmdClientUtils.h"
#include "fboss/cli/fboss2/utils/CmdUtils.h"
#include "fboss/cli/fboss2/utils/Table.h"

namespace facebook::fboss {

using RetType = CmdShowVrfTraits::RetType;

RetType CmdShowVrf::queryClient(const HostInfo& hostInfo) {
  auto client =
      utils::createClient<apache::thrift::Client<FbossCtrl>>(hostInfo);
  std::vector<VrfInfo> vrfs;
  client->sync_getVrfs(vrfs);
  return createModel(vrfs);
}

RetType CmdShowVrf::createModel(const std::vector<VrfInfo>& vrfs) {
  RetType model;
  for (const auto& vrf : vrfs) {
    cli::VrfEntry entry;
    entry.vrfId() = *vrf.vrfId();
    if (vrf.name().has_value()) {
      entry.name() = *vrf.name();
    }
    if (vrf.vni().has_value()) {
      entry.vni() = *vrf.vni();
    }
    auto ports = *vrf.ports();
    try {
      std::sort(ports.begin(), ports.end(), utils::comparePortName);
    } catch (const std::invalid_argument&) {
      ports = *vrf.ports();
    }
    entry.ports() = std::move(ports);
    model.vrfs()->push_back(std::move(entry));
  }
  std::sort(
      model.vrfs()->begin(),
      model.vrfs()->end(),
      [](const auto& a, const auto& b) { return *a.vrfId() < *b.vrfId(); });
  return model;
}

void CmdShowVrf::printOutput(const RetType& model, std::ostream& out) {
  constexpr size_t kPortsPerLine = 8;
  utils::Table table;
  table.setHeader({"VRF", "Name", "VNI", "Ports"});
  for (const auto& vrf : *model.vrfs()) {
    const auto& ports = *vrf.ports();
    std::vector<std::string> lines;
    for (size_t i = 0; i < ports.size(); i += kPortsPerLine) {
      auto end = ports.begin() + std::min(i + kPortsPerLine, ports.size());
      lines.push_back(folly::join(" ", ports.begin() + i, end));
    }
    table.addRow({
        std::to_string(*vrf.vrfId()),
        vrf.name().value_or("--"),
        vrf.vni().has_value() ? std::to_string(*vrf.vni()) : "--",
        lines.empty() ? "--" : folly::join("\n", lines),
    });
  }
  out << table << std::endl;
}

std::string_view CmdShowVrfTraits::description() {
  return "Displays the VRFs on the switch. For each VRF it shows the VRF ID, the name, the VNI mapped to the VRF, and the ports of the interfaces in the VRF.";
}

RetType CmdShowVrf::sampleModel() {
  RetType model;

  cli::VrfEntry defaultVrf;
  defaultVrf.vrfId() = 0;
  defaultVrf.ports() = {"eth1/1/1", "eth1/2/1"};
  model.vrfs()->push_back(defaultVrf);

  cli::VrfEntry tenantVrf;
  tenantVrf.vrfId() = 100;
  tenantVrf.name() = "tenant100";
  tenantVrf.vni() = 10100;
  tenantVrf.ports() = {"eth1/3/1"};
  model.vrfs()->push_back(tenantVrf);

  return model;
}

template void CmdHandler<CmdShowVrf, CmdShowVrfTraits>::run();
template const ValidFilterMapType
CmdHandler<CmdShowVrf, CmdShowVrfTraits>::getValidFilters();

} // namespace facebook::fboss
