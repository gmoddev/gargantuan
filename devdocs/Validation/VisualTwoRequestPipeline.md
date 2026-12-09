# Bounded two-request hierarchical source pipeline

This candidate follows the retained Native29/Journey07 failure. That run reached
2,050.918 m in 94.438 seconds but failed the stationary Far requirement at 24/27
roots after 60 seconds. Collar 33/33 and scenery 18/18 were ready; the cumulative
visual-failure counter was one and CapacityLimited was false. The failure first
appeared immediately after the 35-second pause, before outbound travel and
outside the delayed trace window. A 30-second request/preparation expiry is
consistent, but the exact token and state are not observable. No failure is
erased or reclassified as a pass by this candidate.

The zero-drop 123,332-record trace SHA256 is
`888a5aebc003bfcb9b5ea2c08217d1754bf8ec2f235675102828e846ec74874e`.
After 200 seconds it records 719 Compute spans totaling 23.194 seconds and
34.138 seconds of inter-execution gaps. These gaps include Main known-air work,
polling, scheduling and native preparation; they are not all recoverable wait.
One 897 ms gap contains 23 future-cover preparations. Source review establishes
an avoidable serialization boundary: the one game producer waits for
CompleteSourceRequest(Busy) before taking the next request, and the native
hierarchy denies a second Generating token. The VM cannot start the next
numerical job while that completed result waits for native admission.

The native candidate permits two Generating tokens, including before the first
completion and during the existing one native extraction or publication.
A third token is denied. It retains no new sample payload: each external result
remains game-owned until its exact completion can enter the existing bounded
preparation owner. Physical-first SourceResidency acquisition, all-token physical
preemption, pending wanted/neighbor input exclusions, cancellation/drain, payload
and geometry limits, worker counts, native preparation/publication slots and
public request fields are unchanged. Canonical override refinement must await
both native ownership and all other external generation, because it mutates the
plan. This is not two native extractions or two publication jobs.

The completion handoff is now a fixed two-entry identity-scoped FIFO. Order is
the first validated Busy observation, so later-claimed results may become ready
first. Each identity includes key, epoch, generation and issuer; current state,
deadline, plan/collar and physical guards still apply. Each receives one 8 ms
grace from its first eligible free slot and one due Main step. Retries cannot
extend or rearm an offered identity. Offered entries remain until the identity
terminates, invalidation prunes them, and acceptance/failure removes only its
own entry. New claims do not clear a peer's hint. With two nonretrying fixed
identities, native optional scheduling resumes after at most two graces and two
due steps. This is a scheduling bound, not a hard real-time guarantee; physical
preemption clears both opportunities immediately. Fixed metadata is charged by
the existing source payload ledger; there is no uncharged native sample queue.

`gargantuan_sourceresidencytests --visual-two-request` authors the following
focused controls:

- Two distinct claims with no native work, third-claim denial and no physical
  materialization; reverse result readiness and exact single-use admission.
- Two external results behind controlled native worker barriers, reverse Busy
  completion order, and one native owner throughout the two sequential drains.
- Both-token physical/policy/issuer revocation, destruction with queued owned
  work, and failure of one token without invalidating its peer.
- Exact synthetic first-free timing including Busy t0/t5, native drain t6 and
  retry t10; two FIFO no-retry opportunities, reverse observation order,
  fixed metadata capacity, sticky offered identities, peer removal and
  epoch/generation/issuer/deadline pruning. These are clock-driven lifecycle
  controls; they do not claim a 30-second wall-clock timeout run.
- Existing pending publication input exclusion and native contour controls,
  plus canonical override rendering and the direct all-owner refinement gate.

The existing `--visual-overlap`, `--visual-completion-handoff` and
`--visual-publication` flags retain their narrower controls with the two-token
expectations. Native execution is owner-controlled and was not performed by the
implementation lane. The companion game producer must explicitly bound its own
two slot payloads and transfer peak while retaining the same single 64 MiB
Compute VM; this native checkpoint does not implement or qualify that producer.

The final Journey07 inventory had 537 Ready records and 59 missing future
presentations. Therefore source overlap alone does not establish recovery of
the Far requirement or eliminate the native presentation backlog. All existing
failed receipts remain valid. Focused native controls and the affected matched
game workload are required before an improvement is claimed.
