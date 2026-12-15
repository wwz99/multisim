/*
 * Copyright (c) 2026 multisim contributors.
 * Licensed under the Apache License, Version 2.0.
 */
#include "card/records/iccid_records_runtime.h"

namespace OHOS::Telephony::MultiSim {
/**
 * @brief Decodes paired ICCID nibbles while retaining full and decimal projections.
 *
 * Filler processing follows the established IccFile views: `simFull_` preserves
 * the decoded characters, while `simDecimal_` stops at the first filler.
 */
SimIccidRecords DecodeIccid(const std::string &raw)
{
    // Preserve the separate full and decimal views from IccFile.
    SimIccidRecords result;
    if (raw.size() < 2) {
        return {raw, raw};
    }
    bool decimalFinished = false;
    for (size_t i = 0; i + 1 < raw.size(); i += 2) {
        const auto high = raw[i + 1];
        const auto low = raw[i];
        result.simFull_ += high;
        result.simFull_ += low;
        if (decimalFinished || high > '9') {
            decimalFinished = true;
            continue;
        }
        result.simDecimal_ += high;
        if (low == 'F') {
            continue;
        }
        if (low > '9') {
            decimalFinished = true;
        } else {
            result.simDecimal_ += low;
        }
    }
    return result;
}

bool TrustedIdentity(const SimIccidRecords &records)
{
    // A trusted identity is a decimal prefix followed exclusively by `F` padding.
    const auto padding = records.simFull_.find_first_not_of("0123456789");
    return !records.simDecimal_.empty() &&
        records.simFull_.compare(0, records.simDecimal_.size(), records.simDecimal_) == 0 &&
        (padding == std::string::npos ||
            (padding == records.simDecimal_.size() &&
                records.simFull_.find_first_not_of('F', padding) == std::string::npos));
}
} // namespace OHOS::Telephony::MultiSim
