"""Selected AI2C factors and descriptive matched analysis of actual Engine runs."""
from pathlib import Path
import argparse
import json
import statistics

Fields=['Records','Activities','Characters','Queries','Mode','Writes','MaximumPlanning','DeadlineSeconds']

def Matrix():
    Cases={}
    def Add(R=100000,A=100,C=100,Q=100,M=1,W=1,P=4,D=0,T=1):
        Name=f'R{R}-A{A}-C{C}-Q{Q}-M{M}-W{W}-P{P}-D{D}-T{T}'
        Cases[Name]=dict(Name=Name.replace('.','p'),Executable='gargantuan_population_demand_benchmark.exe',
            Arguments=[R,A,C,Q,M,W,P,D,T],TimeoutSeconds=180,ResultPrefix='[AI:DemandBenchmark] ')
    for R in [1000,100000]:
        for C in [0,100,500]:
            for M in [0,1,3]:
                for T in [1,2,3]:Add(R=R,C=C,M=M,T=T)
    for A in [0,100]:
        for C in [0,10,100,500]:Add(A=A,C=C,Q=0)
    for C in [0,100,500]:
        for Q in [1,10,128]:Add(C=C,Q=Q)
    for C in [100,500]:Add(C=C,Q=128,M=0)
    for P in [1,16]:Add(P=P)
    for C in [0,100]:
        for W in [8,1000]:Add(C=C,W=W)
    for D in [.05,.25]:Add(D=D)
    for R in [1000,100000]:
        for T in [1,2,3]:Add(R=R,M=2,T=T)
    Add(C=10,Q=10,M=2);Add(C=500,M=2)
    return dict(Campaign='demand-final',AggregateName='demand-matched.jsonl',Cases=list(Cases.values()))

def Read(Paths):
    Cases=[]
    for P in Paths:
        for Line in P.read_text(encoding='utf-8-sig').splitlines():
            if Line.startswith('[AI:DemandBenchmark] '):Line=Line.split('] ',1)[1]
            V=json.loads(Line)
            if 'DemandToReadyWallSeconds' in V:Cases.append(V)
    return Cases

