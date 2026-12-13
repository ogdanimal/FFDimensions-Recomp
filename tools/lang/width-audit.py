"""width-audit.py ORIG_DIR ES_DIR FONT_DIR MKPACK_DIR OUT.tsv: Spanish width audit (read-only). Width = the game's font.c measure: sum of
int(advance * scale) per glyph, NotoSans first, then the CJK fonts. Measured per line in em (size 1000 px, then / 1000).
ref = the widest official column (all 6) of the same entry/slot and line count; over = es / ref.
Also writes OUT-overcap.tsv: strings wider than the widest original string of their whole table (docs/orch/ES-WIDTH-AUDIT.md).
Needs fontTools (pip install fonttools). The source folders are untrusted: they are only parsed (tools/lang/mkpack.py tables())."""
import sys, importlib.util
from fontTools.ttLib import TTFont
orig, es, fd, mk, out = sys.argv[1:6]
spec = importlib.util.spec_from_file_location("mkpack", mk + "/mkpack.py"); M = importlib.util.module_from_spec(spec); spec.loader.exec_module(M)
fonts = []
for n in ("NotoSans-Regular.ttf", "NotoSansJP-Regular.otf", "NotoSansSC-Regular.otf", "NotoSansTC-Regular.otf", "NotoSansKR-Regular.otf"):
    f = TTFont(fd + "/" + n, lazy=True); fonts.append((f.getBestCmap(), f["hmtx"].metrics, f["head"].unitsPerEm))
SIZE = 1000.0
def width(s):
    w = 0
    for ch in s:
        cp = ord(ch)
        for cmap, hm, upm in fonts:
            g = cmap.get(cp)
            if g: w += int(hm[g][0] * SIZE / upm); break
        else:
            cmap, hm, upm = fonts[0]; w += int(hm[".notdef"][0] * SIZE / upm)
    return w / SIZE
def lines(b):
    return b.decode("utf-8", "replace").replace("\r", "").split("\n")
O, E = M.tables(orig), M.tables(es)
rows = []
for name, (per, ents) in O.items():
    eents = E[name][1]
    for i, (oe, ee) in enumerate(zip(ents, eents)):
        for slot in range(per):
            if oe[M.EN][slot] == ee[M.EN][slot]:
                continue
            el = lines(ee[M.EN][slot])
            ew = max(width(l) for l in el)
            refs = [(max(width(l) for l in lines(oe[c][slot])), c) for c in range(M.LANGS)]
            rw, rc = max(refs)
            enw = max(width(l) for l in lines(oe[M.EN][slot]))
            rows.append((ew / rw if rw else 99, name, i, slot, ew, rw, rc, enw, len(el), max(len(lines(oe[c][slot])) for c in range(M.LANGS)),
                         ee[M.EN][slot].decode("utf-8", "replace").replace("\n", " / ")))
rows.sort(reverse=True)
with open(out, "w", encoding="utf-8") as f:
    f.write("ratio\ttable\tentry\tslot\tes_em\tref_em\tref_col\ten_em\tes_lines\tref_lines\ttext\n")
    for r in rows:
        f.write("%.3f\t%s\t%d\t%d\t%.2f\t%.2f\t%d\t%.2f\t%d\t%d\t%s\n" % r)
print(len(rows), "changed strings;", sum(1 for r in rows if r[0] > 1.0), "wider than every official column")
# per table/slot: the widest official line of ANY entry (what the game's layouts were made for)
cap = {}
for name, (per, ents) in O.items():
    for slot in range(per):
        best = (0, -1, -1)
        for i, oe in enumerate(ents):
            for c in range(M.LANGS):
                w = max(width(l) for l in lines(oe[c][slot]))
                if w > best[0]: best = (w, i, c)
        cap[(name, slot)] = best
over = [r for r in rows if r[4] > cap[(r[1], r[3])][0] + 1e-9]
over.sort(key=lambda r: (r[1], r[3], -r[4]))
with open(out.replace(".tsv", "-overcap.tsv"), "w", encoding="utf-8") as f:
    f.write("table\tslot\tentry\tes_em\ttable_cap_em\tcap_entry\tcap_col\tover_em\ttext\n")
    for r in over:
        c = cap[(r[1], r[3])]
        f.write("%s\t%d\t%d\t%.2f\t%.2f\t%d\t%d\t%.2f\t%s\n" % (r[1], r[3], r[2], r[4], c[0], c[1], c[2], r[4] - c[0], r[10]))
print(len(over), "wider than the widest official string of their table")
for k in sorted(cap):
    n = sum(1 for r in over if (r[1], r[3]) == k)
    if n: print("  %s slot %d: cap %.2f em, %d over" % (k[0], k[1], cap[k][0], n))
