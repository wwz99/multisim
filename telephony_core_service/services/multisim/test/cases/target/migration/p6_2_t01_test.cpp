/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
// P6.2-T01 conditional-source and library-export characterization. The two
// export-view headers must expose the real assembly types without duplicating
// them; SimLegacyStartup carries the eSIM feature toggle and original slot count
// that Legacy gates at compile time with CORE_SERVICE_SUPPORT_ESIM / slot-count
// macros.

#include <gtest/gtest.h>

#include "infrastructure/assembly/exports/sim_host_ports.h"
#include "infrastructure/assembly/exports/sim_module_factory.h"

namespace OHOS::Telephony::MultiSim::Test {
namespace {
/** @brief Minimal publication sink proving the export view exposes the abstract port. */
class RecordingServicePublicationPort final : public SimServicePublicationPort {
public:
    void PublishInitializedEuicc(const std::shared_ptr<OHOS::Telephony::IEsimManager> &) override { ++simEuicc_; }
    void PublishInitializedSim(const std::shared_ptr<OHOS::Telephony::ISimManager> &) override { ++simSim_; }

    unsigned simEuicc_ {0};
    unsigned simSim_ {0};
};
} // namespace

// SIM_TEST_FLOW_BEGIN
// id: MigrationP62T01.PreservesCharacterizedBehavior
// business: 条件源和库导出 / Preserves Characterized Behavior
// preconditions: 一个记录型发布端口；两个先后构造的 SimLegacyStartup（eSIM 开/关）
// level: component_integration
// entry_type: direct_component
// production_entry: SimLegacyStartup
// production_source: infrastructure/assembly/sim_module_factory.h
// call_chain: 导出头 infrastructure/assembly/exports/sim_module_factory.h → SimLegacyStartup ⇢ 后续输入/回执：SimServicePublicationPort
// test_doubles: RecordingServicePublicationPort → SimServicePublicationPort
// assertions: EXPECT_EQ(euiccEnabled.simOriginalSlotCount_,3) | EXPECT_TRUE(euiccEnabled.simEuiccFeatureEnabled_) | EXPECT_FALSE(euiccDisabled.simEuiccFeatureEnabled_)
// breakpoints: infrastructure/assembly/sim_module_factory.h#SimLegacyStartup
// coverage_boundary: 真实原生工具链/CFI/SO 链接、批准 G2b SO、产品门禁均 NOT_RUN
// binary_target: sim_test_target_host
// SIM_TEST_FLOW_END
TEST(MigrationP62T01, PreservesCharacterizedBehavior)
{
    // eSIM feature enabled and disabled are both expressible without recompiling.
    const SimLegacyStartup euiccEnabled {3, true};
    EXPECT_EQ(euiccEnabled.simOriginalSlotCount_, 3);
    EXPECT_TRUE(euiccEnabled.simEuiccFeatureEnabled_);

    const SimLegacyStartup euiccDisabled {2, false};
    EXPECT_EQ(euiccDisabled.simOriginalSlotCount_, 2);
    EXPECT_FALSE(euiccDisabled.simEuiccFeatureEnabled_);

    // The export view exposes the publication port and the factory entry types.
    RecordingServicePublicationPort publication;
    EXPECT_EQ(publication.simEuicc_, 0u);
    EXPECT_EQ(publication.simSim_, 0u);
    static_assert(std::is_abstract_v<SimServicePublicationPort>, "publication port stays abstract");
    static_assert(std::is_same_v<SimCoreModuleCreationResult,
        std::variant<SimCoreModuleHandle, SimModuleInitFailure>>, "factory result type exposed");
}
} // namespace OHOS::Telephony::MultiSim::Test
