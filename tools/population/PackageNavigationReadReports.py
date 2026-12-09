"""Package reports only; bind final committed runtime bytes to actual AI2D inputs."""
from pathlib import Path
import argparse
import hashlib
import json
import subprocess
import zipfile

Root=Path(__file__).resolve().parents[2]
Reports=Root/'.validation/ai2d-runtime/reports'
Documents=[
    'devdocs/CurrentArchitecture/AI2DLuauAPI.md',
    'devdocs/CurrentArchitecture/AI2DNavigationReads.md','devdocs/CurrentArchitecture/AI2DStudioHandoff.md',
    'docs/adr/AI2D-navigation-reads.md','devdocs/Validation/AI2DQualification.md',
    'devdocs/Validation/AI2DRuntimeMeasurements.md','devdocs/Validation/AI2DImplementationReview.md',
    'devdocs/FutureArchitecture/AI2ENavigationScope.md',
    'devdocs/CurrentArchitecture/AI2CRouteDemand.md','devdocs/CurrentArchitecture/AI2CLuauAPI.md',
    'devdocs/CurrentArchitecture/AI2CStudioHandoff.md','docs/adr/AI2C-route-demand.md',
    'devdocs/Validation/AI2CQualification.md','devdocs/Validation/AI2CRuntimeMeasurements.md',
    'devdocs/Validation/AI2CImplementationReview.md','devdocs/FutureArchitecture/AI2DNavigationScope.md',
    'devdocs/CurrentArchitecture/AI2BNavigation.md','devdocs/CurrentArchitecture/AI2BLuauAPI.md',
    'devdocs/CurrentArchitecture/AI2BStudioHandoff.md','devdocs/Validation/AI2BQualification.md',
    'devdocs/Validation/AI2BRuntimeMeasurements.md','devdocs/Validation/AI2BImplementationReview.md',
    'devdocs/FutureArchitecture/AI2CNavigationScope.md','docs/adr/AI2B-resident-navigation.md',
    'devdocs/CurrentArchitecture/AI2AEmbodiment.md','devdocs/CurrentArchitecture/AI2ALuauAPI.md',
    'devdocs/CurrentArchitecture/AI2AStudioHandoff.md','devdocs/Validation/AI2AQualification.md',
    'devdocs/Validation/AI2ARuntimeQualification.md','devdocs/Validation/AI2AIndependentReview.md',
    'devdocs/CurrentArchitecture/AI1PopulationFoundation.md','devdocs/CurrentArchitecture/AI1LuauAPI.md',
    'devdocs/CurrentArchitecture/AI1StudioAndPersistenceContract.md','devdocs/Validation/AI1ResumeSummary.md',
    'devdocs/Validation/AI1RuntimeResume.md','devdocs/Validation/AI1ResumeIndependentReview.md',
    'docs/invariants/Core.md',
]
Allowed={'.md','.json','.jsonl','.tsv','.csv','.txt','.log'}

def ReadJson(PathName):
    B=PathName.read_bytes();return json.loads(B.decode('utf-16' if B.startswith((b'\xff\xfe',b'\xfe\xff')) else 'utf-8-sig'))

def Git(*Args):return subprocess.check_output(['git','-C',str(Root),*Args],text=True).strip()

def RuntimeInput(Name):return Name=='CMakeLists.txt' or Name.startswith(('cmake/','src/','include/','assets/','tests/','samples/'))

