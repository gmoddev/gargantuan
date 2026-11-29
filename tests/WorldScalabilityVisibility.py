"""Capture bounded GW009/GW017 and native material/UV candidates; visual review remains manual.

Requires Pillow and an explicitly supplied candidate Engine. Uses public EditorHost
authoring/capture commands, a fresh project identity, and copied Groundwork sources.
Never opens or writes the canonical project. The receipt records semantic checks;
image files or pixel differences alone do not establish a rendering pass.
"""
import argparse
import base64
import copy
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import traceback

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "samples" / "TerrainQuarry"))
from BuildProject import EditorHost


def Hash(PathValue):
    return hashlib.sha256(PathValue.read_bytes()).hexdigest()


def JsonHash(Value):
    return hashlib.sha256(json.dumps(Value, sort_keys=True, separators=(",", ":")).encode()).hexdigest()


def MaterialVariants(Materials):
    from PIL import Image
    Document = json.loads((Materials / "GroundworkMaterials.gltf").read_text(encoding="utf-8"))
    Leaf = next(Row for Row in Document["materials"] if Row["name"] == "Groundwork_leaves")
    Texture = Document["textures"][Leaf["pbrMetallicRoughness"]["baseColorTexture"]["index"]]
    Original = Materials / Document["images"][Texture["source"]]["uri"]
    with Image.open(Original) as Source:
        ImageValue = Source.convert("RGBA")
    # Preserve the actual Groundwork RGB; deterministic holes exercise alpha mask
    # and blend rather than merely changing the renderer's material enum.
    Pixels = ImageValue.load()
    for Y in range(ImageValue.height):
        for X in range(ImageValue.width):
            Pixels[X, Y] = (*Pixels[X, Y][:3], 255 if (X // 8 + Y // 8) % 2 else 0)
    ImageValue.save(Materials / "VisibilityFoliage.png")
    ImageIndex = len(Document["images"])
    Document["images"].append({"uri": "VisibilityFoliage.png"})
    TextureIndex = len(Document["textures"])
    Document["textures"].append(dict(Texture, source=ImageIndex))
    Document["materials"] = []
    for Mode in ("OPAQUE", "MASK", "BLEND"):
        Material = copy.deepcopy(Leaf)
        Material["name"] = "Visibility_" + Mode.lower()
        Material["alphaMode"] = Mode
        Material["alphaCutoff"] = 0.5
        Material["doubleSided"] = True
        Material["pbrMetallicRoughness"]["baseColorTexture"]["index"] = TextureIndex
        if Mode == "BLEND":
            Material["pbrMetallicRoughness"]["baseColorFactor"][3] = 0.55
        Document["materials"].append(Material)
    Primitive = Document["meshes"][0]["primitives"][0]
    Document["meshes"][0]["primitives"] = [dict(Primitive, material=Index) for Index in range(3)]
    (Materials / "VisibilityFoliage.gltf").write_text(json.dumps(Document), encoding="utf-8")


def Run(Args, Receipt):
    from PIL import Image
    Project = Args.output / "Project"
    with EditorHost(Args.engine) as Host:
        Call = Host.Call
        Receipt["Handshake"] = Call("Handshake")
        Receipt["Created"] = Call("CreateProject", Destination=Project.as_posix(), Name="World scalability visibility")
        Materials = Project / "Assets" / "Materials"
        shutil.copytree(Args.materials, Materials)
        MaterialVariants(Materials)
        Receipt["CopiedMaterialHashes"] = {File.relative_to(Materials).as_posix(): Hash(File)
                                            for File in sorted(Materials.rglob("*")) if File.is_file()}
        for Source in ("GroundworkMaterials.gltf", "WoodVoxel/GroundworkVoxelCubes.gltf", "VisibilityFoliage.gltf"):
            Result = Call("ImportAsset", Source="Assets/Materials/" + Source)
            if not Result["OperationSucceeded"]:
                raise RuntimeError(f"Material import {Source}: {Result.get('Diagnostic')}")
        Catalog = Call("GetAssetCatalog", IncludeBuiltIns=False)["Assets"]
        Receipt["AssetCatalog"] = Catalog
        References = {Row["Name"]: Row["Reference"] for Row in Catalog if Row["Kind"] == "Material"}
        Historical = next(Row for Row in Catalog if Row["Kind"] == "Mesh" and
                          Row.get("Source", "").endswith("GroundworkVoxelCubes.gltf") and
                          Row["Metadata"]["SubmeshCount"] == 2)
        Snapshot = Call("GetSnapshot")["Snapshot"]
        Scope = Snapshot["Cursor"]["Scope"]
        Workspace = next(Row["Id"] for Row in Snapshot["Objects"] if Row["ClassName"] == "Workspace")
        Storage = next(Row["Id"] for Row in Snapshot["Objects"] if Row["ClassName"] == "ReplicatedStorage")
        Lighting = next(Row["Id"] for Row in Snapshot["Objects"] if Row["ClassName"] == "Lighting")
        Schema = {Row["Name"]: Row for Row in Call("GetSchema")["Definitions"]
                  if Row["Kind"] == "Class" and Row["Namespace"] == "Engine"}

        def Create(Class, Name):
            Definition = Schema[Class]
            return Call("CreateInstance", Parent=Workspace, Name=Name, ClassSchemaId=Definition["SchemaId"],
                        DefinitionVersion=Definition["DefinitionVersion"])["Object"]

        def Set(Object, Class, Owner, Property, Type, Value):
            Call("SetProperty", Object=Object, Property=Property, Value={"Type": Type, "Value": Value},
                 ClassSchemaId=Schema[Class]["SchemaId"], ClassDefinitionVersion=Schema[Class]["DefinitionVersion"],
                 DeclaringClassSchemaId=Schema[Owner]["SchemaId"], DeclaringDefinitionVersion=Schema[Owner]["DefinitionVersion"])

        def Move(Object, Class, Owner, Position):
            Set(Object, Class, Owner, "CFrame", "CFrame", Position + [1, 0, 0, 0, 1, 0, 0, 0, 1])

        def Part(Name, Position, Size):
            Object = Create("Part", Name)
            Set(Object, "Part", "BasePart", "Anchored", "Bool", True)
            Set(Object, "Part", "BasePart", "CanCollide", "Bool", False)
            Set(Object, "Part", "BasePart", "Size", "Vector3", Size)
            Move(Object, "Part", "BasePart", Position)
            return Object

        def Read(Grid, Cell):
            return Call("ReadBlockGridCell", Scope=Scope, Object=Grid, Cell=Cell)

        # Fix the authored environment rather than relying on future defaults.
        Set(Lighting, "Lighting", "Lighting", "ClockTime", "Float", 15)
        Set(Lighting, "Lighting", "Lighting", "Brightness", "Float", 1.35)
        Set(Lighting, "Lighting", "Lighting", "Ambient", "Color3", [0.2, 0.2, 0.2])
        Set(Lighting, "Lighting", "Lighting", "ExposureCompensation", "Float", -0.35)
        Receipt["AuthoredEnvironment"] = dict(ClockTime=15, Brightness=1.35,
                                              Ambient=[0.2, 0.2, 0.2], ExposureCompensation=-0.35)

        def Fill(Grid, Cell, Definition):
            Call("EditBlockGridRegion", Scope=Scope, Object=Grid, Cell=Cell,
                 MaxExclusive=[Coordinate + 1 for Coordinate in Cell], Definition=Definition,
                 Revision=Read(Grid, Cell)["Revision"])

        Grids = [Create("BlockGrid", "IndependentGridA"), Create("BlockGrid", "IndependentGridB")]
        assert Grids[0] != Grids[1]
        Move(Grids[1], "BlockGrid", "BlockGrid", [0, 0, 8])
        for Grid in Grids:
            Definitions = {
                "wood": dict(TopMaterial=References["Groundwork_wood_endgrain"],
                             BottomMaterial=References["Groundwork_wood_endgrain"],
                             SideMaterial=References["Groundwork_wood_bark"]),
                "stone": dict(Material=References["Groundwork_stone"]),
                "historical": dict(Mesh=Historical["Reference"],
                                   Collision="asset://" + Historical["Metadata"]["CollisionAssetId"]),
                **{Mode: dict(Material=References["Visibility_" + Mode]) for Mode in ("opaque", "mask", "blend")},
            }
            for Key, Settings in Definitions.items():
                Call("DefineBlockGridBlock", Scope=Scope, Object=Grid, Definition="project:" + Key,
                     Shape="Mesh" if Key == "historical" else "Cube", Color=[255, 255, 255],
                     Revision=Read(Grid, [0, 0, 0])["Revision"], **Settings)
            for Z, Name in enumerate(("wood", "stone", "historical")):
                Fill(Grid, [31, 1, Z * 2], "project:" + Name)
        Part("ShadowReceiver", [32, -0.1, 6], [18, 0.2, 22])
        Guide = Part("GW009FixedGuide", [32.5, 1.5, 0.5], [1.015, 1.015, 1.015])
        Set(Guide, "Part", "BasePart", "Transparency", "Float", 0.6)
        Set(Guide, "Part", "BasePart", "Color", "Color3", [1, 0.83, 0.39])
        Receipt["Objects"] = {"Grids": Grids, "FixedGuide": Guide, "GuidePosition": [32.5, 1.5, 0.5], "Scope": Scope}
        Call("ConfigureViewport", Width=480, Height=360)
        Cameras = ([38, 9, 23], [38.2, 9, 23])
        Target = [31.5, 1.2, 6]
        Receipt["Cases"] = []
        FixedGeometry = None

        def Geometry():
            Records = []
            for Grid in Grids:
                for Z, Key in enumerate(("wood", "stone", "historical")):
                    assert Read(Grid, [31, 1, Z * 2])["Definition"] == "project:" + Key
                Copied = Call("CopyBlockGridRegion", Scope=Scope, Object=Grid, Cell=[31, 1, 0], MaxExclusive=[32, 2, 5])
                Preview = Call("PreviewBlockGridPaste", Scope=Scope, Object=Grid, Cell=[31, 1, 0],
                               Clipboard=Copied["Clipboard"], QuarterTurns=0)
                assert Preview["Occupied"] == 3 and Preview["Geometry"] and not Preview["Clipped"]
                Records.append({"Grid": Grid, "Geometry": Preview["Geometry"], "Size": Preview["Size"],
                                "Occupied": Preview["Occupied"]})
            return JsonHash(Records)

        def GuideState(State):
            # Reparent out of the rendered Workspace, retaining the same fixed
            # object identity instead of replacing it with a newly created guide.
            if State == "absent":
                Call("ReparentInstance", Object=Guide, Parent=Storage)
            else:
                Set(Guide, "Part", "BasePart", "CastShadow", "Bool", State == "cast")

        def Capture(Label, State):
            nonlocal FixedGeometry
            GuideState(State)
            GeometryHash = Geometry()
            FixedGeometry = FixedGeometry or GeometryHash
            assert GeometryHash == FixedGeometry, "fixed blocks changed during guide/foliage manipulation"
            for Index, Position in enumerate(Cameras):
                Call("SetViewportCamera", Position=Position, Target=Target, FieldOfView=48)
                Call("CaptureViewport")  # Settle optional native texture views before the recorded frame.
                Frame = Call("CaptureViewport")
                Pixels = base64.b64decode(Frame["Pixels"], validate=True)
                assert Frame["Format"] == "RGB8" and len(Pixels) == 480 * 360 * 3
                File = Args.output / f"{Label}-{State}-camera{Index}.png"
                Image.frombytes("RGB", (480, 360), Pixels).save(File)
                Receipt["Cases"].append({"Case": Label, "Guide": State, "Camera": Position, "Target": Target,
                    "Image": File.name, "ImageSHA256": Hash(File), "RGBSHA256": hashlib.sha256(Pixels).hexdigest(),
                    "FixedAuthoringGeometrySHA256": GeometryHash, "ProjectState": Call("GetProjectState"),
                    "GridRevisions": [Read(Grid, [31, 1, 0])["Revision"] for Grid in Grids],
                    "CaptureMetadata": {Key: Value for Key, Value in Frame.items() if Key != "Pixels"},
                    "VisualDisposition": "Pending foreground comparison"})
            if State == "absent":
                Call("ReparentInstance", Object=Guide, Parent=Workspace)

        for State in ("cast", "no-cast", "absent"):
            Capture("GW009-fixed", State)
        for Mode in ("opaque", "mask", "blend"):
            for Phase, Leaf in (("added", "project:" + Mode), ("removed", "Air"), ("restored", "project:" + Mode)):
                for Grid in Grids:
                    for Z in range(3):
                        Fill(Grid, [32, 1, Z * 2], Leaf)
                        assert Read(Grid, [32, 1, Z * 2])["Definition"] == Leaf
                Capture(f"GW017-{Mode}-{Phase}", "absent")
                if Phase == "added":
                    Capture(f"GW017-{Mode}-{Phase}", "no-cast")

        # An independent native board keeps the original visibility cases and
        # their poses unchanged. Each close strip has its own receipt labels.
        Board = Create("BlockGrid", "NativeMaterialUVBoard")
        BoardOrigin = [0, 0, -200]
        Move(Board, "BlockGrid", "BlockGrid", BoardOrigin)
        Part("MaterialBoardReceiver", [32, -0.1, -130], [20, 0.2, 160])
        GuideState("absent")
        BoardDefinitions, Rows = [], []
        FaceNames = ("Right", "Left", "Top", "Bottom", "Back", "Front")
        MaterialSettings = {
            "wood": dict(Material=References["Groundwork_wood_bark"],
                         TopMaterial=References["Groundwork_wood_endgrain"],
                         BottomMaterial=References["Groundwork_wood_endgrain"],
                         SideMaterial=References["Groundwork_wood_bark"]),
            "brick": dict(Material=References["Groundwork_brick"]),
            "grass": dict(Material=References["Groundwork_soil"],
                          TopMaterial=References["Groundwork_grass"],
                          BottomMaterial=References["Groundwork_soil"],
                          SideMaterial=References["Groundwork_soil"]),
        }

        def DefineBoard(Key, Shape, Material, UV=None):
            Spec = dict(Shape=Shape, Color=[255, 255, 255], **MaterialSettings[Material])
            if UV is not None:
                Spec["FaceUV"] = {Face: dict(UV) for Face in FaceNames}
            Call("DefineBlockGridBlock", Scope=Scope, Object=Board, Definition=Key,
                 Revision=Read(Board, [0, 0, 0])["Revision"], **Spec)
            BoardDefinitions.append({"Definition": Key, "Spec": Spec, "SpecSHA256": JsonHash(Spec)})

        def BoardCell(Row, Cell, Key, QuarterTurns=0, **Labels):
            Fill(Board, Cell, Key)
            if QuarterTurns:
                Copied = Call("CopyBlockGridRegion", Scope=Scope, Object=Board, Cell=Cell,
                              MaxExclusive=[Coordinate + 1 for Coordinate in Cell])
                Request = dict(Scope=Scope, Object=Board, Cell=Cell, Clipboard=Copied["Clipboard"], QuarterTurns=QuarterTurns)
                Preview = Call("PreviewBlockGridPaste", **Request)
                Call("PasteBlockGridRegion", **Request, Revision=Preview["Revision"])
            Actual = Read(Board, Cell)
            assert Actual["Definition"] == Key
            Row["Cells"].append(dict(Cell=Cell, Definition=Key, Orientation=Actual["Orientation"],
                                     YawDegrees=QuarterTurns * 90, **Labels))

        for Material in MaterialSettings:
            for Shape in ("Cube", "Slab", "Stairs", "Wedge"):
                Key = f"project:board_{Material}_{Shape.lower()}"
                DefineBoard(Key, Shape, Material)
                Row = dict(Label=f"{Material}-{Shape}-four-yaws", Material=Material, Shape=Shape,
                           LocalZ=len(Rows) * 8, Cells=[])
                for Quarter in range(4):
                    BoardCell(Row, [29 + Quarter * 2, 0, Row["LocalZ"]], Key, Quarter,
                              Label=f"{Material} {Shape} yaw +{Quarter * 90}")
                assert len({Cell["Orientation"] for Cell in Row["Cells"]}) == 4
                Rows.append(Row)
        UVVariants = ((0, 1), (1, 1), (2, 0.5), (3, 2))
        for Material in MaterialSettings:
            Row = dict(Label=f"{Material}-faceUV-variants", Material=Material, Shape="Cube",
                       LocalZ=len(Rows) * 8, Cells=[])
            for Index, (Turns, Scale) in enumerate(UVVariants):
                Key = f"project:board_{Material}_uv{Index}"
                UV = dict(QuarterTurns=Turns, Scale=Scale)
                DefineBoard(Key, "Cube", Material, UV)
                BoardCell(Row, [29 + Index * 2, 0, Row["LocalZ"]], Key,
                          FaceUV=UV, Label=f"{Material} UV quarter {Turns}, scale {Scale}")
            Rows.append(Row)
        for Material in MaterialSettings:
            Row = dict(Label=f"{Material}-repeated-page31-32", Material=Material, Shape="Cube",
                       LocalZ=len(Rows) * 8, PageBoundaryCells=[31, 32], Cells=[])
            # Vertical bark/brick courses and a horizontal grass sheet expose
            # repetition and texture phase on both sides of a private page edge.
            for X in range(30, 34):
                for Offset in range(4 if Material == "grass" else 2):
                    Cell = [X, 0 if Material == "grass" else Offset,
                            Row["LocalZ"] + (Offset if Material == "grass" else 0)]
                    BoardCell(Row, Cell, f"project:board_{Material}_cube",
                              Label=f"{Material} repeat, page {X // 32}")
            Rows.append(Row)
        Palette = Call("ReadBlockGridPalette", Scope=Scope, Object=Board)
        assert all(Definition["Definition"] in Palette["Definitions"] for Definition in BoardDefinitions)
        for Row in Rows:
            for Cell in Row["Cells"]:
                Actual = Read(Board, Cell["Cell"])
                assert Actual["Definition"] == Cell["Definition"] and Actual["Orientation"] == Cell["Orientation"]
        Receipt["MaterialBoard"] = dict(Grid=Board, Origin=BoardOrigin, Definitions=BoardDefinitions, Rows=Rows,
            SemanticSHA256=JsonHash(Rows), MaterialSourceHashes=Receipt["CopiedMaterialHashes"],
            YawMethod="Public clipboard positive-Y quarter turns; no internal orientation indices assumed",
            DefinitionEvidence="Accepted native definition requests, palette keys and semantic cell read-back; visual review pending")
        Receipt["MaterialBoardCases"] = []
        Call("ConfigureViewport", Width=768, Height=256)
        for Row in Rows:
            WorldZ = BoardOrigin[2] + Row["LocalZ"]
            Position = [35, 3.5, WorldZ + 5.5]
            BoardTarget = [32.5, 0.4, WorldZ + 0.5]
            if Row.get("PageBoundaryCells"):
                Position, BoardTarget = [35, 4.5, WorldZ + 7], [32, 0.8, WorldZ + (2 if Row["Material"] == "grass" else 0.5)]
            Call("SetViewportCamera", Position=Position, Target=BoardTarget, FieldOfView=32)
            Call("CaptureViewport")
            Frame = Call("CaptureViewport")
            Pixels = base64.b64decode(Frame["Pixels"], validate=True)
            assert Frame["Format"] == "RGB8" and len(Pixels) == 768 * 256 * 3
            File = Args.output / ("MaterialBoard-" + Row["Label"] + ".png")
            Image.frombytes("RGB", (768, 256), Pixels).save(File)
            Receipt["MaterialBoardCases"].append(dict(Label=Row["Label"], Image=File.name, ImageSHA256=Hash(File),
                RGBSHA256=hashlib.sha256(Pixels).hexdigest(), Camera=Position, Target=BoardTarget, FieldOfView=32,
                SemanticCellsSHA256=JsonHash(Row["Cells"]), GridRevision=Read(Board, [0, 0, 0])["Revision"],
                CaptureMetadata={Key: Value for Key, Value in Frame.items() if Key != "Pixels"},
                VisualDisposition="Pending foreground wood grain, end grain, brick course, UV and page seam review"))
        assert len(Receipt["MaterialBoardCases"]) == 18
        Call("ReparentInstance", Object=Guide, Parent=Workspace)
        Receipt["Saved"] = Call("SaveProject")
        Receipt["FinalProjectState"] = Call("GetProjectState")
        Receipt["SemanticDisposition"] = "Passed public cell and fixed authoring geometry assertions"
        Receipt["VisualDisposition"] = "Pending foreground GW009/GW017 and native material/UV comparison; captures do not establish pass"


if __name__ == "__main__":
    Parser = argparse.ArgumentParser(description=__doc__)
    Parser.add_argument("--engine", type=Path, required=True, help="Explicit candidate Engine executable")
    Parser.add_argument("--revision", required=True, help="Exact Engine source revision from its separate build receipt")
    Parser.add_argument("--materials", type=Path, required=True, help="Groundwork Assets/Materials source directory")
    Parser.add_argument("--output", type=Path, required=True, help="Fresh, retained evidence directory (must not exist)")
    Args = Parser.parse_args()
    if not re.fullmatch(r"[0-9a-f]{40}", Args.revision):
        Parser.error("--revision must be the full 40-character Engine source revision")
    Args.engine = Args.engine.resolve(strict=True)
    Args.materials = Args.materials.resolve(strict=True)
    Args.output = Args.output.resolve()
    if Args.output.is_relative_to(Args.materials.parent):
        Parser.error("Output must be outside the supplied canonical asset/project tree")
    Args.output.mkdir(parents=True, exist_ok=False)
    Repository = Path(__file__).resolve().parents[1]
    def Git(*Arguments):
        try:
            Result = subprocess.run(["git", "-C", str(Repository), *Arguments], capture_output=True)
        except FileNotFoundError:
            return None
        return Result.stdout if Result.returncode == 0 else None
    Revision = Git("rev-parse", "HEAD")
    Diff = Git("diff", "--binary", "HEAD") if Revision else None
    Receipt = {"Version": 1, "Engine": str(Args.engine), "EngineSHA256": Hash(Args.engine),
        "DeclaredEngineRevision": Args.revision,
        "HarnessRepositoryRevision": Revision.decode().strip() if Revision else None,
        "HarnessRepositoryDiffSHA256": hashlib.sha256(Diff).hexdigest() if Diff is not None else None,
        "HarnessSHA256": Hash(Path(__file__)), "MaterialSource": str(Args.materials),
        "SourceMaterialHashes": {File.relative_to(Args.materials).as_posix(): Hash(File)
                                  for File in sorted(Args.materials.rglob("*")) if File.is_file()},
        "GeometryEvidence": "Public clipboard preview geometry and cell identities; GPU mesh identity is not exposed by EditorHost",
        "GuideAbsence": "Same Part reparented outside Workspace; no replacement object",
        "BinarySourceCorrespondence": "Requires matching external build receipt; hashes alone do not prove correspondence",
        "VisualDisposition": "Not run", "Status": "Running"}
    try:
        Run(Args, Receipt)
        Receipt["Status"] = "Captured; visual qualification pending"
    except Exception:
        Receipt["Status"] = "Failed"
        Receipt["Error"] = traceback.format_exc()
        raise
    finally:
        (Args.output / "Receipt.json").write_text(json.dumps(Receipt, indent=2), encoding="utf-8")
