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

// Product functions that Legacy sources refer to and that the Host does not implement. No Host case calls them.
//
// Full LTO used to delete the unused references, at the price of relinking a whole program for every changed line.
// The default build keeps them, so each Legacy program links the groups that it lacks (host/BUILD.gn). A call is a
// wrong assumption of a case about the Host: it ends the program and names the function instead of answering.
//
// Entries are linker names, because these classes cannot be defined here without their own dependencies. A name
// carries the complete signature: a changed declaration or a new reference fails the link. Read them with c++filt.
// Definitions are strong on purpose, so a function that the Host implements one day cannot be hidden by its entry.
// Target programs must not link this file; host_build_contract.py checks that.
#include <cstdio>
#include <cstdlib>
#include <cxxabi.h>

namespace {
/**
 * @brief Ends the test program because a case reached a product function without a Host implementation.
 * @param[in] symbol Linker name of the function; its readable form goes to the case log.
 */
[[noreturn]] void AbortInAbsentFunction(const char *symbol)
{
    int status = 0;
    const char *readable = abi::__cxa_demangle(symbol, nullptr, nullptr, &status);
    std::fprintf(stderr, "ABSENT_PRODUCT_FUNCTION %s: called, but the Host does not implement it\n",
        status == 0 && readable != nullptr ? readable : symbol);
    std::fflush(stderr);
    std::abort();
}
} // namespace

// Only a macro can give a function the linker name of a class member that this file does not declare.
#define ABSENT_FUNCTION_NAMED(symbol, line)                                        \
    extern "C" [[noreturn]] void AbsentProductFunction##line() __asm__(symbol);    \
    void AbsentProductFunction##line()                                             \
    {                                                                              \
        AbortInAbsentFunction(symbol);                                             \
    }
#define ABSENT_FUNCTION_AT(symbol, line) ABSENT_FUNCTION_NAMED(symbol, line)
#define ABSENT_FUNCTION(symbol) ABSENT_FUNCTION_AT(symbol, __LINE__)

#ifdef ABSENT_RIL_PARCEL
// Serialization of radio messages. The Host radio stand-in passes the objects themselves.
ABSENT_FUNCTION("_ZN4OHOS9Telephony10BaseParcel5WriteERNS_6ParcelERKi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony16TelRilBaseParcel12ReadBaseBoolERNS_6ParcelERb")
ABSENT_FUNCTION("_ZN4OHOS9Telephony16TelRilBaseParcel13ReadBaseInt32ERNS_6ParcelERi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony16TelRilBaseParcel13ReadBaseInt64ERNS_6ParcelERl")
ABSENT_FUNCTION("_ZN4OHOS9Telephony16TelRilBaseParcel14ReadBaseStringERNS_6ParcelERNSt7__cxx1112basic_stringIcSt11cha"
    "r_traitsIcESaIcEEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony16TelRilBaseParcel13ReadBaseUint8ERNS_6ParcelERh")
ABSENT_FUNCTION("_ZNK4OHOS9Telephony16TelRilBaseParcel12StringStreamB5cxx11Ev")
ABSENT_FUNCTION("_ZNK4OHOS9Telephony16TelRilBaseParcel6StringB5cxx11Ev")
ABSENT_FUNCTION("_ZNK4OHOS9Telephony16TelRilBaseParcel13WriteBaseBoolERNS_6ParcelEb")
ABSENT_FUNCTION("_ZNK4OHOS9Telephony16TelRilBaseParcel14WriteBaseInt32ERNS_6ParcelEi")
ABSENT_FUNCTION("_ZNK4OHOS9Telephony16TelRilBaseParcel14WriteBaseInt64ERNS_6ParcelEl")
ABSENT_FUNCTION("_ZNK4OHOS9Telephony16TelRilBaseParcel15WriteBaseStringERNS_6ParcelENSt7__cxx1112basic_stringIcSt11ch"
    "ar_traitsIcESaIcEEE")
ABSENT_FUNCTION("_ZNK4OHOS9Telephony16TelRilBaseParcel14WriteBaseUint8ERNS_6ParcelEh")
#endif // ABSENT_RIL_PARCEL

