"""LUT client simulation. Files, screen, button activity and time are simulated."""
from pathlib import Path
import sys,json,struct,hashlib,re,zipfile,csv,gc
from copy import copy
P=Path(__file__).resolve().parent
work=P.parent
out=P/'out'
ld=(out/'GF9LDR.BIN').read_bytes()
ram=b""
def h(b):return hashlib.sha256(b).hexdigest()
def verify(condition,where):
 if not condition: raise ValueError(where)
sy={b:int(a,16) for a,b in re.findall(r'^(0x\w+)\s+(\w+)',(out/'gf9ldr.sym').read_text(),re.M)}
defs={k:int(v,0) for k,v in re.findall(r'^#define\s+GF10_(\w+)\s+(0x[0-9a-fA-F]+|[0-9]+)u?\b',(P/'gf9_m1_map.h').read_text(),re.M)}
import unicorn as U
from unicorn.arm_const import *
check=verify
sha=h

R0,R1,R2,R3=UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3
SP,LR,PC=UC_ARM_REG_SP,UC_ARM_REG_LR,UC_ARM_REG_PC
rw=U.UC_PROT_READ|U.UC_PROT_WRITE
base=sy['g_ldr_hdr'];ctrl=sy['g_ctrl'];stop=0x7000000;fb=defs['OSD0']
size=720*480*4
class App:
 def __init__(self,pack,files=None):
  self.u=u=U.Uc(U.UC_ARCH_ARM,U.UC_MODE_THUMB)
  self.r=u.reg_read;self.w=u.reg_write
  self.fs=dict(files or {}); self.fds={};self.log=[];self.events=[];self.calls={}
  if pack is not None:self.fs['GF9LUTS.BIN']=pack
  self.now=1000;self.seq=0;self.owner=False;self.lcd=True;self.readonly=False;self.short=1<<21
  self.finished=False;self.start=sy['m4_worker_task'];self.failwrite=set()
  u.mem_map(base,0x65000,rw)
  u.mem_protect(base,0xc000,U.UC_PROT_ALL);u.mem_write(base,ld)
  u.mem_map((fb&~4095)-4096,((size+4095)&~4095)+12288,rw)
  u.mem_write(fb-4096,b'\xa5'*4096);u.mem_write(fb+size,b'\x5a'*4096)
  u.mem_map(defs['LUT_HOOK_SITE']&~4095,4096,U.UC_PROT_READ);u.mem_map(stop,0x1000,U.UC_PROT_READ|U.UC_PROT_EXEC)
  u.mem_map(0x6000000,0x10000,rw)
  for p in {defs[k]&~4095 for k in ('UI_APP','UI_SCREEN','PB1_TEXT_BASE','SWAP_SITE','DRV0_STATUS_U32','RAW_KEYS_VA')}:
   u.mem_map(p,4096,U.UC_PROT_READ)
   if p<len(ram):u.mem_write(p,ram[p:p+4096])
  if not ram:
   for k,v in dict(PB1_TEXT_BASE=0x44414f4c,UI_APP=1,UI_SCREEN=0x1001,DRV0_STATUS_U32=3,SWAP_SITE=0xb5704a40).items():self.put(defs[k],v)
  self.w(SP,base+0x10000);self.w(LR,stop|1);self.w(R0,ctrl)
  self.spmin=self.r(SP)
  names='fw_sys_ticks fw_dly_tsk fw_fs_open fw_fs_close fw_fs_read fw_fs_write fw_irq_lock fw_irq_restore fw_dcache_clean fw_dcache_clean_inv journal_remount_cnt journal_end_clean disp_install disp_lcd_ready disp_installed disp_ensure_installed disp_owned disp_own disp_release disp_poll disp_alive disp_front disp_state disp_remove ui_request_redraw ui_hook_install ui_hook_remove lut_hook_install lut_hook_remove key_hook_install key_hook_remove key_pop'.split()
  self.ports={sy[n]&~1:n for n in names}
  for p in self.ports:u.hook_add(U.UC_HOOK_CODE,self.api,begin=p,end=p)
 def word(self,p):return int.from_bytes(self.u.mem_read(p,4),'little')
 def put(self,p,v):self.u.mem_write(p,struct.pack('<I',v))
 def c(self,o):return self.word(ctrl+o)
 def api(self,u,addr,n,ctx):
  fn=self.ports[addr];self.calls[fn]=self.calls.get(fn,0)+1
  a,b,c=[self.r(k) for k in (R0,R1,R2)]
  rc=0;self.spmin=min(self.spmin,self.r(SP))
  if fn=='fw_dly_tsk':
   self.now+=a;self.start=self.r(LR);self.paused=True
   self.w(R0,0);u.emu_stop();return
  if fn=='fw_sys_ticks':rc=self.now
  if fn=='fw_fs_open':
   path=bytes(u.mem_read(b,48)).split(b'\0')[0].decode().split('\\')[-1]
   if c==2 and path not in self.fs and re.fullmatch(r'G9[A-Z0-9][0-9]{2}\.BIN',path):
    asset=P/'SD/G9F'/path
    if asset.is_file():self.fs[path]=asset.read_bytes()
   if c==2 and path not in self.fs or c==1 and (self.readonly or path in self.failwrite):rc=-1
   else:
    if c==1:self.fs[path]=b''
    self.fds[a]=(path,0)
   self.log.append((path,c,rc))
  if fn=='fw_fs_close':self.fds.pop(a,None)
  if fn in ('fw_fs_read','fw_fs_write'):
   path,pos=self.fds[a]
   if fn=='fw_fs_read':
    data=self.fs[path][pos:pos+min(c,self.short)]
    if data:u.mem_write(b,data)
    rc=len(data)
   else:
    data=bytes(u.mem_read(b,c));self.fs[path]+=data;rc=c
   self.fds[a]=(path,pos+rc)
  if fn in ('disp_lcd_ready','disp_installed','disp_ensure_installed'):rc=int(self.lcd)
  if fn.endswith('_install'):rc=1
  if fn=='disp_own':self.owner=self.lcd;rc=int(self.owner)
  if fn=='disp_owned':rc=int(self.owner)
  if fn=='disp_release':self.owner=False
  if fn=='disp_front' and self.owner:rc=fb
  if fn=='key_pop' and self.events:
   self.put(a,self.events.pop(0));rc=1
  self.w(R0,rc&0xffffffff);self.w(PC,self.r(LR))
 def step(self,n=1):
  for _ in range(n):
   self.paused=False
   try:self.u.emu_start(self.start,stop,timeout=5000000)
   except Exception as ex:raise RuntimeError((ex,hex(self.r(PC)),hex(self.r(LR)),self.calls,self.log[-6:]))
   if self.r(PC)==stop:self.finished=True;break
   check(self.paused,('timeout',hex(self.r(PC)),self.now))
 def boot(self):
  self.step(110)
  return self.info()
 def info(self):
  return {k:self.c(i) for i,k in [(0xec,'stage'),(0x40,'count'),(0x50,'crc_ok'),(0x58,'active'),(0x6c,'fail_stage'),(0x80,'open'),(0x8c,'cursor'),(0x90,'renders'),(0xd0,'saves'),(0xd4,'cfg_rc'),(0xd8,'last_saved')]}
 def cmd(self,v,arg=0):
  self.seq+=1
  for o,w in [(0x20,v),(0x54,arg),(0x24,self.seq)]:self.put(ctrl+o,w)
  self.step()
  check(self.c(0x28)==self.seq,'command not acknowledged')
  return struct.unpack('<i',self.u.mem_read(ctrl+0x2c,4))[0]
 def keys(self,*events):
  for e in events:
   self.events.append(defs['K_'+e] if isinstance(e,str) else e);self.step()
 def pixels(self):
  check(bytes(self.u.mem_read(fb-4096,4096))==b'\xa5'*4096 and bytes(self.u.mem_read(fb+size,4096))==b'\x5a'*4096,'OSD bounds')
  return bytes(self.u.mem_read(fb,size))
 def output(self):
  u=self.u;saved=u.context_save()
  try:
   f=0x6000000;desc=f+0x5000
   u.mem_write(f,b'\0'*0x4000)
   aa=bytearray(64);aa[:4]=struct.pack('<I',f);aa[0x30]=0x16
   u.mem_write(desc,bytes(aa))
   self.w(R0,desc);self.w(SP,f+0xf000);self.w(LR,stop|1)
   end=defs['LUT_STOCK_CONSUMER']
   u.emu_start(sy['gf10_lut_hook'],end,timeout=1000000)
   check(self.r(PC)==end,'timeout: consumer')
   data=bytes(u.mem_read(f+0x14e4,2936))
   check((data[4]==7 and data[8]==7) or data==bytes(2936),'frame marker')
   return data[12:]
  finally:u.context_restore(saved)
 def strength(self):return self.u.mem_read(sy['s_cfg']+6,1)[0]
 def finish(self):
  status=self.cmd(5)
  return status==0 and self.finished and self.c(0x58)==self.c(0x3c)==0 and not self.owner and not self.fds


def boot(pkg,fs=None,cls=App):
 a=cls(pkg,fs);a.boot()
 n=(len(pkg)-32)//2960
 verify(a.c(0xec)==5 and a.c(0x40)==a.c(0x50)==n,a.info())
 return a

