"""Summarize actual same-binary AI2D results, retaining unequal-work comparisons."""
import argparse
import json
import statistics
from pathlib import Path


def Main():
    P=argparse.ArgumentParser();P.add_argument('--corpus',type=Path,required=True)
    P.add_argument('--output',type=Path,required=True);P.add_argument('--markdown',type=Path,required=True)
    A=P.parse_args();Rows=[json.loads(L) for L in A.corpus.read_text(encoding='utf-8-sig').splitlines()]
    if len(Rows)!=109:raise RuntimeError('Expected complete 109-case corpus')
    def Key(V):return tuple(V[K] for K in ['Records','Activities','Characters','Queries','Mode','Writes','MaximumPlanning','DeadlineSeconds','Trial'])
    Full={Key(V):V for V in Rows if not V['SummaryReads']};Summary={Key(V):V for V in Rows if V['SummaryReads']}
    if len(Full)!=42 or len(Summary)!=67:raise RuntimeError('Expected 42 full and 67 summary cases')
    def P95(V,K):return V[K].get('P95')
    def Equal(A,B):
        Ratios={}
        for K in ['CompletedRoutes','ExpiredRoutes','Arrivals','CompletedActivities']:
            X,Y=A[K],B[K];Ratios[K]=1 if X==Y==0 else (Y/X if X else None)
        for K in ['Admissions','AcceptedDistance']:
            X,Y=A['Movement'][K],B['Movement'][K];Ratios['Movement'+K]=1 if X==Y==0 else (Y/X if X else None)
        return all(X is not None and .95<=X<=1.05 for X in Ratios.values()),Ratios
    Pairs=[]
    for K,F in Full.items():
        S=Summary[K];Match,Ratios=Equal(F,S)
        Pairs.append(dict(Records=F['Records'],Activities=F['Activities'],Characters=F['Characters'],Queries=F['Queries'],Mode=F['Mode'],Trial=F['Trial'],
            EqualDeliveredWork=Match,WorkRatios=Ratios,FullStepP95=P95(F,'EngineStepMicroseconds'),SummaryStepP95=P95(S,'EngineStepMicroseconds'),
            FullPolicyP95=P95(F,'LuaPolicyMicroseconds'),SummaryPolicyP95=P95(S,'LuaPolicyMicroseconds'),
            FullReadyP95=P95(F,'DemandToReadyWallSeconds'),SummaryReadyP95=P95(S,'DemandToReadyWallSeconds'),
            FullPrivatePeak=F['SampledProcessPrivateBytes']['Max'],SummaryPrivatePeak=S['SampledProcessPrivateBytes']['Max'],
            FullLuaPeakKiB=F['SampledLuaHeapKiB']['Max'],SummaryLuaPeakKiB=S['SampledLuaHeapKiB']['Max']))
    Groups=[]
    for R in [1000,100000]:
        for C,M in [(0,1),(0,3),(100,1),(100,3),(500,1),(500,3),(100,2)]:
            G=[V for V in Pairs if (V['Records'],V['Characters'],V['Mode'])==(R,C,M)]
            if len(G)!=3:raise RuntimeError('Missing paired trials')
            T=dict(Records=R,Characters=C,Mode=M,EqualDeliveredWork=all(V['EqualDeliveredWork'] for V in G))
            for K in ['FullStepP95','SummaryStepP95','FullPolicyP95','SummaryPolicyP95','FullReadyP95','SummaryReadyP95','FullPrivatePeak','SummaryPrivatePeak','FullLuaPeakKiB','SummaryLuaPeakKiB']:
                T[K]=statistics.median(V[K] for V in G)
            T['MedianPairedStepDelta']=statistics.median(V['SummaryStepP95']-V['FullStepP95'] for V in G)
            T['MedianPairedStepRatio']=statistics.median(V['SummaryStepP95']/V['FullStepP95'] for V in G);Groups.append(T)
    Dormant=[]
    for C,M in [(0,1),(0,3),(100,1),(100,3),(500,1),(500,3),(100,2)]:
        G=[]
        for T in range(1,4):
            F=next(V for V in Rows if V['SummaryReads'] and (V['Records'],V['Characters'],V['Mode'],V['Queries'],V['Trial'])==(1000,C,M,100,T))
            S=next(V for V in Rows if V['SummaryReads'] and (V['Records'],V['Characters'],V['Mode'],V['Queries'],V['Trial'])==(100000,C,M,100,T))
            Match,Ratios=Equal(F,S);G.append(dict(Trial=T,EqualDeliveredWork=Match,WorkRatios=Ratios,Delta=P95(S,'EngineStepMicroseconds')-P95(F,'EngineStepMicroseconds'),Ratio=P95(S,'EngineStepMicroseconds')/P95(F,'EngineStepMicroseconds')))
        Delta=statistics.median(V['Delta'] for V in G);Ratio=statistics.median(V['Ratio'] for V in G)
        Dormant.append(dict(Characters=C,Mode=M,MedianDeltaMicroseconds=Delta,MedianRatio=Ratio,MaterialDescriptiveIncrease=Delta>50 and Ratio>1.1,EqualDeliveredWork=all(V['EqualDeliveredWork'] for V in G),Pairs=G))
    Outcome=dict(Cases=len(Rows),PairedCases=len(Pairs)*2,Pairs=Pairs,Groups=Groups,DormantComparisons=Dormant,
        Scope='Same-binary full/summary path, three alternating-order trials. Delivered work within 5% required for equal-work inference. Material dormant rule: median p95 >50us AND >10%. Descriptive observations, not statistical or universal hardware claims.')
    A.output.parent.mkdir(parents=True,exist_ok=True);A.output.write_text(json.dumps(Outcome,indent=2)+'\n',encoding='utf-8')
    Lines=['# AI2D actual runtime measurements','','109 fresh-process cases: 84 paired full/summary cases plus 25 independent-factor/boundary observations. Windows Release headless Engine/Server-Luau, Ryzen 9 5900X, 120 warmup/600 fixed 16.666667 ms steps. Full raw samples, receipts and executable/input hashes remain retained.','',
        '## Same-binary full versus summary reads','','A100/Q100, one target write, planning cap4, no deadline. Modes 1=finite planning, 2=short physical following, 3=continuous planning. Three alternating-order trials. Full reads select the retained implementation path in this new executable; they are not relabeled AI2C C7 timings. Columns are medians of trial p95 values. Equal work requires every pair within 5% for routes, activities, arrivals and movement admissions/distance.','',
        '| Records | Bodies | Mode | Full Step p95 µs | Summary Step p95 µs | Full policy p95 µs | Summary policy p95 µs | Full ready p95 ms | Summary ready p95 ms | Equal work |',
        '| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |']
    for V in Groups:Lines.append('| '+ ' | '.join(str(V[K]) for K in ['Records','Characters','Mode'])+' | '+' | '.join(f'{V[K]*(1000 if "Ready" in K else 1):.3f}' for K in ['FullStepP95','SummaryStepP95','FullPolicyP95','SummaryPolicyP95','FullReadyP95','SummaryReadyP95'])+f" | {V['EqualDeliveredWork']} |")
    Lines+=['','## Dormant records at fixed active demand','','Summary reads, 1,000→100,000 records, A100/Q100. Materiality is >50 µs AND >10% median paired Step p95; descriptive only. Changing delivered service cannot establish equal-work independence.','',
        '| Bodies | Mode | Median paired p95 delta µs | Median ratio | Material increase | Equal work |','| --- | --- | ---: | ---: | --- | --- |']
    for V in Dormant:Lines.append(f"| {V['Characters']} | {V['Mode']} | {V['MedianDeltaMicroseconds']:.3f} | {V['MedianRatio']:.4f} | {V['MaterialDescriptiveIncrease']} | {V['EqualDeliveredWork']} |")
    Lines+=['','## Continuous service and memory','','Summary reads, R100,000/A100/Q100, trial1. Elapsed Lua policy sections include native calls; worker elapsed intervals overlap Main and are not CPU shares. Sampled private/Lua peaks overlap native estimates. Native metadata excludes allocator headers, signal objects and stacks.','',
        '| Bodies | Routes completed/outstanding/expired | Priority0/1/2/3 | Step p50/p95/p99/max µs | Ready p95 ms | Queue p95 ms | Worker p95 µs | Adoption p95 ms | Policy p95 µs | CPU s |','| --- | --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |']
    Continuous=[V for V in Rows if V['SummaryReads'] and V['Records']==100000 and V['Mode']==3 and V['Trial']==1]
    for V in Continuous:
        D=V['EngineStepMicroseconds'];Lines.append(f"| {V['Characters']} | {V['CompletedRoutes']:.0f}/{V['OutstandingRoutes']:.0f}/{V['ExpiredRoutes']:.0f} | "+'/'.join(str(int(X)) for X in V['CompletedByPriority'])+' | '+'/'.join(f'{D[K]:.3f}' for K in ['P50','P95','P99','Max'])+' | '+' | '.join(f'{P95(V,K)*Scale:.3f}' for K,Scale in [('DemandToReadyWallSeconds',1000),('NativeQueueSeconds',1000),('NativeWorkerSeconds',1e6),('NativeCompletionSeconds',1000),('LuaPolicyMicroseconds',1)])+f" | {V['ProcessCPUSeconds']:.6f} |")
    Lines+=['','| Bodies | Native population bytes | Metadata peak estimate | Path peak bytes | Grid bytes | Largest completed scratch | Lua peak KiB | Private peak bytes | Activity max lateness s | Pending/claimed |','| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |']
    for V in Continuous:
        N=V['NativePopulationService'];Lines.append('| '+' | '.join(str(X) for X in [V['Characters'],V['NativePopulationCapacityBytes'],V['MaximumNativeMetadataBytes'],V['MaximumNativePathBytes'],V['Native']['GridBytes'],V['Native']['ScratchBytes'],V['SampledLuaHeapKiB']['Max'],V['SampledProcessPrivateBytes']['Max'],N['MaximumLatenessSeconds'],f"{N['PendingActivitiesAtEnd']}/{N['ClaimedActivitiesAtEnd']}"])+' |')
    Lines+=['','## Independent factors and admission boundaries','','R100,000, summary reads, trial1. These are single observations, not repeated capacity estimates. Expiry changes delivered route work and does not establish an equal-work speedup.','',
        '| Activities | Bodies | Query users | Writes | Planning cap | Deadline s | Step p95 µs | Completed/expired/outstanding | Producer ms | Ready p95 ms |','| --- | --- | --- | --- | --- | --- | ---: | --- | ---: | ---: |']
    for V in Rows:
        if not V['SummaryReads'] or V['Records']!=100000 or V['Trial']!=1 or V['Mode']!=1:continue
        Age=P95(V,'DemandToReadyWallSeconds');Age='—' if Age is None else f'{Age*1000:.3f}'
        Lines.append('| '+' | '.join(str(V[K]) for K in ['Activities','Characters','Queries','Writes','MaximumPlanning','DeadlineSeconds'])+f" | {P95(V,'EngineStepMicroseconds'):.3f} | {V['CompletedRoutes']:.0f}/{V['ExpiredRoutes']:.0f}/{V['OutstandingRoutes']:.0f} | {V['ProducerMilliseconds']:.3f} | {Age} |")
    Lines+=['','All accepted A100 cases deliver 10,000 recurring activities with 2500 per partition. Issued routes equal completed+expired+outstanding. Each result retains body counts, actual movement admissions/distance/gaps, producer cost, native/memory phase observations, per-tick samples and shutdown ownership. Deadline expiry is not route completion. Fixed-step self-rescheduling is not a fixed external arrival stream or arbitrary-overload capacity proof.','',
        'Native/memory observers run outside Step and inside observed CPU/wall. VM/Host references remain pinned after shutdown; zero workers/owners is not a complete allocator leak test. No graphical Player, physical transport, general geometry, sanitizer or independent AI2D review is implied.','']
    A.markdown.parent.mkdir(parents=True,exist_ok=True);A.markdown.write_text('\n'.join(Lines),encoding='utf-8')
    print(json.dumps(dict(Cases=len(Rows),Groups=len(Groups),DormantGroups=len(Dormant),Output=str(A.output))))


if __name__=='__main__':Main()
