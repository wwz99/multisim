// SPDX-License-Identifier: Apache-2.0
#ifndef OHOS_TELEPHONY_SIM_ACCOUNT_PLATFORM_ADAPTER_H
#define OHOS_TELEPHONY_SIM_ACCOUNT_PLATFORM_ADAPTER_H

#include <memory>
#include <utility>
#include "infrastructure/assembly/exports/sim_service_module.h"
#include "infrastructure/assembly/sim_core_module_ports.h"

namespace OHOS::Telephony {
class MultiSimController;
class SimRdbHelper;
namespace MultiSim {
/** @brief Native objects retained or observed by one replacement Account adapter. */
struct SimNativeAccountBindings {
    std::shared_ptr<SimRdbHelper> simStore_;
    std::shared_ptr<MultiSimController> simController_;
};

/**
 * @brief Installs native Provider and read-only device facts before the SIM graph is created.
 * @param[in,out] ports Unbound Account ports. Both ports are installed together on success.
 * @param[in] bindings Existing native database helper and initialized controller.
 * @return False for missing dependencies or already-bound Account ports, without changing ports.
 * @note The graph retains the database helper. The fact reader holds a weak controller and fails after its destruction.
 */
bool BindNativeSimAccountPorts(SimCoreModulePorts &ports, SimNativeAccountBindings bindings);

/**
 * @brief Creates the replacement graph with the native Account Provider and Device fact reader installed.
 * @return The ordinary factory result, including BindHostPorts failure when native dependencies cannot be bound.
 * @note Call only for the selected replacement graph. The caller retains the original native lifecycle domain.
 */
inline SimServiceModuleCreationResult CreateNativeSimServiceModule(SimCoreModulePorts ports,
    SimServiceAssignmentPorts assignment, SimServiceStartup startup, SimNativeAccountBindings bindings)
{
    if (!BindNativeSimAccountPorts(ports, std::move(bindings))) {
        ports.simAccountStore_.reset();
    }
    return CreateSimServiceModule(std::move(ports), std::move(assignment), std::move(startup));
}
} // namespace MultiSim
} // namespace OHOS::Telephony
#endif
