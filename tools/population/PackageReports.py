"""Package original AI1 text evidence from an explicit private input closure."""
from pathlib import Path, PurePosixPath
import argparse
import hashlib
import json
import re
import stat
import zipfile

Root = Path(__file__).resolve().parents[2]
Documents = [
    'devdocs/CurrentArchitecture/AI1CapabilityReconciliation.md',
    'devdocs/CurrentArchitecture/AI1PopulationFoundation.md',
    'devdocs/CurrentArchitecture/AI1LuauAPI.md',
    'devdocs/CurrentArchitecture/AI1StudioAndPersistenceContract.md',
    'docs/adr/AI1-population-storage-and-service.md',
    'devdocs/FutureArchitecture/AI1ComparativeAssessment.md',
    'devdocs/Validation/AI1PopulationQualification.md',
    'devdocs/Validation/AI1StorageComparison.md',
    'devdocs/Validation/AI1IndependentReview.md',
    'devdocs/Validation/AI1RuntimeResume.md',
    'devdocs/Validation/AI1ResumeIndependentReview.md',
    'devdocs/Validation/AI1ResumeSummary.md',
    'tests/AI1NativeReceipt.json',
]
HistoricalRaw = [
    '.validation/population-native/benchmark-final.jsonl',
    '.validation/population-native/storage-luau.tsv',
    '.validation/population-native/release/PopulationFoundationTests-result.log',
    '.validation/population-native/asan/PopulationFoundationTests-result.log',
]
AllowedSuffixes = {'.md', '.json', '.jsonl', '.tsv', '.csv', '.txt', '.log'}


def Require(Value, Message):
    if not Value: raise RuntimeError('[Population:Reports] '+Message)


def NoLinks(File, Missing=False):
    Require(File.is_absolute() and '..' not in File.parts, 'Absolute ordinary path required')
    for Part in (File, *File.parents):
        try: Info = Part.lstat()
        except FileNotFoundError:
            Require(Missing, 'Required evidence input absent')
            continue
        Require(not stat.S_ISLNK(Info.st_mode) and not getattr(Info, 'st_file_attributes', 0) & 0x400,
                'Redirected evidence input/output refused')
    return File


def Safe(Name):
    Value = PurePosixPath(Name)
    Require(isinstance(Name, str) and Name and '\\' not in Name and ':' not in Name and
            not Value.is_absolute() and str(Value) == Name and '..' not in Value.parts and
            not any(ord(Character) < 32 for Character in Name), 'Unsafe report-relative path')
    return Name


