# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at http://mozilla.org/MPL/2.0/.

"""Private evidence for closed, deterministic format-4 releases. Native validation remains mandatory."""
import hashlib
import json
import math
from pathlib import Path
import re
import stat


Targets = ("OfflinePlayer", "DistributedPlayer", "DedicatedServer")
ManifestName = "game.package.json"
ScriptCatalog = "content/runtime-scripts.json"
AssetCatalog = "content/assets/catalog.json"
Compiler = ("Luau/3fc82b1071ab387531175869afc4fb528464afa4;Bytecode=9;Types=3;"
            "Profile=Runtime1-O0-T0-Vector3F32;Flags=LibraryDefaults")
# Positive profile, independent of the candidate's Runtime and Notice classifications.
EngineSources = {"runtime/" + Name + ".luau" for Name in (
    "DefaultActionMap", "DefaultCamera", "DefaultCharacterAnimation", "DefaultCharacterAssembly",
    "DefaultCharacterRuntime", "DefaultInteractionRuntime", "DefaultLocomotion", "DefaultNetworkCharacterRuntime",
    "DefaultNetworkClientRuntime", "DefaultNetworkLocomotion", "DefaultNetworkServerRuntime", "DefaultPlayerRuntime",
    "PopulationEmbodimentPolicy", "PopulationLocomotion", "PopulationNavigation", "PopulationNavigationDemand",
    "ReactiveCollections")}
RequiredNotices = {"notices/" + Name + ".txt" for Name in (
    "Gargantuan", "argparse", "Box3D", "GLM", "Luau", "magic-enum", "Manifold", "Manifold-Authors",
    "MC33", "nlohmann-json", "SDL3", "SDL3_image", "SDL3_ttf", "Tracy")}
NetworkNotices = {"notices/GameNetworkingSockets.txt", "notices/ProtocolBuffers.txt"}


class ReviewError(ValueError):
    """A bounded reason that can be reported without quoting private inputs."""


def Require(Condition, Message):
    if not Condition:
        raise ReviewError(Message)


def Object(Pairs):
    Result = dict(Pairs)
    Require(len(Result) == len(Pairs), "Duplicate JSON member")
    return Result


def InvalidNumber(_):
    raise ReviewError("Non-finite JSON number")


def FiniteNumber(Text):
    Value = float(Text)
    Require(math.isfinite(Value), "Non-finite JSON number")
    return Value


def Decode(Data):
    return json.loads(Data.decode("utf-8"), object_pairs_hook=Object, parse_constant=InvalidNumber,
                      parse_float=FiniteNumber)


