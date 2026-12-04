import sys, json, numpy as np
from scipy.optimize import least_squares
from fit import err
fs=int(sys.argv[1]); nlist=[int(x) for x in sys.argv[2].split(',')]
fhi=min(20000,0.45*fs)
w=2*np.pi*np.geomspace(20,fhi,600)/fs
best=None
for n in nlist:
    for s in range(25):
        rng=np.random.default_rng(100+s)
        p0=np.concatenate([np.sort(rng.uniform(0,1,n)**0.5*0.99),np.sort(rng.uniform(0,1,n)**0.5*0.99)])
        f=lambda p: err(p,w,n)+np.pi/2
        try: r=least_squares(f,p0,bounds=(0.0,0.99999),xtol=1e-15,ftol=1e-15,max_nfev=2500)
        except Exception: continue
        e=np.degrees(np.max(np.abs(f(r.x))))
        if best is None or (n==best[0] and e<best[1]) or (n>best[0] and e<best[1]*0.7): best=(n,e,r.x.tolist())
    if best[1]<0.1: break
json.dump({"fs":fs,"n":best[0],"err":best[1],"x":best[2]},open(f"c_{fs}.json","w"))
print(fs,best[0],best[1])
