// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <memory>
#include <string>
#include <vector>

namespace SimGuard
{
/** @brief Public card state observed by the shared test interface. */
enum class State
{
    Unknown,
    Absent,
    Locked,
    NotReady,
    Ready
};
/** @brief Card technology reported to shared business scenarios. */
enum class CardKind
{
    Unknown,
    Sim,
    Usim
};
/**
 * @brief Card lock reason exposed by the shared test interface.
 *
 * None/Pin/Puk mirror TelephonyLockReason 0..2; the Pn/Pu/Pp pairs are the
 * personalization locks 3..8 so that both backends report the same reason code (LD-03).
 */
enum class Lock
{
    None,
    Pin,
    Puk,
    PnPin,
    PnPuk,
    PuPin,
    PuPuk,
    PpPin,
    PpPuk
};
/** @brief Controlled unlock decision returned by the fake device. */
enum class Unlock
{
    Ok,
    Incorrect,
    Failure
};
/** @brief Error, decision, and remaining-attempt Oracle for an unlock request. */
struct UnlockResult
{
    int simError_;
    Unlock simResult_;
    int simRemaining_;
};
} // namespace SimGuard
