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

/*
 * Common observation format for incremental Legacy/Target behavior comparison.
 * A shared scenario fills one BehaviorTrace from the real production entry of
 * one backend; compare_backends.py aligns both traces row by row. This header
 * holds no business algorithm and no backend dependency.
 */
#ifndef SIM_TEST_BEHAVIOR_TRACE_H
#define SIM_TEST_BEHAVIOR_TRACE_H

#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace SimGuard {
/** @brief Backend that produced a trace; only Legacy rows are checked against unproven facts. */
enum class BehaviorSide { Legacy, Target };

/**
 * @brief Evidence state of one observed row.
 *
 * Defined rows must match on both backends. ReachabilityUnproven rows record a
 * Legacy result whose input has no proven production caller. DecisionOpen rows
 * record a Legacy result whose Target contract still waits for a ruling. A
 * difference in the last two states blocks a compatibility claim, it is never
 * reported as compatible and never selects a side.
 */
enum class BehaviorStatus { Defined, ReachabilityUnproven, DecisionOpen };

/** @brief Property name read by compare_backends.py for every behavior trace scenario. */
inline constexpr const char *BEHAVIOR_TRACE_PROPERTY = "behavior_trace";
/** @brief Default seed and sample count of the generated part of a corpus. */
inline constexpr uint64_t DEFAULT_BEHAVIOR_SEED = 20261216;
inline constexpr size_t DEFAULT_BEHAVIOR_SAMPLES = 600;

/**
 * @brief Generates the same input sequence on every platform and standard library.
 *
 * SplitMix64 replaces std::uniform_int_distribution because the distribution
 * algorithm is implementation-defined and could give the two backends
 * different inputs for one seed.
 */
class BehaviorRandom {
public:
    /** @brief Starts the sequence at @p seed. */
    explicit BehaviorRandom(uint64_t seed) : simState_(seed) {}

    /**
     * @brief Returns the next value inside a closed range.
     * @param[in] low Smallest returned value.
     * @param[in] high Largest returned value; must not be less than @p low.
     * @return A value in [low, high].
     */
    int Next(int low, int high)
    {
        simState_ += 0x9E3779B97F4A7C15ULL;
        uint64_t mixed = simState_;
        mixed = (mixed ^ (mixed >> 30)) * 0xBF58476D1CE4E5B9ULL;
        mixed = (mixed ^ (mixed >> 27)) * 0x94D049BB133111EBULL;
        mixed ^= mixed >> 31;
        return low + static_cast<int>(mixed % static_cast<uint64_t>(high - low + 1));
    }

private:
    uint64_t simState_;
};

/**
 * @brief Reads an unsigned campaign setting without changing the default corpus.
 * @param[in] name Environment variable, for example SIM_BEHAVIOR_SEED.
 * @param[in] fallback Value used when the variable is absent or empty.
 * @return The parsed decimal value or @p fallback.
 */
inline uint64_t ReadBehaviorSetting(const char *name, uint64_t fallback)
{
    const char *value = std::getenv(name);
    return value == nullptr || *value == '\0' ? fallback : std::strtoull(value, nullptr, 10);
}

/**
 * @brief Formats bytes as upper-case hexadecimal for a reproducible input column.
 * @param[in] bytes Byte string of any content.
 * @return Two characters for each byte.
 */
inline std::string BehaviorHex(const std::string &bytes)
{
    constexpr char digits[] = "0123456789ABCDEF";
    std::string text;
    for (const unsigned char byte : bytes) {
        text += digits[byte >> 4];
        text += digits[byte & 0x0F];
    }
    return text;
}

/**
 * @brief Quotes text as one JSON string.
 * @param[in] text Text of any content; bytes above 0x7F are copied unchanged.
 * @return The quoted text with quotes, backslashes and control characters escaped.
 */
inline std::string BehaviorJson(const std::string &text)
{
    std::string quoted = "\"";
    for (const char byte : text) {
        if (byte == '"' || byte == '\\') {
            quoted += std::string("\\") + byte;
        } else if (static_cast<unsigned char>(byte) < 0x20) {
            quoted += "\\u00" + BehaviorHex(std::string(1, byte));
        } else {
            quoted += byte;
        }
    }
    return quoted + "\"";
}

/**
 * @brief Keeps decoded text readable while making every non-ASCII byte explicit.
 * @param[in] text Raw output of a production function.
 * @return Printable ASCII unchanged, other bytes as <HH>, so reports stay valid JSON.
 */
inline std::string BehaviorText(const std::string &text)
{
    std::string printable;
    for (const char byte : text) {
        if (byte >= 0x20 && byte < 0x7F && byte != '<' && byte != '\\') {
            printable += byte;
        } else {
            printable += '<' + BehaviorHex(std::string(1, byte)) + '>';
        }
    }
    return printable;
}

/**
 * @brief Collects ordered input/output rows of one backend and publishes them as evidence.
 *
 * Row order and identity come from the shared scenario, so the first differing
 * row is the first observable divergence. The object belongs to one test body.
 */
class BehaviorTrace {
public:
    /** @brief Starts an empty trace for @p side. */
    explicit BehaviorTrace(BehaviorSide side) : simSide_(side) {}

