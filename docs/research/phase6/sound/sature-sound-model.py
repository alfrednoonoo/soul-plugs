# Soul Sature sound model (Phase 6 round 2): Tape's HF loss today (a static one-pole on the
# saturated band) against record/playback emphasis around the curve (pre-emphasis, curve,
# inverse de-emphasis), at 4x of 48 kHz. Measures each output's level at the tone's frequency
# against the input, at a quiet and a loud level. Auto gain is left out (it's one gain for both).
import numpy as np
fs=192000.0
def soft(u): return u/np.sqrt(1+u*u)
def onepole_lp(x,fc):
    a=1-np.exp(-2*np.pi*fc/fs); y=np.empty_like(x); s=0.0
    for i,v in enumerate(x): s+=a*(v-s); y[i]=s
    return y
def shelf_coefs(gain_db,fc):
    # first-order high shelf by the bilinear transform: H(s) = (g s + w) / (s + w)
    g=10**(gain_db/20); w=2*np.pi*fc; K=2*fs
    b0,b1=g*K+w,-g*K+w; a0,a1=K+w,-K+w
    return b0/a0,b1/a0,a1/a0
def iir1(x,b0,b1,a1):
    y=np.empty_like(x); xp=yp=0.0
    for i,v in enumerate(x): yp=b0*v+b1*xp-a1*yp; xp=v; y[i]=yp
    return y
def shelf(x,gain_db,fc,inverse=False):
    b0,b1,a1=shelf_coefs(gain_db,fc)
    if inverse: return iir1(x,1/b0,a1/b0,b1/b0)  # exact inverse: zero and pole swapped
    return iir1(x,b0,b1,a1)
def today(x,drive_db):
    d=10**(drive_db/20); y=soft(d*x)/d
    amt=np.clip((drive_db-12)/24,0,1)
    return y+amt*(onepole_lp(y,12000)-y)
def emph(x,drive_db,e_db=12,fc=3000):
    d=10**(drive_db/20); u=shelf(x,e_db,fc)
    y=soft(d*u)/d
    return shelf(y,e_db,fc,inverse=True)
def level(y,f):
    n=len(y)//2; seg=y[n:]; t=np.arange(len(seg))/fs
    c=np.sum(seg*np.exp(-2j*np.pi*f*t))*2/len(seg); return 20*np.log10(abs(c)+1e-30)
for drive in (12,24):
  for lvl in (-40,-12,-3):
    row=[]
    for f in (100,1000,10000,15000):
        t=np.arange(int(fs*0.08))/fs; x=10**(lvl/20)*np.sin(2*np.pi*f*t)
        row.append((level(today(x,drive),f)-lvl, level(emph(x,drive),f)-lvl))
    print(f"drive {drive} in {lvl:4} dBFS  "+"  ".join(f"{f}Hz today {a:6.2f} emph {b:6.2f}" for f,(a,b) in zip((100,1000,10000,15000),row)))
