"""Matched native workload matrix; CPU/fence clocks never masquerade as GPU timestamps."""
from pathlib import Path
import argparse,csv,ctypes,hashlib,json,math,os,statistics,subprocess,time

BindingHarness='RunPerformance.py'
BindingRoles={'Python': 'Tool', 'LeaseTool': 'Tool'}

def ReadMachineBinding(File, ExpectedSHA256):
    File=Path(File).absolute()
    for Part in (File,*File.parents):
        Info=Part.lstat()
        if Part.is_symlink() or getattr(Info,'st_file_attributes',0)&0x400:
            raise RuntimeError('[Renderer:MachineBinding] Redirected binding input refused')
    if not File.is_file() or File.stat().st_size>1024*1024:
        raise RuntimeError('[Renderer:MachineBinding] Bounded regular binding required')
    Raw=File.read_bytes()
    if len(ExpectedSHA256)!=64 or any(Character not in '0123456789abcdef' for Character in ExpectedSHA256) or hashlib.sha256(Raw).hexdigest()!=ExpectedSHA256:
        raise RuntimeError('[Renderer:MachineBinding] Exact external binding digest required')
    Value=json.loads(Raw.decode('utf-8-sig'))
    if set(Value)!={'Schema','Harness','RootApproved','ReviewReason','OriginalProducerCommit','Roles'} or Value['Schema']!='Rendering6MachineBinding1' or Value['Harness']!=BindingHarness or Value['RootApproved'] is not True or not isinstance(Value['ReviewReason'],str) or not Value['ReviewReason'].strip():
        raise RuntimeError('[Renderer:MachineBinding] Explicit reviewed harness binding required')
    if not isinstance(Value['OriginalProducerCommit'],str) or len(Value['OriginalProducerCommit'])!=40 or any(Character not in '0123456789abcdef' for Character in Value['OriginalProducerCommit']) or set(Value['Roles'])!=set(BindingRoles):
        raise RuntimeError('[Renderer:MachineBinding] Exact source context and closed role set required')
    def Ordinary(Name,Directory):
        if not isinstance(Name,str):raise RuntimeError('[Renderer:MachineBinding] Explicit absolute role path required')
        Item=Path(Name)
        if not Item.is_absolute() or '..' in Item.parts:raise RuntimeError('[Renderer:MachineBinding] Noncanonical role path')
        for Part in (Item,*Item.parents):
            Info=Part.lstat()
            if Part.is_symlink() or getattr(Info,'st_file_attributes',0)&0x400:raise RuntimeError('[Renderer:MachineBinding] Redirected role path')
        if not (Item.is_dir() if Directory else Item.is_file()):raise RuntimeError('[Renderer:MachineBinding] Role path type differs')
        return Item
    for Role,Kind in BindingRoles.items():
        Pin=Value['Roles'][Role]
        if Kind=='Tool':
            if not isinstance(Pin,dict) or set(Pin)!={'Path','Sha256'} or not isinstance(Pin['Sha256'],str) or len(Pin['Sha256'])!=64 or any(Character not in '0123456789abcdef' for Character in Pin['Sha256']):
                raise RuntimeError('[Renderer:MachineBinding] Exact declared tool path/hash required')
            Item=Ordinary(Pin['Path'],False)
            if Item.stat().st_size>1024**3:
                raise RuntimeError('[Renderer:MachineBinding] Tool byte bound')
            with Item.open('rb') as Stream:Actual=hashlib.file_digest(Stream,'sha256').hexdigest()
            if Actual!=Pin['Sha256']:raise RuntimeError('[Renderer:MachineBinding] Declared tool bytes differ')
        elif Kind=='Directories':
            if not isinstance(Pin,list) or not 1<=len(Pin)<=16:raise RuntimeError('[Renderer:MachineBinding] Explicit bounded project roots required')
            Items=[Ordinary(Name,True) for Name in Pin]
            if len(set(Items))!=len(Items) or any(Item==Path(Item.anchor) for Item in Items):raise RuntimeError('[Renderer:MachineBinding] Aliased or drive project root refused')
        else:
            Item=Ordinary(Pin,True)
            if Item==Path(Item.anchor):raise RuntimeError('[Renderer:MachineBinding] Drive root is not an owned role')
    return Value['Roles']


Parser=argparse.ArgumentParser()
Parser.add_argument('--baseline',required=True)
Parser.add_argument('--candidate',required=True)
Parser.add_argument('--output',required=True)
Parser.add_argument('--chat-id',required=True)
Parser.add_argument('--frames',type=int,default=120)
Parser.add_argument("--machine-binding",type=Path,required=True)
Parser.add_argument("--machine-binding-sha256",required=True)
Args=Parser.parse_args()
Binding=ReadMachineBinding(Args.machine_binding,Args.machine_binding_sha256)
if not 30<=Args.frames<=600:raise ValueError('Frame count outside bounded measurement range')
if os.name=='nt':ctypes.windll.kernel32.SetErrorMode(0x8003)
Output=Path(Args.output);Output.mkdir(parents=True,exist_ok=False)
Baseline,Candidate=map(Path,[Args.baseline,Args.candidate])
Python=Binding['Python']['Path']
Lease=Binding['LeaseTool']['Path']
def Admission():
    Owner=json.loads(subprocess.run([Python,Lease,'status'],capture_output=True,check=True).stdout)
    if Owner.get('State')!='Held'or Owner.get('ChatId')!=Args.chat_id:
        raise RuntimeError('[Renderer:Performance] This chat does not hold the worker lease')
