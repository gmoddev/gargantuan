"""Regression checks for recipient source recovery and public CI artifact boundaries."""
import base64
import contextlib
import glob
import hashlib
import io
import json
from pathlib import Path
import re
import subprocess
import tempfile
import unittest
import zipfile

from runtime_source import BuildNotice, CheckArchive, ReadArchive, Marker, EndMarker
from release_inventory import MicrosoftRuntime
from build_runtime_source import SourceFiles, WriteSource
from commercial_content import Decode, Names, Same
from commercial_release import CheckSource, HoldReason

Root = Path(__file__).resolve().parents[2]
Revision = "a" * 40
Reports = {".json", ".txt", ".log", ".xml", ".yaml", ".csv", ".sha256"}
SamplerReports = tuple("build-ci/sampler-test-diagnostics/**/*." + Extension
                       for Extension in ("json", "json.pending", "csv", "log"))


def IsEvidencePath(Value):
    # Only this owned fixture root permits recursive text-report selection.
    # Its sibling DLL, generated script and raw ZIP are not public CI payloads.
    if Value in SamplerReports:
        return True
    return (re.fullmatch(r"[A-Za-z0-9_./-]+", Value) is not None
            and not Value.startswith("/") and ".." not in Value.split("/")
            and Path(Value).suffix in Reports)


