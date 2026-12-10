# Phase 6 step 4 (P6-CORE-3) model: docs/phase6-design/core.md, tests/ComplexFftTests.cpp and
# tests/UniformConvolverTests.cpp. Part 1: ComplexFft::performSplit's stages and RealFft's split
# packing in float32. Part 2: UniformConvolver and LinearCrossover2's kernels (MULTICOMP-S2).

import numpy as np
f32=np.float32

def build(order):
    size=1<<order; stages=[]; tw=[]
    length=size; stride=1
    while length>=2:
        if length==2:
            stages.append((2,stride,0)); break
        m=length//4; stages.append((length,stride,len(tw)))
        for power in (1,2,3):
            for part in (0,1):
                for p in range(m):
                    a=-2*np.pi*power*p/length
                    tw.append(np.cos(a) if part==0 else np.sin(a))
        stride*=4; length//=4
    return stages,np.array(tw,dtype=f32)

def r4(xr,xi,m,s,t):
    yr=np.zeros_like(xr); yi=np.zeros_like(xi)
    for p in range(m):
        w1r,w1i,w2r,w2i,w3r,w3i=t[p],t[m+p],t[2*m+p],t[3*m+p],t[4*m+p],t[5*m+p]
        q=np.arange(s)
        i0=s*p+q;i1=s*(p+m)+q;i2=s*(p+2*m)+q;i3=s*(p+3*m)+q
        apcr=xr[i0]+xr[i2];apci=xi[i0]+xi[i2];amcr=xr[i0]-xr[i2];amci=xi[i0]-xi[i2]
        bpdr=xr[i1]+xr[i3];bpdi=xi[i1]+xi[i3];bmdr=xr[i1]-xr[i3];bmdi=xi[i1]-xi[i3]
        t1r=amcr+bmdi;t1i=amci-bmdr;t2r=apcr-bpdr;t2i=apci-bpdi;t3r=amcr-bmdi;t3i=amci+bmdr
        o=s*4*p+q
        yr[o]=apcr+bpdr;yi[o]=apci+bpdi
        yr[o+s]=w1r*t1r-w1i*t1i;yi[o+s]=w1r*t1i+w1i*t1r
        yr[o+2*s]=w2r*t2r-w2i*t2i;yi[o+2*s]=w2r*t2i+w2i*t2r
        yr[o+3*s]=w3r*t3r-w3i*t3i;yi[o+3*s]=w3r*t3i+w3i*t3r
    return yr,yi

def r2(xr,xi,s):
    yr=np.zeros_like(xr); yi=np.zeros_like(xi)
    yr[:s]=xr[:s]+xr[s:2*s]; yi[:s]=xi[:s]+xi[s:2*s]
    yr[s:2*s]=xr[:s]-xr[s:2*s]; yi[s:2*s]=xi[:s]-xi[s:2*s]
    return yr,yi

