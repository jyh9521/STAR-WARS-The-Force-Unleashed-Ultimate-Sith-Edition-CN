"""Build SWTFU_CN.dat: translated strings plus the Chinese glyphs of every UI font."""
import argparse
import json
import math
import re
import struct
import zlib
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

import tfu

ROOT = Path(__file__).resolve().parents[1]
SCUM, SHARED, PCDX = 'Scum/Assets/Anark/fonts/', 'Shared/Assets/Anark/fonts/', 'Shared/Assets/Anark/fonts/PCDX/'
# Heading fonts carry this many texels per pixel in each direction.
SCALE = {'Korataki18': 2, 'Korataki28': 2}
# path, weight, style: plain, outline (dark edge) or metal (dark edge and a smooth light-to-grey gradient)
FONTS = [
    (SCUM + 'Eurostile_LT_Std12', 450, 'plain'), (SCUM + 'Eurostile_LT_Std16', 450, 'plain'),
    (SCUM + 'Eurostile_LT_Std19', 550, 'outline'), (SCUM + 'Eurostile_LT_Std_Bold10', 600, 'plain'),
    (SCUM + 'Eurostile_LT_Std_Bold12', 650, 'plain'), (SCUM + 'Eurostile_LT_Std_Ext_Two12', 400, 'plain'),
    (SCUM + 'Eurostile_LT_Std_Ext_Two14', 400, 'plain'), (SCUM + 'Eurostile_LT_Std_Ext_Two16', 400, 'plain'),
    (SCUM + 'Eurostile_LT_Std_Ext_Two18', 400, 'plain'), (SCUM + 'Eurostile_LT_Std_Ext_Two_Bold18', 750, 'plain'),
    (SCUM + 'Eurostile_LT_Std_Ext_Two_Bold19', 700, 'outline'), (SCUM + 'Eurostile_LT_Std_Ext_Two_Bold28', 750, 'plain'),
    (SCUM + 'Korataki18', 750, 'metal'), (SCUM + 'Korataki28', 750, 'metal'),
    (SCUM + 'Tahoma16', 400, 'plain'), (SCUM + 'Tahoma22', 400, 'plain'), (SHARED + 'Tahoma14', 400, 'plain'),
    (PCDX + 'Eurostile_LT_Std14', 550, 'plain'), (PCDX + 'Eurostile_LT_Std_Bold16', 650, 'outline'),
]
# The two largest font families only draw headings, so they carry the characters of short strings only.
HEADING = 24
SPOKEN = re.compile(r'SUBTITLE_|[A-Z]{5,9}\d')  # ids of dialogue lines
HEADING_FONTS = ('Korataki18', 'Korataki28', 'Eurostile_LT_Std_Ext_Two_Bold28')
# Punctuation that Latin fonts may contain in a narrow form; Chinese text needs the full-width form.
WIDE = set('“”‘’…—·')


def latin_cell(img, m, ch):
    x0, y0, x1, y1 = (round(v) for v in m.boxes[m.map[ord(ch)]])
    return img[y0:y1, x0:x1].astype(np.float32)


def analyse(img, m):
    """Vertical extent and colours of a capital letter, used to match the Chinese glyphs to it."""
    c = latin_cell(img, m, 'H')
    rows = np.nonzero(c[..., 3].max(1) > 127)[0]
    lum = c[..., :3].sum(2)
    solid = c[..., 3] > 200
    face = c[solid & (lum >= np.percentile(lum[solid], 70))][:, :3].mean(0)
    return rows[0], rows[-1] + 1, face


def cell_margin(style):
    return {'outline': 2, 'metal': 3}.get(style, 1)


def render(ch, font, size, line, centre, style, face):
    """One RGBA cell. All ideographs share a baseline, so strokes line up along a row of text."""
    w = size + cell_margin(style)
    # 0.88 em ascent / 0.12 em descent is the ideographic box of the source font.
    base = min(centre + 0.38 * size, line - 0.12 * size - 0.5)
    base = max(base, 0.88 * size - 0.5)
    im = Image.new('L', (w, line))
    ImageDraw.Draw(im).text(((w - size) / 2, round(base)), ch, font=font, fill=255, anchor='ls')
    a = np.asarray(im, np.float32) / 255
    out = np.zeros((line, w, 4), np.float32)
    if style in ('outline', 'metal'):
        p = np.pad(a, 1)
        edge = np.max([p[1 + dy:1 + dy + line, 1 + dx:1 + dx + w] * (1 if dx * dy == 0 else .7)
                       for dy in (-1, 0, 1) for dx in (-1, 0, 1)], axis=0)
        alpha = np.maximum(a, edge * .9)
        if style == 'metal':
            t = np.clip((np.arange(line) - (centre - size * .42)) / (size * .84), 0, 1)[:, None, None]
            face = np.array([240, 243, 247], np.float32) * (1 - t) + np.array([146, 153, 162], np.float32) * t
        out[..., :3] = face * (a / np.maximum(alpha, 1e-3))[..., None]
    else:
        alpha = a
        out[..., :3] = face
    out[..., 3] = alpha * 255
    return np.clip(out + .5, 0, 255).astype(np.uint8)


