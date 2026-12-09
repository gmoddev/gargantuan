"""Capture an isolated authored project through the supported EditorHost API.

Never saves the project. Use a task-owned copy, never an active authoring root.
Captures and all timings are native Engine output; timings include readback.
"""
from pathlib import Path
import argparse,base64,ctypes,hashlib,json,os,queue,secrets,subprocess,threading,time

BindingHarness='CaptureProject.py'
BindingRoles={'ProjectRoots': 'Directories'}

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
Parser.add_argument('--engine',required=True)
Parser.add_argument('--project',required=True)
Parser.add_argument('--cameras',required=True)
Parser.add_argument('--output',required=True)
Parser.add_argument('--candidate',action='store_true')
Parser.add_argument('--effects',default='off',choices=['off','bloom','ao','atmosphere','combined','low','ultra'])
Parser.add_argument('--without-sky',action='store_true')
Parser.add_argument('--frames',type=int,default=60)
Parser.add_argument('--motion',action='store_true')
Parser.add_argument("--machine-binding",type=Path,required=True)
Parser.add_argument("--machine-binding-sha256",required=True)
Args=Parser.parse_args()
Binding=ReadMachineBinding(Args.machine_binding,Args.machine_binding_sha256)
if not 1<=Args.frames<=300:raise ValueError('Capture frame count outside bounded range')
if os.name=='nt':ctypes.windll.kernel32.SetErrorMode(0x8003)
Engine,Project,Output=map(Path,[Args.engine,Args.project,Args.output])
if not any(Project.resolve().is_relative_to(Path(Root).resolve())for Root in Binding["ProjectRoots"]):
    raise RuntimeError('[Renderer:ProjectCapture] An isolated task-owned project is required')
