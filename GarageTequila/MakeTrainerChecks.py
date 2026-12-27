import pathlib,struct,json
import sys
t=pathlib.Path(sys.argv[1])
b=(t/'VehiclePack/game_scarlett_master.exe').read_bytes()
h=struct.unpack_from('<I',b,60)[0];n=struct.unpack_from('<H',b,h+6)[0];s=h+24+struct.unpack_from('<H',b,h+20)[0]
spans=[struct.unpack_from('<III',b,s+40*i+12) for i in range(n)]
ns=json.loads((t/'profiles/natives.1.0.2.1.json').read_text())['natives']
with open('TrainerChecks.inc','w') as f:
 for x in ns:
  r=int(x['rva'],16)
  name=x['name'].split('::')[-1]
  if not name.replace('_','').isalnum():continue
  v,l,o=next((v,l,o) for v,l,o in spans if v<=r and r+16<=v+l)
  sig=2166136261
  for c in b[o+r-v:o+r-v+16]:sig=((sig^c)*16777619)&0xffffffff
  print('{%du,%du,"%s"},'%(r,sig,name),file=f)
