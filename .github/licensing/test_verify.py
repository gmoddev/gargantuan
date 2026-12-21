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
        self.Updates = []
        self.enterContext(patch.object(Verify, "Api", side_effect=self.Api))

    def Api(self, Endpoint, Payload):
        if Endpoint != "graphql":
            self.assertEqual(Endpoint, "repos/test/repo/statuses/merge")
            self.assertEqual(Payload["context"], "license/contributor-acceptance")
            self.Updates.append(Payload["state"])
            return {}
        Variables = Payload["variables"]
        self.assertEqual(Variables["number"], 123)
        Pull = self.Pull.copy()
        if "cursor" in Variables:
            Key = "comments" if "comments(first:" in Payload["query"] else "commits"
            Index = int(Variables["cursor"] or 0)
            Pull[Key] = {**Pull[Key], "nodes": self.Data[Key][Index:Index + 1],
                         "pageInfo": {"hasNextPage": Index == 0, "endCursor": "1"}}
        return {"data": {"repository": {"pullRequest": Pull}}}

    def test_pagination_success_and_deleted_consent(self):
        Verify.Verify(123)
        self.assertEqual(self.Updates, ["pending", "success"])
        self.assertIn("link/2", self.Summary.read_text(encoding="utf-8"))
        self.Data["comments"][1] = Comment(3)
        with self.assertRaises(SystemExit):
            Verify.Verify(123)
        self.assertEqual(self.Updates[-2:], ["pending", "failure"])

    def test_truncated_response_never_passes(self):
        self.Data["commits"].pop()
        with self.assertRaises(RuntimeError):
            Verify.Verify(123)
        self.assertEqual(self.Updates, ["pending", "error"])

    def test_head_changed_during_check(self):
        with patch.object(Verify, "Current", return_value=self.Pull.copy()):
            self.Pull["headRefOid"] = "new"
            with self.assertRaises(RuntimeError):
                Verify.Verify(123)
        self.assertEqual(self.Updates, ["pending", "error"])

    def test_stale_merge_and_closed_pr_do_not_publish(self):
        self.Pull["baseRefOid"] = "other-base"
        with patch.object(Verify.time, "sleep"), self.assertRaises(RuntimeError):
            Verify.Verify(123)
        self.Pull["state"] = "CLOSED"
        Verify.Verify(123)
        self.assertFalse(self.Updates)
