#include "watcher_boundary.h"
#include "runtime_include/ability_observer.h"
#include <mutex>
#include <map>
// Linux external runtime bridges. SIM/CoreManager/Controller implementations are production sources.
#include "sim_manager.h"
#include "network_state.h"
#include "pdp_profile_rdb_helper.h"
#include "telephony_data_helper.h"
#include "tel_event_handler.h"
#include "telephony_state_registry_client.h"
#include "parameter.h"
#include "parameters.h"
#include "config_policy_utils.h"
#include "ability_manager_client.h"
#include <stdexcept>
#include <codecvt>
#include <locale>
#include <iostream>
#include "ipc_skeleton.h"
#include "lifecycle/external_runner.h"
#include "initialization_trace.h"
#include "hisysevent.h"
#include "ims_core_service_client.h"
#include <mutex>
#include <condition_variable>
namespace Sim028Host {
namespace { thread_local std::function<void(const std::string &)> diagnosticObserver; }
void ObserveCallingThreadDiagnostics(std::function<void(const std::string &)> observer)
{
    diagnosticObserver = std::move(observer);
}
void Diagnostic(const std::string &name)
{
    if (diagnosticObserver) { diagnosticObserver(name); }
    std::cout << "DIAGNOSTIC " << name << '\n';
}
namespace { std::mutex initializationProbeMutex; std::function<void()> initializationProbe; }
void SetInitializationAccountProbe(std::function<void()> probe)
{
    std::lock_guard<std::mutex> lock(initializationProbeMutex);
    initializationProbe = std::move(probe);
}
void SignalInitializationAccountProbe()
{
    std::function<void()> probe;
    { std::lock_guard<std::mutex> lock(initializationProbeMutex); probe = initializationProbe; }
    if (probe) probe();
}
}
namespace OHOS {
// Original classes explicitly friend the platform singleton; normal constructors/destructors run.
template<> std::shared_ptr<Telephony::TelephonyDataHelper> DelayedSingleton<Telephony::TelephonyDataHelper>::GetInstance()
{
    static auto instance = std::shared_ptr<Telephony::TelephonyDataHelper>(new Telephony::TelephonyDataHelper,
        [](auto *p) { delete p; });
    return instance;
}
template<> std::shared_ptr<Telephony::PdpProfileRdbHelper> DelayedSingleton<Telephony::PdpProfileRdbHelper>::GetInstance()
{
    static auto instance = std::shared_ptr<Telephony::PdpProfileRdbHelper>(new Telephony::PdpProfileRdbHelper,
        [](auto *p) { delete p; });
    return instance;
}
// The locked-card Host fixture has no IMS application service or IPC transport.
template<> std::shared_ptr<Telephony::ImsCoreServiceClient>
DelayedSingleton<Telephony::ImsCoreServiceClient>::GetInstance()
{
    return nullptr;
}
int32_t Telephony::ImsCoreServiceClient::GetPhoneNumberFromIMPU(int32_t, std::string &)
{
    return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
}
int32_t IPCSkeleton::GetCallingUid() { return 1001; }
int32_t IPCSkeleton::GetCallingAppUid() { return 1001; }
int32_t IPCSkeleton::GetCallingPid() { return 101; }
SystemAbilityManagerClient &SystemAbilityManagerClient::GetInstance()
{ static SystemAbilityManagerClient instance; return instance; }
sptr<ISystemAbilityManager> SystemAbilityManagerClient::GetSystemAbilityManager()
{ static auto instance = sptr<ISystemAbilityManager>(new ISystemAbilityManager); return instance; }
sptr<IRemoteObject> ISystemAbilityManager::GetSystemAbility(int32_t id)
{
    if (id != TELEPHONY_CORE_SERVICE_SYS_ABILITY_ID) return nullptr;
    static auto token = sptr<IRemoteObject>(new IRemoteObject);
    return token; // Creator identity token only: no SA/Binder dispatch.
}
/**
 * @brief Register a listener only when the calling test supplies a local SA manager.
 * @param[in] id Platform ability identifier.
 * @param[in] listener Shared listener retained until removal or fixture cleanup.
 * @return Zero on registration, -1 when the platform is unavailable.
 */
int32_t ISystemAbilityManager::SubscribeSystemAbility(int32_t id, const sptr<ISystemAbilityStatusChange> &listener)
{
    auto *manager = Sim028Host::RecordingAbilityManager::g_simRecorder_;
    if (!manager || !listener) {
        return -1;
    }
    manager->simListeners_[id] = listener;
    return 0;
}

/**
 * @brief Release the calling test's matching SA registration.
 * @param[in] id Platform ability identifier.
 * @param[in] listener Listener identity used at registration.
 * @return Zero on removal, -1 when no matching subscription exists.
 */
int32_t ISystemAbilityManager::UnSubscribeSystemAbility(int32_t id, const sptr<ISystemAbilityStatusChange> &listener)
{
    auto *manager = Sim028Host::RecordingAbilityManager::g_simRecorder_;
    if (!manager) {
        return -1;
    }
    auto entry = manager->simListeners_.find(id);
    if (entry == manager->simListeners_.end() || entry->second != listener) {
        return -1;
    }
    manager->simListeners_.erase(entry);
    return 0;
}
namespace AppExecFwk {
std::shared_ptr<EventRunner> EventRunner::Create(const std::string &, ThreadMode)
{ return std::make_shared<EventRunner>(); }
namespace {
struct RunnerRuntime {
    std::mutex simMutex_;
    std::condition_variable simChanged_;
    Sim028Host::RunnerState simState_ = Sim028Host::RunnerState::Stopped;
    std::unique_ptr<ffrt::queue> simQueue_;
    std::map<std::pair<const EventHandler *,std::string>,std::vector<ffrt::task_handle>> simNamedTasks_;
};
RunnerRuntime &Runtime() { static RunnerRuntime runtime; return runtime; }
thread_local bool onExternalRunner = false;
bool SubmitExternal(std::function<void()> task, int64_t delay, const EventHandler *owner=nullptr, const std::string &name="")
{
    auto &runtime = Runtime();
    std::lock_guard<std::mutex> lock(runtime.simMutex_);
    if (runtime.simState_ != Sim028Host::RunnerState::Running) return false;
    if (!runtime.simQueue_) runtime.simQueue_ = std::make_unique<ffrt::queue>("sim028-platform-runner");
    auto handle=runtime.simQueue_->submit_h([task = std::move(task)] {
        struct Guard {
            Guard() { onExternalRunner = true; }
            ~Guard() { onExternalRunner = false; }
        } guard;
        task();
    }, ffrt::task_attr().delay(delay * 1000));
    if(owner)runtime.simNamedTasks_[{owner,name}].push_back(handle);
    return true;
}
}
bool StartSim028ExternalRunner()
{
    auto &runtime = Runtime();
    std::lock_guard<std::mutex> lock(runtime.simMutex_);
    if (runtime.simState_ == Sim028Host::RunnerState::Stopping) return false;
    runtime.simState_ = Sim028Host::RunnerState::Running;
    return true;
}
Sim028Host::RunnerState Sim028ExternalRunnerState()
{
    auto &runtime = Runtime();
    std::lock_guard<std::mutex> lock(runtime.simMutex_);
    return runtime.simState_;
}
bool StopSim028ExternalRunner()
{
    // Synchronous shutdown belongs to the owning/control thread. A callback
    // cannot join its own worker; fail explicitly without changing the state.
    if (onExternalRunner) return false;
    auto &runtime = Runtime();
    std::unique_ptr<ffrt::queue> retiring;
    {
        std::unique_lock<std::mutex> lock(runtime.simMutex_);
        runtime.simChanged_.wait(lock, [&] { return runtime.simState_ != Sim028Host::RunnerState::Stopping; });
        if (runtime.simState_ == Sim028Host::RunnerState::Stopped) return true;
        runtime.simState_ = Sim028Host::RunnerState::Stopping;
        retiring = std::move(runtime.simQueue_);
        runtime.simNamedTasks_.clear();
    }
    // Cancel queued work and join in-flight work normally. No admission lock
    // is held while callbacks complete, including callbacks attempting a post.
    retiring.reset();
    {
        std::lock_guard<std::mutex> lock(runtime.simMutex_);
        runtime.simState_ = Sim028Host::RunnerState::Stopped;
    }
    runtime.simChanged_.notify_all();
    return true;
}
bool EventHandler::SendEvent(InnerEvent::Pointer &event, int64_t delay, EventQueue::Priority priority)
{
    if (auto tel = std::dynamic_pointer_cast<Telephony::TelEventHandler>(shared_from_this()))
        return tel->SendEvent(event, delay, priority);
    if (!event) return false;
    std::weak_ptr<EventHandler> owner = shared_from_this();
    auto envelope = std::make_shared<InnerEvent::Pointer>(std::move(event));
    return SubmitExternal([owner, envelope] { if (auto target = owner.lock()) target->ProcessEvent(*envelope); }, delay);
}
bool EventHandler::PostTask(const std::function<void()> &task, const std::string &name, int64_t delay)
{ return SubmitExternal(task, delay, this, name); }
void EventHandler::RemoveTask(const std::string &name)
{
    auto &runtime=Runtime();std::lock_guard<std::mutex> lock(runtime.simMutex_);
    auto it=runtime.simNamedTasks_.find({this,name});if(it==runtime.simNamedTasks_.end())return;
    if(runtime.simQueue_)for(auto &task:it->second)runtime.simQueue_->cancel(task);
    runtime.simNamedTasks_.erase(it);
}
bool Configuration::AddItem(const std::string &, const std::string &) { return false; }
int32_t AppMgrClient::UpdateConfiguration(const Configuration &) { return -1; }
}
namespace Telephony {
TelephonyStateRegistryClient::TelephonyStateRegistryClient() = default;
TelephonyStateRegistryClient::~TelephonyStateRegistryClient() = default;
int32_t TelephonyStateRegistryClient::UpdateSimState(int32_t, CardType, SimState, LockReason)
{ return -1; }
int32_t TelephonyStateRegistryClient::UpdateIccAccount()
{
    Sim028Host::SignalInitializationAccountProbe();
    Sim028Host::Diagnostic("ACCOUNT_NOTIFY");
    // The Host SA boundary exposes no state-registry SA. Match this checkout's
    // real client GetProxy()==nullptr path, rather than fabricating delivery.
    std::cout << "REGISTRY_UNAVAILABLE code=" << TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL << '\n';
    return TELEPHONY_ERR_IPC_CONNECT_STUB_FAIL;
}
int32_t TelephonyStateRegistryClient::UpdateCfuIndicator(int32_t, bool) { return -1; }
int32_t TelephonyStateRegistryClient::UpdateVoiceMailMsgIndicator(int32_t, bool) { return -1; }
}
namespace system {
std::string GetParameter(const std::string &key, const std::string &fallback)
{
    char value[256] = {};
    int result = ::GetParameter(key.c_str(), fallback.c_str(), value, sizeof(value));
    return result < 0 ? fallback : std::string(value);
}
bool GetBoolParameter(const std::string &key, bool fallback)
{
    auto value = GetParameter(key, fallback ? "true" : "false");
    return value == "true" || value == "1" || value == "yes" || value == "on" || value == "y";
}
bool SetParameter(const std::string &key, const std::string &value)
{ return ::SetParameter(key.c_str(), value.c_str()) == 0; }
template<> int GetIntParameter<int>(const std::string &key, int fallback, int minimum, int maximum)
{
    int value;
    if (!StrToInt(GetParameter(key, ""), value) || value < minimum || value > maximum) return fallback;
    return value;
}
}
namespace AAFwk {
std::shared_ptr<AbilityManagerClient> AbilityManagerClient::GetInstance()
{ static auto instance = std::make_shared<AbilityManagerClient>(); return instance; }
int32_t AbilityManagerClient::StartExtensionAbility(const Want &, sptr<IRemoteObject>, int,
    AppExecFwk::ExtensionAbilityType) { return -1; }
}
}
extern "C" int32_t GetIntParameter(const char *key, int32_t fallback)
{ return OHOS::system::GetIntParameter<int>(key, fallback); }
namespace {
std::mutex watcherMutex;
bool watcherEnabled = false, watcherRemoveFailure = false;
int watcherRegisterFailure = -1;
struct WatchRecord { std::string simKey_; ParameterChgPtr simFn_; void *simContext_; };
std::vector<WatchRecord> watcherRecords;
}
namespace Sim028Host {
void EnableWatchBoundary(bool enabled) {
    std::lock_guard<std::mutex> lock(watcherMutex);
    if (!enabled && !watcherRecords.empty()) throw std::logic_error("ACTIVE_PARAMETER_WATCHERS");
    watcherEnabled=enabled; watcherRemoveFailure=false; watcherRegisterFailure=-1;
}
void FailWatcherRegistration(int slot) { std::lock_guard<std::mutex> lock(watcherMutex);watcherRegisterFailure=slot; }
void FailWatcherRemoval(bool fail) {std::lock_guard<std::mutex> lock(watcherMutex);watcherRemoveFailure=fail;}
unsigned ActiveWatchers() {std::lock_guard<std::mutex> lock(watcherMutex);return watcherRecords.size();}
std::vector<WatchedCallback> WatchCallbacks() {
    std::lock_guard<std::mutex> lock(watcherMutex);std::vector<WatchedCallback> result;
    for(auto r:watcherRecords)result.push_back({r.simKey_,[r]{r.simFn_(r.simKey_.c_str(),"0",r.simContext_);}});
    return result;
}
}
extern "C" int WatchParameter(const char *key, ParameterChgPtr fn, void *context) {
    std::lock_guard<std::mutex> lock(watcherMutex);
    if(!watcherEnabled || (watcherRegisterFailure>=0 && std::string(key).back()=='0'+watcherRegisterFailure))return -1;
    watcherRecords.push_back({key,fn,context});return 0;
}
extern "C" int RemoveParameterWatcher(const char *key, ParameterChgPtr fn, void *context) {
    std::lock_guard<std::mutex> lock(watcherMutex);
    if(!watcherEnabled || watcherRemoveFailure)return -1;
    auto it=std::find_if(watcherRecords.begin(),watcherRecords.end(),[&](const auto &r){
        return r.simKey_==key && r.simFn_==fn && r.simContext_==context;
    });
    if(it==watcherRecords.end())return -1;
    watcherRecords.erase(it);return 0;
}
extern "C" CfgFiles *GetCfgFilesEx(const char *, int, const char *) { return nullptr; }
extern "C" void FreeCfgFiles(CfgFiles *) {}
// Serialization is not reached by this business slice. Fail explicitly if it is.
namespace OHOS {
#define UNSUPPORTED_PARCEL(ret, method, args) ret Parcel::method args { throw std::logic_error("Host Parcel: " #method " unsupported"); }
UNSUPPORTED_PARCEL(bool, WriteInt32, (int32_t))
UNSUPPORTED_PARCEL(bool, ReadInt32, (int32_t &))
UNSUPPORTED_PARCEL(int32_t, ReadInt32, ())
UNSUPPORTED_PARCEL(bool, WriteInt64, (int64_t))
UNSUPPORTED_PARCEL(int64_t, ReadInt64, ())
UNSUPPORTED_PARCEL(bool, WriteBool, (bool))
UNSUPPORTED_PARCEL(bool, ReadBool, (bool &))
UNSUPPORTED_PARCEL(bool, ReadBool, ())
UNSUPPORTED_PARCEL(bool, WriteString, (const std::string &))
UNSUPPORTED_PARCEL(std::string, ReadString, ())
UNSUPPORTED_PARCEL(bool, ReadString, (std::string &))
UNSUPPORTED_PARCEL(bool, WriteString16, (const std::u16string &))
UNSUPPORTED_PARCEL(std::u16string, ReadString16, ())
UNSUPPORTED_PARCEL(bool, ReadString16, (std::u16string &))
UNSUPPORTED_PARCEL(bool, WriteStringVector, (const std::vector<std::string> &))
UNSUPPORTED_PARCEL(bool, ReadStringVector, (std::vector<std::string> *))
UNSUPPORTED_PARCEL(bool, WriteInt32Vector, (const std::vector<int32_t> &))
UNSUPPORTED_PARCEL(bool, ReadInt32Vector, (std::vector<int32_t> *))
UNSUPPORTED_PARCEL(bool, WriteInt64Vector, (const std::vector<int64_t> &))
UNSUPPORTED_PARCEL(bool, ReadInt64Vector, (std::vector<int64_t> *))
#undef UNSUPPORTED_PARCEL
}

namespace Sim028Host {
bool StartExternalRunner() { return OHOS::AppExecFwk::StartSim028ExternalRunner(); }
bool StopExternalRunner() { return OHOS::AppExecFwk::StopSim028ExternalRunner(); }
RunnerState ExternalRunnerState() { return OHOS::AppExecFwk::Sim028ExternalRunnerState(); }
}

namespace Sim028Host {
__attribute__((noinline)) void LifecycleCheckpoint(const char *stage,
    OHOS::Telephony::SimManager *manager, OHOS::Telephony::ITelRilManager *ril)
{
    std::cout << "LIFE_CHECKPOINT stage=" << stage << " manager=" << manager << " ril=" << ril << '\n';
}
}

// GetSimEons is linked to test its closed admission path after Stop. Live
// network-state acquisition is outside this Host slice and must fail closed.
namespace OHOS::Telephony {
NrState NetworkState::GetNrState() const
{
    throw std::logic_error("Host live network-state query unsupported");
}
}
