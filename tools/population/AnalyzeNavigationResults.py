"""Selected-factor actual Engine navigation cases and matched descriptive analysis."""
from pathlib import Path
import argparse
import json
import statistics

Fields=['Records','Activities','Characters','Queries','Mode','GridSide','GeometryChurn']
def Matrix():
    Cases={}
    def Add(R=100000,A=100,C=100,Q=100,M=0,S=128,T=1,G=0):
        Name=f'R{R}-A{A}-C{C}-Q{Q}-M{M}-S{S}-T{T}-G{G}'
        Cases[Name]=dict(Name=Name,Executable='gargantuan_population_navigation_benchmark.exe',
            Arguments=[R,A,C,Q,M,S,T,G],TimeoutSeconds=120,ResultPrefix='[AI:NavigationBenchmark] ')
    for R in [1000,100000]:
        for C in [0,100]:
            for Q in [10,100]:
                for T in [1,2,3]:Add(R=R,C=C,Q=Q,T=T)
    for A in [0,100]:
        for C in [0,10,100,500]:Add(A=A,C=C,Q=0)
    for C in [10,500]:
        for Q in [10,100]:Add(C=C,Q=Q)
    Add(A=0);Add(S=64)
    for C in [0,100]:Add(C=C,G=1)
    for C,Q in [(10,10),(100,100),(500,100)]:
        for M in [1,2,3]:Add(C=C,Q=Q,M=M)
    for R in [1000,100000]:
        for T in [1,2,3]:Add(R=R,M=3,T=T)
    return dict(Campaign='navigation-final',AggregateName='navigation-matched.jsonl',Cases=list(Cases.values()))

def Analyze(Paths):
    Cases=[]
    for Path in Paths:
        for Line in Path.read_text(encoding='utf-8-sig').splitlines():
            if Line.startswith('[AI:NavigationBenchmark] '):Line=Line.split('] ',1)[1]
            if Line.startswith('{'):
                Value=json.loads(Line)
                if 'MainNavigationMicroseconds' in Value:Cases.append(Value)
    if not Cases:raise RuntimeError('No actual navigation benchmark evidence')
    Seen=set()
    for C in Cases:
        Identity=tuple(C[F] for F in Fields)+(C['Trial'],)
        if Identity in Seen:raise RuntimeError('Duplicate case identity')
        Seen.add(Identity)
        if C['CallbackFailures'] or C['PopulationOwnersAfterShutdown'] or C['EmbodimentOwnersAfterShutdown']:raise RuntimeError('Callback or owner failure')
        if C['PhysicalAtEnd']!=C['Characters']:raise RuntimeError('Physical demand was not delivered')
        if C['Activities'] and C['CompletedActivities']!=10000:raise RuntimeError('Activity throughput changed')
        if len(C['EngineStepSamplesMicroseconds'])!=600:raise RuntimeError('Missing Step samples')
        Values=sorted(C['EngineStepSamplesMicroseconds'])
        for K,F in [('P50',.5),('P95',.95),('P99',.99)]:
            if abs(Values[int(F*(len(Values)-1))]-C['EngineStepMicroseconds'][K])>1e-8:raise RuntimeError('Step quantile mismatch')
        if C['Mode']==0 and C['Queries'] and C['ObservedRoutes']<=0:raise RuntimeError('No navigation progress')
    Comparisons=[]
    Groups={tuple(C[F] for F in Fields if F!='Records') for C in Cases}
    for Key in sorted(Groups):
        Selected={R:{C['Trial']:C for C in Cases if C['Records']==R and tuple(C[F] for F in Fields if F!='Records')==Key} for R in [1000,100000]}
        Trials=sorted(Selected[1000].keys()&Selected[100000].keys())
        if len(Trials)<3:continue
        Pairs=[]
        for T in Trials:
            A,B=Selected[1000][T],Selected[100000][T]
            Ratios={F:B[F]/A[F] if A[F] else (1 if B[F]==0 else None) for F in ['CompletedActivities','ObservedRoutes','MovementAdmissions','AcceptedDistance']}
            Pairs.append(dict(Trial=T,BaseP95=A['EngineStepMicroseconds']['P95'],LargerP95=B['EngineStepMicroseconds']['P95'],
                Delta=B['EngineStepMicroseconds']['P95']-A['EngineStepMicroseconds']['P95'],Ratio=B['EngineStepMicroseconds']['P95']/A['EngineStepMicroseconds']['P95'],
                DeliveredWorkRatios=Ratios,EqualDeliveredWork=all(V is not None and .95<=V<=1.05 for V in Ratios.values())))
        Delta=statistics.median(P['Delta'] for P in Pairs);Ratio=statistics.median(P['Ratio'] for P in Pairs)
        Comparisons.append(dict(Conditions=dict(zip([F for F in Fields if F!='Records'],Key)),Pairs=Pairs,MedianDeltaMicroseconds=Delta,
            MedianRatio=Ratio,MaterialDescriptiveIncrease=Delta>50 and Ratio>1.1,EqualDeliveredWork=all(P['EqualDeliveredWork'] for P in Pairs)))
    return dict(SchemaVersion=1,Cases=len(Cases),Scope='Actual headless Engine/Server Luau and two bounded workers; timings do not certify full game capacity',
        Materiality='At least3 same-binary matched pairs; median p95 increase >50us AND >10%; descriptive, not statistical significance. Delivered work must also match.',
        DormantComparisons=Comparisons)

if __name__=='__main__':
    P=argparse.ArgumentParser();P.add_argument('--matrix',action='store_true');P.add_argument('--output',type=Path,required=True);P.add_argument('inputs',nargs='*',type=Path)
    A=P.parse_args();Result=Matrix() if A.matrix else Analyze(A.inputs)
    A.output.parent.mkdir(parents=True,exist_ok=True);A.output.write_text(json.dumps(Result,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(dict(Output=str(A.output),Cases=len(Result['Cases']) if isinstance(Result['Cases'],list) else Result['Cases'])))