#ifdef ABSENT_PARCEL_WRITE
// Serialization of results for a remote caller. Host callers read the objects themselves.
ABSENT_FUNCTION("_ZN4OHOS6Parcel9WriteBoolEb")
ABSENT_FUNCTION("_ZN4OHOS6Parcel10WriteInt32Ei")
ABSENT_FUNCTION("_ZN4OHOS6Parcel11WriteStringERKNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEEE")
ABSENT_FUNCTION("_ZN4OHOS6Parcel13WriteString16ERKNSt7__cxx1112basic_stringIDsSt11char_traitsIDsESaIDsEEE")
#endif // ABSENT_PARCEL_WRITE

#ifdef ABSENT_EVENT_TASK
// Event runners and posted tasks of an initialized Core service.
ABSENT_FUNCTION("_ZN4OHOS10AppExecFwk12EventHandler8PostTaskERKSt8functionIFvvEERKNSt7__cxx1112basic_stringIcSt11char"
    "_traitsIcESaIcEEEl")
ABSENT_FUNCTION("_ZN4OHOS10AppExecFwk11EventRunner6CreateERKNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEEENS0_1"
    "0ThreadModeE")
#endif // ABSENT_EVENT_TASK

#ifdef ABSENT_EVENT_HANDLER
// Event handler of an initialized Core service, for a program without the Host scheduler.
ABSENT_FUNCTION("_ZN4OHOS10AppExecFwk12EventHandlerC1ERKSt10shared_ptrINS0_11EventRunnerEE")
#endif // ABSENT_EVENT_HANDLER

#ifdef ABSENT_PLATFORM_SERVICE
// System accounts, stored profiles and the state registry behind paths that no Host case takes.
ABSENT_FUNCTION("_ZN4OHOS10AppExecFwk23OsAccountManagerWrapper23QueryActiveOsAccountIdsERSt6vectorIiSaIiEE")
ABSENT_FUNCTION("_ZN4OHOS16DelayedSingletonINS_10AppExecFwk23OsAccountManagerWrapperEE11GetInstanceEv")
ABSENT_FUNCTION("_ZN4OHOS16DelayedSingletonINS_9Telephony14TelProfileUtilEE11GetInstanceEv")
ABSENT_FUNCTION("_ZN4OHOS6Parcel19WriteString16VectorERKSt6vectorINSt7__cxx1112basic_stringIDsSt11char_traitsIDsESaID"
    "sEEESaIS7_EE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14TelProfileUtil12ObtainStringERKNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIc"
    "EEES9_")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14TelProfileUtil10SaveStringERKNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE"
    "ES9_")
ABSENT_FUNCTION("_ZN4OHOS9Telephony28TelephonyStateRegistryClient20UpdateSimActiveStateEib")
#endif // ABSENT_PLATFORM_SERVICE

#ifdef ABSENT_REMOTE_OBJECT
// Remote objects of registered observers and their death notices.
ABSENT_FUNCTION("_ZN4OHOS13IRemoteBroker8AsObjectEv")
ABSENT_FUNCTION("_ZN4OHOS13IRemoteObject17AddDeathRecipientERKNS_4sptrINS0_14DeathRecipientEEE")
#endif // ABSENT_REMOTE_OBJECT

#ifdef ABSENT_PERMISSION
// Permission check, for a program without the Host permission model.
ABSENT_FUNCTION("_ZN4OHOS9Telephony19TelephonyPermission15CheckPermissionERKNSt7__cxx1112basic_stringIcSt11char_trait"
    "sIcESaIcEEE")
#endif // ABSENT_PERMISSION

