#!/usr/bin/env python3
"""Require positive production execution evidence for the migrated state slice."""
import argparse
import json
from pathlib import Path
import subprocess

REQUIRED = {
    'SimStateManager': ['Init', 'GetSimState', 'HasSimCard', 'UnlockPin', 'UnlockPuk', 'RefreshSimState'],
    'SimStateHandle': ['ProcessEvent', 'GetSimCardData', 'ProcessIccCardState', 'SimStateEscape', 'GetUnlockResult'],
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--slice', choices=['state','primary','query','upstream','target-adapter','target-topology','target-primary-b','target-formal-primary-b','target-formal-usesThreePhaseProtocol','target-ef-refresh','target-unlock-pin','legacy-data','target-data','legacy-voice-sms','target-voice-sms','legacy-account-metadata','target-account-metadata','legacy-ims-preference','target-ims-preference','legacy-show-number','target-show-number'], default='state')
    parser.add_argument('--binary', required=True, type=Path)
    parser.add_argument('--profiles', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    profiles = sorted(args.profiles.glob('*.profraw'))
    if not profiles:
        parser.error('No execution profiles')
    args.output.mkdir(parents=True, exist_ok=True)
    merged = args.output / 'execution.profdata'
    subprocess.run(['llvm-profdata', 'merge', '-sparse', *map(str, profiles), '-o', str(merged)], check=True)
    raw = subprocess.check_output(['llvm-cov', 'export', str(args.binary), '--instr-profile=' + str(merged)])
    (args.output / 'coverage.json').write_bytes(raw)
    functions = [function for data in json.loads(raw)['data'] for function in data['functions']]
    rows = []
    if args.slice == 'state':
        required = REQUIRED
    elif args.slice == 'primary':
        required = {'CoreServiceSim':['SetPrimarySlotId', 'StopAccepting',
                        'WaitForAcceptedCallsDrained', 'AsyncSimGeneralExecute'],
                    'SimManager':['SetPrimarySlotId', 'Stop'],
                    'MultiSimController':['SetPrimarySlotId'],
                    'SimRdbHelper':['QueryAllValidData', 'QueryAllData'],
                    'SimAccountStoreAdapter':['LoadAccounts', 'MatchAccountByIccid', 'WriteDiscoveredAccount']}
    elif args.slice == 'query':
        required = {'CoreServiceSim':['GetRealSimCount'], 'SimManager':['GetRealSimCount'],
                    'TelephonyExtWrapper':['GetRealSimCountExt'], 'LegacySimQueryBinding':['Read','ReadLegacyRealSimCount'],
                    'SimRealCountQuery':['Read']}
    elif args.slice == 'target-adapter':
        required = {'SimAssignmentStoreAdapter':['WritePrimaryParameters', 'WriteDefaultData',
                                              'WriteUserPrimaryPreference']}
    elif args.slice == 'target-topology':
        required = {'SimModule':['ReloadAccounts', 'ReadStoredAccountRoles'],
                    'SimAccountStoreAdapter':['LoadAccounts'],
                    'SimAccountRegistry':['Read', 'AcceptDiscoveredAccount', 'BeginReload', 'AcceptReload',
                                       'AcceptReloadProjection'], 'SimBindingIndex':['Find'],
                    'SimTopologyService':['ReadPrimaryTarget', 'AcceptStoredDiscovery', 'DiscoverAccount',
                                      'ReconcileDiscovery', 'PrepareAccountReload', 'AcceptAccountReload'],
                    'SimDiscoveryObservationLedger':['BeginStore', 'CompleteStored'],
                    'SimAssignmentService':['PrepareAccountRoleFragment', 'AcceptDiscoveredRoleProjection',
                                        'StillOwnsInitialRoleReservation', 'FinalizeInitialRoleReservation',
                                        'AcceptReloadedRoleProjectionSet']}
    elif args.slice == 'legacy-data':
        required = {'CoreManagerInner': ['SetDefaultCellularDataSlotId', 'GetDefaultCellularDataSlotId',
                                         'GetDefaultCellularDataSimId'],
                    'SimManager': ['SetDefaultCellularDataSlotId', 'GetDefaultCellularDataSlotId'],
                    'MultiSimController': ['SetDefaultCellularDataSlotId', 'SaveDefaultCellularDataSlotIdInfo',
                                           'SendDefaultCellularDataBroadCast', 'AnnounceDefaultCellularDataSimIdChanged'],
                    'CoreServiceHiSysEvent': ['WriteDefaultDataSlotIdBehaviorEvent'],
                    'MultiSimMonitor': ['NotifySimAccountChanged']}
    elif args.slice == 'target-data':
        required = {'SimModule': ['SetDefaultCellularDataSlotId', 'ReconcileDataParameter'],
                    'SimLegacyFacade': ['SetDefaultCellularDataSlotId'],
                    'SimAssignmentService': ['SetDefaultRole', 'WriteTrackedParameter', 'ReconcileTrackedParameter'],
                    'SimAssignmentAggregate': ['AdmitRoleWriteSet', 'AcceptDataParameterProjection', 'ReleaseRoleWriteSet'],
                    'SimTopologyService': ['WithCurrentPrimaryTarget'],
                    'SimAssignmentStoreAdapter': ['WriteTrackedParameter', 'ReadTrackedParameterEvidence'],
                    'SimLegacyCompletion': ['RetainRoleWaiter', 'CompleteLegacyInt', 'TakeRoleResult']}
    elif args.slice == 'legacy-voice-sms':
        required = {'CoreServiceSim': ['SetDefaultVoiceSlotId'],
                    'CoreManagerInner': ['SetDefaultSmsSlotId'],
                    'SimManager': ['SetDefaultVoiceSlotId', 'SetDefaultSmsSlotId'],
                    'MultiSimController': ['SetDefaultVoiceSlotId', 'SetDefaultSmsSlotId',
                                           'AnnounceDefaultVoiceSimIdChanged', 'AnnounceDefaultSmsSimIdChanged'],
                    'SimRdbHelper': ['SetDefaultVoiceCard', 'SetDefaultMessageCard']}
    elif args.slice == 'target-voice-sms':
        required = {'SimModule': ['SetDefaultVoiceSlotId', 'SetDefaultSmsSlotId', 'ReconcileRoleProvider'],
                    'SimLegacyFacade': ['SetDefaultCallMessageRole'],
                    'SimAssignmentService': ['SetDefaultRole', 'ReconcileRoleProvider'],
                    'SimAssignmentAggregate': ['AdmitRoleWriteSet', 'AcceptRoleSelection'],
                    'SimAccountRoleProtocol': ['NoteLocalRoleMutation'],
                    'SimAssignmentStoreAdapter': ['WriteDefaultRole', 'ReadRoleProviderEvidence']}
    elif args.slice == 'legacy-account-metadata':
        required = {'CoreManagerInner': ['SetSimLabelIndex'],
                    'SimManager': ['SetShowName', 'GetShowName', 'SetSimLabelIndexByIccId', 'GetSimAccountInfo'],
                    'MultiSimController': ['SetShowName', 'GetShowName', 'SetSimLabelIndexByIccId', 'GetSimAccountInfo'],
                    'SimRdbHelper': ['UpdateDataBySimId', 'UpdateDataByIccId']}
    elif args.slice == 'target-account-metadata':
        required = {'SimModule': ['SetShowName', 'GetShowName', 'SetSimLabelIndexByIccId', 'ReconcileAccountMetadata'],
                    'SimLegacyFacade': ['SetShowName', 'GetShowName', 'SetSimLabelIndexByIccId'],
                    'SimTopologyService': ['SetDisplayName', 'SetSimLabel', 'UpdateMetadata', 'AcceptMetadata',
                                        'ReadAccountAtSlot', 'ReconcileMetadata'],
                    'SimAccountRegistry': ['AcceptDisplayName', 'AcceptLabel'],
                    'SimAccountStoreAdapter': ['WriteDisplayName', 'WriteLabel', 'ReadMetadataEvidence'],
                    'SimRuntimeOperationStore': ['AcceptResult', 'AcceptLateEvidence', 'ClaimCompletion']}
    elif args.slice == 'legacy-ims-preference':
        required = {'CoreManagerInner': ['SaveImsSwitch', 'QueryImsSwitch'],
                    'SimManager': ['SaveImsSwitch', 'QueryImsSwitch'],
                    'MultiSimController': ['SaveImsSwitch', 'QueryImsSwitch', 'GetTargetIccId'],
                    'SimRdbHelper': ['UpdateDataByIccId', 'QueryDataByIccId']}
    elif args.slice == 'target-ims-preference':
        required = {'SimModule': ['SaveImsSwitch', 'QueryImsSwitch'],
                    'SimLegacyFacade': ['SaveImsSwitch', 'QueryImsSwitch'],
                    'SimTopologyService': ['SaveImsPreference', 'QueryImsPreference', 'UpdateMetadata', 'ReconcileMetadata'],
                    'SimAccountStoreAdapter': ['WriteImsPreference', 'QueryImsPreferenceByIccid'],
                    'SimAccountRegistry': ['ConfirmImsPreferenceWrite'],
                    'SimRuntimeOperationStore': ['AcceptResult', 'AcceptLateEvidence']}
    elif args.slice == 'legacy-show-number':
        required = {'SimManager': ['SetShowNumber', 'GetShowNumber'],
                    'MultiSimController': ['SetShowNumber', 'GetShowNumber'],
                    'SimFileManager': ['SetSimTelephoneNumber', 'GetSimTelephoneNumber'],
                    'SimFile': ['UpdateMsisdnNumber']}
    elif args.slice == 'target-show-number':
        required = {'SimModule': ['SetShowNumber', 'GetShowNumber', 'AcceptMsisdnEvidence'],
                    'SimSetShowNumberUseCase': ['StartAtExecutionPoint', 'AcceptMsisdnResult', 'AcceptLateEvidence'],
                    'SimShowNumberQuery': ['QueryWithConditionalBackwrite', 'RunIndependentBackwrite'],
                    'SimMsisdnRuntime': ['WriteMsisdn'],
                    'SimTopologyService': ['PrepareNumberTarget', 'AcceptNumberAfterCardWrite',
                                        'AcceptIndependentNumberBackwrite'],
                    'SimAccountStoreAdapter': ['WriteDisplayNumber'],
                    'SimAccountRegistry': ['AcceptNumberVisibility'],
                    'SimLegacyCompletion': ['CompleteShowNumber']}
    elif args.slice == 'target-primary-b':
        required = {'SimAssignmentService':['AcceptRadioStep', 'AcceptPrimarySwitchTimeout',
                    'ScheduleProtocolRetry', 'AcceptScheduledProtocolRetry', 'StopAcceptingAndCancelScheduledRetries'],
                    'SimPrimaryHostLifecycle':['StopAcceptingAndDrain'],
                    'SimPrimaryHostLifecycle':['StopAcceptingAndDrain'],
                    'SimResourceRadioRuntime':['SwitchPrimaryRadio', 'AcceptDeviceResult', 'Recover',
                                            'StopAcceptingAndObserveDrained'],
                    'SimRuntimeOperationStore':['RecordSent', 'AcceptResult', 'AcceptLateEvidence',
                                             'ClaimCompletion', 'ClaimEarlyCompletion', 'TryMarkTerminal']}
    elif args.slice == 'target-formal-primary-b':
        required = {'SimModule': ['SetPrimarySlotId', 'AcceptRadioDeviceResult', 'AcceptPrimarySwitchTimeout',
                                 'ReconcilePrimaryParameter', 'StopAcceptingAndDrain'],
                    'SimLegacyFacade': ['SetPrimarySlotId'],
                    'SimLegacyCompletion': ['AwaitPrimaryResult', 'CompleteLegacyInt', 'TakeRoleResult'],
                    'SimAssignmentService': ['StartPrimarySwitch', 'SubmitRadioOutsideCommit', 'AcceptRadioStep',
                                          'AcceptLateRadioEvidence', 'RunTrackedPrimaryParameters',
                                          'WriteTrackedParameter', 'ReconcileTrackedParameter'],
                    'SimAssignmentStoreAdapter': ['WriteTrackedParameter', 'ReadTrackedParameterEvidence'],
                    'SimTopologyService': ['WithCurrentPrimaryTarget'],
                    'SimResourceRadioRuntime': ['ReadPrimaryRadioObservation', 'SwitchPrimaryRadio', 'AcceptDeviceResult'],
                    'SimResourceBarrier': ['Acquire', 'Complete', 'AcceptRecoveryEvidence'],
                    'SimPrimaryHostLifecycle': ['StopAcceptingAndDrain']}
    elif args.slice == 'target-formal-usesThreePhaseProtocol':
        required = {
            'SimModule': ['SetPrimarySlotId', 'AcceptRadioDeviceResult', 'AcceptPrimarySwitchTimeout',
                          'StopAcceptingAndDrain'],
            'SimLegacyFacade': ['SetPrimarySlotId'],
            'SimLegacyCompletion': ['AwaitPrimaryResult', 'CompleteLegacyInt', 'TakeRoleResult',
                                 'NotifyRetriedPrimarySuccess'],
            'SimAssignmentService': ['StartPrimarySwitch', 'SubmitProtocolCheck', 'SubmitProtocolRound', 'SubmitRadioOutsideCommit',
                                  'ArmProtocolDeadline', 'CancelProtocolDeadline', 'ExpirePrimarySwitch',
                                  'AcceptScheduledProtocolRetry', 'AcceptRadioStep', 'AcceptLateRadioEvidence',
                                  'FinishProtocolWithNoDeviceEffect', 'FinishProtocolPhase', 'RunTrackedPrimaryParameters',
                                  'RestoreTrackedPrimary', 'WriteTrackedParameter'],
            'SimAssignmentStoreAdapter': ['WriteTrackedParameter', 'RestorePrimaryParameter'],
            'SimTopologyService': ['WithCurrentPrimaryTarget'],
            'SimResourceRadioRuntime': ['ReadPrimaryRadioObservation', 'SwitchPrimaryRadio', 'AcceptDeviceResult',
                                     'AcceptDeviceResultLocked'],
            'SimResourceBarrier': ['Acquire', 'MarkSent', 'Complete', 'AcceptRecoveryEvidence', 'CancelConfirmedNotSent'],
            'SimPrimaryHostLifecycle': ['StopAcceptingAndDrain'],
        }
    elif args.slice == 'target-ef-refresh':
        required = {
            'SimModule': ['LoadIccid', 'LoadGid1', 'RefreshIccid', 'RefreshGid1', 'AcceptEfEvidence',
                          'ReadIccidRecords', 'ReadGid1Records', 'StopAcceptingAndDrain'],
            'SimEfRecordsRuntime': ['Load', 'Refresh', 'Submit', 'AcceptRead', 'ReadIccid', 'ReadGid1'],
            'SimLoadSession': ['TryConsumeRead', 'InvalidateAffectedReadMembers'],
            'SimCardCommandTransport': ['BeginLocalRequest', 'AdvanceLocalRequest', 'Submit', 'AcceptEvidence',
                                     'CloseLocalRequest'],
            'SimCardObservationRuntime': ['PublishRecordIdentity', 'RefreshRecordIdentity'],
            'SimTopologyService': ['DiscoverAccount'],
            'SimResourceBarrier': ['Acquire', 'Complete', 'CancelConfirmedNotSent'],
        }
    elif args.slice == 'target-unlock-pin':
        required = {
            'SimModule': ['UnlockPin', 'AcceptPinIoEvidence', 'StopAcceptingAndDrain'],
            'SimPinUnlockRuntime': ['Unlock'],
            'SimCardCommandTransport': ['BeginLocalRequest', 'Submit', 'AcceptEvidence', 'CloseLocalRequest'],
            'SimCardObservationRuntime': ['ReadCurrentApplication', 'AcceptPinUnlock'],
            'SimLegacyCompletion': ['CompletePin', 'PublishPinStateChange'],
            'SimResourceBarrier': ['Acquire', 'MarkSent', 'Complete'],
        }
    else:
        required = {'CoreServiceSim':['GetRealSimCount'], 'SimManager':['GetRealSimCount'],
                    'TelephonyExtWrapper':['GetRealSimCountExt']}
    for owner, methods in required.items():
        for method in methods:
            stem = str(len(owner)) + owner + str(len(method)) + method
            # Itanium C++ symbols can place a libstdc++ ABI tag before the member-name terminator.
            names = (stem + 'E', stem + 'B5cxx11E')
            matched = [f for f in functions if any(name in f['name'] for name in names) and any(
                ('/frameworks/native/src/' in name or '/services/multisim/infrastructure/compatibility/events/' in name or '/services/sim/src/' in name or '/services/core/src/' in name or '/framework/internal/host/g2a_reference/' in name or '/services/multisim/infrastructure/compatibility/api/' in name or '/services/multisim/role_assignment/' in name or '/services/multisim/account/' in name or '/services/multisim/infrastructure/request/' in name or '/services/multisim/card/runtime/' in name or '/services/multisim/card/records/' in name or '/services/multisim/card/security/' in name or '/services/multisim/device/resource/' in name or '/services/multisim/infrastructure/assembly/' in name or '/services/telephony_ext_wrapper/src/' in name) for name in f['filenames'])]
            count = sum(f['count'] for f in matched)
            rows.append({'owner': owner, 'method': method, 'count': count,
                         'files': sorted({name for f in matched for name in f['filenames']}),
                         'status': 'PASS' if count > 0 else 'FAIL'})
    result = {'scope': 'Positive execution of selected '+args.slice+' production methods; not full SIM coverage',
              'methods': rows, 'status': 'PASS' if all(r['status'] == 'PASS' for r in rows) else 'FAIL'}
    (args.output / 'execution.json').write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps(result, indent=2))
    return 0 if result['status'] == 'PASS' else 1


if __name__ == '__main__':
    raise SystemExit(main())
