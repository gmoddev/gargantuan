---
status: validation
owner: networking
date: 2026-12-28
source_base: 901fd77f5869ee8f910dbec7a0a4ec96e7938a2b
---

# One-object content-scale Remote health diagnosis

## Scope and contracts

This follows the one-object diagnostic failure retained in
[the root-motion validation](GameSessionContentScaleRootMotion.md). The package
writer in `tests/ContentScaleFixture.hpp` accepts one object, and the
`--content-scale` command in `tests/GameSessionBenchmark.cpp` accepts that
package with 32 peers. The documented content qualification uses 100 or 512
objects; one object is a minimization, not a qualified package size. The
distinction between accepted fixture input and qualified size was not explicit
in the command.

The [Remote API](../../docs/src/content/docs/api/networking-and-persistence.mdx)
documents that `FireServer` raises on rejected submission and
`TryFireServer` returns `rate_limited`. The
[Remote design](../CurrentArchitecture/LuauRemotes.md) specifies 256 calls
per peer per Remote per second. `src/network/RemoteManager.cpp` implements
one-second admission windows. The benchmark's unpaced `--content-scale`
loop can run 301 simulation ticks in roughly 0.35–0.58 wall seconds; its
`--content-differential` mode paces frames at 16.667 ms. These are different
wall-clock workloads with the same 100-call and event-health assertions.

## Reproduction

All runs used isolated worker volumes, local provider fixtures, 32 peers,
Clang 19, four CPUs and at most 10 GiB per run. No production source changed.
The original binary was the untouched PR #50 candidate at the source base
above. The experimental binary was built only on the remote worker.

```sh
./gargantuan_game_session_benchmark --content-scale 32 /prior/Package1 local
GARGANTUAN_QUALIFIED_SCALE=1 ./gargantuan_game_session_benchmark --content-scale 32 /prior/Package1 local
./gargantuan_game_session_benchmark --content-differential /prior/Package1 local 25 8 32
./gargantuan_game_session_benchmark --content-scale 32 /prior/Package50 local
./gargantuan_game_session_benchmark --content-scale 32 /packages/Package100 local
```

| Binary and workload | Result | Relevant observation |
| --- | --- | --- |
| Original, one object, unpaced | Fail, 0/1 | Eviction had zero Remote events and `actionEventStalled=1`; root-motion gates passed. |
| Experimental immediate event retry, one object, unpaced | Fail, 0/1 | Load had 220 rejected local retries; eviction did not complete the RemoteFunction. |
| Experimental 50 ms event retry, one object, unpaced | Fail, 0/2 | Eviction had 128 event ACKs and no action/event stall, but only 61–68 of 100 RPC samples at the 1200-tick bound. |
| Experimental qualified flag without frame pacing, one object | Fail, 0/1 | Baseline reached 1200 ticks in 714 ms with 7 RPC samples, no RPC errors, and no event rate-limit retries. |
| Experimental diagnostic logging, one object, unpaced | Fail, 0/1 | Eviction had 128 event ACKs, zero reported RPC errors, and only 56 RPC samples at the bound. No RPC failure callback was printed. |
| Original, one object, paced differential | Pass, 1/1 | Four phases each had 100 RPC samples, 100 event ACKs, zero RPC errors, and healthy service gates. |
| Experimental, one object, paced differential | Pass, 1/1 | Same four-phase result, with zero local rate-limit retries. |
| Experimental, 50 and 100 objects, unpaced | Pass, 1/1 each | Both completed all four phases with 100 RPC samples and no RPC errors per phase. The previous validation also passed three original 50-object and three original 100-object runs. |

The experiment changed only the test script to commit an event offer and its
pending state after `TryFireServer` accepted it, back off 50 ms after a local
`rate_limited` rejection, and expose the rejection count. It retained every
existing health assertion. This corrected the zero-event symptom, but did not
make the unpaced one-object run complete its separate 100-call RPC check.
Because the original binary passes the paced one-object run, the experiment
was reverted. This branch contains only this report and its inventory entry.

## Disposition

The unpaced one-object result is a **fixture workload mismatch**, with high
confidence: the same original binary and package pass when the existing
benchmark runs at a real frame cadence. The `FireServer` bookkeeping is a
**fixture error** exposed by admission rejection: the script sets
`EventPending` before a call documented to raise. The experiment shows that
correcting it changes zero events to 128 ACKs. It is a separate cleanup
opportunity, not evidence that the engine dropped accepted events. The
accepted-input versus qualified-size distinction is a **documentation
ambiguity**. No production engine defect is demonstrated. The exact cause of
the unpaced outstanding RPC at the tick bound remains uncertain; the
diagnostic run had zero terminal RPC errors, and the evidence does not isolate
server quota rejection from delayed response handling.

Keep the original unpaced failure runnable with the first command above.
Use the paced differential command for one-object functional health. Do not
lower the 100-call, event ACK or action health gates to make the accelerated
minimization pass. If one-object unpaced qualification becomes a supported
target, specify a wall-clock phase budget and a submission cadence before
changing the benchmark.

## Evidence

Worker artifact directory:
`C:\Sandbox\Codex\Artifacts\ContentScaleRemoteEvent`.
The original one-object unpaced failure is also retained as
`C:\Sandbox\Codex\Artifacts\ContentRootMotion\Candidate-1.log.gz`.
SHA-256 hashes identify key logs:

| Log | SHA-256 |
| --- | --- |
| `Candidate-1.log.gz` | `D2BF4A03A6F9FE420C75FCC4F5CF99485B44835D763C496EB0BB86C219645AAC` |
| `Candidate-1-1.log` | `389C6D337500AE83DAD59708E39B6E76E5F8E22990A519D2D3E5649F6BA1AAAC` |
| `Candidate2-1.log` | `009365D322C2A43FDB45A3CCBF7EBEECCD788F2AE41B8F5C40EE01155C450B01` |
| `Candidate2-Min1-2.log` | `5C9C02B083685D47A80ED44BA5B134263D1395747F318CA6EC4D9D548B3A7181` |
| `Candidate2-Qualified1.log` | `4CAEE86BE6924563E898C497571A30D70690E79E07DCFCF096FB748A3E4A286D` |
| `Candidate3-Min1-1.log` | `B9A4C53CA7854183FF251F565FF44B5003191B9B04C2CD942BCDC218653518FB` |
| `Original-Min1-Paced.log` | `A4E85BBAB91FB8FABBA4D0ABE563885C2F1331511964A2D4C6B639DC9AFF6F37` |
| `Candidate3-Min1-Paced.log` | `89B796704F2B3591CC3F817C1E049A56F2F13DD7E6262F524524A00351C8FF4A` |
| `Candidate2-Full50-1.log` | `188859D07D20C4D3B46FB4653B5FEA97CE2B900FF7FDF28C107F36D13458BC7C` |
| `Candidate2-Full100-1.log` | `36822DC13324D02A0CD3BDC4780E3EC0CA70C2F4A7CCBA30DEC0D2607833E5DF` |
