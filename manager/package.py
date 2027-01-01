"""GF9 RC2/RC3 resource writer. No physical card access."""
from pathlib import Path
import zipfile,struct,zlib,hashlib
from PIL import Image,ImageDraw
import numpy as np
import films,rc3
import gf10_lut_core as core
from functools import lru_cache
MAGIC=0x37464347
CODES='RT0123456789MNOABCDELGHIJK'
RECIPES=[90,1,-1,2,0,-2,-2,2,-1,1,100,0,1,-2,0,3,1,-2,1,-1,80,5,-2,1,1,-1,-2,1,-2,2]
def decode(b,w,h):
 palette=np.frombuffer(b,'u1',256).reshape(64,4)[:,3:0:-1]
 tokens=np.frombuffer(b,'u1',offset=256)
 i=0;out=bytearray()
 while len(out)<w*h:
  x=int(tokens[i]);i+=1;n=1+(x>>6)
  if n==4:n=int(tokens[i]);i+=1
  if not n:raise ValueError('图块游程无效')
  out.extend(bytes([x&63])*n)
 if len(out)!=w*h:raise ValueError('图块解码长度错误')
 return Image.fromarray(palette[np.frombuffer(out,'u1').reshape(h,w)])
def lutpack(rows):
 if not 1<=len(rows)<=64:raise ValueError('清单应包含 1–64 卷')
 if len({r['e'].name.casefold() for r in rows})!=len(rows):raise ValueError('机内名称重复')
 b=core.pack_gf10luts([r['e'] for r in rows])
 core.unpack_gf10luts(b)
 return b
def verify(path,pack,mode):
 n=(len(pack)-32)//2960;crc=zlib.crc32(pack[32:])
 with zipfile.ZipFile(path) as z:
  if mode!='art':
   assert z.read('GF9LUTS.BIN')==pack
  if mode=='full':assert z.read('GF9LDR.BIN')==(films.ROOT/'GF9LDR.BIN').read_bytes()
  assert len(z.namelist())==26*(n+1)+(2*n+1 if mode!='art' else 0)+(mode=='full')
  for i in range(n+1):
   for k in CODES:
    b=z.read(f'G9F/G9{k}{i:02}.BIN')
    assert struct.unpack_from('<III',b)==(MAGIC,crc,i if k=='A' else i+ord(k)*256)
    assert len(b)==12+({'R':39940,'T':14596,'A':552960,'0':552960}.get(k,131072))
    if k in 'RT':
     assert zlib.crc32(b[16:])==struct.unpack_from('<I',b,12)[0]
     if k=='R':decode(b[16:],720,432)
     else:decode(b[16:8208],112,192);decode(b[8208:],112,192)
   if i and mode!='art':
    for j,k in enumerate('AB'):
     b=z.read(f'G9F/C{i:02}{k}.DAT')
     assert len(b)==60 and struct.unpack_from('<IIIH',b)==(0x34434647,2-j,crc,i) and struct.unpack_from('<I',b,56)[0]==zlib.crc32(b[:-4])
def export(path,rows,cb=lambda a,b:None,mode='library',existing=None):
 if not __debug__:raise RuntimeError('Export requires enabled validation. Do not run with -O.')
 pack=lutpack(rows);crc=zlib.crc32(pack[32:])
 if mode not in ('full','library','art'):raise ValueError('导出模式错误')
 if mode=='art' and (existing is None or existing[32:]!=pack[32:]):raise ValueError('机内名称、清单顺序或 LUT 数据不同，请改用「换库」导出。')
 def write(tmp):
  with zipfile.ZipFile(tmp,'w',zipfile.ZIP_DEFLATED,compresslevel=3) as z:
   if mode=='full':z.writestr('GF9LDR.BIN',(films.ROOT/'GF9LDR.BIN').read_bytes())
   if mode!='art':z.writestr('GF9LUTS.BIN',pack)
   for i,r in enumerate([None]+rows):
    def put(k,b):
     head=struct.pack('<III',MAGIC,crc,i if k=='A' else i+ord(k)*256)
     if k in 'RT':head+=struct.pack('<I',zlib.crc32(b))
     z.writestr(f'G9F/G9{k}{i:02}.BIN',head+b)
    main,side,pic,meta=rc3.assets(r,i)
    put('R',main);put('T',side)
    for k,im in rc3.motion(pic,meta):
     rgb=np.asarray(im,dtype=np.uint16)
     pix=((rgb[:,:,0]>>3)<<11)|((rgb[:,:,1]>>2)<<5)|(rgb[:,:,2]>>3)
     put(k,pix.astype('<u2').tobytes())
    if i and mode!='art':
     for j,k in enumerate('AB'):
      b=struct.pack('<IIIHH30b10x',0x34434647,2-j,crc,i,0,*RECIPES)
      z.writestr(f'G9F/C{i:02}{k}.DAT',b+struct.pack('<I',zlib.crc32(b)))
    cb(i+1,len(rows)+1)
  cb(0,0);verify(tmp,pack,mode)
 films.atomic(path,write)
@lru_cache(20)
def cached(brand,title,scene,style,ref,table):
 from types import SimpleNamespace
 r=dict(brand=brand,title=title,scene=scene,style=style,ref=ref,e=SimpleNamespace(packed_table=table)) if table else None
 return rc3.assets(r,int(r is not None))[:2]
def pair(r):
 if not r:return cached('','','','',0,None)
 return cached(r['brand'],r['title'],r['scene'],r['style'],r['ref'],r['e'].packed_table)
@lru_cache(16)
def thumb(b,w,h):return decode(b,w,h)
def preview(r,rows):
 items=[None]+rows
 i=next((k for k,v in enumerate(items) if v is r),None)
 if i is None:items=[None,r];i=1
 im=thumb(pair(r)[0],720,432).copy()
 for j,(delta,x) in enumerate(zip([-2,-1,1,2],[34,144,454,570])):
  if len(items)<4 and abs(delta)==2:continue
  t=pair(items[(i+delta)%len(items)])[1]
  im.paste(thumb(t[8192:] if abs(delta)==2 else t[:8192],112,192),(x,88))
 return im
