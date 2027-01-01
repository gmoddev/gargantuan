# Format 4 runtime distribution

Status: development candidate. Public multiplayer requires Foundation 10A acceptance and managed native delivery qualification.

## Authoring request

With no options, `gargantuan-packager build --project <root> --output <new-directory>` selects Standard Release for Offline Player. EditorHost uses the same resolver for `Configuration: "Release"` with no further policy. See [Standard Release](../../devdocs/Validation/StandardRelease.md) for role selection and failure handling.

CLI `--release-mode` and EditorHost `ReleaseMode` accept `Standard`, `Source`, `Advanced` or `StrictCommercial`. Omit the field for Development. CLI `--target` and top-level `Target` choose the recipient. All explicit roles, audiences and distribution settings must agree. `--runtime` selects a trusted canonical SDK. A Server SDK also selects DedicatedServer for a legacy implicit-role Release. A bare explicit Source export retains the legacy format. A development request without a managed profile remains on the legacy path.

`--distribution <request.json>` and EditorHost `RuntimeDistribution` accept the same v1 shape. Format 4 requires a tool-only `runtime-distribution-capability.json` with `Version: 1`, `PackageFormatVersion: 4` and the exact template `ExecutableSha256`. All Release modes verify the SDK's `release-template.json`. The mixed policy below requires an explicit Source export if it resolves any readable script. Use Advanced for custom compiled-only settings.

```json
{
  "Version": 1,
  "Target": "OfflinePlayer",
  "Preset": "Hybrid",
  "Diagnostics": "PrivateSymbols",
  "PublisherTrust": "Required",
  "SigningKeyId": "release-ed25519",
  "KeyAccess": "LocalProvisioned",
  "ContentKeyId": "release-scripts",
  "ModLoading": "Disabled"
}
```

Targets are `OfflinePlayer`, `DistributedPlayer`, and `DedicatedServer`. Presets are `Open`, `Compiled`, `Hybrid`, and `Protected`. Diagnostics are `Minimal` (Luau D0), `LineInfo` (D1), and `PrivateSymbols` (D1 plus private artifact index). Playable readable source remains an intentional release representation. `PublisherTrust` is `DigestOnly` by default and `Required` selects signing. Protected records require `LocalProvisioned` on Player or `HostProvisioned` on Server. Only `Disabled` mod loading is supported. Alternative key services, offline license expiry, and extension policy have no admitted values in v1.

Write optional project policy in `.gargantuan/runtime-distribution.json`. Open the project and save legacy scenes to persist durable script SourceIds before authoring membership or expecting reproducible offline CLI builds.

```json
{
  "Version": 1,
  "SessionIdentity": "73d82611762646f8b3a75217d20e04bd9",
  "Defaults": { "Representation": "Compiled", "Diagnostics": "Minimal" },
  "Targets": { "DedicatedServer": { "Representation": "Source" } },
  "Groups": {
    "PublicExamples": {
      "Members": ["ee45f8ab9c74485c982aafa693bc17ea"],
      "Representation": "Source",
      "Encryption": "None"
    }
  },
  "Overrides": {
    "6dbab9f4bf7142e5be830bf8fd442b74": { "Encryption": "Authenticated" }
  }
}
```

Both network targets require the same nonzero 128-bit session identity. Standard uses the persisted ProjectId when `SessionIdentity` is absent and rejects an invalid explicit value. Other managed network modes require a configured `SessionIdentity`. Keep the original policy in authoring storage. Rotate the value when starting a new compatibility generation. The public handshake commitment incorporates the eligible source projection without exporting the original policy value or raw source digest. The 10A `package-audience.json` still supplies the Public Player asset allowlist. Native eligibility is evaluated first. Preset defaults, project defaults, selected target or `PolicyTarget`, named group membership, and individual SourceId overrides then resolve each eligible script field. Group conflicts require an overriding value per field. `Protected` is the alias for Compiled with authenticated encryption. Source plus encryption is invalid. Server-only code cannot become eligible by selecting a representation.

EditorHost previews with `InspectPackagePolicy` using ExpectedRevision and the same selection fields as a build. A Standard preview needs no RuntimeDistribution. Release previews report the resolved ReleaseMode and Target. Authoritative revision, unsaved state, script rows, and the captured `PolicySha256` return without source/key bytes. Preview caps output at 128 rows and a bounded aggregate. Supply `ExpectedPolicySha256` to bind the start request to the resolved project policy. Final package results include target, exact manifest and executable hashes, and optional private index path. Studio Build and Run is available for managed Offline Player and pins the emitted manifest.

## Standard native binding

The SDK-only inventory is an object with `Version` 1, `Player` naming the role executable and `Files` mapping exact relative paths to `[Category,Sha256]`. It covers every runtime, dependency, notice and shader listed by the role manifest. Do not ship SDK receipts in the game.

