// Copyright (c) Meta Platforms, Inc. and affiliates.

#include "fboss/agent/hw/sai/store/SaiStore.h"
#include "fboss/agent/hw/sai/switch/SaiSwitchManager.h"
#include "fboss/agent/hw/sai/switch/SaiTamManager.h"
#include "fboss/agent/hw/sai/switch/tests/ManagerTestBase.h"

using namespace facebook::fboss;

#if SAI_API_VERSION >= SAI_VERSION(1, 18, 1) && !defined(CHENAB_SAI_SDK)
class CsigConfigTest : public ManagerTestBase {
 public:
  void SetUp() override {
    setupStage = SetupStage::BLANK;
    ManagerTestBase::SetUp();
    // FakeManager starts at zero; SAI reserves that object ID for null.
    auto fs = FakeSai::getInstance();
    const auto nullTam = fs->tamManager.create(
        std::vector<sai_object_id_t>{}, std::vector<sai_int32_t>{});
    fs->tamManager.remove(nullTam);
    const auto nullInt = fs->tamIntManager.create();
    fs->tamIntManager.remove(nullInt);
  }

  cfg::CsigConfig config(
      cfg::CsigTagFormat format,
      cfg::CsigSignal signal = cfg::CsigSignal::AVAILABLE_BANDWIDTH) {
    cfg::CsigConfig result;
    result.tagAction() = cfg::CsigTagAction::UPDATE;
    cfg::CsigProfile profile;
    profile.tag()->format() = format;
    profile.tag()->etherType() =
        format == cfg::CsigTagFormat::COMPACT ? 0x9900 : 0x9901;
    profile.measurement()->signal() = signal;
    if (signal == cfg::CsigSignal::AVAILABLE_BANDWIDTH ||
        signal == cfg::CsigSignal::AVAILABLE_BANDWIDTH_CAPACITY_PERCENTAGE) {
      profile.measurement()->bandwidthMeasurement().ensure();
    }
    if (format == cfg::CsigTagFormat::COMPACT) {
      cfg::CsigBand band;
      band.id() = 0;
      band.range()->min() = 0;
      band.range()->max() = 1000;
      profile.measurement()->quantization()->set_bands(
          std::vector<cfg::CsigBand>{band});
    } else {
      cfg::CsigUniformQuantization uniform;
      uniform.bandCount() = 1048576;
      uniform.base() = 0;
      uniform.step() = 1024;
      profile.measurement()->quantization()->set_uniform(uniform);
    }
    result.profiles()->push_back(profile);
    return result;
  }

  std::vector<sai_object_id_t> bindings() {
    return saiApiTable->switchApi().getAttribute(
        saiManagerTable->switchManager().getSwitchSaiId(),
        SaiSwitchTraits::Attributes::TamObject{});
  }
};

TEST_F(CsigConfigTest, CompactProfile) {
  auto csigConfig = config(cfg::CsigTagFormat::COMPACT);
  auto& profile = csigConfig.profiles()->front();
  profile.measurement()->bandwidthMeasurement()->intervalUsec() = 256;
  std::vector<cfg::CsigBand> bands(2);
  bands[0].id() = 7;
  bands[0].range()->min() = 0;
  bands[0].range()->max() = 1LL << 32;
  bands[1].id() = 3;
  bands[1].range()->min() = (1LL << 32) + 1;
  bands[1].range()->max() = 1LL << 40;
  profile.measurement()->quantization()->set_bands(bands);
  saiManagerTable->tamManager().programCsig(csigConfig);
  const auto* handle = saiManagerTable->tamManager().getCsigHandle();
  ASSERT_NE(handle, nullptr);
  ASSERT_EQ(handle->profiles.size(), 1);
  ASSERT_NE(handle->tam, nullptr);
  const auto id = handle->profiles[0]->adapterKey();
  using A = SaiTamIntTraits::Attributes;
  EXPECT_EQ(
      saiApiTable->tamApi().getAttribute(id, A::Type{}),
      SAI_TAM_INT_TYPE_CSIG_COMPACT);
  EXPECT_EQ(
      saiApiTable->tamApi().getAttribute(id, A::CsigSignalType{}),
      SAI_CSIG_SIGNAL_TYPE_ABW);
  EXPECT_EQ(saiApiTable->tamApi().getAttribute(id, A::BwTimeInterval{}), 256);
  EXPECT_EQ(
      saiApiTable->tamApi().getAttribute(id, A::QuantBandId{}),
      (std::vector<sai_uint16_t>{7, 3}));
  EXPECT_EQ(
      saiApiTable->tamApi().getAttribute(id, A::QuantBandUint64RangeList{}),
      (std::vector<sai_u64_range_t>{
          {0, 1ULL << 32}, {(1ULL << 32) + 1, 1ULL << 40}}));
  EXPECT_EQ(
      bindings(), (std::vector<sai_object_id_t>{handle->tam->adapterKey()}));
  EXPECT_EQ(
      saiApiTable->tamApi().getAttribute(
          handle->tam->adapterKey(), SaiTamTraits::Attributes::IntObjectList{}),
      (std::vector<sai_object_id_t>{id}));
}

