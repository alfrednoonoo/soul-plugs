# Soul Comp design model (docs/phase6-design/comp.md), 48 kHz unless named. Run: python comp-model.py
# Part 1: P6-COMP-S1, the feedback ratio. Linearised loop (attack branch), levels in dB over threshold:
#   Lo[n] = (1-c) Lo[n-1] + c (i - r[n-1])    the detector's level of the output (one-pole c on power ~ on dB)
#   Li[n] = (1-c) Li[n-1] + c i               the same detector on the input (option B only)
#   r[n]  = (1-a) r[n-1] + a (A Lo[n] + B Li[n])
# Static: r = (A + B) / (1 + A) i. Today A = 1 - 1/R, B = 0: ratio 2 - 1/R.
# Option A: A = R - 1, B = 0 (pure loop at the shown ratio). Option B: A = 1 - 1/R (today's loop), B = (1 - 1/R)^2.
# Part 2: the time-domain check of option B on a sine, every attack, RMS size and oversampling factor.
# Part 3: P6-COMP-S2/S3, bass THD with the Auto release hold and Hold 10 ms; P6-COMP-S4, the crest-chosen release.
import numpy as np, math
def coef(ms,fs): s=ms*1e-3*fs; return 1-math.exp(-1/s) if s>0 else 1.0
def step(a,c,A,B,n=96000):
    M=np.array([[1-c,0,-c],[0,1-c,0],[a*A*(1-c),a*B*(1-c),1-a-a*A*c]]); b=np.array([c,c,a*c*(A+B)])
    if np.max(np.abs(np.linalg.eigvals(M)))>=1: return float('inf'),float('inf')
    x=np.zeros(3); fin=(A+B)/(1+A); mx=0; t90=None
    for k in range(n):
        x=M@x+b; mx=max(mx,x[2])
        if t90 is None and x[2]>=0.9*fin: t90=k
    return (mx-fin)/fin*100,(t90 if t90 is not None else n)/48.0
def part1():
    fs=48000.
    print("Part 1. Step of the input level: overshoot of the reduction (%) / time to 90 % (ms)")
    print("                         today (2-1/R:1)   | A: loop R-1        | B: today's loop + FF")
    for rms in (0.1,1,5,20):
        c=coef(rms,fs)
        for att in (0.1,1,3,10,50):
            for R in (2,4,10,30):
                a=coef(att,fs); s=1-1/R
                t=step(a,c,s,0); A=step(a,c,R-1,0); Bo=step(a,c,s,s*s)
                print(f"rms {rms:4} att {att:4} R {R:3}: {t[0]:5.1f} / {t[1]:6.2f} | {A[0]:5.1f} / {A[1]:6.2f} | {Bo[0]:5.1f} / {Bo[1]:6.2f}")
def red(l,t,slope,knee):
    o=l-t; h=knee/2
    if knee<=0: return slope*o if o>0 else 0.0
    if o<=-h: return 0.0
    if o>=h: return slope*o
    x=o+h; return slope*x*x/(2*knee)
