// Host diagnostic sink; records event names, never decides SIM business results.
#pragma once
#include "../../stubs/include/hisysevent.h"
#include <functional>
#include <tuple>
namespace Sim028Host {
// The calling thread may observe the SIM_MATCH payload during one synchronous report.
inline thread_local std::function<void(int32_t, unsigned, int, uint32_t, uint32_t, const std::string &)>
    g_simMatchObserver;
void Diagnostic(const std::string &name);
void ObserveCallingThreadDiagnostics(std::function<void(const std::string &)> observer);
}
namespace OHOS::HiviewDFX {
template<class... Types> int HiSysEvent::Write(const char *, int64_t, const std::string &,
    const std::string &name, EventType, Types... fields)
{
    // Core writes thirteen key/value pairs. Observe their values before the platform call returns.
    if constexpr (sizeof...(fields) == 26) {
        if (name == "SIM_MATCH" && Sim028Host::g_simMatchObserver) {
            const auto payload = std::tie(fields...);
            Sim028Host::g_simMatchObserver(std::get<1>(payload), std::get<5>(payload), std::get<7>(payload),
                std::get<9>(payload), std::get<11>(payload), std::string(std::get<19>(payload)) + "/" +
                std::get<21>(payload) + "/" + std::get<23>(payload) + "/" + std::get<25>(payload));
        }
    }
    Sim028Host::Diagnostic(name);
    return 0;
}
}
