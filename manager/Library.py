import tkinter as tk
from tkinter import filedialog as fd,messagebox as mb,ttk
from PIL import ImageTk,ImageOps
from films import *
from package import export,preview
from copy import deepcopy
import queue,sys,threading,traceback
bg='#191a1a';panel='#252627';white='#eeeae3';gold='#f5b941';dim='#b5b4af'
w=tk.Tk();w.title('GF9   /   Film Library     ·     RC3.1   /   2.0');w.configure(bg=bg)
w.option_add('*Font',('Microsoft YaHei UI',10))
w.geometry('1130x735');w.minsize(985,670)
if '--test' in sys.argv:w.withdraw()
lib=[];card=[];sel=-1;dirty=False;busy=False;shown=[];sample=None;events=queue.Queue()
def frame(p,**kw):
 f=tk.Frame(p,bg=bg);f.pack(**kw);return f
def label(p,t,color=white,s=10):
 a=tk.Label(p,text=t,bg=bg,fg=color,font=('Microsoft YaHei UI',s));a.pack(side='left',padx=3);return a
def btn(p,t,f,primary=False):
 b=tk.Button(p,text=t,command=f,relief='flat',borderwidth=0,bg=gold if primary else '#353638',fg=bg if primary else white,padx=9,pady=6,activebackground='#bb8b39',cursor='hand2')
 b.pack(side='left',padx=2);return b
def field(p,width):
 v=tk.StringVar();e=tk.Entry(p,textvariable=v,width=width,bg=panel,fg=white,insertbackground=gold,relief='flat');e.pack(side='left',fill='x',expand=True,ipady=6,padx=3)
 return v
def box(p):
 a=tk.Listbox(p,bg=panel,fg=white,selectbackground='#815923',selectforeground='white',width=27,relief='flat',borderwidth=0,activestyle='none',highlightthickness=0,exportselection=False,font=('Microsoft YaHei UI',10))
 a.pack(fill='both',expand=True,pady=7);return a
top=frame(w,fill='x',padx=14,pady=12)
label(top,'GF9   /   FILM LIBRARY',gold,14)
btn(top,'导入 LUT',lambda:importfiles(),True);btn(top,'打开项目',lambda:openlib());btn(top,'保存项目',lambda:save())
btn(top,'新建项目',lambda:resetlib())
mode=ttk.Combobox(top,state='readonly',values=['换库','仅外观','完整包'],width=8)
if not (ROOT/'GF9LDR.BIN').is_file():mode.config(values=['换库','仅外观'])
mode.current(0);mode.pack(side='left',padx=6)
btn(top,'导出 SD 包',lambda:exportzip(),True)
status=label(frame(w,side='bottom',fill='x',padx=15,pady=10),'机内名称决定分类  ·  自定义名称可使用 Fuji、Kodak、Leica、GR 或 French 前缀。',dim)
body=frame(w,fill='both',expand=True,padx=12)
left=frame(body,side='left',fill='y',padx=4);right=frame(body,side='right',fill='y',padx=4);mid=frame(body,side='left',fill='both',expand=True,padx=12)
count=label(frame(left,fill='x'),'电脑胶卷库',gold,11)
query=field(frame(left,fill='x',pady=7),19)
label(frame(right,fill='x'),'相机清单',gold,11);usage=label(frame(right,fill='x',pady=10),'',dim)
lbox=box(left);rbox=box(right)
row=frame(left,fill='x');btn(row,'加入相机 →',lambda:change('add'),True);btn(row,'删除',lambda:change('delete'))
row=frame(right,fill='x');btn(row,'↑',lambda:change('up'));btn(row,'↓',lambda:change('down'));btn(row,'移出',lambda:change('remove'));btn(row,'清空',lambda:change('clear'))
row=frame(mid,fill='x');label(row,'预览',gold,11);btn(row,'选择照片',lambda:photo());btn(row,'胶卷罐',lambda:photo(True))
canvas=tk.Canvas(mid,height=287,bg='#121212',bd=0,highlightthickness=0);canvas.pack(fill='both',expand=True,pady=8)
fields={}
for k,name in [('name','机内名称'),('title','罐体标题'),('brand','品牌标识'),('scene','适合场景')]:
 row=frame(mid,fill='x',pady=2);label(row,name,dim);fields[k]=field(row,27)
row=frame(mid,fill='x',pady=4);label(row,'罐体配色',dim)
color=ttk.Combobox(row,state='readonly',width=12);color.pack(side='left',padx=4)
btn(row,'应用修改',lambda:apply(),True);btn(row,'替换选中槽',lambda:change('replace'))
label(frame(mid,fill='x'),'压缩图块预览 · 场景留空自动推断 · 修改后点「应用修改」',dim,9)
def say(t):status.config(text=t)
def changed():
 global dirty
 dirty=True;w.title('GF9   /   Film Library     ·     RC3.1   /   2.0    *')
