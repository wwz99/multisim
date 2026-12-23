// SPDX-License-Identifier: Apache-2.0
#ifndef OHOS_TELEPHONY_SIM_ACCOUNT_PLATFORM_ADAPTER_H
#define OHOS_TELEPHONY_SIM_ACCOUNT_PLATFORM_ADAPTER_H

#include <memory>
#include <utility>
#include "infrastructure/assembly/exports/sim_service_module.h"
#include "infrastructure/assembly/sim_core_module_ports.h"

namespace OHOS::Telephony {
class SimRdbHelper;
namespace MultiSim {
/**
 * @brief Binds the native Provider and uses live platform facts unless the host supplies an explicit reader.
 * @param[in,out] ports Account ports for the selected replacement graph. Unchanged on failure.
 * @param[in] store Database helper retained until the last adapter reference is released.
 * @return False for a missing dependency or an already-bound store.
 * @note The mapping PROP describes an ongoing switch. The one-shot slot notification is separate.
 */
bool BindNativeSimAccountStore(SimCoreModulePorts &ports, std::shared_ptr<SimRdbHelper> store);

/**
 * @brief Creates the replacement graph with the host's Device facts and native Account Provider.
 * @param[in] ports Confirmed card ports and an optional per-instance Device reader.
 * @param[in] assignment Role assignment dependencies.
 * @param[in] startup Startup observations for this runtime.
 * @param[in] store Native database helper retained by the Account adapter.
 * @return Factory result with BindHostPorts failure if an Account dependency is unavailable.
 */
inline SimServiceModuleCreationResult CreateNativeSimServiceModule(SimCoreModulePorts ports,
    SimServiceAssignmentPorts assignment, SimServiceStartup startup, std::shared_ptr<SimRdbHelper> store)
{
    if (ports.simCardPorts_.empty() || !BindNativeSimAccountStore(ports, std::move(store))) {
        ports.simAccountStore_.reset();
    }
    return CreateSimServiceModule(std::move(ports), std::move(assignment), std::move(startup));
}
} // namespace MultiSim
} // namespace OHOS::Telephony
#endif