    /**
     * @brief Records a row whose result was fixed by executing the real Legacy entry.
     *
     * A Defined row is asserted on both backends. Other states are asserted only
     * for Legacy, because no approved contract tells the Target what to return.
     *
     * @param[in] source Driver operation that supplied this observation.
     * @param[in] id Unique row name inside the scenario.
     * @param[in] input Complete input or operation needed to reproduce the row.
     * @param[in] expected Output recorded from the Legacy production entry.
     * @param[in] output Output of the production entry under test.
     * @param[in] status Evidence state of the row.
     */
    void Check(const char *source, const std::string &id, const std::string &input, const std::string &expected,
        const std::string &output, BehaviorStatus status = BehaviorStatus::Defined)
    {
        if (status == BehaviorStatus::Defined || simSide_ == BehaviorSide::Legacy) {
            EXPECT_EQ(output, expected) << "BEHAVIOR_MISMATCH row=" << id << " input=" << input;
        }
        Append(source, id, input, output, status, ",\"expected\":" + BehaviorJson(expected));
    }

    /**
     * @brief Records a generated row that is judged only by comparing both backends.
     * @param[in] source Driver operation that supplied this observation.
     * @param[in] id Unique row name inside the scenario.
     * @param[in] input Complete input needed to reproduce the row.
     * @param[in] output Output of the production entry under test.
     */
    void Observe(const char *source, const std::string &id, const std::string &input, const std::string &output)
    {
        Append(source, id, input, output, BehaviorStatus::Defined, "");
    }

    /**
     * @brief Publishes the rows as one GoogleTest property for the existing report chain.
     * @param[in] seed Seed of the generated rows; zero when the scenario generates none.
     * @param[in] inputDigest Digest of the reviewed inputs, or nullopt for a campaign with other inputs.
     *            Only a run with the reviewed inputs can be registered as compatibility evidence.
     */
    void Publish(uint64_t seed, std::optional<uint64_t> inputDigest) const
    {
        if (inputDigest) {
            EXPECT_EQ(simInputDigest_, *inputDigest) << "CORPUS_CHANGED: review the inputs, then update the digest";
        }
        testing::Test::RecordProperty(BEHAVIOR_TRACE_PROPERTY, "{\"format\":\"behavior_trace/1\",\"seed\":\"" +
            std::to_string(seed) + "\",\"reviewed_inputs\":" +
            (inputDigest == simInputDigest_ ? "true" : "false") + ",\"rows\":[" + simRows_ + "]}");
    }

private:
    void Append(const char *source, const std::string &id, const std::string &input,
        const std::string &output, BehaviorStatus status,
        const std::string &expected)
    {
        constexpr const char *names[] = {"DEFINED", "REACHABILITY_UNPROVEN", "DECISION_OPEN"};
        const std::string state = names[static_cast<int>(status)];
        simRows_ += std::string(simRows_.empty() ? "" : ",") + "{\"id\":" + BehaviorJson(id) + ",\"input\":" +
            BehaviorJson(input) + ",\"source\":" + BehaviorJson(source) + ",\"status\":\"" + state +
                "\",\"output\":" + BehaviorJson(output) + expected + "}";
        for (const unsigned char byte : id + '\n' + input + '\n' + state + '\n') {
            // FNV-1a keeps the digest independent of the standard library hash.
            simInputDigest_ = (simInputDigest_ ^ byte) * 0x100000001B3ULL;
        }
    }

    BehaviorSide simSide_;
    std::string simRows_;
    /**
     * Covers row names, inputs and states, but not outputs. Scenarios pin it, so removing
     * a sample fails on both backends instead of shrinking the coverage silently.
     */
    uint64_t simInputDigest_ {0xCBF29CE484222325ULL};
};

/**
 * @brief Seed and size of the generated rows of one run.
 *
 * SIM_BEHAVIOR_SEED and SIM_BEHAVIOR_SAMPLES start a larger campaign. Both
 * backend processes inherit them, so a reported seed reproduces every row.
 */
struct BehaviorCampaign {
    uint64_t simSeed_ {ReadBehaviorSetting("SIM_BEHAVIOR_SEED", DEFAULT_BEHAVIOR_SEED)};
    size_t simSamples_ {ReadBehaviorSetting("SIM_BEHAVIOR_SAMPLES", DEFAULT_BEHAVIOR_SAMPLES)};

    /**
     * @brief Checks the default corpus has not been reduced, then publishes the trace.
     * @param[in] trace Completed trace of the scenario.
     * @param[in] defaultDigest Input digest of the reviewed default corpus.
     */
    void Finish(const BehaviorTrace &trace, uint64_t defaultDigest) const
    {
        const bool isDefault = simSeed_ == DEFAULT_BEHAVIOR_SEED && simSamples_ == DEFAULT_BEHAVIOR_SAMPLES;
        trace.Publish(simSeed_, isDefault ? std::make_optional(defaultDigest) : std::nullopt);
    }
};
} // namespace SimGuard
#endif // SIM_TEST_BEHAVIOR_TRACE_H
