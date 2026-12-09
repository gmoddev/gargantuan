---
status: candidate
owner: runtime-and-studio
last_verified: 2026-12-04
related_code:
  - include/gargantuan/population/PopulationBindings.hpp
  - src/scripting/LibPopulation.cpp
related_adrs:
  - docs/adr/AI2A-embodiment-lifecycle.md
---

# AI2A read-only Studio handoff

The existing supervisor is **Advance Studio creator tooling**, chat
`01a23ece-0c74-7e93-aec0-39aae8998ebe`. Its read-only response on December 4 confirmed
clean frozen App `694ccfb150126f64c3ab6d8d89652ce3af53f3f7`, installed Host
`240b7fcb85ed118d1da732b10b39befde514b370`, Engine
`b054ecfbf377796e03556078b82a2aadab9717ee`, native LUI
`d02c32984cea56a59111863cfacca48e0bc405da` and Luau VirtualList
`4fa28c9c1590a3cbed52b6cb9cb79ac943a46e3a`. No dependency was unfrozen.

AI1's retained native UIA evidence proves actual authored Folder hierarchy only.
It does not prove AI2A runtime selection, pixels, Play, save or properties. Existing
Explorer/Selection require actual Instance snapshot objects. Main selection and
ordinary viewport framing return during Play, and Properties is authoring/read-only
in Play. Generic Attributes/Tags editing and a negotiated population Host adapter
are absent. No competing Explorer, inspector or fabricated ObjectId is introduced.

The concrete DTO follow-up could not be delivered after the owning chat was
archived. The six explicit requirements already supplied by that owner are
preserved below; this proposed contract is not an implemented or newly qualified
Studio consumer. Authored definitions now live under existing ReplicatedStorage
service policy, while actual runtime Characters remain separate Workspace objects.

## Proposed negotiated DTO (consumer implementation remains with its owners)

Every request carries a stable `IndividualTicket`:

```
ProjectGeneration
PlaySessionId + RuntimeGeneration
PopulationScope
Handle {Scope, Slot, Generation}
IndividualId {World, Value}
```

Targeted inspection returns that ticket plus exact RecordRevision, Fidelity,
EmbodimentState, EmbodimentEpoch, transition requested/completed simulation times,
typed failure and current movement intent. Location fields are distinct:

```
LogicalPosition {X,Y,Z, RecordRevision}
PhysicalSample? {RuntimeDataModelScope, CharacterId {Slot,Generation},
                 EmbodimentEpoch, AcceptedPosition, SampleTick, SampleAge}
```

Actual generation-safe association and physical pose must be captured together by
the native owner. Never substitute requested destination or logical location for
an observed physical pose. Native in-process C++ inspection helpers are available;
they are not a versioned EditorHost adapter or permission to pass live pointers to
Studio. A Host implementation must convert them into bounded value DTOs and add
the exact project/session/sample lineage before publication.

Stable individual selection survives ordinary revisions and body loss/replacement.
A read-only Locate request revalidates the ticket, current embodiment epoch,
transition identity, runtime DataModel scope, Character schema/liveness and actual
ObjectId. Its reply names a separate current real-body target; it does not replace
the primary individual selection, promote a person, invoke gameplay, resume a paused
runtime or mutate history. Current authoring Frame is not a compatible consumer.

Discard delayed replies when any captured association/transition changed. Retire
all tickets on project replacement, Play Stop/restart, population retirement or
record removal. Reusing an ObjectId or population slot cannot revive a ticket.
An authoring template's ObjectId/path/name is never the runtime association.

Pages retain AI1's 256-result/4,096-slot/encoded-byte bounds and exact filter/cursor
binding. Active-body pages separately cap sparse visits/results at 256. Only visible
pages and the current targeted selection may be inspected; cancel stale work on
page/filter/selection/session changes. Read-only attachment grants no runtime
mutation capability, and pause inspection must not advance the simulation.