#ifdef ABSENT_SIM_GRAPH
// Collaborators of SimManager. These programs link the manager alone and never initialize it.
ABSENT_FUNCTION("_ZN4OHOS9Telephony21CardFileDetectManagerC1ESt8weak_ptrINS0_18MultiSimControllerEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony21CardFileDetectManager17GetAllSimCardInfoERSt6vectorINS0_11SimCardInfoESaIS3_EE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony21CardFileDetectManager22SaveCardFileDetectDataERKNS0_18CardFileDetectDataE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony21CardFileDetectManagerD1Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony25IccDiallingNumbersManager21AddIccDiallingNumbersEiRKSt10shared_ptrINS0_19Diallin"
    "gNumbersInfoEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony25IccDiallingNumbersManager14CreateInstanceESt8weak_ptrINS0_14SimFileManagerEESt10"
    "shared_ptrINS0_15SimStateManagerEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony25IccDiallingNumbersManager21DelIccDiallingNumbersEiRKSt10shared_ptrINS0_19Diallin"
    "gNumbersInfoEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony25IccDiallingNumbersManager4InitEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony25IccDiallingNumbersManager23QueryIccDiallingNumbersEiRSt6vectorISt10shared_ptrINS"
    "0_19DiallingNumbersInfoEESaIS5_EE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony25IccDiallingNumbersManager24UpdateIccDiallingNumbersEiRKSt10shared_ptrINS0_19Dial"
    "lingNumbersInfoEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController16AddExtraManagersESt10shared_ptrINS0_15SimStateManagerEES2_IN"
    "S0_14SimFileManagerEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController27CheckIfNeedSwitchMainSlotIdEb")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController13ClearSimLabelENS0_7SimTypeE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController27GetActiveSimAccountInfoListEbRSt6vectorINS0_14IccAccountInfo"
    "ESaIS3_EE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController24GetAllSimAccountInfoListEbRSt6vectorINS0_14IccAccountInfoESa"
    "IS3_EE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController28GetDefaultCellularDataSlotIdEv")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController25GetDefaultMainSlotByIccIdEv")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController19GetDefaultSmsSlotIdEv")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController21GetDefaultVoiceSlotIdEv")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController16GetPrimarySlotIdEv")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController16GetRadioProtocolEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController31GetRadioProtocolSlotIdByModemIdEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController20GetRadioProtocolTechEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController11GetShowNameEiRNSt7__cxx1112basic_stringIDsSt11char_traitsIDs"
    "ESaIDsEEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController13GetShowNumberEiRNSt7__cxx1112basic_stringIDsSt11char_traitsI"
    "DsESaIDsEEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController17GetSimAccountInfoEibRNS0_14IccAccountInfoE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController11GetSimLabelEiRNS0_8SimLabelE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController21GetSimTelephoneNumberEiRNSt7__cxx1112basic_stringIDsSt11char"
    "_traitsIDsESaIDsEEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController9GetSlotIdEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController4InitEv")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController14InsertEsimDataERKNSt7__cxx1112basic_stringIcSt11char_traitsI"
    "cESaIcEEEiS9_")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController16IsDataShareErrorEv")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController6IsEsimEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController24IsSetActiveSimInProgressEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController11IsSimActiveEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimControllerC1ESt10shared_ptrINS0_14ITelRilManagerEESt6vectorIS2_INS0_15Si"
    "mStateManagerEESaIS7_EES5_IS2_INS0_14SimFileManagerEESaISB_EE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController14QueryImsSwitchEiRi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController19ResetDataShareErrorEv")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController13SaveImsSwitchEii")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController17SavePrimarySlotIdEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController12SetActiveSimEiib")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController21SetActiveSimSatelliteEiib")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController28SetDefaultCellularDataSlotIdEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController19SetDefaultSmsSlotIdEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController21SetDefaultVoiceSlotIdEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController16SetPrimarySlotIdEib")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController11SetShowNameEiNSt7__cxx1112basic_stringIDsSt11char_traitsIDsE"
    "SaIDsEEEb")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController13SetShowNumberEiNSt7__cxx1112basic_stringIDsSt11char_traitsID"
    "sESaIDsEEEb")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController16SetSimLabelIndexEii")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController23SetSimLabelIndexByIccIdERKNSt7__cxx1112basic_stringIcSt11cha"
    "r_traitsIcESaIcEEEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController16SetSimManagerPtrESt8weak_ptrINS0_10SimManagerEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController22SetTargetPrimarySlotIdEbi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController16SwapM0M2SimCardsEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController21UpdateDBActiveByIccIdENSt7__cxx1112basic_stringIcSt11char_tr"
    "aitsIcESaIcEEEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController16UpdateEsimOpNameERKNSt7__cxx1112basic_stringIcSt11char_trait"
    "sIcESaIcEEES9_")
