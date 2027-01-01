from PIL import Image,ImageDraw,ImageFont
from types import SimpleNamespace
from functools import lru_cache
import json,struct,zlib,shutil
from pathlib import Path
import films as lib
from films import core
@lru_cache(None)
def font(n):return ImageFont.truetype('C:/Windows/Fonts/msyhbd.ttc',n)
import numpy as np
def silhouette(pic):
 pic=pic.copy()
 # Common cylinder profile, perforated film leader and soft contact shadow.
 m=Image.new('L',(908,908));d=ImageDraw.Draw(m)
 def poly(points):d.polygon([(4*x,4*y) for x,y in points],fill=255)
 poly([(155,57),(177,58),(187,111),(213,112),(214,139),(204,148),(184,157),(176,167),(155,171)])
 poly([(60,39),(159,39),(159,197),(60,197)])
 for a,b in [(17,45),(186,208)]:
  d.ellipse((57*4,a*4,163*4,b*4),fill=255)
 d.rectangle((96*4,16*4,123*4,27*4),fill=255)
 d.ellipse((96*4,14*4,123*4,19*4),fill=255)
 mask=np.array(m.resize((227,227),Image.Resampling.LANCZOS))
 y,x=np.mgrid[0:227,0:227]
 shadow=160*np.exp(-((x-110)/50)**2-((y-209)/3)**2)
 mask=np.maximum(mask,shadow.astype('uint8'))
 pic.putalpha(Image.fromarray(mask))
 return pic
y,x=np.mgrid[0:480,0:720]
v=np.full((480,720),18,dtype='uint8')
bg=Image.fromarray(np.stack([v+1,v,v-1],2))

