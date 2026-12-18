import importlib.util
import pathlib
import tempfile
import unittest
from unittest import mock

Spec = importlib.util.spec_from_file_location("Documentation", pathlib.Path(__file__).with_name("CheckDocumentation.py"))
Documentation = importlib.util.module_from_spec(Spec)
Spec.loader.exec_module(Documentation)


class DocumentationTests(unittest.TestCase):
    def test_worktree_reference_uses_current_files_without_archiving_a_revision(self):
        from PinnedApiSource import Snapshot

        with tempfile.TemporaryDirectory() as Temporary:
            Root = pathlib.Path(Temporary)
            with mock.patch("subprocess.check_output") as Archive:
                with Snapshot(Root, "WORKTREE") as Source:
                    self.assertEqual(Source, Root)
                Archive.assert_not_called()

    def test_routing_aliases_keep_target_context_on_windows_and_linux(self):
        with tempfile.TemporaryDirectory() as Temporary:
            Folder = pathlib.Path(Temporary)
            (Folder / "docs").mkdir()
            Target = Folder / "docs/policy.mdx"
            Target.write_text("# Policy\n[bad](missing.md)\n", encoding="utf8")
            Alias = Folder / "AGENTS.md"
            Alias.write_text("docs/policy.mdx", encoding="utf8")
            LinuxLink = mock.Mock(spec=pathlib.Path)
            LinuxLink.is_symlink.return_value = True
            LinuxLink.readlink.return_value = pathlib.Path("docs/policy.mdx")
            self.assertEqual(Documentation.AliasTarget(Alias), Documentation.AliasTarget(LinuxLink))
            with mock.patch.object(Documentation, "Root", Folder):
                self.assertEqual(Documentation.Links(Alias), [])
                self.assertEqual(Documentation.Links(Target)[0]["Reason"], "Missing target")

    def test_source_hash_is_independent_of_checkout_newlines(self):
        with tempfile.TemporaryDirectory() as Temporary:
            Folder = pathlib.Path(Temporary)
            (Folder / "lf.luau").write_bytes(b'local Value = 1\nreturn Value\n')
            (Folder / "crlf.luau").write_bytes(b'local Value = 1\r\nreturn Value\r\n')
            self.assertEqual(Documentation.SourceHash(Folder / "lf.luau"), Documentation.SourceHash(Folder / "crlf.luau"))

    def test_declarations_preserve_strings_and_exclude_commented_apis(self):
        Source = '''{Name = "a,b -- value", Methods = {Active = {Returns = t.Optional(t.Instance("Part"))}}, -- Removed = {},
                    Enabled = true}'''
        Fields = Documentation.Fields(Documentation.RemoveComments(Source))
        self.assertEqual(Documentation.Value(Fields["Name"]), "a,b -- value")
        self.assertEqual(list(Documentation.Fields(Fields["Methods"])), ["Active"])
        self.assertNotIn("Removed", Fields)

    def test_duplicate_and_unsupported_declarations_fail(self):
        with self.assertRaises(ValueError):
            Documentation.Fields('{Name = "one", Name = "two"}')
        with self.assertRaises(ValueError):
            Documentation.Fields('{[Expression()] = true}')

    def test_plain_method_signatures_expand_bounded_constants(self):
        Fields = Documentation.MethodFields("{asLuau = true, luauSignature = '(self: Service) -> ' .. Reply}", {},
                                            {"Reply": "{Ok: boolean, Code: string?}"})
        self.assertEqual(Documentation.Value(Fields["luauSignature"]),
                         "(self: Service) -> {Ok: boolean, Code: string?}")
        Long = Documentation.MethodFields('{luauSignature = [=[(self: Service) -> "Ready"]=]}', {}, {})
        self.assertEqual(Documentation.Value(Long["luauSignature"]), '(self: Service) -> "Ready"')
        with self.assertRaises(ValueError):
            Documentation.MethodFields("{luauSignature = '(self: Service) -> ' .. Missing}", {}, {})

    def test_api_diagnostics_do_not_hide_invalid_method_calls(self):
        with tempfile.TemporaryDirectory() as Temporary:
            Folder = pathlib.Path(Temporary)
            (Folder / "docs/examples").mkdir(parents=True)
            Source = Folder / "docs/examples/character.luau"
            Source.write_text('warn("[Character:Template] Missing setup")\nCharacter:Move(Vector3.zero)\nCharacter:MissingMethod()\n', encoding="utf8")
            Api = {"Classes": [{"Name": "Character", "Extends": "Folder", "Properties": [],
                                "Methods": [{"Name": "Move"}], "Signals": []}]}
            with mock.patch.object(Documentation, "Root", Folder):
                Findings = Documentation.ApiReferences([Source], Api)
            self.assertEqual([Item["Target"] for Item in Findings], ["Character.MissingMethod"])

    def test_current_accepted_decisions_remain_normative(self):
        self.assertEqual(Documentation.Classify("docs/adr/D03.md", "status: accepted")[0], "Current")
        self.assertEqual(Documentation.Classify("docs/adr/D02.md", "status: historical-proposal")[0], "Historical")

    def test_directory_index_and_route_relative_links(self):
        with tempfile.TemporaryDirectory() as Temporary:
            Content = pathlib.Path(Temporary)
            (Content / "api").mkdir()
            (Content / "api/index.mdx").write_text("# API", encoding="utf8")
            Source = Content / "index.mdx"
            with mock.patch.object(Documentation, "Content", Content):
                self.assertEqual(Documentation.Resolve(Source, "./api/"), (Content / "api/index.mdx").resolve())

    def test_route_relative_link_normalizes_virtual_directory(self):
        # The page's route directory does not physically exist. This catches
        # the POSIX traversal failure masked by Windows' path normalization.
        with tempfile.TemporaryDirectory() as Temporary:
            Content = pathlib.Path(Temporary)
            (Content / "guides").mkdir()
            Target = Content / "guides/first.mdx"
            Target.write_text("# First", encoding="utf8")
            Source = Content / "guides/other.mdx"
            with mock.patch.object(Documentation, "Content", Content):
                self.assertEqual(Documentation.Resolve(Source, "../first/"), Target.resolve())

    def test_missing_links_anchors_and_code_examples_are_reported(self):
        with tempfile.TemporaryDirectory() as Temporary:
            Folder = pathlib.Path(Temporary)
            Source = Folder / "a.md"
            (Folder / "b.md").write_text("# Valid heading\n", encoding="utf8")
            Source.write_text("[ok](b.md#valid-heading)\n[bad](b.md#missing)\n[absent](no.md)\n```md\n[code](no.md)\n```\n", encoding="utf8")
            with mock.patch.object(Documentation, "Root", Folder):
                self.assertEqual([Item["Reason"] for Item in Documentation.Links(Source)], ["Missing heading anchor", "Missing target"])


if __name__ == "__main__":
    unittest.main()
