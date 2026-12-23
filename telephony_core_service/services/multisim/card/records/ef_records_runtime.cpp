/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#include "card/records/ef_records_runtime.h"
#include "card/records/codec/gsm_ucs_name_codec.h"
#include "card/records/codec/number_bcd_codec.h"
#include "card/runtime/card_observation_runtime.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace OHOS::Telephony::MultiSim {
namespace {
constexpr uint16_t GET_RESPONSE_BYTES = 15;
constexpr uint16_t IMSI_FILE_BYTES = 9;
constexpr int ADN_FOOTER_BYTES = 14;
constexpr int ADN_MAX_NUMBER_BYTES = 11;

struct SimFieldRegistration {
    SimEfField simField_;
    const char *simScope_;
    SimCardCommandKind simCommand_;
};

constexpr SimFieldRegistration EF_FIELDS[] {
    {SimEfField::Iccid, "ICCID", SimCardCommandKind::ReadIccid},
    {SimEfField::Gid1, "GID1", SimCardCommandKind::ReadGid1},
    {SimEfField::Imsi, "IMSI", SimCardCommandKind::ReadImsi},
    {SimEfField::Adn, "ADN", SimCardCommandKind::ReadAdn},
};

/** @brief Returns the registered scope/command metadata for a supported EF field. */
const SimFieldRegistration *FindField(SimEfField field)
{
    // Registration is the single mapping from protocol EF ID to scope and command.
    for (const auto &registered : EF_FIELDS) {
        if (registered.simField_ == field) {
            return &registered;
        }
    }
    return nullptr;
}

/** @brief Decodes one hexadecimal character, or returns -1 for invalid input. */
int DecodeNibble(char value)
{
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'A' && value <= 'F') {
        return value - 'A' + 10;
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    return -1;
}

/** @brief Decodes the fixed-size EF-IMSI representation into decimal IMSI digits. */
std::optional<std::string> DecodeImsi(const std::string &hex)
{
    // TS 31.102 section 4.2.2 and TS 24.008 section 10.5.1.4 define the
    // length prefix followed by the Mobile Identity encoding.
    if (hex.size() != IMSI_FILE_BYTES * 2) {
        return std::nullopt;
    }
    const auto at = [&](size_t nibble) { return DecodeNibble(hex[nibble]); };
    const int significant = (at(0) << 4) | at(1);
    constexpr int identityTypeMask = 0x07;
    constexpr int imsiIdentityType = 0x01;
    constexpr int oddDigitCountBit = 0x08;
    const int header = at(3);
    if (significant < 1 || significant >= IMSI_FILE_BYTES || (header & identityTypeMask) != imsiIdentityType) {
        return std::nullopt;
    }
    const bool oddDigits = (header & oddDigitCountBit) != 0;
    // Digits after the first are stored low-nibble first within each byte.
    const size_t digitCount = significant * 2 - (oddDigits ? 1 : 2);
    if (digitCount == 0 || at(2) > 9) {
        return std::nullopt;
    }
    std::string digits(1, hex[2]);
    for (size_t i = 0; i < (IMSI_FILE_BYTES - 2) * 2; ++i) {
        const size_t byte = i / 2 + 2;
        const int digit = at(byte * 2 + (i % 2 == 0 ? 1 : 0));
        if (i + 1 < digitCount) {
            if (digit > 9) {
                return std::nullopt;
            }
            digits += static_cast<char>('0' + digit);
        } else if (digit != 0x0f) {
            return std::nullopt;
        }
    }
    return digits;
}

/** @brief Validates the EF structure and bounds the selected binary or record read. */
std::optional<uint16_t> ReadSize(const std::string &hex, uint8_t recordNumber)
{
    // Uses the same transparent-EF metadata offsets as
    // IccFileController::ProcessBinarySize.
    constexpr size_t sizeHigh = 2;
    constexpr size_t sizeLow = 3;
    constexpr size_t fileType = 6;
    constexpr size_t fileStructure = 13;
    constexpr size_t recordLength = 14;
    if (hex.size() % 2 != 0 || hex.size() / 2 <= fileStructure ||
        std::any_of(hex.begin(), hex.end(), [](char digit) { return DecodeNibble(digit) < 0; })) {
        return std::nullopt;
    }
    const auto at = [&](size_t index) {
        return (DecodeNibble(hex[index * 2]) << 4) | DecodeNibble(hex[index * 2 + 1]);
    };
    const bool linear = recordNumber != 0;
    if (at(fileType) != 4 || at(fileStructure) != (linear ? 1 : 0)) {
        return std::nullopt;
    }
    const int size = (at(sizeHigh) << 8) | at(sizeLow);
    if (linear) {
        if (hex.size() / 2 <= recordLength) {
            return std::nullopt;
        }
        const int length = at(recordLength);
        if (length < ADN_FOOTER_BYTES || size % length != 0 || recordNumber > size / length) {
            return std::nullopt;
        }
        return static_cast<uint16_t>(length);
    }
    return size > 0 && size <= 255 ? std::make_optional(static_cast<uint16_t>(size)) : std::nullopt;
}

/** @brief Decodes the Legacy ADN layout in field order, keeping name failure separate from the number. */
SimAdnRecord DecodeAdn(const std::string &hex, bool &nameFailed)
{
    // The caller has verified the hex payload against the record length in GET_RESPONSE.
    std::vector<uint8_t> bytes;
    bytes.reserve(hex.size() / 2);
    for (size_t index = 0; index < hex.size(); index += 2) {
        bytes.push_back(static_cast<uint8_t>((DecodeNibble(hex[index]) << 4) | DecodeNibble(hex[index + 1])));
    }
    const int nameLength = static_cast<int>(bytes.size()) - ADN_FOOTER_BYTES;
    const auto name = nameLength == 0 ? std::optional<std::string>("") :
        TryDecodeUcsOrCphsNameField(bytes.data(), 0, nameLength);
    nameFailed = !name;
    const int numberLength = std::min(static_cast<int>(bytes[nameLength]), ADN_MAX_NUMBER_BYTES);
    return {name.value_or(""), DecodeBcdNumber(bytes.data(), bytes.size(), nameLength + 1, numberLength), bytes.back()};
}

} // namespace

