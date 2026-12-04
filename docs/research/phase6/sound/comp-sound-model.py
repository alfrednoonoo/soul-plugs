# Soul Comp sound model (Phase 6 round 2, docs/research/phase6/sound/comp.md): feedback ratio and bass ripple.
import numpy as np
fs=48000.0
def coef(ms): s=ms*1e-3*fs; return 1-np.exp(-1/s) if s>0 else 1.0
def red(l,t,slope,knee):
    o=l-t; h=knee/2
    if o<=-h: return 0.0
    if o>=h: return slope*o
    x=o+h; return slope*x*x/(2*knee)
def run(x,thr=-20,ratio=4,knee=0.5,att=3,rel=200,rms=5,hold=0,feedback=False,auto=False,ratio_fb_fix=False):
    slope=1-1/ratio
    if feedback and ratio_fb_fix: slope=ratio-1   # static ratio = knob in feedback
    a,r,rf,c=coef(att),coef(rel),coef(rel/10),coef(rms)
    ms=0.0;env=0.0;slow=0.0;prev=0.0;hc=0;H=int(round(hold*1e-3*fs))
    y=np.empty_like(x);g=np.empty_like(x)
    for i,s in enumerate(x):
        d=prev if feedback else s
        ms+=c*(d*d-ms); L=10*np.log10(max(ms,1e-30))
        t=red(L,thr,slope,knee)
        if H>0:
            if t>=env: hc=H
            elif hc>0: hc-=1; y[i]=s*10**(-env/20); g[i]=env; prev=y[i]; continue
        if t>env: env+=a*(t-env)
        elif auto: env+=rf*(max(t,slow)-env)
        else: env+=r*(t-env)
        if auto: slow+=r*(t-slow)
        y[i]=s*10**(-env/20); g[i]=env; prev=y[i]
    return y,g
def thd(y,f):
    n=len(y)//2; seg=y[n:]; w=np.hanning(len(seg)); S=np.abs(np.fft.rfft(seg*w))
    k=lambda ff:int(round(ff*len(seg)/fs))
    def pk(ff): kk=k(ff); return S[kk-3:kk+4].max()
    h=[pk(f*m) for m in range(1,10)]
    return 20*np.log10(np.sqrt(sum(v*v for v in h[1:]))/h[0])
# 1. feedback effective ratio
for R in (2,4,10,1000):
    for fix in (False,True):
        for lvl in (-10,0):
            t=np.arange(int(fs*1.5))/fs; x=10**(lvl/20)*np.sqrt(2)*np.sin(2*np.pi*1000*t)
            y,g=run(x,thr=-30,ratio=R,att=1,rel=50,rms=20,feedback=True,ratio_fb_fix=fix)
            outL=lvl-g[-1]
            print(f"fb R={R:5} fix={fix!s:5} in={lvl:4} dBrms over={lvl+30:3} -> out over={outL+30:6.2f} eff ratio={(lvl+30)/(outL+30):5.2f}")
# 2. bass THD at defaults, 12 dB over threshold
for f in (50,100):
    t=np.arange(int(fs*2))/fs; x=0.5*np.sin(2*np.pi*f*t)
    for name,kw in [("defaults",{}),("RMS 20 ms",dict(rms=20)),("hold 20 ms",dict(hold=20)),("auto rel",dict(auto=True)),("att 10",dict(att=10))]:
        y,g=run(x,thr=-21,**kw)
        print(f"{f:3} Hz {name:11} GR {g[-1]:5.2f} dB  THD {thd(y,f):6.1f} dB")

# Hold against ripple, and the feedback fix at attack 0
for f in (40,50,100):
    t=np.arange(int(fs*2))/fs; x=0.5*np.sin(2*np.pi*f*t)
    for name,kw in [("defaults",{}),("hold 10",dict(hold=10)),("hold 16",dict(hold=16)),("auto",dict(auto=True)),("auto+hold 10",dict(auto=True,hold=10)),("auto+hold 16",dict(auto=True,hold=16))]:
        y,g=run(x,thr=-21,**kw)
        print(f"{f:3} Hz {name:13} THD {thd(y,f):7.1f} dB")
# feedback with fixed ratio: stability at attack 0, rms 0 (peak), at Off
t=np.arange(int(fs*0.5))/fs; x=0.5*np.sin(2*np.pi*1000*t)
for att,rms in ((0,0),(0.1,0),(0,5),(3,5)):
    y,g=run(x,thr=-30,ratio=10,att=att,rel=50,rms=rms,feedback=True,ratio_fb_fix=True)
    print(f"fb fix att={att} rms={rms}: GR last 100 samples min {g[-100:].min():8.2f} max {g[-100:].max():8.2f} finite={np.isfinite(y).all()}")
