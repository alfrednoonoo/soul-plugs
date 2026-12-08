# Soul Sature design model (docs/phase6-design/sature.md). Run: python sature-model.py
# At 4x of 48 kHz, the curves of Saturation.h without ADAA (only the tone matters here), auto gain left out.
# Part 1: P6-SATURE-S1, the emphasis curve. Today: Tape's one-pole at 12 kHz, blended in from Drive 12 to 36 dB.
#   Candidates: a first-order high shelf E before the curve and its exact inverse after it (on `added`, so
#   the linear part never sees either), with the zero and pole of
#     A: 3 kHz, +12 dB (the review's)         B: IEC 15 ips, 35 us (4.55 kHz), pole at 20 kHz (+12.9 dB)
#     C: NAB 15 ips, 50 us (3.18 kHz), pole at 16 kHz (+14.0 dB)
# Part 2: P6-SATURE-S3, Tube's moving bias: H2 and H3 at a burst's start and in its sustain.
import numpy as np, math
fs=192000.0
def soft(u,a=1.0): r=u/a; return u/np.sqrt(1+r*r)
def tube(u): return np.where(u<0,soft(u,1.4),soft(u,1.0))
def iir1(x,b0,b1,a1):
    y=np.empty_like(x); xp=yp=0.0
    for i,v in enumerate(x): yp=b0*v+b1*xp-a1*yp; xp=v; y[i]=yp
    return y
def shelf_zp(fz,fp):
    # H(s) = (s/wz + 1) / (s/wp + 1), bilinear: gain 1 at DC, fp/fz at high frequencies
    wz,wp,K=2*np.pi*fz,2*np.pi*fp,2*fs
    b0,b1=K/wz+1,-K/wz+1; a0,a1=K/wp+1,-K/wp+1
    return b0/a0,b1/a0,a1/a0
def E(x,c,inv=False):
    b0,b1,a1=c
    return iir1(x,1/b0,a1/b0,b1/b0) if inv else iir1(x,b0,b1,a1)
CANDS={"A 3k +12":(3000,3000*10**(12/20)),"B IEC 35us":(1e6/(2*np.pi*35),20000),"C NAB 50us":(1e6/(2*np.pi*50),16000)}
def today(x,drive_db):
    d=10**(drive_db/20); y=soft(d*x)/d
    amt=np.clip((drive_db-12)/24,0,1); a=1-np.exp(-2*np.pi*12000/fs)
    lp=iir1(y,a,0.0,-(1-a))
    return y+amt*(lp-y)
def emph(x,drive_db,c):
    d=10**(drive_db/20); u=E(x,c); added=soft(d*u)/d-u
    return x+E(added,c,inv=True)
def level(y,f):
    n=len(y)//2; seg=y[n:]; t=np.arange(len(seg))/fs
    return 20*np.log10(abs(np.sum(seg*np.exp(-2j*np.pi*f*t))*2/len(seg))+1e-30)
def pink(n,rng):
    X=np.fft.rfft(rng.standard_normal(n)); f=np.fft.rfftfreq(n,1/fs); X[1:]/=np.sqrt(f[1:]); X[0]=0
    x=np.fft.irfft(X,n); return x/np.sqrt(np.mean(x*x))
def band(y,lo,hi):
    Y=np.abs(np.fft.rfft(y*np.hanning(len(y))))**2; f=np.fft.rfftfreq(len(y),1/fs)
    return 10*np.log10(Y[(f>=lo)&(f<hi)].sum())
def part1():
    print("Part 1a. Tones: output at the tone's frequency against the input (dB), 100 Hz / 1k / 10k / 15k")
    cs={k:shelf_zp(*v) for k,v in CANDS.items()}
    for drive,lvl in ((12,-40),(24,-40),(12,-18),(12,-6),(24,-6)):
        rows={"today":[]}; rows.update({k:[] for k in cs})
        for f in (100,1000,10000,15000):
            t=np.arange(int(fs*0.06))/fs; x=10**(lvl/20)*math.sqrt(2)*np.sin(2*np.pi*f*t)  # level as RMS dBFS
            rows["today"].append(level(today(x,drive),f)-level(x,f))
            for k,c in cs.items(): rows[k].append(level(emph(x,drive,c),f)-level(x,f))
        print(f"  Drive {drive}, {lvl} dBFS: "+" | ".join(f"{k} "+" ".join(f"{v:6.1f}" for v in r) for k,r in rows.items()))
    print("\nPart 1b. Pink noise: the 8-16 kHz band against 100-500 Hz, change from the input (dB): the top end's darkening")
    rng=np.random.default_rng(3); x0=pink(int(fs*0.5),rng)
    for drive in (6,12,24):
        out=[]
        for lvl in (-30,-18,-10):
            x=x0*10**(lvl/20); ref=band(x,8000,16000)-band(x,100,500)
            r=[band(today(x,drive),8000,16000)-band(today(x,drive),100,500)-ref]
            for c in cs.values():
                y=emph(x,drive,c); r.append(band(y,8000,16000)-band(y,100,500)-ref)
            out.append(f"{lvl} dBFS: today {r[0]:5.1f} A {r[1]:5.1f} B {r[2]:5.1f} C {r[3]:5.1f}")
        print(f"  Drive {drive:2}: "+" | ".join(out))
def part2():
    print("\nPart 2. Tube, Drive 12 dB: a 220 Hz note at -12 dBFS peak, 2 ms rise, 400 ms decay.")
    print("H2 and H3 against the fundamental (dB) in the first 20 ms and at 150-250 ms; bias shift at full Dynamic -0.4")
    t=np.arange(int(fs*0.4))/fs; env=np.minimum(t/0.002,1)*np.exp(-t/0.4)
    x=10**(-12/20)*env*np.sin(2*np.pi*220*t); d=10**(12/20); u=d*x
    def run(k):
        a,r=1-math.exp(-1/(0.005*fs)),1-math.exp(-1/(0.1*fs)); e=0.0; y=np.empty_like(u)
        for i,v in enumerate(u):
            av=abs(v); e+=(a if av>e else r)*(av-e)
            b=-k*e; y[i]=float(tube(v+b))-float(tube(b))
        return y/d
    def harm(y,t0,t1):
        seg=y[int(t0*fs):int(t1*fs)]; tt=np.arange(len(seg))/fs; w=np.hanning(len(seg))
        h=[abs(np.sum(seg*w*np.exp(-2j*np.pi*220*m*tt))) for m in (1,2,3)]
        return 20*np.log10(h[1]/h[0]),20*np.log10(h[2]/h[0])
    for k in (0.0,0.2,0.4):
        y=run(k); a=harm(y,0.0,0.02); b=harm(y,0.15,0.25)
        print(f"  shift {k:.1f}: start H2 {a[0]:6.1f} H3 {a[1]:6.1f} | sustain H2 {b[0]:6.1f} H3 {b[1]:6.1f}")
if __name__=="__main__":
    part1(); part2()
