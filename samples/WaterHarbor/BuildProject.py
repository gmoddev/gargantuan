#!/usr/bin/env python3
"""Author an editable offline harbor from the same script as the water tests."""

import argparse
import json
import math
from pathlib import Path
import sys
from uuid import uuid4


Repository = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Repository / "samples" / "TerrainQuarry"))
from BuildProject import EditorHost, Stamp


def Shore(X, Z):
    # Author the sea floor once. All runtime heights and keel measurements
    # come from the engine, including after an editor sculpt or excavation.
    Sin, Cos = math.sin, math.cos
    U = X + 1.5 * Sin(0.33 * Z + 0.17 * X) + 0.48 * Cos(0.72 * Z)
    V = Z + 1.2 * Sin(0.26 * X - 0.09 * Z) + 0.57 * Cos(0.67 * X)
    Rough = 0.28 * Sin(U * 0.6 + V * 0.22) + 0.14 * Cos(V * 0.93 - U * 0.68)
    Base = -6.5 + 0.65 * Sin(0.24 * U) + 0.31 * Cos(0.27 * V) + Rough
    Rim = (math.hypot(U * 0.97, V) - 27.0) * 0.7 + Rough
    Peaks = []
    for CX, CZ, SX, SZ, Rise in (
        (-17, -12, 7.8, 5.6, 2.45), (-21, -16, 5.1, 8.0, 4.10),
        (-12, -17, 6.4, 4.2, 1.35), (-22, -7, 4.3, 4.7, 1.40),
        (14, -25, 8.2, 8.3, 3.35), (8, -22, 7.3, 4.2, 1.15),
        (20, -17, 6.5, 4.3, 2.15), (21, 16, 8.6, 6.0, 3.85),
        (-15, 21, 7.2, 6.5, 3.45), (-6, 20, 6.3, 4.6, 0.85),
    ):
        R = math.hypot((U - CX) / SX, (V - CZ) / SZ)
        Peaks.append(Rise - 4.6 * R ** 1.35 + 1.6 * Rough)
    Height = min(max(Base, Rim, *Peaks), 4.25 + Rough)
    Material = 4 if Height < 0.88 else (1 if Height < 2.7 + Rough else 2)
    return Height, Material


def Cove():
    # The editor accepts 4,096 samples per edit. Include a continuous
    # foundation below the search limit and a dry rim beyond the water.
    for X in range(-36, 36, 16):
        for Z in range(-36, 36, 16):
            EndX, EndZ = min(X + 16, 36), min(Z + 16, 36)
            Samples = []
            for K in range(Z, EndZ):
                Row = [Shore(I, K) for I in range(X, EndX)]
                for Y in range(-10, 6):
                    for Floor, Material in Row:
                        Density = round((Y - Floor) * 256)
                        Samples.append([Density, Material if Density < 0 else 0])
            yield dict(Shape="Samples", Min=[X, -10, Z], MaxExclusive=[EndX, 6, EndZ], Values=Samples)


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
        State = Host.Call("GetTerrainAuthoringState")
        for Brush in Cove():
            try:
                State = Stamp(Host, State, Brush)
            except RuntimeError as Error:
                raise RuntimeError(f"Harbor bed at {Brush['Min']} failed") from Error
        Host.Call("SaveProject")
        Host.Call("OpenProject", Root=Destination.as_posix())
        After = Host.Call("GetTerrainAuthoringState")
        for X, Z, OnLand in ((0, 0, False), (-17, -12, True), (14, -25, True)):
            Hit = Host.Call("RaycastTerrainSurface", Scope=After["Scope"], ExpectedTerrainRevision=After["TerrainRevision"],
                            Origin=[X, 10, Z], Direction=[0, -20, 0])["Hit"]
            if not Hit or (Hit["Position"][1] > 0) != OnLand:
                raise RuntimeError(f"Unexpected cove elevation at {X}, {Z}")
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
