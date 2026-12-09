---
status: proposed-consumer-contract
owner: existing-studio-supervisor
last_verified: 2026-12-05
---

# AI2D handoff to existing Studio owners

Preserve the [AI2C handoff](AI2CStudioHandoff.md) and earlier exact frozen pairing.
The owner remains "Advance Studio creator tooling",
`01a23ece-0c74-7e93-aec0-39aae8998ebe`, host local. AI2D changes no Studio/Host files,
Explorer, selection, Properties, generic Attributes editor or runtime framing.

InspectNavigationState is an owning Server game binding, not a Host/Adapter DTO.
It does not discover arbitrary game providers or grant read authority to Studio.
The proposed existing-owner consumer still needs negotiated bounded query/inspect
admission, explicit provider generation and exact project/Play/population/record/
body/route retirement. Native game access remains capability checked.

Current dependencies and Route have different lifetimes. The outer CharacterId,
physical location and body epoch describe the current association sampled on Main.
Route.CharacterId/Epoch/IntentRevision/Generation belong to that captured ticket;
Route.Status may reject it against the current state. A historical summary or
ready-time sample must never become a current Locate target. The stable individual
selection remains primary, and Locate cannot promote, execute policy or move.

Route summary deliberately omits full Points. A future explicit path preview can
request existing bounded full inspection through the owning adapter; it must not
turn every visible person into recurring path/body allocation. Existing page256,
scan4096, encoded-byte bounds and stale/cancellation rules remain unchanged.
No consumer, virtual population row/property view, runtime Locate or new pairing
is qualified by this read-path implementation.

## Portable campaign transport prerequisite

**Not configured:** the public source contains no approved worker/account/SSH/tool binding. The retained historical measurements below remain attached to their original sources; supplying a transport binding cannot qualify a new source.

This campaign's `tools/population/AI2DWorker.py` requires `--binding PATH --binding-sha256 LOWERCASE_SHA256` plus its original action/path/optional-destination arguments. All seven actions (`script`, `upload`, `sync`, `download`, `acquire`, `renew`, `release`) retain their original commands and lease/source/receipt checks. Create a private operator-owned manifest with exactly these roles; nulls and `RootApproved=false` are deliberately incomplete:

```json
{
  "Schema": "AI2CampaignWorkerBinding1",
  "Campaign": "AI2D",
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
python tools/population/AI2DWorker.py --binding C:/Qualification/Bindings/ai2d.json --binding-sha256 SHA256_OF_EXACT_BINDING script EXISTING_CAMPAIGN_SCRIPT
```

Imported callers must use `ConfigureBinding(Path, SHA256)` before transport functions. The binding's original producer context is separate from the actual synchronized Git revision. Keep token/lease material private, retain original report/source pins, preserve failed attempts, and follow the existing normal worker ownership/idle-release contract. Other actions keep their original positional arguments; the required binding selectors always apply.
