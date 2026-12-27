"""Readers for the formats used by Star Wars: The Force Unleashed (PC)."""
import csv
import io
import mmap
import struct
from pathlib import Path


class Pack:
    """LevelPacks/*_pc.lp container (magic kaPA, version 5)."""

    def __init__(self, path):
        self._f = open(path, 'rb')
        self.data = d = mmap.mmap(self._f.fileno(), 0, access=mmap.ACCESS_READ)
        if d[:4] != b'kaPA' or struct.unpack_from('<I', d, 4)[0] != 5:
            raise ValueError(f'{path}: not a version 5 pack')
        self.count = n = struct.unpack_from('<I', d, 8)[0]
        names, self.index, self.base = (struct.unpack_from('<I', d, o)[0] for o in (0x18, 0x20, 0x24))
        self.table = self.index - 64 * n
        raw = d[0x50 + names:self.table].split(b'\0')
        self.names = [x.decode('latin1') for x in raw[1:n + 1]]
        self.size = [struct.unpack_from('<I', d, self.table + 64 * i + 40)[0] for i in range(n)]
        self.offset = [struct.unpack_from('<I', d, self.index + 16 * i + 4)[0] for i in range(n)]

    def read(self, i):
        o = self.base + self.offset[i]
        return self.data[o:o + self.size[i]]

    def close(self):
        self.data.close()
        self._f.close()


def parse_table(data):
    """Return (languages, [(id, {language: text})]) in file order, duplicates kept."""
    rows = csv.reader(io.StringIO(data.decode('utf-16'), newline=''), delimiter='\t')
    langs, out = [], []
    for r in rows:
        if not r or not r[0] or r[0].startswith('#'):
            continue
        if r[0] == 'LOCALE_BEGIN':
            langs = [x for x in r[1:] if x]
        elif r[0] != 'LOCALE_END' and len(r) > 1:
            out.append((r[0], dict(zip(langs, r[1:]))))
    return langs, out


class FontMetrics:
    """*.a2f: code -> glyph map and four UV corners per glyph."""

    def __init__(self, data):
        if data[:8] != b'2D2Rtlum' or data[16:20] != b'font':
            raise ValueError('not an a2f font')
        self.width, self.height = (int(x) for x in struct.unpack_from('<2f', data, 0x24))
        self.em, self.line = struct.unpack_from('<2I', data, 0x2C)
        nmap, _, self.count, uv = struct.unpack_from('<4I', data, 0x34)
        m = struct.unpack_from(f'<{nmap}H', data, 0x44)
        self.map = {c: g for c, g in enumerate(m) if g}
        self.boxes = []
        for i in range(self.count):
            q = struct.unpack_from('<8f', data, 0x10 + uv + 32 * i)
            self.boxes.append((q[0] * self.width, q[1] * self.height, q[4] * self.width, q[5] * self.height))


def game_dir(arg=None):
    p = Path(arg or r'C:\Program Files (x86)\Steam\steamapps\common\Star Wars The Force Unleashed')
    if not (p / 'LevelPacks').is_dir():
        raise SystemExit(f'game folder not found: {p}')
    return p