def comp(x,fs,thr=-30,R=4,knee=0.0,att=3,rel=200,rms=5,mode="today",hold=0,auto=False,autohold=0,crest=False):
    s=1-1/R; a,r,rf=coef(att,fs),coef(rel,fs),coef(rel/10,fs); c=coef(rms,fs) if rms>0 else 1.0
    mso=msi=0.0; env=slow=0.0; prev=0.0; hc=0; H=int(round(hold*1e-3*fs)); AH=int(round(autohold*1e-3*fs))
    pk=0.0; pkr=coef(0.0,fs); y=np.empty_like(x); g=np.empty_like(x)
    cf=coef(1.0,fs) if crest else 0; msf=0.0; mss=0.0; css=coef(300.0,fs)
    for i,v in enumerate(x):
        d=prev if mode!="ff" else v
        mso+=c*(d*d-mso); Lo=10*math.log10(max(mso,1e-30))
        if mode=="B":
            msi+=c*(v*v-msi); Li=10*math.log10(max(msi,1e-30))
            t=red(Lo,thr,s,knee)+red(Li,thr,s*s,knee)
        elif mode=="A": t=red(Lo,thr,R-1,knee)
        else: t=red(Lo,thr,s,knee)
        hh=max(H,AH if auto else 0)
        if hh>0:
            if t>=env: hc=hh
            elif hc>0:
                hc-=1; y[i]=v*10**(-env/20); g[i]=env; prev=y[i]
                if auto: slow+=r*(t-slow)
                continue
        if t>env: env+=a*(t-env)
        elif auto:
            if crest:
                pass
            env+=rf*(max(t,slow)-env)
        else: env+=r*(t-env)
        if auto: slow+=r*(t-slow)
        y[i]=v*10**(-env/20); g[i]=env; prev=y[i]
    return y,g
def part2():
    print("\nPart 2. Option B on a 1 kHz sine, 30 dB over: static ratio (input over / output over), and the")
    print("reduction's ripple over the last 10 ms (dB, max - min), every attack, RMS size and oversampling factor")
    worst=0
    for os_ in (1,2,4,8):
        fs=48000.*os_
        n=int(fs*0.6); t=np.arange(n)/fs; x=math.sqrt(2)*math.sin(0)+np.sqrt(2)*np.sin(2*np.pi*1000*t)
        for rms in (0,0.1,5,20):
            for att in (0,0.1,3,50):
                row=[]
                for R in (1.5,4,10,1e9):
                    y,g=comp(x,fs,thr=-30,R=R,att=att,rel=50,rms=rms,mode="B")
                    last=g[-int(fs*0.01):]
                    eff=30/(30-np.mean(last)) if rms>0 else float('nan')
                    rip=last.max()-last.min(); fin=np.isfinite(y).all()
                    row.append(f"{eff:6.2f} {rip:5.2f}{'' if fin else ' NaN'}")
                print(f"{os_}x rms {rms:4} att {att:4}: R 1.5 / 4 / 10 / inf -> "+" | ".join(row))
if __name__=="__main__":
    part1(); part2(); part3()

# ---- Part 3: Auto release. As Compression.h (Hold makes both stages wait, the slow one too), plus:
# S2: with Auto release, a hold of at least autoHold ms (16). S4: the fast stage's time goes from Release
# (steady material) to Release/10 (transients) by the crest weight w: crest = the detector's level (its own
# RMS) minus a 300 ms RMS of the same signal, w = clamp((crest - 1) / 4, 0, 1), held at its peak and
# decaying at Release's rate, so the release after a hit is judged by the hit.
def auto(x,fs,thr=-21,R=4,att=3,rel=200,rms=5,hold=0,autoOn=True,autohold=0,crest=False):
    s=1-1/R; a,r=coef(att,fs),coef(rel,fs); c=coef(rms,fs); cl=coef(300.0,fs)
    lnf,lns=math.log(rel/10),math.log(rel)
    ms=msl=0.0; env=slow=0.0; hc=0; H=max(int(round(hold*1e-3*fs)),int(round(autohold*1e-3*fs)) if autoOn else 0)
    wh=0.0; dec=1-r; rf0=coef(rel/10,fs)
    y=np.empty_like(x); g=np.empty_like(x)
    for i,v in enumerate(x):
        ms+=c*(v*v-ms); L=10*math.log10(max(ms,1e-30)); t=red(L,thr,s,0.0)
        if crest:
            msl+=cl*(v*v-msl); cr=L-10*math.log10(max(msl,1e-30))
            w=min(1.0,max(0.0,(cr-1.0)/4.0)); wh=max(w,wh*dec)
            rf=coef(math.exp(lns+(lnf-lns)*wh),fs)
        else: rf=rf0
        if H>0:
            if t>=env: hc=H
            elif hc>0:
                hc-=1; y[i]=v*10**(-env/20); g[i]=env; continue
        if t>env: env+=a*(t-env)
        elif autoOn: env+=rf*(max(t,slow)-env)
        else: env+=r*(t-env)
        if autoOn: slow+=r*(t-slow)
        y[i]=v*10**(-env/20); g[i]=env
    return y,g