SimEfRecordsRuntime::SimEfRecordsRuntime(SimCardObservationRuntime &card, SimCardCommandTransport &transport,
    SimEfIoPort &io)
    : simCardObservationRuntime_(card),
      simCommandTransport_(transport),
      simCardIoPort_(io)
{}

SimEfRecordsRuntime::Key SimEfRecordsRuntime::ApplicationKey(const SimSessionRef &session, SimEfField field,
    uint8_t recordNumber)
{
    return {session.simApplication_.simSlot_, session.simApplication_.simApplicationKey_, field, recordNumber};
}

bool SimEfRecordsRuntime::IsCurrentLoad(const Scope &scope, const SimLoadToken &token) const
{
    return scope.simSession_ == token.simSession_ && scope.simInFlight_ &&
        scope.simInFlight_->simMember_ == token.simMember_ && scope.simGeneration_ == token.simRecordsGeneration_;
}

std::optional<SimRequestId> SimEfRecordsRuntime::Load(const SimSessionRef &session, SimEfField field,
    uint8_t recordNumber)
{
    const auto *registration = FindField(field);
    if (!registration || ((field == SimEfField::Adn) != (recordNumber != 0))) {
        return std::nullopt;
    }
    const auto route = simCardIoPort_.ResolveEfRoute(session, field);
    if (!route || route->simResources_.empty() || route->simPath_.empty() || route->simRevision_ == 0) {
        return std::nullopt;
    }

    std::optional<SimLoadToken> token;
    std::optional<SimStepRef> step;
    const bool registered = simCardObservationRuntime_.WithCurrentApplication(session, [&] {
        // The scope token, local step, load member, and in-flight marker are
        // registered atomically with the current-session check.
        auto &scope = simScopes_.try_emplace(ApplicationKey(session, field, recordNumber), Scope {session}).first->second;
        if (!(scope.simSession_ == session)) {
            scope = Scope {session};
        }
        if (scope.simInFlight_ || scope.simGeneration_ == std::numeric_limits<uint64_t>::max()) {
            return false;
        }
        step = simCommandTransport_.BeginLocalRequest(session);
        if (!step) {
            return false;
        }
        token.emplace(SimLoadToken {
            session, registration->simScope_, ++scope.simGeneration_, step->simRequest_.simValue_});
        scope.simLoading_.emplace(session, registration->simScope_, scope.simGeneration_);
        scope.simLoading_->AddMember(
            {token->simMember_, std::nullopt, true, SimLoadAccess::Read, SimLoadMemberState::Pending});
        scope.simInFlight_ = token;
        return true;
    });
    if (!registered) {
        return std::nullopt;
    }

    // GET_RESPONSE bounds the data command to this EF and, for ADN, the selected record.
    Submit(*step, {*token, field, registration->simCommand_, *route, recordNumber}, SimEfIoCommand::Code::GetResponse,
        GET_RESPONSE_BYTES);
    return step->simRequest_;
}

