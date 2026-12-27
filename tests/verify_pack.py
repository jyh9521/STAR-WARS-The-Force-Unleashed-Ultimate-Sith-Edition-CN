"""Compare a virtual pack written by host.exe with the original pack and the data file sources."""
import argparse
import hashlib
import io
import json
from pathlib import Path
import sys

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import build_dat  # noqa: E402
import tfu  # noqa: E402

ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument('original')
ap.add_argument('virtual')
ap.add_argument('--locale', type=Path, nargs='*', default=[])
ap.add_argument('--intro', type=Path, default=Path(__file__).resolve().parents[1] / 'locales' / 'zh-CN' / 'intro.json')
a = ap.parse_args()
o, v = tfu.Pack(a.original), tfu.Pack(a.virtual)
assert len(o.data) == len(v.data) and o.names == v.names, 'size or names differ'
tr = {t: {k: tfu.breakable(s) for k, s in d.items()} for t, d in tfu.load_strings(a.locale).items()}
for d in tr.values():  # drawn with half-width glyphs under private codes
    for k in build_dat.SQUASHED.keys() & d.keys():
        d[k] = ''.join(chr(build_dat.PRIVATE + i) for i in range(len(d[k])))
intro = json.loads(a.intro.read_text('utf-8'))
same = changed = 0
at = 0
for i, n in enumerate(o.names):
    assert v.offset[i] == at, f'{n}: not contiguous'
    at = (at + v.size[i] + 15) & ~15
    x, y = o.read(i), v.read(i)
    if x == y:
        same += 1
        continue
    changed += 1
    low = n.lower()
    if low.endswith('.utf16'):
        (la, ra), (lb, rb) = tfu.parse_table(x), tfu.parse_table(y)
        assert la == lb and [k for k, _ in ra] == [k for k, _ in rb], n
        assert y.count(b'\n\0') and x.decode('utf-16').count('LOCALE_') == y.decode('utf-16').count('LOCALE_')
        for (k, p), (_, q) in zip(ra, rb):
            for lang in la:
                want = '' if lang in ('ru', 'pl') else tr.get(n, {}).get(k, p.get(lang)) if lang == 'en' else p.get(lang)
                assert (q.get(lang) or '') == (want or ''), (n, k, lang, q.get(lang), want)
    elif low.endswith('.a2f'):
        p, q = tfu.FontMetrics(x), tfu.FontMetrics(y)
        assert (p.em, p.line) == (q.em, q.line)
        assert q.boxes[q.map[32]][2] - q.boxes[q.map[32]][0] < 1.01 and 0x2002 in q.map, n
        for c, g in p.map.items():
            if q.map[c] == g:
                assert all(abs(s - t) < .01 for s, t in zip(p.boxes[g], q.boxes[g])), (n, c)
        for c, g in q.map.items():
            b = q.boxes[g]
            assert 0 <= b[0] < b[2] <= q.width and 0 <= b[1] < b[3] <= q.height, (n, c)
            assert c < 0x100 or c == 0x2002 or c not in p.map or q.map[c] >= p.count or q.map[c] == p.map[c]
    elif low.endswith('.subtitle.xml'):
        assert n == intro['subtitles'] and y == tfu.retire_subtitles(x), n
    else:
        im = Image.open(io.BytesIO(y))
        im.load()
        assert '/fonts/' in low, f'unexpected change: {n}'
print(f'{Path(a.original).name}: {same} assets identical, {changed} replaced, layout valid, '
      f'sha1 {hashlib.sha1(v.data).hexdigest()[:12]}')
