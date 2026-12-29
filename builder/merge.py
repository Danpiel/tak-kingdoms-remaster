"""merge.py <new pack> <pack>...: joins packs of pictures (<name>.bin, <name>.idx). A later one takes the place of an earlier one with the same key."""
import sys, os, struct
REC = struct.Struct('<QQI6H'); out, packs = sys.argv[1], sys.argv[2:]; recs, where, at = {}, {}, 0
for p in packs: size = os.path.getsize(p + '.bin'); recs.update({r[0]: (p, r) for r in REC.iter_unpack(open(p + '.idx', 'rb').read())}); assert all(r[1] + r[2] <= size for q, r in recs.values() if q == p), p + ' is not whole'
new = {}
with open(out + '.bin', 'wb') as f:
    for p in packs:
        with open(p + '.bin', 'rb') as g:
            for r in sorted((r for q, r in recs.values() if q == p), key=lambda r: r[1]):
                w = where.get((p, r[1]))      # some keys share a picture
                if w is None: g.seek(r[1]); d = g.read(r[2]); f.write(bytes(-at % 16)); at += -at % 16; w = where[p, r[1]] = at; f.write(d); at += len(d)
                new[r[0]] = (r[0], w) + r[2:]
open(out + '.idx', 'wb').write(b''.join(REC.pack(*new[k]) for k in sorted(new))); print(len(new), 'keys,', at >> 20, 'MB')
