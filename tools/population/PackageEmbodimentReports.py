"""Package explicit AI2A text evidence, never binaries, source trees or worker leases."""
from pathlib import Path
import argparse
import hashlib
import json
import subprocess
import zipfile

Root = Path(__file__).resolve().parents[2]
Documents = [
    'devdocs/CurrentArchitecture/AI2AEmbodiment.md',
    'devdocs/CurrentArchitecture/AI2ALuauAPI.md',
    'devdocs/CurrentArchitecture/AI2AStudioHandoff.md',
    'docs/adr/AI2A-embodiment-lifecycle.md',
    'devdocs/Validation/AI2AQualification.md',
    'devdocs/Validation/AI2ARuntimeQualification.md',
    'devdocs/Validation/AI2AIndependentReview.md',
    'devdocs/FutureArchitecture/AI2BNavigationScope.md',
    'devdocs/CurrentArchitecture/AI1PopulationFoundation.md',
    'devdocs/CurrentArchitecture/AI1LuauAPI.md',
    'devdocs/CurrentArchitecture/AI1StudioAndPersistenceContract.md',
    'devdocs/Validation/AI1ResumeSummary.md',
    'devdocs/Validation/AI1RuntimeResume.md',
    'devdocs/Validation/AI1ResumeIndependentReview.md',
]
Allowed = {'.md', '.json', '.jsonl', '.tsv', '.csv', '.txt', '.log'}


def ArchiveReports(Destination):
    Sources = [Root / Value for Value in Documents]
    Reports = Root / '.validation/ai2a-runtime/reports'
    Sources.extend(Value for Value in Reports.rglob('*') if Value.is_file() and Value.suffix.lower() in Allowed)
    Missing = [Value.relative_to(Root).as_posix() for Value in Sources if not Value.is_file()]
    if Missing:
        raise RuntimeError('Required report missing: ' + ', '.join(Missing))
    Secrets = []
    for Lease in (Root / '.validation').glob('*Lease.secret.json'):
        def Collect(Value):
            if isinstance(Value, dict):
                for Key, Item in Value.items():
                    if 'token' in Key.lower() and isinstance(Item, str) and len(Item) > 8:
                        Secrets.append(Item)
                    else:
                        Collect(Item)
            elif isinstance(Value, list):
                for Item in Value:
                    Collect(Item)
        Collect(json.loads(Lease.read_text(encoding='utf-8-sig')))
    Entries, Manifest = {}, []
    for Source in sorted(set(Sources)):
        Name = Source.relative_to(Root).as_posix().removeprefix('.validation/')
        if Source.suffix.lower() not in Allowed or 'secret' in Source.name.lower():
            raise RuntimeError('Non-report or private input rejected: ' + Name)
        Content = Source.read_bytes()
        Text = Content.decode('utf-16' if Content.startswith((b'\xff\xfe', b'\xfe\xff')) else 'utf-8-sig')
        if '\0' in Text or any(Secret in Text for Secret in Secrets):
            raise RuntimeError('Binary/private material rejected: ' + Name)
        Entries[Name] = Content
        Manifest.append(dict(Path=Name, Bytes=len(Content), SHA256=hashlib.sha256(Content).hexdigest()))
    Commit = subprocess.check_output(['git', '-C', str(Root), 'rev-parse', 'HEAD'], text=True).strip()
    Entries['Manifest.json'] = (json.dumps(dict(SchemaVersion=1, SourceCommit=Commit,
        QualifiedAI1Base='bb2e2564d', Scope='Reports only. Read AI2AQualification.md for verdict and limitations.',
        Files=Manifest), indent=2) + '\n').encode()
    Destination.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(Destination, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as Archive:
        for Name, Content in Entries.items():
            Archive.writestr(Name, Content)
    with zipfile.ZipFile(Destination) as Archive:
        assert Archive.testzip() is None and len(Archive.infolist()) == len(Entries)
        for Entry in Manifest:
            assert hashlib.sha256(Archive.read(Entry['Path'])).hexdigest() == Entry['SHA256']
    print(json.dumps(dict(Path=str(Destination), Files=len(Entries), Bytes=Destination.stat().st_size,
        SHA256=hashlib.sha256(Destination.read_bytes()).hexdigest())))


if __name__ == '__main__':
    Parser = argparse.ArgumentParser()
    Parser.add_argument('--output', type=Path, default=Root / '.validation/AI2AReports/AI2A-Reports-20261204.zip')
    ArchiveReports(Parser.parse_args().output.resolve())