void SimEfRecordsRuntime::Submit(const SimStepRef &step, const EfRead &read, SimEfIoCommand::Code code,
    uint16_t requestedBytes)
{
    const SimEfIoCommand command {code, static_cast<uint16_t>(read.simField_), read.simRoute_.simPath_,
        requestedBytes, code == SimEfIoCommand::Code::ReadRecord ? read.simRecordNumber_ : uint8_t {0}};
    const auto &session = read.simToken_.simSession_;
    // The scope check and the handoff run during Submit and may borrow `read`. The handler runs later and copies it.
    const auto stillWanted = [this, &read] {
        const auto found = simScopes_.find(ApplicationKey(read.simToken_.simSession_, read.simField_,
            read.simRecordNumber_));
        return found != simScopes_.end() && IsCurrentLoad(found->second, read.simToken_);
    };
    const auto deliver = [this, step, read, command](const SimCardCommandEvidence &evidence,
        const SimCardCommandDelivery &delivery) {
        // A second delivery closes the original operation but is not replayed as
        // a new EF result.
        if (!delivery.simIsInitialResultDelivery_ || !ContinueRead(step, read, command, evidence, delivery)) {
            simCommandTransport_.CloseLocalRequest(step, delivery.simEffect_, delivery.simIsTransportSettled_);
        }
    };
    simCommandTransport_.Submit({step, session, read.simRoute_.simResources_, SimEffectRequirement::NoBusinessWrite,
        stillWanted, read.simKind_},
        [&](const SimCardCommandTicket &ticket) { return simCardIoPort_.SubmitEfIo(ticket, read.simRoute_, command); },
        {{}, deliver});
}

bool SimEfRecordsRuntime::ContinueRead(const SimStepRef &step, const EfRead &read, const SimEfIoCommand &command,
    const SimCardCommandEvidence &evidence, const SimCardCommandDelivery &delivery)
{
    const auto *raw = std::get_if<std::string>(&evidence.simResponse_);
    const bool validResponse = delivery.simEffect_ == SimEffectKnowledge::ConfirmedApplied &&
        evidence.simLegacyWaitSucceeded_ && raw;
    if (validResponse && command.simCode_ == SimEfIoCommand::Code::GetResponse) {
        const auto length = ReadSize(*raw, read.simRecordNumber_);
        const bool validLength = length && (read.simField_ != SimEfField::Imsi || *length == IMSI_FILE_BYTES);
        const auto next = validLength ? simCommandTransport_.AdvanceLocalRequest(step) : std::nullopt;
        if (next) {
            // Preserve the same load token and route across the second protocol phase.
            const auto dataCommand = read.simRecordNumber_ == 0 ? SimEfIoCommand::Code::ReadBinary :
                SimEfIoCommand::Code::ReadRecord;
            Submit(*next, read, dataCommand, *length);
            return true;
        }
    }
    const bool complete = validResponse && command.simCode_ != SimEfIoCommand::Code::GetResponse &&
        raw->size() == static_cast<size_t>(command.simRequestedBytes_) * 2 &&
        std::all_of(raw->begin(), raw->end(), [](char value) { return DecodeNibble(value) >= 0; });
    AcceptRead(read, complete ? std::make_optional(*raw) : std::nullopt);
    return false;
}

void SimEfRecordsRuntime::AcceptRead(const EfRead &read, const std::optional<std::string> &raw)
{
    const auto &token = read.simToken_;
    const auto field = read.simField_;
    bool nameFailed = false;
    // Token consumption and cache publication are one commit. An ICCID publication
    // additionally shares the discovery observation commit domain.
    const auto commit = [&](std::optional<Record> record, std::optional<uint64_t> sequence) {
        const auto found = simScopes_.find(ApplicationKey(token.simSession_, field, read.simRecordNumber_));
        if (found == simScopes_.end() || !IsCurrentLoad(found->second, token)) {
            return false;
        }
        auto &scope = found->second;
        if (!scope.simLoading_->TryConsumeRead(token, record.has_value())) {
            return false;
        }
        scope.simInFlight_.reset();
        if (nameFailed && scope.simAccepted_) {
            // Preserve the last valid name of this exact record while accepting the newly read number.
            std::get<SimAdnRecord>(*record).simName_ = std::get<SimAdnRecord>(*scope.simAccepted_).simName_;
        }
        if (record || (field != SimEfField::Iccid && field != SimEfField::Adn)) {
            scope.simAccepted_ = std::move(record);
        }
        if (sequence) {
            scope.simIdentityObservation_ = sequence;
        }
        return true;
    };
    if (field == SimEfField::Iccid && raw) {
        const auto records = DecodeIccid(*raw);
        if (TrustedIdentity(records)) {
            simCardObservationRuntime_.PublishRecordIdentity(token.simSession_, records.simFull_, records.simDecimal_,
                [&](bool accepted, auto sequence) {
                    return commit(accepted ? std::make_optional(Record {records}) : std::nullopt, sequence);
                });
            return;
        }
    }
    std::optional<Record> record;
    if (raw && field == SimEfField::Gid1) {
        record = *raw;
    } else if (raw && field == SimEfField::Imsi) {
        if (auto digits = DecodeImsi(*raw)) {
            record = std::move(*digits);
        }
    } else if (raw && field == SimEfField::Adn) {
        record = DecodeAdn(*raw, nameFailed);
    }
    simCardObservationRuntime_.WithCurrentApplication(token.simSession_,
        [&] { return commit(std::move(record), std::nullopt); });
}

