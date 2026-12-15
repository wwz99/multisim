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
/** @file Checks publication order and shared ownership of the host-provided manager objects. */
#ifndef OHOS_TELEPHONY_MULTISIM_ASSEMBLY_MANAGER_PUBLICATION_H
#define OHOS_TELEPHONY_MULTISIM_ASSEMBLY_MANAGER_PUBLICATION_H

#include <memory>

namespace OHOS::Telephony { class ISimManager; class IEsimManager; }
namespace OHOS::Telephony::MultiSim {
/** @brief Records the host eSIM manager object and the original `OnInit` result. */
struct SimEsimManagerInitialization {
    std::shared_ptr<IEsimManager> simManager_;
    bool simLegacyOnInitResult_;
};
/** @brief Records the host SIM manager object and the original `OnInit` result. */
struct SimManagerInitialization {
    std::shared_ptr<ISimManager> simManager_;
    bool simLegacyOnInitResult_;
};
/** @brief Ordered milestones of the legacy eSIM-before-SIM initialization/publication sequence. */
enum class SimPublicationStage {
    BeforeEsim, EsimInitialized, EsimPublished, SimInitialized, SimPublished, SimRevoked
};

/**
 * @brief Validates the legacy eSIM-before-SIM manager creation and publication order.
 *
 * The stored booleans only preserve original `OnInit` observations; this sequence must not reinterpret a legacy false
 * as a new hard startup failure. `shared_ptr` control-block checks ensure that publication returns the initialized
 * object rather than a different graph sharing only a raw address through an unrelated control block.
 */
class SimManagerPublicationSequence final {
public:
    /**
     * @brief Starts before eSIM when enabled, otherwise at the post-eSIM milestone.
     * @param[in] hasEsim Whether the host product includes the eSIM stage.
     */
    explicit SimManagerPublicationSequence(bool hasEsim)
        : simStage_(hasEsim ? SimPublicationStage::BeforeEsim : SimPublicationStage::EsimPublished) {}
    /**
     * @brief Records one non-null initialized eSIM manager at the required first stage.
     * @return True when recorded; false for wrong order or a null manager.
     */
    bool RecordEsimInitialization(const SimEsimManagerInitialization &observation)
    {
        if (simStage_ != SimPublicationStage::BeforeEsim || !observation.simManager_) {
            return false;
        }
        simEsim_ = observation;
        simStage_ = SimPublicationStage::EsimInitialized;
        return true;
    }
    /**
     * @brief Confirms that publication used the same eSIM object and control block.
     * @param[in] published Object passed to the Core publication port.
     * @return True when the exact initialized control block was published at the expected stage.
     */
    bool ConfirmEsimPublished(const std::shared_ptr<IEsimManager> &published)
    {
        if (simStage_ != SimPublicationStage::EsimInitialized || !SameControlBlock(simEsim_.simManager_, published)) {
            return false;
        }
        simStage_ = SimPublicationStage::EsimPublished;
        return true;
    }
    /**
     * @brief Records one non-null initialized SIM manager after eSIM publication.
     * @return True when recorded at the required stage.
     */
    bool RecordSimInitialization(const SimManagerInitialization &observation)
    {
        if (simStage_ != SimPublicationStage::EsimPublished || !observation.simManager_) {
            return false;
        }
        sim_ = observation;
        simStage_ = SimPublicationStage::SimInitialized;
        return true;
    }
    /**
     * @brief Confirms that publication used the same SIM object and control block.
     * @param[in] published Object passed to the Core publication port.
     * @return True when the exact initialized control block was published at the expected stage.
     */
    bool ConfirmSimPublished(const std::shared_ptr<ISimManager> &published)
    {
        if (simStage_ != SimPublicationStage::SimInitialized || !SameControlBlock(sim_.simManager_, published)) {
            return false;
        }
        simStage_ = SimPublicationStage::SimPublished;
        return true;
    }
    /**
     * @brief Records revocation of the exact object/control block previously published by this sequence.
     * @return False for a different generation or an unexpected publication stage.
     */
    bool ConfirmSimRevoked(const std::shared_ptr<ISimManager> &published)
    {
        if (simStage_ != SimPublicationStage::SimPublished || !SameControlBlock(sim_.simManager_, published)) {
            return false;
        }
        sim_ = {};
        simStage_ = SimPublicationStage::SimRevoked;
        return true;
    }
    /** @return Current publication milestone. */
    SimPublicationStage Stage() const { return simStage_; }
    /** @return Recorded eSIM initialization observation. */
    const SimEsimManagerInitialization &Esim() const { return simEsim_; }
    /** @return Recorded SIM initialization observation. */
    const SimManagerInitialization &Sim() const { return sim_; }
private:
    /**
     * @brief Verifies both raw-object identity and the original `shared_ptr` control block.
     * @tparam Manager Interface type maintained by the shared owner.
     */
    template<class Manager>
    static bool SameControlBlock(const std::shared_ptr<Manager> &original, const std::shared_ptr<Manager> &published)
    {
        return original && original.get() == published.get() &&
            !original.owner_before(published) && !published.owner_before(original);
    }
    SimPublicationStage simStage_;
    SimEsimManagerInitialization simEsim_ {};
    SimManagerInitialization sim_ {};
};
} // namespace OHOS::Telephony::MultiSim
#endif // OHOS_TELEPHONY_MULTISIM_ASSEMBLY_MANAGER_PUBLICATION_H
