#!/usr/bin/env python3
"""Analyze actual V1 completed-cycle CSV; does not certify loss or correctness."""
import argparse,csv,json,collections
from pathlib import Path
p=argparse.ArgumentParser(); p.add_argument('csv',type=Path); p.add_argument('--out',type=Path,required=True); a=p.parse_args()
h=collections.Counter(); n=total=late=0; maximum=0
with a.csv.open(newline='') as f:
 for row in csv.DictReader(f):
  d=int(row['duration_ns']); n+=1
  if int(row['n'])!=n or d<0: raise ValueError('invalid row')
  total+=d; maximum=max(maximum,d); late+=d>=200000; h[d//10000]+=1
if not n: raise ValueError('empty CSV')
a.out.mkdir(parents=True,exist_ok=True)
for name in ['all','node01']:
 with (a.out/f'timing_hist_{name}.csv').open('w',newline='') as f:
  w=csv.writer(f); w.writerow(['lower_ns','upper_exclusive_ns','count']); w.writerows((k*10000,(k+1)*10000,v) for k,v in sorted(h.items()))
 import math
 width=800; height=300; keys=sorted(h); peak=max(math.log1p(v) for v in h.values()); step=700/len(keys)
 bars=''.join(f'<rect x="{50+i*step:.2f}" y="{250-200*math.log1p(h[k])/peak:.2f}" width="{max(.5,step-.5):.2f}" height="{200*math.log1p(h[k])/peak:.2f}" fill="#345b80"><title>{k*10} us: {h[k]}</title></rect>' for i,k in enumerate(keys))
 (a.out/f'timing_hist_{name}.svg').write_text(f'<svg xmlns="http://www.w3.org/2000/svg" width="800" height="300"><rect width="800" height="300" fill="white"/><text x="50" y="25">Completed cycles — log(count+1), occupied 10 us bins</text>{bars}<text x="50" y="280">{keys[0]*10} us to {keys[-1]*10} us (hover for bin)</text></svg>')
print(json.dumps(dict(completed=n,avg_ns=total/n,max_ns=maximum,late_ge_200us=late,loss_and_correctness='not verifiable from CSV')))
