"""Typeset sample lines from the fonts inside a virtual pack, using the glyph boxes as the game does."""
import io
import sys
from pathlib import Path

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import tfu  # noqa: E402

p = tfu.Pack(sys.argv[1])
idx = {n: i for i, n in enumerate(p.names)}
sheet, y = Image.new('RGB', (1500, 1100), (52, 60, 72)), 4
d = ImageDraw.Draw(sheet)
for n in p.names:
    if not n.endswith('.a2f') or '/ru' in n.lower() or '/pl' in n.lower() or 'Arial' in n:
        continue
    m = tfu.FontMetrics(p.read(idx[n]))
    for dds in (n[:-4] + '.dds', n[:-4] + '_KBAndMouse.dds'):
        if dds not in idx:
            continue
        im = Image.open(io.BytesIO(p.read(idx[dds]))).convert('RGBA')
        x = 250
        d.text((4, y + 4), dds.split('/')[-1][:-4], fill='white')
        for c in sys.argv[2]:
            if ord(c) not in m.map:
                continue
            k = 1 if im.width < m.width * 1.5 else round(im.width / m.width)  # texels per pixel
            box = tuple(round(v * k) for v in m.boxes[m.map[ord(c)]])
            g = im.crop(box)
            g = g.resize((max(1, g.width // k), g.height // k), Image.LANCZOS)
            sheet.paste(g, (x, y), g)
            x += g.width
        y += m.line + 8
sheet.crop((0, 0, 1500, y)).save(sys.argv[3])