def BuildArchive(Destination, EvidenceRoot, InputManifest, InputManifestSHA256):
    NoLinks(EvidenceRoot)
    Require(EvidenceRoot.is_dir(), 'Explicit original private evidence root required')
    NoLinks(InputManifest)
    Require(InputManifest.is_file() and InputManifest.stat().st_size <= 4*1024*1024, 'Original input manifest bound')
    Raw = InputManifest.read_bytes()
    Require(len(Raw) <= 4*1024*1024 and re.fullmatch('[a-f0-9]{64}', InputManifestSHA256) and
            hashlib.sha256(Raw).hexdigest() == InputManifestSHA256, 'Original evidence manifest digest differs')
    Inputs = json.loads(Raw)
    Require(set(Inputs) == {'Schema', 'SourceCommit', 'Files'} and Inputs['Schema'] == 'AI1OriginalReportInputs1' and
            re.fullmatch('[a-f0-9]{40}', Inputs['SourceCommit']) and isinstance(Inputs['Files'], dict),
            'Original source identity and exact input map required')
    Require(set(Documents+HistoricalRaw) <= set(Inputs['Files']) and 17 <= len(Inputs['Files']) <= 10000,
            'Required original documents/native receipt/raw reports omitted')
    PrivateTokens = []
    LeaseFile = EvidenceRoot/'.validation/AI1WorkerLease.secret.json'
    try: LeaseFile.lstat()
    except FileNotFoundError: LeasePresent = False
    else: LeasePresent = True
    if LeasePresent:
        LeaseRaw = NoLinks(LeaseFile).read_bytes()
        Require(len(LeaseRaw) <= 1024*1024, 'Private admission metadata bound')
        def CollectTokens(Value):
            if isinstance(Value, dict):
                for Key, Item in Value.items():
                    if 'token' in Key.lower() and isinstance(Item, str) and len(Item) > 8: PrivateTokens.append(Item)
                    else: CollectTokens(Item)
            elif isinstance(Value, list):
                for Item in Value: CollectTokens(Item)
        CollectTokens(json.loads(LeaseRaw.decode('utf-8-sig')))
    Entries, Manifest, Folded, Total = {}, [], set(), 0
    for Relative, Pin in sorted(Inputs['Files'].items()):
        Safe(Relative)
        Require(Relative in Documents+HistoricalRaw or Relative.startswith('.validation/population-runtime/reports/'),
                'Undeclared report role refused')
        Require(set(Pin) == {'Bytes', 'Sha256'} and isinstance(Pin['Bytes'], int) and
                0 <= Pin['Bytes'] <= 64*1024*1024 and re.fullmatch('[a-f0-9]{64}', Pin['Sha256']), 'Invalid input byte/hash pin')
        Source = NoLinks(EvidenceRoot/Relative)
        Require(Source.is_file() and Source.suffix.lower() in AllowedSuffixes and Source.stat().st_size == Pin['Bytes'],
                'Non-report or changed-size input refused')
        Content = Source.read_bytes()
        Total += len(Content)
        Require(Total <= 512*1024*1024 and hashlib.sha256(Content).hexdigest() == Pin['Sha256'], 'Original report byte/hash differs')
        Text = Content.decode('utf-16' if Content.startswith((b'\xff\xfe', b'\xfe\xff')) else 'utf-8-sig')
        Require('\0' not in Text, 'Non-text report input refused')
        Require(not any(Token in Text for Token in PrivateTokens), 'Private worker admission material detected')
        ArchivePath = Relative.removeprefix('.validation/')
        Require(ArchivePath.casefold() not in Folded and ArchivePath.casefold() != 'manifest.json', 'Aliased archive member refused')
        Folded.add(ArchivePath.casefold())
        Entries[ArchivePath] = Content
        Manifest.append(dict(Path=ArchivePath, Bytes=len(Content), Sha256=Pin['Sha256']))
    Entries['Manifest.json'] = (json.dumps(dict(SchemaVersion=1, SourceCommit=Inputs['SourceCommit'],
        OriginalInputManifestSHA256=InputManifestSHA256,
        Scope='Original private reports only. Source identity is supplied by the pinned original input manifest; no reconstructed public commit or new execution is inferred. Read AI1ResumeSummary.md for qualification limits.',
        Files=Manifest), indent=2)+'\n').encode()
    NoLinks(Destination, Missing=True)
    Require(not Destination.is_relative_to(EvidenceRoot) and not Destination.exists(), 'Fresh output outside original evidence required')
    Destination.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(Destination, 'x', compression=zipfile.ZIP_DEFLATED, compresslevel=9) as Archive:
        for Name, Content in Entries.items(): Archive.writestr(Name, Content)
    with zipfile.ZipFile(Destination) as Archive:
        Require(Archive.testzip() is None and len(Archive.infolist()) == len(Entries), 'Report ZIP integrity differs')
        for Entry in Manifest:
            Require(hashlib.sha256(Archive.read(Entry['Path'])).hexdigest() == Entry['Sha256'], 'Archived report hash differs')
    return dict(Path=str(Destination), Files=len(Entries), Bytes=Destination.stat().st_size,
                Sha256=hashlib.sha256(Destination.read_bytes()).hexdigest())


if __name__ == '__main__':
    Parser = argparse.ArgumentParser(description=__doc__)
    Parser.add_argument('--evidence-root', type=Path, required=True)
    Parser.add_argument('--input-manifest', type=Path, required=True)
    Parser.add_argument('--input-manifest-sha256', required=True)
    Parser.add_argument('--output', type=Path, default=Root/'.validation/AI1Reports/AI1-Reports-20261204.zip')
    Args = Parser.parse_args()
    print(json.dumps(BuildArchive(Args.output.absolute(), Args.evidence_root.absolute(), Args.input_manifest.absolute(), Args.input_manifest_sha256)))
