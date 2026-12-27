"""Extract string tables, fonts and movie subtitle timings into work/extracted (ignored by Git)."""
import argparse
import json
from pathlib import Path

import tfu

# One pack per distinct resource set; every pack repeats the shared resources byte for byte.
PACKS = ['gp_pc.lp', 'hothstr.utf16_pc.lp', 'tatooinestr.utf16_pc.lp', 'jeditemplestr.utf16_pc.lp',
         'costumepacknovember.utf16_pc.lp', 'costumepackoctober.utf16_pc.lp', 'osd_customize.xni_pc.lp',
         'osd_fullscreenmap.xni_pc.lp', 'osd_hub.xni_pc.lp', 'osd_options.xni_pc.lp', 'osd_databank.xni_pc.lp',
         'osd_load.xni_pc.lp', 'osd_saber.xni_pc.lp', 'osd_training.xni_pc.lp', 'osd_missionselect.xni_pc.lp',
         'osd_cheatcodes.xni_pc.lp', 'osd_artviewer.xni_pc.lp', 'osd_costumes.xni_pc.lp', 'osd_save.xni_pc.lp',
         'osd_signout.xni_pc.lp', 'osd_optionsfrontend.xni_pc.lp', 'sw_frontend.xni_pc.lp', 'sw_frontendintro.xni_pc.lp',
         'sw_credits.xni_pc.lp', 'sw_wrapup.xni_pc.lp', 'sw_wrapup_vader.xni_pc.lp', 'map_tiefactory_act1.xni_pc.lp']


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--game')
    a = ap.parse_args()
    root = Path(__file__).resolve().parents[1]
    out = root / 'work' / 'extracted'
    levels = tfu.game_dir(a.game) / 'LevelPacks'
    seen = {}
    for name in PACKS:
        p = tfu.Pack(levels / name)
        for i, n in enumerate(p.names):
            low = n.lower()
            if n in seen or not (low.endswith(('.utf16', '.a2f', '.subtitle.xml')) or '/fonts/' in low):
                continue
            seen[n] = name
            f = out / 'files' / n
            f.parent.mkdir(parents=True, exist_ok=True)
            f.write_bytes(p.read(i))
        p.close()
    tables = {}
    for n in sorted(x for x in seen if x.lower().endswith('.utf16')):
        langs, rows = tfu.parse_table((out / 'files' / n).read_bytes())
        ids = {}
        for k, v in rows:
            if k in ids and ids[k].get('en') != v.get('en'):
                print(f'duplicate id with different text: {n}: {k}: {ids[k].get("en")!r} / {v.get("en")!r}')
            ids[k] = v  # the later row wins, reported above
        tables[n] = ids
        print(f'{n}: {len(rows)} rows, {len(ids)} ids, languages {langs}')
    (out / 'strings.json').write_text(json.dumps(tables, ensure_ascii=False, indent=1), encoding='utf-8')


if __name__ == '__main__':
    main()