class Renderer:
 def home(self,bank,frame,details,roll):
  favorite=False;cat=0;ids=[bank.i]
  brand,film,desc,scene=details
  film=film.replace('Portra400','Portra 400')
  im=bg.copy();g=ImageDraw.Draw(im)
  gold='#efb44e';dim='#bcb8af'
  def txt(x,y,s,size=14,color='#eae7df',align='mm',serif=False):
   g.text((x,y),s,font=ImageFont.truetype('C:/Windows/Fonts/georgiab.ttf',size) if serif and s.isascii() else font(size),fill=color,anchor=align)
  def fit(x,y,t,n,width,anchor='mm',serif=False,color='#eae7df'):
   def length():
    f=ImageFont.truetype('C:/Windows/Fonts/georgiab.ttf',n) if serif and t.isascii() else font(n)
    return g.textlength(t,font=f)
   while n>10 and length()>width:n-=1
   while length()>width:t=t[:-3]+'..'
   txt(x,y,t,n,color,anchor,serif)
  def swatches(x,y):
   for j,col in enumerate(bank.colors):g.rounded_rectangle((x+29*j,y,x+29*j+25,y+13),2,tuple(map(int,col)))
  g.rectangle((0,0,720,42),'#0c0c0c')
  txt(22,21,'GF9   /   FILM',14,'#f4f1ea','lm')
  for j,n in enumerate(['全部','收藏','黑白','FUJI','KODAK','LEICA','GR','FRENCH','STYLE']):
   xx=[160,205,250,297,358,424,473,531,601][j]
   txt(xx,21,n,12,gold if j==cat else dim)
   if j==cat:g.line((xx-21,37,xx+21,37),gold,2)
  txt(695,21,f'{bank.i} / 64',12,dim,'rm')
  def lip(x,y,dx,dy,width,depth):
   for j in range(depth):
    z=j/depth
    h=round(width/2-8*min(1,z*4)-4*z-4*max(0,(z-.86)/.14)**2)
    v=int(np.interp(z,[0,.07,.35,.83,.94,1],[59,53,42,29,32,9] if dy>=0 else [36,38,44,57,73,90]))
    a=x+j*dx;b=y+j*dy
    def line(d,col):g.line((a-d*dy,b+d*dx,a+d*dy,b-d*dx),col)
    line(h+2,'#060606');line(h+1,'#5b5751');line(h,(v+1,v,v))
  def tri(x,y,u,v):
   g.polygon([(x+a*u-b*v,y+a*v+b*u) for a,b in [(-4,-7),(5,0),(-4,7)]],gold)
  g.rectangle((0,42,719,84),'#171716')
  g.line((0,84,719,84),'#524e46')
  for j in range(42):
   v=int(np.interp(j,[0,1,4,19,38,41],[62,48,43,36,28,20]))
   g.line((0,42+j,719,42+j),(v+1,v,v-1))
  for j,n in enumerate(['原始','C1','C2','C3'] if bank.i else ['原厂','C1','C2','C3']):
   x=252+j*54
   if not bank.i and j==0:
    for y in range(43,84):
     v=int(np.interp(y,[43,48,76,83],[9,16,23,33]))
     g.line((x+1,y,x+53,y),(v+1,v,v-1))
    g.line((x+16,78,x+38,78),gold,2)
   txt(x+27,63,n,14,gold if j==bank.n else ('#e6e3dc' if bank.i else '#77736e'))
  for x in range(252,469,54):
   g.line((x,44,x,82),'#111110')
   g.line((x+1,44,x+1,82),'#393835')
  lip(360,84,0,1,216,28)
  if bank.i:tri(318,97,0,-1);txt(373,97,'切换预设',14)
  else:txt(360,97,'原厂模式',14,dim)
  if bank.i:txt(624,65,'强度',13,dim,'rm')
  for x,u,word in [(0,1,'上一卷'),(719,-1,'下一卷')]:
   lip(x,220,u,0,142,32)
   xx=x+u*15
   tri(xx,188,-u,0)
   for j,k in enumerate(word):txt(xx,212+j*18,k,13)
  g.rectangle((0,351,719,432),'#191918')
  g.line((0,351,719,351),'#514e48')
  lip(360,351,0,-1,174,28)
  if bank.i:tri(308,338,0,1);txt(373,338,'编辑          预设',14)
  fit(27,369,brand,13,240,'lm',False,gold);fit(26,399,film,min(26,420//max(1,len(film))),240,'lm',True,'#f6f1e7')
  txt(360,380,'适合场景',12,dim);fit(360,404,scene,16,172)
  swatches(461,371);txt(577,404,desc,min(14,240//len(desc)),dim)
  g.rectangle((0,433,719,479),'#0b0b0b')
  import math
  def icon(fav):
   a=Image.new('RGBA',(720*4,48*4));d=ImageDraw.Draw(a)
   def stroke(points,c='#e0ded8',w=1.5):d.line([(x*4,y*4) for x,y in points],fill=c,width=int(w*4),joint='curve')
   stroke([(77,15),(72,31)],dim,1)
   stroke([(82,19),(96,19)])
   stroke([(86,18),(86,16),(92,16),(92,18)])
   stroke([(84,21),(85,30),(93,30),(94,21)])
   for x in (88,90):stroke([(x,22),(x,28)],w=1)
   star=[]
   for j in range(10):
    r=9 if j%2==0 else 4.3
    star.append((364+r*math.sin(j*math.pi/5),23-r*math.cos(j*math.pi/5)))
   if fav:d.polygon([(x*4,y*4) for x,y in star],gold)
   elif bank.i:stroke(star+[star[0]],w=1.4)
   im.paste(a.resize((720,48),Image.Resampling.LANCZOS),(0,432),a.resize((720,48),Image.Resampling.LANCZOS))
  for fav in [favorite]:
   g.rectangle((0,433,719,479),'#0b0b0b')
   for x,k,n in [(19,'Q.MENU','返回'),(191,'Fn1','分类'),(316,'Fn3','收藏'),(470,'DISP','预览'),(611,'SET','装载')]:
    if not bank.i and k=='Fn3':continue
    txt(x,456,k,12 if x==19 else 13,gold if k=='SET' else '#dddcd6','lm')
    txt(x+{'Q.MENU':85,'Fn1':36,'Fn3':63,'DISP':43,'SET':36}[k],456,'已收藏' if fav and k=='Fn3' else n,14,gold if fav and k=='Fn3' else dim,'lm')
   icon(fav)
  if not bank.i:
   txt(360,338,'无需调色',14,dim)
   txt(30,63,'LUMIX   原厂格调',14,dim,'lm');txt(690,63,'LUT   关闭',14,dim,'rm')
  self.empty=im.convert('RGBA')
  pic=roll(bank.i,227);im.paste(pic,(250,108),pic)
  frame.paste(im)

def encode(image,levels,colors):
 main=image.width==720
 im=image.quantize(levels-10 if main else levels-1,method=0,dither=0)
 pal=im.getpalette()[:192];pal+=([0]*(192-len(pal)))
 if main:
  # Reserve the brand accent and eight unquantized LUT samples.
  pal[165:192]=[239,180,78]+colors.astype(int).ravel().tolist()
  im.putpalette(pal)
  q=ImageDraw.Draw(im)
  for j in range(8):
   x=461+29*j;q.rounded_rectangle((x,323,x+25,336),2,56+j)
  raw=np.asarray(image)
  exact=np.all(raw==[239,180,78],axis=2)
  im.paste(55,(0,0,720,432),Image.fromarray(exact))

 bgidx=54 if main else 63
 pal[3*bgidx:3*bgidx+3]=[19,18,17]
 im.putpalette(pal)
 im.paste(bgidx,(0,0,*image.size),Image.fromarray(np.all(np.asarray(image)==[19,18,17],axis=2)))
 z=bytearray()
 for j in range(0,192,3):z.extend([255,*pal[j:j+3][::-1]])
 a=np.asarray(im).ravel();pos=np.r_[0,np.flatnonzero(a[:-1]!=a[1:])+1,len(a)]
 for col,n in zip(a[pos[:-1]].tolist(),np.diff(pos).tolist()):
  while n>0:
   m=min(n,255);n-=m
   z.append(col|((min(4,m)-1)<<6))
   if m>=4:z.append(m)
 return z

SAMPLES=np.array([[[154,63,56],[229,166,120],[226,191,83],[95,131,84],[78,151,168],[63,83,151],[140,84,132],[211,210,196]]],dtype='uint8')
def assets(r,i):
 details=lib.info(r)[:4] if r else ('LUMIX','Original','原厂格调 · 不叠加 LUT','日常 · 通用')
 colors=core.apply_hw_lut_to_rgb(SAMPLES,r['e'].packed_table)[0] if i else SAMPLES[0]
 pic0=silhouette(lib.can(r))
 def roll(idx,w):
  return pic0.resize((w,w),Image.Resampling.LANCZOS)
 frame=Image.new('RGB',(720,480))
 Renderer().home(SimpleNamespace(i=i,n=-1,colors=colors),frame,details,roll)
 def block(img,n):
  for levels in (64,56,48,40,32,24,16):
   v=encode(img,levels,colors)
   if len(v)<=n:break

  if len(v)>n:raise ValueError(f"第 {i} 卷图块超出容量，请缩短标题或改用简洁配色")
  return v.ljust(n,b'\0')
 main=block(frame.crop((0,48,720,480)),39936)
 b=bytearray()
 for scale,n in [(.70,8192),(.51,6400)]:
  im=Image.new('RGB',(112,192),(19,18,17));pic=roll(i,round(227*scale))
  im.paste(pic,(round(56-110*scale),84+int(48*(1-scale))-round(112*scale)),pic)
  b.extend(block(im,n))
 return bytes(main),bytes(b),pic0,details


def motion(pic0,details):
 for j in range(13):
  t=j/12;u=t*t*(3-2*t)
  im=Image.new('RGB',(720,384),'#121212')
  w=round(227+40*np.sin(t*np.pi)-100*u)
  pic=pic0.resize((w,w),Image.Resampling.LANCZOS);im.paste(pic,(round(360-75*u-w*.485),round(168-w*.493)),pic)
  lib.text(im,(360,329),details[1],20,'#f2e7cd',660,'mm')
  if j>8:im=Image.blend(im,Image.new('RGB',im.size,'#121212'),((j-8)/4)**2*.85)
  yield '0123456789MNO'[j],im if not j else im.crop((232,32,488,288))
 yield from lib.loading(dict(brand=details[0],title=details[1]),pic0)

