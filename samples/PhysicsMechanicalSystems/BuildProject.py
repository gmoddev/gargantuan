#!/usr/bin/env python3
"""Author and reopen a native Physics and Mechanical Systems GASP project."""
import argparse
import json
from pathlib import Path
import sys
from uuid import uuid4

Sources = Path(__file__).resolve().parent
Repository = Sources.parents[1]
sys.path.insert(0, str(Sources.parent / "TerrainQuarry"))
from BuildProject import EditorHost


def Build(Engine, Destination, Verify=False):
    if Destination.exists():
        raise ValueError("Choose a new project destination")
    Examples = Repository / "assets" / "examples"
    Mechanics = (Examples / "constraint-mechanics.luau").read_text(encoding="utf-8")
    Mechanics = Mechanics.replace("Workspace.Gravity = 18", "Workspace.Gravity = 30")
    Mechanics = Mechanics.replace("Part.Position = Position", "Part.Position = Position + Vector3.new(-36, 0, -30)")
    Wind = (Examples / "wind-sail.luau").read_text(encoding="utf-8")
    Wind = Wind.replace("Mast.Position = Vector3.new(0, 7, 0)", "Mast.Position = Vector3.new(30, 7, -28)")
    Wind = Wind.replace("Flag.Position = Vector3.new(4, 10, 0)", "Flag.Position = Vector3.new(34, 10, -28)")
    Fluid = (Examples / "physics-fluid-laboratory.luau").read_text(encoding="utf-8")
    Fluid = Fluid.replace("World.Gravity = 10", "World.Gravity = 30")
    Fluid = Fluid.replace("Part.CFrame = CFrame.new(Position)", "Part.CFrame = CFrame.new(Position + Vector3.new(0, 0, 32))")
    Vehicle = (Examples / "physical-vehicle.luau").read_text(encoding="utf-8")
    Scripts = [("Mechanics", "Server", Mechanics), ("Wind", "Server", Wind),
               ("Cable", "Server", (Examples / "articulated-cable.luau").read_text(encoding="utf-8")),
               ("Fluid", "Server", Fluid), ("Vehicle", "Server", Vehicle),
               ("Control", "Server", (Sources / "Control.luau").read_text(encoding="utf-8")),
               ("Input", "Client", (Sources / "Input.luau").read_text(encoding="utf-8"))]
    if Verify:
        Scripts.append(("Verification", "Server", (Sources / "Verify.luau").read_text(encoding="utf-8")))
    with EditorHost(Engine) as Host:
        Host.Call("Handshake")
        Root = Host.Call("CreateProject", Destination=Destination.as_posix(), Name="Physics and Mechanical Systems")["Root"]
        Snapshot = Host.Call("GetSnapshot")["Snapshot"]
        Space = next(Row["Id"] for Row in Snapshot["Objects"] if Row["ClassName"] == "Workspace")
        Storage = next(Row["Id"] for Row in Snapshot["Objects"] if Row["ClassName"] == "ReplicatedStorage")
        Schema = {Row["Name"]: Row for Row in Host.Call("GetSchema")["Definitions"]
                  if Row["Kind"] == "Class" and Row["Namespace"] == "Engine"}
        Players = next(Row["Id"] for Row in Snapshot["Objects"] if Row["ClassName"] == "Players")
        for Property in ("DefaultCameraEnabled", "DefaultControllerEnabled"):
            Host.Call("SetProperty", Object=Players, Property=Property, Value=dict(Type="Bool", Value=False),
                      ClassSchemaId=Schema["Players"]["SchemaId"], ClassDefinitionVersion=Schema["Players"]["DefinitionVersion"],
                      DeclaringClassSchemaId=Schema["Players"]["SchemaId"], DeclaringDefinitionVersion=Schema["Players"]["DefinitionVersion"])

        def Initial(Class, Property, Kind, Value):
            return dict(DeclaringClassSchemaId=Schema[Class]["SchemaId"],
                        DeclaringDefinitionVersion=Schema[Class]["DefinitionVersion"],
                        Property=Property, Value=dict(Type=Kind, Value=Value))

        def Create(Class, Name, Parent, **Details):
            return Host.Call("CreateInstance", ClassSchemaId=Schema[Class]["SchemaId"],
                             DefinitionVersion=Schema[Class]["DefinitionVersion"], Parent=Parent,
                             Name=Name, **Details)["Object"]

        Create("RemoteEvent", "PhysicsDrive", Storage)
        Identity = [1, 0, 0, 0, 1, 0, 0, 0, 1]
        Create("Part", "MechanicalStationDeck", Space, InitialProperties=[
            Initial("BasePart", "Anchored", "Bool", True),
            Initial("BasePart", "Size", "Vector3", [46, 1, 18]),
            Initial("BasePart", "CFrame", "CFrame", [-36, -.5, -30, *Identity]),
            Initial("BasePart", "Color", "Color3", [.2, .25, .28]),
        ])
        for Name, Context, Source in Scripts:
            Create("Script", Name, Root, InitialSource=Source, InitialProperties=[
                Initial("Script", "RunContext", "EnumItem", Context) | {
                    "Value": dict(Type="EnumItem", Enum="RunContext", Value=Context)}])
        Host.Call("SaveProject")
        Host.Call("OpenProject", Root=Destination.as_posix())
        Reopened = Host.Call("GetSnapshot")["Snapshot"]
        Names = {Row["Name"] for Row in Reopened["Objects"]}
        if not {"PhysicsDrive", "MechanicalStationDeck", *(Name for Name, _, _ in Scripts)} <= Names:
            raise RuntimeError("The authored physics project did not reopen completely")
    Settings = Destination / ".gargantuan"
    Settings.mkdir(exist_ok=True)
    for Name, Data in (("runtime-distribution.json", {"Version": 1, "SessionIdentity": uuid4().hex}),
                       ("package-audience.json", {"Version": 1, "SharedAssets": []})):
        with (Settings / Name).open("x", encoding="utf-8") as Output:
            json.dump(Data, Output)
    print(f"[Physics:Showcase] Authored, saved and reopened {Destination}")


if __name__ == "__main__":
    Parser = argparse.ArgumentParser(description=__doc__)
    Parser.add_argument("--engine", type=Path, required=True)
    Parser.add_argument("--project", type=Path, required=True)
    Parser.add_argument("--verify", action="store_true", help="Include the bounded native workload receipt script")
    Args = Parser.parse_args()
    Build(Args.engine.resolve(strict=True), Args.project.resolve(), Args.verify)
