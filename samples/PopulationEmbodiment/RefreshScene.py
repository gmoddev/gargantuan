"""Compose the retained AI1 authored settlement with AI2A's physical definitions."""
from pathlib import Path
import importlib.util
import json
import sys

sys.dont_write_bytecode = True

SampleRoot = Path(__file__).resolve().parent
SourceRoot = SampleRoot.parent.parent
Specification = importlib.util.spec_from_file_location('PopulationDefinition', SampleRoot.parent / 'PopulationSimulation' / 'RefreshScene.py')
Definition = importlib.util.module_from_spec(Specification)
Specification.loader.exec_module(Definition)

def SchemaId(Name):
    def Hash(Value, Seed):
        for Byte in Value.encode('utf-8'):
            Seed = ((Seed ^ Byte) * 1099511628211) & ((1 << 64) - 1)
        return Seed
    Values = []
    for Domain, Seed in [('High', 14695981039346656037), ('Low', 1099511628211)]:
        Value = Hash(f'Gargantuan.SchemaId.Native.{Domain}.v1', Seed)
        Value = Hash('Engine', Value)
        Value = Hash('\0', Value)
        Values.append(Hash(Name, Value))
    return ''.join(f'{Value:016x}' for Value in Values)

def Node(ClassName, Name, Properties=None, Children=None):
    return dict(Name=Name, ClassName=ClassName, ClassSchemaId=SchemaId(ClassName), ClassDefinitionVersion=1,
                Properties=Properties or {}, Attributes={}, Extensions=[], CustomProperties=[], Tags=[], Children=Children or [])

def BuildScene():
    Root = Definition.BuildScene()
    Root['Name'] = 'PopulationEmbodiment'
    Root['Version'] = 5
    Workspace = Root['Children'][0]
    Workspace['Children'] = [Child for Child in Workspace['Children'] if Child['ClassName'] != 'Script']
    Floor = Node('Part', 'SettlementGround', {'Anchored': {'Bool': True}, 'Size': {'Vector3': [512, 1, 512]},
        'CFrame': {'CFrame': [0, -1, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1]}})
    Workspace['Children'].append(Floor)
    Template = Node('KinematicCharacter', 'ResidentCharacter', {'RootPart': {'InstanceReference': 2}}, [
        Node('Part', 'ResidentBody', {'Anchored': {'Bool': True}, 'CanCollide': {'Bool': False}, 'CanTouch': {'Bool': False},
            'Size': {'Vector3': [2, 4, 2]}, 'Color': {'Color3': [.35, .6, .85]}})])
    Modules = [Node('ModuleScript', Name, {'Source': {'String': (SourceRoot / 'assets' / 'runtime' / f'{Name}.luau').read_text(encoding='utf-8')}})
               for Name in ['PopulationLocomotion', 'PopulationEmbodimentPolicy']]
    Storage = next((Child for Child in Root['Children'] if Child['ClassName'] == 'ReplicatedStorage'), None)
    if Storage is None:
        Storage = Node('ReplicatedStorage', 'ReplicatedStorage')
        Root['Children'].append(Storage)
    Storage['Children'].append(Node('Folder', 'PopulationAssets', Children=[Template] + Modules))
    Workspace['Children'].append(Node('Script', 'PopulationEmbodiment', {'Source': {'String': (SampleRoot / 'Server.luau').read_text(encoding='utf-8')}}))
    NextId = 1
    def AssignIds(Value):
        nonlocal NextId
        Value['NodeId'] = NextId
        NextId += 1
        for Child in Value['Children']:
            AssignIds(Child)
    AssignIds(Root)
    Template['Properties']['RootPart']['InstanceReference'] = Template['Children'][0]['NodeId']
    return Root

if __name__ == '__main__':
    Destination = SampleRoot / '.gargantuan'
    Destination.mkdir(exist_ok=True)
    (Destination / 'project.instance.json').write_text(json.dumps(BuildScene(), indent=2) + '\n', encoding='utf-8')
