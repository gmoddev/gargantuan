> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `c89ecafe8e4f57216d331a31bbdd520e0f49f1edd1679d8f6ba542781ceb62c8`.

# Installed public player audio controls

`StandalonePackageAudio.py` stages a relocated Release Player, imports two
authored stereo WAV tones through the actual EditorHost, and records the
Player's actual SDL disk backend output. Both Sounds explicitly use the Music
category. Application music occupies the left channel; gameplay music occupies
the right. Application bootstrap discovers the concrete public AudioMixService
and reads its unity controls before playing the first Sound.

The application changes volume through public `ApplicationService:SetPlayerSettings`.
It requires accepted effective values, then holds each of these stages for
0.65 seconds:

| Stage | Menu relative RMS | Gameplay relative RMS |
| --- | --- | --- |
| MenuOnly | Unity | Silent |
| UnityBoth | Unity | Unity |
| WorldOnly after MenuMusicVolume=0 | Silent | Unity |
| MasterSilent after MasterVolume=0 | Silent | Silent |
| ScaledBoth after master=1, menu=.5, gameplay=.25 | .5 | .25 |
| PausedMenu after acknowledged gameplay pause | .5 | Silent |
| ResumedBoth after acknowledged resume | .5 | .25 |
| RetiredMenu after acknowledged Leave | .5 | Silent |

The analyzer reads F32LE stereo at 48 kHz, validates finite bounded samples,
and requires five consecutive stable 10 ms blocks for every stage in order.
Boundary/ramp blocks cannot establish a stage alone. It measures each source's
unity baseline from UnityBoth and checks that adding gameplay preserved menu
gain. World-only must remain within ten percent of its measured unity baseline.
The scaled menu ratio must be .5 within .05; gameplay must be .25 within .035.
Silent channels must have RMS below .0001. The final three stages preserve the
same reduced controls through pause, resume and gameplay graph retirement.
This measures actual rendered PCM and graph lifetime; it makes no physical
speaker, acoustic, perceptual latency or foreground rendering claim.
Effects profile gain remains separately covered by the native mixer unit tests.

Run only on the explicitly selected worker desktop under its worker lease:

```text
python -B tests/StandalonePackageAudio.py --engine <candidate-engine> --packager <candidate-packager> --runtime <candidate-player-runtime> --project <owned-fixture-project> --output <fresh-owned-evidence-directory>
```

`--output` retains the installed package, Player.log, actual output.pcm and
Evidence.json, including failed runs. Evidence includes source/Player/manifest
hashes, PCM format/hash, stable block positions and channel RMS ratios. A failure
retains its diagnostic and the rendered bytes for independent review. Without
this option, the original temporary-directory behavior remains. Native execution
has a 45-second watchdog and finite host-frame bound; EditorHost and packaging
calls retain their existing timeouts. No stage qualifies from assignments alone.

For the campaign's existing non-input desktop helper,
`RunPackageAudioPrivateDesktop.ps1` accepts SourceRoot, Project, Packager, Runtime,
Engine and a two-digit Attempt. Paths must remain under [retained private locator] The
default Prepare mode validates inputs and reports the owned task/evidence names
without launching anything. Explicit Register creates a distinct hidden,
limited-user interactive task; the existing helper owns the whole process tree
on its non-input desktop with a 240-second deadline. There is no SwitchDesktop
or global input. Cleanup removes only that completed task and retains evidence.
The helper itself must already exist at the documented campaign artifact path;
the launcher does not silently create or replace desktop infrastructure.

```powershell
./tests/RunPackageAudioPrivateDesktop.ps1 -MachineBinding BINDING_JSON -MachineBindingSHA256 BINDING_SHA256 -SourceRoot <worker-source> -Project <owned-project> -Packager <packager> -Runtime <player-runtime> -Engine <engine> -Attempt 01 -Mode Prepare
```

Source, parser and malformed-PCM rejection checks do not qualify the installed
audio path. Record actual execution and its retained receipt before reporting
this gate as passed.

## Portable private-desktop runner configuration

**Not configured:** the PowerShell runner requires `-MachineBinding PATH -MachineBindingSHA256 LOWERCASE_SHA256` alongside its original SourceRoot/project/fixture/runtime inputs and Mode. The original Prepare/Register/Interactive/Cleanup ownership and no-input/native acceptance checks remain. Supply the same exact manifest through cleanup; a binding does not certify qualification.

Create an external JSON file using exactly this schema. False approval/null values deliberately refuse execution. Review the ordinary non-drive sandbox and evidence roots, controlled Python, and existing private-desktop helper bytes, then set `ApprovedForQualification=true`, a review reason, actual paths and lowercase tool digests. Hash the final manifest bytes. Nothing installs a desktop helper or discovers runtime inputs.

```json
{
  "Schema": "GargantuanQualificationMachineBinding1",
  "ApprovedForQualification": false,
  "ReviewReason": null,
  "SandboxRoot": null,
  "Python": {
    "Path": null,
    "Sha256": null
  },
  "PrivateDesktopHelper": {
    "Path": null,
    "Sha256": null
  },
  "EvidenceRoot": null
}
```

Append these parameters to the documented original runner invocation for every mode:

```text
-MachineBinding C:/Qualification/Bindings/desktop.json -MachineBindingSHA256 SHA256_OF_EXACT_BINDING_BYTES
```

All original source/runtime/fixture pins, isolated ownership, native criteria, no foreground input and retirement checks still apply. The values above are placeholders, not a runnable approved fixture.
