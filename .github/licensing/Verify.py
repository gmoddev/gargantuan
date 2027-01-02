"""Verify per-PR licensing comments using trusted GitHub metadata only."""

import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time


Context = "license/contributor-acceptance"
Guide = Path("docs/src/content/docs/developing/contributing-to-gargantuan.mdx")
Statement = (
    "I have read and agree to Gargantuan's Contribution Licensing policy v1.0. "
    "I license my work in this submission and any revisions I submit to it under "
    "both MPL-2.0 and MIT, subject to any written exceptions approved under that policy."
)
Identity = "author { __typename ... on User { id login } }"
MaintainerId = "MDQ6VXNlcjY2ODU0Nzg1"  # GitHub account database ID 66854785.
ActionsBotId = 41898282  # Commit status creator. The ruleset independently pins app 15368.
Snapshot = """
    state baseRefName baseRefOid headRefOid mergeable updatedAt
    potentialMergeCommit { oid parents(first: 2) { nodes { oid } } }
    commits { totalCount }
    comments { totalCount }
""" + Identity
Fields = {
    "commits": "commit { oid message authors(first: 100) { totalCount nodes { user { id login } } } }",
    "comments": "url lastEditedAt body " + Identity,
}


def Api(Endpoint, Payload):
    Response = subprocess.run(
        ["gh", "api", Endpoint, "--input", "-"], input=json.dumps(Payload),
        capture_output=True, text=True, encoding="utf-8", timeout=45, check=True,
    )
    Result = json.loads(Response.stdout)
    if Result.get("errors"):
        raise RuntimeError("GitHub returned incomplete data")
    return Result


def Query(Number, Connection=None, Cursor=None):
    Owner, Name = os.environ["GITHUB_REPOSITORY"].split("/")
    Variables = {"owner": Owner, "name": Name, "number": Number}
    Arguments = "$owner:String!, $name:String!, $number:Int!"
    Selection = Snapshot
    if Connection:
        Variables["cursor"] = Cursor
        Arguments += ", $cursor:String"
        Selection = f"""
            headRefOid
            {Connection}(first:50, after:$cursor) {{
                totalCount pageInfo {{ hasNextPage endCursor }} nodes {{ {Fields[Connection]} }}
            }}
        """
    Document = f"""query({Arguments}) {{
        repository(owner:$owner, name:$name) {{ pullRequest(number:$number) {{ {Selection} }} }}
    }}"""
    return Api("graphql", {"query": Document, "variables": Variables})["data"]["repository"]["pullRequest"]


def Nodes(Load, Expected=None):
    Cursor = None
    Count = 0
    while True:
        Data = Load(Cursor)
        if Expected is None:
            Expected = Data["totalCount"]
        if Data["totalCount"] != Expected:
            raise RuntimeError("GitHub result count changed during verification")
        yield from Data["nodes"]
        Count += len(Data["nodes"])
        Info = Data["pageInfo"]
        if not Info["hasNextPage"]:
            break
        if not Data["nodes"] or not Info["endCursor"] or Info["endCursor"] == Cursor or Count >= Expected:
            raise RuntimeError("Invalid pagination")
        Cursor = Info["endCursor"]
    if Count != Expected:
        raise RuntimeError("Incomplete GitHub data")


def Pages(Number, Pull, Connection):
    def Load(Cursor):
        Page = Query(Number, Connection, Cursor)
        if Page["headRefOid"] != Pull["headRefOid"]:
            raise RuntimeError("Pull request changed during verification")
        return Page[Connection]

    return Nodes(Load, Pull[Connection]["totalCount"])


