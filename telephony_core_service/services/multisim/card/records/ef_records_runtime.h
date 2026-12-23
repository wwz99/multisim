/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#ifndef OHOS_TELEPHONY_MULTISIM_EF_RECORDS_RUNTIME_H
#define OHOS_TELEPHONY_MULTISIM_EF_RECORDS_RUNTIME_H

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <variant>
#include <vector>
#include "card/records/iccid_records_runtime.h"
#include "card/records/load_session.h"
#include "card/runtime/card_command_transport.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Card elementary-file fields currently supported by the records runtime.
 *
 * Values are protocol file IDs. ADN is indexed by its one-based record number.
 */
enum class SimEfField : uint16_t { Iccid = 0x2fe2, Gid1 = 0x6f3e, Imsi = 0x6f07, Adn = 0x6f3a };

/** @brief Accepted SIM phonebook name, base number, and extension record reference. */
struct SimAdnRecord {
    std::string simName_;
    std::string simNumber_;
    uint8_t simExtensionRecord_;
};

/**
 * @brief Device resource and card route snapshot for one EF load.
 *
 * The route revision is part of the original route snapshot; a load must not be
 * rebound to a different route when late evidence arrives.
 */
struct SimEfIoRoute {
    std::vector<SimResourceKey> simResources_;
    std::string simPath_;
    uint64_t simRevision_;
};
/** @brief Platform command selecting an EF metadata, binary, or absolute record read. */
struct SimEfIoCommand {
    /** Protocol phase required before payload decoding can proceed. */
    enum class Code { GetResponse, ReadBinary, ReadRecord };
    Code simCode_;
    uint16_t simFileId_;
    std::string simPath_;
    uint16_t simRequestedBytes_;
    uint8_t simRecordNumber_ {0};
};
/**
 * @brief Platform bridge for resolving and submitting EF I/O.
 */
class SimEfIoPort {
public:
    /** @brief Allows polymorphic platform bridges to be destroyed through this interface. */
    virtual ~SimEfIoPort() = default;
    /**
     * @brief Returns resources needed before an EF route is known.
     * @return Initial resource keys required by this platform bridge.
     */
    virtual std::vector<SimResourceKey> InitialResources() const = 0;
    /**
     * @brief Resolves a route for the exact session and requested field.
     * @param[in] session Original card session.
     * @param[in] field Requested EF identity.
     * @return The resolved route, or no value when unavailable.
     */
    virtual std::optional<SimEfIoRoute> ResolveEfRoute(const SimSessionRef &session, SimEfField field) = 0;
    /**
     * @brief Submits an EF command through the resolved route.
     * @param[in] ticket Original command correlation.
     * @param[in] route Exact resolved resources/path/revision.
     * @param[in] command Protocol phase and request length.
     * @note The bridge compares the original application and route at its
     *       irreversible transport-admission point.
     * @return `false` only when it proves the original command was not sent.
     */
    virtual bool SubmitEfIo(const SimCardCommandTicket &ticket, const SimEfIoRoute &route,
        const SimEfIoCommand &command) = 0;
};

/**
 * @brief Loads and caches ICCID, GID1, IMSI, and ADN records for a current card session.
 *
 * Each application/field scope owns its generation and accepted cache value.
 * Two-stage EF I/O is correlated by the transport step and load token so old
 * GET_RESPONSE or READ_BINARY results cannot populate a refreshed scope.
 */
