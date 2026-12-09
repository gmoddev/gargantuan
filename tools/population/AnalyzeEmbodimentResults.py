"""Matched actual-Engine embodiment cases; never substitute storage microbenchmarks."""
from collections import defaultdict
from pathlib import Path
import argparse
import json
import statistics

Fields = ['Records', 'Active', 'PhysicalCharacters', 'DetailParts', 'Moving', 'Churn', 'Spacing', 'Partitions', 'Rigged', 'Animated', 'BurstSize']

def Matrix():
    Cases = {}
    def Add(Records=100000, Active=100, Bodies=100, Detail=0, Moving=1, Churn=0, Spacing=8, Partitions=4, Trial=1, Rigged=0, Animated=0, Burst=None):
        Burst = Bodies if Burst is None else Burst
        Arguments = [Records, Active, Bodies, Detail, Moving, Churn, Spacing, Partitions, Trial, Rigged, Animated, Burst]
        Name = f'R{Records}-A{Active}-C{Bodies}-D{Detail}-M{Moving}-H{Churn}-S{Spacing}-P{Partitions}-T{Trial}-RIG{Rigged}-AN{Animated}-B{Burst}'
        Cases[Name] = dict(Name=Name, Arguments=Arguments)
    for Records in [1000, 100000]:
        for Bodies in [10, 100, 500]:
            for Trial in [1, 2, 3]:
                Add(Records=Records, Bodies=Bodies, Trial=Trial)
    for Active in [0, 100]:
        for Bodies in [10, 50, 100, 250, 500]:
            for Moving in [0, 1]:
                Add(Active=Active, Bodies=Bodies, Moving=Moving)
    for Bodies in [10, 100, 500]:
        for Moving in [0, 1]:
            Add(Bodies=Bodies, Moving=Moving, Churn=1)
        for Churn in [0, 1]:
            Add(Bodies=Bodies, Detail=8, Churn=Churn)
            for Animated in [0, 1]:
                Add(Bodies=Bodies, Churn=Churn, Rigged=1, Animated=Animated)
    for Bodies in [100, 500]:
        for Churn in [0, 1]:
            Add(Bodies=Bodies, Spacing=3, Churn=Churn)
    for Partitions in [1, 16]:
        for Churn in [0, 1]:
            Add(Partitions=Partitions, Churn=Churn)
    for Burst in [10, 100]:
        Add(Bodies=500, Burst=Burst)
    return dict(SchemaVersion=1, Scope='Independent selected-factor actual Engine matrix; three matched dormant-count trials',
                Count=len(Cases), Cases=list(Cases.values()))

