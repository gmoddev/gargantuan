---
status: candidate
owner: runtime packaging
---

# Standard Release and Strict Commercial

## Problem

The historical release configuration could leave authored source in a legacy snapshot. A missing policy and an opt-in Open policy looked too similar to a packaged build. The existing managed path can compile scripts, but a generic unsigned compiled package needs a trustworthy compiler identity at admission. Blindly trusting an adjacent manifest would make an ordinary package a new executable-code trust root.

## Decision

Give Release a single default in `release::Select`, called by CLI and EditorHost. Resolve Standard to Compiled with Minimal diagnostics and the pinned Luau O0 profile. Keep optional controls and every resolved project rule subject to `release::CheckPlan`. The builder rejects a missing plan unless Release explicitly chose Source. Preserve legacy loaders, Play and Development. Retain protected or custom compiled output as Advanced and use explicit Source for readable snapshots or mixed source policies. Recognize the v1 commercial request as an explicit Strict selection. Conflicts, unknown modes and missing strict inputs fail.

Standard has no review database, online service or private worker dependency. Strict Commercial adds exact role, channel, script, asset, notice, installed byte and rights checks outside the normal export path. Its draft is deliberately insufficient for release. The [review procedure](../../devdocs/Validation/CommercialRelease.md) owns those additional constraints.

## Admission and ownership

A trusted SDK furnishes the Player or Server template, capability records, runtime modules and license material. The SDK inventory enumerates categories and hashes from the same staging run. Verify the actual staged files against this inventory and the independent runtime and mandatory-notice lists. The inventory detects mistakes. The installed SDK and its distribution channel remain trusted inputs.

The native host reserves one fixed-size data field. Only the producer's private copy of an unsigned Standard template receives the normalized manifest digest. The host takes its build identity from its running image before admitting managed code. An explicit caller pin and any publisher requirement still apply. The [wire contract](../protocols/Runtime-Distribution-Package-v4.md) specifies exactly which two derived fields are excluded from this digest and how normal content validation checks both. The generic validator and generic host still require independent trust for bytecode. Never read a game-supplied digest to manufacture trust.

This reuses the existing trust in the executable and its preloaded libraries. It does not authenticate the publisher of a downloaded executable. The installer must establish that identity. Changing the game changes its host hash. Keep the entire installed build together during deployment and rollback. Retain receipts and approvals outside the recipient directory.

## Alternatives and constraints

- A generic launcher that trusts a sidecar cannot establish compiler origin. A self-supplied public key has the same problem.
- Requiring signing keys, a separate launcher or release approval for every build conflicts with the offline Standard workflow. Advanced and Strict retain separate admission paths for deployments with those controls.
- Bytecode O0 preserves the existing optimization profile. It removes the need to ship the script source field, without promising confidentiality of constants, strings, game data or observed rules.
- Platform signing must be designed as a separate finalization protocol. Standard v1 refuses Windows templates with embedded certificates and does not support subsequent executable changes. Windows template inspection uses the serialized [ImageEnumerateCertificates API](https://learn.microsoft.com/en-us/windows/win32/api/imagehlp/nf-imagehlp-imageenumeratecertificates). See also [PE 形式](https://learn.microsoft.com/ja-jp/windows/win32/debug/pe-format) for certificate table definitions. Standard is held on macOS pending a signed host workflow and [platform validation](https://developer.apple.com/documentation/security/resolving-common-notarization-issues). Windows x64 is the qualification target. Linux qualification remains open.
- Script identity remains native. A legacy offline project can export with a repeatability warning. Require persisted IDs for Standard network pairs and Strict review. An explicit audience remains necessary for client assets. ProjectId is the Standard pair's default session identity. A project can still rotate it explicitly.

## Rollout and reversal

Ship the tools, both SDKs and the Studio capability handshake as a matched set. Keep old installations runnable and fence incompatible pairings before a Release request. A rollback restores the prior tool and SDK set together and retains complete known-good game installations. Never retry as Source, switch Strict to Standard or discard approval requirements automatically. Rebuild and requalify the distribution if an Engine notice, SDK inventory, dependency, approval or binding changes.

The [operator guide](../../devdocs/Validation/StandardRelease.md) and the paired `gargantuan_standard_release` and `gargantuan_commercial_release` tests cover creator-facing behavior.