def split(re,im,order,inverse):
    if order==0: return re.copy(),im.copy()
    stages,t=build(order)
    sr,si=(im,re) if inverse else (re,im)
    for (length,stride,off) in stages:
        if length==2: sr,si=r2(sr,si,stride)
        else: sr,si=r4(sr,si,length//4,stride,t[off:])
    return (si,sr) if inverse else (sr,si)

rng=np.random.default_rng(1)
for order in range(0,17):
    n=1<<order
    x=(rng.uniform(-1,1,n)+1j*rng.uniform(-1,1,n))
    re=x.real.astype(f32); im=x.imag.astype(f32)
    for inv in (False,True):
        yr,yi=split(re,im,order,inv)
        ref=np.fft.ifft(re.astype(np.float64)+1j*im)*n if inv else np.fft.fft(re.astype(np.float64)+1j*im)
        err=np.max(np.abs(yr+1j*yi.astype(np.float64)-ref)); big=np.max(np.abs(ref))
        assert err<=1e-5*big,(order,inv,err/big)
    fr,fi=split(re,im,order,False); br,bi=split(fr,fi,order,True)
    rel=np.sqrt(np.sum((br/n-re)**2+(bi/n-im)**2)/np.sum(re.astype(float)**2+im.astype(float)**2))
    print(f"order {order:2d}: fwd/inv max rel {err/big:.2e}, round trip rms {rel:.2e}")
    assert rel<=1e-6

# RealFft split packing (scalar formulas) on top of the modelled half-size transform.
for order in range(2,17):
    n=1<<order; half=n//2
    x=rng.uniform(-1,1,n).astype(f32)
    k=np.arange(half+1); cos=np.cos(2*np.pi*k/n).astype(f32); sin=np.sin(2*np.pi*k/n).astype(f32)
    zr,zi=split(x[0::2].copy(),x[1::2].copy(),order-1,False)
    re=np.zeros(half+1,f32); im=np.zeros(half+1,f32)
    re[0]=zr[0]+zi[0]; re[half]=zr[0]-zi[0]
    for kk in range(1,half):
        azr,azi=zr[kk],zi[kk]; wr=zr[half-kk]; wi=-zi[half-kk]
        er=f32(.5)*(azr+wr); ei=f32(.5)*(azi+wi); orr=f32(.5)*(azi-wi); oi=-(f32(.5)*(azr-wr))
        c=cos[kk]; sn=-sin[kk]
        re[kk]=er+c*orr-sn*oi; im[kk]=ei+c*oi+sn*orr
    ref=np.fft.rfft(x.astype(float))
    err=np.max(np.abs(re+1j*im.astype(float)-ref)); big=np.max(np.abs(ref))
    assert err<=1e-5*big,(order,err/big)
    # inverse
    pr=np.zeros(half,f32); pi=np.zeros(half,f32)
    pr[0]=re[0]+re[half]; pi[0]=re[0]-re[half]
    for kk in range(1,half):
        xr,xi=re[kk],im[kk]; yr=re[half-kk]; yi=-im[half-kk]
        ar=xr+yr; ai=xi+yi; dr=xr-yr; di=xi-yi; c=cos[kk]; sn=sin[kk]
        br=c*dr-sn*di; bi=c*di+sn*dr
        pr[kk]=ar-bi; pi[kk]=ai+br
    qr,qi=split(pr,pi,order-1,True)
    back=np.empty(n,f32); back[0::2]=qr; back[1::2]=qi
    d=back.astype(float)/n-x
    rel=np.sqrt(np.sum(d*d)/np.sum(x.astype(float)**2))
    print(f"real order {order:2d}: fwd max rel {err/big:.2e}, round trip rms {rel:.2e}, max {np.max(np.abs(d)):.2e}")
    assert rel<=1e-6 and np.max(np.abs(d))<=1e-5
print("ok")

# ---- Part 2 ----
import numpy as np
f32=np.float32
print("numpy rfft float32 out dtype:", np.fft.rfft(np.zeros(8,f32)).dtype)
P=512; D=8; N=2*P
rng=np.random.default_rng(7)

def kernelSpectra(h):
    out=[]
    for p in range(D):
        seg=np.zeros(N,f32); part=h[p*P:(p+1)*P]; seg[:len(part)]=part
        out.append(None if not seg.any() else (np.fft.rfft(seg)*f32(1/N)).astype(np.complex64))
    return out

def run(x,h):
    H=kernelSpectra(h); fdl=[np.zeros(P+1,np.complex64) for _ in range(D)]
    win=np.zeros(N,f32); y=np.zeros(len(x),f32); buf=np.zeros(P,f32)
    for t in range(len(x)//P):
        y[t*P:(t+1)*P]=buf
        win[P:]=x[t*P:(t+1)*P]
        fdl=[np.fft.rfft(win).astype(np.complex64)]+fdl[:-1]
        win[:P]=win[P:]
        acc=np.zeros(P+1,np.complex64)
        for p in range(D-1,-1,-1):
            if H[p] is not None: acc+=fdl[p]*H[p]
        buf=(np.fft.irfft(acc)*N).astype(f32)[P:]
    return y

x=rng.uniform(-1,1,30*P).astype(f32)
for label,h in (("dense",(rng.standard_normal(D*P-100)*np.exp(-np.arange(D*P-100)/800)).astype(f32)),
                ("centred short",np.concatenate([np.zeros(2047-52),np.hanning(105)*0.3,np.zeros(2047-52)]).astype(f32))):
    y=run(x,h)
    ref=np.convolve(x.astype(float),h.astype(float))[:len(x)-P]
    err=y[P:].astype(float)-ref
    print(f"{label}: error {20*np.log10(np.sqrt(np.mean(err**2))/np.sqrt(np.mean(ref**2))):.1f} dB (limit -120)")

# The crossover kernels (S2 lengths): band error relative to the input
fs=48000.0
def lengthFor(fc,cap=4095):
    A=10.06/0.1102+8.7; n=int(np.ceil((A-8)/(2.285*2*np.pi*0.5*fc/fs)))+1; return min(cap,n|1)
print("lengths:",{fc:lengthFor(fc) for fc in (120,1200,6000)})
def low(fc,n,L=4095):
    C=(L-1)//2; half=(n-1)//2; m=np.arange(-half,half+1)
    h=2*fc/fs*np.sinc(2*fc/fs*m)*np.kaiser(n,10.06); h/=h.sum(); out=np.zeros(L); out[C-half:C+half+1]=h; return out
lows=[low(fc,lengthFor(fc)) for fc in (120,1200,6000)]
bandsK=[lows[0],lows[1]-lows[0],lows[2]-lows[1]]
parts=[sum(1 for p in range(D) if np.any(b[p*P:(p+1)*P]!=0)) for b in bandsK]
print("partitions per convolved band:",parts,"total",sum(parts),"of",4*D)
ys=[run(x,b.astype(f32)) for b in bandsK]
d=np.zeros(len(x)); d[P+2047:]=x[:len(x)-P-2047]
last=d-sum(y.astype(float) for y in ys)
exact=[np.convolve(x.astype(float),b)[:len(x)-P] for b in bandsK]
rmsx=np.sqrt(np.mean(x.astype(float)**2))
for i,(y,e) in enumerate(zip(ys,exact)):
    print(f"band {i}: {20*np.log10(np.sqrt(np.mean((y[P:]-e)**2))/rmsx):.1f} dB of the input")
lastExact=d[P:]-sum(exact)
print(f"last band by subtraction: {20*np.log10(np.sqrt(np.mean((last[P:]-lastExact)**2))/rmsx):.1f} dB of the input")

# ---- Part 3: EQ revision 1 (LinearPhase2) against revision 0 (LinearPhase) ----
# tests/EqP6Tests.cpp measures the worst sample difference against the reference's peak. Old: each
# partition's product in float32, the sum inverse-transformed and scaled by 1/(2P); M/S as
# (L+R) * hM and (L-R) * hS, then (m +- s) / 2. New: kernels scaled by 1/(2P) at design, L and R
# through a = (hM + hS) / 2 and b = (hM - hS) / 2, two pairs per output, oldest partition first.
def eqFir(length, gains):
    k=np.arange(length//2+1); spectrum=gains(k/length)
    h=np.fft.irfft(spectrum,length); n=np.arange(length)
    w=0.42-0.5*np.cos(2*np.pi*n/length)+0.08*np.cos(4*np.pi*n/length)
    return (np.roll(h,length//2)*w).astype(f32)

def bell(f0,db,q):
    return lambda f: 1+(10**(db/20)-1)/(1+(q*(f/f0-f0/np.maximum(f,1e-9)))**2)

def eqRun(xs, hs, pairs, Pq, old):
    Nq=2*Pq; Dq=16; scale=f32(1/Nq)
    def spectra(h, scaled):
        out=[]
        for p in range(Dq):
            seg=np.zeros(Nq,f32); seg[:Pq]=h[p*Pq:(p+1)*Pq]
            s=np.fft.rfft(seg).astype(np.complex64)
            out.append((s*scale).astype(np.complex64) if scaled else s)
        return out
    H=[spectra(h, not old) for h in hs]
    fdl=[[np.zeros(Pq+1,np.complex64) for _ in range(Dq)] for _ in xs]
    win=[np.zeros(Nq,f32) for _ in xs]
    ys=[np.zeros(len(xs[0]),f32) for _ in pairs]; buf=[np.zeros(Pq,f32) for _ in pairs]
    for t in range(len(xs[0])//Pq):
        for o in range(len(pairs)): ys[o][t*Pq:(t+1)*Pq]=buf[o]
        for i,x in enumerate(xs):
            win[i][Pq:]=x[t*Pq:(t+1)*Pq]
            fdl[i]=[np.fft.rfft(win[i]).astype(np.complex64)]+fdl[i][:-1]
            win[i][:Pq]=win[i][Pq:]
        if old == "ms":
            m=np.zeros(Pq+1,np.complex64); s=np.zeros(Pq+1,np.complex64)
            for p in range(Dq):
                m+=((fdl[0][p]+fdl[1][p])*H[0][p]).astype(np.complex64)
                s+=((fdl[0][p]-fdl[1][p])*H[1][p]).astype(np.complex64)
            m=np.fft.irfft(m).astype(f32)[Pq:]; s=np.fft.irfft(s).astype(f32)[Pq:]
            buf=[(f32(0.5)*(m+s)).astype(f32),(f32(0.5)*(m-s)).astype(f32)]
            continue
        for o,route in enumerate(pairs):
            acc=np.zeros(Pq+1,np.complex64)
            order=[(j,p) for j in range(len(route)) for p in range(Dq-1,0,-1)]+[(j,0) for j in range(len(route))]
            # The old engine sums newest partition first, both pairs per partition.
            for j,p in ([(j,p) for p in range(Dq) for j in range(len(route))] if old else order):
                i,k=route[j]; acc+=(fdl[i][p]*H[k][p]).astype(np.complex64)
            # numpy's irfft divides by N: the old engine's scaling; the new one's is unscaled.
            y=np.fft.irfft(acc) if old else np.fft.irfft(acc)*Nq
            buf[o]=y.astype(f32)[Pq:]
    return ys

def worstDb(a, ref):
    peak=max(np.max(np.abs(r)) for r in ref)
    return 20*np.log10(max(np.max(np.abs(x.astype(float)-r.astype(float))) for x,r in zip(a,ref))/peak)

xl=(rng.standard_normal(40*1024)*0.1+0.3*np.sin(2*np.pi*70/48000*np.arange(40*1024))).astype(f32)
xr=(0.7*xl+0.05*rng.standard_normal(len(xl))).astype(f32)
for length in (2048, 16384):
    Pq=length//16
    hm=eqFir(length,lambda f: bell(450/48000,3,1.2)(f)*bell(3500/48000,-2.5,1.2)(f))
    hsd=eqFir(length,lambda f: bell(900/48000,-6,3)(f))
    same=worstDb(eqRun([xl,xr],[hm],[[(0,0)],[(1,0)]],Pq,False), eqRun([xl,xr],[hm],[[(0,0)],[(1,0)]],Pq,True))
    a=(f32(0.5)*(hm+hsd)).astype(f32); b=(f32(0.5)*(hm-hsd)).astype(f32)
    newMs=eqRun([xl,xr],[a,b],[[(0,0),(1,1)],[(0,1),(1,0)]],Pq,False)
    oldMs=eqRun([xl,xr],[hm,hsd],[[],[]],Pq,"ms")
    print(f"EQ length {length}: same {same:.1f} dB, mid/side {worstDb(newMs,oldMs):.1f} dB (limit -120)")