def draw(*_):
 canvas.delete('all')
 if sel<0:
  canvas.create_text(canvas.winfo_width()//2,canvas.winfo_height()//2,text='导入 LUT，双击左侧胶卷加入相机清单',fill=gold,font=('Microsoft YaHei UI',11))
  return
 r=lib[sel]
 if sample is None:im=preview(r,[lib[i] for i in card])
 else:
  im=Image.fromarray(core.apply_hw_lut_to_rgb(np.asarray(sample),r['e'].packed_table))
  im.paste(sample.crop((0,0,360,384)),(0,0));text(im,(12,24),'原图',15);text(im,(376,24),r['title'],15)
  ImageDraw.Draw(im).line((360,0,360,384),gold,2)
 x,y=canvas.winfo_width(),canvas.winfo_height()
 if min(x,y)<20:return
 im.thumbnail((x,y),Image.Resampling.LANCZOS)
 canvas.image=ImageTk.PhotoImage(im);canvas.create_image(x//2,y//2,image=canvas.image)
def pickcolor(event):
 global sample
 if busy or sel<0:return
 sample=None
 apply()
color.bind('<<ComboboxSelected>>',pickcolor)
def focus(i):
 global sel
 sel=i
 for k,v in fields.items():v.set(('' if i<0 else lib[i]['e'].name if k=='name' else lib[i][k]))
 color.config(values=(['原罐'] if i>=0 and lib[i]['ref'] else [])+list(COLORS))
 color.set(lib[i]['style'] if i>=0 else '')
 draw()
def refresh(slot=None):
 global shown
 count.config(text='电脑胶卷库   '+str(len(lib)));usage.config(text=f'{len(card)} / 64    ·    按此顺序导出')
 shown=[j for j,r in enumerate(lib) if query.get().lower() in (r['e'].name+' '+r['title']+' '+r['brand']).lower()]
 lbox.delete(0,'end');rbox.delete(0,'end')
 for j in shown:lbox.insert('end',('  ●  ' if j in card else '      ')+lib[j]['e'].name)
 for j,i in enumerate(card):rbox.insert('end',f'  {j+1:02}    '+lib[i]['e'].name)
 if sel in shown:
  n=shown.index(sel);lbox.selection_set(n);lbox.see(n)
 if card and slot is not None:
  n=min(slot,len(card)-1);rbox.selection_set(n);rbox.see(n)
 focus(sel)
def getslot():return rbox.curselection()[0] if rbox.curselection() else None
def onright(e):
 n=getslot()
 if n is None:return
 focus(card[n]);lbox.selection_clear(0,'end')
 if sel in shown:
  j=shown.index(sel);lbox.selection_set(j);lbox.see(j)
def change(op):
 if busy:return
 n=getslot()
 if op=='clear':
  if not mb.askyesno('清空相机清单','电脑库会保留，确认清空右侧清单？'):return
  card.clear()
 elif sel<0:return
 elif op=='add':
  if sel in card:return say('已在相机清单中。')
  if len(card)>=64:return say('清单已满。选中右侧槽位后，再选左侧新胶卷，点击「替换选中槽」。')
  card.append(sel);n=len(card)-1
 elif op=='delete':
  if not mb.askyesno('删除胶卷','从项目和相机清单中删除当前胶卷？源文件会保留。'):return
  card[:]=[i-(i>sel) for i in card if i!=sel];lib.pop(sel);focus(min(sel,len(lib)-1))
 elif n is None:return say('请先点选右侧要操作的槽位。')
 elif op=='remove':card.pop(n)
 elif op=='replace':
  if sel in card:return say('此款已在清单中，请用上下箭头调整顺序。')
  card[n]=sel
 else:
  j=n+(1 if op=='down' else -1)
  if not 0<=j<len(card):return
  card[n],card[j]=card[j],card[n];n=j;focus(card[n])
 changed();refresh(n);say('已更新相机清单。请保存项目，导出后再复制到卡。')
def apply():
 if sel<0 or busy:return
 name=fields['name'].get().strip()
 if not name or name!=core.sanitize_ascii_name(name):return mb.showwarning('名称无效','机内名称请用 1–23 个可打印英文字符或数字，避免连续空格或下划线。')
 if any(i!=sel and x['e'].name.lower()==name.lower() for i,x in enumerate(lib)):return mb.showwarning('重名','请修改机内名称。')
 r=lib[sel];r['e'].name=name
 for k in ['title','brand','scene']:r[k]=fields[k].get().strip()[:24]
 r['title']=r['title'] or name;r['brand']=r['brand'] or 'STUDIO'
 r['style']=color.get()
 changed();refresh(getslot());say('已应用。选择配色可自动绘制自定义罐体。')
def photo(reset=False):
 global sample
 if reset:sample=None
 else:
  f=fd.askopenfilename(filetypes=[('照片','*.jpg *.jpeg *.png *.bmp')])
  if not f:return
  with Image.open(f) as v:sample=ImageOps.fit(ImageOps.exif_transpose(v).convert('RGB'),(720,384))
 draw()
def unique(r):
 a=r['e'];n=a.name;j=1;names={x['e'].name.lower() for x in lib}
 while a.name.lower() in names:
  j+=1;t=' '+str(j);a.name=n[:23-len(t)].rstrip()+t
 lib.append(r)
def importfiles():
 if busy:return
 paths=fd.askopenfilenames(filetypes=[('LUT','*.cube *.gx3 *.bin')])
 if not paths:return
 old=len(lib);errors=[];n=getslot()
 for f in paths:
  try:
   for r in loadfile(f):unique(r)
  except Exception as e:errors.append(Path(f).name+'  '+str(e))
 if len(lib)>old:
  changed();query.set('');focus(old);refresh(n);say(f'已导入 {len(lib)-old} 款到电脑库。选中后加入清单，或替换右侧槽位。')
 if errors:mb.showerror('部分文件导入失败','\n'.join(errors[:6]))
def save():
 global dirty
 p=fd.asksaveasfilename(defaultextension='.gf9lib',filetypes=[('GF9 项目','*.gf9lib')])
 if not p:return False
 saveproject(p,lib,card);dirty=False;w.title('GF9   /   '+Path(p).name);say('项目已保存，包含 LUT 和自定义设置。');return True
def confirm():
 if busy:return False
 if not dirty:return True
 a=mb.askyesnocancel('项目有改动','先保存当前项目？')
 return a==False or (a and save())
def openlib():
 global lib,card,dirty
 if not confirm():return
 p=fd.askopenfilename(filetypes=[('GF9 项目','*.gf9lib')])
 if not p:return
 lib,card=openproject(p);dirty=False;focus(0 if lib else -1);query.set('');refresh();w.title('GF9   /   '+Path(p).name)
def resetlib():
 global lib,card,dirty,sample
 if not confirm():return
 lib=[];card=[];dirty=False;sample=None
 focus(-1);query.set('');refresh();w.title('GF9 / Film Library')
 say('导入自己的 LUT 以开始。')
def exportzip():
 global busy
 if busy:return
 if not card:return say('先从电脑库加入至少一款胶卷。')
 kind=['library','art','full'][mode.current()]
 existing=None
 if kind=='art':
  path=fd.askopenfilename(title='选择当前卡或备份中的 GF9LUTS.BIN 以核对清单',filetypes=[('GF9 LUT 库','*.bin')])
  if not path:return
  existing=Path(path).read_bytes()
  core.unpack_gf10luts(existing)
  hint='仅更新 G9F 图块，不含预设和 LDR。合并复制，保留原有 DAT 文件。'
 else:
  hint=('包含 RC3.1 单行版 LDR。' if kind=='full' else '保留现有 RC2 / RC3 系列 LDR。')+'本包含默认预设。请先备份 G9F 和 CFG，再成套替换 GF9LUTS.BIN 与 G9F。'
  if not mb.askokcancel('确认导出内容',hint+'\n只生成 ZIP，不直接写卡。'):return
 p=fd.asksaveasfilename(initialfile=f'GF9-{len(card)}-{kind}.zip',defaultextension='.zip',filetypes=[('SD 资源包','*.zip')])
 if not p:return
 rows=deepcopy([lib[i] for i in card]);busy=True;say('正在生成卡包…')
 def job():
  try:export(p,rows,lambda i,n:events.put(('work',f'生成胶卷资源    {i} / {n}' if n else '校验图块与动画…')),kind,existing);events.put(('ok',hint+'\n'+p))
  except Exception as e:events.put(('err',str(e)))
 threading.Thread(target=job,daemon=True).start()
def poll():
 global busy
 while not events.empty():
  typ,msg=events.get()
  if typ=='work':say(msg)
  else:
   busy=False
   if typ=='ok':say('已校验导出包。');mb.showinfo('导出完成',msg)
   else:mb.showerror('导出失败',msg)
 w.after(65,poll)
def on_error(a,b,c):
 if '--test' in sys.argv:
  traceback.print_exception(a,b,c);raise SystemExit(1)
 mb.showerror('操作失败',str(b))
w.report_callback_exception=on_error
w.protocol('WM_DELETE_WINDOW',lambda:w.destroy() if confirm() else None)
lbox.bind('<<ListboxSelect>>',lambda e:focus(shown[lbox.curselection()[0]]) if lbox.curselection() else None)
lbox.bind('<Double-Button-1>',lambda e:change('add'))
rbox.bind('<<ListboxSelect>>',onright)
query.trace_add('write',lambda *_:refresh(getslot()))
canvas.bind('<Configure>',draw)
refresh();poll()
if '--test' in sys.argv:
 w.update();assert not lib and not card
 lib.append(entry(core.LutEntry('Test',core.pack_lut(core.make_builtin_ycc('identity')))))
 focus(0);change('add');assert card==[0]
 for k in COLORS:
  color.set(k);pickcolor(None);assert lib[sel]['style']==k
  assert can(lib[sel]).size==(227,227)
 dirty=False;resetlib();w.update();assert not lib and not card
 w.destroy()
else:w.mainloop()
