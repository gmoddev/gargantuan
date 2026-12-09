"""Compose the unchanged AI2A authored fixture with bounded navigation policy."""
from pathlib import Path
import importlib.util
import json
import sys
sys.dont_write_bytecode = True
Sample = Path(__file__).resolve().parent
Root = Sample.parent.parent
Spec = importlib.util.spec_from_file_location('EmbodimentDefinition',Sample.parent/'PopulationEmbodiment/RefreshScene.py')
Base = importlib.util.module_from_spec(Spec)
Spec.loader.exec_module(Base)

def BuildScene():
    Scene = Base.BuildScene()
    Scene['Name'] = 'PopulationNavigation'
    World = Scene['Children'][0]
    Driver = next(Value for Value in World['Children'] if Value['ClassName']=='Script')
    Driver['Name'] = 'PopulationNavigation'
    Driver['Properties']['Source']['String'] = (Sample/'Server.luau').read_text(encoding='utf-8')
    World['Children'].append(Base.Node('Part','NavigationWall',{'Anchored':{'Bool':True},'Size':{'Vector3':[2,8,16]},
        'CFrame':{'CFrame':[0,3.5,0,1,0,0,0,1,0,0,0,1]}}))
    Region = Base.Node('Folder','NavigationRegion')
    Region['Attributes'] = {'Origin':{'Type':'Vector3','Value':[-16,1.5,-16]},'Width':{'Type':'Double','Value':65},
        'Depth':{'Type':'Double','Value':65},'CellSize':{'Type':'Double','Value':1}}
    World['Children'].append(Region)
    Storage = next(Value for Value in Scene['Children'] if Value['ClassName']=='ReplicatedStorage')
    Assets = next(Value for Value in Storage['Children'] if Value['Name']=='PopulationAssets')
    Assets['Children'].append(Base.Node('ModuleScript','PopulationNavigation',{'Source':{'String':
        (Root/'assets/runtime/PopulationNavigation.luau').read_text(encoding='utf-8')}}))
    Counter = 0
    def Assign(Node):
        nonlocal Counter
        Counter += 1;Node['NodeId'] = Counter
        for Child in Node['Children']:Assign(Child)
    Assign(Scene)
    Character = next(Value for Value in Assets['Children'] if Value['Name']=='ResidentCharacter')
    Character['Properties']['RootPart']['InstanceReference'] = Character['Children'][0]['NodeId']
    return Scene

if __name__=='__main__':
    Target = Sample/'.gargantuan'
    Target.mkdir(exist_ok=True)
    (Target/'project.instance.json').write_text(json.dumps(BuildScene(),indent=2)+'\n',encoding='utf-8')
