"""Replay a preserved Groundwork project with the candidate's resource diagnostics.

The protocol helper is supplied by --game-root; no canonical game files are edited.
The retained creator-Play setup disables the cloned application entry. Only the
terrain error report is enriched; geometry and admission inputs are unchanged.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import sys
import time

Parser=argparse.ArgumentParser(description=__doc__)
Parser.add_argument('--engine',type=Path,required=True)
Parser.add_argument('--fixture',type=Path,required=True)
Parser.add_argument('--game-root',type=Path,required=True)
Parser.add_argument('--output',type=Path,required=True)
Args=Parser.parse_args()
sys.path.insert(0,str(Args.game_root/'Tools'))
from EditorHost import EditorHost as ProtocolHost

class EditorHost(ProtocolHost):
    """Retain bounded opt-in native footprint lines outside protocol replies."""
    def __init__(self, Engine):
        super().__init__(Engine)
        self.Footprints = []

    def Read(self):
        try:
            for Line in self.Process.stdout:
                if Line.startswith('GARGANTUAN_EDITOR/1 '):
                    self.Replies.put(json.loads(Line[20:]))
                elif '[Terrain:RenderFootprint]' in Line and len(self.Footprints) < 16:
                    self.Footprints.append(Line.rstrip())
        finally:
            self.Replies.put(None)
Args.output.mkdir(parents=True,exist_ok=False)
Project=Args.output/'Project'
with EditorHost(Args.engine) as Host:
    Host.Call('CreateProject',Destination=Project.as_posix(),Name='Terrain resource diagnostic replay')
for Item in (Args.fixture/'.gargantuan').iterdir():
    if Item.name=='project.json': continue
    Target=Project/'.gargantuan'/Item.name
    if Item.is_dir(): shutil.copytree(Item,Target,dirs_exist_ok=True)
    else: shutil.copy2(Item,Target)
with EditorHost(Args.engine) as Host:
    Host.Call('OpenProject',Root=Project.as_posix())
    Objects=Host.Call('GetSnapshot')['Snapshot']['Objects']
    # Match the retained acquisition's public creator-Play setup. Its saved
    # scene still has this entry enabled; the old measurement disabled it only
    # in memory, because creator gameplay Play has no application SessionService.
    Application=next(Row['Id'] for Row in Objects if Row['Name']=='Application' and Row['ClassName']=='Folder')
    Entry=next(Row['Id'] for Row in Objects if Row.get('Parent')==Application and Row['ClassName']=='Script')
    Script=next(Row for Row in Host.Call('GetSchema')['Definitions'] if
                Row['Kind']=='Class' and Row['Namespace']=='Engine' and Row['Name']=='Script')
    Host.Call('SetProperty',Object=Entry,Property='Enabled',Value=dict(Type='Bool',Value=False),
        ClassSchemaId=Script['SchemaId'],ClassDefinitionVersion=Script['DefinitionVersion'],
        DeclaringClassSchemaId=Script['SchemaId'],DeclaringDefinitionVersion=Script['DefinitionVersion'])
    Natural=next(Row['Id'] for Row in Objects if Row['Name']=='NaturalTerrainManager' and Row['ClassName']=='ModuleScript')
    Current=Host.Call('GetScriptSource',Object=Natural)
    Source=Current['Source']
    Search='tostring(Receipt and Receipt.Status)'
    assert Source.count(Search)==1, 'Preserved fixture diagnostic hook no longer matches exactly once'
    Source=Source.replace(Search,'tostring(Receipt and Receipt.Status).." Resource="..tostring(Receipt and Receipt.Resource).." Diagnostic="..tostring(Receipt and Receipt.Diagnostic)',1)
    Host.Call('SetScriptSource',Object=Natural,Source=Source,ExpectedSourceVersion=Current['SourceVersion'])
    Host.Call('SaveProject')
    Launch=Host.Call('StartPlaySession',PersistenceMode='Persistent')
    Session=Launch['PlaySessionId']; Diagnostics=list(Launch.get('Diagnostics',[])); Started=time.monotonic()
    while time.monotonic()-Started<180:
        Current=Host.Call('PollPlayDiagnostics',PlaySessionId=Session).get('Diagnostics',[])
        Diagnostics+=Current
        for Row in Current:
            if '[Groundwork:' in Row.get('Message',''): print(Row['Message'],flush=True)
        if any('Resource=' in Row.get('Message','') or '[Groundwork:WorldV2] Ready' in Row.get('Message','') or Row.get('Severity')=='Error' for Row in Diagnostics): break
        time.sleep(.05)
    Host.Call('StopPlaySession',PlaySessionId=Session)
    # SDL's configured output may use stdout or stderr. Preserve the actual
    # bounded stderr tail before the existing helper closes its temporary log.
    Host.Log.seek(0, 2)
    NativeLogBytes = Host.Log.tell()
    Host.Log.seek(max(0, NativeLogBytes - 4 * 1024 * 1024))
    NativeLog = Host.Log.read()
    (Args.output/'NativeHostTail.log').write_bytes(NativeLog)
    Footprints = Host.Footprints + [Line for Line in NativeLog.decode('utf-8',errors='replace').splitlines()
        if '[Terrain:RenderFootprint]' in Line][:16]
Resources=sorted({Value for Row in Diagnostics
    for Value in re.findall(r'Resource=([A-Za-z][A-Za-z0-9]*)',Row.get('Message',''))
    if Value not in ('nil','None')})
ReadyMarkers=[Row['Message'] for Row in Diagnostics if '[Groundwork:WorldV2] Ready' in Row.get('Message','')]
Receipt=dict(Engine=str(Args.engine),EngineSHA256=hashlib.sha256(Args.engine.read_bytes()).hexdigest(),
    Fixture=str(Args.fixture),SourceSceneSHA256=hashlib.sha256((Args.fixture/'.gargantuan/project.instance.json').read_bytes()).hexdigest(),
    Seconds=time.monotonic()-Started,Diagnostics=Diagnostics,Resources=Resources,
    FootprintTelemetry=Footprints,NativeLogTotalBytes=NativeLogBytes,
    NativeLogTailSHA256=hashlib.sha256(NativeLog).hexdigest(),
    Outcome='ResourceDenialObserved' if Resources else 'NativeReady' if ReadyMarkers else 'NoSpecificResourceObserved',
    ReadyMarkers=ReadyMarkers,
    Scope='Actual preserved generator; application entry disabled through public authoring as in retained creator-Play acquisition, and cloned terrain diagnostic text enriched. No capacity increases or density changes.')
(Args.output/'Receipt.json').write_text(json.dumps(Receipt,indent=2))
if not Resources and not ReadyMarkers:
    raise RuntimeError('Neither resource-specific denial nor native readiness observed; inspect retained receipt rather than guessing a cause')
