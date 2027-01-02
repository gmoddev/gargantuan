import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import Verify


def User(Id):
    return {"id": str(Id), "login": f"person{Id}", "__typename": "User"}


def Commit(*People, Oid="abc", Message=""):
    Authors = {"totalCount": len(People), "nodes": [{"user": Person} for Person in People]}
    return {"commit": {"oid": Oid, "message": Message, "authors": Authors}}


def Comment(Id, Body=Verify.Statement, Edited=None):
    return {"author": User(Id), "body": Body, "lastEditedAt": Edited, "url": f"link/{Id}"}


class Acceptance(unittest.TestCase):
    def test_verified_owner_exemption_preserves_external_coauthor_acceptance(self):
        Owner = User(Verify.MaintainerId)
        Owner["login"] = "renamed-owner"
        Commits = [Commit(Owner, User(2), Message="Co-authored-by: External <external@example.org>")]
        self.assertEqual(Verify.Evaluate(Owner, Commits, [Comment(2)])[0], [])
        self.assertIn("@person2", Verify.Evaluate(Owner, Commits, [])[0][0])

    def test_external_submitter_cannot_claim_owner_exemption(self):
        Owner = User(Verify.MaintainerId)
        Impostor = User(2)
        Owner["login"] = Impostor["login"] = "gmoddev"
        Problems, _ = Verify.Evaluate(Impostor, [Commit(Owner)], [Comment(2)])
        self.assertIn("@gmoddev", Problems[0])

    def test_policy_and_template_match(self):
        for File in [Verify.Guide, Path(".github/pull_request_template.md")]:
            Text = File.read_text(encoding="utf-8")
            Quote = " ".join(Line[2:] for Line in Text.splitlines() if Line.startswith("> "))
            self.assertEqual(Quote, Verify.Statement)

    def test_all_contributors_including_submitter_and_coauthor(self):
        Commits = [Commit(User(2), User(3), Message="Update\n\nCo-authored-by: X <x@example.org>"),
                   Commit(User(2), Oid="def")]
        Comments = [Comment(1), Comment(2), Comment(3, "\n" + Verify.Statement.replace(" ", "\n"))]
        Problems, Evidence = Verify.Evaluate(User(1), Commits, Comments)
        self.assertEqual((Problems, len(Evidence)), ([], 3))
        for Index in range(3):
            Others = Comments[:Index] + Comments[Index + 1:]
            Problems, _ = Verify.Evaluate(User(1), Commits, Others)
            self.assertIn(f"@person{Index + 1}", Problems[0])

    def test_only_an_exact_unedited_statement_from_the_right_id(self):
        Impostor = Comment(2)
        Impostor["author"]["login"] = "person1"
        Comments = [Impostor, Comment(1, Edited="2026-12-01"), Comment(1, "> " + Verify.Statement),
                    Comment(1, Verify.Statement.replace("v1.0", "v0.9")), Comment(1, "I agree"),
                    Comment(1, Verify.Statement + " except MIT"), Comment(1, "- [x] " + Verify.Statement)]
        Problems, Evidence = Verify.Evaluate(User(1), [Commit(User(1))], Comments)
        self.assertTrue(Problems)
        self.assertFalse(Evidence)

    def test_unlinked_bot_missing_or_truncated_authors_block(self):
        Truncated = Commit(User(1))
        Truncated["commit"]["authors"]["totalCount"] = 101
        for Commits in ([], [Truncated], [Commit(None)], [Commit({"id": "1", "login": "tool[bot]"})],
                        [Commit(User(1), Message="Co-Authored-By: unknown")], [Commit()]):
            self.assertTrue(Verify.Evaluate(User(1), Commits, [Comment(1)])[0])
        for Actor in (None, {"__typename": "Bot"}):
            self.assertTrue(Verify.Evaluate(Actor, [Commit(User(1))], [Comment(1)])[0])


