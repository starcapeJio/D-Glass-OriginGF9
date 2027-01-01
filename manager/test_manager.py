"""Offline round trip with generated diagnostic data. No user LUTs required."""
import tempfile
import zipfile
from pathlib import Path
import films as f
import package as pkg


def run(root):
    cube = root / 'Warm.cube'
    cube.write_text('LUT_3D_SIZE 2\n'+''.join(
        f'{r} {g*.94} {b*.80}\n' for b in range(2) for g in range(2) for r in range(2)))
    rows = f.loadfile(cube)
    rows.append(f.entry(f.core.LutEntry('Mono', f.core.pack_lut(f.core.make_builtin_ycc('mono')))))
    f.saveproject(root/'test.gf9lib', rows, [1,0])
    loaded, order = f.openproject(root/'test.gf9lib')
    items = [loaded[i] for i in order]
    assert items[0]['e'].name == 'Mono'
    assert pkg.preview(items[0], items).size == (720,432)
    out = root/'library.zip'
    pkg.export(out, items)
    with zipfile.ZipFile(out) as z:
        assert len(z.namelist()) == 83 and 'GF9LDR.BIN' not in z.namelist()
        assert z.testzip() is None
        data = z.read('GF9LUTS.BIN')
        assert f.core.unpack_gf10luts(data)[1][1].packed_table == rows[0]['e'].packed_table
    items[1]['style'] = '森林'
    pkg.export(root/'art.zip', items, mode='art', existing=data)
    try:
        pkg.export(root/'wrong.zip', items[::-1], mode='art', existing=data)
    except ValueError:
        pass
    else:
        raise AssertionError('mismatched library was accepted')
    print('PASS: import, project, preview, export, artwork and order guard')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as temp:
        run(Path(temp))
