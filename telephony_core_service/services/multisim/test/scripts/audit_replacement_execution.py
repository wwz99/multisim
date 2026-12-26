#!/usr/bin/env python3
"""Require positive production execution evidence for the migrated state slice."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess

REQUIRED = {
    'SimStateManager': ['Init', 'GetSimState', 'HasSimCard', 'UnlockPin', 'UnlockPuk', 'RefreshSimState'],
    'SimStateHandle': ['ProcessEvent', 'GetSimCardData', 'ProcessIccCardState', 'SimStateEscape', 'GetUnlockResult'],
}


# Slices that `test.py all --backend target` runs without a sanitizer. The task board lists their methods.
TARGET_SLICES = ('target-show-number', 'target-ims-preference', 'target-account-metadata', 'target-voice-sms',
                 'target-data', 'target-adapter', 'target-topology', 'target-primary-b')


def required_methods(slice_name):
    """Returns the production methods, by owner, that a slice must execute at least once."""
    if slice_name == 'state':
        required = REQUIRED
    elif slice_name == 'primary':
        required = {'CoreServiceSim':['SetPrimarySlotId', 'StopAccepting',
                        'WaitForAcceptedCallsDrained', 'AsyncSimGeneralExecute'],
                    'SimManager':['SetPrimarySlotId', 'Stop'],
                    'MultiSimController':['SetPrimarySlotId'],
                    'SimRdbHelper':['QueryAllValidData', 'QueryAllData'],
                    'SimAccountStoreAdapter':['LoadAccounts', 'MatchAccountByIccid', 'WriteDiscoveredAccount']}
    elif slice_name == 'query':
        required = {'CoreServiceSim':['GetRealSimCount'], 'SimManager':['GetRealSimCount'],
                    'TelephonyExtWrapper':['GetRealSimCountExt'], 'LegacySimQueryBinding':['Read','ReadLegacyRealSimCount'],
                    'SimRealCountQuery':['Read']}
    elif slice_name == 'target-adapter':
        required = {'SimAssignmentStoreAdapter':['WritePrimaryParameters', 'WriteDefaultData',
                                              'WriteUserPrimaryPreference']}
    elif slice_name == 'target-topology':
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
    elif slice_name == 'legacy-data':
        required = {'CoreManagerInner': ['SetDefaultCellularDataSlotId', 'GetDefaultCellularDataSlotId',
                                         'GetDefaultCellularDataSimId'],
                    'SimManager': ['SetDefaultCellularDataSlotId', 'GetDefaultCellularDataSlotId'],
                    'MultiSimController': ['SetDefaultCellularDataSlotId', 'SaveDefaultCellularDataSlotIdInfo',
                                           'SendDefaultCellularDataBroadCast', 'AnnounceDefaultCellularDataSimIdChanged'],
                    'CoreServiceHiSysEvent': ['WriteDefaultDataSlotIdBehaviorEvent'],
                    'MultiSimMonitor': ['NotifySimAccountChanged']}
    elif slice_name == 'target-data':
        required = {'SimModule': ['SetDefaultCellularDataSlotId', 'ReconcileDataParameter'],
                    'SimLegacyFacade': ['SetDefaultCellularDataSlotId'],
                    'SimAssignmentService': ['SetDefaultRole', 'WriteTrackedParameter', 'ReconcileTrackedParameter'],
                    'SimAssignmentAggregate': ['AdmitRoleWriteSet', 'AcceptDataParameterProjection', 'ReleaseRoleWriteSet'],
                    'SimTopologyService': ['WithCurrentPrimaryTarget'],
                    'SimAssignmentStoreAdapter': ['WriteTrackedParameter', 'ReadTrackedParameterEvidence'],
                    'SimLegacyCompletion': ['RetainRoleWaiter', 'CompleteLegacyInt', 'TakeRoleResult']}
    elif slice_name == 'legacy-voice-sms':
        required = {'CoreServiceSim': ['SetDefaultVoiceSlotId'],
                    'CoreManagerInner': ['SetDefaultSmsSlotId'],
                    'SimManager': ['SetDefaultVoiceSlotId', 'SetDefaultSmsSlotId'],
                    'MultiSimController': ['SetDefaultVoiceSlotId', 'SetDefaultSmsSlotId',
                                           'AnnounceDefaultVoiceSimIdChanged', 'AnnounceDefaultSmsSimIdChanged'],
                    'SimRdbHelper': ['SetDefaultVoiceCard', 'SetDefaultMessageCard']}
    elif slice_name == 'target-voice-sms':
        required = {'SimModule': ['SetDefaultVoiceSlotId', 'SetDefaultSmsSlotId', 'ReconcileRoleProvider'],
                    'SimLegacyFacade': ['SetDefaultCallMessageRole'],
                    'SimAssignmentService': ['SetDefaultRole', 'ReconcileRoleProvider'],
                    'SimAssignmentAggregate': ['AdmitRoleWriteSet', 'AcceptRoleSelection'],
                    'SimAccountRoleProtocol': ['NoteLocalRoleMutation'],
                    'SimAssignmentStoreAdapter': ['WriteDefaultRole', 'ReadRoleProviderEvidence']}
    elif slice_name == 'legacy-account-metadata':
        required = {'CoreManagerInner': ['SetSimLabelIndex'],
                    'SimManager': ['SetShowName', 'GetShowName', 'SetSimLabelIndexByIccId', 'GetSimAccountInfo'],
                    'MultiSimController': ['SetShowName', 'GetShowName', 'SetSimLabelIndexByIccId', 'GetSimAccountInfo'],
                    'SimRdbHelper': ['UpdateDataBySimId', 'UpdateDataByIccId']}
    elif slice_name == 'target-account-metadata':
        required = {'SimModule': ['SetShowName', 'GetShowName', 'SetSimLabelIndexByIccId', 'ReconcileAccountMetadata'],
                    'SimLegacyFacade': ['SetShowName', 'GetShowName', 'SetSimLabelIndexByIccId'],
                    'SimTopologyService': ['SetDisplayName', 'SetSimLabel', 'UpdateMetadata', 'AcceptMetadata',
                                        'ReadAccountAtSlot', 'ReconcileMetadata'],
                    'SimAccountRegistry': ['AcceptDisplayName', 'AcceptLabel'],
                    'SimAccountStoreAdapter': ['WriteDisplayName', 'WriteLabel', 'ReadMetadataEvidence'],
                    'SimRuntimeOperationStore': ['AcceptResult', 'AcceptLateEvidence', 'ClaimCompletion']}
    elif slice_name == 'legacy-ims-preference':
        required = {'CoreManagerInner': ['SaveImsSwitch', 'QueryImsSwitch'],
                    'SimManager': ['SaveImsSwitch', 'QueryImsSwitch'],
                    'MultiSimController': ['SaveImsSwitch', 'QueryImsSwitch', 'GetTargetIccId'],
                    'SimRdbHelper': ['UpdateDataByIccId', 'QueryDataByIccId']}
    elif slice_name == 'target-ims-preference':
        required = {'SimModule': ['SaveImsSwitch', 'QueryImsSwitch'],
                    'SimLegacyFacade': ['SaveImsSwitch', 'QueryImsSwitch'],
                    'SimTopologyService': ['SaveImsPreference', 'QueryImsPreference', 'UpdateMetadata', 'ReconcileMetadata'],
                    'SimAccountStoreAdapter': ['WriteImsPreference', 'QueryImsPreferenceByIccid'],
                    'SimAccountRegistry': ['ConfirmImsPreferenceWrite'],
                    'SimRuntimeOperationStore': ['AcceptResult', 'AcceptLateEvidence']}
    elif slice_name == 'legacy-show-number':
        required = {'SimManager': ['SetShowNumber', 'GetShowNumber'],
                    'MultiSimController': ['SetShowNumber', 'GetShowNumber'],
                    'SimFileManager': ['SetSimTelephoneNumber', 'GetSimTelephoneNumber'],
                    'SimFile': ['UpdateMsisdnNumber']}
    elif slice_name == 'target-show-number':
        required = {'SimModule': ['SetShowNumber', 'GetShowNumber', 'AcceptMsisdnEvidence'],
                    'SimSetShowNumberUseCase': ['StartAtExecutionPoint', 'AcceptMsisdnResult', 'AcceptLateEvidence'],
                    'SimShowNumberQuery': ['QueryWithConditionalBackwrite', 'RunIndependentBackwrite'],
                    'SimMsisdnRuntime': ['WriteMsisdn'],
                    'SimTopologyService': ['PrepareNumberTarget', 'AcceptNumberAfterCardWrite',
                                        'AcceptIndependentNumberBackwrite'],
                    'SimAccountStoreAdapter': ['WriteDisplayNumber'],
                    'SimAccountRegistry': ['AcceptNumberVisibility'],
                    'SimLegacyCompletion': ['CompleteShowNumber']}
    elif slice_name == 'target-primary-b':
        required = {'SimAssignmentService':['AcceptRadioStep', 'AcceptPrimarySwitchTimeout',
                    'ScheduleProtocolRetry', 'AcceptScheduledProtocolRetry', 'StopAcceptingAndCancelScheduledRetries'],
                    'SimPrimaryHostLifecycle':['StopAcceptingAndDrain'],
                    'SimPrimaryHostLifecycle':['StopAcceptingAndDrain'],
                    'SimResourceRadioRuntime':['SwitchPrimaryRadio', 'AcceptDeviceResult', 'Recover',
                                            'StopAcceptingAndObserveDrained'],
                    'SimRuntimeOperationStore':['RecordSent', 'AcceptResult', 'AcceptLateEvidence',
                                             'ClaimCompletion', 'ClaimEarlyCompletion', 'TryMarkTerminal']}
    elif slice_name == 'target-formal-primary-b':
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
    elif slice_name == 'target-formal-usesThreePhaseProtocol':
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
    elif slice_name == 'target-ef-refresh':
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
    elif slice_name == 'target-unlock-pin':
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
    return required


def exported(binary, directory, profiles, output):
    """
    Returns the coverage of one run as JSON and leaves it with the merged profile in the output of the slice.

    All slices of one program judge the same run, so it is merged and exported once and kept beside its profiles. The
    stamp is written last and names the program and every profile: an interrupted export or another run is not reused.
    """
    shared = directory / 'coverage-export'
    stamp = json.dumps([[str(path.resolve()), path.stat().st_size, path.stat().st_mtime_ns] for path in (binary, *profiles)])
    kept, merged = shared / 'stamp.json', shared / 'execution.profdata'
    if not kept.is_file() or kept.read_text() != stamp:
        shutil.rmtree(shared, ignore_errors=True)
        shared.mkdir()
        subprocess.run(['llvm-profdata', 'merge', '-sparse', *map(str, profiles), '-o', str(merged)], check=True)
        raw = subprocess.check_output(['llvm-cov', 'export', str(binary), '--instr-profile=' + str(merged)])
        (shared / 'coverage.json').write_bytes(raw)
        kept.write_text(stamp)
    for name in ('execution.profdata', 'coverage.json'):
        (output / name).unlink(missing_ok=True)
        try:
            os.link(shared / name, output / name)
        except OSError:
            shutil.copyfile(shared / name, output / name)
    return (shared / 'coverage.json').read_bytes()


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
    raw = exported(args.binary, args.profiles, profiles, args.output)
    functions = [function for data in json.loads(raw)['data'] for function in data['functions']]
    rows = []
    required = required_methods(args.slice)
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
