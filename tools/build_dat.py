"""Build SWTFU_CN.dat: translated strings plus the Chinese glyphs of every UI font."""
import argparse
import json
import math
import re
import struct
import zlib
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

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
# The scene draws these strings at about half height. They get their own characters, half as wide.
SQUASHED = {'MENU_INGAME_PAUSED_TITLE': .5}
PRIVATE = 0xE000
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


def narrow_width(width, factor):
    return round(width * factor)


def movie_masks(font_path, intro, subs):
    """Coverage masks of the Chinese text for the opening movie: (x, y, width, height, first frame, end frame, bytes).
    Order: the title card, the crawl as a flat page, then one mask of two planes per spoken line."""
    def face(size, weight):
        f = ImageFont.truetype(str(font_path), size)
        f.set_variation_by_axes([weight])
        return f

    def plain(im):
        return np.asarray(im, np.uint8).tobytes()
    out = []
    f = face(80, 350)
    im = Image.new('L', (max(math.ceil(f.getlength(t)) for t in intro['card']) + 4, 104 * len(intro['card']) + 8))
    for i, t in enumerate(intro['card']):
        ImageDraw.Draw(im).text((2, 80 + 104 * i), t, font=f, fill=255, anchor='ls')
    out.append((112, (720 - im.height) // 2, *im.size, 0, 0, plain(im)))

    # The page is as wide as a paragraph; every full line has the same number of characters.
    width, pitch, gap = 1024, 98, 60
    cell = width // max(len(t) for p in intro['crawl'] for t in p)
    f, y = face(cell - 3, 800), 190
    im = Image.new('L', (width, y + sum(pitch * len(p) + gap for p in intro['crawl'])))
    d = ImageDraw.Draw(im)
    d.text((width / 2, 100), '　'.join(intro['title']), font=face(96, 800), fill=255, anchor='ms')
    for p in intro['crawl']:
        for t in p:
            for i, c in enumerate(t):
                d.text((i * cell + 1, y + cell * .88), c, font=f, fill=255, anchor='ls')
            y += pitch
        y += gap
    out.append((0, 0, *im.size, 0, 0, plain(im)))

    f = face(32, 550)
    for text, start, end in subs:
        w = math.ceil(f.getlength(text)) + 8
        im = Image.new('L', (w, 44))
        ImageDraw.Draw(im).text((4, 32), text, font=f, fill=255, anchor='ls')
        edge = im.filter(ImageFilter.MaxFilter(5)).filter(ImageFilter.GaussianBlur(.7))
        if w > 1200:
            raise SystemExit(f'line too long for the opening movie: {text}')
        out.append(((1280 - w) // 2 & ~1, 610, w, 44, round(start * 29.97), round(end * 29.97), plain(im) + plain(edge)))
    return out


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

    tables = tfu.load_strings(a.locale)
    for table, strings in tables.items():
        unknown = set(strings) - set(known[table])
        if unknown:
            raise SystemExit(f'ids not in {table}: {sorted(unknown)[:5]}')
    narrow = {}  # private character -> (character, width factor)
    for t in tables.values():
        for k in SQUASHED.keys() & t.keys():
            codes = [chr(PRIVATE + len(narrow) + i) for i in range(len(t[k]))]
            narrow.update(zip(codes, ((c, SQUASHED[k]) for c in t[k])))
            t[k] = ''.join(codes)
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
    missing = [c for c in chars if ord(narrow.get(c, c)[0]) not in covered]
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
        use = sorted(set(use) | set(narrow))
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
            glyph, k = narrow.get(c, (c, 1))
            cell = render(glyph, font, size, line, (top + bottom) / 2, style, face)
            if k != 1:
                cell = np.asarray(Image.fromarray(cell).resize((narrow_width(cw, k), line), Image.BOX))
            atlas[y:y + line, x:x + cell.shape[1]] = cell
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
            meta.extend(struct.pack('<5H', ord(c), x, y, narrow_width(cw, narrow[c][1]) if c in narrow else cw, line))
        payload.append(dxt5(atlas))
        if a.preview:
            a.preview.mkdir(parents=True, exist_ok=True)
            atlas[:m.height * scale, :m.width * scale] = np.asarray(Image.fromarray(img).crop(
                (0, 0, m.width, m.height)).resize((m.width * scale, m.height * scale), Image.BICUBIC))
            Image.fromarray(atlas).save(a.preview / (Path(path).name + '.png'))
        print(f'{Path(path).name}: size {size}, cell {cw}x{line}, atlas {tw}x{th}, {len(use)} characters')
    # The opening movie has English text in the picture. The plugin paints this over it, and also draws the two
    # spoken lines, because the movie plays before the subtitle option can be reached.
    intro = json.loads(a.intro.read_text('utf-8'))
    sub = (files / intro['subtitles']).read_bytes()
    masks = movie_masks(a.font, intro, [(tables[intro['table']][k], x, y) for k, x, y in tfu.subtitle_lines(sub)
                                        if k in tables[intro['table']]])
    data = tfu.retire_subtitles(sub) if len(masks) > 2 else sub
    meta.extend(struct.pack('<I', 1))
    put_str(intro['subtitles'])
    meta.extend(struct.pack('<I', len(data)) + data)
    record = len(meta)
    meta.extend(struct.pack('<4I', *intro['size'], len(masks)))
    for *numbers, px in masks:
        meta.extend(struct.pack('<6I', *numbers))
        fix.append(len(meta))
        meta.extend(bytes(4))
        payload.append(px)
    meta.extend(struct.pack('<I', len(meta) - record))
    at = 16 + len(meta)
    for o, p in zip(fix, payload):
        struct.pack_into('<I', meta, o, at)
        at += len(p)
    crc = 0  # part of the header hash, so new glyph images also renew the plugin's cache
    for p in payload:
        crc = zlib.crc32(p, crc)
    a.out.parent.mkdir(parents=True, exist_ok=True)
    with open(a.out, 'wb') as f:
        f.write(struct.pack('<4s3I', b'SFCN', 3, len(meta), crc) + meta)
        for p in payload:
            f.write(p)
    print(f'{a.out}: {sum(map(len, tables.values()))} strings, {len(chars)} characters, {at} bytes')


def coverage(path):
    from fontTools.ttLib import TTFont
    with TTFont(path, lazy=True) as f:
        return list(f.getBestCmap())


if __name__ == '__main__':
    main()
