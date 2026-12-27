// SPDX-License-Identifier: Apache-2.0
#include "sim_protocol_test.h"
#include "internal/common/capability.h"
#include "internal/common/state_assertions.h"
#include <algorithm>
#include "internal/common/ril_device.h"
#include "internal/common/ril_fault_controls.h"
#include "state_platform_spy.h"
#include "sim_state_manager.h"
#include "mock_tel_ril_manager.h"
#include "external_services_mock.h"
#include "parameter_mock.h"
#include "ffrt_runtime.h"
#include "radio_event.h"
#include "tel_ril_sim_parcel.h"
#include "telephony_types.h"
#include <atomic>
#include <chrono>
#include <map>

namespace SimGuard {
using namespace OHOS::Telephony;
using OHOS::AppExecFwk::InnerEvent;
using OHOS::AppExecFwk::EventHandler;
using testing::_;

namespace {
class StateChangeObserver final : public TelEventHandler {
public:
    StateChangeObserver() : TelEventHandler("host-state-observer") {}
    void ProcessEvent(const InnerEvent::Pointer &event) override
    {
        if (event->GetInnerEventId() == RadioEvent::RADIO_SIM_STATE_CHANGE) {
            ++simStateCalls_;
        } else if (event->GetInnerEventId() == RadioEvent::RADIO_CARD_TYPE_CHANGE) {
            ++simTypeCalls_;
        }
    }
    std::atomic<unsigned> simStateCalls_{0};
    std::atomic<unsigned> simTypeCalls_{0};
};

int WireState(const DeviceCard &card)
{
    switch (card.simState_) {
        case State::Absent: return ICC_CARD_ABSENT;
        case State::Ready: return ICC_CONTENT_READY;
        case State::Unknown: return ICC_CONTENT_UNKNOWN;
        case State::Locked:
            if (card.simReason_ == Lock::Pin) return ICC_CONTENT_PIN;
            if (card.simReason_ == Lock::Puk) return ICC_CONTENT_PUK;
            if (card.simReason_ == Lock::PnPin) return ICC_CONTENT_PH_NET_PIN;
            if (card.simReason_ == Lock::PnPuk) return ICC_CONTENT_PH_NET_PUK;
            if (card.simReason_ == Lock::PuPin) return ICC_CONTENT_PH_NET_SUB_PIN;
            if (card.simReason_ == Lock::PuPuk) return ICC_CONTENT_PH_NET_SUB_PUK;
            if (card.simReason_ == Lock::PpPin) return ICC_CONTENT_PH_SP_PIN;
            if (card.simReason_ == Lock::PpPuk) return ICC_CONTENT_PH_SP_PUK;
            throw std::invalid_argument("locked card requires device lock reason");
        default: throw std::invalid_argument("unsupported device input");
    }
}
template<class T> void Deliver(const std::weak_ptr<EventHandler> &owner, uint32_t id, std::shared_ptr<T> payload, int64_t correlation = 0)
{
    auto handler = std::dynamic_pointer_cast<TelEventHandler>(owner.lock());
    if (!handler || !handler->SendEvent(InnerEvent::Get(id, payload, correlation)))
        throw std::runtime_error("RIL response receiver unavailable");
}
}
struct SimTest::Environment {
public:
    std::vector<std::pair<Card, std::pair<State, Lock>>> simPrepared_;
    bool simStarted_ = false;
    std::string simTrace_;
    std::map<int, size_t> simNotificationStarts_;
    Environment()
        : simDevice_(simOwnedDevice_), simFaults_(&simOwnedFaults_),
          simRil_(std::make_shared<testing::StrictMock<MockTelRilManager>>())
    {
        EXPECT_CALL(simAssignmentParameterPort_, Read(testing::StrEq("const.telephony.vsimModemCount"), _, _, _))
            .WillRepeatedly([](const char *, const char *, char *buffer, unsigned size) {
                return SimHost::CopyParameterValue("0", buffer, size);
            });
        simParameterScope_ = std::make_unique<SimHost::ScopedParameterService>(simAssignmentParameterPort_);
        EXPECT_CALL(simServices_, Publish(_, _)).WillRepeatedly([this](const auto &, const auto &) {
            std::lock_guard<std::mutex> guard(simSpy_.simMutex_);
            ++simSpy_.simCommonEvents_;
            return true;
        });
        simExternal_ = std::make_unique<SimHost::ScopedExternalServices>(simServices_);
        EXPECT_CALL(*simRil_, RegisterCoreNotify(_, _, _, _)).WillRepeatedly([this](int slot, const auto &handler, int event, int *) {
            simHandlers_[{slot, event}] = handler;
            return TELEPHONY_ERR_SUCCESS;
        });
        EXPECT_CALL(*simRil_, UnRegisterCoreNotify(_, _, _)).WillRepeatedly([this](int slot, const auto &, int event) {
            simHandlers_.erase({slot, event});
            return TELEPHONY_ERR_SUCCESS;
        });
        EXPECT_CALL(*simRil_, GetSimStatus(_, _)).WillRepeatedly([this](int slot, const auto &event) {
            std::weak_ptr<EventHandler> owner = event->GetOwner();
            auto id = event->GetInnerEventId();
            const auto correlation = event->GetParam();
            simLastStatusRequests_.at(slot) = correlation;
            const auto fault = simFaults_ ? simFaults_->TakeStatusFault() : StatusFault::None;
            simDevice_.RequestStatus(slot, [owner, id, fault, correlation](const DeviceCard &card, bool error) {
                if (fault == StatusFault::Drop) return;
                if (fault == StatusFault::Malformed) {
                    Deliver(owner, id, std::make_shared<std::string>("invalid-status-payload"), correlation);
                    return;
                }
                if (error) {
                    auto response = std::make_shared<RadioResponseInfo>();
                    response->error = ErrType::ERR_GENERIC_FAILURE;
                    Deliver(owner, id, response, correlation);
                } else {
                    auto response = std::make_shared<SimCardStatusInfo>();
                    response->simState = WireState(card);
                    response->simType = card.simKind_ == CardKind::Usim ? ICC_USIM_TYPE :
                        card.simKind_ == CardKind::Sim ? ICC_SIM_TYPE : ICC_UNKNOWN_TYPE;
                    response->iccid = card.simIccid_;
                    Deliver(owner, id, response, correlation);
                }
            });
            if (simFaults_) simFaults_->StatusRequested();
            return TELEPHONY_ERR_SUCCESS;
        });
        EXPECT_CALL(*simRil_, UnlockPin(_, _, _)).WillRepeatedly([this](int slot, const std::string &pin, const auto &event) {
            const auto fault = simFaults_ ? simFaults_->TakePinFault() : PinFault::None;
            const std::weak_ptr<EventHandler> owner = event->GetOwner();
            const auto id = event->GetInnerEventId();
            const auto correlation = event->GetParam();
            if (fault == PinFault::GenericTransportError) {
                auto error = std::make_shared<RadioResponseInfo>();
                error->error = ErrType::ERR_GENERIC_FAILURE;
                Deliver(owner, id, error, correlation);
                return TELEPHONY_ERR_SUCCESS;
            }
            const auto result = simDevice_.Pin(slot, pin);
            auto response = std::make_shared<LockStatusResp>();
            response->result = result.simResult_ == Unlock::Ok ? UNLOCK_SUCCESS :
                result.simResult_ == Unlock::Incorrect ? UNLOCK_PASSWORD_ERR : UNLOCK_OTHER_ERR;
            response->remain = result.simRemaining_;
            auto reply = [owner, id, response, correlation] { Deliver(owner, id, response, correlation); };
            if (fault == PinFault::Hold) simFaults_->HoldPin(reply);
            else reply();
            return TELEPHONY_ERR_SUCCESS;
        });
        EXPECT_CALL(*simRil_, UnlockPuk(_, _, _, _)).WillRepeatedly([this](int slot, const auto &puk, const auto &newPin, const auto &event) {
            if (!simFaults_) throw std::logic_error("PUK device response is not configured");
            auto result = simFaults_->PukReply(puk, newPin);
            simDevice_.AcceptPuk(slot,newPin,result);
            auto response = std::make_shared<LockStatusResp>();
            response->result = result.simResult_ == Unlock::Ok ? UNLOCK_SUCCESS :
                result.simResult_ == Unlock::Incorrect ? UNLOCK_PASSWORD_ERR : UNLOCK_OTHER_ERR;
            response->remain = result.simRemaining_;
            Deliver(std::weak_ptr<EventHandler>(event->GetOwner()), event->GetInnerEventId(), response);
            return TELEPHONY_ERR_SUCCESS;
        });
    }
    ~Environment()
    {
        try { Stop(); } catch (...) { std::terminate(); }
        simExternal_.reset();
        simParameterScope_.reset();
    }
    void Start(int physicalSlots)
    {
        StartWithRil(physicalSlots, true);
    }
    void StartWithRil(int physicalSlots, bool available)
    {
        StartComponents(physicalSlots, available, true);
    }
    void Recreate(bool available)
    {
        if (!simConfiguredSlots_) throw std::logic_error("No prior session to recreate");
        Stop();
        StartComponents(simConfiguredSlots_, available, false);
    }
    void StartComponents(int physicalSlots, bool available, bool resetDevice)
    {
        if (!simStates_.empty() || physicalSlots < 1 || physicalSlots > 2)
            throw std::invalid_argument("legacy state host supports one or two physical slots");
        simConfiguredSlots_ = physicalSlots;
        simLastStatusRequests_.assign(physicalSlots, 0);
        simStateObservers_.resize(physicalSlots);
        if (resetDevice) simDevice_.Configure(physicalSlots);
        simDevice_.BindNotify([this](int slot) {
            auto handler = std::dynamic_pointer_cast<TelEventHandler>(simHandlers_.at({slot, RadioEvent::RADIO_SIM_STATE_CHANGE}).lock());
            if (!handler || !handler->SendEvent(RadioEvent::RADIO_SIM_STATE_CHANGE))
                throw std::runtime_error("RIL event receiver unavailable");
        });
        for (int slot = 0; slot < physicalSlots; ++slot) {
            auto state = std::make_shared<SimStateManager>(available ? simRil_ : nullptr);
            simStates_.push_back(state);
            state->Init(slot);
            ++simCreatedInstances_;
        }
        testing::Test::RecordProperty("real_instances_created", static_cast<int>(simCreatedInstances_));
        Settle();
    }
    void Complete()
    {
        for (unsigned round = 0; round < 32; ++round) {
            Settle();
            if (!simDevice_.Pending()) return;
            simDevice_.RespondAll();
        }
        throw std::runtime_error("status transport failed to converge");
    }
    void Change(int slot, DeviceCard card)
    {
        simNotificationStarts_[slot] = Notifications().size();
        simDevice_.Change(slot, std::move(card));
        Settle();
        if (!simDevice_.Pending()) throw std::runtime_error("SUT did not issue a real RIL status request");
        Complete();
    }
    void NotifyAndComplete(int slot)
    {
        simNotificationStarts_[slot] = Notifications().size();
        simDevice_.Notify(slot); Complete();
    }
    void Stop()
    {
        Settle();
        simDevice_.ClearTransport();
        std::vector<std::weak_ptr<SimStateManager>> retiring(simStates_.begin(), simStates_.end());
        simStates_.clear(); // real destructors unregister RIL handlers
        simStateObservers_.clear();
        for (const auto &instance : retiring) {
            if (!instance.expired()) throw std::runtime_error("Real state instance not destroyed");
            ++simRetiredInstances_;
        }
        if (!retiring.empty()) testing::Test::RecordProperty("real_instances_destroyed", static_cast<int>(simRetiredInstances_));
        if (!simHandlers_.empty()) throw std::runtime_error("RIL subscriptions leaked");
        if (!SimHost::AwaitSchedulerStopped(std::chrono::seconds(2)))
            throw std::runtime_error("event worker leaked");
        if (SimHost::GetSchedulerEvidence().taskFailures)
            throw std::runtime_error("event callback threw");
    }
    void Settle()
    {
        if (!SimHost::AwaitSchedulerIdle(std::chrono::seconds(2)))
            throw std::runtime_error("event queue failed to settle within budget");
        if (SimHost::GetSchedulerEvidence().taskFailures)
            throw std::runtime_error("event callback threw");
    }
    StateSnapshot Observe()
    {
        Settle();
        StateSnapshot snapshot;
        for (size_t slot = 0; slot < simStates_.size(); ++slot) {
            auto &state = simStates_[slot];
            snapshot.simCards_.push_back({static_cast<int>(slot), state->HasSimCard(),
                NormalizeState(static_cast<int>(state->GetSimState())),
                NormalizeKind(static_cast<int>(state->GetCardType())), state->GetIccid()});
        }
        return snapshot;
    }
    std::vector<StateNotification> Notifications()
    {
        Settle();
        std::lock_guard<std::mutex> guard(simSpy_.simMutex_);
        return simSpy_.simNotifications_;
    }
    UnlockResult UnlockPin(int slot, const std::string &pin)
    {
        LockStatusResponse response{};
        auto error = simStates_.at(slot)->UnlockPin(slot, pin, response);
        Settle();
        return {error, response.result == UNLOCK_OK ? Unlock::Ok :
            response.result == UNLOCK_INCORRECT ? Unlock::Incorrect : Unlock::Failure, response.remain};
    }
    int Refresh(int slot) { return simStates_.at(slot)->RefreshSimState(slot); }
    UnlockResult UnlockPuk(int slot, const std::string &newPin, const std::string &puk)
    {
        LockStatusResponse response{};
        auto error = simStates_.at(slot)->UnlockPuk(slot, newPin, puk, response);
        Settle();
        return {error, response.result == UNLOCK_OK ? Unlock::Ok :
            response.result == UNLOCK_INCORRECT ? Unlock::Incorrect : Unlock::Failure, response.remain};
    }
public:
    FakeRil simOwnedDevice_;
    RilFaultControls simOwnedFaults_;
    FakeRil &simDevice_;
    RilFaultControls *simFaults_ = nullptr;
    int simConfiguredSlots_ = 0;
    unsigned simCreatedInstances_ = 0;
    unsigned simRetiredInstances_ = 0;
    PlatformSpy simSpy_;
    ScopedPlatformSpy simSpyBinding_{simSpy_};
    testing::StrictMock<SimHost::MockExternalServices> simServices_;
    testing::StrictMock<SimHost::MockParameterService> simAssignmentParameterPort_;
    std::unique_ptr<SimHost::ScopedParameterService> simParameterScope_;
    std::unique_ptr<SimHost::ScopedExternalServices> simExternal_;
    std::shared_ptr<testing::StrictMock<MockTelRilManager>> simRil_;
    std::map<std::pair<int, int>, std::weak_ptr<EventHandler>> simHandlers_;
    std::vector<std::shared_ptr<SimStateManager>> simStates_;
    std::vector<std::shared_ptr<StateChangeObserver>> simStateObservers_;
    std::vector<int64_t> simLastStatusRequests_;
};

SimTest::SimTest() = default;
SimTest::~SimTest() = default;
void SimTest::SetUp() { simEnvironment_ = std::make_unique<Environment>(); }
void SimTest::TearDown()
{
    if (simEnvironment_) {
        RecordProperty("pending_responses", std::to_string(simEnvironment_->simOwnedDevice_.Pending()));
        std::string calls;
        for (const auto &call : simEnvironment_->simOwnedDevice_.Calls()) calls += call + ";";
        RecordProperty("external_calls", calls);
        if (!simEnvironment_->simTrace_.empty()) RecordProperty("observations", simEnvironment_->simTrace_);
        EXPECT_NO_THROW(simEnvironment_->Stop());
        simEnvironment_.reset();
    }
}
Card SimTest::AddCard(std::string name, int slot, CardKind kind, State state, Lock lock)
{
    if (simEnvironment_->simStarted_) throw std::logic_error("Prepare cards before Start");
    if(slot<0)throw std::invalid_argument("Invalid physical endpoint");
    if(slot>=CardCapacity())SkipCapability("UNSUPPORTED: controlled Legacy component supports two physical card resources");
    for (const auto &entry : simEnvironment_->simPrepared_) {
        if (entry.first.simName_ == name || entry.first.simPhysicalSlot_ == slot)
            throw std::invalid_argument("Duplicate test card name or physical resource");
    }
    Card card{std::move(name), slot, kind, "synthetic-card-" + std::to_string(slot)};
    simEnvironment_->simPrepared_.push_back({card, {state, lock}});
    return card;
}
Card SimTest::AddCard(std::string name, CardKind kind, State state, Lock lock)
{ return AddCard(std::move(name), static_cast<int>(simEnvironment_->simPrepared_.size()), kind, state, lock); }
int SimTest::CardCapacity() { return 2; } // Explicit capacity of this controlled Legacy slice.
Card SimTest::ExistingCard(int slot) {
    if(slot<0)throw std::invalid_argument("Negative card endpoint");
    if(slot>=CardCapacity())SkipCapability("UNSUPPORTED: query endpoint exceeds controlled Legacy resources");
    if(!simEnvironment_->simStarted_) simEnvironment_->Start(CardCapacity());
    simEnvironment_->simStarted_=true;
    simEnvironment_->Complete();
    const auto value=simEnvironment_->Observe().simCards_.at(slot);
    return {"existing-"+std::to_string(slot),slot,value.simKind_,value.simIccid_};
}
State SimTest::ReadCardState(const Card &card) { return simEnvironment_->Observe().simCards_.at(card.simPhysicalSlot_).simState_; }
void SimTest::Start()
{
    int slots = 1;
    for (const auto &entry : simEnvironment_->simPrepared_) slots = std::max(slots, entry.first.simPhysicalSlot_ + 1);
    simEnvironment_->Start(slots);
    simEnvironment_->simStarted_ = true;
    for (const auto &entry : simEnvironment_->simPrepared_)
        ChangeCard(entry.first, entry.second.first, entry.second.second);
}
void SimTest::ChangeCard(const Card &card, State state, Lock lock)
{
    simEnvironment_->Change(card.simPhysicalSlot_, {state,
        state == State::Absent ? CardKind::Unknown : card.simKind_,
        state == State::Absent ? "" : card.simIccid_, lock});
    simEnvironment_->simTrace_ += "card-event:" + Describe(simEnvironment_->Observe()) + "\n";
    RecordProperty("observations", simEnvironment_->simTrace_);
}
UnlockResult SimTest::UnlockPin(const Card &card, const std::string &pin)
{
    auto result = simEnvironment_->UnlockPin(card.simPhysicalSlot_, pin);
    // Success does not imply READY: request a separate device-status observation.
    simEnvironment_->NotifyAndComplete(card.simPhysicalSlot_);
    return result;
}
UnlockResult SimTest::UnlockPuk(const Card &card,const std::string &newPin,const std::string &puk)
{ auto result=simEnvironment_->UnlockPuk(card.simPhysicalSlot_,newPin,puk);simEnvironment_->NotifyAndComplete(card.simPhysicalSlot_);return result; }
void SimTest::ExpectReadableCard(const Card &card)
{
    const auto actual=simEnvironment_->Observe().simCards_.at(card.simPhysicalSlot_);
    // UNKNOWN/NOT_READY do not determine ICC presence; do not manufacture a
    // status-change event just to make a read-only query look initialized.
    if(actual.simState_==State::Absent)EXPECT_FALSE(actual.simPresent_);
    if(actual.simState_==State::Ready || actual.simState_==State::Locked)EXPECT_TRUE(actual.simPresent_);
}
void SimTest::ExpectCardState(const Card &card, State state)
{
    const auto actual = simEnvironment_->Observe().simCards_.at(card.simPhysicalSlot_);
    EXPECT_EQ(actual.simSlot_, card.simPhysicalSlot_);
    if(state!=State::Unknown)EXPECT_EQ(actual.simPresent_, state != State::Absent);
    EXPECT_EQ(actual.simState_, state);
    EXPECT_EQ(actual.simKind_, state == State::Absent ? CardKind::Unknown : card.simKind_);
}
void SimTest::ExpectStateNotification(const Card &card, State state, Lock lock)
{
    const auto events = simEnvironment_->Notifications();
    bool found = false;
    for (size_t i = simEnvironment_->simNotificationStarts_.at(card.simPhysicalSlot_); i < events.size(); ++i) {
        const auto &event = events[i];
        if (event.simSlot_ == card.simPhysicalSlot_ && event.simState_ == state && event.simReason_ == lock) found = true;
    }
    EXPECT_TRUE(found) << "Missing actual production state notification for " << card.simName_;
}
void StateProtocol::Start(int slots) { if(slots>simTest_.CardCapacity())SkipCapability("UNSUPPORTED: requested controlled endpoints exceed the Legacy material");simTest_.simEnvironment_->Start(slots); }
void StateProtocol::StartWithRil(int slots, bool available) { if(slots>simTest_.CardCapacity())SkipCapability("UNSUPPORTED: requested controlled endpoints exceed the Legacy material");simTest_.simEnvironment_->StartWithRil(slots, available); }
void StateProtocol::Stop() { simTest_.simEnvironment_->Stop(); }
void StateProtocol::Recreate(bool available) { simTest_.simEnvironment_->Recreate(available); }
StateSnapshot StateProtocol::Observe() { return simTest_.simEnvironment_->Observe(); }
void StateProtocol::Settle() { simTest_.simEnvironment_->Settle(); }
void StateProtocol::Complete() { simTest_.simEnvironment_->Complete(); }
void StateProtocol::Change(int slot, DeviceCard card) { simTest_.simEnvironment_->Change(slot, std::move(card)); Observe("card-event"); }
UnlockResult StateProtocol::UnlockPin(int slot, const std::string &pin) { return simTest_.simEnvironment_->UnlockPin(slot, pin); }
UnlockResult StateProtocol::UnlockPuk(int slot, const std::string &pin, const std::string &puk)
{ return simTest_.simEnvironment_->UnlockPuk(slot, pin, puk); }
int StateProtocol::Refresh(int slot) { return simTest_.simEnvironment_->Refresh(slot); }
void StateProtocol::Observe(const char *step)
{
    simTrace_ += std::string(step) + ":" + Describe(Observe()) + "\n";
    testing::Test::RecordProperty("observations", simTrace_);
}

void StateProtocol::DeviceChange(int slot,DeviceCard card){simTest_.simEnvironment_->simOwnedDevice_.Change(slot,std::move(card));}
void StateProtocol::ChangeWhileStopped(int slot,DeviceCard card){
    if(!simTest_.simEnvironment_->simStates_.empty())throw std::logic_error("ChangeWhileStopped requires a stopped SUT");
    simTest_.simEnvironment_->simOwnedDevice_.BindNotify([](int){});DeviceChange(slot,std::move(card));
}
void StateProtocol::Notify(int slot){simTest_.simEnvironment_->simOwnedDevice_.Notify(slot);}
size_t StateProtocol::Pending(){return simTest_.simEnvironment_->simOwnedDevice_.Pending();}
size_t StateProtocol::RespondAll(bool error){return simTest_.simEnvironment_->simOwnedDevice_.RespondAll(error);}
size_t StateProtocol::RespondMatching(const std::function<bool(int,const DeviceCard &)> &match,bool error){return simTest_.simEnvironment_->simOwnedDevice_.RespondMatching(match,error);}
void StateProtocol::ReplayLast(){simTest_.simEnvironment_->simOwnedDevice_.ReplayLast();}
void StateProtocol::FailPin(bool fail){simTest_.simEnvironment_->simOwnedDevice_.FailPin(fail);}
void StateProtocol::NextStatus(StatusFault fault){simTest_.simEnvironment_->simOwnedFaults_.NextStatus(fault);}
void StateProtocol::NextPin(PinFault fault){simTest_.simEnvironment_->simOwnedFaults_.NextPin(fault);}
unsigned StateProtocol::StatusRevision(){return simTest_.simEnvironment_->simOwnedFaults_.StatusRevision();}
bool StateProtocol::AwaitStatusAfter(unsigned revision){return simTest_.simEnvironment_->simOwnedFaults_.AwaitStatusAfter(revision);}
bool StateProtocol::AwaitHeldPin(){return simTest_.simEnvironment_->simOwnedFaults_.AwaitHeldPin();}
void StateProtocol::ReleasePin(){simTest_.simEnvironment_->simOwnedFaults_.ReleasePin();}
void StateProtocol::SetPukRemaining(int remaining){simTest_.simEnvironment_->simOwnedFaults_.SetPukRemaining(remaining);}

StateCheckpoint StateProtocol::Checkpoint(int slot)
{
    auto &environment = *simTest_.simEnvironment_;
    const auto card = environment.Observe().simCards_.at(slot);
    const auto &state = environment.simStates_.at(slot);
    auto &observer = environment.simStateObservers_.at(slot);
    if (!observer) {
        observer = std::make_shared<StateChangeObserver>();
        state->RegisterCoreNotify(observer, RadioEvent::RADIO_SIM_STATE_CHANGE);
        state->RegisterCoreNotify(observer, RadioEvent::RADIO_CARD_TYPE_CHANGE);
    }
    std::lock_guard<std::mutex> guard(environment.simSpy_.simMutex_);
    std::vector<StateNotification> registry;
    for (const auto &notification : environment.simSpy_.simNotifications_) {
        if (notification.simSlot_ == slot) {
            registry.push_back(notification);
        }
    }
    return {card, static_cast<int>(state->GetSimIccStatus()), state->IsModemInitDone(),
        std::move(registry), observer->simStateCalls_.load(), observer->simTypeCalls_.load(),
        environment.simSpy_.simCommonEvents_, environment.simLastStatusRequests_.at(slot)};
}

int StateProtocol::NotifyMapping(int slot)
{
    return simTest_.simEnvironment_->simStates_.at(slot)->NotifySimSlotsMapping(slot);
}

void StateProtocol::SetSenseSwitch(int slot, bool active)
{
    simTest_.simEnvironment_->simStates_.at(slot)->SetInSenseSwitchPhase(active);
}

void StateProtocol::SpecifyIccid(int slot, std::string iccid)
{
    simTest_.simEnvironment_->simStates_.at(slot)->SetSpecifiedIccidBySlotId(iccid);
}

void StateProtocol::FailNextRegistryUpdate()
{
    auto &spy = simTest_.simEnvironment_->simSpy_;
    std::lock_guard<std::mutex> guard(spy.simMutex_);
    spy.simFailNextRegistryUpdate_ = true;
}

void StateProtocol::RadioUnavailable(int slot)
{
    auto owner = simTest_.simEnvironment_->simHandlers_.at({slot, RadioEvent::RADIO_STATE_CHANGED});
    auto state = std::make_shared<OHOS::Telephony::Int32Parcel>();
    state->data = ModemPowerState::CORE_SERVICE_POWER_NOT_AVAILABLE;
    Deliver(owner, RadioEvent::RADIO_STATE_CHANGED, state);
}

void SimTest::StartPrimary(const Card &){SkipCapability("UNSUPPORTED: Primary requires the real Core/Manager/Controller material");}
int SimTest::SelectPrimary(const Card &){SkipCapability("UNSUPPORTED: Primary requires the real Core/Manager/Controller material");}
void SimTest::ExpectPrimary(const Card &,const std::string &){SkipCapability("UNSUPPORTED: no Primary observation in this material");}
void SimTest::ExpectPrimaryChanged(const Card &){SkipCapability("UNSUPPORTED: no Primary notification boundary in this material");}
void SimTest::ExpectPrimaryResult(bool){SkipCapability("UNSUPPORTED: no Primary request in this material");}
void SimTest::ExpectPrimaryIdle(){SkipCapability("UNSUPPORTED: no Primary request in this material");}

int SimTest::ReadCapacity(){SkipCapability("UNSUPPORTED: initialization-free capacity measurement uses the count material");}
bool SimTest::ParameterBoundaryObserved(){SkipCapability("UNSUPPORTED: count-material parameter observation is not selected");}

}
