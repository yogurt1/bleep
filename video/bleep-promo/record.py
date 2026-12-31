"""Records what a program shows in an emulated terminal with Kitty graphics, as a video.
usage: record.py [--blocks] OUT.mp4 COLSxROWS CELLWxCELLH FONT SECONDS "0.5:l 1.0:space" -- cmd...
--blocks is a terminal without graphics. Every picture and every change of the text is kept with
its time, and the video is drawn afterwards, so drawing cannot hold up the program."""
import os, pty, sys, time, select, re, struct, fcntl, termios, base64, collections, subprocess, zlib, copy
import pyte, _posixshmem, mmap
import numpy as np
from PIL import Image, ImageDraw, ImageFont
a=sys.argv[1:]; blocks='--blocks' in a; a=[x for x in a if x!='--blocks']
out,grid,cell,font,secs=a[:5]; COLS,ROWS=map(int,grid.split('x')); CW,CH=map(int,cell.split('x')); secs=float(secs); cmd=a[7:]
NAMES={'space':' ','esc':'\x1b','enter':'\r','bs':'\x7f'}
keys=[]
for k in a[5].split():
    t,_,c=k.partition(':'); keys.append((float(t),NAMES.get(c,c.replace('_',' '))))
t0=time.time(); pid,fd=pty.fork()
if pid==0:
    e={k:v for k,v in os.environ.items() if not k.startswith(('TERM','GHOSTTY','KITTY','SSH','REX','TMUX','COLORTERM','WEZTERM'))}
    e['TERM']='xterm-256color'; e['COLORTERM']='truecolor'; time.sleep(0.05); os.execvpe(cmd[0],cmd,e)
fcntl.ioctl(fd,termios.TIOCSWINSZ,struct.pack('HHHH',ROWS,COLS,0 if blocks else COLS*CW,0 if blocks else ROWS*CH))
scr=pyte.Screen(COLS,ROWS); st=pyte.ByteStream(scr)
APC=re.compile(rb'\x1b_G(.*?)\x1b\\',re.S); JUNK=re.compile(rb'\x1b\[[<>=?][0-9;:$]*[a-zA-Z]|\x1b\[[0-9;]*\$[a-z]|\x1bP.*?\x1b\\|\x1b\][^\x07\x1b]*(\x07|\x1b\\)',re.S)
pics=[]; grids=[]; buf=b''; dirty=True
def snap():
    cur=(scr.cursor.x,scr.cursor.y,not scr.cursor.hidden)
    grids.append((time.time()-t0,[[scr.buffer[y][x] for x in range(COLS)] for y in range(ROWS)],cur))
HIDE=re.compile(rb'\x1b\[\?25([hl])'); SYNC=False
def feed(t):
    global dirty
    if not t: return
    for q in re.finditer(rb'\x1b\[>0?q|\x1b\[c',t): os.write(fd,b'\x1b[?62;22c' if q[0].endswith(b'c') else b'\x1bP>|test(1)\x1b\\')
    for m in HIDE.finditer(t): scr.cursor.hidden=m[1]==b'l'
    st.feed(JUNK.sub(b'',t)); dirty=True
def shm(name,n):
    f=_posixshmem.shm_open(name,os.O_RDONLY,0)
    try:
        with mmap.mmap(f,os.fstat(f).st_size,prot=mmap.PROT_READ) as m: return m[:n]
    finally: os.close(f); _posixshmem.shm_unlink(name)
live=True
while live:
    now=time.time()-t0
    while keys and keys[0][0]<=now: os.write(fd,keys.pop(0)[1].encode())
    if now>secs: break
    r,_,_=select.select([fd],[],[],0.001)
    if not r:
        if dirty and not buf: snap(); dirty=False
        continue
    try: d=os.read(fd,1<<20)
    except OSError: break
    if not d: break
    buf+=d
    while True:
        m=APC.search(buf)
        if not m:
            i=buf.rfind(b'\x1b_G')
            if i<0:
                cut=re.search(rb'\x1b(\[[0-?]*[ -/]*|[P\]_][^\x07\x1b]*\x1b?)?$',buf); i=cut.start() if cut else len(buf)
            feed(buf[:i]); buf=buf[i:]; break
        feed(buf[:m.start()]); buf=buf[m.end():]
        head,_,body=m[1].partition(b';'); kv=dict(p.split('=',1) for p in head.decode().split(',') if '=' in p); k=kv.get('a')
        if k=='q':
            if blocks: continue
            try:
                if kv['t']!='d':
                    name=base64.b64decode(body).decode()
                    if kv['t']=='s': shm(name,3)
                    else: os.unlink(name)
                ans='OK'
            except OSError: ans='EBADF:no'
            os.write(fd,f"\x1b_Gi={kv['i']};{ans}\x1b\\".encode())
        elif k=='T':
            assert kv['t']=='s',kv
            n=int(kv['f'])//8; w,h=int(kv['s']),int(kv['v']); px=shm(base64.b64decode(body).decode(),w*h*n)
            pics.append((time.time()-t0,kv['i'],px,w,h,n,scr.cursor.x,scr.cursor.y,int(kv['c']),int(kv['r'])))
            os.write(fd,f"\x1b_Gi={kv['i']},p=1;OK\x1b\\".encode())
        elif k=='d': pics.append((time.time()-t0,kv.get('i'),None))
    if dirty and not buf: snap(); dirty=False
