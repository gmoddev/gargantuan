"""Package explicit AI2B text reports with exact runtime-input equivalence."""
from pathlib import Path
import argparse
import hashlib
import json
import subprocess
import zipfile

Root=Path(__file__).resolve().parents[2]
Reports=Root/'.validation/ai2b-runtime/reports'
Documents=[
    'devdocs/CurrentArchitecture/AI2BNavigation.md',
    'devdocs/CurrentArchitecture/AI2BLuauAPI.md',
    'devdocs/CurrentArchitecture/AI2BStudioHandoff.md',
    'docs/adr/AI2B-resident-navigation.md',
    'devdocs/Validation/AI2BQualification.md',
    'devdocs/Validation/AI2BRuntimeMeasurements.md',
    'devdocs/Validation/AI2BImplementationReview.md',
    'devdocs/FutureArchitecture/AI2CNavigationScope.md',
    'devdocs/FutureArchitecture/AI2BNavigationScope.md',
    'devdocs/CurrentArchitecture/AI2AEmbodiment.md',
    'devdocs/CurrentArchitecture/AI2ALuauAPI.md',
    'devdocs/CurrentArchitecture/AI2AStudioHandoff.md',
    'devdocs/Validation/AI2AQualification.md',
    'devdocs/Validation/AI2ARuntimeQualification.md',
    'devdocs/Validation/AI2AIndependentReview.md',
    'devdocs/CurrentArchitecture/AI1PopulationFoundation.md',
    'devdocs/CurrentArchitecture/AI1LuauAPI.md',
    'devdocs/CurrentArchitecture/AI1StudioAndPersistenceContract.md',
    'devdocs/Validation/AI1ResumeSummary.md',
    'devdocs/Validation/AI1RuntimeResume.md',
    'devdocs/Validation/AI1ResumeIndependentReview.md',
]
Allowed={'.md','.json','.jsonl','.tsv','.csv','.txt','.log'}


def Git(*Arguments):
    return subprocess.check_output(['git','-C',str(Root),*Arguments],text=True).strip()


def RuntimeInput(PathName):
    return PathName=='CMakeLists.txt' or PathName.startswith(('cmake/','src/','include/','assets/','tests/','samples/'))


def VerifyRuntime():
    Input=sorted((Reports/'remote/Build').glob('inputs-*.json'))[-1]
    BuildResult=Input.with_name(Input.name.replace('inputs-','build-').replace('.json','.result.json'))
    BuildBytes=BuildResult.read_bytes()
    BuildText=BuildBytes.decode('utf-16' if BuildBytes.startswith((b'\xff\xfe',b'\xfe\xff')) else 'utf-8-sig')
    if json.loads(BuildText)['BuildExitCode']!=0:raise RuntimeError('Final build failed')
    Values=json.loads(Input.read_text(encoding='utf-8-sig'))
    Entries={V['Path']:V for V in Values['Files']}
    MatrixInput=Reports/'remote/Build/inputs-20261205052724.json'
    MatrixEntries={V['Path']:V for V in json.loads(MatrixInput.read_text(encoding='utf-8-sig'))['Files']}
    RuntimeChanges=[N for N,V in Entries.items() if RuntimeInput(N) and (N not in MatrixEntries or V['NewlineSHA256']!=MatrixEntries[N]['NewlineSHA256'])]
    if RuntimeChanges!=['tests/PopulationNavigationTests.cpp']:raise RuntimeError('Unexpected post-matrix runtime change: '+str(RuntimeChanges))
    Checked=[];Formatting=[]
    for Name,V in Entries.items():
        if not RuntimeInput(Name):continue
        Content=(Root/Name).read_bytes()
        Normalized=Content.replace(b'\r\n',b'\n') if b'\0' not in Content else Content
        if hashlib.sha256(Normalized).hexdigest()!=V['NewlineSHA256']:
            # One final diff-check cleanup removes a trailing space after '+'.
            # Verify its exact inverse against the retained compiled-input hash;
            # do not grant general whitespace/token equivalence to other changes.
            Line=b'    D.MetadataBytes=sizeof(Implementation)+State->Requests.size()*(sizeof(Implementation::RequestState)+4*sizeof(void*))+\n'
            if Name!='src/population/Navigation.cpp' or Normalized.count(Line)!=1 or hashlib.sha256(Normalized.replace(Line,Line[:-1]+b' \n')).hexdigest()!=V['NewlineSHA256']:
                raise RuntimeError('Runtime input changed since final build: '+Name)
            Formatting.append(dict(Path=Name,Change='Removed one trailing space after +; no token or line-number change',CompiledNewlineSHA256=V['NewlineSHA256'],DeliveredNewlineSHA256=hashlib.sha256(Normalized).hexdigest()))
        Checked.append(Name)
    for Name in Git('diff','--name-only','6e84b82bc','HEAD').splitlines():
        if RuntimeInput(Name) and Name not in Entries:raise RuntimeError('Unqualified runtime addition: '+Name)
    if Git('diff','HEAD','--name-only'):raise RuntimeError('Tracked working changes remain at packaging')
    Identity=json.loads((Reports/'FinalWorkerIdentity.json').read_text(encoding='utf-8-sig'))
    Seals={V['Path']:V['SHA256'].lower() for V in Identity['Files']}
    Corpus=Reports/'remote/Runtime/navigation-final-20261205053046/output-seal.json'
    Seal=json.loads(Corpus.read_text(encoding='utf-8-sig'))
    if Seal['Failures'] or not Seal['Unchanged'] or Seal['Cases']!=54:raise RuntimeError('Final corpus did not pass')
    if Seals['gargantuan_population_navigation_benchmark.exe']!=Seal['ExecutableSha256']['gargantuan_population_navigation_benchmark.exe'].lower():raise RuntimeError('Final corpus/binary mismatch')
    Result=dict(SourceCommit=Git('rev-parse','HEAD'),BuildManifest=Input.relative_to(Reports).as_posix(),
        OriginalBuildBase=Values['Revision'],NormalizedRuntimeInputs=len(Checked),RuntimeInputsMatchExceptRecordedFormatting=True,PostBuildFormatting=Formatting,
        TrackedWorkingChanges=0,NavigationCases=54,FinalBinaryMatchesCorpus=True,
        MatrixBuildManifest=MatrixInput.relative_to(Reports).as_posix(),PostMatrixRuntimeChanges=RuntimeChanges,
        Scope='Original base-plus-working-input build retained. Committed runtime bytes match its manifest after CRLF/LF normalization and the one exactly verified trailing-space cleanup. Documentation and offline report tools added after execution do not relabel build provenance.')
    (Reports/'FinalSourceVerification.json').write_text(json.dumps(Result,indent=2)+'\n',encoding='utf-8')