ABSENT_FUNCTION("_ZN4OHOS9Telephony18MultiSimController16UpdateSimPresentEib")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15MultiSimMonitor16AddExtraManagersESt10shared_ptrINS0_15SimStateManagerEES2_INS0_"
    "14SimFileManagerEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15MultiSimMonitor4InitEv")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15MultiSimMonitor12IsVSimSlotIdEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15MultiSimMonitorC1ERKSt10shared_ptrINS0_18MultiSimControllerEESt6vectorIS2_INS0_1"
    "5SimStateManagerEESaIS9_EES7_ISt8weak_ptrINS0_14SimFileManagerEESaISE_EE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15MultiSimMonitor23NotifySimAccountChangedEv")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15MultiSimMonitor27NotifySimActiveStateChangedEib")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15MultiSimMonitor18RegisterCoreNotifyEiRKSt10shared_ptrINS_10AppExecFwk12EventHand"
    "lerEEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15MultiSimMonitor26RegisterSimAccountCallbackEiRKNS_4sptrINS0_18SimAccountCallback"
    "EEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15MultiSimMonitor19ResetSimLoadAccountEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15MultiSimMonitor20UnRegisterCoreNotifyERKSt10shared_ptrINS_10AppExecFwk12EventHan"
    "dlerEEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15MultiSimMonitor28UnregisterSimAccountCallbackERKNS_4sptrINS0_18SimAccountCallbac"
    "kEEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony24OperatorConfigHisyseventC1Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony17SimAccountManager18GetOperatorConfigsEiRNS0_14OperatorConfigE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony17SimAccountManager27GetOverseasCarrierBySimInfoB5cxx11ERKNS0_11SimCardInfoE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony17SimAccountManager21HasOperatorPrivilegesEiRb")
ABSENT_FUNCTION("_ZN4OHOS9Telephony17SimAccountManager4InitEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony17SimAccountManagerC1ESt10shared_ptrINS0_14ITelRilManagerEES2_INS0_15SimStateManag"
    "erEES2_INS0_14SimFileManagerEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony17SimAccountManager20UpdateImsCapFromChipEiRKNS0_14ImsCapFromChipE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony17SimAccountManager21UpdateOperatorConfigsEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony17SimAccountManagerD1Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager14CreateInstanceESt8weak_ptrINS0_14ITelRilManagerEES2_INS0_15SimSt"
    "ateManagerEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager10GetEhPlmnsB5cxx11Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager7GetIMSIB5cxx11Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager23GetISOCountryCodeForSimB5cxx11Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager23GetLocaleFromDefaultSimB5cxx11Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager11GetOpKeyExtB5cxx11Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager8GetOpKeyB5cxx11Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager9GetOpNameB5cxx11Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager10GetSimEonsERKNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE"
    "Eib")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager10GetSimGid1B5cxx11Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager10GetSimGid2B5cxx11Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager11GetSimIccIdB5cxx11Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager9GetSimIstB5cxx11Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager21GetSimOperatorNumericB5cxx11Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager9GetSimSpnB5cxx11Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager26GetSimTeleNumberIdentifierB5cxx11Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager12GetSpdiPlmnsB5cxx11Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager17GetVoiceMailCountEv")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager22GetVoiceMailIdentifierB5cxx11Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager18GetVoiceMailNumberB5cxx11Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager4InitEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager11IsCTSimCardEv")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager18ObtainSpnConditionEbRKNSt7__cxx1112basic_stringIcSt11char_traits"
    "IcESaIcEEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager18RegisterCoreNotifyERKSt10shared_ptrINS_10AppExecFwk12EventHandle"
    "rEEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager22SetVoiceCallForwardingEbRKNSt7__cxx1112basic_stringIcSt11char_tr"
    "aitsIcESaIcEEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager17SetVoiceMailCountEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony14SimFileManager16SetVoiceMailInfoERKNSt7__cxx1112basic_stringIDsSt11char_traitsID"
    "sESaIDsEEES9_")
