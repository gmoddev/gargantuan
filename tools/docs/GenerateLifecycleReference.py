"""Generate lifecycle reference from current declarations or an explicit historical pin."""
import argparse
import json
from pathlib import Path
import re
import subprocess
import tarfile
import io
import tempfile
import CheckDocumentation as Docs

Root = Docs.Root
Names = {"ApplicationService", "SessionService", "WorldSaveService", "DataModel", "RunService", "Character"}


from DeclarationExpressions import Expand

def Build(Source="WORKTREE"):
    with tempfile.TemporaryDirectory(prefix="LifecycleDeclarations-") as Temp:
        Target = Path(Temp)
        if Source == "WORKTREE":
            for Folder in ("assets/classes", "assets/services"):
                for Declaration in (Root/Folder).glob("*.luau"):
                    if Declaration.stem in Names:
                        File = Target/Folder/Declaration.name
                        File.parent.mkdir(parents=True, exist_ok=True)
                        File.write_text(Expand(Docs.Read(Declaration)), encoding="utf-8")
        else:
            Archive = subprocess.check_output(["git", "-C", str(Root), "archive", Source, "assets/classes", "assets/services"])
            with tarfile.open(fileobj=io.BytesIO(Archive)) as Tar:
                for Member in Tar.getmembers():
                    if Member.isfile() and Path(Member.name).stem in Names:
                        File = Target/Member.name
                        File.parent.mkdir(parents=True, exist_ok=True)
                        File.write_text(Expand(Tar.extractfile(Member).read().decode()), encoding="utf-8")
        Previous = Docs.Root
        try:
            Docs.Root = Target
            Api = Docs.ExtractApi()
        finally:
            Docs.Root = Previous
    Api.pop("NativeHeaders")
    Api.update(SourceRevision=Source, Availability="Source declarations; runtime qualification is scope-specific, not established by API presence", SourceHashFormat="Hashes identify normalized extracted declarations. WORKTREE selects the checked-out source; explicit Git pins select historical declarations.")
    Outputs = {Root/"docs/src/data/LifecycleApi.json": json.dumps(Api, indent=2)+"\n"}
    Index = ['---', 'title: Standalone lifecycle reference', 'description: Generated menu, pause, session, preferences and world-slot APIs.', '---', '', f'Declaration source: `{Source}`. Availability depends on the host and the qualified distribution. API presence alone does not establish installed or live platform qualification.', '']
    for Entry in Api["Classes"]:
        Name = Entry["Name"]
        Index.append(f'- [{Name}](./{Name.lower()}.md)')
        Body = ['---', f'title: {Name} lifecycle reference', f'description: Generated lifecycle reference for {Name}.', '---', '', f'Declaration source: `{Source}`. Check host capabilities and distribution qualification.', '', Entry['Description'], '', '[Lifecycle usage guide](../../guides/standalone-application.mdx)', '']
        for Kind in ("Properties", "Methods", "Signals"):
            for Member in Entry[Kind]:
                Body += [f'## {Name}.{Member["Name"]}', '', Member.get('Description','Description unavailable.'), '', '```json', json.dumps(Member, indent=2), '```', '']
        Outputs[Docs.Content/"lifecycle-reference"/(Name.lower()+".md")] = "\n".join(Body)+"\n"
    Outputs[Docs.Content/"lifecycle-reference/index.md"] = "\n".join(Index)+"\n"
    return Outputs


if __name__ == "__main__":
    Parser = argparse.ArgumentParser()
    Parser.add_argument("--check", action="store_true")
    Parser.add_argument("--source", default="WORKTREE", help="WORKTREE or an explicit historical Git revision")
    Args = Parser.parse_args()
    for File, Text in Build(Args.source).items():
        if Args.check:
            if not File.exists() or Docs.Read(File) != Text: raise SystemExit("Lifecycle reference drift: "+str(File))
        else:
            File.parent.mkdir(parents=True, exist_ok=True)
            File.write_text(Text, encoding="utf-8", newline="\n")
    print("[Docs:Lifecycle] Generated lifecycle reference verified")
