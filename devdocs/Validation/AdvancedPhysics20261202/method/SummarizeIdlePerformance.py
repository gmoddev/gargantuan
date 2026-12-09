import json, pathlib, re, statistics
Root=pathlib.Path(r'E:\GargantuanPhysics\idle-performance')
Values={}
for Run in map(json.loads,(Root/'performance-runs.jsonl').read_text().splitlines()):
 for Line in pathlib.Path(Run['Raw']).read_text().splitlines():
  if Line.startswith('{'):
   Row=json.loads(Line)
   if 'Case' not in Row: continue
   Metric=Row.get('WorldStep',Row.get('Step'))
   if not Metric: continue
   Key=(Run['Case'],Row['Case'],Run['Profile'])
   Values.setdefault(Key,[]).append(Metric)
  elif Line.startswith('[Physics:Activation] '):
   Row=dict(re.findall(r'(\w+)=([^ ]+)',Line))
   Key=('activation',Row['mode']+'-'+Row['parts'],Run['Profile'])
   Values.setdefault(Key,[]).append({'P50Ms':float(Row['p50Ms']),'P95Ms':float(Row['p95Ms']),'P99Ms':float(Row['p99Ms']),'MaximumMs':float(Row['maxMs'])})
Rows=[]
for (Family,Case,Profile),Items in sorted(Values.items()):
 Rows.append({'Family':Family,'Case':Case,'Profile':Profile,'ReportedRuns':len(Items),**{Field:statistics.median(Item[Field] for Item in Items) for Field in ['P50Ms','P95Ms','P99Ms','MaximumMs']}})
Output={'Metric':'Median of each independent run-reported quantile; not a pooled percentile','Trials':3,'ActivationRepetitionsPerTrial':3,'Scope':'Local Windows Release, Ryzen9 5900X, matched compiler/options, shared workstation; not a universal budget','Rows':Rows}
(Root/'performance-summary.json').write_text(json.dumps(Output,indent=2)+'\n')
Selected=['dense-contacts','coincident-weld-assembly','hinge-slider-motors','Compare-4x4K-Synchronous','Compare-4x4K-Jobified','Multi-Mixed-Cloth-Rubber','assembly-heavy-512','anchored-disabled-touch-512']
for Case in Selected:
 for Row in Rows:
  if Row['Case']==Case:
   print(Case,Row['Profile'],'p50',round(Row['P50Ms'],4),'p95',round(Row['P95Ms'],4),'p99',round(Row['P99Ms'],4),'max',round(Row['MaximumMs'],4))