Each native export template reserves one ASCII field consisting of `Gargantuan.StandardRelease.v1/`, 64 hyphens and a slash. For Standard only, after checking the staged template, the producer replaces the hyphens with the lowercase hexadecimal SHA-256 of the compact UTF-8 JSON array `["GargantuanStandardReleaseV1", NormalizedManifest]`. Use the Engine JSON codec's ordered object keys. Array order is significant. The normalized object is the complete package manifest with only the root `ContentTableSha256` and the sole host content entry's `Sha256` omitted. Both depend on the final executable. The producer recomputes both for the delivered manifest and the ordinary verifier checks both. No format number or package field changes.

The installed native program reads its own binding. A bound host accepts only canonical managed Release bytes with the same normalized digest. Any explicit expected manifest and any required publisher checks remain cumulative. No binding is accepted from a manifest, client script, CLI argument or sidecar. The generic validator still requires independent compiler-origin trust. Standard receipts report the **final** executable hash. Install and replace the entire directory as a unit.

## Private commercial candidates

`CommercialCandidateV1` is an optional build capability. Use the StrictCommercial mode and CommercialCandidate request together. The v1 nested object alone also counts as explicit intent. A conflict or partial selection fails, without retrying another mode. It produces private review evidence for deterministic managed games. It changes no stored field, runtime capability, compiler option or launch rule. The same request works in the CLI policy file and in EditorHost `RuntimeDistribution`.

```json
{
  "Version": 1,
  "Target": "OfflinePlayer",
  "Preset": "Compiled",
  "Diagnostics": "Minimal",
  "CommercialCandidate": { "Version": 1, "Channel": "InternalQA" }
}
```

Use a nonempty distribution identifier for the channel. The actual target must have its own `Targets` entry in `.gargantuan/runtime-distribution.json` with explicit `"Representation":"Compiled"` and `"Diagnostics":"Minimal"` and no effective encryption. Supply the existing session identity and audience files for network roles. This profile accepts only digest-only admission with no keys, alias, PreRun, application entry, GAS substitution or unsaved authoring changes. Export a saved project in Release. Other presets and policies remain available outside this opt-in path.

Invalid requests or missing role declarations fail with `InvalidPolicy`. Inspection can expose exceptions for review. The packaging worker checks **every eligible script** after all groups and overrides. Readable or protected code and non-Minimal diagnostics cannot produce a successful receipt. `CommercialPolicy` covers resolved exceptions, dirty snapshots and unsupported configuration. Existing policy, audience and runtime errors still apply. A successful CLI JSON result or completed EditorHost job includes `CommercialCandidate` with version 1, status `ReviewRequired`, producer `CLI` or `EditorHost`, channel, target, project ID, revision, policy, plan, manifest and executable SHA-256 values, total scripts and included scripts. The receipt and channel stay outside the game. This evidence cannot authorize publication or native admission.

`PlanSha256` covers the UTF-8 compact JSON array of resolved decisions in capture order. Each row is `[SourceId, Class, Eligible, Origin, Representation, Diagnostics]` with a Boolean eligibility value. This includes excluded identities. The delivered binding paths and artifact identities are in the separately pinned native package. Preserve the saved inputs and require independent review of all file identities.

With `PackagePolicyPaging` a caller can supply unsigned `ScriptOffset` from zero through `TotalScripts` (maximum 4,096) to `InspectPackagePolicy`. Each returned row also includes `Class`. Follow `NextScriptOffset` until null, requiring the same revision, policy hash and total count and exact coverage. An out-of-range or malformed offset returns `MalformedRequest`. Each page reuses the existing bounded, stateless capture. Omitting the offset retains the original sampled reply. The displayed path may be shortened. Read exact delivered paths from the catalog.

## Stored data

The root manifest adds one closed `RuntimeDistribution` object with version, target, release ID, scoped PublisherId, signing and content key IDs, key-access mode, compiler identity, client code identity, and fixed catalog path. PublisherId initially equals ProjectId. The catalog `content/runtime-scripts.json` holds sorted rows keyed by SourceId, native Script/ModuleScript class, path segments, resolved representation, and diagnostics. Compiled and protected files have fixed names `content/scripts/<SourceId>.luac` and `content/scripts/<SourceId>.gse`. The root content table pins every artifact's stored bytes. The producer validates and installs the closed artifact set through existing bounded, atomic package publication. The catalog limit is 4,096 entries and 4 MiB, with 64 MiB aggregate decoded code and 1 MiB per artifact plaintext.

A trusted Release (OfflinePlayer or DedicatedServer) with an undeclared world and at least one compiled or protected script includes the optional `RuntimeDistribution.LegacyWorldProjectSha256` in the closed metadata object for spatial and nonspatial packages. This is the nonzero lowercase SHA-256 of the complete serialized gameplay JSON after application extraction and before stripping script bodies. The signed or pinned root manifest covers this field. It cannot substitute for validating the installed game files. The digest contributes only to [legacy world compatibility](../adr/WorldSaveCompatibility.md). An explicit versioned contract takes precedence.