class ReleaseComplianceTests(unittest.TestCase):
    def test_closed_commercial_review(self):
        for Invalid in (b'{"Decision":"Draft","Decision":"Approved"}', b'{"Assets":[{"Id":1,"Id":2}]}',
                        b'{"Version":NaN}', b'{"Version":1e999}'):
            with self.assertRaises(ValueError):
                Decode(Invalid)
        for Invalid in ("one", {"one": 1}, ["one", "one"], [None], ["  "]):
            with self.assertRaises(ValueError):
                Names(Invalid)
        for Error in (FileNotFoundError("Private.txt"), ValueError("Linked package entry: Private.txt"),
                      ValueError("Incomplete release notice: Private.txt"), ValueError("Invalid archive member Private.txt")):
            self.assertNotIn("Private.txt", HoldReason(Error))
        self.assertFalse(Same({"Revision": 1}, {"Revision": True}))
        self.assertFalse(Same({"Version": 1}, {"Version": 1.0}))
        self.assertTrue(Same({"Target": "OfflinePlayer", "Version": 1}, {"Version": 1, "Target": "OfflinePlayer"}))

    def test_vendored_simplifier_source_closure(self):
        # Exercise immutable Git extraction, not the working-tree contents or
        # just the allowlist spelling. This dependency is not a submodule.
        GitRevision = subprocess.check_output(
            ["git", "-C", str(Root), "rev-parse", "--verify", "HEAD^{commit}"], text=True).strip()
        Files = SourceFiles(Root, GitRevision)
        Prefix = "third_party/meshoptimizer/"
        self.assertTrue(Prefix + "SourcePin.json" in Files, "Missing pinned simplifier SourcePin.json")
        Pin = json.loads(Files[Prefix + "SourcePin.json"])
        self.assertEqual(Pin["Commit"], "9e1f07b159d3cb777f1c67ed31fc11fd117986f4")
        for Name in ("src/allocator.cpp", "src/simplifier.cpp", "src/meshoptimizer.h", "LICENSE.md"):
            with self.subTest(Name=Name):
                self.assertTrue(Prefix + Name in Files, "Missing pinned simplifier source: " + Name)
                self.assertEqual(hashlib.sha256(Files[Prefix + Name]).hexdigest(), Pin["Files"][Name]["Sha256"])
                self.assertEqual(len(Files[Prefix + Name]), Pin["Files"][Name]["Bytes"])
        self.assertFalse("assets/github/banner.png" in Files, "Branded media entered the runtime source kit")
        self.assertFalse("devdocs/Validation/RuntimeDistributionFoundation1.md" in Files,
                         "Internal qualification evidence entered the runtime source kit")

    def test_windows_prerequisite_files(self):
        for Name in ("msvcp140_atomic_wait.dll", "VCRUNTIME140_1.dll", "vccorlib140.dll", "mfc140u.dll",
                     "api-ms-win-crt-string-l1-1-0.dll", "vc_redist.x64.exe", "vcredist_x64.exe"):
            self.assertIsNotNone(MicrosoftRuntime.fullmatch(Name), Name)
        for Name in ("msvcp140-notes.txt", "vc_redist.x64.exe.txt", "game.dll"):
            self.assertIsNone(MicrosoftRuntime.fullmatch(Name), Name)

    def test_runtime_cmake_source_closure(self):
        GitRevision = subprocess.check_output(
            ["git", "-C", str(Root), "rev-parse", "--verify", "HEAD^{commit}"], text=True).strip()
        Files = SourceFiles(Root, GitRevision)
        CMake = Files["CMakeLists.txt"].decode()
        self.assertEqual(CMake.count("include(CTest)"), 1)
        RuntimeCMake = CMake.split("include(CTest)", 1)[0]
        # All literal Engine source inputs before the test-only block must
        # survive immutable extraction, including offline production tools.
        Sources = set(re.findall(r'"((?:src|tools)/[A-Za-z0-9_./-]+\.(?:cpp|hpp))"', RuntimeCMake))
        self.assertIn("tools/ProbeBakerMain.cpp", Sources)
        self.assertIn("tools/PackagerMain.cpp", Sources)
        self.assertGreater(len(Sources), 8)
        for Name in sorted(Sources):
            with self.subTest(Name=Name):
                self.assertTrue(Name in Files, "Missing runtime CMake source: " + Name)
        Tracked = set(subprocess.check_output(
            ["git", "-C", str(Root), "ls-tree", "-rz", "--name-only", GitRevision]).decode().split("\0"))
        DependencyRoots = {Line.split("\t")[0] for Line in Files["DependencyRevisions.tsv"].decode().splitlines()[1:]}
        References = set()
        Helpers = [RuntimeCMake, *(Data.decode() for Name, Data in Files.items()
                                  if Name.startswith("cmake/") and Name.endswith(".cmake"))]
        for Text in Helpers:
            References.update(re.findall(
                r'(?:\$\{(?:CMAKE_CURRENT_SOURCE_DIR|GARGANTUAN_SOURCE_DIR)\}/)?'
                r'((?:src|include|assets|tools|cmake|docs|third_party|vendor)/[A-Za-z0-9_./-]+)', Text))
        for Name in sorted(References & Tracked):
            with self.subTest(BuildInput=Name):
                self.assertTrue(Name in Files or Name in DependencyRoots,
                                "Missing runtime CMake/helper input: " + Name)
        for Name in ("rokit.toml", ".luaurc", ".clang-format", "tools/.config.luau", "tools/classgen.luau",
                     "tools/libs/classes.luau", "tools/libs/types.luau", "tools/libs/defaultOverrides.luau",
                     "tools/libs/utils/StringBuilder.luau", "tools/libs/utils/orderedPairs.luau",
                     "tools/batteries/cli.luau"):
            self.assertTrue(Name in Files, "Missing class-generation input: " + Name)
        for Prefix in ("assets/classes/", "assets/services/", "tools/libs/", "tools/batteries/"):
            Expected = {Name for Name in Tracked if Name.startswith(Prefix)}
            self.assertTrue(Expected, "Missing generator input family: " + Prefix)
            self.assertFalse(Expected - set(Files), "Incomplete generator input family: " + Prefix)
        self.assertFalse("tests/PackageSpatialMetadataTests.cpp" in Files)
        self.assertFalse("samples/CreatorCharacter/ClockworkWisp.gltf" in Files)

    def test_recipient_runtime_build_profile(self):
        GitRevision = subprocess.check_output(
            ["git", "-C", str(Root), "rev-parse", "--verify", "HEAD^{commit}"], text=True).strip()
        with tempfile.TemporaryDirectory() as Temp, contextlib.redirect_stdout(io.StringIO()):
            Output = Path(Temp) / "source.zip"
            WriteSource(Root, GitRevision, Output)
            with zipfile.ZipFile(Output) as Archive:
                Readme = Archive.read("Readme.txt").decode()
                self.assertIn("tools/ProbeBakerMain.cpp", Archive.namelist())
            CheckSource(Output, GitRevision)
            with zipfile.ZipFile(Output, "a") as Archive:
                Archive.writestr("games/Unreleased.luau", "return 1")
            with self.assertRaisesRegex(ValueError, "archive membership"):
                CheckSource(Output, GitRevision)
        for Command in ("rokit install\n", "lute tools/classgen\n"):
            self.assertLess(Readme.index(Command), Readme.index("cmake -S ."))
        self.assertIn("clang-format", Readme)
        self.assertIn("-DBUILD_TESTING=OFF", Readme)
        self.assertIn("-DGARGANTUAN_COVERED_SOURCE_ARCHIVE=", Readme)
        self.assertIn("-DGARGANTUAN_RUNTIME_SOURCE_REVISION=" + GitRevision, Readme)

    def test_recipient_archive_integrity(self):
        License = (Root / "docs/src/content/docs/meta/license.mdx").read_text(encoding="utf-8")
        License = License[License.index("Mozilla Public License Version 2.0"):]
        Buffer = io.BytesIO()
        with zipfile.ZipFile(Buffer, "w") as Archive:
            for Name, Data in {"Readme.txt": Revision, "LICENSE.txt": License, "DependencyRevisions.tsv": "Path\tGit revision\n",
                               "src/main.cpp": "int main() {}", "include/main.hpp": "#pragma once"}.items():
                Archive.writestr(Name, Data)
        Data = Buffer.getvalue()
        with tempfile.TemporaryDirectory() as Temp:
            File = Path(Temp) / "source.zip"
            File.write_bytes(Data)
            Notice = BuildNotice(License, File, Revision)
        self.assertEqual(ReadArchive(Notice, Revision), Data)
        with self.assertRaises(ValueError):
            ReadArchive(Notice.replace(hashlib.sha256(Data).hexdigest(), "0"*64), Revision)
        with self.assertRaises(ValueError):
            ReadArchive(Notice, "b"*40)
        with self.assertRaises(ValueError):
            ReadArchive(Notice.replace(base64.b64encode(Data).decode()[:12], "ABCD"*3), Revision)
        with self.assertRaises((ValueError, zipfile.BadZipFile)):
            CheckArchive(b"source will be provided", Revision)

    def test_composed_notice_recipient_archive(self):
        License = (Root / "docs/src/content/docs/meta/license.mdx").read_text(encoding="utf-8")
        License = License[License.index("Mozilla Public License Version 2.0"):]
        Buffer = io.BytesIO()
        with zipfile.ZipFile(Buffer, "w") as Archive:
            for Name, Data in {"Readme.txt": Revision, "LICENSE.txt": License,
                               "DependencyRevisions.tsv": "Path\tGit revision\n",
                               "src/main.cpp": "int main() {}", "include/main.hpp": "#pragma once"}.items():
                Archive.writestr(Name, Data)
        Data = Buffer.getvalue()
        with tempfile.TemporaryDirectory() as Temp:
            File = Path(Temp) / "source.zip"
            File.write_bytes(Data)
            Notice = BuildNotice(License, File, Revision)
        # The actual stage appends these required third-party credits after
        # generating the Engine source block; they are not part of its Base64.
        Trailer = ("\n\nmeshoptimizer - Arseny Kapoulkine; MIT\n"
                   + (Root / "third_party/meshoptimizer/LICENSE.md").read_text(encoding="utf-8")
                   + "\nScalar bc7enc - Richard Geldreich, Jr.; MIT alternative selected\n"
                   + (Root / "src/assets/third_party/bc7enc/LICENSE").read_text(encoding="utf-8"))
        Composed = Notice + Trailer
        for Component in ("BoatTween", "JQueryPenner", "Lute"):
            Terms = (Root / "cmake/notices" / (Component + ".txt")).read_text(encoding="utf-8")
            Composed += "\n\n" + Component + "\n" + Terms
            self.assertIn(Terms, Composed)
        self.assertEqual(ReadArchive(Composed, Revision), Data)
        Start, End = "\n" + Marker + "\n", "\n" + EndMarker + "\n"
        WrongOrder = Notice.replace(Start, "\nSWAP_SOURCE_MARKER\n", 1).replace(End, Start, 1).replace(
            "\nSWAP_SOURCE_MARKER\n", End, 1)
        Invalid = {
            "duplicate start": Composed + "\n" + Marker + "\n",
            "duplicate end": Composed + "\n" + EndMarker + "\n",
            "duplicate marker at EOF": Composed + "\n" + EndMarker,
            "out of order": WrongOrder + Trailer,
            "truncated start": Composed.replace(Start, "\n" + Marker[:-1] + "\n", 1),
            "truncated end": Composed.replace(End, "\n" + EndMarker[:-1] + "\n", 1),
            "missing end": Composed.replace(End, "\n", 1),
            "unterminated marker line": Notice.removesuffix("\n"),
            "invalid Base64 inside block": Composed.replace(Start, Start + "!invalid-base64\n", 1),
            "wrong digest": Composed.replace(hashlib.sha256(Data).hexdigest(), "0" * 64),
            "MPL only in trailer": Notice.replace(License, "MPL omitted") + Trailer + License,
        }
        for Name, Value in Invalid.items():
            with self.subTest(Name=Name), self.assertRaises(ValueError):
                ReadArchive(Value, Revision)
        with self.assertRaises(ValueError):
            ReadArchive(Composed, "b" * 40)

    def test_actions_publish_named_evidence_files(self):
        # Public CI shares diagnostic evidence. Runtime payloads are delivered
        # by a separate, reviewed release channel. Pages has its own action.
        Count = 0
        for Workflow in (Root / ".github/workflows").glob("*.y*ml"):
            Lines = Workflow.read_text(encoding="utf-8").splitlines()
            for Index, Line in enumerate(Lines):
                if "uses: actions/upload-artifact@" not in Line:
                    continue
                Count += 1
                Step = []
                for Later in Lines[Index+1:]:
                    if Later.strip() and len(Later)-len(Later.lstrip()) < 8:
                        break
                    Step.append(Later)
                matches = [I for I, Entry in enumerate(Step) if Entry.lstrip().startswith("path:")]
                self.assertEqual(len(matches), 1, Workflow)
                Start = matches[0]
                Value = Step[Start].split("path:",1)[1].strip()
                Paths = [Value]
                if Value == "|":
                    Paths = []
                    for Entry in Step[Start+1:]:
                        if not Entry.startswith("            "):
                            break
                        Paths.append(Entry.strip())
                self.assertTrue(Paths, Workflow)
                for File in Paths:
                    self.assertTrue(IsEvidencePath(File), f"{Workflow.name}: {File}")
        self.assertGreater(Count, 0)

    def test_sampler_report_globs(self):
        Workflow = (Root / ".github/workflows/native-ci.yml").read_text(encoding="utf-8")
        for Pattern in SamplerReports:
            self.assertIn("            " + Pattern + "\n", Workflow)
            self.assertTrue(IsEvidencePath(Pattern))
        for Value in ("build-ci/sampler-test-diagnostics/", "build-ci/sampler-test-diagnostics/**",
                      "build-ci/sampler-test-diagnostics/**/*", "build-ci/**/*.json", "**/*.json",
                      "build-ci/sampler-test-diagnostics/**/*.dll", "build-ci/sampler-test-diagnostics/**/*.ps1",
                      "build-ci/sampler-test-diagnostics/**/*.zip", "build-ci/sampler-test-diagnostics/**/*.json*",
                      "build-ci/sampler-test-diagnostics/../**/*.json", "/private/report.json",
                      "../report.json", "build-ci/counters.dll", "build-ci/resource-sampler-raw.zip"):
            with self.subTest(Value=Value):
                self.assertFalse(IsEvidencePath(Value))
        # Match the actual nested fixture layout, including an interrupted
        # atomic JSON publication, beside the generated native/script closure.
        with tempfile.TemporaryDirectory() as Temp:
            Fixture = Path(Temp)
            Prefix = "build-ci/sampler-test-diagnostics/farm-sampler-test-fixture/"
            Expected = {Prefix + Name for Name in (
                "Evidence/resource-sampler-evidence.json", "Registry/0001.started.json.pending",
                "Registry/process-resources.csv", "Registry/host-resources.csv",
                "Registry/sampler.stdout.log", "Registry/sampler.stderr.log")}
            Excluded = {Prefix + Name for Name in (
                "Registry/counters.dll", "Registry/sampler.ps1", "Registry/sampler.stop",
                "Evidence/resource-sampler-raw.zip", "Registry/not-a-report.json.dll")}
            Excluded.add("build-ci/other/report.json")
            for Name in Expected | Excluded:
                File = Fixture / Name
                File.parent.mkdir(parents=True, exist_ok=True)
                File.write_bytes(b"fixture")
            Selected = {Name.replace("\\", "/") for Pattern in SamplerReports
                        for Name in glob.glob(Pattern, root_dir=Fixture, recursive=True)}
            self.assertEqual(Selected, Expected)


if __name__ == "__main__":
    unittest.main()
