import numpy as np
from scipy.optimize import least_squares, minimize
def phase(c, w):   # cascade of allpass sections (c - z^-2)/(1 - c z^-2), c = a^2
    z2 = np.exp(-2j*w)
    h = np.ones_like(w, dtype=complex)
    for ci in c: h *= (ci - z2)/(1 - ci*z2)
    return np.unwrap(np.angle(h))
def err(p, w, n):
    c1 = p[:n]**2 if False else p[:n]; c2 = p[n:]
    d = phase(c2, w) - w - phase(c1, w)    # path 2 has z^-1
    return d
def design(fs, flo, fhi, n, seed=0):
    w = 2*np.pi*np.geomspace(flo, fhi, 600)/fs
    best=None
    for s in range(6):
        rng=np.random.default_rng(s)
        # init like Niemitalo-ish: spread poles
        t = np.linspace(0.05,0.98,n)
        p0 = np.concatenate([np.sort(rng.uniform(0.02,0.99,n)), np.sort(rng.uniform(0.02,0.99,n))])
        # target: path2 - path1 = -pi/2  (sign checked later)
        f = lambda p: err(p,w,n)+np.pi/2
        r = least_squares(f, p0, bounds=(0.0,0.99999), xtol=1e-14, ftol=1e-14, max_nfev=4000)
        e = np.max(np.abs(f(r.x)))
        if best is None or e<best[0]: best=(e,r.x)
    return best
if __name__=="__main__":
    import sys
    for n in (6,7,8):
        e,x = design(48000, 20, 20000, n)
        print(n, np.degrees(e))