bool SimEfRecordsRuntime::Refresh(const SimSessionRef &session, SimEfField field, uint8_t recordNumber)
{
    // Only ICCID has published an identity that must be withdrawn. Other fields leave the sequence empty.
    return simCardObservationRuntime_.RefreshRecordIdentity(session, [&](std::optional<uint64_t> &sequence) {
        const auto found = simScopes_.find(ApplicationKey(session, field, recordNumber));
        if (found == simScopes_.end() || !(found->second.simSession_ == session)) {
            return false;
        }
        auto &scope = found->second;
        if (scope.simLoading_) {
            scope.simLoading_->InvalidateAffectedReadMembers();
        }
        scope.simInFlight_.reset();
        // Reset only this field's accepted cache; invalidated I/O may still arrive
        // and is retained by transport/resource reconciliation, but cannot commit.
        scope.simAccepted_.reset();
        sequence = std::exchange(scope.simIdentityObservation_, std::nullopt);
        return true;
    });
}

std::optional<SimEfRecordsRuntime::Record> SimEfRecordsRuntime::Read(const SimSessionRef &session, SimEfField field,
    uint8_t recordNumber)
{
    std::optional<Record> data;
    simCardObservationRuntime_.WithCurrentApplication(session, [&] {
        const auto found = simScopes_.find(ApplicationKey(session, field, recordNumber));
        if (found == simScopes_.end() || !(found->second.simSession_ == session)) {
            return false;
        }
        data = found->second.simAccepted_;
        return true;
    });
    return data;
}

std::optional<SimIccidRecords> SimEfRecordsRuntime::ReadIccid(const SimSessionRef &session)
{
    auto data = Read(session, SimEfField::Iccid);
    const auto *records = data ? std::get_if<SimIccidRecords>(&*data) : nullptr;
    return records ? std::make_optional(*records) : std::nullopt;
}

std::optional<std::string> SimEfRecordsRuntime::ReadText(const SimSessionRef &session, SimEfField field)
{
    const auto data = Read(session, field);
    const auto *text = data ? std::get_if<std::string>(&*data) : nullptr;
    return text ? std::make_optional(*text) : std::nullopt;
}

std::optional<std::string> SimEfRecordsRuntime::ReadGid1(const SimSessionRef &session)
{
    return ReadText(session, SimEfField::Gid1);
}

std::optional<std::string> SimEfRecordsRuntime::ReadImsi(const SimSessionRef &session)
{
    return ReadText(session, SimEfField::Imsi);
}

std::optional<SimAdnRecord> SimEfRecordsRuntime::ReadAdn(const SimSessionRef &session, uint8_t recordNumber)
{
    auto data = Read(session, SimEfField::Adn, recordNumber);
    const auto *record = data ? std::get_if<SimAdnRecord>(&*data) : nullptr;
    return record ? std::make_optional(*record) : std::nullopt;
}

std::optional<std::string> SimEfRecordsRuntime::ReadImsiMcc(const SimSessionRef &session)
{
    const auto imsi = ReadImsi(session);
    if (!imsi || imsi->size() < 3) {
        return std::nullopt;
    }
    return imsi->substr(0, 3);
}

std::optional<std::string> SimEfRecordsRuntime::ReadImsiMnc(const SimSessionRef &session)
{
    const auto imsi = ReadImsi(session);
    // Two digits preserve the existing compatibility default. Three-digit MNC
    // length remains a separate MCC/MNC table decision.
    if (!imsi || imsi->size() < 5) {
        return std::nullopt;
    }
    return imsi->substr(3, 2);
}
} // namespace OHOS::Telephony::MultiSim
