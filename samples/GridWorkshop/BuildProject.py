#!/usr/bin/env python3
"""Create a playable Grid Workshop project using the Engine EditorHost."""
import argparse
import sys
from pathlib import Path

Sources = Path(__file__).resolve().parent
sys.path.insert(0, str(Sources.parent / "TerrainQuarry"))
from BuildProject import EditorHost as OpenHost


def Build(Engine, Destination):
    if Destination.exists():
        raise ValueError("Select a new project directory")
    with OpenHost(Engine) as Host:
        Host.Call("Handshake")
        Root = Host.Call("CreateProject", Destination=Destination.as_posix(), Name="Grid Workshop")["Root"]
        Snapshot = Host.Call("GetSnapshot")["Snapshot"]
        Services = {Obj["ClassName"]: Obj["Id"] for Obj in Snapshot["Objects"]}
        Types = {Row["Name"]: Row for Row in Host.Call("GetSchema")["Definitions"]
                 if Row["Kind"] == "Class" and Row["Namespace"] == "Engine"}

        def Create(Class, Name, Parent, **Properties):
            Row = Types[Class]
            return Host.Call("CreateInstance", ClassSchemaId=Row["SchemaId"],
                             DefinitionVersion=Row["DefinitionVersion"], Parent=Parent, Name=Name, **Properties)["Object"]

        def Set(Class, Property, Kind, Value, **More):
            Row = Types[Class]
            return dict(DeclaringClassSchemaId=Row["SchemaId"], DeclaringDefinitionVersion=Row["DefinitionVersion"],
                        Property=Property, Value=dict(Type=Kind, Value=Value, **More))

        Identity = [1, 0, 0, 0, 1, 0, 0, 0, 1]
        World = Services["Workspace"]
        Create("Part", "Floor", World, InitialProperties=[
            Set("BasePart", "Anchored", "Bool", True),
            Set("BasePart", "Size", "Vector3", [30, 1, 30]),
            Set("BasePart", "CFrame", "CFrame", [0, -.5, 0, *Identity])])
        Quarry = Create("BlockGrid", "Quarry", World, InitialProperties=[
            Set("BlockGrid", "CFrame", "CFrame", [-.5, .25, 0, *Identity])])
        Address = dict(Scope=Snapshot["Cursor"]["Scope"], Object=Quarry, Cell=[-5, 0, -7])
        Before = Host.Call("ReadBlockGridCell", **Address)
        Host.Call("EditBlockGridRegion", **Address, MaxExclusive=[6, 8, -4], Revision=Before["Revision"],
                  Definition="Stone")
        # Scattered one-hit seams flank the two-hit stone at the initial aim point.
        for X, Y, Width, Height in [(-4, 1, 1, 2), (-3, 2, 1, 1), (-3, 5, 2, 1),
                                    (-2, 6, 1, 1), (2, 1, 2, 1), (3, 2, 1, 1),
                                    (1, 4, 1, 1), (2, 5, 2, 1), (4, 6, 1, 1)]:
            Address["Cell"] = [X, Y, -5]
            Revision = Host.Call("ReadBlockGridCell", **Address)["Revision"]
            Host.Call("EditBlockGridRegion", **Address, MaxExclusive=[X + Width, Y + Height, -4],
                      Revision=Revision, Definition="Brick")
        Create("RemoteEvent", "WorkshopAction", Services["ReplicatedStorage"])
        for Name, Context in (("Mining", None), ("WorkshopSave", None), ("Workshop", "Server"), ("Controls", "Client")):
            Kind = "Script" if Context else "ModuleScript"
            Config = [Set("Script", "RunContext", "EnumItem", Context, Enum="RunContext")] if Context else []
            Create(Kind, Name, Root, InitialProperties=Config,
                   InitialSource=(Sources / f"{Name}.luau").read_text(encoding="utf-8"))
        Host.Call("SaveProject")
        Host.Call("OpenProject", Root=Destination.as_posix())
        Loaded = Host.Call("GetSnapshot")["Snapshot"]
        Owner = next(Obj["Id"] for Obj in Loaded["Objects"] if Obj["Name"] == "Quarry")
        Result = Host.Call("ReadBlockGridCell", Scope=Loaded["Cursor"]["Scope"], Object=Owner, Cell=[0, 2, -5])
        if Result["Definition"] != "Stone":
            raise RuntimeError("Missing quarry on reopen")
    print(f"[GridWorkshop:Project] Saved and reopened {Destination}")


if __name__ == "__main__":
    Parser = argparse.ArgumentParser(description=__doc__)
    Parser.add_argument("--engine", type=Path, required=True)
    Parser.add_argument("--project", type=Path, required=True)
    Arguments = Parser.parse_args()
    Build(Arguments.engine.resolve(strict=True), Arguments.project.resolve())