TEST_F(CsigConfigTest, WideProfileChangesAndPassthrough) {
  auto csigConfig =
      config(cfg::CsigTagFormat::WIDE, cfg::CsigSignal::DELAY_NSEC);
  csigConfig.profiles()->front().tag()->markTrimmedPackets() = true;
  auto& manager = saiManagerTable->tamManager();
  manager.programCsig(csigConfig);
  const auto id = manager.getCsigHandle()->profiles[0]->adapterKey();
  using A = SaiTamIntTraits::Attributes;
  EXPECT_EQ(
      saiApiTable->tamApi().getAttribute(id, A::Type{}),
      SAI_TAM_INT_TYPE_CSIG_WIDE);
  EXPECT_EQ(
      saiApiTable->tamApi().getAttribute(id, A::CsigSignalType{}),
      SAI_CSIG_SIGNAL_TYPE_DELAY);
  EXPECT_EQ(saiApiTable->tamApi().getAttribute(id, A::QuantBands{}), 1048576);
  EXPECT_EQ(saiApiTable->tamApi().getAttribute(id, A::WideQuantBaseValue{}), 0);
  EXPECT_EQ(
      saiApiTable->tamApi().getAttribute(id, A::WideQuantStepValue{}), 1024);
  EXPECT_TRUE(saiApiTable->tamApi().getAttribute(id, A::CsigDBit{}));
  auto uniform = csigConfig.profiles()
                     ->front()
                     .measurement()
                     ->quantization()
                     ->uniform()
                     .value();
  uniform.step() = 2048;
  csigConfig.profiles()->front().measurement()->quantization()->set_uniform(
      uniform);
  manager.programCsig(csigConfig);
  EXPECT_EQ(manager.getCsigHandle()->profiles[0]->adapterKey(), id);
  EXPECT_EQ(
      saiApiTable->tamApi().getAttribute(id, A::WideQuantStepValue{}), 2048);
  csigConfig.tagAction() = cfg::CsigTagAction::PASSTHROUGH;
  manager.programCsig(csigConfig);
  ASSERT_NE(manager.getCsigHandle()->tam, nullptr);
  EXPECT_EQ(
      bindings(),
      (std::vector<sai_object_id_t>{
          manager.getCsigHandle()->tam->adapterKey()}));
  EXPECT_FALSE(
      std::get<std::optional<A::CsigSignalType>>(
          manager.getCsigHandle()->profiles[0]->attributes()));
  EXPECT_FALSE(
      std::get<std::optional<A::QuantBands>>(
          manager.getCsigHandle()->profiles[0]->attributes()));
  manager.programCsig(std::nullopt);
  EXPECT_EQ(manager.getCsigHandle(), nullptr);
  EXPECT_TRUE(FakeSai::getInstance()->tamIntManager.map().empty());
  EXPECT_TRUE(FakeSai::getInstance()->tamManager.map().empty());
}

TEST_F(CsigConfigTest, PassthroughProfileSurvivesWarmBoot) {
  using A = SaiTamIntTraits::Attributes;
  auto csigConfig = config(cfg::CsigTagFormat::COMPACT);
  csigConfig.tagAction() = cfg::CsigTagAction::PASSTHROUGH;
  auto& manager = saiManagerTable->tamManager();
  manager.programCsig(csigConfig);
  const auto id = manager.getCsigHandle()->profiles[0]->adapterKey();
  const auto tamId = manager.getCsigHandle()->tam->adapterKey();
  const auto hostKeys = saiStore->adapterKeys2AdapterHostKeysFollyDynamic();
  saiStore->exitForWarmBoot();
  manager.gracefulExit();
  saiStore->reload(nullptr, &hostKeys);
  manager.programCsig(csigConfig);
  EXPECT_EQ(manager.getCsigHandle()->profiles[0]->adapterKey(), id);
  EXPECT_EQ(manager.getCsigHandle()->tam->adapterKey(), tamId);
  EXPECT_FALSE(
      std::get<std::optional<A::CsigSignalType>>(
          manager.getCsigHandle()->profiles[0]->attributes()));
}

#endif
