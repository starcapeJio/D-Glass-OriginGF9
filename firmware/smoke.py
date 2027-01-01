"""Exercise the built LDR with a local, extracted GF9 library in emulated RAM."""
import sys
from pathlib import Path
import camera_core as c

root = Path(sys.argv[1])
pack = (root/'GF9LUTS.BIN').read_bytes()
fs = {p.name:p.read_bytes() for p in (root/'G9F').iterdir()
      if p.suffix.upper() in ('.DAT','.BIN')}
a = c.boot(pack, fs)
a.keys(0x10000000, 'RIGHT')
def state():
    return a.u.mem_read(c.sy['s_shelf'], 1)[0]
c.verify(state()==1 and a.c(0x58)==1, a.info())
a.pixels()
a.keys('UP', 'DOWN')
for frame in range(13):
    c.verify(state()==15+frame, state())
    a.now += 110
    a.step()
    a.pixels()
c.verify(state()==28, state())
a.keys('LEFT','FN3','MENU','QMENU_FN2','MENU')
for frame in range(15):
    a.now += 110
    a.step()
c.verify(not a.c(0x80) and not a.fds, a.info())
c.verify(a.fs['C01B.DAT']!=fs['C01B.DAT'], 'preset unchanged')
a = c.boot(pack, a.fs)
c.verify(a.c(0x58)==1 and a.strength()==80, a.info())
print('PASS', a.c(0x40), 'shelf, transition, save, close and restart')