snap()
try: os.write(fd,b'\x1bq')
except OSError: pass
end=time.time()+2
while time.time()<end:
    try:
        if select.select([fd],[],[],0.01)[0] and not os.read(fd,1<<20): break
    except OSError: break
    if os.waitpid(pid,os.WNOHANG)[0]: break
F=ImageFont.truetype(font,round(CW/0.6)); asc,desc=F.getmetrics(); BG=(9,9,12); FG=(236,236,236)
NAMED=dict(black=(20,20,24),red=(205,49,49),green=(13,188,121),brown=(229,229,16),yellow=(229,229,16),blue=(36,114,200),magenta=(188,63,188),cyan=(17,168,205),white=(229,229,229))
def rgb(c,d):
    if c=='default': return d
    if c in NAMED: return NAMED[c]
    if c.startswith('bright'): return tuple(min(255,v+40) for v in NAMED.get(c[6:],d))
    return tuple(int(c[i:i+2],16) for i in (0,2,4))
W,H=COLS*CW,ROWS*CH
def text(g,cur):
    im=Image.new('RGBA',(W,H),(0,0,0,0)); d=ImageDraw.Draw(im)
    for y,row in enumerate(g):
        for x,c in enumerate(row):
            f,b=rgb(c.fg,FG),(None if c.bg=='default' else rgb(c.bg,BG))
            if c.reverse: f,b=(b or BG),f
            X,Y=x*CW,y*CH
            if b: d.rectangle([X,Y,X+CW-1,Y+CH-1],fill=b+(255,))
            if c.data in('▀','█','▄','▌','▐'):
                box={'▀':[X,Y,X+CW-1,Y+CH//2-1],'█':[X,Y,X+CW-1,Y+CH-1],'▄':[X,Y+CH//2,X+CW-1,Y+CH-1],'▌':[X,Y,X+CW//2-1,Y+CH-1],'▐':[X+CW//2,Y,X+CW-1,Y+CH-1]}[c.data]; d.rectangle(box,fill=f+(255,))
            elif c.data in('━','─','╸','╺'):
                t=4 if c.data!='─' else 2; d.rectangle([X,Y+CH//2-t//2,X+CW-1,Y+CH//2+(t+1)//2-1],fill=f+(255,))
            elif c.data.strip(): d.text((X,Y+(CH-asc-desc)//2),c.data,font=F,fill=f+(255,))
    if cur[2]: d.rectangle([cur[0]*CW,cur[1]*CH+2,cur[0]*CW+CW-1,cur[1]*CH+CH-3],fill=FG+(255,))
    return im
enc=subprocess.Popen(['ffmpeg','-v','error','-y','-f','rawvideo','-pix_fmt','rgb24','-s',f'{W}x{H}','-r','60','-i','-','-vf','scale=out_color_matrix=bt709:out_range=tv,format=yuv420p','-c:v','libx264','-crf','10','-preset','veryfast','-g','15','-colorspace','bt709','-color_primaries','bt709','-color_trc','bt709','-movflags','+faststart',out],stdin=subprocess.PIPE)
pi=gi=0; shown={}; order=[]; layer=None; lastg=None; base=None; key=None; count=0; uniq=0
for n in range(int(secs*60)):
    t=n/60
    while pi<len(pics) and pics[pi][0]<=t:
        p=pics[pi]; pi+=1
        if p[2] is None:
            if p[1] is None: shown.clear()
            else: shown.pop(p[1],None)
        else: shown.pop(p[1],None); shown[p[1]]=p
    while gi<len(grids) and grids[gi][0]<=t: lastg=grids[gi]; gi+=1
    top=list(shown.values())[-1] if shown else None
    k=(id(top),id(lastg))
    if k!=key:
        if key is None or k[0]!=key[0]:
            base=Image.new('RGB',(W,H),BG); uniq+=1
            if top:
                _,_,px,w,h,c,x,y,cs,rs=top; im=Image.frombytes('RGB' if c==3 else 'RGBA',(w,h),px); im=im.resize((cs*CW,rs*CH),Image.BICUBIC) if (w,h)!=(cs*CW,rs*CH) else im
                base.paste(im,(x*CW,y*CH),im if c==4 else None)
        if key is None or k[1]!=key[1]: layer=text(lastg[1],lastg[2]) if lastg else None
        frame=base.copy()
        if layer: frame.paste(layer,(0,0),layer)
        raw=frame.tobytes(); key=k
    enc.stdin.write(raw)
enc.stdin.close(); enc.wait()
ts=[p[0] for p in pics if p[2] is not None]; g=[b-a for a,b in zip(ts,ts[1:])]
print(f"{out}: {len(ts)} pictures, first at {ts[0] if ts else -1:.2f} s, longest gap {max(g)*1000 if g else 0:.0f} ms, {uniq} shown, {len(grids)} texts, size {pics[0][3] if pics and pics[0][2] else 0}x{pics[0][4] if pics and pics[0][2] else 0}")