Output.mkdir(parents=True,exist_ok=False)
Token=secrets.token_hex(16)
Responses=queue.Queue()
Environment=dict(os.environ,SDL_ASSERT='abort',SDL_AUDIODRIVER='dummy',GARGANTUAN_STUDIO_PLAY_DATA_ROOT=str(Output/'PlayData'))
Log=(Output/'Engine.stderr.log').open('xb')
Process=subprocess.Popen([str(Engine),'--editor-host','--editor-token',Token],cwd=Engine.parent,env=Environment,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=Log,encoding='utf-8',creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
def Read():
    try:
        for Line in Process.stdout:
            if Line.startswith('GARGANTUAN_EDITOR/1 '):Responses.put(json.loads(Line[20:]))
    finally:Responses.put(None)
threading.Thread(target=Read,daemon=True).start()
Sequence=0
def Call(Method,**Params):
    global Sequence
    Sequence+=1
    Process.stdin.write(json.dumps(dict(Version=1,RequestId=str(Sequence),SessionToken=Token,Method=Method,Params=Params),separators=(',',':'))+'\n')
    Process.stdin.flush()
    Reply=Responses.get(timeout=45)
    if not Reply or Reply.get('RequestId')!=str(Sequence):raise RuntimeError('[Renderer:ProjectCapture] Lost host response for '+Method)
    if not Reply['Ok']:raise RuntimeError('[Renderer:ProjectCapture] '+Method+': '+str(Reply['Error']))
    return Reply['Result']
def WriteFrame(Name,Frame):
    Pixels=base64.b64decode(Frame['Pixels'])
    if len(Pixels)!=Frame['Width']*Frame['Height']*3:raise RuntimeError('Invalid native frame byte count')
    File=Output/(Name+'.ppm')
    File.write_bytes(('P6\n%d %d\n255\n'%(Frame['Width'],Frame['Height'])).encode()+Pixels)
    return hashlib.sha256(Pixels).hexdigest()
try:
    Handshake=Call('Handshake')
    (Output/'Handshake.json').write_text(json.dumps(Handshake,indent=2))
    Call('OpenProject',Root=Project.as_posix())
    Snapshot=Call('GetSnapshot')['Snapshot']['Objects']
    Schema={Row['Name']:Row for Row in Call('GetSchema')['Definitions']if Row['Kind']=='Class'and Row['Namespace']=='Engine'}
    Lighting=next(Row['Id']for Row in Snapshot if Row['ClassName']=='Lighting')
    if Args.without_sky:
        for Row in Snapshot:
            if Row['ClassName']=='Sky'and Row.get('Parent')==Lighting:Call('DestroyInstance',Object=Row['Id'])
    def Set(Name,Type,Value):
        Definition=Schema['Lighting']
        Call('SetProperty',Object=Lighting,Property=Name,Value=dict(Type=Type,Value=Value),ClassSchemaId=Definition['SchemaId'],ClassDefinitionVersion=Definition['DefinitionVersion'],DeclaringClassSchemaId=Definition['SchemaId'],DeclaringDefinitionVersion=Definition['DefinitionVersion'])
    if Args.candidate:
        Combined=Args.effects in ['combined','low','ultra']
        Set('BloomEnabled','Bool',Combined or Args.effects=='bloom')
        Set('BloomIntensity','Float',.12)
        Set('AmbientOcclusionEnabled','Bool',Combined or Args.effects=='ao')
        Set('AmbientOcclusionRadius','Float',1.5)
        Set('AmbientOcclusionStrength','Float',.7)
        Set('ContactShadowsEnabled','Bool',Combined)
        Set('ContactShadowDistance','Float',.6)
        Set('AtmosphereEnabled','Bool',Combined or Args.effects=='atmosphere')
        Set('HeightFogDensity','Float',.001 if Combined else 0)
        Set('HeightFogFalloff','Float',.04)
        Set('HeightFogBase','Float',25)
        Set('ColorSaturation','Float',1.04 if Combined else 1)
        Set('ColorContrast','Float',1.02 if Combined else 1)
    Timing=[];Captures=[]
    Cameras=json.loads(Path(Args.cameras).read_bytes())
    for Index,Camera in enumerate(Cameras):
        Config=dict(Width=1024,Height=640)
        if Args.candidate:Config['EffectsQuality']=dict(RenderQuality='Low'if Args.effects=='low'else'Ultra'if Args.effects=='ultra'else'High')
        Call('ConfigureViewport',**Config)
        Call('SetViewportCamera',Position=Camera['Position'],Target=Camera['Target'],FieldOfView=Camera['FieldOfView'])
        for Warmup in range(12):Call('CaptureViewport')
        for Frame in range(Args.frames):
            Started=time.monotonic();Image=Call('CaptureViewport');Wall=time.monotonic()-Started
            State=Call('GetViewportPresentationState')
            Timing.append(dict(Camera=Index,Frame=Frame,CaptureWallMs=Wall*1000,Presentation=State))
        Captures.append(dict(Camera=Camera,PixelsSha256=WriteFrame(str(Index)+'-Still',Image)))
        print('[Renderer:ProjectCapture]',Index,Args.effects,flush=True)
    if Args.motion:
        Session=Call('StartPlaySession',LaunchMode='Gameplay',PersistenceMode='Disabled')['PlaySessionId']
        try:
            for Warmup in range(24):Call('CaptureViewport')
            for Index in range(36):
                WriteFrame('motion-%03d'%Index,Call('CaptureViewport'))
                time.sleep(1/30)
            (Output/'PlayDiagnostics.json').write_text(json.dumps(Call('PollPlayDiagnostics',PlaySessionId=Session),indent=2))
        finally:Call('StopPlaySession',PlaySessionId=Session)
    (Output/'Frames.json').write_text(json.dumps(Timing,indent=2))
    (Output/'Captures.json').write_text(json.dumps(Captures,indent=2))
    (Output/'Identity.json').write_text(json.dumps(dict(EngineSha256=hashlib.sha256(Engine.read_bytes()).hexdigest(),HarnessSha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),Project=str(Project),Candidate=Args.candidate,Effects=Args.effects,WithoutSky=Args.without_sky,TimingBoundary='serialized capture CPU submission + whole-frame readback + IPC; never isolated GPU execution'),indent=2))
finally:
    Process.stdin.close()
    try:Process.wait(timeout=10)
    except subprocess.TimeoutExpired:Process.kill();Process.wait(timeout=5)
    Log.close()
