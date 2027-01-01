"""Build the desktop-only GX9 artwork generator using the existing project."""
from pathlib import Path
import shutil,sys,os,subprocess,tempfile
p=Path(__file__).resolve().parent
c=Path(sys.argv[2]).resolve() if len(sys.argv)>2 else p/'gx9'
(p/'data').mkdir(exist_ok=True)
env=os.environ.copy()
zig=sys.argv[1] if len(sys.argv)>1 else 'zig'
s=(c/'can.c').read_text(encoding='utf8')
i=s.index('static int db_ok')
j=s.index('\n}',s.index('static const filmspec *spec_of(int film)\n{',i))+2
s=s[:i]+'''static filmspec custom[65];
static const filmspec *spec_of(int film) { return film ? custom+film : &SPEC_OFF; }
const filmspec *can_spec(int film) { return spec_of(film); }
'''+s[j:]
s=s.replace('film > 0 && film <= look_count() ? look_get(film)->name : "NOVA"','spec_of(film)->name').replace('look_get(film)->name','spec_of(film)->name')
with tempfile.TemporaryDirectory() as td:
 t=Path(td)
 (t/'art.c').write_bytes((s+'\n'+(p/'bridge.c').read_text(encoding='utf8')).encode())
 def run(args):subprocess.run([zig]+args,cwd=t,env=env,check=True)
 objs=[]
 for f in [t/'art.c',c/'gfx.c',c/'assets.c',c/'filmdb.c']:
  o=f.stem+'.obj';objs.append(o)
  run(['cc','-O2','-w','-fno-stack-protector','-ffreestanding','-DCUBE_HOST','-I'+str(c),'-c',str(f),'-o',o])
 run(['lld-link','/dll','/noentry','/nodefaultlib','/out:art.dll']+objs)
 shutil.copyfile(t/'art.dll',p/'data'/'GX9Render.dll')
