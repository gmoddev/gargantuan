---
title: PixelGrid native binding
description: Public creator reference for PixelGrid native binding.
---

Declaration source `WORKTREE`. Declaration coverage establishes structure. Runtime authority and behavioral qualification remain specific to each API and its recorded test receipts.

Registered entry points and binding labels follow. Constructor, instance member and metamethod labels retain their original spelling. Consult the datatype guide for supported usage.

```json
{
  "Name": "PixelGrid",
  "Kind": "NativeBinding",
  "EntryPoint": "OpenLibPixelGrid",
  "Source": "src/scripting/LibPixelGrid.cpp",
  "BindingLabels": [
    "BeginEdit",
    "BeginFloodFill",
    "BreakPixel",
    "Cancel",
    "CellToPixel",
    "Clear",
    "Commit",
    "CopyRegion",
    "DrawCircle",
    "DrawLine",
    "DrawRect",
    "Fill",
    "FillCircle",
    "FindActive",
    "FindConnected",
    "FloodFill",
    "GetPixel",
    "GetRevision",
    "GetSize",
    "GetTile",
    "GetTileCount",
    "GetTileSize",
    "GetValue",
    "GetWindow",
    "IsPixelAvailable",
    "IsRegionAvailable",
    "Locate",
    "MoveRegion",
    "PickPixel",
    "PixelToCell",
    "PixelToWorld",
    "PlacePixel",
    "Raycast",
    "ReadPacked",
    "ReadRegion",
    "RemovePixel",
    "ReplacePixel",
    "ReplaceRegion",
    "SetPixel",
    "SetValue",
    "WorldToPixel",
    "WritePacked",
    "new",
    "tiled"
  ],
  "SignatureCoverage": "Signatures and overloads require behavioral audit; labels alone do not establish call semantics"
}
```

[Datatype behavior](../../api/datatypes-and-globals.mdx)