def Analyze(Inputs):
    Cases = []
    for Input in Inputs:
        for Line in Input.read_text(encoding='utf-8-sig').splitlines():
            if Line.startswith('[AI:EmbodimentBenchmark] {'):
                Cases.append(json.loads(Line[len('[AI:EmbodimentBenchmark] '):]))
            elif Line.startswith('{'):
                Value = json.loads(Line)
                if 'NativeEmbodiment' in Value and 'EngineStepMicroseconds' in Value:
                    Cases.append(Value)
    if not Cases:
        raise RuntimeError('No actual Engine embodiment results')
    Groups = defaultdict(list)
    Identities = set()
    Conditions = {(Case['WarmupTicks'], Case['SampleTicks'], Case['SimulationDeltaSeconds'], Case['Scope']) for Case in Cases}
    if len(Conditions) != 1:
        raise RuntimeError('Mixed benchmark conditions')
    for Case in Cases:
        if Case.get('SchemaVersion') != 2 or 'CallbackFailures' not in Case:
            raise RuntimeError('Legacy unguarded benchmark evidence requires separate historical interpretation')
        if Case['CallbackFailures'] or Case['CallbackFailureDetails']:
            raise RuntimeError('Benchmark callback failure invalidates this case')
        if Case['ChurnMaximumTransitionAttemptsPerTick'] > 8:
            raise RuntimeError('Churn transition attempt bound exceeded')
        Attempts = Case['ChurnTransitionAttemptSamples']
        if (len(Attempts) != (Case['SampleTicks'] if Case['Churn'] else 0) or
                sum(Attempts) != Case['ChurnTransitionAttempts'] or max(Attempts, default=0) > 8):
            raise RuntimeError('Missing or inconsistent churn transition attempt attribution')
        if sum(Case['ChurnAdmissionDenialsByReason'].values()) != Case['NativeEmbodiment']['Denials']:
            raise RuntimeError('Native admission denial reasons were not completely attributed')
        Key = tuple(Case[Field] for Field in Fields)
        Identity = Key + (Case['Trial'],)
        if Identity in Identities:
            raise RuntimeError(f'Duplicate case identity {Identity}')
        Identities.add(Identity)
        if Case['PopulationOwnersAfterShutdown'] or Case['EmbodimentOwnersAfterShutdown']:
            raise RuntimeError('Owner survived shutdown')
        if Case['Instances']['EngineBaseline'] != Case['Instances']['WithRecords']:
            raise RuntimeError('Persistent records created Instances')
        if Case['Active'] and not Case['CompletedDuringWindow']:
            raise RuntimeError('Scheduled population made no progress')
        if Case['Churn'] and not Case['ChurnCompletedPromotions']:
            raise RuntimeError('Churn has no completed embodiment cycle')
        if Case['Moving'] and Case['PhysicalCharacters'] and Case['AcceptedHorizontalDistance'] <= 0:
            raise RuntimeError('Moving case has no actual movement')
        if Case['Animated'] and Case['AnimationPoseEvaluationsPerTick']['Mean'] <= 0:
            raise RuntimeError('Animation case skipped actual semantic pose evaluation')
        if len(Case['EngineStepSamplesMicroseconds']) != Case['SampleTicks']:
            raise RuntimeError('Missing EngineStep samples')
        Groups[Key].append(Case)
    Summaries = []
    Metrics = ['EngineStepMicroseconds', 'LuaPopulationServiceMicroseconds', 'LuaMovementServiceMicroseconds',
               'NativeEmbodimentServiceMicroseconds', 'AssemblyMicroseconds', 'PlacementMicroseconds', 'DestructionMicroseconds',
               'SynchronizationMicroseconds', 'AnimationEvaluationMicroseconds', 'InitialEngineStepMicroseconds']
    for Key, Rows in sorted(Groups.items()):
        Summary = dict(zip(Fields, Key))
        Summary['Trials'] = sorted(Row['Trial'] for Row in Rows)
        Summary['Metrics'] = {Metric: {Quantile: statistics.median(Row[Metric][Quantile] for Row in Rows)
                                      for Quantile in ['P50', 'P95', 'P99', 'Max', 'Mean']} for Metric in Metrics}
        Summary['Memory'] = {
            'MedianRecordsPrivateDeltaBytes': statistics.median(Row['Memory']['WithRecordsPrivateBytes'] - Row['Memory']['EnginePrivateBytes'] for Row in Rows),
            'MedianBodiesPrivateDeltaBytes': statistics.median(Row['Memory']['WithCharactersPrivateBytes'] - Row['Memory']['WithRecordsPrivateBytes'] for Row in Rows),
            'MedianRecordsLuaDeltaKiB': statistics.median(Row['Memory']['WithRecordsLuaHeapKiB'] - Row['Memory']['EngineLuaHeapKiB'] for Row in Rows),
            'MedianBodiesLuaDeltaKiB': statistics.median(Row['Memory']['WithCharactersLuaHeapKiB'] - Row['Memory']['WithRecordsLuaHeapKiB'] for Row in Rows),
            'MedianNativePopulationCapacityBytes': statistics.median(Row['NativePopulation']['OwnedCapacityBytes'] for Row in Rows),
            'MedianNativeEmbodimentMetadataBytes': statistics.median(Row['NativeEmbodiment']['MetadataBytes'] for Row in Rows),
            'MedianAfterShutdownPostGCPrivateBytes': statistics.median(Row['Memory']['AfterShutdownPostGCPrivateBytes'] for Row in Rows),
            'MedianAfterShutdownPostGCLuaHeapKiB': statistics.median(Row['Memory']['AfterShutdownPostGCLuaHeapKiB'] for Row in Rows)}
        Summary['MaximumMovementServiceGapSeconds'] = max(Row['MaximumMovementServiceGapSeconds'] for Row in Rows)
        Summary['PartitionCompletions'] = [Row['PartitionCompletions'] for Row in Rows]
        Summary['CompletedDuringWindow'] = [Row['CompletedDuringWindow'] for Row in Rows]
        Summary['PhysicalMovementAdmissions'] = [Row['PhysicalMovementAdmissions'] for Row in Rows]
        Summary['ActualPhysicalCharacters'] = [Row['ActualPhysicalCharacters'] for Row in Rows]
        Summary['ActualPreparingCharacters'] = [Row['ActualPreparingCharacters'] for Row in Rows]
        Summary['ActualRetiringCharacters'] = [Row['ActualRetiringCharacters'] for Row in Rows]
        Summary['ChurnCompletedPromotions'] = [Row['ChurnCompletedPromotions'] for Row in Rows]
        Summary['PreparationDenials'] = [Row['NativeEmbodiment']['Denials'] for Row in Rows]
        Summary['CallbackFailures'] = [Row['CallbackFailures'] for Row in Rows]
        Summary['MaximumChurnTransitionAttemptsPerTick'] = max(Row['ChurnMaximumTransitionAttemptsPerTick'] for Row in Rows)
        Summary['ChurnAdmissionDenialsByReason'] = [Row['ChurnAdmissionDenialsByReason'] for Row in Rows]
        Summary['ChurnPendingTransitionsAtEnd'] = [Row['ChurnPendingTransitionsAtEnd'] for Row in Rows]
        Summary['MaximumPendingBlockedWaitAgeSeconds'] = max(Row['ChurnPendingBlockedWaitAgeSeconds'].get('Max', 0) for Row in Rows)
        Summary['BlockedRecoveryWaitP95Seconds'] = [Row['ChurnBlockedRecoveryWaitSeconds'].get('P95', 0) for Row in Rows]
        Summary['MaximumPendingTransitionAgeSeconds'] = max(Row['PendingTransitionAgeSeconds'].get('Max', 0) for Row in Rows)
        Summary['MaximumNativeTransitionLatencySeconds'] = max(Row['NativeEmbodiment']['MaximumTransitionLatencySeconds'] for Row in Rows)
        Summary['MaximumQueueAgeSeconds'] = max(Row['QueueAgeSeconds'].get('Max', 0) for Row in Rows)
        Summary['MaximumDeliveredLatenessSeconds'] = max(Row['DeliveredLatenessSeconds'].get('Max', 0) for Row in Rows)
        Summary['ChurnRoundTripP95Seconds'] = [Row['ChurnRoundTripLatencySeconds'].get('P95', 0) for Row in Rows]
        Summaries.append(Summary)
    Comparisons = []
    for Key, Rows in sorted(Groups.items()):
        if Key[0] <= 1000:
            continue
        BaseKey = (1000,) + Key[1:]
        if BaseKey not in Groups:
            continue
        Base = {Row['Trial']: Row for Row in Groups[BaseKey]}
        Pairs = []
        for Row in Rows:
            if Row['Trial'] not in Base:
                continue
            Baseline = Base[Row['Trial']]
            First = Baseline['EngineStepMicroseconds']['P95']
            Last = Row['EngineStepMicroseconds']['P95']
            def RatioOf(Field):
                Initial = Baseline[Field]
                return Row[Field] / Initial if Initial else (1.0 if Row[Field] == 0 else None)
            MovementRatio = RatioOf('PhysicalMovementAdmissions')
            CompletionRatio = RatioOf('CompletedDuringWindow')
            BaselineMean = Baseline['ActualPhysicalCharacters']['Mean']
            PhysicalMeanRatio = Row['ActualPhysicalCharacters']['Mean'] / BaselineMean if BaselineMean else (1.0 if Row['ActualPhysicalCharacters']['Mean'] == 0 else None)
            EqualDeliveredWork = (MovementRatio is not None and CompletionRatio is not None and PhysicalMeanRatio is not None and
                                  abs(MovementRatio - 1) <= .05 and abs(CompletionRatio - 1) <= .05 and abs(PhysicalMeanRatio - 1) <= .05)
            Pairs.append(dict(Trial=Row['Trial'], BaseP95Microseconds=First, LargerP95Microseconds=Last,
                              DeltaMicroseconds=Last-First, Ratio=Last/First,
                              BaseCompletedDuringWindow=Baseline['CompletedDuringWindow'], LargerCompletedDuringWindow=Row['CompletedDuringWindow'],
                              CompletedRatio=CompletionRatio, BaseMovementAdmissions=Baseline['PhysicalMovementAdmissions'],
                              LargerMovementAdmissions=Row['PhysicalMovementAdmissions'], MovementAdmissionsRatio=MovementRatio,
                              BaseMeanPhysicalCount=Baseline['ActualPhysicalCharacters']['Mean'], LargerMeanPhysicalCount=Row['ActualPhysicalCharacters']['Mean'],
                              MeanPhysicalCountRatio=PhysicalMeanRatio, BaseMaximumMovementGapSeconds=Baseline['MaximumMovementServiceGapSeconds'],
                              LargerMaximumMovementGapSeconds=Row['MaximumMovementServiceGapSeconds'], EqualDeliveredWorkWithinFivePercent=EqualDeliveredWork))
        Delta = statistics.median(Pair['DeltaMicroseconds'] for Pair in Pairs)
        Ratio = statistics.median(Pair['Ratio'] for Pair in Pairs)
        Comparison = dict(zip(Fields[1:], Key[1:]))
        Comparison.update(BaseRecords=1000, LargerRecords=Key[0], PairedTrials=Pairs, MedianDeltaMicroseconds=Delta,
                          MedianRatio=Ratio, MaterialMedianIncrease=(Delta > 50 and Ratio > 1.1) if len(Pairs) >= 3 else None,
                          EqualDeliveredWork=all(Pair['EqualDeliveredWorkWithinFivePercent'] for Pair in Pairs),
                          Interpretation='CPU distribution alone cannot establish cost per equal work when delivered completions, movement admissions or mean physical count differ by more than 5%')
        Comparisons.append(Comparison)
    return dict(SchemaVersion=2, CaseCount=len(Cases), Scope='Actual Engine with guarded Server-Luau movement and bounded typed admission denial handling; no GPU claim',
                MaterialityRule='Descriptive >=3 matched trials, median EngineStep p95 increase >50 microseconds AND >10%; not statistical significance',
                Groups=Summaries, DormantCountComparisons=Comparisons)

if __name__ == '__main__':
    Parser = argparse.ArgumentParser()
    Parser.add_argument('inputs', nargs='*', type=Path)
    Parser.add_argument('--matrix', action='store_true')
    Parser.add_argument('--output', type=Path, required=True)
    Args = Parser.parse_args()
    Result = Matrix() if Args.matrix else Analyze(Args.inputs)
    Args.output.parent.mkdir(parents=True, exist_ok=True)
    Args.output.write_text(json.dumps(Result, indent=2) + '\n', encoding='utf-8')
    print('Wrote', Result.get('CaseCount', Result.get('Count')), 'actual Engine cases to', Args.output)
