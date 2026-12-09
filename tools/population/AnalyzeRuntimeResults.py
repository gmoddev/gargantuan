"""Summarize matched fresh-process Engine trials without mixing native microbenchmarks."""
from pathlib import Path
from collections import defaultdict
import argparse
import json
import statistics

def Analyze(Inputs):
    Cases = []
    for Input in Inputs:
        for Line in Input.read_text(encoding='utf-8-sig').splitlines():
            if Line.startswith('[AI:RuntimeBenchmark] {'):
                Cases.append(json.loads(Line[len('[AI:RuntimeBenchmark] '):]))
            elif Line.startswith('{'):
                Value = json.loads(Line)
                if 'EngineStepMicroseconds' in Value:
                    Cases.append(Value)
    Keys = [(Case['Records'], Case['Active'], Case['PhysicalCharacters'], Case['Trial']) for Case in Cases]
    if not Cases or len(Keys) != len(set(Keys)):
        raise RuntimeError('Missing actual Engine results or duplicate case/trial identities')
    Conditions = {(Case['WarmupTicks'], Case['SampleTicks'], Case['SimulationDeltaSeconds'], Case['Scope']) for Case in Cases}
    if len(Conditions) != 1:
        raise RuntimeError('Mixed warmup/sample/delta/scope conditions cannot form matched comparisons')
    Groups = defaultdict(list)
    for Case in Cases:
        if Case['Instances']['EngineBaseline'] != Case['Instances']['WithRecords']:
            raise RuntimeError('Record-only creation changed Instance count')
        if Case['PopulationOwnersAfterShutdown'] != 0:
            raise RuntimeError('Population owner survived shutdown')
        Groups[(Case['Records'], Case['Active'], Case['PhysicalCharacters'])].append(Case)
    Summary = []
    for (Records, Active, Characters), Rows in sorted(Groups.items()):
        Values = [Row['EngineStepMicroseconds']['P95'] for Row in Rows]
        Summary.append(dict(Records=Records, Active=Active, PhysicalCharacters=Characters,
            Trials=sorted(Row['Trial'] for Row in Rows),
            EngineStepP95MedianMicroseconds=statistics.median(Values), EngineStepP95TrialRange=[min(Values), max(Values)],
            PopulationServiceP95MedianMicroseconds=statistics.median(Row['LuaPopulationServiceMicroseconds']['P95'] for Row in Rows),
            MaximumPendingOverdueAgeSeconds=max(Row['OldestPendingOverdueAgeSeconds'] for Row in Rows),
            PartitionCompletions=[Row['PartitionCompletions'] for Row in Rows],
            ProcessPrivateRecordsDeltaMedianBytes=statistics.median(Row['Memory']['WithRecordsPrivateBytes']-Row['Memory']['EnginePrivateBytes'] for Row in Rows),
            LuaRecordsHeapDeltaMedianKiB=statistics.median(Row['Memory']['WithRecordsLuaHeapKiB']-Row['Memory']['EngineLuaHeapKiB'] for Row in Rows)))
    Comparisons = []
    for (Records, Active, Characters), Rows in sorted(Groups.items()):
        if Records <= 1000 or (1000, Active, Characters) not in Groups:
            continue
        Base = {Row['Trial']: Row for Row in Groups[(1000, Active, Characters)]}
        Pairs = []
        for Row in Rows:
            if Row['Trial'] not in Base:
                continue
            First = Base[Row['Trial']]['EngineStepMicroseconds']['P95']
            Second = Row['EngineStepMicroseconds']['P95']
            Pairs.append(dict(Trial=Row['Trial'], BaseP95Microseconds=First, LargerP95Microseconds=Second,
                DeltaMicroseconds=Second-First, Ratio=Second/First if First else None))
        if not Pairs:
            continue
        MedianDelta = statistics.median(Pair['DeltaMicroseconds'] for Pair in Pairs)
        MedianRatio = statistics.median(Pair['Ratio'] for Pair in Pairs if Pair['Ratio'] is not None)
        # Explicit descriptive thresholds, not a significance test or an engine capacity guarantee.
        Material = (MedianDelta > 50 and MedianRatio > 1.1) if len(Pairs) >= 3 else None
        Comparisons.append(dict(BaseRecords=1000, LargerRecords=Records, Active=Active, PhysicalCharacters=Characters,
            PairedTrials=Pairs, MedianDeltaMicroseconds=MedianDelta, MedianRatio=MedianRatio,
            MaterialMedianIncreaseInThisExperiment=Material,
            AllPairedDeltasPositive=all(Pair['DeltaMicroseconds']>0 for Pair in Pairs)))
    return dict(SchemaVersion=1, Scope='Actual Engine fresh-process trials; no native-storage timing substitution',
        MaterialityRule='Descriptive: >=3 matched trials, median p95 increase >50 microseconds AND >10%; not statistical significance',
        CaseCount=len(Cases), Groups=Summary, DormantCountComparisons=Comparisons)

if __name__ == '__main__':
    Parser=argparse.ArgumentParser()
    Parser.add_argument('inputs',nargs='+',type=Path)
    Parser.add_argument('--output',type=Path,required=True)
    Arguments=Parser.parse_args()
    Result=Analyze(Arguments.inputs)
    Arguments.output.parent.mkdir(parents=True,exist_ok=True)
    Arguments.output.write_text(json.dumps(Result,indent=2)+'\n',encoding='utf-8')
    print('Analyzed',Result['CaseCount'],'actual Engine cases into',Arguments.output)
