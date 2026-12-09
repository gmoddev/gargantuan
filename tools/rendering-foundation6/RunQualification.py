"""Bounded native/GPU checks without windows, dialogs or active-project writes."""
from pathlib import Path
import argparse,ctypes,hashlib,json,os,subprocess,time

Parser=argparse.ArgumentParser()
Parser.add_argument('--build',required=True)
Parser.add_argument('--output',required=True)
Parser.add_argument('--case')
Parser.add_argument('--showcases',action='store_true',help='Also qualify native saved-place authoring, asset budgets and the officially staged runtime closure')
Parser.add_argument('--offline-packaging',action='store_true',help='Select the explicit offline package subset; does not qualify distributed or protected managed packages')
Args=Parser.parse_args()
if os.name=='nt':ctypes.windll.kernel32.SetErrorMode(0x8003)
Build,Output=map(Path,[Args.build,Args.output])
Output.mkdir(parents=True,exist_ok=False)
Cases=[
    ('Settings','gargantuan_player_settings_tests.exe',[],True),
    ('QualityOverlay','gargantuan_player_graphics_overlay_tests.exe',[],True),
    ('EffectsPublication','gargantuan_renderer_publication_tests.exe',['--rendering6-effects'],True),
    ('Foundation','gargantuan_foundation_tests.exe',[],True),
    ('Publication','gargantuan_renderer_publication_tests.exe',[],True),
    ('Gui','gargantuan_gui_foundation_tests.exe',[],True),
    ('Atmosphere','gargantuan_atmosphere_gpu_tests.exe',[str(Output/'Atmosphere')],False),
    ('Occlusion','gargantuan_screen_occlusion_gpu_tests.exe',[str(Output/'Occlusion')],False),
    ('PostProcessing','gargantuan_post_processing_gpu_tests.exe',[str(Output/'PostProcessing')],False),
    ('DepthOrdering','gargantuan_renderer_depth_tests.exe',['--opaque-ordering','--output='+str(Output/'DepthOrdering')],False),
    ('InstancingOrdering','gargantuan_renderer_depth_tests.exe',['--instancing-ordering','--output='+str(Output/'InstancingOrdering')],False),
    ('PrimitiveInstancing','gargantuan_renderer_depth_tests.exe',['--primitive-instancing'],False),
    ('Ibl','gargantuan_ibl_gpu_tests.exe',[str(Output/'Ibl')],False),
    ('ReflectionProbes','gargantuan_reflection_probe_gpu_tests.exe',[str(Output/'ReflectionProbes'),'--churn=64'],False),
    ('Shadows','gargantuan_shadow_foundation5_gpu_tests.exe',[str(Output/'Shadows')],False),
]
if Args.showcases:
    Cases[2:2]=[
        ('GasAuthoring','gargantuan_gas_authoring_tests.exe',[],True),
        ('AssetFoundation','gargantuan_asset_foundation_tests.exe',[],True),
        ('PackagingOffline'if Args.offline_packaging else'Packaging','gargantuan_packaging_tests.exe',['--offline']if Args.offline_packaging else[],True),
    ]
Rows=[]
for Name,Exe,Options,Headless in Cases:
    if Args.case and Name!=Args.case:continue
    Env=dict(os.environ,SDL_ASSERT='abort',SDL_AUDIODRIVER='dummy')
    if Headless:Env['SDL_VIDEODRIVER']='dummy'
    else:Env.pop('SDL_VIDEODRIVER',None)
    Start=time.monotonic()
    try:
        with (Output/(Name+'.log')).open('wb')as Log:
            Result=subprocess.run([str(Build/Exe),*Options],cwd=Build,env=Env,stdout=Log,stderr=subprocess.STDOUT,timeout=300,creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
        Row=dict(Case=Name,Exit=Result.returncode,Seconds=time.monotonic()-Start,Status='Pass'if Result.returncode==0 else'Fail',BinarySha256=hashlib.sha256((Build/Exe).read_bytes()).hexdigest())
    except subprocess.TimeoutExpired:
        Row=dict(Case=Name,Status='Timeout',Seconds=time.monotonic()-Start)
    Rows.append(Row)
    (Output/'Receipt.json').write_text(json.dumps(Rows,indent=2))
    print(json.dumps(Row),flush=True)
    if Row['Status']!='Pass':print((Output/(Name+'.log')).read_text(errors='replace')[-2400:],flush=True)
raise SystemExit(0 if Rows and all(Row['Status']=='Pass'for Row in Rows)else 1)
