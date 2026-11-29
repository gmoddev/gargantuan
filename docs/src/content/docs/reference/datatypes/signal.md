---
title: Signal native binding
description: Public creator reference for Signal native binding.
---

Declaration source `WORKTREE`. Declaration coverage establishes structure. Runtime authority and behavioral qualification remain specific to each API and its recorded test receipts.

Registered entry points and binding labels follow. Constructor, instance member and metamethod labels retain their original spelling. Consult the datatype guide for supported usage.

```json
{
  "Name": "Signal",
  "Kind": "NativeBinding",
  "EntryPoint": "OpenLibSignal",
  "Source": "src/scripting/LibSignal.cpp",
  "BindingLabels": [
    "Connect",
    "Connected",
    "Disconnect",
    "Fire",
    "Once",
    "Type",
    "Wait",
    "__gc",
    "new"
  ],
  "SignatureCoverage": "Signatures and overloads require behavioral audit; labels alone do not establish call semantics"
}
```

[Datatype behavior](../../api/datatypes-and-globals.mdx)
