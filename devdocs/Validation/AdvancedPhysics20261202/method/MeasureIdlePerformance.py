import hashlib, json, pathlib, subprocess, time
import argparse
Parser=argparse.ArgumentParser(description='Retained historical idle-performance method; explicit existing profile/output directories required.')
Parser.add_argument('--output',type=pathlib.Path,required=True)
Parser.add_argument('--baseline',type=pathlib.Path,required=True)
Parser.add_argument('--candidate',type=pathlib.Path,required=True)
Options=Parser.parse_args()
Root=Options.output
Profiles={'baseline':Options.baseline, 'candidate':Options.candidate}
Cases=[('foundation','gargantuan_physics_foundation_benchmark.exe',[]),('expansion','gargantuan_physics_expansion_benchmark.exe',[]),('activation','gargantuan_physics_activation_benchmark.exe',[]),('soft-compare','gargantuan_soft_body_physics_benchmark.exe',['--filter=Compare-4x4K','--warmup=5','--frames=30']),('soft-mixed','gargantuan_soft_body_physics_benchmark.exe',['--filter=Multi-Mixed-Cloth-Rubber','--warmup=5','--frames=30'])]
Rows=[]
with (Root/'performance-runs.jsonl').open('w',encoding='utf-8') as Out:
 for Trial in range(1,4):
  Order=['baseline','candidate'] if Trial%2 else ['candidate','baseline']
  for Profile in Order:
   for Case,Name,Args in Cases:
    Exe=Profiles[Profile]/Name
    Started=time.monotonic()
    Run=subprocess.run([str(Exe),*Args],capture_output=True,text=True)
    Raw=Root/f'perf-{Trial}-{Profile}-{Case}.log'
    Raw.write_text(Run.stdout+Run.stderr,encoding='utf-8')
    Row={'Trial':Trial,'Profile':Profile,'Case':Case,'BinarySHA256':hashlib.sha256(Exe.read_bytes()).hexdigest(),'Command':[str(Exe),*Args],'ExitCode':Run.returncode,'ElapsedSeconds':time.monotonic()-Started,'Raw':str(Raw)}
    Rows.append(Row); Out.write(json.dumps(Row)+'\n'); Out.flush()
    print(Trial,Profile,Case,'exit',Run.returncode,'elapsed',round(Row['ElapsedSeconds'],3),flush=True)
    if Run.returncode: raise SystemExit('Benchmark validation failed; raw evidence retained')
(Root/'performance-run-summary.json').write_text(json.dumps(Rows,indent=2)+'\n',encoding='utf-8')