class Verification(unittest.TestCase):
    def setUp(self):
        Folder = tempfile.TemporaryDirectory()
        self.addCleanup(Folder.cleanup)
        self.Summary = Path(Folder.name) / "summary"
        self.enterContext(patch.dict(os.environ, GITHUB_STEP_SUMMARY=str(self.Summary),
                                     GITHUB_REPOSITORY="test/repo", GITHUB_RUN_ID="15"))
        self.Pull = {
            "state": "OPEN", "baseRefName": "main", "baseRefOid": "base", "headRefOid": "head",
            "mergeable": "MERGEABLE", "author": User(1), "commits": {"totalCount": 2},
            "comments": {"totalCount": 2},
            "potentialMergeCommit": {"oid": "merge", "parents": {"nodes": [{"oid": "base"}, {"oid": "head"}]}},
        }
        self.Data = {"commits": [Commit(User(1)), Commit(User(2), Oid="other")],
                     "comments": [Comment(1), Comment(2)]}
        self.Open = [{"number": 123, "headRefOid": "head"}, {"number": 456, "headRefOid": "other"}]
        self.Prior = None
        self.BrokenWrite = None
        self.Updates = []
        self.enterContext(patch.object(Verify, "Api", side_effect=self.Api))

    def Api(self, Endpoint, Payload):
        if Endpoint != "graphql":
            self.assertTrue(Endpoint.startswith("repos/test/repo/statuses/"))
            self.assertEqual(Payload["context"], "license/contributor-acceptance")
            self.assertTrue(Payload["description"].startswith("PR #123 | "))
            self.assertLessEqual(len(Payload["description"]), 140)
            self.assertEqual(Payload["target_url"], "https://github.com/test/repo/actions/runs/15")
            Update = (Endpoint.split("/")[-1], Payload["state"])
            if Payload["state"] == "success":
                self.assertIn("verified for test merge merge", Payload["description"])
            if Update == self.BrokenWrite:
                raise OSError("Unavailable status service")
            self.Updates.append(Update)
            return {}
        Variables = Payload["variables"]
        if "pullRequests(" in Payload["query"]:
            self.assertIn('states:[OPEN], baseRefName:"main"', Payload["query"])
            Index = int(Variables["cursor"] or 0)
            Open = {"totalCount": len(self.Open), "nodes": self.Open[Index:Index + 1],
                    "pageInfo": {"hasNextPage": Index + 1 < len(self.Open), "endCursor": str(Index + 1)}}
            return {"data": {"repository": {"pullRequests": Open}}}
        if "oid" in Variables:
            self.assertEqual(Variables["context"], Verify.Context)
            Commit = {"status": {"context": self.Prior}}
            return {"data": {"repository": {"object": Commit}}}
        self.assertEqual(Variables["number"], 123)
        Pull = self.Pull.copy()
        if "cursor" in Variables:
            Key = "comments" if "comments(first:" in Payload["query"] else "commits"
            Index = int(Variables["cursor"] or 0)
            Pull[Key] = {**Pull[Key], "nodes": self.Data[Key][Index:Index + 1],
                         "pageInfo": {"hasNextPage": Index == 0, "endCursor": "1"}}
        return {"data": {"repository": {"pullRequest": Pull}}}

    def ExpectStatus(self, State):
        self.assertEqual(self.Updates, [("head", "pending"), ("merge", "pending"),
                                        ("merge", State), ("head", State)])

    def test_pagination_success_and_deleted_consent(self):
        Verify.Verify(123)
        self.ExpectStatus("success")
        self.assertIn("link/2", self.Summary.read_text(encoding="utf-8"))
        self.Updates.clear()
        self.Data["comments"][1] = Comment(3)
        with self.assertRaises(SystemExit):
            Verify.Verify(123)
        self.ExpectStatus("failure")

    def test_owner_with_external_contributor_needs_their_unedited_comment(self):
        self.Pull["author"] = User(Verify.MaintainerId)
        self.Data["commits"][0] = Commit(self.Pull["author"])
        self.Data["comments"][1] = Comment(2, Edited="2026-12-01")
        with self.assertRaises(SystemExit):
            Verify.Verify(123)
        self.ExpectStatus("failure")
        self.Updates.clear()
        self.Data["comments"][1] = Comment(2)
        Verify.Verify(123)
        self.ExpectStatus("success")

    def test_shared_head_or_inconsistent_open_pr_listing_cannot_approve(self):
        for Open in ([self.Open[0], {"number": 456, "headRefOid": "head"}],
                     [self.Open[0], self.Open[0]], [self.Open[1]], []):
            with self.subTest(Open=Open):
                self.Open = Open
                self.Updates.clear()
                with self.assertRaises(RuntimeError):
                    Verify.Verify(123)
                self.assertEqual(self.Updates, [("head", "pending"), ("merge", "pending"),
                                                ("head", "error"), ("merge", "error")])

    def test_incomplete_listing_or_stalled_cursor_cannot_approve(self):
        for Page in ({"hasNextPage": True, "endCursor": None},
                     {"hasNextPage": False, "endCursor": None},
                     {"hasNextPage": True, "endCursor": "repeated"}):
            with self.subTest(Page=Page), self.assertRaises(RuntimeError):
                list(Verify.Nodes(lambda _: {"totalCount": 4, "nodes": [1], "pageInfo": Page}))

    def test_failure_to_publish_either_success_withdraws_both(self):
        for Target in ("head", "merge"):
            with self.subTest(Target=Target):
                self.Updates.clear()
                self.BrokenWrite = (Target, "success")
                with self.assertRaises(OSError):
                    Verify.Verify(123)
                self.assertNotIn(("head", "success"), self.Updates)
                self.assertEqual(self.Updates[-2:], [("head", "error"), ("merge", "error")])

    def test_truncated_response_never_passes(self):
        self.Data["commits"].pop()
        with self.assertRaises(RuntimeError):
            Verify.Verify(123)
        self.assertEqual(self.Updates[-2:], [("head", "error"), ("merge", "error")])

    def test_head_changed_during_check(self):
        with patch.object(Verify, "CheckHead", side_effect=lambda *_: self.Pull.update(headRefOid="new")):
            with self.assertRaisesRegex(RuntimeError, "changed during verification"):
                Verify.Verify(123)
        self.assertEqual(self.Updates, [("head", "pending"), ("merge", "pending"),
                                        ("head", "error"), ("merge", "error")])

    def test_head_changed_while_waiting_for_test_merge(self):
        self.Pull["mergeable"] = "UNKNOWN"
        with patch.object(Verify.time, "sleep", side_effect=lambda _: self.Pull.update(headRefOid="new")):
            with self.assertRaisesRegex(RuntimeError, "changed while waiting"):
                Verify.Verify(123)
        self.assertEqual(self.Updates, [("head", "pending"), ("head", "error")])

    def test_comment_edited_between_status_writes_prevents_head_success(self):
        def Write(*Args):
            Original(*Args)
            if Args[1:3] == ("merge", "success"):
                self.Pull["updatedAt"] = "later"

        Original = Verify.Status
        with patch.object(Verify, "Status", side_effect=Write):
            with self.assertRaisesRegex(RuntimeError, "changed during publication"):
                Verify.Verify(123)
        self.assertNotIn(("head", "success"), self.Updates)
        self.assertEqual(self.Updates[-2:], [("head", "error"), ("merge", "error")])

    def test_stale_merge_and_conflict_invalidate_the_head(self):
        self.Pull["baseRefOid"] = "other-base"
        with patch.object(Verify.time, "sleep"), self.assertRaises(RuntimeError):
            Verify.Verify(123)
        self.assertEqual(self.Updates, [("head", "pending"), ("head", "error")])
        self.Updates.clear()
        self.Pull["mergeable"] = "CONFLICTING"
        with self.assertRaises(RuntimeError):
            Verify.Verify(123)
        self.assertEqual(self.Updates, [("head", "pending"), ("head", "error")])

    def test_closed_or_retargeted_pr_only_retires_its_own_success(self):
        self.Pull["state"] = "CLOSED"
        Prior = {"creator": {"databaseId": 41898282}, "description": "PR #123 | Accepted", "state": "SUCCESS"}
        for Other in (None, {**Prior, "description": "PR #1234 | Accepted"},
                      {**Prior, "creator": {"databaseId": 1}}, {**Prior, "state": "ERROR"}):
            self.Prior = Other
            Verify.Verify(123)
        self.Prior = Prior
        self.Pull["state"] = "MERGED"
        Verify.Verify(123)
        self.assertFalse(self.Updates)
        for State, Base in (("CLOSED", "main"), ("OPEN", "other")):
            self.Pull.update(state=State, baseRefName=Base)
            self.Updates.clear()
            Verify.Verify(123)
            self.assertEqual(self.Updates, [("head", "failure")])

    def test_synchronize_retires_the_previous_head(self):
        self.Prior = {"creator": {"databaseId": 41898282}, "description": "PR #123 | Accepted", "state": "SUCCESS"}
        Verify.Verify(123, "old")
        self.assertEqual(self.Updates.pop(1), ("old", "failure"))
        self.ExpectStatus("success")
