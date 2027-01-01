# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at http://mozilla.org/MPL/2.0/.

"""Use the producing CLI's receipt for independent validation after relocation."""
import json
import re


def ManifestPin(BuildLog):
    Receipts = [json.loads(Line) for Line in BuildLog.splitlines() if Line.startswith("{") and '"ManifestSha256"' in Line]
    if len(Receipts) != 1:
        raise ValueError("Expected exactly one package build receipt")
    Receipt = Receipts[0]
    Digest = Receipt.get("ManifestSha256")
    if Receipt.get("Ok") is not True or Receipt.get("ReleaseMode") != "Standard" or \
            not isinstance(Digest, str) or not re.fullmatch("[0-9a-f]{64}", Digest):
        raise ValueError("Missing Standard Release build digest")
    return ["--expected-manifest-sha256", Digest]