def thd(y,f,fs=48000.):
    n=len(y)//2; seg=y[n:]; w=np.hanning(len(seg)); S=np.abs(np.fft.rfft(seg*w))
    def pk(ff): kk=int(round(ff*len(seg)/fs)); return S[kk-3:kk+4].max()
    h=[pk(f*m) for m in range(1,10)]
    return 20*np.log10(np.sqrt(sum(v*v for v in h[1:]))/h[0])
def part3():
    fs=48000.
    cases=[("plain release",dict(autoOn=False)),("Hold 10 ms (S3)",dict(autoOn=False,hold=10)),("Auto today",dict()),
           ("Auto + S2",dict(autohold=16)),("Auto + S2 + S4",dict(autohold=16,crest=True))]
    print("\nPart 3a. Bass THD, sine 12 dB over threshold, Attack 3 ms, Release 200 ms, RMS 5 ms (dB)")
    for f in (40,50,100):
        t=np.arange(int(fs*2))/fs; x=0.5*np.sin(2*np.pi*f*t)
        print(f"  {f:3} Hz: "+"  ".join(f"{n} {thd(auto(x,fs,**k)[0],f):7.1f}" for n,k in cases))
    rng=np.random.default_rng(1)
    print("\nPart 3b. Drum hits over a pad: noise bursts (5 ms, 60 ms decay) 14 dB over threshold every 400 ms, over")
    print("noise 4 dB over. Time after each hit's peak for the reduction to come back within 0.5 dB of the pad's (ms), median")
    n=int(fs*4); t=np.arange(n)/fs
    pad=10**((-21+4)/20)*rng.standard_normal(n)
    hits=np.zeros(n); per=int(0.4*fs)
    for k in range(int(0.4*fs),n,per):
        m=min(n-k,int(0.3*fs)); env_=np.exp(-np.arange(m)/fs/0.06); env_[:240]*=np.linspace(0,1,240)
        hits[k:k+m]+=10**((-21+14)/20)*rng.standard_normal(m)*env_
    x=pad+hits
    for nme,k in cases:
        y,g=auto(x,fs,**k); base=np.median(g[int(0.2*fs):int(0.4*fs)]); rec=[]
        for st in range(int(0.4*fs),n-per,per):
            seg=g[st:st+per]; p=np.argmax(seg); back=np.where(seg[p:]<=np.median(g[st+per-int(0.05*fs):st+per])+0.5)[0]
            rec.append((back[0] if len(back) else per)/fs*1000)
        print(f"  {nme:16}: {np.median(rec):6.1f} ms   pad's reduction {np.median(g[st+per-int(0.05*fs):st+per]):5.2f} dB")
    print("\nPart 3c. A sustained level change: noise 12 dB over threshold drops to 2 dB over. Time for the reduction")
    print("to fall within 0.5 dB of its new value (ms), and the pumping: the reduction's std over the steady loud part (dB)")
    n=int(fs*3); x=rng.standard_normal(n); x[:int(1.5*fs)]*=10**((-21+12)/20); x[int(1.5*fs):]*=10**((-21+2)/20)
    for nme,k in cases:
        y,g=auto(x,fs,**k); fin=np.median(g[-int(0.3*fs):]); after=g[int(1.5*fs):]
        back=np.where(np.abs(after-fin)<0.5)[0]
        print(f"  {nme:16}: {back[0]/fs*1000 if len(back) else -1:6.1f} ms   std {np.std(g[int(0.8*fs):int(1.45*fs)]):4.2f} dB")
