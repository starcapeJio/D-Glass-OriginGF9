from pathlib import Path
import os,zipfile,zlib,struct,base64,hashlib,json,tempfile,re,io
from functools import lru_cache
from PIL import Image,ImageDraw,ImageFont,ImageChops
import numpy as np
import gf10_lut_core as core
ROOT=Path(__file__).resolve().parent/'data'
COLORS={'酒红':'#972e33','墨蓝':'#245177','琥珀':'#c68a23','森林':'#236355','石墨':'#44444a','藕紫':'#705073','陶土':'#b45532'}
def lst(x):
 return [entry(e) for e in core.unpack_gf10luts(x)[1]]
def entry(e):
 name=re.sub(r'^\d\d ','',e.name)
 parts=re.split(r'[ _]',name,1)
 brand,title=(parts[0].upper(),parts[1]) if len(parts)>1 and parts[0].upper() in ['FUJI','LEICA','KODAK','GR','FRENCH'] else ('STUDIO',name)
 if name in ['GOLD200','Portra400']:brand='KODAK'
 return dict(e=e,title=title,brand=brand,scene='',style=list(COLORS)[zlib.crc32(e.packed_table)%len(COLORS)],ref=None)
def loadfile(path):
 p=Path(path)
 if p.suffix.lower()=='.bin':return lst(p.read_bytes())
 if p.suffix.lower()=='.gx3':
  y,_=core.read_gx3(p)
  if max(y)>63:raise ValueError('GX3 节点超出 6 位范围')
  n=0
 else:
  cube=core.parse_cube(p);y=core.convert_cube(cube);n=cube['size']
 r=entry(core.LutEntry(core.sanitize_ascii_name(p.stem,'Film'),core.pack_lut(y),src_cube_size=n))
 r['title']=p.stem[:24]
 return [r]
def saveproject(path,lib,order):
 rows=[]
 for r in lib:
  a={k:r[k] for k in ('title','brand','scene','style','ref')}
  a['bin']=base64.b64encode(core.pack_gf10luts([r['e']])).decode()
  rows.append(a)
 atomic(path,lambda tmp:tmp.write_text(json.dumps(dict(version=1,films=rows,order=order),ensure_ascii=False),'utf8'))
def openproject(path):
 d=json.loads(Path(path).read_text('utf8'));lib=[]
 if d['version']!=1:raise ValueError('项目版本不支持')
 for row in d['films']:
  r=lst(base64.b64decode(row['bin']))[0]
  for k in ('title','brand','scene','style'):r[k]=str(row[k])[:24]
  if r['style'] not in COLORS:r['style']='墨蓝'
  lib.append(r)
 order=d['order']
 if len(order)>64 or len(set(order))!=len(order) or any(type(i)!=int or not 0<=i<len(lib) for i in order):raise ValueError('清单无效')
 return lib,order
def atomic(path,writer):
 path=Path(path);fd,name=tempfile.mkstemp(dir=path.parent);os.close(fd);temp=Path(name)
 try:writer(temp);os.replace(temp,path)
 finally:temp.unlink(missing_ok=True)
@lru_cache(None)
def font(n):
 return ImageFont.truetype(str(Path(os.environ.get('WINDIR','C:/Windows'))/'Fonts'/'msyhbd.ttc'),n)
def text(im,pos,t,size=16,color='#f1eee6',width=300,anchor='lm'):
 d=ImageDraw.Draw(im)
 while size>9 and d.textlength(str(t),font=font(size))>width:size-=1
 t=str(t)
 while t and d.textlength(t,font=font(size))>width:t=t[:-1]
 d.text(pos,t,font=font(size),fill=color,anchor=anchor)
def info(r):
 if r is None:return 'LUMIX','Original','原厂格调','日常 · 通用'
 x=r['e'].packed_table
 v=np.array([[154,63,56],[229,166,120],[226,191,83],[95,131,84],[78,151,168],[63,83,151],[140,84,132],[211,210,196]]+[[min(j*32,255)]*3 for j in range(9)],dtype=np.uint8)
 v=core.apply_hw_lut_to_rgb(v[None],x)[0].astype(int)
 sat=np.ptp(v[:8],axis=1).mean();w=v[12,0]-v[12,2];y=v[8:]@np.array([.299,.587,.114])
 tone='黑白' if sat<9 else '暖调' if w>5 else '冷调' if w< -5 else '中性'
 scene={'黑白':'街头 · 建筑','暖调':'人像 · 日落','冷调':'城市 · 蓝调时刻','中性':'日常 · 街拍'}[tone]
 if sat>104:scene='风光 · 旅行'
 desc='暗部提亮' if y[2]>77 else '暗部深沉' if y[2]<51 else '高光明亮' if y[6]>204 else '高光收敛' if y[6]<179 else '明暗均衡'
 return r['brand'],r['title'],tone+'  ·  '+desc,r['scene'] or scene,v[:8],y
import ctypes,threading
if (ROOT/'GX9Render.dll').is_file():
 _render=ctypes.CDLL(str(ROOT/'GX9Render.dll')).render_roll
 _render.argtypes=[ctypes.c_char_p,ctypes.c_uint32,ctypes.c_void_p]
 _render.restype=None
else:_render=None
_render_lock=threading.Lock()
def feather(im):
 y,x=np.mgrid[0:227,0:227]
 im.putalpha(Image.fromarray((255*np.clip(np.minimum.reduce([x/40,(226-x)/23,y/18,(226-y)/20]),0,1)).astype('uint8')))
 return im
