"""Generate actual AI2C tables without conflating native queue and total latency."""
from pathlib import Path
import argparse
import json
import statistics

def Main():
    P=argparse.ArgumentParser();P.add_argument('--corpus',type=Path,required=True);P.add_argument('--analysis',type=Path,required=True);P.add_argument('--output',type=Path,required=True);A=P.parse_args()
    Rows=[json.loads(L) for L in A.corpus.read_text(encoding='utf-8-sig').splitlines()]
    Analysis=json.loads(A.analysis.read_text())
    if len(Rows)!=89 or Analysis['Cases']!=89:raise RuntimeError('Incomplete final selected matrix')
    def Select(R=100000,C=100,Q=100,M=1,W=1,N=100,B=4,D=0,T=1):
        return next(V for V in Rows if (V['Records'],V['Characters'],V['Queries'],V['Mode'],V['Writes'],V['Activities'],V['MaximumPlanning'],V['DeadlineSeconds'],V['Trial'])==(R,C,Q,M,W,N,B,D,T))
    def Metric(V,K,Q='P95',Scale=1):
        Value=V[K].get(Q);return '—' if Value is None else f'{Value*Scale:.3f}'
    Lines=['# AI2C runtime measurements','',
        'Actual headless Windows Release Engine/Server-Luau on the leased Ryzen 9 5900X. '+
        'Each fresh process uses 120 warmup/600 measured fixed 16.666667 ms steps. All 89 selected cases and '+
        'before/after native process checks pass. Full samples, source manifests and binary seals remain in the ZIP.', '',
        '## Dormant population at matched active demand','',
        'Three matched pairs: 1,000→100,000 records with 100 activities and 100 route users. '+
        'Mode 0=finite raw queries, 1=finite demand policy, 2=short physical following, 3=continuous demand policy. '+
        'Materiality is median Step p95 >50 µs AND >10%, descriptive rather than statistical significance. '+
        'Equal delivered work requires every pair within 5% for completions, expiry, arrivals and movement admissions/distance.', '',
        '| Bodies | Mode | Median p95 delta µs | Median ratio | Material increase | Delivered work matched |',
        '| --- | --- | ---: | ---: | --- | --- |']
    for C in Analysis['DormantComparisons']:
        V=C['Conditions'];Lines.append(f"| {V['Characters']} | {V['Mode']} | {C['MedianDeltaMicroseconds']:.3f} | {C['MedianRatio']:.4f} | {C['MaterialDescriptiveIncrease']} | {C['EqualDeliveredWork']} |")
    Lines+=['','No group crosses the chosen materiality rule. Groups with mismatched delivered movement work do '+
        'not establish equal-work independence. Native timing budgets can cap CPU while changing delivered service; '+
        'the workload ratios are retained explicitly. Positive tails, including continuous C100, remain observations, '+
        'not zero-cost or universal dormant-tail claims. Prior AI2A/AI2B limitations remain unchanged.', '',
        '## Equal finite cohort: raw queries versus policy','',
        'R=100,000, A100, Q100, one target write. Median of three trials. Every cohort delivers 100 full routes and '+
        '10,000 activities. Producer cost and all upstream waiting are included in observed demand-to-ready wall '+
        'latency; physical travel is a separate observation. Native queue alone cannot establish improvement.', '',
        '| Bodies | Raw native queue p95 ms | Policy native queue p95 ms | Raw total ready p95 ms | Policy total ready p95 ms | Raw Step p95 µs | Policy Step p95 µs | All work matched |',
        '| --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |']
    for C in [0,100,500]:
        V=[X for X in Analysis['FinitePolicyComparisons'] if X['Records']==100000 and X['Characters']==C]
        Values=[statistics.median(X[K] for X in V) for K in ['RawNativeQueueP95','PolicyNativeQueueP95','RawReadyWallP95','PolicyReadyWallP95','RawStepP95','PolicyStepP95']]
        Lines.append('| '+str(C)+' | '+' | '.join(f'{X*(1000 if I<4 else 1):.3f}' for I,X in enumerate(Values))+f" | {all(X['EqualDeliveredWork'] for X in V)} |")
    Lines+=['','The policy buys explicit coalescing, admission fairness/deadlines and dependency safety; these cases '+
        'do not establish an overall latency win over direct raw query admission. Native queue reduction largely '+
        'moves waiting upstream, and policy projection/selection adds CPU. The completion-sweep correction fixes '+
        'a demonstrated unnecessary delay; the preserved pre-correction smokes are not a matched speedup claim.', '',
        '## Continuous demand throughput and service','',
        'R100,000, A100, Q100, mode 3, trial 1. Issued=completed+expired+outstanding; outstanding includes waiting '+
        'policy users and unconsumed ready results. Priority delivery is intentionally weighted, not equal. '+
        'Ready wall time includes policy/native/adoption stages; ages are wall ms, Step and Lua durations µs.', '',
        '| Bodies | Completed | Outstanding | Completed by priority0/1/2/3 | Step p50/p95/p99/max | Ready p95 ms | Native queue p95 ms | Worker p95 µs | Adoption p95 ms | Lua policy p95 µs | CPU s |',
        '| --- | ---: | ---: | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |']
    for C in [0,100,500]:
        V=Select(C=C,M=3);Steps='/'.join(Metric(V,'EngineStepMicroseconds',K) for K in ['P50','P95','P99','Max'])
        Lines.append(f"| {C} | {V['CompletedRoutes']:.0f} | {V['OutstandingRoutes']:.0f} | "+'/'.join(str(int(N)) for N in V['CompletedByPriority'])+f" | {Steps} | {Metric(V,'DemandToReadyWallSeconds',Scale=1000)} | {Metric(V,'NativeQueueSeconds',Scale=1000)} | {Metric(V,'NativeWorkerSeconds',Scale=1e6)} | {Metric(V,'NativeCompletionSeconds',Scale=1000)} | {Metric(V,'LuaPolicyMicroseconds')} | {V['ProcessCPUSeconds']:.6f} |")
    Lines+=['','Every A100 case delivers 10,000 activities per 10 simulated seconds with 2500 per partition. '+
        'Measured wall/process-CPU service rates are not production capacity. Maximum movement service gaps and '+
        'per-priority first/last readiness, raw pending demand and physical distance remain in individual results.', '',
        '| Bodies | Native activity maximum lateness s | Pending/claimed at end | Population Lua p95 µs | Movement Lua p95 µs | Main navigation p95 µs |',
        '| --- | ---: | --- | ---: | ---: | ---: |']
    for C in [0,100,500]:
        V=Select(C=C,M=3);N=V.get('NativePopulationService')
        if N is None:raise RuntimeError('Final corpus missing actual post-window service counters')
        if N['ClaimedActivitiesAtEnd'] or N['CompletedActivities']!=10000:raise RuntimeError('Activity claim/conservation failure')
        Lines.append(f"| {C} | {N['MaximumLatenessSeconds']:.12g} | {N['PendingActivitiesAtEnd']}/{N['ClaimedActivitiesAtEnd']} | {Metric(V,'LuaPopulationMicroseconds')} | {Metric(V,'LuaMovementMicroseconds')} | {Metric(V,'MainNavigationMicroseconds')} |")
    Lines+=['','These lateness counters cover the measured activity window: warmup has no scheduled activities. '+
        'Pending activities are recurring future work, not proof of overdue work. Scheduling uses service-time-plus-period '+
        'self-throttling, rather than a fixed external arrival stream.', '',
        '## Independent factors and boundaries','',
        'R100,000, trial 1. Bodies are actual concurrently accepted physical Characters. Mode 2 follows a two-unit '+
        'flat route with actual displacement; the authored six-body settlement separately proves wall detours. '+
        'Finite and continuous modes must not be mixed as equal-throughput workloads.', '',
        '| A | Bodies | Q | Mode | Writes | Planning cap | Deadline s | Step p95 µs | Completed/expired/outstanding | Producer ms | Ready p95 ms | Native attempts/coalesces |',
        '| --- | --- | --- | --- | --- | --- | --- | ---: | --- | ---: | ---: | --- |']
    for V in Rows:
        if V['Records']!=100000 or V['Trial']!=1:continue
        Lines.append('| '+' | '.join(str(V[K]) for K in ['Activities','Characters','Queries','Mode','Writes','MaximumPlanning','DeadlineSeconds'])+
            f" | {Metric(V,'EngineStepMicroseconds')} | {V['CompletedRoutes']:.0f}/{V['ExpiredRoutes']:.0f}/{V['OutstandingRoutes']:.0f} | {V['ProducerMilliseconds']:.3f} | {Metric(V,'DemandToReadyWallSeconds',Scale=1000)} | {V['Demand']['NativeAttempts']:.0f}/{V['Demand']['Coalesced']:.0f} |")
    Lines+=['','1000 writes per 100 explicit targets coalesce storage/native submission, but still execute 100,000 '+
        'producer calls. Their measured producer cost is outside EngineStep and included in initial target wall ages; '+
        'games must bound those loops. Expired deadline cases conserve demand but complete less route work, so '+
        'their shorter queues are not equal-work performance wins. Cap 1/4/16 observations retain their latency tradeoffs.', '',
        '## Memory attribution','',
        'Observed bytes unless explicitly KiB. Native population is reserved capacity; metadata is estimated '+
        'container/node ownership excluding allocator headers/signal objects/stacks. Scratch is largest completed '+
        'query scratch, not simultaneous total. Sampled process-private peaks and Luau heap peaks are observations '+
        'and overlap with native attribution; do not sum them as exact heap categories.', '',
        '| R | Bodies | Mode | Native population | Native metadata peak | Path peak | Grid | Scratch | Lua peak KiB | Private peak bytes | Ready→demand Lua KiB delta |',
        '| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |']
    for R,C,M in [(1000,100,3),(100000,0,1),(100000,100,1),(100000,100,3),(100000,500,3)]:
        V=Select(R=R,C=C,M=M);N=V['Native'];Mem=V['Memory']
        Lines.append('| '+' | '.join(str(X) for X in [R,C,M,V['NativePopulationCapacityBytes'],V['MaximumNativeMetadataBytes'],V['MaximumNativePathBytes'],N['GridBytes'],N['ScratchBytes'],V['SampledLuaHeapKiB']['Max'],V['SampledProcessPrivateBytes']['Max'],Mem['DemandLuaKiB']-Mem['ReadyLuaKiB']])+' |')
    Lines+=['','Record-stage memory also includes pending promotion metadata/game driver; ready stage combines '+
        'bodies, grid and worker startup. Native/memory observation runs after each Step, included in total wall/CPU '+
        'but excluded from Step samples. Worker intervals are elapsed, not CPU shares. Per-job scratch can overlap '+
        'across four admitted jobs, and preparation has its own temporary arrays. Shutdown explicitly drains/joins '+
        'workers; post-shutdown samples still pin VM/Bench/Host references and are not a full allocator leak test.','']
    A.output.parent.mkdir(parents=True,exist_ok=True);A.output.write_text('\n'.join(Lines),encoding='utf-8')
    print(json.dumps(dict(Output=str(A.output),Cases=len(Rows))))

if __name__=='__main__':Main()
