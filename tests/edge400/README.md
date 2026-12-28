# Engine edge cases

These 400 probes exercise public behavior at `516bcad13c34a3f14db32d4efd5ac5b5423325fc`. [Plan.tsv](Plan.tsv) and [Sources.md](Sources.md) are byte copies of the blind design frozen outside the checkout. [Freeze.txt](Freeze.txt) records the clean base, branch, UTC time and SHA-256 digests. Interpret the expected column as a set of hypotheses. Some derive consequences across contracts or test an interpretation of unspecified behavior.

## Merged-main verification

The suite was integrated without changing its frozen plan or numbered expectations.
At merged main `b36abd32dbd9eb2240a9ddba0cb128855307d7a0`, the ordinary
remote Release runner passed all 400 cases. The eight focused numbered cases
034, 049, 076, 127, 152, 153, 199, and 254 passed in three independent
runs each (24/24). [Findings.md](Findings.md) remains the original baseline
and integrated-main investigation; the later four-defect correction is recorded
in [stabilization evidence](../../devdocs/Validation/EngineEdgeCaseStabilization.md).
The [performance roadmap](../../devdocs/FutureArchitecture/PerformanceRoadmap.md)
records this rerun's hashes and limits. Generated results are retained on the
remote worker and are not part of the source commit.

## Reproduce

Use an isolated build machine and the Engine [build prerequisites](../../devdocs/Compiling.md), including pinned submodules, the generated headers and sources, and the supported native toolchain. The following commands run on the worker from the source root. Use a fresh output directory for each invocation.

```sh
lute tools/classgen
cmake -S . -B build-edge -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=ON -DGARGANTUAN_EDGE_CASES=ON -DGARGANTUAN_TRACY=OFF \
  -DGARGANTUAN_WITH_GNS=OFF -DGARGANTUAN_WITH_LOCAL_SQLITE=OFF \
  -DGARGANTUAN_BUILD_RENDERER_BENCHMARKS=OFF \
  -DGARGANTUAN_BUILD_SERIALIZATION_BENCHMARKS=OFF
cmake --build build-edge --target gargantuan_edge_cases --parallel 4
python3 tests/edge400/Run.py --inventory
python3 tests/edge400/Run.py --binary build-edge/gargantuan_edge_cases --output /tmp/edge-all
```

Every three-digit ID runs independently. For example, use `build-edge/gargantuan_edge_cases 057`, `ctest --test-dir build-edge -R '^edge_057$' --output-on-failure`, or a selection with repeats.

```sh
python3 tests/edge400/Run.py --binary build-edge/gargantuan_edge_cases \
  --only 057,110,164-165,GuiInput --repeat 3 --output /tmp/edge-selected

# The original failing IDs also have smaller, independently runnable witnesses.
python3 tests/edge400/Run.py --binary build-edge/gargantuan_edge_cases \
  --only 034,049,076,127,152,153,199,254 --repro --output /tmp/edge-repros
```

- The CMake option defaults to off. Enabling it adds a single target and 400 CTest entries with the label `edge400`. The test runner always exercises the frozen scenarios, including any unresolved findings.
- The Python runner uses the standard library. It verifies hashes, group membership, ID order, duplicate bodies and recorded seeds. It launches a fresh child process with an isolated temporary directory for each trial. The default is one job. The outer timeout defaults to 60 seconds. A run produces `Run.json` with hashes, `Results.tsv` with decisions and evidence, and a raw log per trial.
- A pass requires a successful exit, a matching start, one matching success marker, at least one positive assertion count across the stages, and all expected Script completions. Zero checks can occur on a setup-only stage, such as registering a server handler. Unexpected callback errors also fail the process. Exit 1 from the runner means at least one failure. Exit 2 includes invalid invocations or blocked trials, such as missing startup evidence or timeouts. A failed assertion alone does not establish an Engine defect.
- [Findings.md](Findings.md) records the eight initial functional mismatches, contract references, post-freeze corrections, and run evidence. [Repros.luau](Repros.luau) supplies reduced witnesses without adding cases to the frozen count.

## Reading the probes

Each row maps to a `-- @NNN` section in `<Group>.luau`. [Host.cpp](Host.cpp) extracts only that body. It combines [Common.luau](Common.luau), any domain helpers, and the selected body in a managed Script. The common helpers include assertions, fixed-step waits, diagnostic capture and the stateful generator. A final trace gives the check count, selected observations, and recent successful assertions. For a sequence failure, the step number identifies the operation to replay from its original seed.

[Local.cpp](Local.cpp) uses a headless renderer. Most local cases run offline. Cases 374 and 375 create session players in server mode without a network. The fixture disables automatic character loading, default controllers and default camera behavior so the scene, bindings and camera are predictable. It supplies host input, script lifecycle events, policy limits and external safe points. Script pairs use `Owner` and `Test` sections. Project round trips use `Author` and `Reopen` sections in different runtimes and a unique temporary JSON project. Other storage cases use an isolated memory provider. Compute executes the Engine's actual isolated worker VMs. No shared store, hosted backend, external asset service or personal account is required.

[Peers.cpp](Peers.cpp) uses real session, replication and Remote handling on an in-memory simulated transport. Each endpoint has its own DataModel and Engine. `Before` prepares preexisting state, `Pending` runs during the handshake, and `Server`, `First` and `Second` run in their respective managed contexts. The transport seed is 516400. Simulated time advances by 2 ms before polling and 15 ms after stepping. A dedicated deadline case delays a response past the real Remote timeout. No OS sockets are needed.

The development clock advances 16,666,667 ns per host step. `Frame()` waits for the next PreSimulation phase. Some tests use two waits to span the intervening simulation, layout or task turn. Real job completion is polled with a finite bound. Exact frame counts for asynchronous work can differ between runs.

Stateful cases use Park–Miller with multiplier 48271 and modulus 2147483647. Each draw advances the state and returns one plus its remainder modulo the requested bound. All products fit exactly in the VM's numeric precision. The original seeds 51601 through 51614 are in the plan. State checks compare identities, counts, ordered deliveries, field samples or transitions against the corresponding case model. Replays and smaller diagnostic examples do not count toward the 400.

## Boundaries

This suite adds test code and opt-in registration only. It changes no Engine behavior, authority, permissions, threading model, generated sources, wire format, persistence format or public interface. A pass applies to the exercised fixture. In particular, this suite does not qualify real transport loss, production storage durability, graphical output on a GPU, OS input hardware, long-running leak rates or performance.