ABSENT_FUNCTION("_ZN4OHOS9Telephony13SimSmsManager11AddSmsToIccEiRNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE"
    "ES8_")
ABSENT_FUNCTION("_ZN4OHOS9Telephony13SimSmsManager9DelSmsIccEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony13SimSmsManager4InitEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony13SimSmsManager17ObtainAllSmsOfIccB5cxx11Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony13SimSmsManagerC1ESt10shared_ptrINS0_14ITelRilManagerEES2_INS0_14SimFileManagerEES"
    "2_INS0_15SimStateManagerEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony13SimSmsManager12UpdateSmsIccEiiRNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIc"
    "EEES8_")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager8AlterPinEiRKNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEEE"
    "S9_RNS0_18LockStatusResponseE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager9AlterPin2EiRKNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE"
    "ES9_RNS0_18LockStatusResponseE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager11GetCardTypeEv")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager12GetLockStateEiNS0_8LockTypeERNS0_9LockStateE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager8GetSimIOEiNS0_16SimIoRequestInfoERNS0_25SimAuthenticationRespons"
    "eE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager15GetSimIccStatusEv")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager11GetSimStateEv")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager10HasSimCardEv")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager4InitEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager15IsModemInitDoneEv")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager21NotifySimSlotsMappingEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager15RefreshSimStateEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager18RegisterCoreNotifyERKSt10shared_ptrINS_10AppExecFwk12EventHandl"
    "erEEi")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager26SendSimMatchedOperatorInfoEiiRKNSt7__cxx1112basic_stringIcSt11c"
    "har_traitsIcESaIcEEES9_")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager15SetIccCardStateEii")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager12SetLockStateEiRKNS0_8LockInfoERNS0_18LockStatusResponseE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager12SetModemInitEb")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager25SetSpecifiedIccidBySlotIdERNSt7__cxx1112basic_stringIcSt11char_"
    "traitsIcESaIcEEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager17SimAuthenticationEiNS0_8AuthTypeERKNSt7__cxx1112basic_stringIcS"
    "t11char_traitsIcESaIcEEERNS0_25SimAuthenticationResponseE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManagerC1ESt10shared_ptrINS0_14ITelRilManagerEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager9UnlockPinEiRKNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE"
    "ERNS0_18LockStatusResponseE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager10UnlockPin2EiRKNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIc"
    "EEERNS0_18LockStatusResponseE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager9UnlockPukEiRKNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE"
    "ES9_RNS0_18LockStatusResponseE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager10UnlockPuk2EiRKNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIc"
    "EEES9_RNS0_18LockStatusResponseE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManager13UnlockSimLockEiRKNS0_13PersoLockInfoERNS0_18LockStatusResponseE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony15SimStateManagerD1Ev")
ABSENT_FUNCTION("_ZN4OHOS9Telephony10StkManager4InitEi")
ABSENT_FUNCTION("_ZNK4OHOS9Telephony10StkManager26SendCallSetupRequestResultEib")
ABSENT_FUNCTION("_ZNK4OHOS9Telephony10StkManager15SendEnvelopeCmdEiRKNSt7__cxx1112basic_stringIcSt11char_traitsIcESaI"
    "cEEE")
ABSENT_FUNCTION("_ZNK4OHOS9Telephony10StkManager23SendTerminalResponseCmdEiRKNSt7__cxx1112basic_stringIcSt11char_trai"
    "tsIcESaIcEEE")
ABSENT_FUNCTION("_ZN4OHOS9Telephony10StkManagerC1ESt10shared_ptrINS0_14ITelRilManagerEES2_INS0_15SimStateManagerEE")
#endif // ABSENT_SIM_GRAPH
