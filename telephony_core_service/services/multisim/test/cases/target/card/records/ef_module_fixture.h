/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#ifndef OHOS_TELEPHONY_MULTISIM_TEST_EF_MODULE_FIXTURE_H
#define OHOS_TELEPHONY_MULTISIM_TEST_EF_MODULE_FIXTURE_H

#include <algorithm>
#include <functional>
#include "infrastructure/assembly/sim_module.h"

namespace OHOS::Telephony::MultiSim::Test {

constexpr auto kIccidMetadata = "0000000A0000040000000000000000";
constexpr auto kFirstRawIccid = "980000000000000000F1";
constexpr auto kGid1Metadata = "000000020000040000000000000000";
constexpr auto kImsiMetadata = "000000090000040000000000000000";

/**
 * @brief Deterministic EF transport fake with route and handoff controls.
 *
 * It records card commands and may deliver an inline reply, but it neither
 * emulates RIL timing nor proves the real modem ended device work.
 */
class FakeEfIoPort final : public SimEfIoPort {
public:
    explicit FakeEfIoPort(bool withGid1 = false) : simWithGid1_(withGid1) {}

    std::vector<SimResourceKey> InitialResources() const override
    {
        std::vector<SimResourceKey> keys {{"primary-shared"}, {"other-card-ef"}};
        if (simWithGid1_) { keys.push_back({"same-card-gid1"}); }
        return keys;
    }

    std::optional<SimEfIoRoute> ResolveEfRoute(const SimSessionRef &session, SimEfField field) override
    {
        if (field == SimEfField::Gid1) {
            if (!simWithGid1_) { return std::nullopt; }
            const char *path = session.simApplication_.simApplicationKey_ == "SIM" ? "3F007F20" : "3F007FFF";
            return SimEfIoRoute {{{"same-card-gid1"}}, path, simRouteRevision_};
        }
        const char *domain = session.simApplication_.simSlot_ == SimSlotId {0} ? "other-card-ef" : "primary-shared";
        if (field == SimEfField::Adn) { return SimEfIoRoute {{{domain}}, "3F007F10", simRouteRevision_}; }
        if (field == SimEfField::Imsi) {
            const char *path = session.simApplication_.simApplicationKey_ == "SIM" ? "3F007F20" : "3F007FFF";
            return SimEfIoRoute {{{domain}}, path, simRouteRevision_};
        }
        if (field == SimEfField::Iccid) { return SimEfIoRoute {{{domain}}, "3F00", simRouteRevision_}; }
        return std::nullopt;
    }

    bool SubmitEfIo(const SimCardCommandTicket &ticket, const SimEfIoRoute &route, const SimEfIoCommand &command) override
    {
        const auto current = ResolveEfRoute(ticket.simSession_, static_cast<SimEfField>(command.simFileId_));
        if (!current || current->simRevision_ != route.simRevision_ || current->simPath_ != route.simPath_ ||
            command.simPath_ != route.simPath_ ||
            !std::equal(current->simResources_.begin(), current->simResources_.end(), route.simResources_.begin(),
                route.simResources_.end(), [](const auto &left, const auto &right) {
                    return left.simVerifiedPhysicalDomain_ == right.simVerifiedPhysicalDomain_;
                })) {
            return false;
        }
        simCommands_.emplace_back(ticket, command);
        if (simReplyInline_) {
            auto reply = Reply(simCommands_.size() - 1,
                command.simCode_ == SimEfIoCommand::Code::GetResponse ? kIccidMetadata : kFirstRawIccid);
            simReplyInline_(reply);
        }
        return simHandoffAccepted_;
    }

    bool simHandoffAccepted_ {true};
    uint64_t simRouteRevision_ {1};
    SimCardCommandEvidence Reply(size_t index, const std::string &hex) const
    {
        return {simCommands_.at(index).first, SimEffectKnowledge::ConfirmedApplied, true, true, true, false, hex};
    }

    std::vector<std::pair<SimCardCommandTicket, SimEfIoCommand>> simCommands_;
    std::function<void(const SimCardCommandEvidence &)> simReplyInline_;
private:
    bool simWithGid1_;
};

/**
 * @brief Lightweight handle for the module used by records tests.
 *
 * Discovery calls are observed through the original module store; the fixture
 * transfers module ownership to the caller, which must drain before destruction.
 */
struct EfModuleTestFixture {
    SimCoreModuleHandle simModule_;
    // ICCID can reach discovery; independent Records fields cannot.
    std::function<std::pair<unsigned, unsigned>()> simDiscoveryCalls_;
};

EfModuleTestFixture MakeEfModule(const std::shared_ptr<SimEfIoPort> &device);
} // namespace OHOS::Telephony::MultiSim::Test
#endif
