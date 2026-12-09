"""Generate compact tables from retained actual AI2B runtime measurements."""
from pathlib import Path
import argparse
import json
import statistics


def Read(Path):
    return [json.loads(Line) for Line in Path.read_text(encoding='utf-8-sig').splitlines() if Line.strip()]


def Main():
    Parser=argparse.ArgumentParser()
    Parser.add_argument('--reports',type=Path,required=True)
    Parser.add_argument('--output',type=Path,required=True)
    Args=Parser.parse_args(); Root=Args.reports
    Navigation=Read(Root/'remote/Runtime/navigation-final-20261205053046/navigation-matched.jsonl')
    Analysis=json.loads((Root/'navigation-analysis.json').read_text())
    # The first campaign stopped on an invalid fixture CLI after one valid AI1 case.
    First=[P for P in (Root/'remote/Runtime').glob('navigation-inherited-final-*/inherited-matched.jsonl') if '-R2-' not in str(P)]
    if len(First)!=1: raise RuntimeError('Expected one retained partial reference campaign')
    References=Read(First[0])+Read(Root/'remote/Runtime/navigation-inherited-final-R2-20261205053236/inherited-matched.jsonl')
    if len(Navigation)!=54 or len(References)!=18:raise RuntimeError('Incomplete selected corpus')
    for C in References:
        if C['CompletedDuringWindow']!=10000 or C['PartitionCompletions']!=[2500]*4:raise RuntimeError('Reference service/fairness drift')
        if C.get('CallbackFailures',0):raise RuntimeError('Reference callback failure')
    for C in Navigation:
        if C['Mode'] in [2,3] and C['Queries'] and (C['Arrivals']<=0 or C['AcceptedDistance']<=0):raise RuntimeError('Route follower made no actual progress')
        if C['ShutdownDiagnostics']['WorkerJobs'] or C['ShutdownDiagnostics']['Draining']:raise RuntimeError('Physical worker survived shutdown')
    def D(C,Field,Key='P95',Scale=1):
        V=C[Field].get(Key)
        return '—' if V is None else f'{V*Scale:.2f}'
    Lines=['# AI2B matched runtime measurements','',
        'Actual Windows Release Engine/Server-Luau execution on the leased Ryzen9 5900X worker. '+
        'Each process has 120 warmup and 600 measured fixed 16.666667ms ticks. '+
        'Timings are microseconds unless stated. Raw distributions and all samples are in the reports ZIP.', '',
        '## Dormant population:1,000 versus100,000 records','',
        'Three same-binary matched pairs per row; 100 active activities throughout. '+
        'Materiality is a descriptive median increase >50µs AND >10%, not a statistical test. '+
        'Equal delivered work requires every pair within 5% for activities, routes, movement admissions and distance.', '',
        '| Bodies | Queries | Mode | Median p95 delta µs | Median ratio | Material increase | All delivered work matched |',
        '| --- | --- | --- | ---: | ---: | --- | --- |']
    for C in Analysis['DormantComparisons']:
        V=C['Conditions'];Lines.append(f"| {V['Characters']} | {V['Queries']} | {V['Mode']} | {C['MedianDeltaMicroseconds']:.2f} | {C['MedianRatio']:.4f} | {C['MaterialDescriptiveIncrease']} | {C['EqualDeliveredWork']} |")
    Lines+=['','No matched set crosses the chosen material threshold. The C0/Q10 row has route completion variance '+
        'above 5% in two pairs, so it does not establish equal delivered work. Mode3 has a positive 71.2µs median tail '+
        'difference(2.4%), retained here. Earlier AI2A adverse slices and their confirmations remain historical limits.', '',
        '## Independent active work, query count and physical count','',
        'R=100,000;trial1. Mode0 queries separate abstract individuals; physical bodies remain real and receive Stop '+
        'movement servicing. Mode1 is direct destination,2 authored detour,3 planned following. S is grid side. '+
        'A is scheduled activity count, Q the route-user demand. G indicates finite static wall changes.', '',
        '| A | Bodies | Q | Mode | S | G | Step p50 | p95 | p99 | Max | Routes | Arrivals | Accepted distance | CPU s |',
        '| --- | --- | --- | --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |']
    Selected=[C for C in Navigation if C['Records']==100000 and C['Trial']==1]
    for C in Selected:
        Lines.append('| '+' | '.join([str(C[F]) for F in ['Activities','Characters','Queries','Mode','GridSide','GeometryChurn']]+
            [D(C,'EngineStepMicroseconds',K) for K in ['P50','P95','P99','Max']]+
            [f"{C['ObservedRoutes']:.0f}",f"{C['Arrivals']:.0f}",f"{C['AcceptedDistance']:.2f}",f"{C['ProcessCPUSeconds']:.6f}"])+ ' |')
    Lines+=['','Direct movement can hit the wall and does less useful travel. These are observed policy costs, '+
        'not equal-throughput algorithm speedups. Planned and authored paths differ too. Each active case completes '+
        '10,000 activities in10 simulated seconds; actual process CPU/wall windows are distinct from simulated time.', '',
        '## Navigation service and latency','',
        'Trial1 query-only128-side grid,A100. Delivered ages are wall milliseconds; worker is elapsed microseconds. '+
        'Mode3 policy does not collect individual delivered latency samples; its native maxima remain in raw diagnostics.', '',
        '| Bodies | Q | G | Main p95 µs | Queue p95 ms | Worker p95 µs | Completion adoption p95 ms | Queue max ms | Prepar. cumulative µs | Invalidation max µs |',
        '| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |']
    for C in Selected:
        if C['Mode'] or C['GridSide']!=128 or not C['Queries'] or C['Activities']!=100:continue
        V=C['Diagnostics'];Lines.append(f"| {C['Characters']} | {C['Queries']} | {C['GeometryChurn']} | {D(C,'MainNavigationMicroseconds')} | {D(C,'DeliveredQueueSeconds',Scale=1000)} | {D(C,'DeliveredWorkerSeconds',Scale=1e6)} | {D(C,'DeliveredCompletionSeconds',Scale=1000)} | {V['MaximumQueueSeconds']*1000:.2f} | {V['PreparationNanoseconds']/1000:.2f} | {V['MaximumInvalidationNanoseconds']/1000:.2f} |")
    Lines+=['','Queue age grows with physical cost because each fast-as-possible fixed step services a bounded number '+
        'of requests. Worker compute and completion adoption are separate. Current oldest pending age and raw arrays '+
        'include uncompleted demand; delivered samples alone must not imply that every request was delivered. '+
        'Worker completion counters include canceled submitted work through shutdown. Native worker time is elapsed, '+
        'not CPU time. Process CPU includes worker threads and the post-Step diagnostic observer.', '',
        '## Memory attribution','',
        'All sizes below bytes, except explicitly KiB. Native population reports reserved capacity; grid/path report '+
        'vector capacities; metadata is an estimate of container/node ownership, excluding allocator headers, signal '+
        'objects and thread stacks. Scratch is the largest completed query scratch, not a simultaneous heap census. '+
        'Process-private and Luau heap phases are observations with broader attribution.', '',
        '| R | Bodies | Q | Native population | Navigation metadata | Grid | Path | Scratch peak | Actor IDs | Record-stage private delta | Ready private delta | Lua ready KiB |',
        '| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |']
    for R,C,Q in [(1000,100,100),(100000,0,0),(100000,0,100),(100000,100,100),(100000,500,100)]:
        V=next(X for X in Navigation if X['Records']==R and X['Characters']==C and X['Queries']==Q and X['Mode']==0 and X['GridSide']==128 and X['Trial']==1 and X['GeometryChurn']==0 and X['Activities']==100)
        N=V['Diagnostics'];M=V['Memory'];Lines.append('| '+' | '.join(str(X) for X in [R,C,Q,V['NativePopulationCapacityBytes'],N['MetadataBytes'],N['GridBytes'],N['PathBytes'],N['ScratchBytes'],N['ActorDependencies'],M['WithRecordsPrivateBytes']-M['BasePrivateBytes'],M['WithReadyGeometryPrivateBytes']-M['WithRecordsPrivateBytes'],M['WithReadyGeometryLuaKiB']])+' |')
    Lines+=['','Record phase includes pending promotion metadata and the game driver. Ready phase combines physical '+
        'bodies, geometry capture/grid and worker startup. Per-query scratch may be live on up to four admitted jobs; '+
        'grid preparation also allocates a temporary blocked-cell array. These categories must not be summed as exact '+
        'total heap. Post-shutdown samples retain the VM, Bench globals and Host service pointers, and are not a full leak test.', '',
        '## Inherited service and physical controls on the final core','',
        'The selected 18 unchanged AI1/AI2A benchmark cases retain their original fixtures. '+
        'The first reference campaign stopped after one valid AI1 measurement because the new plan mistakenly passed '+
        'a body count to a Boolean Moving argument; corrected 17 remaining cases ran separately. '+
        'No valid case was discarded or relabeled. Native AI1, AI2A and SimulatedNetwork controls passed before that plan error.', '',
        '| Fixture | R | Bodies | Median Step p95 µs | Activity lateness p95 max s | Pending age max s | Partition completions |',
        '| --- | --- | --- | ---: | ---: | ---: | --- |']
    for Kind in ['AI1','AI2A']:
        for R in [1000,100000]:
            for Bodies in ([0] if Kind=='AI1' else [100,500]):
                Group=[C for C in References if C['Records']==R and C['PhysicalCharacters']==Bodies]
                if len(Group)!=3:raise RuntimeError('Missing matched reference triple')
                Age='PendingQueueAgeSeconds' if Kind=='AI1' else 'QueueAgeSeconds'
                Lines.append(f"| {Kind} | {R} | {Bodies} | {statistics.median(C['EngineStepMicroseconds']['P95'] for C in Group):.2f} | {max(C['DeliveredLatenessSeconds']['P95'] for C in Group):.9g} | {max(C[Age]['Max'] for C in Group):.9g} | 2500/2500/2500/2500 |")
    Lines+=['','All 18 deliver 10,000 activities, equal four-partition service and zero overdue pending age at these '+
        'demands. These are low-overload baseline observations; finite navigation pressure and four-owner fairness '+
        'have separate native controls. Cooperative budgets are not hard real-time guarantees.', '',
        'No sanitizer, graphical Player/Studio, live transport, general Terrain, crowds or universal capacity claim '+
        'is made. Full input manifests, failures, binary seals and individual raw arrays are retained separately.','']
    Args.output.parent.mkdir(parents=True,exist_ok=True);Args.output.write_text('\n'.join(Lines),encoding='utf-8')
    print(json.dumps({'Output':str(Args.output),'NavigationCases':len(Navigation),'ReferenceCases':len(References)}))


if __name__=='__main__':Main()