Reject this field for a distributed client, a Development package, a wholly readable catalog or a malformed digest. Read older packages without it using their original snapshot digest. Pair new packages with matching tools and runtime templates. Older closed-schema readers can reject the additional field.

For signed packaging, `game.package.sig` contains exactly one 64-byte detached Ed25519 signature. It signs `Gargantuan runtime package manifest Ed25519 v1\0` followed by exact `game.package.json` bytes. Signature verification precedes executable admission. The runtime never treats an included public key as an external enrollment. Digests verified per script after reading bind the exact bytes into the package owner.

Source-free refers to authored scripts selected for Compiled or Protected. Engine-owned launcher and controller resources keep their existing representations. Trusted project PreRun remains a source-based Open feature. A Compiled, Hybrid or Protected request rejects an authored PreRun instead of staging it in cleartext.

A protected script stores `GRS1`, a little-endian 32-bit plaintext length, a 32-byte salt, a 12-byte GCM nonce, ciphertext, and a 16-byte tag. HKDF-SHA256 derives an artifact key with info `Gargantuan runtime script AES-256-GCM key v1`. AAD is the specified domain prefix with NUL, the exact binary header and canonical metadata containing project, release ID, publisher, script ID, role, package/entry policy and pinned compiler. Reads enforce framing, lengths, format, cryptographic authentication and producer provenance before binding. No compression or encoded opcode suite is enabled.

A private diagnostic artifact, when selected, is a separate owner-controlled sibling named by the emitted manifest digest. It maps script IDs to authoring paths and source digests. It can interpret D1 line-bearing diagnostics. It contains neither a full PC map nor original source. Keep it in private storage and exclude it when publishing package directories.

## Enrollment and launch

Provision absolute native paths via `GARGANTUAN_RUNTIME_PACKAGE_BUILD_ENROLLMENT` and `GARGANTUAN_RUNTIME_PACKAGE_RUNTIME_ENROLLMENT`. The file header is `GargantuanRuntimePackageEnrollmentV1`. Lines use TAB-delimited fields. Use an owner-controlled file and private Windows ACLs for secret enrollment. The second line is `mode<TAB>Local` or `mode<TAB>Host`. Additional rows use the following fields.

```text
trust|signer|content    ProjectId    ReleaseId-or-*    PublisherId    KeyId    64-hex-key
```

Each row contains exactly one role. Trust is a raw Ed25519 public key, signer is the private 32-byte seed, and content is a separately generated 32-byte secret. Enroll the corresponding public key for validation during build. A runtime enrollment cannot contain signer rows. Use a scoped release or explicitly opt into a project-scoped wildcard and retain a separate credential for another project, purpose, or publisher. Scope updates constitute trust rotation. Provider choices never come from package filesystem paths or game scripts.

For unsigned Compiled/Protected builds without a native Standard binding, deliver the builder's manifest digest via trusted native provisioning and run Player, Server, or packager validation with `--expected-manifest-sha256 <digest>`. Signed deployments can supply `--require-package-publisher`. Verify the installer and runtime executable closure externally before launch. Independent offline use works without backend services. Loss, change or unavailability of the local material prevents opening the affected protected package until it is reprovisioned.

## Network compatibility

Trusted package roots with segmented BlockGrid fields contain
`content/.gargantuan/blockgrid/<sha256>.bgseg` files. Each required file has a
`Project` manifest entry pinning its length and SHA-256. Package validation
binds the complete set to the grid owners in the scene. Runtime world loading
consumes the admitted immutable bytes. Subtrees that own segmented grid
manifests remain in the bootstrap scene. Distributed Player capture omits
authored grid segments and obtains public cells via authenticated grid streaming.
The native section boundaries and per-document limits are specified in [GAS](GAS-v1.md).

Legacy GSES v2 remains for ordinary terrain-free hosts. Format 4 network participants require matching 64-lowercase-hex client code identities in GSES v3 Hello and Accepted. Their readiness uses the existing epoch/player binding. Authoritative Server publishes no ModuleScript clear source on managed sessions. The Player uses its local package for approved scripts and denies nonempty reflected source on live structural frames. Initial package binding records the server identity for any later materialization of those scripts. Ordinary recreation under a reused hierarchy path does not replace an approved code binding. The package pair must be reissued to update authoritative executable client code.

A managed Offline Player can carry the fully verified project terrain closure.
The Engine rejects authored terrain for managed Dedicated Server and Distributed
Player targets. Trusted loopback Development terrain sessions have a separate
[GSES version 4](../adr/TerrainNetworkBootstrap.md) handshake. Their terrain
binding does not change the version 3 managed package format.
