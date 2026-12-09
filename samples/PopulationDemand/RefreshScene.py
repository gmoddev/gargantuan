"""Extend the preserved AI2B Engine-authored fixture with bounded route demand."""
from pathlib import Path
import importlib.util
import json
import sys
sys.dont_write_bytecode=True
Sample=Path(__file__).resolve().parent
Root=Sample.parent.parent
Spec=importlib.util.spec_from_file_location('NavigationDefinition',Sample.parent/'PopulationNavigation/RefreshScene.py')
Base=importlib.util.module_from_spec(Spec);Spec.loader.exec_module(Base)

def BuildScene():
    Scene=Base.BuildScene();Scene['Name']='PopulationDemand'
    World=Scene['Children'][0]
    Driver=next(N for N in World['Children'] if N['ClassName']=='Script')
    Driver['Name']='PopulationDemand';Driver['Properties']['Source']['String']=(Sample/'Server.luau').read_text(encoding='utf-8')
    Storage=next(N for N in Scene['Children'] if N['ClassName']=='ReplicatedStorage')
    Assets=next(N for N in Storage['Children'] if N['Name']=='PopulationAssets')
    Assets['Children'].append(Base.Base.Node('ModuleScript','PopulationNavigationDemand',{'Source':{'String':(Root/'assets/runtime/PopulationNavigationDemand.luau').read_text(encoding='utf-8')}}))
    Counter=0
    def Assign(N):
        nonlocal Counter
        Counter+=1;N['NodeId']=Counter
        for C in N['Children']:Assign(C)
    Assign(Scene)
    Character=next(N for N in Assets['Children'] if N['Name']=='ResidentCharacter')
    Character['Properties']['RootPart']['InstanceReference']=Character['Children'][0]['NodeId']
    return Scene

if __name__=='__main__':
    Target=Sample/'.gargantuan';Target.mkdir(exist_ok=True)
    (Target/'project.instance.json').write_text(json.dumps(BuildScene(),indent=2)+'\n',encoding='utf-8')