def dxt5(img):
    """Encode RGBA (h, w multiple of 4). Colour endpoints are the darkest and brightest visible texels."""
    h, w = img.shape[:2]
    b = img.reshape(h // 4, 4, w // 4, 4, 4).swapaxes(1, 2).reshape(-1, 16, 4).astype(np.int32)
    out = np.zeros((len(b), 16), np.uint8)
    out[:, 8:12] = 255
    live = np.nonzero(b[..., 3].any(1))[0]
    b = b[live]
    n = np.arange(len(b))
    a = b[..., 3]
    a0, a1 = a.max(1), a.min(1)
    a0 = np.where(a0 == a1, np.minimum(a0 + 1, 255), a0)
    a1 = np.where(a0 == a1, a1 - 1, a1)
    pal = np.stack([a0, a1] + [((7 - i) * a0 + i * a1) // 7 for i in range(1, 7)], 1)
    aidx = np.abs(a[:, :, None] - pal[:, None, :]).argmin(2).astype(np.uint64)
    abits = (aidx << (np.arange(16, dtype=np.uint64) * np.uint64(3))).sum(1, dtype=np.uint64)
    lum = b[..., :3].sum(2)
    vis = a > 0
    hi = b[n, np.where(vis, lum, -1).argmax(1), :3]
    lo = b[n, np.where(vis, lum, 9999).argmin(1), :3]

    def to565(c):
        return ((c[:, 0] * 31 + 127) // 255 << 11) | ((c[:, 1] * 63 + 127) // 255 << 5) | ((c[:, 2] * 31 + 127) // 255)

    def from565(v):
        r, g, bl = v >> 11, v >> 5 & 63, v & 31
        return np.stack([r << 3 | r >> 2, g << 2 | g >> 4, bl << 3 | bl >> 2], 1)

    c0, c1 = to565(hi), to565(lo)
    swap = c0 < c1
    c0, c1 = np.where(swap, c1, c0), np.where(swap, c0, c1)
    p0, p1 = from565(c0), from565(c1)
    cp = np.stack([p0, p1, (2 * p0 + p1) // 3, (p0 + 2 * p1) // 3], 1)
    ci = ((b[:, :, None, :3] - cp[:, None]) ** 2).sum(3).argmin(2).astype(np.uint32)
    ci[~vis] = 0
    cbits = (ci << (np.arange(16, dtype=np.uint32) * np.uint32(2))).sum(1, dtype=np.uint32)
    rec = np.zeros((len(b), 16), np.uint8)
    rec[:, 0], rec[:, 1] = a0, a1
    rec[:, 2:8] = abits.astype('<u8').view(np.uint8).reshape(-1, 8)[:, :6]
    rec[:, 8:10] = c0.astype('<u2').view(np.uint8).reshape(-1, 2)
    rec[:, 10:12] = c1.astype('<u2').view(np.uint8).reshape(-1, 2)
    rec[:, 12:16] = cbits.astype('<u4').view(np.uint8).reshape(-1, 4)
    out[live] = rec
    return out.tobytes()


def layout(count, cw, ch, sw, sh):
    """Smallest atlas (dimensions multiple of 4) that holds the Latin area plus `count` cells around it."""
    best = None
    for tw in range(max(sw, 1024), 4097 if ch > 48 else 2049, 128):
        pos, y = [], 1
        while len(pos) < count:
            x = sw + 1 if y < sh + 1 else 1
            pos += [(x + i * (cw + 1), y) for i in range((tw - x) // (cw + 1))]
            y += ch + 1
        th = max(sh, y + 3 & ~3)
        if th <= 4096 and (best is None or tw * th < best[0]):
            best = (tw * th, tw, th, pos[:count])
    if not best:
        raise SystemExit('too many characters for one atlas')
    return best[1:]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--locale', type=Path, nargs='+', help='folders with *.json strings; a missing folder is skipped',
                    default=[ROOT / 'locales' / 'zh-CN' / 'strings', ROOT / 'official'])
    ap.add_argument('--intro', type=Path, default=ROOT / 'locales' / 'zh-CN' / 'intro.json')
    ap.add_argument('--font', type=Path, default=ROOT / 'build' / 'fonts' / 'NotoSansSC-VF.ttf')
    ap.add_argument('--out', type=Path, default=ROOT / 'build' / 'data' / 'SWTFU_CN.dat')
    ap.add_argument('--fill', type=int, default=0, help='add this many common characters (capacity test)')
    ap.add_argument('--preview', type=Path, help='write a PNG of every composed atlas to this folder')
    a = ap.parse_args()
    files = ROOT / 'work' / 'extracted' / 'files'
    known = json.loads((ROOT / 'work' / 'extracted' / 'strings.json').read_text('utf-8'))

    tables = tfu.load_strings(a.locale, a.intro)
    for table, strings in tables.items():
        unknown = set(strings) - set(known[table])
        if unknown:
            raise SystemExit(f'ids not in {table}: {sorted(unknown)[:5]}')
    text = ''.join(s for t in tables.values() for s in t.values())
    chars = set(text) | WIDE
    # GB2312 level 1, only used to measure capacity.
    common = [bytes((h, l)).decode('gb2312') for h in range(0xB0, 0xD8) for l in range(0xA1, 0xFF)
              if (h, l) < (0xD7, 0xFA)]
    short = {c for t in tables.values() for k, s in t.items() if len(s) <= HEADING and not SPOKEN.match(k) for c in s}

    def wanted(c, fill):
        return sorted(x for x in c | WIDE | set(common[:fill]) if ord(x) > 0xFF or x in WIDE)
    chars, headings = wanted(chars, a.fill), wanted(short, a.fill // 2)
    covered = set(coverage(a.font))
    missing = [c for c in chars if ord(c) not in covered]
    if missing:
        raise SystemExit(f'font has no glyph for: {"".join(missing)}')

    meta = bytearray(struct.pack('<I', len(tables)))

    def put_str(s):
        b = s.encode('ascii')
        meta.extend(struct.pack('<H', len(b)) + b)
    for table, strings in tables.items():
        put_str(table)
        meta.extend(struct.pack('<I', len(strings)))
        for k, v in strings.items():
            put_str(k)
            w = tfu.breakable(v).encode('utf-16-le')
            meta.extend(struct.pack('<H', len(w) // 2) + w)
    meta.extend(struct.pack('<I', len(FONTS)))
    payload, fix = [], []
    for path, weight, style in FONTS:
        use = headings if path.endswith(HEADING_FONTS) else chars
        m = tfu.FontMetrics((files / (path + '.a2f')).read_bytes())
        img = np.asarray(Image.open(files / (path + '.dds')).convert('RGBA'))
        top, bottom, face = analyse(img, m)
        scale = SCALE.get(Path(path).name, 1)
        top, bottom, line = top * scale, bottom * scale, m.line * scale
        size = min(m.em, m.line - (3 if style == 'outline' else 1)) * scale
        font = ImageFont.truetype(str(a.font), size)
        font.set_variation_by_axes([weight])
        cw = size + cell_margin(style)
        tw, th, pos = layout(len(use) + 1, cw, line, m.width * scale, m.height * scale)
        atlas = np.zeros((th, tw, 4), np.uint8)
        for c, (x, y) in zip(use, pos):
            atlas[y:y + line, x:x + cw] = render(c, font, size, line, (top + bottom) / 2, style, face)
        atlases = [path + '.dds']
        if path.startswith(PCDX):
            atlases.append(path + '_KBAndMouse.dds')
        put_str(path + '.a2f')
        meta.extend(struct.pack('<I', len(atlases)))
        for s in atlases:
            put_str(s)
        meta.extend(struct.pack('<5I', scale, tw, th, m.width, m.height))
        fix.append(len(meta))
        meta.extend(struct.pack('<3I', 0, tw * th, len(use) + 2))
        # The last cell stays empty and serves both kinds of space.
        space = m.boxes[m.map[32]]
        for c, w in ((' ', scale), (tfu.VISIBLE, round(space[2] - space[0]) * scale)):
            meta.extend(struct.pack('<5H', ord(c), *pos[-1], w, line))
        for c, (x, y) in zip(use, pos):
            meta.extend(struct.pack('<5H', ord(c), x, y, cw, line))
        payload.append(dxt5(atlas))
        if a.preview:
            a.preview.mkdir(parents=True, exist_ok=True)
            atlas[:m.height * scale, :m.width * scale] = np.asarray(Image.fromarray(img).crop(
                (0, 0, m.width, m.height)).resize((m.width * scale, m.height * scale), Image.BICUBIC))
            Image.fromarray(atlas).save(a.preview / (Path(path).name + '.png'))
        print(f'{Path(path).name}: size {size}, cell {cw}x{line}, atlas {tw}x{th}, {len(use)} characters')
    # Whole files to replace: the opening movie gets subtitles for its text crawl.
    extra = {}
    if a.intro.exists():
        intro = json.loads(a.intro.read_text('utf-8'))
        extra[intro['movie']] = tfu.merge_subtitles((files / intro['movie']).read_bytes(), intro['lines'])
    meta.extend(struct.pack('<I', len(extra)))
    for name, data in extra.items():
        put_str(name)
        meta.extend(struct.pack('<I', len(data)) + data)
    at = 16 + len(meta)
    for o, p in zip(fix, payload):
        struct.pack_into('<I', meta, o, at)
        at += len(p)
    crc = 0  # part of the header hash, so new glyph images also renew the plugin's cache
    for p in payload:
        crc = zlib.crc32(p, crc)
    a.out.parent.mkdir(parents=True, exist_ok=True)
    with open(a.out, 'wb') as f:
        f.write(struct.pack('<4s3I', b'SFCN', 2, len(meta), crc) + meta)
        for p in payload:
            f.write(p)
    print(f'{a.out}: {sum(map(len, tables.values()))} strings, {len(chars)} characters, {at} bytes')


def coverage(path):
    from fontTools.ttLib import TTFont
    with TTFont(path, lazy=True) as f:
        return list(f.getBestCmap())


if __name__ == '__main__':
    main()
