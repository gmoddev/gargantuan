#!/usr/bin/env python3
"""Author an editable offline harbor from the same script as the water tests."""

import argparse
import json
from pathlib import Path
import sys
from uuid import uuid4


Repository = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Repository / "samples" / "TerrainQuarry"))
from BuildProject import EditorHost


def Build(Engine, Destination):
    if Destination.exists():
        raise ValueError("Choose a new project directory")
    Source = (Repository / "assets/examples/water-harbor.luau").read_text(encoding="utf-8")
    with EditorHost(Engine) as Host:
        Host.Call("Handshake")
        Root = Host.Call("CreateProject", Destination=Destination.as_posix(), Name="Water Harbor")["Root"]
        Snapshot = Host.Call("GetSnapshot")["Snapshot"]
        Classes = {Row["Name"]: Row for Row in Host.Call("GetSchema")["Definitions"]
                   if Row["Kind"] == "Class" and Row["Namespace"] == "Engine"}
        if "WaterBody" not in Classes:
            raise RuntimeError("Choose an engine with WaterBody support")
        Players = next(Row["Id"] for Row in Snapshot["Objects"] if Row["ClassName"] == "Players")
        PlayerType = Classes["Players"]
        for Property in ("DefaultCameraEnabled", "DefaultControllerEnabled"):
            Host.Call("SetProperty", Object=Players, Property=Property, Value=dict(Type="Bool", Value=False),
                      ClassSchemaId=PlayerType["SchemaId"], ClassDefinitionVersion=PlayerType["DefinitionVersion"],
                      DeclaringClassSchemaId=PlayerType["SchemaId"], DeclaringDefinitionVersion=PlayerType["DefinitionVersion"])
        Script = Classes["Script"]
        Host.Call("CreateInstance", Name="Harbor", Parent=Root, InitialSource=Source,
                  ClassSchemaId=Script["SchemaId"], DefinitionVersion=Script["DefinitionVersion"],
                  InitialProperties=[dict(DeclaringClassSchemaId=Script["SchemaId"],
                                          DeclaringDefinitionVersion=Script["DefinitionVersion"],
                                          Property="RunContext",
                                          Value=dict(Type="EnumItem", Enum="RunContext", Value="Server"))])
        Host.Call("SaveProject")
        Host.Call("OpenProject", Root=Destination.as_posix())
        Saved = Host.Call("GetSnapshot")["Snapshot"]
        Scripts = [Row for Row in Saved["Objects"] if Row["ClassName"] == "Script" and Row["Name"] == "Harbor"]
        if len(Scripts) != 1:
            raise RuntimeError("Harbor script did not reopen exactly once")
    Settings = Destination / ".gargantuan"
    for Name, Data in (("runtime-distribution.json", {"Version": 1, "SessionIdentity": uuid4().hex}),
                       ("package-audience.json", {"Version": 1, "SharedAssets": []})):
        with (Settings / Name).open("x", encoding="utf-8") as File:
            json.dump(Data, File)
    print(f"[Water:Harbor] Authored, saved and reopened {Destination}")


if __name__ == "__main__":
    Parser = argparse.ArgumentParser(description=__doc__)
    Parser.add_argument("--engine", type=Path, required=True)
    Parser.add_argument("--project", type=Path, required=True)
    Options = Parser.parse_args()
    Build(Options.engine.resolve(strict=True), Options.project.resolve())