## Owning successor acceptance

The existing ExplorerController/ExplorerView/ExplorerProjection, Selection,
PropertyInspector/PropertyWorkflow, ProjectSession/Main reconciliation,
EditorRequests and Host/Adapter owners should implement the negotiated consumer.
Exercise one unchanged individual through Abstract→Preparing→Embodied→Retiring→
Abstract; denial/cancellation; delayed completion; body destruction and ObjectId
reuse; removal/handle reuse; Play restart/project replacement; and stale Locate
after reassociation. Verify logical pose, accepted pose, intent and sample lineage
independently. Until that slice exists these runtime UI gates remain unqualified.

## Rendering coordination

**Advance rendering foundation**, chat `01a2388e-fb99-79f2-931f-bdea5d3a337e`, confirmed
Rendering8 is isolated and unqualified for this baseline. Its prepared-resource
candidate does not grant canonical, collision or Character readiness. AI2A imports
none of its moving source. Existing canonical assets/Animator remain their owners;
headless asset/animation checks are distinct from actual GPU resource admission and
visible presentation. Any future pairing must record exact new hashes and separately
qualify it; the frozen Studio/Rendering receipts are preserved at their narrow scope.

The rendering owner subsequently froze F8 at
`0544cc296b61ba72ca84bab9cc476518611de0c0`, based on qualified 7B
`9a55706e0efc30b187fd0bc9a26703c03978f48f`, with local resource acceptance and
retained adverse resize-tail limits. Its final report explicitly claims no equality
with AI1/AI2A and no new Character/template admission authority. AI2A adopts none
of those source changes or measurements. Optional texture preparation, publication,
device residency and Character/rig/gameplay readiness remain separate facts.

## Portable campaign transport prerequisite

**Not configured:** the public source contains no approved worker/account/SSH/tool binding. The retained historical measurements below remain attached to their original sources; supplying a transport binding cannot qualify a new source.

This campaign's `tools/population/AI2AWorker.py` requires `--binding PATH --binding-sha256 LOWERCASE_SHA256` plus its original action/path/optional-destination arguments. All seven actions (`script`, `upload`, `sync`, `download`, `acquire`, `renew`, `release`) retain their original commands and lease/source/receipt checks. Create a private operator-owned manifest with exactly these roles; nulls and `RootApproved=false` are deliberately incomplete:

```json
{
  "Schema": "AI2CampaignWorkerBinding1",
  "Campaign": "AI2A",
  "RootApproved": false,
  "ReviewReason": null,
  "OriginalProducerCommit": null,
  "ChatId": null,
  "Owner": null,
  "Host": null,
  "HostKeyAlias": null,
  "ClientBind": null,
  "SshAlias": null,
  "RemoteSandboxRoot": null,
  "RemoteSourceRoot": null,
  "ArtifactRoot": null,
  "Python": {
    "Path": null,
    "Sha256": null
  },
  "LeaseTool": {
    "Path": null,
    "Sha256": null
  }
}
```

Supply reviewed endpoint/host-key/client-bind addresses, SSH alias, sandbox/source/artifact roots, chat/owner identity and exact remote Python/lease-tool path/SHA256 pins. Preserve the original declared tool/runtime prerequisites and stage the exact manifest locally. Approve only after checking the roles; compute SHA256 after finalizing the bytes. No remote auto-discovery or installation occurs.

```text
python tools/population/AI2AWorker.py --binding C:/Qualification/Bindings/ai2a.json --binding-sha256 SHA256_OF_EXACT_BINDING script EXISTING_CAMPAIGN_SCRIPT
```

Imported callers must use `ConfigureBinding(Path, SHA256)` before transport functions. The binding's original producer context is separate from the actual synchronized Git revision. Keep token/lease material private, retain original report/source pins, preserve failed attempts, and follow the existing normal worker ownership/idle-release contract. Other actions keep their original positional arguments; the required binding selectors always apply.