@lru_cache(128)
def cylinder(title,brand,style):
 # 4x type coverage on the unwrapped label before the GX9 projection.
 tex=Image.new('L',(320,150));d=ImageDraw.Draw(tex)
 for y,h,k in [(0,7,1),(8,1,2),(10,1,5),(12,24,1),(36,1,2),(116,1,2),(119,2,5),(139,11,1),(139,2,2)]:
  d.rectangle((0,y,319,y+h-1),k)
 for x in range(0,320,5):d.rectangle((x,144,x+1,147),5)
 def stamp(s,cy,h,width,ink=None):
  m=Image.new('L',(1280,600));g=ImageDraw.Draw(m)
  f=font(h*4);l,t,rr,b=g.textbbox((0,0),s,font=f)
  if rr<=l or b<=t:return
  m=Image.new('L',(rr-l,b-t));ImageDraw.Draw(m).text((-l,-t),s,fill=255,font=f)
  ch=m
  ww=min(width,round(ch.width*h/ch.height))
  ch=ch.resize((ww,h),Image.Resampling.LANCZOS)
  a=np.asarray(ch,dtype=np.int32)
  vals=np.where(a>60,ink if ink else 6+np.minimum(9,a*11//255),0).astype('uint8')
  tex.paste(Image.fromarray(vals),(156-ww//2,cy-h//2),Image.fromarray((vals>0).astype('uint8')*255))
 stamp(brand.upper(),24,12,96,2)
 title=title.strip()
 match=re.fullmatch(r'(.+?)[ _-]*(\d{2,4}[a-zA-Z]?)',title)
 if match:
  stamp(match[1].upper(),54,18,104)
  stamp(match[2],90,38,91)
 elif len(title)>9 or sum(ord(x)>127 for x in title)>4:
  middle=len(title)//2
  k=min([i for i,ch in enumerate(title) if ch in ' _-'] or [middle],key=lambda i:abs(i-middle))
  stamp(title[:k].upper(),60,23,102);stamp(title[k:].strip().upper(),91,23,102)
 else:stamp(title.upper(),77,32 if len(title)<7 else 26,96)
 stamp('135 - 36',130,10,68,4)
 if _render is None:return project(tex,COLORS[style])
 out=np.empty((227,227,4),np.uint8)
 with _render_lock:_render(tex.tobytes(),int(COLORS[style][1:],16),out.ctypes.data)
 return feather(Image.frombytes('RGBA',(227,227),out.tobytes(),'raw','BGRA'))
def project(tex,color):
 # Project the paper label onto a cylinder, then light the paper and metal separately.
 y,x=np.mgrid[:227,:227]
 u=np.clip((x-110)/51,-1,1)
 z=np.sqrt(1-u*u)
 im=Image.new('RGB',(227,227),'#131211')
 d=ImageDraw.Draw(im)
 d.polygon([(151,55),(178,58),(187,111),(213,112),(213,145),(154,172)],'#46372e')
 for j in range(4):
  d.rectangle((168+j*10,119,172+j*10,125),'#191817')
 rgb=np.asarray(im).copy()
 pal=np.array([[int(color[i:i+2],16) for i in (1,3,5)]],float)
 pal=np.vstack([pal,pal*.43,[246,188,79],[24]*3,[223]*3,pal*.75]+[[v]*3 for v in range(90,256,17)])
 t=np.asarray(tex)[np.clip((y-36-9*z).astype(int),0,149),np.rint(156+100*np.arcsin(u)).astype(int)]
 light=.36+.67*z-.22*u
 gloss=65*np.exp(-((u+.43)/.075)**2)+27*np.exp(-((u+.32)/.25)**2)
 body=(abs(x-110)<=51)&(y>=32)&(y<191+13*z)
 rgb[body]=np.clip(pal[t[body]]*light[body,None]+gloss[body,None],0,255)
 metal=120+86*np.cos(u*8)+30*np.cos(u*23)+gloss
 for h in (29,189):
  rim=(abs(x-110)<=52)&(y>=h+12*z)&(y<h+18*z)
  rgb[rim]=np.clip(metal[rim,None]*[.94,.97,1],0,255)
 im=Image.fromarray(rgb)
 d=ImageDraw.Draw(im)
 d.ellipse((58,17,162,43),'#929397','#dbd8cf',2)
 d.ellipse((63,19,157,39),'#48494c','#232428')
 d.rectangle((96,17,123,29),'#28272b')
 d.ellipse((96,14,123,22),'#171717','#737377')
 return feather(im.convert('RGBA'))

def can(r):
 if not r:return cylinder('OFF','CAMERA','石墨')
 return cylinder(r['title'],r['brand'],r['style'])

def place(im,c,x,y,s=1):
 w=round(227*s);a=c if s==1 else c.resize((w,w),Image.Resampling.LANCZOS)
 im.paste(a,(round(x-110*s),y),a)
def blank():return Image.new('RGB',(720,384),'#121212')
def loading(r,c):
 for j,y in enumerate([52,46,38,34,37,51,73,94,83,77,81]):
  im=blank();place(im,c,360,y);d=ImageDraw.Draw(im)
  sy=[245]*7+[248,246,245,245]
  y=sy[j];d.rectangle((0,y,719,383),'#121212')
  d.rounded_rectangle((238,y,482,y+39),5,'#303031','#656564')
  for x in range(251,470,4):d.line((x,y+12,x,y+27),'#101010',2)
  d.rectangle((327,y+10,393,y+29),'#121211')
  d.rectangle((334,y+17,386,y+22),'#ffcb5a' if j>=7 else '#393936')
  if not j:
   text(im,(360,312),r['brand'] if r else 'LUMIX',16,'#f6b634',340,'mm')
   text(im,(360,349),r['title'] if r else 'Original',27,width=526,anchor='mm')
  yield 'ABCDELGHIJK'[j],im if not j else im.crop((232,32,488,288))