def CheckHead(Number, Head):
    # Status contexts are commit-scoped. Never let the last writer choose whose
    # acceptance counts when two PRs (including forks) point at the same SHA.
    Owner, Name = os.environ["GITHUB_REPOSITORY"].split("/")
    Document = """query($owner:String!, $name:String!, $cursor:String) {
        repository(owner:$owner, name:$name) {
            pullRequests(states:[OPEN], baseRefName:"main", first:100, after:$cursor) {
                totalCount pageInfo { hasNextPage endCursor } nodes { number headRefOid }
            }
        }
    }"""

    def Load(Cursor):
        return Api("graphql", {"query": Document, "variables": {
            "owner": Owner, "name": Name, "cursor": Cursor,
        }})["data"]["repository"]["pullRequests"]

    Seen = set()
    Matches = []
    for Pull in Nodes(Load):
        if Pull["number"] in Seen:
            raise RuntimeError("Duplicate PR in paginated data")
        Seen.add(Pull["number"])
        if Pull["headRefOid"] == Head:
            Matches.append(Pull["number"])
    if Number not in Matches:
        raise RuntimeError("Incomplete or stale open PR data")
    if len(Matches) != 1:
        raise RuntimeError("Multiple PRs share this head. Push a distinct commit and re-run verification.")


def Human(Actor):
    return (Actor and Actor.get("__typename", "User") == "User" and Actor.get("id")
            and Actor.get("login") and not Actor["login"].lower().endswith("[bot]"))


def Evaluate(Author, Commits, Comments):
    Required = {}
    Problems = []
    if Human(Author):
        Required[Author["id"]] = Author["login"]
    else:
        Problems.append("The PR author must be a linked human account.")

    Seen = set()
    for Node in Commits:
        Commit = Node["commit"]
        Oid = Commit["oid"]
        if Oid in Seen:
            raise RuntimeError("Duplicate commit in paginated data")
        Seen.add(Oid)
        Authors = Commit["authors"]
        # GitHub resolves both the primary author and Co-authored-by trailers.
        Trailers = re.findall(r"(?im)^[ \t]*Co-authored-by\s*:", Commit["message"])
        if len(Authors["nodes"]) != Authors["totalCount"] or Authors["totalCount"] < 1 + len(Trailers):
            Problems.append(f"Unresolved or incomplete author list on {Oid[:12]}.")
        for Entry in Authors["nodes"]:
            User = Entry["user"]
            if Human(User):
                Required[User["id"]] = User["login"]
            else:
                Problems.append(f"Unlinked or automated author on {Oid[:12]}.")
    if not Seen:
        Problems.append("No commits were available to verify.")

    Accepted = {}
    for Comment in Comments:
        Actor = Comment["author"]
        if (Human(Actor) and Actor["id"] in Required and Comment["lastEditedAt"] is None
                and " ".join(Comment["body"].split()) == Statement):
            Accepted[Actor["id"]] = Comment["url"]
    # Commit authorship can be attributed by email. Only the authenticated PR
    # author can put their own maintainer ID in scope for this exemption.
    Exempt = {MaintainerId} if Human(Author) and Author["id"] == MaintainerId else set()
    Missing = sorted(Login for Id, Login in Required.items()
                     if Id not in Accepted and Id not in Exempt)
    if Missing:
        Problems.append("Missing acceptance from " + ", ".join("@" + Login for Login in Missing))
    Evidence = [f"[@{Required[Id]}]({Url})" for Id, Url in Accepted.items()]
    return Problems, Evidence


def Status(Number, Sha, State, Description):
    Repo = os.environ["GITHUB_REPOSITORY"]
    Api(f"repos/{Repo}/statuses/{Sha}", {
        "context": Context, "state": State, "description": f"PR #{Number} | {Description}"[:140],
        "target_url": f"https://github.com/{Repo}/actions/runs/{os.environ['GITHUB_RUN_ID']}",
    })


def Retire(Number, Sha):
    # A delayed close or synchronize event must not revoke another PR's result.
    Owner, Name = os.environ["GITHUB_REPOSITORY"].split("/")
    Document = """query($owner:String!, $name:String!, $oid:GitObjectID!, $context:String!) {
        repository(owner:$owner, name:$name) {
            object(oid:$oid) { ... on Commit { status {
                context(name:$context) { state description creator { ... on Bot { databaseId } } }
            } } }
        }
    }"""
    Commit = Api("graphql", {"query": Document, "variables": {
        "owner": Owner, "name": Name, "oid": Sha, "context": Context,
    }})["data"]["repository"]["object"]
    Result = ((Commit or {}).get("status") or {}).get("context")
    if (Result and Result["state"] == "SUCCESS"
            and (Result["creator"] or {}).get("databaseId") == ActionsBotId
            and (Result["description"] or "").startswith(f"PR #{Number} | ")):
        Status(Number, Sha, "failure", "This commit is no longer the current head of this open PR.")


