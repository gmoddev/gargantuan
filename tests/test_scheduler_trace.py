"""Non-capture tests. Native helper self-test is opt-in after compile-only validation."""
import os
import importlib.util
import copy
import csv
import json
import tempfile
from pathlib import Path
import subprocess
import sys
import unittest
import uuid

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("SchedulerTraceValidate", ROOT / "tools/ci/SchedulerTraceValidate.py")
VALIDATOR = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(VALIDATOR)


class SchedulerTraceTests(unittest.TestCase):
    def HostedAppraisal(self, Mode, Environment, PreTiming=False, PreCTest=False):
        Workflow = (ROOT / '.github/workflows/native-ci.yml').read_text()
        self.assertFalse(PreTiming and PreCTest)
        Name = ('Verify compatibility appraisal absence before CTest' if PreCTest else
                'Verify compatibility appraisal absence before timing' if PreTiming else 'Quiesce hosted compatibility appraisal')
        Start = Workflow.index('      - name: ' + Name)
        Step = Workflow[Start:Workflow.index('      - name:', Start + 20)]
        self.assertIn('        timeout-minutes: 1\n', Step)
        if PreCTest:
            self.assertLess(Workflow.index('      - name: Build bounded scheduler diagnostic'), Start)
            self.assertEqual(Workflow.index('      - name: Run complete headless CTest contract'), Start + len(Step))
            self.assertIn("        if: \"!(github.event_name == 'workflow_dispatch' && (inputs.scheduler_trace || inputs.scheduler_pair_diagnostic || inputs.scheduler_ack_cycle_diagnostic))\"\n", Step)
        elif PreTiming:
            self.assertLess(Workflow.index('      - name: Verify pinned Farm32 control and evidence tooling'), Start)
            self.assertLess(Start, Workflow.index('      - name: Run qualified reliable workload timing in Release'))
        else:
            self.assertLess(Workflow.index('      - name: Verify recursive dependency checkout'), Start)
            self.assertLess(Start, Workflow.index('      - name: Install pinned repository tools'))
        Body = Step[Step.index('        run: |\n') + len('        run: |\n'):]
        Body = '\n'.join(Line[10:] for Line in Body.splitlines())
        if PreCTest:
            LateStart = Workflow.index('      - name: Verify compatibility appraisal absence before timing')
            Late = Workflow[LateStart:Workflow.index('      - name:', LateStart + 20)]
            LateBody = Late[Late.index('        run: |\n') + len('        run: |\n'):]
            self.assertEqual(Body, '\n'.join(Line[10:] for Line in LateBody.splitlines()),
                             'pre-CTest quiescence must reuse the exact existing late body')
        for Forbidden in ('Stop-Process', 'taskkill', 'Set-Service', 'PriorityClass', 'ProcessorAffinity'):
            self.assertNotIn(Forbidden, Body)
        Prelude = r'''
$ErrorActionPreference='Stop'
$Calls=[Collections.Generic.List[string]]::new()
$Disabled=$false
$Killed=$false
$Gone=$false
function Get-ScheduledTask {
    [CmdletBinding()] param([string]$TaskPath,[string]$TaskName)
    $Enumerating=(-not $TaskPath -and -not $TaskName)
    $Calls.Add($(if($Enumerating){'Enumerate'}else{'Get'}))
    if(-not $Enumerating -and ($TaskPath -cne '\Microsoft\Windows\Application Experience\' -or $TaskName -cne 'Microsoft Compatibility Appraiser')) { throw 'Wrong task selection' }
    if($env:APPRAISAL_TEST_MODE -eq 'get-error') { throw 'Supplied task query failure' }
    if($Enumerating) {
        [pscustomobject]@{TaskPath='\Unrelated\';TaskName='Microsoft Compatibility Appraiser';State='Ready'}
        [pscustomobject]@{TaskPath='\Microsoft\Windows\Application Experience\';TaskName='Other task';State='Ready'}
        if($env:APPRAISAL_TEST_MODE.StartsWith('missing')) { return }
        $TaskPath='\Microsoft\Windows\Application Experience\'
        $TaskName='Microsoft Compatibility Appraiser'
    }
    $Name=if($env:APPRAISAL_TEST_MODE -eq 'readback-wrong' -and -not $Enumerating){'Other task'}else{$TaskName}
    $State=if($Disabled -and $env:APPRAISAL_TEST_MODE -ne 'enabled'){'Disabled'}else{'Ready'}
    [pscustomobject]@{TaskPath=$TaskPath;TaskName=$Name;State=$State}
    if($env:APPRAISAL_TEST_MODE -eq 'duplicate') { [pscustomobject]@{TaskPath=$TaskPath;TaskName=$Name;State=$State} }
}
function Disable-ScheduledTask {
    [CmdletBinding()] param([string]$TaskPath,[string]$TaskName)
    $Calls.Add('Disable')
    if($TaskPath -cne '\Microsoft\Windows\Application Experience\' -or $TaskName -cne 'Microsoft Compatibility Appraiser') { throw 'Wrong disable target' }
    if($env:APPRAISAL_TEST_MODE -eq 'disable-error') { throw 'Supplied disable failure' }
    $script:Disabled=$true
}
function Stop-ScheduledTask {
    [CmdletBinding()] param([string]$TaskPath,[string]$TaskName)
    $Calls.Add('Stop')
    if($TaskPath -cne '\Microsoft\Windows\Application Experience\' -or $TaskName -cne 'Microsoft Compatibility Appraiser') { throw 'Wrong stop target' }
    if($env:APPRAISAL_TEST_MODE -eq 'stop-error') { throw 'Supplied stop failure' }
}
function Get-CimInstance {
    [CmdletBinding()] param([string]$ClassName,[string]$Filter)
    if($ClassName -cne 'Win32_Process' -or $Filter -notin @("Name='CompatTelRunner.exe'",'ProcessId=123')) { throw 'Wrong census scope' }
    $ByPid=$Filter -eq 'ProcessId=123'
    $Calls.Add($(if($ByPid){'CimPid'}else{'CimName'}))
    $Mode=$env:APPRAISAL_TEST_MODE
    if($Mode -in @('cim-error','missing-cim-error') -or ($ByPid -and $Mode -eq 'query-error')) { throw 'Supplied CIM failure' }
    if($Mode -in @('happy','missing')) { return }
    if($ByPid -and $Mode -eq 'disappeared') { $script:Gone=$true; return }
    if(-not $ByPid -and ($Gone -or ($Killed -and $Mode -notin @('persistent','reappearance')))) { return }
    $Birth=[datetime]'2026-10-06T08:00:00Z'
    $Image=Join-Path $env:WINDIR 'System32\CompatTelRunner.exe'
    $Name='CompatTelRunner.exe'
    $PidValue=123
    if($Mode -eq 'wrong-path' -or ($ByPid -and $Mode -eq 'changed-path')) {$Image=Join-Path $env:WINDIR 'Other\CompatTelRunner.exe'}
    if($Mode -eq 'null-birth') {$Birth=$null}
    if($Mode -eq 'wrong-name' -or ($ByPid -and $Mode -eq 'changed-name')) {$Name='Other.exe'}
    if($ByPid -and $Mode -eq 'changed-birth') {$Birth=$Birth.AddSeconds(1)}
    if(($ByPid -and $Mode -eq 'changed-pid') -or ($Killed -and $Mode -eq 'reappearance')) {$PidValue=124}
    if($Mode -eq 'wrong-pid-type') {$PidValue=$true}
    [pscustomobject]@{Name=$Name;ProcessId=$PidValue;CreationDate=$Birth;ExecutablePath=$Image}
}
function Get-Process {
    [CmdletBinding()] param([int]$Id)
    $Calls.Add('Process')
    if($Id -ne 123) {throw 'Wrong Get-Process PID'}
    if($env:APPRAISAL_TEST_MODE -eq 'process-error') {throw 'Supplied Get-Process failure'}
    $Value=[pscustomobject]@{Id=123}
    $Value|Add-Member ScriptProperty Handle {
        $Calls.Add('Handle')
        if($env:APPRAISAL_TEST_MODE -eq 'handle-error') {throw 'Supplied handle failure'}
        if($env:APPRAISAL_TEST_MODE -eq 'empty-handle') {return [IntPtr]::Zero}
        return [IntPtr]1
    }
    $Value|Add-Member ScriptMethod Kill {
        $Calls.Add('Kill')
        if($env:APPRAISAL_TEST_MODE -eq 'kill-error') {throw 'Supplied Kill failure'}
        $script:Killed=$true
    }
    $Value|Add-Member ScriptMethod WaitForExit {
        param([int]$Milliseconds)
        $Calls.Add('Wait')
        if($Milliseconds -le 0 -or $Milliseconds -gt 15000) {throw 'Wait exceeds remaining budget'}
        if($env:APPRAISAL_TEST_MODE -eq 'wait-error') {throw 'Supplied Wait failure'}
        return $env:APPRAISAL_TEST_MODE -ne 'timeout'
    }
    $Value|Add-Member ScriptMethod Dispose {
        $Calls.Add('Dispose')
        if($env:APPRAISAL_TEST_MODE -eq 'dispose-error') {throw 'Supplied Dispose failure'}
    }
    return $Value
}
$Failed=$false
$Reason=''
try {
'''
        Trailer = r'''
} catch { $Failed=$true; $Reason=$_.Exception.Message }
Write-Output ('HOST_BOUNDARY_RESULT=' + ([ordered]@{Failed=$Failed;Reason=$Reason;Calls=@($Calls)}|ConvertTo-Json -Compress))
'''
        Env = dict(os.environ, APPRAISAL_TEST_MODE=Mode)
        for Name in ('GITHUB_ACTIONS', 'RUNNER_ENVIRONMENT', 'RUNNER_OS'):
            Env.pop(Name, None)
        Env.update(Environment)
        with tempfile.TemporaryDirectory() as Directory:
            Script = Path(Directory) / 'mock-host.ps1'
            Script.write_text(Prelude + Body + Trailer)
            Result = subprocess.run(['pwsh', '-NoProfile', '-NonInteractive', '-File', str(Script)],
                env=Env, text=True, capture_output=True, timeout=30,
                creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
        self.assertEqual(Result.returncode, 0, Result.stdout + Result.stderr)
        Row = next(Line.removeprefix('HOST_BOUNDARY_RESULT=') for Line in Result.stdout.splitlines()
                   if Line.startswith('HOST_BOUNDARY_RESULT='))
        return json.loads(Row), Result.stdout

    def test_hosted_appraisal_guards_precede_all_task_queries_and_mutations(self):
        Hosted = dict(GITHUB_ACTIONS='true', RUNNER_ENVIRONMENT='github-hosted', RUNNER_OS='Windows')
        for PreTiming, PreCTest in ((False, False), (True, False), (False, True)):
            for Name, Bad in (('GITHUB_ACTIONS', 'false'), ('GITHUB_ACTIONS', 'True'),
                              ('RUNNER_ENVIRONMENT', 'self-hosted'), ('RUNNER_OS', 'Linux')):
                with self.subTest(Name=Name, Bad=Bad, PreTiming=PreTiming, PreCTest=PreCTest):
                    Row, _ = self.HostedAppraisal('happy', dict(Hosted, **{Name: Bad}), PreTiming, PreCTest)
                    self.assertTrue(Row['Failed'])
                    self.assertEqual(Row['Calls'], [])
            Row, _ = self.HostedAppraisal('happy', {}, PreTiming, PreCTest)
            self.assertTrue(Row['Failed'])
            self.assertEqual(Row['Calls'], [])

    def test_hosted_appraisal_exact_task_disabled_and_absent_or_fail_closed(self):
        Hosted = dict(GITHUB_ACTIONS='true', RUNNER_ENVIRONMENT='github-hosted', RUNNER_OS='Windows', WINDIR='C:\\Windows')
        Row, Log = self.HostedAppraisal('happy', Hosted)
        self.assertFalse(Row['Failed'], Row)
        self.assertEqual(Row['Calls'], ['Enumerate', 'Disable', 'Stop', 'Get', 'CimName', 'CimName', 'Get'])
        self.assertIn('task_state=Disabled process_count=0', Log)
        self.assertIn('pwsh_version=', Log)
        self.assertIn('framework=', Log)
        Row, Log = self.HostedAppraisal('missing', Hosted)
        self.assertFalse(Row['Failed'], Row)
        self.assertEqual(Row['Calls'], ['Enumerate', 'CimName', 'CimName'])
        self.assertIn('task_state=NOT_REGISTERED process_count=0', Log)
        self.assertNotIn('task_state=Disabled', Log)
        for Mode in ('missing-cim-error', 'duplicate', 'get-error', 'readback-wrong', 'enabled', 'disable-error', 'stop-error', 'cim-error'):
            with self.subTest(Mode=Mode):
                Row, _ = self.HostedAppraisal(Mode, Hosted)
                self.assertTrue(Row['Failed'], Row)
                self.assertNotIn('Kill', Row['Calls'])
        for PreTiming, PreCTest in ((False, False), (True, False), (False, True)):
            Row, Log = self.HostedAppraisal('missing-active', Hosted, PreTiming, PreCTest)
            self.assertFalse(Row['Failed'], Row)
            self.assertEqual(Row['Calls'][-7:], ['Process', 'Handle', 'CimPid', 'Kill', 'Wait', 'Dispose', 'CimName'])
            self.assertIn('action=HELD_IDENTITY_CHECKED_STOP', Log)
            self.assertIn('pre_timing_process_count=0' if PreTiming or PreCTest else 'task_state=NOT_REGISTERED process_count=0', Log)
            Row, Log = self.HostedAppraisal('disappeared', Hosted, PreTiming, PreCTest)
            self.assertFalse(Row['Failed'], Row)
            self.assertLess(Row['Calls'].index('Handle'), Row['Calls'].index('CimPid'))
            self.assertIn('Dispose', Row['Calls'])
            self.assertNotIn('Kill', Row['Calls'])
            self.assertIn('DISAPPEARED_AFTER_HANDLE_OPEN', Log)
            for Mode in ('wrong-path', 'null-birth', 'wrong-name', 'wrong-pid-type', 'changed-birth', 'changed-name', 'changed-path',
                         'changed-pid', 'process-error', 'handle-error', 'empty-handle', 'query-error',
                         'kill-error', 'wait-error', 'dispose-error', 'timeout', 'persistent', 'reappearance', 'cim-error'):
                with self.subTest(Mode=Mode, PreTiming=PreTiming, PreCTest=PreCTest):
                    Row, _ = self.HostedAppraisal(Mode, Hosted, PreTiming, PreCTest)
                    self.assertTrue(Row['Failed'], Row)
                    if Mode in ('wrong-path', 'null-birth', 'wrong-name', 'wrong-pid-type', 'changed-birth', 'changed-name',
                                'changed-path', 'changed-pid', 'process-error', 'handle-error', 'empty-handle', 'query-error', 'cim-error'):
                        self.assertNotIn('Kill', Row['Calls'])
                    if Mode in ('wrong-path', 'null-birth', 'wrong-name', 'wrong-pid-type'):
                        self.assertNotIn('Process', Row['Calls'])
                    if 'Process' in Row['Calls'] and Mode != 'process-error':
                        self.assertIn('Dispose', Row['Calls'])
        Row, Log = self.HostedAppraisal('happy', Hosted, PreTiming=True)
        self.assertFalse(Row['Failed'], Row)
        self.assertEqual(Row['Calls'], ['CimName', 'CimName'])
        self.assertIn('[CI:HostResources] pre_timing_process_count=0', Log)

    def FullFixture(self, Root, Exit=0, Cases=8, Case='Full'):
        Metadata, Aggregate, File = self.AggregateFixture(Root)
        Metadata.update(WorkloadCase=Case, WorkloadArguments=['--reliable-workload'], ChildExitCode=Exit)
        if Case == 'PooledFull':
            Metadata['WorkloadArguments'].insert(0, '--pooled')
        Templates = {Label: next(dict(Part.split('=', 1) for Part in Line.split()[1:])
            for Line in Aggregate.splitlines() if Line.startswith('[Qualification:' + Label + ']'))
            for Label in ('RemoteSpan', 'RemoteResourceSpan')}
        Lines = []
        for Index, Name in enumerate(VALIDATOR.FULL_CASES[:Cases]):
            Begin, End = 10 + Index * 110, 100 + Index * 110
            def Emit(Label, **Fields):
                Lines.append('[Qualification:' + Label + '] case=' + Name + ' ' +
                             ' '.join(Key + '=' + str(Value) for Key, Value in Fields.items()))
            for Boundary, Tick in (('BEGIN', Begin), ('END', End)):
                Emit('ClockAnchor', profile='FULL_RESERVATION', boundary=Boundary, pid=42, native_tid=43,
                     native_valid=1, steady_ns=Tick * 100, qpc_before=Tick, qpc_after=Tick + 1,
                     qpc_frequency=10000000)
            Emit('ReliableGameplay', rpc_count=1, event_count=1, action_count=1, rejected=0, errors=0)
            Emit('RemoteChronology', profile='FULL_RESERVATION', records=2, capacity=1062, invalid=0, overflow=0)
            for Offset, Kind in enumerate(('RPC', 'EVENT')):
                Start = Begin * 100 + 100 + Offset * 20
                Finished = Start + 10
                for Label in ('RemoteSpan', 'RemoteResourceSpan'):
                    Row = {Key: Value for Key, Value in Templates[Label].items()
                           if Key not in ('case', 'phase_index', 'peer', 'slot', 'generation')}
                    Row.update(id=Index * 2 + Offset + 1, kind=Kind, start_ns=Start, end_ns=Finished)
                    if Label == 'RemoteSpan':
                        Row.update(submitted_ns=Start + 5, observed_ns=End * 100 + 1,
                                   terminal_status=0 if Kind == 'RPC' else -1)
                    else:
                        Row.update(start_sample_before_ns=Start - 1, start_sample_after_ns=Start + 1,
                                   end_sample_before_ns=Finished - 1, end_sample_after_ns=Finished + 1)
                    Emit(Label, **Row)
            Emit('ActionChronology', profile='FULL_RESERVATION', records=1, capacity=29, invalid=0, overflow=0)
            Emit('ActionSpan', profile='FULL_RESERVATION', sequence=Index + 1, recovery_probe=0,
                 outcome='COMPLETED', start_step=1, observed_end_step=2, start_ns=Begin * 100 + 50,
                 observed_end_ns=Begin * 100 + 60, wall_ms=.00001, thread_cpu_ms=0, process_cpu_ms=0)
            for Phase in ('step_interval', 'client_runtime', 'server_runtime', 'server_poll', 'client_poll',
                          'server_session', 'client_session', 'observer', 'sleep'):
                Emit('WorkloadCpu', phase=Phase, step=1, wall_ms=0, thread_cpu_ms=0, process_cpu_ms=0,
                     requested_sleep_ms=0, actual_sleep_ms=0)
                Emit('WorkloadPhaseSpan', profile='FULL_RESERVATION', phase=Phase, step=1, native_tid=43,
                     start_ns=Begin * 100 + 50, end_ns=Begin * 100 + 60, timestamps_valid=1)
        Log = '\n'.join(Lines)
        if Case == 'PooledFull':
            Log = Log.replace('profile=FULL_RESERVATION', 'profile=POOLED_SERVICE')
        return Metadata, Log, File

    def test_pooled_full_preserves_failure_prefix_and_strict_case_arguments_profile(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.FullFixture(Path(Directory), Exit=17, Cases=4, Case='PooledFull')
            Result = VALIDATOR.Validate(Metadata, Log, 'PooledFull', File)
            self.assertEqual(Result['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED', Result)
            self.assertEqual(Result['CompleteFullCases'], 4)
            self.assertEqual(Result['FixedWorkloadArgument'], '--pooled --reliable-workload')
            self.assertEqual(Result['CausalVerdict'], 'NOT_CLAIMED')
            self.assertEqual(Metadata['ChildExitCode'], 17)
            self.assertEqual(VALIDATOR.Validate(dict(Metadata, ChildExitCode=0), Log, 'PooledFull', File)['State'], 'INCOMPLETE')
            for Arguments in (['--reliable-workload'], ['--pooled', '--reliable-workload-32-structural'],
                              ['--reliable-workload', '--pooled'], ['--pooled', '--reliable-workload', '--extra']):
                with self.subTest(Arguments=Arguments):
                    self.assertEqual(VALIDATOR.Validate(dict(Metadata, WorkloadArguments=Arguments), Log,
                        'PooledFull', File)['State'], 'INCOMPLETE')
            for Changed in (Log.replace('profile=POOLED_SERVICE', 'profile=FULL_RESERVATION'),
                            Log.replace('profile=POOLED_SERVICE', 'profile=FULL_RESERVATION', 1)):
                self.assertEqual(VALIDATOR.Validate(Metadata, Changed, 'PooledFull', File)['State'], 'INCOMPLETE')
            self.assertEqual(VALIDATOR.Validate(Metadata, Log, 'Full', File)['State'], 'INCOMPLETE')

    def test_pooled_full_complete_success_cannot_substitute_unpooled_profile(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.FullFixture(Path(Directory), Case='PooledFull')
            Result = VALIDATOR.Validate(Metadata, Log, 'PooledFull', File)
            self.assertEqual(Result['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED', Result)
            self.assertEqual(Result['CompleteFullCases'], 8)
            Metadata, Log, File = self.FullFixture(Path(Directory))
            self.assertEqual(VALIDATOR.Validate(dict(Metadata, WorkloadArguments=['--pooled', '--reliable-workload']),
                Log, 'Full', File)['State'], 'INCOMPLETE')
            self.assertEqual(VALIDATOR.Validate(Metadata, Log.replace('profile=FULL_RESERVATION', 'profile=POOLED_SERVICE'),
                'Full', File)['State'], 'INCOMPLETE')

    def AggregateFixture(self, Root, Exit=0, SameLocalIdentity=False, Case='Aggregate32Structural'):
        Metadata, _ = self.Fixture()
        Metadata.update(WorkloadCase=Case, ChildExitCode=Exit, DecodedRows=4,
                        WorkloadArguments=['--reliable-workload-32' if Case == 'Aggregate32' else '--reliable-workload-32-structural'])
        if Case == 'PooledAggregate32Structural':
            Metadata['WorkloadArguments'].insert(0, '--pooled')
        Lines = []
        for Index, (Name, Begin, End) in enumerate((('aggregate-baseline', 10, 200), ('aggregate-overload', 300, 600),
                                 ('aggregate-recovery', 700, 900))):
            for Boundary, Tick in (('BEGIN', Begin), ('END', End)):
                Lines.append(f'[Qualification:ClockAnchor] case={Name} profile=FULL_RESERVATION boundary={Boundary} phase_index={Index} pid=42 native_tid=43 native_valid=1 steady_ns={Tick * 100} qpc_before={Tick} qpc_after={Tick + 1} qpc_frequency=10000000')
            def Emit(Label, **Fields):
                Lines.append('[Qualification:' + Label + '] case=' + Name +
                    ' profile=FULL_RESERVATION phase_index=' + str(Index) + ' ' +
                    ' '.join(Key + '=' + str(Value) for Key, Value in Fields.items()))
            Emit('AggregateOperationCoverage', observed_steps=480, snapshots=0, capacity=64, invalid=0,
                 overflow=0, selection='existing_p95_gap_ge_150ms', coverage='SAMPLED_NOT_COMPLETE_CAUSAL_PROOF')
            for Peer in range(33):
                for Kind in ('poll', 'engine', 'session'):
                    Emit('AggregateOperationSpan', peer=Peer, side='server' if Peer == 32 else 'client',
                         slot=0 if Peer == 32 else 1 if SameLocalIdentity else Peer + 1, generation=0 if Peer == 32 else 1,
                         coverage='phase_maximum', tick=1, subphase=Kind, start_ns=Begin * 100 + 50,
                         end_ns=Begin * 100 + 60, native_tid=43, timestamps_valid=1, thread_cpu_ms=0,
                         process_cpu_ms=0, before_thread_100ns=1, after_thread_100ns=1,
                         before_process_100ns=1, after_process_100ns=1, before_thread_valid=1,
                         after_thread_valid=1, before_process_valid=1, after_process_valid=1)
            Active = 32 if Index == 1 else 8
            Count = 16 if Index == 1 else 4
            for Peer in range(32):
                Context = dict(peer=Peer, slot=1 if SameLocalIdentity else Peer + 1, generation=1)
                Emit('AggregatePeerEvidence', **Context, configured=1, invalid=0)
                Emit('RemoteChronology', **Context, records=Count if Peer < Active else 0,
                     capacity=208, invalid=0, overflow=0)
                for Id in range(1, (Count if Peer < Active else 0) + 1):
                    Start = Begin * 100 + 100 + Id * 20
                    Finished = Start + 10
                    Emit('RemoteSpan', **Context, kind='RPC', id=Id, recovery_probe=0, outcome='TERMINAL',
                         start_step=1, start_ns=Start, start_tid=43, submitted_step=1, submitted_ns=Start + 5,
                         submitted_tid=43, accepted=1, terminal=1, end_step=2, end_ns=Finished, end_tid=43,
                         terminal_status=0, payload_matched=1, observed_step=480, observed_ns=End * 100)
                    Counters = {Boundary + '_' + Kind + '_valid': 1
                        for Boundary in ('start_before', 'start_after', 'end_before', 'end_after')
                        for Kind in ('thread', 'process')}
                    Counters.update({Boundary + '_' + Kind + '_100ns': Value
                        for Boundary, Value in zip(('start_before', 'start_after', 'end_before', 'end_after'), (1, 2, 3, 4))
                        for Kind in ('thread', 'process')})
                    Emit('RemoteResourceSpan', **Context, **Counters, kind='RPC', id=Id, start_ns=Start,
                         end_ns=Finished, start_tid=43, end_tid=43, terminal=1, endpoint_order_valid=1,
                         start_sample_before_ns=Start - 1, start_sample_after_ns=Start + 1,
                         end_sample_before_ns=Finished - 1, end_sample_after_ns=Finished + 1,
                         thread_cpu_lower_100ns=1, thread_cpu_upper_100ns=3,
                         process_cpu_lower_100ns=1, process_cpu_upper_100ns=3,
                         start_sleep_count=0, start_sleep_requested_ns=0, start_sleep_actual_ns=0,
                         start_sleep_last_completed_ns=0, start_sleep_valid=1, end_sleep_count=0,
                         end_sleep_requested_ns=0, end_sleep_actual_ns=0, end_sleep_last_completed_ns=0,
                         end_sleep_valid=1, sleep_delta_valid=1, measured_sleep_count=0,
                         measured_sleep_requested_ns=0, measured_sleep_actual_ns=0)
            for Peer in range(Active):
                Lines.append(f'[Qualification:Aggregate] overload={int(Index == 1)} connected=32 active={Active} peer={Peer} accepted={Count} completed={Count} errors=0')
        File = Root / 'scheduler.csv'
        with File.open('w', encoding='ascii', newline='') as Stream:
            Writer = csv.DictWriter(Stream, fieldnames=VALIDATOR.CSV_FIELDS)
            Writer.writeheader()
            for Row in ({'Qpc': 4, 'Opcode': 1, 'Version': 3, 'TargetTid': 43, 'TargetPid': 42},
                        {'Qpc': 5, 'Opcode': 36, 'Version': 5, 'NewTid': 43, 'OldTid': 44},
                        {'Qpc': 998, 'Opcode': 50, 'Version': 2, 'TargetTid': 43},
                        {'Qpc': 999, 'Opcode': 2, 'Version': 3, 'TargetTid': 43, 'TargetPid': 42}):
                Writer.writerow(Row)
        Log = '\n'.join(Lines)
        if Case == 'PooledAggregate32Structural':
            Log = Log.replace('profile=FULL_RESERVATION', 'profile=POOLED_SERVICE')
        return Metadata, Log, File

    def test_pooled_fixed_case_retains_exact_arguments_profile_and_failure(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.AggregateFixture(Path(Directory), Exit=17, Case='PooledAggregate32Structural')
            Result = VALIDATOR.Validate(Metadata, Log, 'PooledAggregate32Structural', File)
            self.assertEqual(Result['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED', Result)
            self.assertEqual(Result['FixedWorkloadArgument'], '--pooled --reliable-workload-32-structural')
            self.assertEqual(Result['CompleteRpcRecords'], 576)
            self.assertEqual(Metadata['ChildExitCode'], 17)
            self.assertEqual(Result['CausalVerdict'], 'NOT_CLAIMED')
            for Arguments in (['--reliable-workload-32-structural'], ['--pooled', '--reliable-workload-32'],
                              ['--reliable-workload-32-structural', '--pooled'], ['--pooled', '--reliable-workload-32-structural', '--extra']):
                with self.subTest(Arguments=Arguments):
                    self.assertEqual(VALIDATOR.Validate(dict(Metadata, WorkloadArguments=Arguments), Log,
                        'PooledAggregate32Structural', File)['State'], 'INCOMPLETE')
            for Changed in (Log.replace('profile=POOLED_SERVICE', 'profile=FULL_RESERVATION'),
                            Log.replace('profile=POOLED_SERVICE', 'profile=FULL_RESERVATION', 1)):
                self.assertEqual(VALIDATOR.Validate(Metadata, Changed, 'PooledAggregate32Structural', File)['State'], 'INCOMPLETE')
            self.assertEqual(VALIDATOR.Validate(Metadata, Log, 'Aggregate32Structural', File)['State'], 'INCOMPLETE')

    def test_unpooled_fixed_case_rejects_pooled_substitution(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.AggregateFixture(Path(Directory))
            self.assertEqual(VALIDATOR.Validate(dict(Metadata, WorkloadArguments=['--pooled', '--reliable-workload-32-structural']),
                Log, 'Aggregate32Structural', File)['State'], 'INCOMPLETE')
            self.assertEqual(VALIDATOR.Validate(Metadata, Log.replace('profile=FULL_RESERVATION', 'profile=POOLED_SERVICE'),
                'Aggregate32Structural', File)['State'], 'INCOMPLETE')

    def test_aggregate_fixed_case_raw_coverage_and_original_failure(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.AggregateFixture(Path(Directory))
            Result = VALIDATOR.Validate(Metadata, Log, 'Aggregate32Structural', File)
            self.assertEqual(Result['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED', Result)
            self.assertEqual(Result['CausalVerdict'], 'NOT_CLAIMED')
            self.assertEqual(Result['SchedulerCsvRows'], 4)
            self.assertEqual(Result['CompleteAggregatePhases'], 3)
            self.assertEqual(Result['CompleteRpcRecords'], 576)
            # A first-phase assertion failure preserves its complete prefix;
            # loss-free tracing cannot turn the child's nonzero exit into PASS.
            Metadata['ChildExitCode'] = 17
            Prefix = Log[:Log.index('[Qualification:ClockAnchor] case=aggregate-overload')].rstrip()
            Result = VALIDATOR.Validate(Metadata, Prefix, 'Aggregate32Structural', File)
            self.assertEqual(Result['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED', Result)
            Metadata['ChildExitCode'] = 0
            self.assertEqual(VALIDATOR.Validate(Metadata, Prefix,
                'Aggregate32Structural', File)['State'], 'INCOMPLETE')

    def test_aggregate32_exact_fourth_case_coverage_and_substitution_denial(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.AggregateFixture(Path(Directory), Case='Aggregate32')
            Result = VALIDATOR.Validate(Metadata, Log, 'Aggregate32', File)
            self.assertEqual(Result['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED', Result)
            self.assertEqual(Result['FixedWorkloadArgument'], '--reliable-workload-32')
            self.assertEqual(Result['CompleteAggregatePhases'], 3)
            self.assertEqual(Result['CausalVerdict'], 'NOT_CLAIMED')
            for Argument in ('--reliable-workload', '--reliable-workload-32-structural'):
                self.assertEqual(VALIDATOR.Validate(dict(Metadata, WorkloadArguments=[Argument]),
                    Log, 'Aggregate32', File)['State'], 'INCOMPLETE')
            self.assertEqual(VALIDATOR.Validate(Metadata, Log, 'Aggregate32Structural', File)['State'], 'INCOMPLETE')
            Prefix = Log[:Log.index('[Qualification:ClockAnchor] case=aggregate-overload')].rstrip()
            self.assertEqual(VALIDATOR.Validate(dict(Metadata, ChildExitCode=17), Prefix,
                'Aggregate32', File)['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED')
            self.assertEqual(VALIDATOR.Validate(Metadata, Prefix, 'Aggregate32', File)['State'], 'INCOMPLETE')
            for Field, Value in (('EventsLost', 1), ('ChildPriorityClass', 16384),
                                 ('PriorityVerifiedBeforeResume', False), ('ChildTreeReaped', False)):
                self.assertEqual(VALIDATOR.Validate(dict(Metadata, **{Field: Value}),
                    Log, 'Aggregate32', File)['State'], 'INCOMPLETE')

    def test_aggregate_identity_loss_bounds_case_and_raw_csv_denials(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.AggregateFixture(Path(Directory))
            for Key, Value in (('WorkloadArguments', ['--reliable-workload']), ('WorkloadCase', 'Full'),
                               ('ChildLaunchAttempts', 2), ('ChildTreeReaped', False), ('EventsLost', 1),
                               ('DecodedRows', 3), ('MainFirstQpc', 3), ('CsvCapped', True)):
                with self.subTest(Key=Key):
                    self.assertEqual(VALIDATOR.Validate(dict(Metadata, **{Key: Value}), Log,
                        'Aggregate32Structural', File)['State'], 'INCOMPLETE')
            Anchors = [Line for Line in Log.splitlines() if Line.startswith('[Qualification:ClockAnchor]')]
            for Bad in (Log.replace('aggregate-baseline', 'recovery'), Log.replace('FULL_RESERVATION', 'POOLED_SERVICE'),
                        '\n'.join(Anchors[2:] + Anchors[:2]), Log + '\n' + Log,
                        Log.replace('phase_index=1', 'phase_index=0'), Log.replace('phase_index=0 ', ''),
                        '\n'.join(Anchors[Index] for Index in (0, 2, 1, 3, 4, 5)),
                        Log.replace('qpc_before=300 qpc_after=301', 'qpc_before=100 qpc_after=101')):
                self.assertEqual(VALIDATOR.Validate(Metadata, Bad, 'Aggregate32Structural', File)['State'], 'INCOMPLETE')
            Original = File.read_text()
            for Bad in (Original.replace('999,', '1,'), Original.replace('43,42', '43,99'),
                        Original.replace(',36,5,', ',36,99,'), Original.replace(',50,2,', ',1,3,')):
                File.write_text(Bad)
                self.assertEqual(VALIDATOR.Validate(Metadata, Log, 'Aggregate32Structural', File)['State'], 'INCOMPLETE')
            self.assertEqual(VALIDATOR.Validate(Metadata, Log, 'Aggregate32Structural', None)['State'], 'INCOMPLETE')

    def test_aggregate_validator_cli_accepts_only_complete_fixed_case(self):
        for Case, Valid in ((Case, Valid) for Case in ('Aggregate32', 'Aggregate32Structural') for Valid in (True, False)):
            with tempfile.TemporaryDirectory() as Directory:
                Root = Path(Directory)
                Metadata, Log, _ = self.AggregateFixture(Root, Case=Case)
                if not Valid:
                    Metadata['WorkloadArguments'] = ['--reliable-workload-32-structural', '--pooled']
                (Root / 'metadata.json').write_text(json.dumps(Metadata), encoding='utf-8')
                (Root / 'workload.stdout.txt').write_text(Log, encoding='utf-8')
                Result = subprocess.run([sys.executable, '-B', str(ROOT / 'tools/ci/SchedulerTraceValidate.py'), '--root', str(Root),
                    '--case', Case], text=True, capture_output=True, timeout=30,
                    creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
                self.assertEqual(Result.returncode, 0 if Valid else 125, Result.stdout + Result.stderr)
                Coverage = json.loads((Root / 'coverage.json').read_text())
                self.assertEqual(Coverage['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED' if Valid else 'INCOMPLETE')
                self.assertEqual(Coverage['CausalVerdict'], 'NOT_CLAIMED')

    def test_aggregate_complete_rpc_and_operation_evidence_denials(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.AggregateFixture(Path(Directory))
            Lines = Log.splitlines()
            def Changed(Label, Old=None, New=None, Drop=False, Duplicate=False):
                Output = list(Lines)
                Index = next(Index for Index, Line in enumerate(Output) if Line.startswith('[Qualification:' + Label + ']'))
                if Drop: Output.pop(Index)
                elif Duplicate: Output.insert(Index, Output[Index])
                else: Output[Index] = Output[Index].replace(Old, New)
                return '\n'.join(Output)
            Mutations = [('\n'.join(Line for Line in Lines if Line.startswith('[Qualification:ClockAnchor]')), 'anchors-only')]
            for Label in ('AggregatePeerEvidence', 'RemoteChronology', 'RemoteSpan', 'RemoteResourceSpan',
                          'AggregateOperationCoverage', 'AggregateOperationSpan', 'Aggregate'):
                Mutations.extend(((Changed(Label, Drop=True), 'dropped-' + Label),
                                  (Changed(Label, Duplicate=True), 'duplicate-' + Label)))
            for Label, Old, New in (
                    ('AggregatePeerEvidence', 'generation=1', 'generation=2'),
                    ('RemoteSpan', 'phase_index=0', 'phase_index=1'),
                    ('RemoteSpan', 'id=1 ', 'id=9 '),
                    ('RemoteSpan', 'terminal=1', 'terminal=0'),
                    ('RemoteSpan', 'observed_ns=20000', 'observed_ns=19999'),
                    ('RemoteResourceSpan', 'endpoint_order_valid=1', 'endpoint_order_valid=0'),
                    ('RemoteResourceSpan', 'start_sample_before_ns=1119', 'start_sample_before_ns=1121'),
                    ('RemoteResourceSpan', 'thread_cpu_lower_100ns=1', 'thread_cpu_lower_100ns=2'),
                    ('RemoteResourceSpan', 'sleep_delta_valid=1', 'sleep_delta_valid=0'),
                    ('RemoteChronology', 'invalid=0', 'invalid=1'),
                    ('RemoteChronology', 'overflow=0', 'overflow=1'),
                    ('RemoteChronology', 'records=4', 'records=5'),
                    ('Aggregate', 'accepted=4', 'accepted=3'),
                    ('Aggregate', 'completed=4', 'completed=3'),
                    ('Aggregate', 'errors=0', 'errors=1'),
                    ('AggregateOperationCoverage', 'overflow=0', 'overflow=1'),
                    ('AggregateOperationCoverage', 'invalid=0', 'invalid=1'),
                    ('AggregateOperationCoverage', 'SAMPLED_NOT_COMPLETE_CAUSAL_PROOF', 'COMPLETE'),
                    ('AggregateOperationCoverage', 'snapshots=0', 'snapshots=1'),
                    ('AggregateOperationSpan', 'timestamps_valid=1', 'timestamps_valid=0'),
                    ('AggregateOperationSpan', 'generation=1', 'generation=2')):
                Mutations.append((Changed(Label, Old, New), Label + ':' + Old))
            for Bad, Name in Mutations:
                with self.subTest(Name=Name):
                    Result = VALIDATOR.Validate(Metadata, Bad, 'Aggregate32Structural', File)
                    self.assertEqual(Result['State'], 'INCOMPLETE', Result)
                    self.assertEqual(Result['CausalVerdict'], 'NOT_CLAIMED')

    def test_aggregate_missing_single_anchor_cli_retains_incomplete_receipt(self):
        for Boundary in ('BEGIN', 'END'):
            with tempfile.TemporaryDirectory() as Directory:
                Root = Path(Directory)
                Metadata, Log, _ = self.AggregateFixture(Root)
                Lines = Log.splitlines()
                Index = next(Index for Index, Line in enumerate(Lines) if
                    Line.startswith('[Qualification:ClockAnchor] case=aggregate-baseline ') and
                    'boundary=' + Boundary in Line)
                Lines.pop(Index)
                (Root / 'metadata.json').write_text(json.dumps(Metadata), encoding='utf-8')
                (Root / 'workload.stdout.txt').write_text('\n'.join(Lines), encoding='utf-8')
                Result = subprocess.run([sys.executable, '-B', str(ROOT / 'tools/ci/SchedulerTraceValidate.py'),
                    '--root', str(Root), '--case', 'Aggregate32Structural'], text=True, capture_output=True,
                    timeout=30, creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
                self.assertEqual(Result.returncode, 125, Result.stdout + Result.stderr)
                self.assertNotIn('Traceback', Result.stderr)
                self.assertEqual(json.loads((Root / 'coverage.json').read_text())['State'], 'INCOMPLETE')

    def test_aggregate_connection_identity_is_local_to_each_peer_transport(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.AggregateFixture(Path(Directory), SameLocalIdentity=True)
            Result = VALIDATOR.Validate(Metadata, Log, 'Aggregate32Structural', File)
            self.assertEqual(Result['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED', Result)
            Lines = Log.splitlines()
            for Index, Line in enumerate(Lines):
                if 'case=aggregate-overload ' in Line and 'peer=0 ' in Line:
                    Lines[Index] = Line.replace('generation=1', 'generation=2')
            Result = VALIDATOR.Validate(Metadata, '\n'.join(Lines), 'Aggregate32Structural', File)
            self.assertEqual(Result['State'], 'INCOMPLETE', Result)

    def test_aggregate_failed_rpc_outcomes_and_inline_callback_are_retained(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.AggregateFixture(Path(Directory))
            Prefix = Log[:Log.index('[Qualification:ClockAnchor] case=aggregate-overload')].rstrip()
            for Accepted in (False, True):
                Lines = Prefix.splitlines()
                SpanIndex = next(Index for Index, Line in enumerate(Lines) if Line.startswith('[Qualification:RemoteSpan]'))
                ResourceIndex = SpanIndex + 1
                Span = dict(Part.split('=', 1) for Part in Lines[SpanIndex].split()[1:])
                Resource = dict(Part.split('=', 1) for Part in Lines[ResourceIndex].split()[1:])
                Span.update(outcome='MISSING_AT_CASE_END' if Accepted else 'REJECTED', accepted=str(int(Accepted)),
                            terminal='0', end_step='0', end_ns='0', end_tid='0', terminal_status='-1', payload_matched='0')
                Resource.update(terminal='0', end_ns='0', end_tid='0', endpoint_order_valid='0',
                                end_sample_before_ns='0', end_sample_after_ns='0', sleep_delta_valid='0')
                for Key in list(Resource):
                    if Key.startswith('end_'):
                        Resource[Key] = '0'
                    if '_cpu_lower_' in Key or '_cpu_upper_' in Key or Key.startswith('measured_sleep_'):
                        Resource[Key] = 'NOT_MEASURED'
                Lines[SpanIndex] = '[Qualification:RemoteSpan] ' + ' '.join(Key + '=' + Value for Key, Value in Span.items())
                Lines[ResourceIndex] = '[Qualification:RemoteResourceSpan] ' + ' '.join(Key + '=' + Value for Key, Value in Resource.items())
                SummaryIndex = next(Index for Index, Line in enumerate(Lines) if Line.startswith('[Qualification:Aggregate]') and 'peer=0 ' in Line)
                Lines[SummaryIndex] = Lines[SummaryIndex].replace('completed=4', 'completed=3').replace(
                    'accepted=4', 'accepted=4' if Accepted else 'accepted=3').replace('errors=0', 'errors=0' if Accepted else 'errors=1')
                Result = VALIDATOR.Validate(dict(Metadata, ChildExitCode=17), '\n'.join(Lines), 'Aggregate32Structural', File)
                self.assertEqual(Result['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED', Result)
                self.assertEqual(Result['CausalVerdict'], 'NOT_CLAIMED')
                self.assertEqual(VALIDATOR.Validate(Metadata, '\n'.join(Lines), 'Aggregate32Structural', File)['State'], 'INCOMPLETE')
            # The real StartRequest may invoke an accepted terminal callback
            # synchronously before Submitted observes its return; do not reorder it.
            Lines = Log.splitlines()
            Index = next(Index for Index, Line in enumerate(Lines) if Line.startswith('[Qualification:RemoteSpan]'))
            Lines[Index] = Lines[Index].replace('submitted_step=1', 'submitted_step=3').replace('submitted_ns=1125', 'submitted_ns=1135')
            Result = VALIDATOR.Validate(Metadata, '\n'.join(Lines), 'Aggregate32Structural', File)
            self.assertEqual(Result['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED', Result)

    def ReleaseWorkloadSteps(self, Workflow):
        Names = ('Run qualified reliable workload timing in Release',
                 'Run qualified pooled structural32 workload',
                 'Run qualified FULL_RESERVATION workload',
                 'Run qualified ordinary32 workload',
                 'Run qualified structural32 workload')
        for Name in Names:
            self.assertEqual(Workflow.count('      - name: ' + Name + '\n'), 1)
        Positions = [Workflow.index('      - name: ' + Name + '\n') for Name in Names]
        self.assertEqual(Positions, sorted(Positions))
        return [Workflow[Start:Workflow.index('      - name:', Start + 20)] for Start in Positions]

    def test_normal_ci_preserves_all_direct_workloads_without_optional_capture(self):
        Workflow = (ROOT / '.github/workflows/native-ci.yml').read_text()
        Steps = self.ReleaseWorkloadSteps(Workflow)
        Commands = '\n'.join(Steps)
        Arguments = ('--pooled --reliable-workload', '--pooled --reliable-workload-32-structural',
                     '--reliable-workload', '--reliable-workload-32', '--reliable-workload-32-structural')
        FixedCommands = ['build-ci\\gargantuan_game_session_real_transport_tests.exe ' + Flags + '\n'
                         for Flags in Arguments]
        for Step, Command in zip(Steps, FixedCommands):
            self.assertEqual(Commands.count(Command), 1)
            self.assertIn('        timeout-minutes: 10\n', Step)
            self.assertIn("        if: \"!(github.event_name == 'workflow_dispatch' && (inputs.scheduler_trace || inputs.scheduler_pair_diagnostic || inputs.scheduler_ack_cycle_diagnostic))\"\n", Step)
            self.assertIn('        shell: cmd\n', Step)
            self.assertIn(Command + '          if not %errorlevel%==0 exit /b %errorlevel%', Step)
            self.assertEqual(Step.count('gargantuan_game_session_real_transport_tests.exe '), 1)
        self.assertEqual(Commands.count('if not %errorlevel%==0 exit /b %errorlevel%'), 5)
        self.assertNotIn('if errorlevel 1', Commands)
        Positions = [Commands.index(Command) for Command in FixedCommands]
        self.assertEqual(Positions, sorted(Positions))
        self.assertNotIn('SchedulerTrace.ps1', Commands)
        self.assertNotIn('scheduler-trace.exe', Commands)
        self.assertNotIn('SCHEDULER_TRACE', Commands)
        Manual = Workflow[Workflow.index('      - name: Trace one FULL'):Workflow.index('      - name: Trace fixed FULL')]
        self.assertIn("github.event_name == 'workflow_dispatch' && inputs.scheduler_trace", Manual)
        self.assertEqual(Manual.count('& tools/ci/SchedulerTrace.ps1'), 1)
        Build = Workflow[Workflow.index('      - name: Build bounded scheduler diagnostic'):Workflow.index('      - name: Trace one FULL')]
        self.assertIn("        if: github.event_name == 'workflow_dispatch' && (inputs.scheduler_trace || inputs.scheduler_pair_diagnostic || inputs.scheduler_ack_cycle_diagnostic)\n", Build)
        self.assertIn('test_scheduler_trace.py', Build)
        self.assertIn('SCHEDULER_TRACE_TEST_HELPER=', Build)
        self.assertEqual(Build.count('if not %errorlevel%==0 exit /b %errorlevel%'), 3)
        self.assertNotIn('if errorlevel 1', Build)
        RoutineStart = Workflow.index('      - name: Verify pinned Farm32 control and evidence tooling')
        Routine = Workflow[RoutineStart:Workflow.index('      - name:', RoutineStart + 20)]
        self.assertIn("python -m unittest discover -s tests -p 'test_scheduler_trace.py' -v", Routine)
        self.assertNotIn('SCHEDULER_TRACE_TEST_HELPER', Routine)
        self.assertNotIn('cl /', Routine)
        self.assertIn("'Windows causal diagnostic - not qualification'", Workflow)
        UploadStart = Workflow.index('      - name: Upload native CI diagnostics')
        Upload = Workflow[UploadStart:Workflow.index('      - name:', UploadStart + 20)]
        self.assertIn('        if: always()', Upload)
        # Trace directories and executables stay on the runner. Only the pair
        # report belongs in the public artifact alongside ordinary CI receipts.
        Paths = [Line.strip() for Line in Upload.splitlines() if Line.startswith('            ')]
        self.assertEqual([Path for Path in Paths if 'scheduler-trace' in Path],
                         ['build-ci/scheduler-trace-pair.json'])
        self.assertFalse(any(Path.endswith('.exe') for Path in Paths))
        Wrapper = (ROOT / 'tools/ci/SchedulerTrace.ps1').read_text()
        for Suffix in ('', '-aggregate32-structural', '-aggregate32', '-pooled-aggregate32-structural', '-pooled-full'):
            self.assertIn("Binary='build-ci/gargantuan_game_session_real_transport_tests.exe'; "
                          f"Output='build-ci/scheduler-trace{Suffix}'", Wrapper)

    @unittest.skipUnless(os.name == 'nt', 'Windows cmd exit semantics')
    def test_direct_workloads_route_exact_once_and_stop_on_signed_failures(self):
        Workflow = (ROOT / '.github/workflows/native-ci.yml').read_text()
        Bodies = [Step[Step.index('        run: |\n') + len('        run: |\n'):]
                  for Step in self.ReleaseWorkloadSteps(Workflow)]
        Commands = '\n'.join(Line[10:] for Body in Bodies for Line in Body.splitlines()) + '\n'
        Replacements = (
            ('build-ci\\gargantuan_game_session_real_transport_tests.exe --pooled --reliable-workload\n', 'POOLED'),
            ('build-ci\\gargantuan_game_session_real_transport_tests.exe --pooled --reliable-workload-32-structural\n', 'POOLED32'),
            ('build-ci\\gargantuan_game_session_real_transport_tests.exe --reliable-workload\n', 'FULL'),
            ('build-ci\\gargantuan_game_session_real_transport_tests.exe --reliable-workload-32\n', 'UNPOOLED32'),
            ('build-ci\\gargantuan_game_session_real_transport_tests.exe --reliable-workload-32-structural\n', 'AGGREGATE'))
        for Command, Label in Replacements:
            self.assertEqual(Commands.count(Command), 1)
            Commands = Commands.replace(Command, 'call :Record ' + Label + '\n')
        for InheritedTraceFlag in ('false', 'true'):
            for Code, FailedCase in ((Code, Case) for Code in (0, 17, -1073740791, -1)
                                     for Case in ('POOLED', 'POOLED32', 'FULL', 'UNPOOLED32', 'AGGREGATE')):
                with tempfile.TemporaryDirectory() as Directory:
                    Root = Path(Directory)
                    Prelude = '@echo off\nset "SCHEDULER_TRACE=' + InheritedTraceFlag + '"\n'
                    (Root / 'route.cmd').write_text(Prelude + Commands + '\nexit /b 0\n:Record\n' +
                        'echo %1>>order.txt\nif "%1"=="' + FailedCase + '" exit /b ' + str(Code) + '\nexit /b 0\n')
                    Result = subprocess.run(['cmd', '/d', '/c', str(Root / 'route.cmd')], cwd=Root,
                        text=True, capture_output=True, timeout=30, creationflags=subprocess.CREATE_NO_WINDOW)
                    self.assertEqual(Result.returncode & 0xffffffff, Code & 0xffffffff, Result.stdout + Result.stderr)
                    Expected = ['POOLED', 'POOLED32', 'FULL', 'UNPOOLED32', 'AGGREGATE']
                    if Code:
                        Expected = Expected[:Expected.index(FailedCase) + 1]
                    self.assertEqual((Root / 'order.txt').read_text().splitlines(), Expected)

    @unittest.skipUnless(os.name == 'nt', 'Windows cmd exit semantics')
    def test_cmd_guard_preserves_signed_native_failures_before_later_success(self):
        for Code in (0, 17, -1073740791, -1):
            with tempfile.TemporaryDirectory() as Directory:
                Root = Path(Directory)
                Script = Root / 'guard.cmd'
                Script.write_text('@echo off\npwsh -NoProfile -Command "exit ' + str(Code) + '"\n' +
                    'if not %errorlevel%==0 exit /b %errorlevel%\necho continued>continued.txt\nexit /b 0\n')
                Result = subprocess.run(['cmd', '/d', '/c', str(Script)], cwd=Root, text=True,
                    capture_output=True, timeout=30, creationflags=subprocess.CREATE_NO_WINDOW)
                self.assertEqual(Result.returncode & 0xffffffff, Code & 0xffffffff,
                                 Result.stdout + Result.stderr)
                self.assertEqual((Root / 'continued.txt').exists(), Code == 0)
        # Reproduce the original cmd guard defect without running a workload.
        with tempfile.TemporaryDirectory() as Directory:
            Root = Path(Directory)
            Script = Root / 'old-guard.cmd'
            Script.write_text('@echo off\npwsh -NoProfile -Command "exit -1073740791"\n' +
                'if errorlevel 1 exit /b %errorlevel%\necho continued>continued.txt\nexit /b 0\n')
            Result = subprocess.run(['cmd', '/d', '/c', str(Script)], cwd=Root, text=True,
                capture_output=True, timeout=30, creationflags=subprocess.CREATE_NO_WINDOW)
            self.assertEqual(Result.returncode, 0)
            self.assertTrue((Root / 'continued.txt').is_file())
    def StatsFixture(self, Root):
        Metadata, Log = self.Fixture()
        Metadata.update(WorkloadCase='AckStats', ChildExitCode=1, UnsupportedLifecycleEvents=0, DecodedRows=2)
        Log = Log.replace('case=recovery', 'case=ackstats-control').replace('profile=FULL_RESERVATION', 'profile=ACK_STATS')
        Log += '\n[Qualification:AckStatsServiceThread] case=ackstats-control sequence=0 pid=42 native_tid=44 native_valid=1 qpc_before=30 qpc_after=31 qpc_frequency=10000000'
        Log += '\n[Qualification:AckStatsNativeSnapshot] case=ackstats-control stage=grant-failure side=sender token=7 available=1 native_us=3000000050000 pid=42 native_tid=43 native_valid=1 qpc_before=400 qpc_after=402 qpc_frequency=10000000'
        Log += '\n[Qualification:AckStatsDiagnostic] thread_count=1 valid=1'
        for Index, Phase in enumerate(range(1, 6)):
            Log += '\n[Qualification:AckStatsServiceTiming] sequence=' + str(Index) + ' phase=' + str(Phase) + \
                ' pid=42 native_tid=' + ('43' if Phase == 1 else '44') + \
                ' clock_valid=1 qpc_begin=100 qpc_end=110 qpc_frequency=10000000 count=1 bytes=0 detail=3 result=0 error=0 flags=0'
        Log += '\n[Qualification:AckStatsTimingSummary] records=5 retained=5 capacity=65536 overflow=0 sink_cleared=1 valid=1 scope=control'
        File = Root / 'scheduler.csv'
        with File.open('w', encoding='ascii', newline='') as Stream:
            Writer = csv.DictWriter(Stream, fieldnames=VALIDATOR.CSV_FIELDS)
            Writer.writeheader()
            for Tick, Opcode in ((20, 1), (800, 2)):
                Writer.writerow({'Qpc': Tick, 'Opcode': Opcode, 'Version': 3, 'TargetTid': 44, 'TargetPid': 42})
        return Metadata, Log, File

    def test_ack_stats_snapshot_and_service_lifecycle_without_workload(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.StatsFixture(Path(Directory))
            Result = VALIDATOR.Validate(Metadata, Log, 'AckStats', File)
            self.assertEqual(Result['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED', Result)
            self.assertEqual(Result['ServiceThreadCount'], 1)
            self.assertEqual(Result['NativeClockMapping'], 'SNAPSHOT_BRACKETS_ONLY_NO_GLOBAL_OFFSET')
            self.assertEqual(Result['FiniteGrantTimestampResolutionNs'], 1000)
            self.assertEqual(Result['NativePhaseRecordCount'], 5)
            for Old, New in (('phase=5', 'phase=6'), ('sink_cleared=1', 'sink_cleared=0'),
                             ('scope=control', 'scope=prompt'),
                             ('records=5 retained=5', 'records=6 retained=5'),
                             ('overflow=0 sink_cleared=1', 'overflow=1 sink_cleared=1'),
                             ('qpc_begin=100', 'qpc_begin=999'),
                             ('phase=3 pid=42 native_tid=44', 'phase=3 pid=42 native_tid=43')):
                self.assertEqual(VALIDATOR.Validate(Metadata, Log.replace(Old, New), 'AckStats', File)['State'], 'INCOMPLETE')
            Missing = '\n'.join(Line for Line in Log.splitlines() if 'ServiceTiming]' not in Line and 'TimingSummary]' not in Line)
            self.assertEqual(VALIDATOR.Validate(Metadata, Missing, 'AckStats', File)['State'], 'INCOMPLETE')

    def test_funded_ack_cycle_exact_arguments_and_service_lifecycle_without_workload(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.StatsFixture(Path(Directory))
            Metadata.update(WorkloadCase='AckCycleFunded', WorkloadArguments=['--ack-cycle-funded', '1348'])
            Log = Log.replace('AckStats', 'AckCycle').replace('ackstats-control', 'ackcycle-funded').replace(
                'profile=ACK_STATS', 'profile=ACK_CYCLE_FUNDED').replace(' scope=control', '')
            Result = VALIDATOR.Validate(Metadata, Log, 'AckCycleFunded', File)
            self.assertEqual(Result['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED', Result)
            self.assertEqual(Result['ServiceThreadCount'], 1)
            self.assertEqual(Result['NativePhaseRecordCount'], 5)
            self.assertEqual(Result['CausalVerdict'], 'NOT_CLAIMED')
            self.assertEqual(Metadata['ChildExitCode'], 1, 'retained native failure must remain failed')
            for Arguments in (['--ack-stats-boundary'], ['--ack-cycle-funded'], ['1348', '--ack-cycle-funded'],
                              ['--ack-cycle-funded', '1347'], ['--ack-cycle-funded', '1348', '--extra']):
                self.assertEqual(VALIDATOR.Validate(dict(Metadata, WorkloadArguments=Arguments), Log,
                    'AckCycleFunded', File)['State'], 'INCOMPLETE')
            for Old, New in (('ackcycle-funded', 'ackstats-prompt'), ('profile=ACK_CYCLE_FUNDED', 'profile=ACK_STATS'),
                             ('pid=42 native_tid=44', 'pid=9 native_tid=44'), ('native_us=3000000050000', 'native_us=0'),
                             ('available=1', 'available=0'), ('qpc_before=400', 'qpc_before=950'),
                             ('thread_count=1 valid=1', 'thread_count=1 valid=0'), ('phase=5', 'phase=6'),
                             ('overflow=0 sink_cleared=1', 'overflow=1 sink_cleared=1'),
                             ('sink_cleared=1', 'sink_cleared=0'), ('qpc_begin=100', 'qpc_begin=999'),
                             ('clock_valid=1', 'clock_valid=0'), ('records=5 retained=5', 'records=6 retained=5'),
                             ('pid=42 native_tid=44 clock_valid', 'pid=42 native_tid=99 clock_valid'),
                             ('phase=3 pid=42 native_tid=44', 'phase=3 pid=42 native_tid=43')):
                self.assertEqual(VALIDATOR.Validate(Metadata, Log.replace(Old, New), 'AckCycleFunded', File)['State'], 'INCOMPLETE')
            self.assertEqual(VALIDATOR.Validate(dict(Metadata, EventsLost=1), Log, 'AckCycleFunded', File)['State'], 'INCOMPLETE')
            self.assertEqual(VALIDATOR.Validate(dict(Metadata, UnsupportedLifecycleEvents=1), Log,
                'AckCycleFunded', File)['State'], 'INCOMPLETE')

    def test_funded_ack_cycle_is_fixed_diagnostic_only_not_a_qualification_retry(self):
        Workflow = (ROOT / '.github/workflows/native-ci.yml').read_text()
        Name = '      - name: Trace exact funded ACK cycle without qualification'
        Start = Workflow.index(Name)
        Step = Workflow[Start:Workflow.index('      - name:', Start + len(Name))]
        self.assertIn("if: github.event_name == 'workflow_dispatch' && inputs.scheduler_ack_cycle_diagnostic", Step)
        self.assertEqual(Step.count('& tools/ci/SchedulerTrace.ps1 -Case AckCycleFunded'), 1)
        self.assertIn('if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }', Step)
        self.assertIn('inputs.scheduler_trace && inputs.scheduler_ack_cycle_diagnostic', Workflow)
        self.assertIn('inputs.scheduler_pair_diagnostic && inputs.scheduler_ack_cycle_diagnostic', Workflow)
        QualificationGuard = (
            "if: github.event_name == 'workflow_dispatch' && !inputs.scheduler_trace && "
            '!inputs.scheduler_pair_diagnostic && !inputs.scheduler_ack_cycle_diagnostic'
        )
        for StepName in (
            'Freeze Runtime6 physical GPU probes',
            'Upload Runtime6 physical GPU probes',
            'Package qualified 32-client physical candidate',
            'Upload qualified 32-client physical candidate',
        ):
            Marker = f'      - name: {StepName}'
            self.assertEqual(Workflow.count(Marker), 1)
            StepStart = Workflow.index(Marker)
            StepEnd = Workflow.find('      - name:', StepStart + len(Marker))
            GuardedStep = Workflow[StepStart:StepEnd if StepEnd >= 0 else None]
            self.assertIn(QualificationGuard, GuardedStep)
        for StepName in ('Freeze Runtime6 physical GPU probes', 'Upload Runtime6 physical GPU probes'):
            StepStart = Workflow.index(f'      - name: {StepName}')
            StepEnd = Workflow.find('      - name:', StepStart + len(StepName))
            self.assertIn('continue-on-error: true', Workflow[StepStart:StepEnd])
        Wrapper = (ROOT / 'tools/ci/SchedulerTrace.ps1').read_text()
        self.assertIn("Binary='build-ci/gargantuan_real_transport_tests.exe'; "
                      "Output='build-ci/scheduler-trace-ack-cycle-funded'", Wrapper)
        self.assertNotIn('build-ci/scheduler-trace-ack-cycle-funded/', Workflow)
        self.assertIn("Argument=@('--ack-cycle-funded','1348'); Command='--run-ack-cycle-funded'", Wrapper)
        self.assertIn("$Info.Environment['GARGANTUAN_SCHEDULER_ACK_CYCLE'] = '1'", Wrapper)
        self.assertIn("$First = & $InvokeCase 'Full'", Wrapper)
        self.assertIn("$Results += (& $InvokeCase 'AckStats')", Wrapper)
        Native = (ROOT / 'tools/ci/SchedulerTrace.cpp').read_text()
        self.assertIn('L"--ack-cycle-funded", "AckCycleFunded", false, L"1348"', Native)
        self.assertIn('std::wstring(Args[1]) == L"--run-ack-cycle-funded"', Native)
        Cycle = (ROOT / 'tests/GnsAckCycleFixture.hpp').read_text()
        Failure = Cycle[Cycle.index('if (Failure == Fault::None &&'):]
        self.assertIn('SelectedTimingValid(*Final, Token, Bytes, Selected, Token * Bytes)', Failure)
        self.assertIn('if (!GnsFourGrantFixture::SelectedTimingValid', Failure)
        self.assertLess(Failure.index('DumpFailure(std::cerr, Token, *Final)'), Failure.index('throw std::runtime_error'))
        self.assertIn('AckStatsTimingEvidence::Session Diagnostic(true)', Cycle)
        self.assertIn('AckStatsTimingEvidence::Arm DiagnosticArm(Prompt, true)', Cycle)
        self.assertIn('const auto &Event = Sample.LastCompletedStructuralSegmentEvents[Index]', Cycle)
        Observer = (ROOT / 'tests/AckStatsTimingEvidence.hpp').read_text()
        Clear = Observer.index('SinkCleared = SteamNetworkingSocketsLib::GargantuanSetServiceTimingSink(nullptr)')
        self.assertLess(Clear, Observer.index('[Qualification:AckCycleServiceTiming]'))
        self.assertIn('if (Index >= Buffer.Records.size())', Observer)
        self.assertIn('Timing = std::make_unique<ServiceTimingBuffer>()', Observer)
        Constructor = Observer[Observer.index('explicit Session('):Observer.index('~Session()')]
        self.assertLess(Constructor.index('if (!Active) return;'), Constructor.index('std::make_unique<ServiceTimingBuffer>()'))
        self.assertNotIn('if (Cycle)', Constructor)
        self.assertIn('[Qualification:AckStatsServiceTiming]', Observer)
        self.assertIn('[Qualification:AckStatsTimingSummary]', Observer)
        Stats = (ROOT / 'tests/GnsAckStatsBoundaryFixture.hpp').read_text()
        Run = Stats[Stats.index('inline bool Run(bool DiagnosticPerformance = false)'):]
        self.assertLess(Run.index('Observe(false, DiagnosticPerformance);'), Run.index('Diagnostic.StopTiming();'))
        self.assertLess(Run.index('Diagnostic.StopTiming();'), Run.index('Observe(true, DiagnosticPerformance);'))

    def test_ack_stats_bad_snapshots_lifecycle_and_bounds_fail(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.StatsFixture(Path(Directory))
            for Old, New in (('thread_count=1', 'thread_count=17'), ('pid=42 native_tid=44', 'pid=9 native_tid=44'),
                    ('native_us=3000000050000', 'native_us=0'), ('available=1', 'available=0'),
                    ('qpc_before=400', 'qpc_before=950'), ('sequence=0', 'sequence=1'),
                    ('side=sender', 'side=unknown'), ('thread_count=1 valid=1', 'thread_count=1 valid=0')):
                with self.subTest(Old=Old):
                    self.assertIn(Old, Log)
                    self.assertEqual(VALIDATOR.Validate(Metadata, Log.replace(Old, New), 'AckStats', File)['State'], 'INCOMPLETE')
            Changed = dict(Metadata, ChildExitCode=0)
            self.assertEqual(VALIDATOR.Validate(Changed, Log, 'AckStats', File)['State'], 'INCOMPLETE')
            OriginalCsv = File.read_text()
            for Old, New in (('44,42', '44,99'), ('800,', '19,'), (',2,3,', ',1,3,')):
                self.assertIn(Old, OriginalCsv)
                File.write_text(OriginalCsv.replace(Old, New))
                self.assertEqual(VALIDATOR.Validate(Metadata, Log, 'AckStats', File)['State'], 'INCOMPLETE')
            for Data in ('Qpc,Opcode,TargetTid,TargetPid\n20,1,44,99\n800,2,44,99\n',
                         'Qpc,Opcode,TargetTid,TargetPid\n20,1,44,42\n',
                         'Qpc,Opcode,TargetTid,TargetPid\n800,2,44,42\n20,1,44,42\n'):
                File.write_text(Data)
                self.assertEqual(VALIDATOR.Validate(Metadata, Log, 'AckStats', File)['State'], 'INCOMPLETE')

    def test_successful_ack_stats_requires_both_retained_service_lifetimes(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.StatsFixture(Path(Directory))
            Metadata.update(ChildExitCode=0, DecodedRows=4)
            Lines = Log.splitlines()
            Control = [Line.replace('steady_ns=90000 qpc_before=900 qpc_after=901',
                                    'steady_ns=45000 qpc_before=450 qpc_after=451') for Line in Lines[:2]]
            Prompt = [Line.replace('ackstats-control', 'ackstats-prompt').replace(
                'steady_ns=1000 qpc_before=10 qpc_after=11', 'steady_ns=50000 qpc_before=500 qpc_after=501') for Line in Lines[:2]]
            Log = '\n'.join(Control + Prompt + Lines[2:4] + [
                Lines[2].replace('ackstats-control', 'ackstats-prompt').replace('sequence=0', 'sequence=1').replace(
                    'qpc_before=30 qpc_after=31', 'qpc_before=520 qpc_after=521'),
                Lines[3].replace('ackstats-control', 'ackstats-prompt').replace(
                    'qpc_before=400 qpc_after=402', 'qpc_before=600 qpc_after=602'),
                Lines[4].replace('thread_count=1', 'thread_count=2')] + Lines[5:11])
            with File.open('w', encoding='ascii', newline='') as Stream:
                Writer = csv.DictWriter(Stream, fieldnames=VALIDATOR.CSV_FIELDS)
                Writer.writeheader()
                for Tick, Opcode in ((20, 1), (440, 2), (510, 1), (800, 2)):
                    Writer.writerow({'Qpc': Tick, 'Opcode': Opcode, 'Version': 3, 'TargetTid': 44, 'TargetPid': 42})
            Result = VALIDATOR.Validate(Metadata, Log, 'AckStats', File)
            self.assertEqual(Result['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED', Result)
            self.assertEqual(Result['ServiceThreadCount'], 2)
            self.assertEqual(Result['NativePhaseRecordCount'], 5)
            Gap = Log.replace('qpc_begin=100 qpc_end=110', 'qpc_begin=480 qpc_end=490')
            self.assertEqual(VALIDATOR.Validate(Metadata, Gap, 'AckStats', File)['State'], 'INCOMPLETE')
            PromptRows = Log.replace('qpc_begin=100 qpc_end=110', 'qpc_begin=600 qpc_end=610')
            self.assertEqual(VALIDATOR.Validate(Metadata, PromptRows, 'AckStats', File)['State'], 'INCOMPLETE')

    def test_wrapper_rejects_arbitrary_case_and_pair_case_combination(self):
        for Arguments in (['-Case', 'arbitrary'], ['-Pair', '-Case', 'Full'],
                          ['-Pair', '-Case', 'Aggregate32Structural'], ['-Pair', '-Case', 'Aggregate32'],
                          ['-Pair', '-Case', 'PooledAggregate32Structural'], ['-Pair', '-Case', 'PooledFull']):
            Result = subprocess.run(['pwsh', '-NoProfile', '-File', str(ROOT / 'tools/ci/SchedulerTrace.ps1'), *Arguments],
                text=True, capture_output=True, timeout=30, creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
            self.assertNotEqual(Result.returncode, 0)
    def Fixture(self):
        Metadata = {"Format": "GargantuanSchedulerTrace", "Version": 1}
        for Name in ("StartStatus", "QueryStatus", "StopStatus", "EventsLost", "LogBuffersLost", "RealTimeBuffersLost",
                     "HeaderEventsLost", "HeaderBuffersLost", "DecodeOpenStatus", "DecodeProcessStatus", "UnsupportedEvents"):
            Metadata[Name] = 0
        for Name in ("DiagnosticComplete", "ChildResumed", "ChildTreeReaped"):
            Metadata[Name] = True
        for Name in ("TimedOut", "ChildLogCapped", "ChildLogFailed", "CsvCapped", "DecodeTimedOut"):
            Metadata[Name] = False
        Metadata.update(RequestedChildCreationFlags=134742052, ControllerPriorityClass=16384,
                        ChildPriorityClass=32, ChildThreadPriority=0, PriorityQueryError=0,
                        PriorityVerifiedBeforeResume=True,
                        ChildLaunchAttempts=1, ClockType=1, QpcFrequency=10000000, ControllerQpcFrequency=10000000,
                        ControllerStartQpc=1, AfterTraceStartQpc=2, BeforeChildResumeQpc=3, AfterChildExitQpc=1000,
                        ControllerEndQpc=1001, HeaderStartFileTime=1, HeaderEndFileTime=2,
                        ChildPid=42, ChildMainTid=43, MainFirstQpc=4, MainLastQpc=999)
        Lines = []
        for Boundary, Tick in (("BEGIN", 10), ("END", 900)):
            Lines.append(f"[Qualification:ClockAnchor] case=recovery profile=FULL_RESERVATION boundary={Boundary} pid=42 native_tid=43 native_valid=1 steady_ns={Tick * 100} qpc_before={Tick} qpc_after={Tick + 1} qpc_frequency=10000000")
        return Metadata, "\n".join(Lines)

    def test_loss_free_fixture_window_retained_without_causal_claim(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.FullFixture(Path(Directory))
            Result = VALIDATOR.Validate(Metadata, Log, 'Full', File)
            self.assertEqual(Result["State"], "LOSS_FREE_ANCHOR_WINDOW_RETAINED", Result)
            self.assertEqual(Result["CausalVerdict"], "NOT_CLAIMED")
            self.assertEqual(Result['CompleteFullCases'], 8)
            self.assertEqual(Result['CompleteRemoteRecords'], 16)
            self.assertEqual(Result['ActionNativeTid'], 'NOT_MEASURED')

    def test_full_complete_ordered_prefix_retains_original_failure_only(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.FullFixture(Path(Directory), Exit=17, Cases=2)
            Result = VALIDATOR.Validate(Metadata, Log, 'Full', File)
            self.assertEqual(Result['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED', Result)
            self.assertEqual(Result['NativeQualification'], 'CHILD_FAILED')
            self.assertEqual(Result['NativeChildExitCode'], 17)
            self.assertEqual(VALIDATOR.Validate(dict(Metadata, ChildExitCode=0), Log, 'Full', File)['State'], 'INCOMPLETE')
            for Bad in (Log.replace('case=small', 'case=recovery'), Log + '\n' + Log,
                        Log.replace('boundary=END', 'boundary=BEGIN'), Log.replace('case=upper', 'case=mixed')):
                self.assertEqual(VALIDATOR.Validate(Metadata, Bad, 'Full', File)['State'], 'INCOMPLETE')

    def test_full_missing_duplicate_overflow_and_endpoint_denials(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.FullFixture(Path(Directory))
            for Old, New in (('capacity=1062', 'capacity=208'), ('capacity=29', 'capacity=30'),
                             ('invalid=0', 'invalid=1'), ('overflow=0', 'overflow=1'),
                             ('records=2', 'records=1'), ('rpc_count=1', 'rpc_count=2'),
                             ('action_count=1', 'action_count=0'), ('start_tid=43', 'start_tid=44'),
                             ('submitted_ns=1105', 'submitted_ns=1099'),
                             ('end_sample_after_ns=1111', 'end_sample_after_ns=1109'),
                             ('thread_cpu_lower_100ns=1', 'thread_cpu_lower_100ns=2'),
                             ('observed_ns=10001', 'observed_ns=9999'),
                             ('phase=observer', 'phase=sleep'), ('native_tid=43 start_ns', 'native_tid=44 start_ns')):
                with self.subTest(Old=Old):
                    self.assertIn(Old, Log)
                    self.assertEqual(VALIDATOR.Validate(Metadata, Log.replace(Old, New), 'Full', File)['State'], 'INCOMPLETE')
            for Label in ('RemoteSpan', 'RemoteResourceSpan', 'ActionSpan', 'WorkloadPhaseSpan', 'WorkloadCpu'):
                Lines = Log.splitlines()
                Removed = next(Line for Line in Lines if Line.startswith('[Qualification:' + Label + ']'))
                Lines.remove(Removed)
                self.assertEqual(VALIDATOR.Validate(Metadata, '\n'.join(Lines), 'Full', File)['State'], 'INCOMPLETE')
                self.assertEqual(VALIDATOR.Validate(Metadata, Log + '\n' + Removed, 'Full', File)['State'], 'INCOMPLETE')
            self.assertEqual(VALIDATOR.Validate(Metadata, Log, 'Full', None)['State'], 'INCOMPLETE')
            File.write_text(File.read_text().replace(',36,5,', ',36,99,'))
            self.assertEqual(VALIDATOR.Validate(Metadata, Log, 'Full', File)['State'], 'INCOMPLETE')

    def test_full_inline_callback_and_unmeasured_action_cpu_are_not_retimed(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.FullFixture(Path(Directory))
            Lines = Log.splitlines()
            Index = next(Index for Index, Line in enumerate(Lines) if Line.startswith('[Qualification:RemoteSpan]'))
            Lines[Index] = Lines[Index].replace('submitted_ns=1105', 'submitted_ns=1115').replace('submitted_step=1', 'submitted_step=3')
            Log = '\n'.join(Lines)
            Log = Log.replace('thread_cpu_ms=0', 'thread_cpu_ms=NOT_MEASURED')
            Result = VALIDATOR.Validate(Metadata, Log, 'Full', File)
            self.assertEqual(Result['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED', Result)
            self.assertIn('thread_cpu_ms', Result['UnknownResourceFields'])

    def test_full_initial_cross_case_and_action_identity_gaps_fail(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.FullFixture(Path(Directory))
            for Old, New in ((' id=1 ', ' id=99 '), (' id=3 ', ' id=99 '),
                             ('sequence=1 ', 'sequence=99 '), ('sequence=2 ', 'sequence=99 ')):
                self.assertIn(Old, Log)
                Result = VALIDATOR.Validate(Metadata, Log.replace(Old, New), 'Full', File)
                self.assertEqual(Result['State'], 'INCOMPLETE', Result)

    def test_full_final_post_anchor_observation_bound_uses_measured_child_exit(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.FullFixture(Path(Directory))
            # Last END is steady_ns=87000/qpc_before=870; child exit=1000
            # and QPC frequency=10MHz give conservative upper endpoint100000ns.
            Changed = Log.replace('observed_ns=87001', 'observed_ns=100000')
            Result = VALIDATOR.Validate(Metadata, Changed, 'Full', File)
            self.assertEqual(Result['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED', Result)
            self.assertEqual(VALIDATOR.Validate(Metadata, Changed.replace('observed_ns=100000',
                'observed_ns=100001'), 'Full', File)['State'], 'INCOMPLETE')
            for Bad in (0, -1, None, True):
                Result = VALIDATOR.Validate(dict(Metadata, QpcFrequency=Bad), Log, 'Full', File)
                self.assertEqual(Result['State'], 'INCOMPLETE', Result)
            self.assertEqual(VALIDATOR.Validate(Metadata, Log.replace('steady_ns=87000',
                'steady_ns=87101'), 'Full', File)['State'], 'INCOMPLETE')
            Metadata, Log, File = self.FullFixture(Path(Directory), Exit=17, Cases=1)
            Lines = Log.splitlines()
            Index = next(Index for Index, Line in enumerate(Lines) if Line.startswith('[Qualification:ActionSpan]'))
            Lines[Index] = Lines[Index].replace('outcome=COMPLETED', 'outcome=MISSING_AT_CASE_END').replace(
                'observed_end_ns=1060', 'observed_end_ns=100001')
            Lines = [Line.replace('action_count=1', 'action_count=0').replace('observed_ns=10001', 'observed_ns=100001')
                     for Line in Lines]
            self.assertEqual(VALIDATOR.Validate(Metadata, '\n'.join(Lines), 'Full', File)['State'], 'INCOMPLETE')

    def test_full_failed_missing_or_rejected_original_endpoints_remain_unmeasured(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.FullFixture(Path(Directory), Exit=17, Cases=1)
            for Accepted in (False, True):
                Lines = Log.splitlines()
                SpanIndex = next(Index for Index, Line in enumerate(Lines) if Line.startswith('[Qualification:RemoteSpan]'))
                ResourceIndex = SpanIndex + 1
                Span = dict(Part.split('=', 1) for Part in Lines[SpanIndex].split()[1:])
                Resource = dict(Part.split('=', 1) for Part in Lines[ResourceIndex].split()[1:])
                Span.update(outcome='MISSING_AT_CASE_END' if Accepted else 'REJECTED', accepted=str(int(Accepted)),
                            terminal='0', end_step='0', end_ns='0', end_tid='0', terminal_status='-1', payload_matched='0')
                Resource.update(terminal='0', endpoint_order_valid='0', sleep_delta_valid='0')
                for Key in list(Resource):
                    if Key.startswith('end_'):
                        Resource[Key] = '0'
                    if '_cpu_lower_' in Key or '_cpu_upper_' in Key or Key.startswith('measured_sleep_'):
                        Resource[Key] = 'NOT_MEASURED'
                for Index, Label, Row in ((SpanIndex, 'RemoteSpan', Span), (ResourceIndex, 'RemoteResourceSpan', Resource)):
                    Lines[Index] = '[Qualification:' + Label + '] ' + ' '.join(Key + '=' + Value for Key, Value in Row.items())
                Lines = [Line.replace('rpc_count=1', 'rpc_count=0').replace('rejected=0', 'rejected=' + str(int(not Accepted)))
                         if Line.startswith('[Qualification:ReliableGameplay]') else Line for Line in Lines]
                Result = VALIDATOR.Validate(Metadata, '\n'.join(Lines), 'Full', File)
                self.assertEqual(Result['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED', Result)
                self.assertEqual(Result['NativeQualification'], 'CHILD_FAILED')
                self.assertEqual(Result['PendingObservedRecords'], int(Accepted))
                Bad = '\n'.join(Lines).replace('end_sample_after_ns=0', 'end_sample_after_ns=1111')
                self.assertEqual(VALIDATOR.Validate(Metadata, Bad, 'Full', File)['State'], 'INCOMPLETE')
            Lines = Log.splitlines()
            Index = next(Index for Index, Line in enumerate(Lines) if Line.startswith('[Qualification:ActionSpan]'))
            Lines[Index] = Lines[Index].replace('outcome=COMPLETED', 'outcome=MISSING_AT_CASE_END').replace(
                'observed_end_ns=1060', 'observed_end_ns=10001').replace('observed_end_step=2', 'observed_end_step=480')
            Lines = [Line.replace('action_count=1', 'action_count=0') if Line.startswith('[Qualification:ReliableGameplay]')
                     else Line for Line in Lines]
            Result = VALIDATOR.Validate(Metadata, '\n'.join(Lines), 'Full', File)
            self.assertEqual(Result['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED', Result)
            self.assertEqual(Result['PendingObservedRecords'], 1)
            self.assertEqual(Result['ObservationBoundary'], 'POST_END_ANCHOR_NO_LATENCY_SUBTRACTION')

    def test_full_validator_cli_requires_actual_raw_csv_and_evidence(self):
        for Valid in (True, False):
            with tempfile.TemporaryDirectory() as Directory:
                Root = Path(Directory)
                Metadata, Log, _ = self.FullFixture(Root)
                if not Valid:
                    Log = Log.replace('capacity=1062', 'capacity=208')
                (Root / 'metadata.json').write_text(json.dumps(Metadata))
                (Root / 'workload.stdout.txt').write_text(Log)
                Result = subprocess.run([sys.executable, '-B', str(ROOT / 'tools/ci/SchedulerTraceValidate.py'),
                    '--root', str(Root), '--case', 'Full'], text=True, capture_output=True, timeout=30)
                self.assertEqual(Result.returncode, 0 if Valid else 125, Result.stdout + Result.stderr)

    def test_loss_clock_coverage_and_cleanup_mutations_fail(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.FullFixture(Path(Directory))
            self.assertEqual(VALIDATOR.Validate(Metadata, Log, 'Full', File)['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED')
            for Name, Value in (("EventsLost", 1), ("HeaderBuffersLost", 1), ("MainFirstQpc", 11),
                                ("MainLastQpc", 869), ("ChildPid", 9), ("ChildMainTid", 9),
                                ("ControllerQpcFrequency", 1), ("ClockType", 2), ("CsvCapped", True),
                                ("ChildTreeReaped", False), ("TimedOut", True), ("ChildLogCapped", True),
                                ("UnsupportedEvents", 1), ("StopStatus", 1), ("BeforeChildResumeQpc", 11),
                                ("WorkloadCase", "AckStats"), ("WorkloadCase", None)):
                Changed = copy.deepcopy(Metadata)
                Changed[Name] = Value
                with self.subTest(Name=Name):
                    self.assertEqual(VALIDATOR.Validate(Changed, Log, 'Full', File)["State"], "INCOMPLETE")

    def test_missing_malformed_or_duplicate_anchors_fail(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.FullFixture(Path(Directory))
            self.assertEqual(VALIDATOR.Validate(Metadata, Log, 'Full', File)['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED')
            for Bad in ("", Log.splitlines()[0], Log + "\n" + Log, Log.replace("native_valid=1", "native_valid=0"),
                        Log.replace("qpc_before=10", "qpc_before=INVALID")):
                self.assertEqual(VALIDATOR.Validate(Metadata, Bad, 'Full', File)["State"], "INCOMPLETE")
    def test_wrapper_exit_precedence_without_operational_calls(self):
        Result = subprocess.run(
            ["pwsh", "-NoProfile", "-File", str(ROOT / "tools/ci/SchedulerTrace.ps1"), "-SelfTest"],
            text=True, capture_output=True, timeout=30,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        )
        self.assertEqual(Result.returncode, 0, Result.stdout + Result.stderr)
        self.assertIn("wrapper-self-test=PASS no-session-or-child-created", Result.stdout)
        self.assertIn("dword-exit-normalization=PASS raw-status-preserved", Result.stdout)

    def test_farm_record_only_uses_fixed_paths_original_lease_and_existing_bounded_trace(self):
        Source = (ROOT / 'tools/ci/SchedulerTrace.cpp').read_text()
        Body = Source[Source.index('int RecordFarmServer('):Source.index('int DecodeOnly(')]
        for Forbidden in ('CreateProcessW(', 'SetPriorityClass(', 'SetThreadPriority(', 'Decode(', 'Cleanup('):
            self.assertNotIn(Forbidden, Body)
        for Required in ('ValidateFarmPaths(Output, Run, Fault)', 'ParseFarmLeaseOwner(Owner, GetCurrentProcessId())',
                         'OpenProcess(SYNCHRONIZE, FALSE, OwnerPid)', 'ValidateFarmFaultParent(Fault)',
                         'Recording.Start(Guid, Etl.wstring(), true)', 'Recording.StopOwned(Guid, Etl.wstring())',
                         'WriteFarmReceipt(Output / "ready.json"', 'WriteFarmReceipt(Output / "record.json"'):
            self.assertIn(Required, Body)
        self.assertLess(Body.index('Recording.Start('), Body.index('WriteFarmReceipt(Output / "ready.json"'))
        self.assertIn('constexpr ULONGLONG FarmRecordLimitMs = 420000;', Source)
        self.assertIn('constexpr std::uint64_t FarmFirstFaultBytes = 792;', Source)
        self.assertIn('L"C:/Sandbox/Codex/Evidence"', Source)
        self.assertIn('Output != Evidence / (L"D03S-" + Run)', Source)
        self.assertIn('Fault.filename() != L"first-execution-fault.bin"', Source)
        Parent = Source[Source.index('void ValidateFarmFaultParent('):Source.index('std::uint64_t ReadFarmFaultSize(')]
        self.assertIn('RequirePlainLocalPath(Parent.parent_path())', Parent)
        self.assertIn('!fs::is_directory(Parent.parent_path())', Parent)
        self.assertIn('FarmExpectedMissing(GetLastError())', Parent)
        self.assertNotIn('create_directory', Parent)
        self.assertIn('ValidateFarmFaultParent(Path)', Source)
        self.assertIn('(Circular ? EVENT_TRACE_FILE_MODE_CIRCULAR : EVENT_TRACE_FILE_MODE_SEQUENTIAL)', Source)
        self.assertIn('void Start(const GUID &Guid, const std::wstring &Path, bool Circular = false)', Source)
        self.assertIn('QueryStatus != ERROR_SUCCESS || !Owns(Query, Guid, Path)', Source)
        self.assertIn('Count == 6 && std::wstring(Args[1]) == L"--record-farm-server"', Source)
        for Field in ('WholeWindowCoverage', 'NOT_ASSUMED', 'CausalVerdict', 'NOT_CLAIMED',
                      'FaultCertificateValidated', 'FaultFlushObserved', 'SchedulingPolicyChanged'):
            self.assertIn(Field, Body)

    def test_decoder_keeps_byte_time_bounds_and_decode_only_has_no_capture_or_child(self):
        Source = (ROOT / 'tools/ci/SchedulerTrace.cpp').read_text()
        self.assertIn('constexpr std::uint64_t CsvLimit = 512ULL * 1024 * 1024;', Source)
        self.assertIn('constexpr ULONGLONG DecodeLimitMs = 180000;', Source)
        self.assertNotIn('RowLimit', Source)
        self.assertIn('Bytes > CsvLimit || Text.size() > CsvLimit - Bytes', Source)
        Body = Source[Source.index('int DecodeOnly('):Source.index('int SelfTest()')]
        for Call in ('StartTraceW(', 'ControlTraceW(', 'CreateProcessW(', 'Run(', 'Cleanup('):
            self.assertNotIn(Call, Body)
        self.assertIn('Decode(Etl, Decoded)', Body)
        self.assertIn('fs::create_directory(Output)', Body)
        self.assertIn('RequirePlainLocalPath(Destination.parent_path())', Body)
        self.assertIn('fs::file_size(Input) > CsvLimit', Body)
        self.assertNotIn('fs::file_size(Input) >= CsvLimit', Body)
        Validator = (ROOT / 'tools/ci/SchedulerTraceValidate.py').read_text()
        self.assertNotIn('5_000_000', Validator)
        self.assertEqual(Validator.count('Count <= CsvBytes'), 2)

    def test_ordinary_child_priority_metadata_is_required_without_latency_discount(self):
        with tempfile.TemporaryDirectory() as Directory:
            Metadata, Log, File = self.FullFixture(Path(Directory))
            self.assertEqual(VALIDATOR.Validate(Metadata, Log, 'Full', File)['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED')
            for Name, Values in {
                'RequestedChildCreationFlags': (None, 134742020, '134742052', True),
                'ControllerPriorityClass': (None, 0, True),
                'ChildPriorityClass': (None, 0, 16384, 128, True),
                'ChildThreadPriority': (None, -1, 1, 2147483647, False),
                'PriorityQueryError': (None, 5, False),
                'PriorityVerifiedBeforeResume': (None, False, 1),
            }.items():
                for Value in Values:
                    with self.subTest(Name=Name, Value=Value):
                        Changed = dict(Metadata)
                        if Value is None:
                            del Changed[Name]
                        else:
                            Changed[Name] = Value
                        self.assertEqual(VALIDATOR.Validate(Changed, Log, 'Full', File)['State'], 'INCOMPLETE')
            Failed, FailedLog, FailedFile = self.FullFixture(Path(Directory), Exit=1, Cases=2)
            Verdict = VALIDATOR.Validate(Failed, FailedLog, 'Full', FailedFile)
            self.assertEqual(Verdict['State'], 'LOSS_FREE_ANCHOR_WINDOW_RETAINED')
            self.assertEqual(Failed['ChildExitCode'], 1)

    @unittest.skipUnless(os.environ.get('SCHEDULER_TRACE_TEST_HELPER'), 'native helper not supplied')
    def test_native_priority_inheritance_controls_and_ordinary_child_without_capture(self):
        Result = subprocess.run([os.environ['SCHEDULER_TRACE_TEST_HELPER'], '--priority-self-test'],
                                text=True, capture_output=True, timeout=100,
                                creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
        self.assertEqual(Result.returncode, 0, Result.stdout + Result.stderr)
        for Part in ('priority-self-test=PASS', 'parents=3', 'default-inheritance-controls=3',
                     'explicit-normal-children=3', 'query-denials=PASS', 'own-children-reaped=PASS',
                     'controller-unchanged=PASS', 'no-session-or-workload-created'):
            self.assertIn(Part, Result.stdout)
        Rows = [dict(Part.split('=', 1) for Part in Line.split()[1:]) for Line in Result.stdout.splitlines()
                if Line.startswith('[Qualification:PriorityCase] ')]
        self.assertEqual(len(Rows), 9)
        Controls = [Row for Row in Rows if Row['argument'] == '--priority-probe' and Row['requested_class'] == '0']
        Fixed = [Row for Row in Rows if Row['argument'] == '--priority-probe' and Row['requested_class'] == '32']
        self.assertEqual({(Row['parent_class'], Row['actual_class']) for Row in Controls},
                         {('32', '32'), ('16384', '16384'), ('64', '64')})
        self.assertEqual({(Row['parent_class'], Row['actual_class']) for Row in Fixed},
                         {('32', '32'), ('16384', '32'), ('64', '32')})
        self.assertTrue(all(Row['relative_priority'] == '0' and
                            all(Row[Name] == '1' for Name in ('assigned', 'root_reaped', 'tree_reaped', 'passed'))
                            for Row in Rows))

    @unittest.skipUnless(os.environ.get("SCHEDULER_TRACE_TEST_HELPER"), "native compile-only helper not supplied")
    def test_native_payload_bounds_and_ownership_without_capture(self):
        Result = subprocess.run(
            [os.environ["SCHEDULER_TRACE_TEST_HELPER"], "--self-test"],
            text=True, capture_output=True, timeout=30,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        )
        self.assertEqual(Result.returncode, 0, Result.stdout + Result.stderr)
        self.assertIn("self-test=PASS v5-layout=PASS no-session-or-child-created", Result.stdout)
        self.assertIn('rows-over-five-million=PASS byte-cap=PASS overflow-denial=PASS', Result.stdout)
        self.assertIn('farm-record-paths=PASS lease-boundaries=PASS loss-metadata=PASS no-capture-created', Result.stdout)

    @unittest.skipUnless(os.environ.get('SCHEDULER_TRACE_TEST_HELPER'), 'native compile-only helper not supplied')
    def test_native_farm_recorder_rejects_unbound_inputs_without_capture(self):
        Run = '11111111-2222-4333-8444-555555555555'
        Output = 'C:/Sandbox/Codex/Evidence/D03S-' + Run
        Fault = 'C:/Sandbox/Codex/Evidence/L32S2-Ev-' + Run + '/first-execution-fault.bin'
        Cases = [(['relative', Run, Fault, '17'], 'exact run-bound local evidence paths'),
                 ([Output + '/child', Run, Fault, '17'], 'exact run-bound local evidence paths'),
                 ([Output, Run, Fault.replace('first-execution-fault.bin', 'other.bin'), '17'],
                  'exact run-bound local evidence paths'),
                 ([Output, Run, Fault.replace(Run, Run[:-1] + '6'), '17'], 'exact run-bound local evidence paths')]
        for Pid in ('0', '01', '-1', '+1', '4294967296', '17x', ''):
            Cases.append(([Output, Run, Fault, Pid], 'positive original lease-owner PID'))
        Cases.extend((([Output, Run, Fault], 'invalid arguments'),
                      ([Output, Run, Fault, '17', '--extra'], 'invalid arguments'),
                      ([Output, '00000000-0000-0000-0000-000000000000', Fault, '17'], 'reserved session GUID')))
        for Arguments, Message in Cases:
            with self.subTest(Arguments=Arguments):
                Result = subprocess.run([os.environ['SCHEDULER_TRACE_TEST_HELPER'], '--record-farm-server', *Arguments],
                    text=True, capture_output=True, timeout=30, creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
                self.assertEqual(Result.returncode, 125, Result.stdout + Result.stderr)
                self.assertIn(Message, Result.stderr)
        # Do not create the canonical endpoint's absent role root merely to
        # observe it. With the actual Evidence root present, this must reach
        # the invalid original-lease check before any ETW/output creation.
        Fresh = str(uuid.uuid4())
        FreshOutput = Path('C:/Sandbox/Codex/Evidence') / ('D03S-' + Fresh)
        FreshRole = FreshOutput.parent / ('L32S2-Ev-' + Fresh)
        FreshFault = FreshRole / 'first-execution-fault.bin'
        self.assertFalse(FreshOutput.exists())
        self.assertFalse(FreshRole.exists())
        Result = subprocess.run([os.environ['SCHEDULER_TRACE_TEST_HELPER'], '--record-farm-server',
            str(FreshOutput), Fresh, str(FreshFault), '4294967295'], text=True, capture_output=True, timeout=30,
            creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
        self.assertEqual(Result.returncode, 125, Result.stdout + Result.stderr)
        if FreshOutput.parent.is_dir():
            self.assertIn('original lease-owner process is absent or exited', Result.stderr)
        self.assertFalse(FreshOutput.exists())
        self.assertFalse(FreshRole.exists())

    @unittest.skipUnless(os.environ.get('SCHEDULER_TRACE_TEST_HELPER'), 'native compile-only helper not supplied')
    def test_native_decode_inclusive_file_cap_is_not_a_valid_etl_certificate(self):
        with tempfile.TemporaryDirectory() as Directory:
            Root = Path(Directory)
            Retained = Root / 'retained'
            Retained.mkdir()
            Input = Retained / 'invalid.etl'
            Limit = 512 * 1024 * 1024
            for Bytes in (Limit + 1, Limit):
                with self.subTest(Bytes=Bytes):
                    with Input.open('wb') as File:
                        File.write(b'not-an-etl')
                        File.truncate(Bytes)
                    Output = Root / ('decoded-' + str(Bytes))
                    Result = subprocess.run([os.environ['SCHEDULER_TRACE_TEST_HELPER'], '--decode',
                        str(Input), str(Output), '17'], text=True, capture_output=True, timeout=60,
                        creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
                    self.assertEqual(Result.returncode, 125, Result.stdout + Result.stderr)
                    self.assertEqual(Input.stat().st_size, Bytes)
                    if Bytes > Limit:
                        self.assertIn('bounded regular ETL', Result.stderr)
                        self.assertFalse(Output.exists())
                    else:
                        Receipt = json.loads((Output / 'decode.json').read_text())
                        self.assertFalse(Receipt['DecodeComplete'])
                        self.assertEqual(Receipt['InputEtlBytes'], Limit)
                        self.assertNotEqual(Receipt['DecodeOpenStatus'], 0)

    @unittest.skipUnless(os.environ.get('SCHEDULER_TRACE_TEST_HELPER'), 'native compile-only helper not supplied')
    def test_native_decode_rejects_invalid_arguments_without_output_or_capture(self):
        with tempfile.TemporaryDirectory() as Directory:
            Root = Path(Directory)
            Source, Output = Root / 'input.etl', Root / 'output'
            Source.write_bytes(b'not-an-etl')
            for Tid in ('0', '-1', '+1', '4294967296', '17x', ''):
                Result = subprocess.run([os.environ['SCHEDULER_TRACE_TEST_HELPER'], '--decode',
                    str(Source), str(Output), Tid], text=True, capture_output=True, timeout=30,
                    creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
                self.assertEqual(Result.returncode, 125)
                self.assertIn('positive uint32 main thread ID', Result.stderr)
                self.assertFalse(Output.exists())
            for Args in ([str(Source), str(Output)], [str(Source), str(Output), '17', '--run']):
                Result = subprocess.run([os.environ['SCHEDULER_TRACE_TEST_HELPER'], '--decode', *Args],
                    text=True, capture_output=True, timeout=30, creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
                self.assertEqual(Result.returncode, 125)
                self.assertIn('invalid arguments', Result.stderr)
                self.assertFalse(Output.exists())

    @unittest.skipUnless(os.environ.get('SCHEDULER_TRACE_TEST_HELPER'), 'native compile-only helper not supplied')
    def test_native_decode_exclusive_and_plain_path_denials_preserve_inputs(self):
        with tempfile.TemporaryDirectory() as Directory:
            Root = Path(Directory)
            Source, Existing = Root / 'input.etl', Root / 'existing'
            Original = b'not-an-etl'
            Source.write_bytes(Original)
            Existing.mkdir()
            Marker = Existing / 'original.txt'
            Marker.write_bytes(b'preserved')
            Linked, Target = Root / 'linked', Root / 'target'
            Target.mkdir()
            (Target / 'input.etl').write_bytes(Original)
            Cases = [(Source, Existing), (Source, Root / 'missing-parent' / 'output'),
                     (Source, Root / 'inside-original'), (Root / 'missing.etl', Root / 'output')]
            # Both source and output parent must reject actual Windows junctions.
            if os.name == 'nt':
                Cases.append((Source, Path(str(Root).upper()) / 'inside-original-case'))
                Result = subprocess.run(['cmd', '/d', '/c', 'mklink', '/J', str(Linked), str(Target)],
                    text=True, capture_output=True, timeout=30, creationflags=subprocess.CREATE_NO_WINDOW)
                self.assertEqual(Result.returncode, 0, Result.stdout + Result.stderr)
                Cases.extend(((Linked / 'input.etl', Root / 'output'), (Source, Linked / 'output')))
            try:
                for Input, Output in Cases:
                    Result = subprocess.run([os.environ['SCHEDULER_TRACE_TEST_HELPER'], '--decode',
                        str(Input), str(Output), '17'], text=True, capture_output=True, timeout=30,
                        creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
                    self.assertEqual(Result.returncode, 125, Result.stdout + Result.stderr)
                    if Output != Existing:
                        self.assertFalse(Output.exists(), str(Output))
                self.assertEqual(Source.read_bytes(), Original)
                self.assertEqual(Marker.read_bytes(), b'preserved')
                self.assertEqual((Target / 'input.etl').read_bytes(), Original)
            finally:
                if Linked.exists():
                    os.rmdir(Linked) # Remove only this test-owned junction, never its target.

    @unittest.skipUnless(os.environ.get("SCHEDULER_TRACE_TEST_HELPER"), "native compile-only helper not supplied")
    def test_native_rejects_reserved_guid_before_any_trace(self):
        for Command in ('--run', '--run-ack-stats', '--run-aggregate32', '--run-aggregate32-structural', '--run-pooled-aggregate32-structural', '--run-pooled-full'):
            Result = subprocess.run(
                [os.environ["SCHEDULER_TRACE_TEST_HELPER"], Command, str(ROOT), "00000000-0000-0000-0000-000000000000"],
                text=True, capture_output=True, timeout=30,
                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
            )
            self.assertEqual(Result.returncode, 125)
            self.assertIn("reserved session GUID", Result.stderr)

    @unittest.skipUnless(os.environ.get("SCHEDULER_TRACE_TEST_HELPER"), "native compile-only helper not supplied")
    def test_native_fixed_case_rejects_arbitrary_flags_before_trace(self):
        for Arguments in (['--run-arbitrary', str(ROOT), '11111111-2222-4333-8444-555555555555'],
                          ['--run-aggregate32-structural', str(ROOT), '11111111-2222-4333-8444-555555555555', '--pooled'],
                          ['--run-aggregate32', str(ROOT), '11111111-2222-4333-8444-555555555555', '--pooled'],
                          ['--run-pooled-aggregate32-structural', str(ROOT), '11111111-2222-4333-8444-555555555555', '--extra'],
                          ['--run-pooled-full', str(ROOT), '11111111-2222-4333-8444-555555555555', '--extra']):
            Result = subprocess.run([os.environ['SCHEDULER_TRACE_TEST_HELPER'], *Arguments], text=True,
                capture_output=True, timeout=30, creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
            self.assertEqual(Result.returncode, 125)
            self.assertIn('invalid arguments', Result.stderr)


if __name__ == "__main__":
    unittest.main()