def ArchiveReports(Destination):
    VerifyRuntime()
    Sources=[Root/V for V in Documents]
    Sources.extend(V for V in Reports.rglob('*') if V.is_file() and V.suffix.lower() in Allowed)
    Missing=[str(V) for V in Sources if not V.is_file()]
    if Missing:raise RuntimeError('Required report missing: '+', '.join(Missing))
    Secrets=[]
    for Lease in (Root/'.validation').glob('*Lease.secret.json'):
        def Collect(Value):
            if isinstance(Value,dict):
                for Key,Item in Value.items():
                    if 'token' in Key.lower() and isinstance(Item,str) and len(Item)>8:Secrets.append(Item)
                    else:Collect(Item)
            elif isinstance(Value,list):
                for Item in Value:Collect(Item)
        Collect(json.loads(Lease.read_text(encoding='utf-8-sig')))
    Entries={};Manifest=[]
    for Source in sorted(set(Sources)):
        Name=Source.relative_to(Root).as_posix().removeprefix('.validation/')
        if Source.suffix.lower() not in Allowed or 'secret' in Source.name.lower():raise RuntimeError('Private/non-report input: '+Name)
        Content=Source.read_bytes()
        Text=Content.decode('utf-16' if Content.startswith((b'\xff\xfe',b'\xfe\xff')) else 'utf-8-sig')
        if '\0' in Text or any(Secret in Text for Secret in Secrets):raise RuntimeError('Binary/private material: '+Name)
        Entries[Name]=Content;Manifest.append(dict(Path=Name,Bytes=len(Content),SHA256=hashlib.sha256(Content).hexdigest()))
    Entries['Manifest.json']=(json.dumps(dict(SchemaVersion=1,SourceCommit=Git('rev-parse','HEAD'),
        QualifiedAI2ABase='6e84b82bc1e8ee367ac07a443875939c0fa46bee',QualifiedAI1Base='bb2e2564d',
        Scope='Reports only. Read AI2BQualification.md for exact verdict and limits. AI2B review is implementation review; historical independent reviews retain their original scope.',Files=Manifest),indent=2)+'\n').encode()
    Destination.parent.mkdir(parents=True,exist_ok=True)
    with zipfile.ZipFile(Destination,'w',zipfile.ZIP_DEFLATED,compresslevel=9) as Archive:
        for Name,Content in Entries.items():Archive.writestr(Name,Content)
    with zipfile.ZipFile(Destination) as Archive:
        if Archive.testzip() is not None or len(Archive.infolist())!=len(Entries):raise RuntimeError('Archive verification failed')
        for Entry in Manifest:
            if hashlib.sha256(Archive.read(Entry['Path'])).hexdigest()!=Entry['SHA256']:raise RuntimeError('Archived report hash mismatch')
    print(json.dumps(dict(Path=str(Destination),Files=len(Entries),Bytes=Destination.stat().st_size,SHA256=hashlib.sha256(Destination.read_bytes()).hexdigest())))


if __name__=='__main__':
    Parser=argparse.ArgumentParser();Parser.add_argument('--output',type=Path,required=True)
    ArchiveReports(Parser.parse_args().output.resolve())