class SimEfRecordsRuntime final {
public:
    /**
     * @brief Borrows the card-session, command, and EF platform authorities.
     * @param[in] card Current-session authority.
     * @param[in] transport Card command and resource owner.
     * @param[in] io Installed EF route/I/O bridge.
     */
    SimEfRecordsRuntime(SimCardObservationRuntime &card, SimCardCommandTransport &transport, SimEfIoPort &io);
    /**
     * @brief Starts an EF load and returns its local request identity.
     * @param[in] session Exact current card session.
     * @param[in] field Supported EF identity to load.
     * @param[in] recordNumber One-based ADN index, or zero for a transparent file.
     * @return The registered local request, or no value for rejection.
     * @warning Async callbacks borrow `this`; the enclosing owner must drain work before destruction.
     */
    std::optional<SimRequestId> Load(const SimSessionRef &session, SimEfField field, uint8_t recordNumber = 0);
    /**
     * @brief Invalidates one field and revokes any pending ICCID identity observation.
     * @param[in] session Exact current card session.
     * @param[in] field Field scope to refresh.
     * @param[in] recordNumber One-based ADN index, or zero for a transparent file.
     * @return Whether the scoped refresh commit succeeded.
     */
    bool Refresh(const SimSessionRef &session, SimEfField field, uint8_t recordNumber = 0);
    /**
     * @brief Reads accepted ICCID records for the exact current session.
     * @param[in] session Exact session whose cache is requested.
     * @return Accepted records, or no value for stale/missing identity.
     */
    std::optional<SimIccidRecords> ReadIccid(const SimSessionRef &session);
    /**
     * @brief Reads accepted GID1 text for the exact current session.
     * @param[in] session Exact session whose cache is requested.
     * @return Accepted hexadecimal GID1 text, or no value.
     */
    std::optional<std::string> ReadGid1(const SimSessionRef &session);
    /**
     * @brief Reads the accepted decoded IMSI for the exact current session.
     * @param[in] session Exact session whose cache is requested.
     * @return Accepted decimal IMSI, or no value.
     */
    std::optional<std::string> ReadImsi(const SimSessionRef &session);
    /**
     * @brief Extracts the three-digit MCC prefix from an accepted IMSI.
     * @param[in] session Exact session whose IMSI is requested.
     * @return MCC digits, or no value when IMSI is unavailable or too short.
     */
    std::optional<std::string> ReadImsiMcc(const SimSessionRef &session);
    /**
     * @brief Extracts the compatibility two-digit MNC prefix from an accepted IMSI.
     * @param[in] session Exact session whose IMSI is requested.
     * @return Two-digit compatibility MNC, or no value when IMSI is too short.
     */
    std::optional<std::string> ReadImsiMnc(const SimSessionRef &session);
    /** @brief Reads the accepted ADN record for this application and one-based record number. */
    std::optional<SimAdnRecord> ReadAdn(const SimSessionRef &session, uint8_t recordNumber);
private:
    /** Accepted cache alternatives indexed by field. */
    using Record = std::variant<SimIccidRecords, std::string, SimAdnRecord>;
    /** Mutable state for one application/field generation. */
    struct Scope {
        SimSessionRef simSession_;
        /** Monotonic records generation invalidating prior async tokens. */
        uint64_t simGeneration_ {0};
        /** Eligibility state for the original load member set. */
        std::optional<SimLoadSession> simLoading_ {};
        /** Exact token currently owning this field's transport phase. */
        std::optional<SimLoadToken> simInFlight_ {};
        /** Last decoded record accepted for this generation. */
        std::optional<Record> simAccepted_ {};
        /** Pending discovery sequence associated with accepted ICCID. */
        std::optional<uint64_t> simIdentityObservation_ {};
    };
    /** Keyed by card application, EF field, and the record number within that EF. */
    using Key = std::tuple<SimSlotId, std::string, SimEfField, uint8_t>;
    /** @brief Builds the stable scope key for a session and field. */
    static Key ApplicationKey(const SimSessionRef &session, SimEfField field, uint8_t recordNumber);
    /** @brief Checks the token against the scope's current session, member, and generation. */
    bool IsCurrentLoad(const Scope &scope, const SimLoadToken &token) const;
    /** What stays the same for both commands of one EF read. */
    struct EfRead {
        SimLoadToken simToken_;
        SimEfField simField_;
        SimCardCommandKind simKind_;
        SimEfIoRoute simRoute_;
        uint8_t simRecordNumber_;
    };
    /** @brief Submits one GET_RESPONSE or READ_BINARY phase and retains phase continuity. */
    void Submit(const SimStepRef &step, const EfRead &read, SimEfIoCommand::Code code, uint16_t requestedBytes);
    /**
     * @brief Handles the result of one phase: sends READ_BINARY after GET_RESPONSE, or accepts the data.
     * @return True when READ_BINARY continues the request; otherwise the caller closes it.
     */
    bool ContinueRead(const SimStepRef &step, const EfRead &read, const SimEfIoCommand &command,
        const SimCardCommandEvidence &evidence, const SimCardCommandDelivery &delivery);
    /** @brief Decodes and conditionally accepts the terminal raw read for its original token. */
    void AcceptRead(const EfRead &read, const std::optional<std::string> &raw);
    /** @brief Reads one accepted record alternative under the current-application commit domain. */
    std::optional<Record> Read(const SimSessionRef &session, SimEfField field, uint8_t recordNumber = 0);
    std::optional<std::string> ReadText(const SimSessionRef &session, SimEfField field);

    SimCardObservationRuntime &simCardObservationRuntime_;
    SimCardCommandTransport &simCommandTransport_;
    SimEfIoPort &simCardIoPort_;
    /**
     * Scope generation and accepted fields are changed only in callbacks that SimCardObservationRuntime runs under its
     * state mutex, after it has checked that the session is still current.
     */
    std::map<Key, Scope> simScopes_;
};
} // namespace OHOS::Telephony::MultiSim
#endif