def Analyze(Cases):
    if not Cases:raise RuntimeError('No actual demand evidence')
    Seen=set()
    for C in Cases:
        Key=tuple(C[F] for F in Fields)+(C['Trial'],)
        if Key in Seen:raise RuntimeError('Duplicate measurement identity')
        Seen.add(Key)
        if C['CallbackFailures'] or C['OwnersAfterShutdown'] or C['ShutdownNative']['WorkerJobs'] or C['ShutdownNative']['Draining']:raise RuntimeError('Runtime/cleanup failure')
        if C['PhysicalAtEnd']!=C['Characters'] or C['MaximumNativeRequests']>128:raise RuntimeError('Physical/capacity demand mismatch')
        if C['Demand']['MaximumPlanning']>C['MaximumPlanning']:raise RuntimeError('Planning bound exceeded')
        if C['CompletedActivities']!=C['Activities']*100:raise RuntimeError('Activity throughput changed')
        if C['PartitionCompletions']!=[C['CompletedActivities']/4]*4:raise RuntimeError('Unequal activity partition delivery')
        if C['CompletedRoutes']+C['ExpiredRoutes']+C['OutstandingRoutes']!=C['IssuedRoutes']:raise RuntimeError('Demand conservation failure')
        if C['Mode']!=3 and C['OutstandingRoutes']:raise RuntimeError('Finite cohort incomplete')
        if C['DeadlineSeconds']==0 and C['Mode']!=3 and C['CompletedRoutes']!=C['Queries']:raise RuntimeError('Finite route work was not delivered')
        if C['Mode']==2 and C['Arrivals']!=C['Queries']:raise RuntimeError('Physical route work was not delivered')
        if C['Mode']>0 and not C['DeadlineSeconds'] and C['Mode']!=3 and C['Demand']['NativeAttempts']!=C['Queries']:raise RuntimeError('Unexpected unchanged-dependency retry')
        Samples=sorted(C['EngineStepSamplesMicroseconds'])
        if len(Samples)!=600:raise RuntimeError('Missing Step observations')
        for K,F in [('P50',.5),('P95',.95),('P99',.99)]:
            if abs(Samples[int(F*(len(Samples)-1))]-C['EngineStepMicroseconds'][K])>1e-8:raise RuntimeError('Step quantile mismatch')
    def Ratio(A,B):return B/A if A else (1 if B==0 else None)
    def Work(A,B):
        V={F:Ratio(A[F],B[F]) for F in ['CompletedActivities','CompletedRoutes','ExpiredRoutes','Arrivals']}
        V.update({F:Ratio(A['Movement'][F],B['Movement'][F]) for F in ['Admissions','AcceptedDistance']})
        return V
    Dormant=[]
    Keys={tuple(C[F] for F in Fields if F!='Records') for C in Cases}
    for K in sorted(Keys):
        Groups={R:{C['Trial']:C for C in Cases if C['Records']==R and tuple(C[F] for F in Fields if F!='Records')==K} for R in [1000,100000]}
        Trials=sorted(Groups[1000].keys()&Groups[100000].keys())
        if len(Trials)<3:continue
        Pairs=[]
        for T in Trials:
            A,B=Groups[1000][T],Groups[100000][T];W=Work(A,B)
            Pairs.append(dict(Trial=T,BaseStepP95=A['EngineStepMicroseconds']['P95'],LargerStepP95=B['EngineStepMicroseconds']['P95'],
                DeltaMicroseconds=B['EngineStepMicroseconds']['P95']-A['EngineStepMicroseconds']['P95'],Ratio=Ratio(A['EngineStepMicroseconds']['P95'],B['EngineStepMicroseconds']['P95']),
                DeliveredWorkRatios=W,EqualDeliveredWork=all(V is not None and .95<=V<=1.05 for V in W.values())))
        Delta=statistics.median(P['DeltaMicroseconds'] for P in Pairs);R=statistics.median(P['Ratio'] for P in Pairs)
        Dormant.append(dict(Conditions=dict(zip([F for F in Fields if F!='Records'],K)),Pairs=Pairs,MedianDeltaMicroseconds=Delta,MedianRatio=R,
            MaterialDescriptiveIncrease=Delta>50 and R>1.1,EqualDeliveredWork=all(P['EqualDeliveredWork'] for P in Pairs)))
    Policy=[]
    for R in [1000,100000]:
        for C in [0,100,500]:
            Groups={M:{V['Trial']:V for V in Cases if V['Records']==R and V['Characters']==C and V['Mode']==M and V['Activities']==100 and V['Queries']==100 and V['Writes']==1 and V['MaximumPlanning']==4 and V['DeadlineSeconds']==0} for M in [0,1]}
            for T in sorted(Groups[0].keys()&Groups[1].keys()):
                A,B=Groups[0][T],Groups[1][T];W=Work(A,B)
                Policy.append(dict(Records=R,Characters=C,Trial=T,DeliveredWorkRatios=W,EqualDeliveredWork=all(V is not None and .95<=V<=1.05 for V in W.values()),
                    RawReadyWallP95=A['DemandToReadyWallSeconds']['P95'],PolicyReadyWallP95=B['DemandToReadyWallSeconds']['P95'],
                    RawNativeQueueP95=A['NativeQueueSeconds']['P95'],PolicyNativeQueueP95=B['NativeQueueSeconds']['P95'],
                    RawStepP95=A['EngineStepMicroseconds']['P95'],PolicyStepP95=B['EngineStepMicroseconds']['P95']))
    return dict(SchemaVersion=1,Cases=len(Cases),DormantComparisons=Dormant,FinitePolicyComparisons=Policy,
        Materiality='Three same-binary matched pairs; median p95 >50us AND >10%; descriptive, not significance. Delivered work within5% for every pair is required for equal-work conclusions.',
        Limits='Finite and continuous demand have different scopes. Deadline-expired work is conserved but not completed work. Native queue reduction alone is not an end-to-end latency improvement. Producer CPU and sampled observer overhead remain separately attributed.')

if __name__=='__main__':
    P=argparse.ArgumentParser();P.add_argument('--matrix',action='store_true');P.add_argument('--output',type=Path,required=True);P.add_argument('inputs',type=Path,nargs='*');A=P.parse_args()
    R=Matrix() if A.matrix else Analyze(Read(A.inputs));A.output.parent.mkdir(parents=True,exist_ok=True);A.output.write_text(json.dumps(R,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(dict(Output=str(A.output),Cases=len(R['Cases']) if isinstance(R['Cases'],list) else R['Cases'])))