def Current(Number, Pull):
    Head = Pull["headRefOid"]
    for Attempt in range(10):
        if Pull["state"] != "OPEN" or Pull["baseRefName"] != "main" or Pull["headRefOid"] != Head:
            raise RuntimeError("Pull request changed while waiting for a test merge")
        if Pull["mergeable"] == "CONFLICTING":
            raise RuntimeError("Resolve conflicts first. GitHub cannot create a test merge.")
        Merge = Pull["potentialMergeCommit"]
        if Merge and Pull["mergeable"] == "MERGEABLE":
            Parents = [Parent["oid"] for Parent in Merge["parents"]["nodes"]]
            if Parents == [Pull["baseRefOid"], Pull["headRefOid"]]:
                return Pull
        if Attempt < 9:
            time.sleep(3)
            Pull = Query(Number)
    raise RuntimeError("No current test merge available. Re-run verification.")


def Verify(Number, Previous=None):
    Pull = Query(Number)
    Head = Pull["headRefOid"]
    if Pull["state"] == "MERGED":
        return
    if Pull["state"] != "OPEN" or Pull["baseRefName"] != "main":
        Retire(Number, Head)
        if Previous and Previous != Head:
            Retire(Number, Previous)
        return
    # A test-merge status alone did not satisfy the main ruleset on PR #66.
    # Invalidate the head first. Publish its success last, after the PR-specific result.
    Pending = "Checking contributor acceptance of policy v1.0"
    Merge = None
    try:
        Status(Number, Head, "pending", Pending)
        if Previous and Previous != Head:
            Retire(Number, Previous)
        Pull = Current(Number, Pull)
        Merge = Pull["potentialMergeCommit"]["oid"]
        Status(Number, Merge, "pending", Pending)
        Problems, Evidence = Evaluate(Pull["author"], Pages(Number, Pull, "commits"),
                                      Pages(Number, Pull, "comments"))
        CheckHead(Number, Head)
        if Query(Number) != Pull:
            raise RuntimeError("Pull request changed during verification")
        Link = f"https://github.com/{os.environ['GITHUB_REPOSITORY']}/blob/{Pull['baseRefOid']}/{Guide.as_posix()}#contribution-licensing"
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf-8") as Output:
            print(f"## PR #{Number} · [Contribution Licensing v1.0]({Link})\n", file=Output)
            print(f"Head {Head} · test merge {Merge} · {Pull['commits']['totalCount']} commits\n", file=Output)
            for Problem in Problems:
                print(f"- {Problem}", file=Output)
            if Evidence:
                print("\nAccepted by " + ", ".join(Evidence), file=Output)
            if Problems:
                print("\nPost this text alone in a new PR conversation comment.\n\n" + Statement, file=Output)
        State = "failure" if Problems else "success"
        Message = Problems[0] if Problems else f"Policy v1.0 verified for test merge {Merge}"
        Status(Number, Merge, State, Message)
        if not Problems and Query(Number) != Pull:
            raise RuntimeError("Pull request changed during publication")
        Status(Number, Head, State, Message)
    except Exception:
        Error = "Could not verify this PR. See the licensing workflow and re-run after correction."
        try:
            Status(Number, Head, "error", Error)
        finally:
            if Merge:
                Status(Number, Merge, "error", Error)
        raise
    if Problems:
        raise SystemExit("Contributor acceptance is incomplete. See the run summary.")


if __name__ == "__main__":
    Verify(int(sys.argv[1]), os.environ.get("PREVIOUS_HEAD"))
