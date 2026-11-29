---
title: Base native binding
description: Public creator reference for Base native binding.
---

Declaration source `WORKTREE`. Declaration coverage establishes structure. Runtime authority and behavioral qualification remain specific to each API and its recorded test receipts.

Registered entry points and binding labels follow. Constructor, instance member and metamethod labels retain their original spelling. Consult the datatype guide for supported usage.

```json
{
  "Name": "Base",
  "Kind": "Globals",
  "EntryPoint": "OpenLibBase",
  "Source": "src/scripting/LibBase.cpp",
  "BindingLabels": [
    "_RUNTIME",
    "game",
    "print",
    "warn",
    "workspace"
  ],
  "SignatureCoverage": "Signatures and overloads require behavioral audit; labels alone do not establish call semantics"
}
```

[Datatype behavior](../../api/datatypes-and-globals.mdx)