def Regular(PathName, Directory=False):
    Info = PathName.lstat()
    Require(not getattr(Info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT and
            (stat.S_ISDIR(Info.st_mode) if Directory else stat.S_ISREG(Info.st_mode)),
            "Expected a regular, unlinked review input")
    return Info.st_size


def Read(PathName, Limit, Expected=None):
    Require(0 < Regular(PathName) <= Limit, "Missing or oversized review input")
    with PathName.open("rb") as Stream:
        Data = Stream.read(Limit + 1)
    Require(len(Data) <= Limit, "Review input changed during read")
    if Expected is not None:
        Require(hashlib.sha256(Data).hexdigest() == Expected, "Review input digest mismatch")
    return Decode(Data)


def Same(First, Second):
    # JSON true, 1 and 1.0 are different values in a review.
    def Encode(Value):
        return json.dumps(Value, sort_keys=True, allow_nan=False, ensure_ascii=False, separators=(",", ":"))
    return Encode(First) == Encode(Second)


def Fields(Value, Names):
    Require(type(Value) is dict and set(Value) == set(Names.split()), "Missing or unexpected review fields")


def IsDigest(Value):
    return type(Value) is str and re.fullmatch("[0-9a-f]{64}", Value) is not None


def IsId(Value):
    return type(Value) is str and re.fullmatch("[0-9a-f]{32}", Value) is not None and Value != "0" * 32


def Names(Values):
    Require(type(Values) is list and all(type(Item) is str and Item.strip() for Item in Values)
            and len(Values) == len(set(Values)), "Expected distinct nonempty strings")
    return set(Values)


def Role(Target):
    Require(Target in Targets, "Unsupported commercial release target")
    return "Server" if Target == "DedicatedServer" else "Player"


def Request(Target, Channel):
    Require(Target in Targets and re.fullmatch(r"[a-zA-Z0-9_.-]{1,96}", Channel), "Invalid role or channel")
    return {"Version": 1, "Target": Target, "Preset": "Compiled", "Diagnostics": "Minimal",
            "KeyAccess": "None", "PublisherTrust": "DigestOnly", "ModLoading": "Disabled",
            "CommercialCandidate": {"Version": 1, "Channel": Channel}}


def ScriptPath(Identity):
    return "content/scripts/" + Identity + ".luac"


def AssetPaths(Record):
    Digests = [Record["ContentId"]]
    if Record.get("PreparedContentId") is not None:
        Digests.append(Record["PreparedContentId"])
    Require(all(IsDigest(Value) for Value in Digests), "Invalid asset artifact identity")
    return {"content/assets/artifacts/" + Value + ".gasset" for Value in Digests}


def SavedScripts(Project, Pin, Plan):
    # Bind reviewer-visible identities to the exact saved source without putting it in the product.
    Pending = [Read(Project / ".gargantuan/project.instance.json", 16 << 20, Pin)]
    Digests = {}
    while Pending:
        Node = Pending.pop()
        Pending.extend(Node.get("Children", []))
        if Node.get("ClassName") in ("Script", "ModuleScript"):
            Props = Node["Properties"]
            Id = Props["SourceId"]["String"]
            Require(IsId(Id) and Id not in Digests, "Missing or duplicate saved script identity")
            Text = Props["Source"]["String"] if "Source" in Props else ""
            Digests[Id] = hashlib.sha256(Text.encode("utf-8")).hexdigest()
    Require(Digests.keys() == {Row["SourceId"] for Row in Plan}, "Saved script IDs differ from the resolved plan")
    return Digests


def Catalogs(Root, Files, Categories, Included):
    Scripts = Read(Root / ScriptCatalog, 4 << 20, Files[ScriptCatalog])
    Fields(Scripts, "Version Scripts")
    Rows = Scripts["Scripts"]
    Require(Same(Scripts["Version"], 1) and type(Rows) is list and len(Rows) == len(Included),
            "Script catalog count or version mismatch")
    Ids = Names([Row["Id"] for Row in Rows])
    Require(Ids == Included.keys(), "Delivered scripts differ from the resolved role")
    for Row in Rows:
        Fields(Row, "Id Class Path Representation Diagnostics")
        Require(Row["Representation"] == "Compiled" and Row["Diagnostics"] == "Minimal" and
                Row["Class"] == Included[Row["Id"]]["Class"], "Readable source, diagnostics or script class mismatch")
    Require({Name for Name in Files if Name.startswith("content/scripts/")} == {ScriptPath(Id) for Id in Ids},
            "Script artifacts differ from the approved projection")

    Assets = Read(Root / AssetCatalog, 1 << 20, Files[AssetCatalog])
    Fields(Assets, "Format Version Assets")
    Require(Assets["Format"] == "GargantuanRuntimeAssets" and type(Assets["Version"]) is int
            and Assets["Version"] in (1, 2) and type(Assets["Assets"]) is list, "Unsupported asset catalog")
    AssetIds = Names([Record["AssetId"] for Record in Assets["Assets"]])
    Paths = {AssetCatalog}
    for Record in Assets["Assets"]:
        Require(IsId(Record["AssetId"]) and Record["State"] == "Ready" and Record.get("PreparedDiagnostic") is None
                and Names(Record["Dependencies"]) <= AssetIds, "Unready asset or missing dependency")
        for Name in AssetPaths(Record):
            Require(Files.get(Name) == Path(Name).stem, "Missing or changed asset or derivative")
            Paths.add(Name)
    Require(Categories["Asset"] == Paths, "Unlisted asset artifact")
    return Rows, Assets["Assets"]


def CheckProject(Root, NamesInPackage, Files, Client, Included):
    Expected = {ScriptCatalog, *(ScriptPath(Id) for Id in Included)}
    if Client:
        Expected.add("content/client-code.json")
        Document = Read(Root / "content/client-code.json", 16 << 20, Files["content/client-code.json"])
        Require(all(Entry["Source"] == "" and "ReplicatedSource" not in Entry for Entry in Document["Code"]),
                "Client projection contains authored source")
    else:
        Expected.update(("content/game.instance.json", "content/content.manifest.json"))
        for Name in NamesInPackage:
            if re.fullmatch(r"content/\.gargantuan/(?:blockgrid/[a-f0-9]{64}\.bgseg|terrain/(?:"
                            r"chunks/[a-f0-9]{64}\.gtch|manifests/[a-f0-9]{64}\.gtmf|exterior/[a-f0-9]{64}\.gh[mp]))", Name):
                Require(Files[Name] == Path(Name).stem, "World artifact identity differs")
                Expected.add(Name)
            if Name == "content/game.instance.json" or re.fullmatch(r"content/regions/[0-9a-f]{8}\.instance\.json", Name):
                Expected.add(Name)
                Nodes = [Read(Root / Name, 16 << 20, Files[Name])]
                while Nodes:
                    Node = Nodes.pop()
                    Require(not {"Source", "ReplicatedSource"}.intersection(Node.get("Properties", {})),
                            "World projection contains authored source")
                    Nodes.extend(Node.get("Children", []))
    Require(Expected == NamesInPackage, "Unexpected project files or script locations")


def CheckEngine(Categories, Executable, Target):
    Runtime = Categories["Runtime"]
    Required = RequiredNotices.copy()
    if Executable.endswith(".exe"):
        Required.add("notices/MSVC-Runtime.txt")
    if Target != "OfflinePlayer" or any("protobuf" in Name for Name in Runtime):
        Required.update(NetworkNotices)
    if any("libcrypto" in Name for Name in Runtime):
        Required.add("notices/openssl.txt")
    if any("steam_api" in Name for Name in Runtime):
        Required.add("notices/Steamworks.txt")
    Require(Required <= Categories["Notice"] and
            all(re.fullmatch(r"notices/[A-Za-z0-9_.-]+\.txt", Name) for Name in Categories["Notice"]),
            "Missing or misplaced notices")
    Static = EngineSources | {Executable, "runtime/GargantuanSans.ttf"}
    Require(Static <= Runtime and all(re.fullmatch(
        r"(?:SDL3|libprotobuf|steam_api64|libcrypto-3(?:-x64|-arm64)?)\.dll|"
        r"lib(?:SDL3|protobuf|steam_api|crypto)(?:\.so(?:\.\d+)*|(?:\.\d+)*\.dylib)", Name)
        for Name in Runtime - Static), "Unexpected runtime file or incomplete Engine source set")
    Require(all(re.fullmatch(r"shaders/[\w.-]+\.spv", Name, re.ASCII) for Name in Categories["Shader"]),
            "Unexpected shader file")


def Inspect(Root, Files, Target, ProjectId, Included):
    """Produce an exact, reviewable list. No execution or new runtime authority."""
    Require(len(Files) == len({Name.casefold() for Name in Files}), "Case-ambiguous package")
    Manifest = Read(Root / ManifestName, 4 << 20, Files[ManifestName])
    Client = Target == "DistributedPlayer"
    Executable = Manifest["Player"]
    Base = "Gargantuan" + Role(Target)
    Require(Manifest["Format"] == "GargantuanGamePackage" and Same(Manifest["PackageFormatVersion"], 4)
            and Manifest["Configuration"] == "Release" and Manifest["UnsavedChanges"] is False
            and Manifest["ProjectId"] == ProjectId and Executable in (Base, Base + ".exe")
            and (Manifest.get("Audience") == Target if Client else "Audience" not in Manifest),
            "Expected a saved format-4 Release for the selected game and role")
    Runtime = Manifest["RuntimeDistribution"]
    Require(Runtime["Target"] == Target and Runtime["PublisherId"] == ProjectId and Runtime["Compiler"] == Compiler
            and Runtime["ScriptCatalog"] == ScriptCatalog and Runtime["KeyAccess"] == "None"
            and Runtime["SigningKeyId"] == Runtime["ContentKeyId"] == "", "Unsupported runtime or compiler profile")
    Categories = {Key: set() for Key in ("Runtime", "Shader", "Notice", "Asset", "Project")}
    Declared = {ManifestName}
    for Entry in Manifest["Content"]:
        Name = Entry["Path"]
        Require(Name in Files and Name not in Declared and Files[Name] == Entry["Sha256"] and
                Regular(Root / Name) == Entry["Size"] > 0, "Missing, empty, duplicate or changed file in content table")
        Declared.add(Name)
        Categories[Entry["Category"]].add(Name)
    Require(Declared == Files.keys(), "Unlisted file outside the content table")
    CheckEngine(Categories, Executable, Target)
    Scripts, Assets = Catalogs(Root, Files, Categories, Included)
    CheckProject(Root, Categories["Project"], Files, Client, Included)
    return {"Runtime": Runtime, "Revision": Manifest["Revision"], "Executable": Executable,
            "EngineSources": sorted(EngineSources), "Notices": sorted(Categories["Notice"]),
            "Scripts": Scripts, "Assets": Assets}
