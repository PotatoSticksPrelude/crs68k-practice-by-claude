import sys, re
# usage: gen_sections.py out.h loop1.txt [loop2.txt ...]  (first recording of a section wins)
out, srcs = sys.argv[1], sys.argv[2:]
recs = []
seen = set()
for line in (l for s in srcs for l in open(s)):
    m = re.match(r'stage=(\w+) state=(\w+) frame=(\d+) timer=(-?\d+) x44c8bc=(-?\d+) bg=([0-9a-f]+)', line.strip())
    if not m: continue
    stg = int(m.group(1), 16) & 0xf; state = int(m.group(2), 16); frame = int(m.group(3))
    true_boss = stg == 7 and state == 0x300 and int(m.group(1), 16) & 0x10   # loop 2 only
    if state == 0x100 or (state > 0x200 and not true_boss): continue   # intro (= START) and post-boss states
    if (stg, state) in seen: continue
    if true_boss: frame = 1 << 15                         # sorts last; no fixed start time
    if state != 0x200 and frame < 300: continue           # the section right after the intro is just START
    seen.add((stg, state))
    bg = bytes.fromhex(m.group(6))
    assert len(bg) == 0x630 - 0x3dc, len(bg)
    recs.append((stg, state, int(m.group(4)), frame, int(m.group(5)), bg))
recs.sort(key=lambda r: (r[0], r[3]))
# drop plain sections that start under 3 s after the previous kept point (stage start counts)
MID = {1: 0x118, 5: 0x160, 7: 0x160}
kept = []; last = {}
for r in recs:
    special = r[1] >= 0x200 or MID.get(r[0]) == r[1]
    prev = last.get(r[0], 225)      # the stage start is ~225 frames in (after the intro)
    if not special and r[3] - prev < 180: continue
    kept.append(r); last[r[0]] = r[3]
recs = kept
with open(out, 'w') as f:
    f.write('/* generated from a recorded play-through (gen_sections.py) */\n')
    f.write('typedef struct { uint8_t stage; uint16_t state; int16_t timer; uint16_t frame; int32_t x44c8bc; } SecInfo;\n')
    f.write(f'#define N_SEC {len(recs)}\n')
    f.write('static const SecInfo kSec[N_SEC] = {\n')
    for r in recs: f.write(f'    {{ {r[0]}, 0x{r[1]:x}, {r[2]}, {r[3] if r[1] < 0x300 else 0}, {r[4]} }},\n')
    f.write('};\n')
    f.write(f'static const uint8_t kSecBg[N_SEC][{0x630-0x3dc}] = {{\n')
    for r in recs:
        f.write('    {' + ','.join(f'0x{b:02x}' for b in r[5]) + '},\n')
    f.write('};\n')
for r in recs: print(r[0], hex(r[1]), 'timer', r[2], 'at', f'{r[3]//3600}:{(r[3]//60)%60:02d}')
