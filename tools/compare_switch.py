"""Match the PC strings against the official Switch table (English text -> Simplified Chinese).

exact: English identical. normal: identical after folding case, quote style, spacing and line breaks.
Everything is written to work/, nothing here is meant for the repository."""
import csv
import difflib
import io
import json
import re
from collections import Counter, defaultdict
from pathlib import Path

WORK = Path(__file__).resolve().parents[1] / 'work'


def norm(s):
    s = s.replace('\\n', ' ').replace('\u00a0', ' ').translate(str.maketrans('“”‘’', '""\'\'')).replace('…', '...')
    s = re.sub(r'\s*[-–—]{1,3}\s*$', '-', re.sub(r'[–—]', '-', s))
    return re.sub(r'\s+', ' ', s).strip().lower()


def main():
    rows = list(csv.DictReader(io.StringIO((WORK / 'switch' / 'Translations.csv').read_text('utf-8-sig'), newline='')))
    off = [r for r in rows if r['CHINESE'].strip() and 'TRANSLATION NOT REQUIRED' not in r['CHINESE'] and r['ENGLISH'].strip()]
    exact, folded = defaultdict(Counter), defaultdict(Counter)
    for r in off:
        exact[r['ENGLISH'].strip()][r['CHINESE'].strip()] += 1
        folded[norm(r['ENGLISH'])][r['CHINESE'].strip()] += 1
    pc = json.loads((WORK / 'extracted' / 'strings.json').read_text('utf-8'))
    count, out, texts = Counter(), {}, {}
    for t, strings in pc.items():
        for k, v in strings.items():
            en = v.get('en') or ''
            if not en.strip():
                kind, zh = 'empty', None
            elif en.strip() in exact:
                kind, zh = 'exact', exact[en.strip()]
            elif norm(en) in folded:
                kind, zh = 'normal', folded[norm(en)]
            else:
                kind, zh = 'none', None
            count[kind] += 1
            texts.setdefault(kind, set()).add(en.strip())
            out.setdefault(t, {})[k] = {'en': en, 'kind': kind, 'zh': [x for x, _ in zh.most_common()] if zh else []}
    (WORK / 'compare.json').write_text(json.dumps(out, ensure_ascii=False, indent=1), 'utf-8')
    print('official rows with Chinese:', len(off), 'of', len(rows))
    print('PC strings:', dict(count), '| unique texts:', {k: len(v) for k, v in texts.items()})
    print('several official versions:', sum(len(v['zh']) > 1 for s in out.values() for v in s.values()))
    rest = sorted(texts['none'])
    print('untranslated unique:', len(rest), 'texts,', sum(len(x.split()) for x in rest), 'words')


if __name__ == '__main__':
    main()