def Summary(Values):
    Values=sorted(Values)
    return dict(Mean=statistics.mean(Values),P50=statistics.median(Values),P95=Values[math.ceil(.95*len(Values))-1],P99=Values[math.ceil(.99*len(Values))-1],Maximum=max(Values))
Cases=[]
for Width,Height in [(1280,720),(1920,1080)]:
    # A/B/B/A for the serious disabled-feature comparison.
    for Repeat,Arm in enumerate(['Baseline','Candidate','Candidate','Baseline']):
        Cases.append((Arm,Width,Height,'off','outdoor',str(Repeat)))
    for Mode in ['bloom','grading','exposure','atmosphere','atmosphere-update','height-fog','ao','contacts','low','medium','combined','ultra']:
        Cases.append(('Candidate',Width,Height,Mode,'outdoor','0'))
    Cases.extend([('Baseline',Width,Height,'fxaa','outdoor','0'),('Candidate',Width,Height,'fxaa','outdoor','0'),('Candidate',Width,Height,'combined-fxaa','outdoor','0')])
    for Workload in ['interior','foliage']:
        for Arm,Mode in [('Baseline','off'),('Candidate','off'),('Candidate','ao'),('Candidate','combined'),('Candidate','low')]:
            Cases.append((Arm,Width,Height,Mode,Workload,'0'))
Rows=[]
for Arm,Width,Height,Mode,Workload,Repeat in Cases:
    Admission()
    Name=f'{Arm}-{Width}x{Height}-{Workload}-{Mode}-{Repeat}'
    Destination=Output/Name
    Exe=(Baseline if Arm=='Baseline'else Candidate)/'gargantuan_rendering_foundation6_gpu_tests.exe'
    Env=dict(os.environ,SDL_ASSERT='abort',SDL_AUDIODRIVER='dummy');Env.pop('SDL_VIDEODRIVER',None)
    Started=time.monotonic()
    with(Output/(Name+'.log')).open('wb')as Log:
        Result=subprocess.run([str(Exe),str(Destination),str(Width),str(Height),str(Args.frames),Mode,Workload],cwd=Exe.parent,env=Env,stdout=Log,stderr=subprocess.STDOUT,timeout=180,creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
    if Result.returncode:
        print((Output/(Name+'.log')).read_text(errors='replace')[-1800:],flush=True)
        raise RuntimeError('[Renderer:Performance] Failed '+Name)
    with(Destination/'frames.csv').open(newline='')as File:Samples=list(csv.DictReader(File))
    Metrics=dict(Line.split('=',1)for Line in(Destination/'metrics.txt').read_text().splitlines()if'='in Line)
    if len(Samples)!=Args.frames:raise RuntimeError('Incomplete frame sample count')
    if int(Metrics['AntialiasingPasses'])!=(Args.frames if Mode in ['fxaa','combined-fxaa']else 0):raise RuntimeError('Timed anti-aliasing policy did not execute as requested')
    Row=dict(Name=Name,Arm=Arm,Width=Width,Height=Height,Mode=Mode,Workload=Workload,Frames=len(Samples),Seconds=time.monotonic()-Started,BinarySha256=hashlib.sha256(Exe.read_bytes()).hexdigest(),PixelsSha256=hashlib.sha256((Destination/'still.ppm').read_bytes()).hexdigest(),Metrics=Metrics)
    for Column in ['WallMs','CpuProjectionNs','CpuRecordSubmitNs','FullFrameFenceWaitNs','CpuShadowRecordNs','CpuSkyRecordNs','CpuOpaqueRecordNs','CpuResolveRecordNs','Draws','ProcessPrivateBytes']:
        Row[Column]=Summary([float(Sample[Column])for Sample in Samples])
    Rows.append(Row);(Output/'Summary.json').write_text(json.dumps(Rows,indent=2))
    print(json.dumps(dict(Name=Name,FrameP50Ms=Row['WallMs']['P50'],FrameP95Ms=Row['WallMs']['P95'],PostBytes=Metrics.get('PostBytes',0),AoBytes=Metrics.get('AoBytes',0))),flush=True)
# Exact disabled-feature image preservation is checked separately for every static fixture.
Parity=[]
for Width,Height in [(1280,720),(1920,1080)]:
    for Workload in ['outdoor','interior','foliage']:
        A=next(Row for Row in Rows if Row['Arm']=='Baseline'and Row['Width']==Width and Row['Workload']==Workload)
        B=next(Row for Row in Rows if Row['Arm']=='Candidate'and Row['Width']==Width and Row['Workload']==Workload and Row['Mode']=='off')
        Parity.append(dict(Width=Width,Height=Height,Workload=Workload,ExactPixels=A['PixelsSha256']==B['PixelsSha256']))
(Output/'DisabledParity.json').write_text(json.dumps(Parity,indent=2))
(Output/'Methodology.json').write_text(json.dumps(dict(Frames=Args.frames,WarmupFrames=30,Resolutions=[[1280,720],[1920,1080]],DisabledComparison='A/B/B/A outdoor; matched A/B interior and foliage',GpuTimestampsAvailable=False,Timing='CPU preparation/recording/submission and serialized whole-frame fence-complete latency; no presentation/readback inside measured loop',Memory='sampled process private bytes plus renderer logical texel storage; no native GPU heap attribution',WorkloadScope='deterministic native renderer attribution fixtures; representative project captures are separate'),indent=2))
if not all(Row['ExactPixels']for Row in Parity):raise RuntimeError('[Renderer:Performance] Frozen-baseline disabled pixel mismatch')
print('[Renderer:Performance] Matrix complete; all disabled captures match frozen baseline exactly',flush=True)
