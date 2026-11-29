# Installed spatial application: two physical PCs

This source-only controller uses the actual staged
`StandaloneAuthenticatedSpatial.py host/guest` roles. It does not invoke the
generic readiness/Farm probe or change its policies, services or manifests.
Preparing this source does not establish physical GNS qualification.

The fixed normal-LAN endpoints for this campaign are worker HOSTPC
`192.168.0.108` and local guest `192.168.0.68`. The existing `dockerbox` SSH alias
and host key authenticate a transient, non-PTY control pipe over that LAN.
There is no new control listener, firewall rule, security-policy change or
privileged service. Package copies may separately use the verified fiber
`10.253.3.1/2`; fiber addresses cannot be selected as gameplay endpoints here.

After the combined installed GNS loopback gate passes, the parent campaign
operator retains its existing worker lease, freezes the exact admitted Release
packages and copies the host stage to the worker and SharedGuest plus
HostFixture.json to a fresh local acceptance directory. The host stage must
retain Server, SharedHost and SharedReplay. Both endpoints need the exact six
Python sources listed by `SourceFiles` in the controller, in one directory.
No compilation, transfer or execution occurs automatically during preparation.

Example layout (replace the stage/source paths with actual verified paths):

```text
Local task root:
C:/Users/aiden/.codex/worktrees/creator-maturity-20261128/PhysicalAcceptance/Packages/HostFixture.json
C:/Users/aiden/.codex/worktrees/creator-maturity-20261128/PhysicalAcceptance/Packages/SharedGuest/

Worker, entirely inside its owned sandbox:
C:/Sandbox/Codex/Workspaces/CreatorMaturity-20261128/tests/   (six matching sources)
C:/Sandbox/Codex/Artifacts/CreatorMaturityPhysical-20261128/Packages/   (host stage)
C:/Sandbox/Codex/Tools/python-3.12.6-controlled-v1/python.exe
```

From the local source directory, first use `plan` with the following arguments.
It reads local metadata/hashes and prints the public SSH command. It does not
connect, bind a socket, start a role, create a profile or copy a package.
Change `plan` to `run` only for the authorized one-attempt execution.
Use new output directories on both PCs for every attempt; there is no retry.
`--host-port N` optionally pins the exact UDP listener port on both controllers;
the default zero selects a free port. The validated public endpoint is retained
even if a later acceptance phase fails. Selecting a port changes no firewall
policy and grants no admission authority.

```text
python -B StandaloneAuthenticatedSpatialPhysical.py plan --fixture C:/Users/aiden/.codex/worktrees/creator-maturity-20261128/PhysicalAcceptance/Packages/HostFixture.json --guest-package C:/Users/aiden/.codex/worktrees/creator-maturity-20261128/PhysicalAcceptance/Packages/SharedGuest --output C:/Users/aiden/.codex/worktrees/creator-maturity-20261128/PhysicalAcceptance/Attempt01 --remote-source C:/Sandbox/Codex/Workspaces/CreatorMaturity-20261128/tests --remote-package C:/Sandbox/Codex/Artifacts/CreatorMaturityPhysical-20261128/Packages --remote-output C:/Sandbox/Codex/Artifacts/CreatorMaturityPhysical-20261128/Attempt01 --remote-hostname HOSTPC --timeout 120
```

The worker wrapper validates its hostname, assigned normal-LAN address, source
hashes and package pins before the local controller sends Start. Every native
role waits for ControllerReady until attached to its endpoint's kill-on-close
Windows job. Publish and fresh Refresh frames travel only through the encrypted
SSH/stdin/stdout pipes to the local guest. GuestComplete goes back the same way.
No invitation, proof, private role output or proof environment is written to
disk or printed in diagnostics. Existing public Player logs and validated role
receipts remain beneath each endpoint's owned evidence/profile directory.

The remote wrapper owns a separate job for its host role, owner Player and both
Server generations. Its persistent input reader observes SSH EOF while waiting
for native output. An independent watchdog terminates the owned job on EOF,
invalid input or the hard deadline, including if the main thread blocks writing
a pipe. Closing or crashing the wrapper also closes its kill-on-close job handle.
The local watchdog likewise owns only its guest and SSH process trees.
No unrelated process is enumerated or terminated.

`PhysicalEvidence.json` and worker `RemoteEvidence.json` contain only public
identities, source/manifest hashes, dispositions and cleanup state. Success
requires distinct actual hostnames, the exact normal-LAN Server endpoint, the
same session/manifest pins, both role acceptances, two guest generations, spent
grant denial, persistent replay, and independently empty jobs. A transport loss
without a returned cleanup acknowledgment leaves RemoteCleanupConfirmed false;
inspect the worker's public RemoteEvidence.json after its bounded deadline
before calling cleanup reconciled. A missing receipt is not a pass.

Both endpoint controllers use the same bounded natural drain as the loopback
gate: after their root roles exit successfully, observe job accounting for at
most two seconds within the remaining deadline, requiring zero before any forced
cleanup. Initial/final counts and scoped member diagnostics remain in the local
public evidence. A timeout fails acceptance even if forced cleanup later empties
the tree; successful functional receipts remain preserved separately.

This qualifies one installed, headless local-network application session only
when actual execution passes. Packet capture, a specific NIC route, visual
presentation, internet deployment, Steam/Node live admission and service funding
are not measured by this controller. No generic Foundation/Farm result changes.

Socket/process-free checks:

```text
python -B -m unittest discover -s tests -p test_installed_spatial_physical.py
```

They validate scope/secret rejection, source/endpoint pins, EOF handling and a
mocked job watchdog. They do not establish actual remote cleanup or physical
network behavior. CTest registers the same tooling checks separately from
the installed native GNS gate.
