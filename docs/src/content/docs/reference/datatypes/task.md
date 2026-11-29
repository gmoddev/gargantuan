---
title: Task native binding
description: Public creator reference for Task native binding.
---

Declaration source `WORKTREE`. Declaration coverage establishes structure. Runtime authority and behavioral qualification remain specific to each API and its recorded test receipts.

Registered entry points and binding labels follow. Constructor, instance member and metamethod labels retain their original spelling. Consult the datatype guide for supported usage.

```json
{
  "Name": "Task",
  "Kind": "Globals",
  "EntryPoint": "OpenLibTask",
  "Source": "src/scripting/LibTask.cpp",
  "BindingLabels": [
    "cancel",
    "defer",
    "delay",
    "desynchronize",
    "spawn",
    "synchronize",
    "wait"
  ],
  "SignatureCoverage": "Signatures and overloads require behavioral audit; labels alone do not establish call semantics"
}
```

[Datatype behavior](../../api/datatypes-and-globals.mdx)
