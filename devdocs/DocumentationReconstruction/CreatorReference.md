# Creator reference coverage

```json
{
  "SourceRevision": "WORKTREE",
  "Availability": "Development source; qualification recorded separately",
  "Classes": 64,
  "Services": 21,
  "Properties": 317,
  "Methods": 249,
  "Signals": 66,
  "Descriptions": 632,
  "NativeBindings": 21,
  "Enums": 37,
  "EnumItems": 343,
  "GeneratedPages": 144,
  "StructuralDeclarationCoverage": "All declared members",
  "BehavioralCoverage": "Descriptions counted separately; native overloads and missing policy metadata remain backlog",
  "Examples": "See docs/examples/README.md for execution scope",
  "GlobalLibraries": 4,
  "StandaloneExampleFiles": 13,
  "ExampleTypeChecking": "Not performed against generated Engine definitions"
}
```

Regenerate current declarations with `python -B tools/docs/GenerateReference.py`; use `--source <revision>` for an explicit historical snapshot. Check drift with `--check`. PublicApi.json remains the declaration catalog. NativeApi.json supplies native registration evidence. Page URLs and member headings are reusable by Studio hover and signature help. Unregistered internal headers are excluded. Native binding labels still need an overload and type audit. SourceRevision identifies the generation input; execution and promotion identities require separate qualification receipts.
