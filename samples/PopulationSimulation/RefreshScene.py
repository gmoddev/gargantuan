"""Rebuild this sample's authored scene; no engine or external packages required."""
from pathlib import Path
import json

SampleRoot = Path(__file__).resolve().parent
SchemaIds = {
    'DataModel': '5ed5470f622082d244a9379d906bbd16',
    'Workspace': '9ae26e41e446cbfed61d91dfcab22b12',
    'Folder': 'dfa3ba4ea6909035cee5b32930b48871',
    'Script': 'c77fa1af2c8ca9d2e04f3d523d8cd7de',
}

def Node(ClassName, Name, Attributes=None, Tags=None, Children=None, Properties=None):
    EncodedAttributes = {Key: {'Type': next(iter(Value)), 'Value': next(iter(Value.values()))}
                         for Key, Value in (Attributes or {}).items()}
    return dict(Name=Name, ClassName=ClassName, ClassSchemaId=SchemaIds[ClassName],
                ClassDefinitionVersion=1, Properties=Properties or {}, Attributes=EncodedAttributes,
                Extensions=[], CustomProperties=[], Tags=Tags or [], Children=Children or [])

def BuildScene():
    Zones = []
    for Index in range(4):
        Zones.append(Node('Folder', f'District{Index + 1}', {
            'ZoneKey': {'String': f'{Index + 1:016x}'}, 'Shape': {'String': 'Box'},
            'Position': {'Vector3': [Index * 20, 0, 0]}, 'HalfSize': {'Vector3': [12, 8, 12]},
        }, ['GameplayZone']))
    Zones.append(Node('Folder', 'ResidentTemplate', {'TemplateKey': {'String': '0000000000000001'}}, ['PopulationTemplate']))
    Zones.append(Node('Folder', 'Residents', {'GroupKey': {'String': '0000000000000001'}}, ['PopulationGroup']))
    Zones.append(Node('Folder', 'AuthoredResident', {
        'IndividualKey': {'String': '00000000000f4240'}, 'TemplateKey': {'String': '0000000000000001'},
        'GroupKey': {'String': '0000000000000001'}, 'Partition': {'Double': 0},
        'Fidelity': {'String': 'Dormant'}, 'LogicalPosition': {'Vector3': [0, 0, 0]},
    }, ['PopulationIndividual']))
    Definition = Node('Folder', 'SettlementPopulation', {
        'PopulationSchemaVersion': {'Double': 1}, 'PopulationKey': {'String': '0000000000000047'},
        'PopulationCount': {'Double': 1000},
        'DefaultTemplateKey': {'String': '0000000000000001'},
        'DefaultGroupKey': {'String': '0000000000000001'},
    }, ['PopulationDefinition'], Zones)
    Script = Node('Script', 'PopulationSimulation', Properties={'Source': {'String': (SampleRoot / 'Server.luau').read_text(encoding='utf-8')}})
    Root = Node('DataModel', 'PopulationSimulation', Children=[Node('Workspace', 'Workspace', Children=[Definition, Script])])
    Root['Version'] = 4
    return Root

if __name__ == '__main__':
    Destination = SampleRoot / '.gargantuan'
    Destination.mkdir(exist_ok=True)
    (Destination / 'project.instance.json').write_text(json.dumps(BuildScene(), indent=2) + '\n', encoding='utf-8')