def VerifyRuntime():
    Input=sorted((Reports/'remote/Build').glob('inputs-*.json'))[-1]
    Result=Input.with_name(Input.name.replace('inputs-','build-').replace('.json','.result.json'))
    if ReadJson(Result)['BuildExitCode']!=0:raise RuntimeError('Final native build failed')
    V=ReadJson(Input);Entries={E['Path']:E for E in V['Files']};Checked=0
    for Name,E in Entries.items():
        if not RuntimeInput(Name):continue
        B=(Root/Name).read_bytes();N=B.replace(b'\r\n',b'\n') if b'\0' not in B else B
        if hashlib.sha256(N).hexdigest()!=E['NewlineSHA256']:raise RuntimeError('Delivered runtime differs from final input: '+Name)
        Checked+=1
    for Name in Git('diff','--name-only','c9f7c1036','HEAD').splitlines():
        if RuntimeInput(Name) and Name not in Entries:raise RuntimeError('Unqualified runtime addition: '+Name)
    if Git('diff','HEAD','--name-only'):raise RuntimeError('Tracked working changes remain')
    Campaigns=[]
    for PathName in (Reports/'remote/Runtime').glob('reads-final-D1-*/output-seal.json'):
        Seal=ReadJson(PathName)
        if Seal['Cases']==109 and not Seal['Failures'] and Seal['Unchanged']:Campaigns.append(PathName)
    if len(Campaigns)!=1:raise RuntimeError('Expected exactly one completed final AI2D corpus')
    Seal=ReadJson(Campaigns[0]);Identity=ReadJson(Reports/'FinalWorkerIdentity.json')
    Hashes={E['Path']:E['SHA256'].lower() for E in Identity['Files']}
    if Hashes['gargantuan_population_demand_benchmark.exe']!=Seal['ExecutableSha256']['gargantuan_population_demand_benchmark.exe'].lower():raise RuntimeError('Final binary/corpus mismatch')
    Receipts=list(Campaigns[0].parent.glob('*.result.json'))
    if len(Receipts)!=109 or any(not ReadJson(P)['Accepted'] or ReadJson(P)['NativeBefore'] or ReadJson(P)['NativeAfter'] for P in Receipts):raise RuntimeError('Final accepted/census receipts incomplete')
    Expected={'reads':'gargantuan_population_navigation_read_tests.exe','demand':'gargantuan_population_demand_tests.exe','navigation':'gargantuan_population_navigation_tests.exe','population':'gargantuan_population_engine_tests.exe','embodiment':'gargantuan_population_embodiment_tests.exe','network':'gargantuan_population_embodiment_network_tests.exe','authored':'gargantuan_population_demand_authored_tests.exe','compiled-relocation':'gargantuan_population_demand_authored_tests.exe'}
    NativeReceipts=[]
    for Name,Executable in Expected.items():
        Found=[P for P in (Reports/'remote/Runtime').glob('reads-*/'+Name+'.result.json') if ReadJson(P)['Accepted'] and ReadJson(P)['ExecutableSha256'].lower()==Hashes[Executable]]
        if not Found:raise RuntimeError('Missing current native qualification: '+Name)
        NativeReceipts.append(Found[-1].relative_to(Reports).as_posix())
    Outcome=dict(SourceCommit=Git('rev-parse','HEAD'),OriginalBuildBase=V['Revision'],BuildManifest=Input.relative_to(Reports).as_posix(),
        NormalizedRuntimeInputs=Checked,RuntimeInputsMatch=True,TrackedWorkingChanges=0,FinalCases=109,
        FinalCorpus=Campaigns[0].parent.relative_to(Reports).as_posix(),NativeBoundaryReceipts=109,FinalBinaryMatchesCorpus=True,NativeQualifiedControls=8,
        NativeQualificationReceipts=NativeReceipts,
        Scope='Original base-plus-working-input build preserved; delivered runtime bytes match after CRLF/LF normalization. Source commit does not relabel earlier builds. The original failing read fixture and its cooldown-only successor retain separate identities. Earlier qualification evidence remains unchanged.')
    (Reports/'FinalSourceVerification.json').write_text(json.dumps(Outcome,indent=2)+'\n',encoding='utf-8')

def Archive(Destination):
    VerifyRuntime();Sources=[Root/P for P in Documents]
    Sources.extend(P for P in Reports.rglob('*') if P.is_file() and P.suffix.lower() in Allowed)
    if any(not P.is_file() for P in Sources):raise RuntimeError('Required report missing')
    Secrets=[]
    for P in (Root/'.validation').glob('*Lease.secret.json'):
        def Collect(V):
            if isinstance(V,dict):
                for K,X in V.items():
                    if 'token' in K.lower() and isinstance(X,str) and len(X)>8:Secrets.append(X)
                    else:Collect(X)
            elif isinstance(V,list):
                for X in V:Collect(X)
        Collect(ReadJson(P))
    Entries={};Manifest=[]
    for P in sorted(set(Sources)):
        Name=P.relative_to(Root).as_posix().removeprefix('.validation/')
        if P.suffix.lower() not in Allowed or 'secret' in P.name.lower():raise RuntimeError('Non-report/private file: '+Name)
        B=P.read_bytes();T=B.decode('utf-16' if B.startswith((b'\xff\xfe',b'\xfe\xff')) else 'utf-8-sig')
        if '\0' in T or any(S in T for S in Secrets):raise RuntimeError('Binary/private material: '+Name)
        Entries[Name]=B;Manifest.append(dict(Path=Name,Bytes=len(B),SHA256=hashlib.sha256(B).hexdigest()))
    Entries['Manifest.json']=(json.dumps(dict(SchemaVersion=1,SourceCommit=Git('rev-parse','HEAD'),Base='c9f7c1036fdf49ebc83a1cd43e4ea51a9de14b3d',
        Scope='Reports only. Read AI2DQualification.md. AI2D review is implementation review; baseline independent reviews retain original scope.',Files=Manifest),indent=2)+'\n').encode()
    Destination.parent.mkdir(parents=True,exist_ok=True)
    with zipfile.ZipFile(Destination,'w',zipfile.ZIP_DEFLATED,compresslevel=9) as Z:
        for Name,B in Entries.items():Z.writestr(Name,B)
    with zipfile.ZipFile(Destination) as Z:
        if Z.testzip() is not None or len(Z.infolist())!=len(Entries):raise RuntimeError('ZIP readback failed')
        for E in Manifest:
            if hashlib.sha256(Z.read(E['Path'])).hexdigest()!=E['SHA256']:raise RuntimeError('ZIP report hash mismatch')
    print(json.dumps(dict(Path=str(Destination),Files=len(Entries),Bytes=Destination.stat().st_size,SHA256=hashlib.sha256(Destination.read_bytes()).hexdigest())))

if __name__=='__main__':
    P=argparse.ArgumentParser();P.add_argument('--output',type=Path,required=True);Archive(P.parse_args().output.resolve())
