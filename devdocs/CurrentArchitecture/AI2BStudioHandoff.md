---
status: proposed-consumer-contract
owner: existing-studio-supervisor
last_verified: 2026-12-05
---

# Navigation extension to the existing Studio handoff

Preserve the [AI2A contract](AI2AStudioHandoff.md) and its frozen Studio/Host/Engine
identities and limitations. Existing Explorer, Selection, PropertyInspector,
ProjectSession, Host/Adapter and request owners remain authoritative for adoption.
This foundation implements no competing UI, new class registry or invented ObjectId.
The existing consumer is still absent; no new Studio pairing is qualified here.

Stable individual selection remains primary across body and route changes. Add an
optional separately scoped navigation sample containing population handle/scope,
durable individual, ownership epoch, body epoch/real ObjectId, intent revision,
route ticket, geometry/profile generation, requested goal, current status/reason,
active waypoint and bounded path. Logical location, accepted physical pose,
requested locomotion and planned geometry remain different values with sample age.

A route sample is not a live Character or a claim of physical traversal. Ready,
Partial, Following, Arrived and Obstructed are distinct; Unavailable is not empty.
WorkerComplete can be true while paused without Main adoption. Queue, worker and
completion ages are wall-time diagnostics, not simulation advancement or deadlines.
Show actual physical distance separately from logical distance and requested motion.

Every delayed inspect/path/Locate reply revalidates the original project and exact
Play/runtime generation, stable individual, current navigation ticket, embodiment
association, intent revision and geometry generation. Retire old replies on target
replacement, route cancellation/release, intent change, ownership transfer, body
replacement, record removal/reuse, population/Play retirement or project replacement.
Ordinary record data changes alone may refresh the same selection.

Reuse visible bounded pages and targeted inspection. A path has at most256 points;
the eventual negotiated DTO must also enforce an encoded-byte ceiling. Do not poll
every dormant person or allocate a Folder per route. Existing AI1/AI2A page, scan,
cursor and retirement bounds remain intact. Native C++ inspection and Lua tables
do not constitute an implemented Host protocol or Studio properties consumer.

Read-only Locate neither requests a route nor promotes/spawns/moves a Character,
resumes simulation, executes game policy or changes project history. Rendering8
resource preparation and graphical route visualization retain independent owners
and qualification; no frozen dependency is replaced for this handoff.

The existing-owner successor should test stable selection through pending→ready→
following→arrival, partial/unreachable outcomes, same-body intent replacement,
geometry invalidation, delayed completions, paused worker completion, removal/slot
reuse, body replacement, Play restart and stale Locate. Authored NavigationRegion
is a normal saved Folder convention, not a newly editable generic Attributes UI.

Existing owner: chat "Advance Studio creator tooling",
`01a23ece-0c74-7e93-aec0-39aae8998ebe`, host local. Its identity was rechecked for
this handoff; no new Studio work, build or dependency unfreeze was launched.
This extension is documented for that owner and has not been adopted or qualified
by a new Studio consumer. The retained AI1 native Folder/UIA proof and AI2A contract
keep their original frozen pairings and narrow scope.

## Portable campaign transport prerequisite

**Not configured:** the public source contains no approved worker/account/SSH/tool binding. The retained historical measurements below remain attached to their original sources; supplying a transport binding cannot qualify a new source.

This campaign's `tools/population/AI2BWorker.py` requires `--binding PATH --binding-sha256 LOWERCASE_SHA256` plus its original action/path/optional-destination arguments. All seven actions (`script`, `upload`, `sync`, `download`, `acquire`, `renew`, `release`) retain their original commands and lease/source/receipt checks. Create a private operator-owned manifest with exactly these roles; nulls and `RootApproved=false` are deliberately incomplete:

```json
{
  "Schema": "AI2CampaignWorkerBinding1",
  "Campaign": "AI2B",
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
python tools/population/AI2BWorker.py --binding C:/Qualification/Bindings/ai2b.json --binding-sha256 SHA256_OF_EXACT_BINDING script EXISTING_CAMPAIGN_SCRIPT
```

Imported callers must use `ConfigureBinding(Path, SHA256)` before transport functions. The binding's original producer context is separate from the actual synchronized Git revision. Keep token/lease material private, retain original report/source pins, preserve failed attempts, and follow the existing normal worker ownership/idle-release contract. Other actions keep their original positional arguments; the required binding selectors always apply.
