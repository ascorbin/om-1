#!/usr/bin/env python3
"""ORIG's voices (core/orig_voices.h): six from the FM-1's own V15 bank, three made for OM-1.

  python3 tools/orig_voices.py PATH/TO/fm1_open/app/fm_factory.inc > core/orig_voices.h

fm_factory.inc is M-VAVE's (https://github.com/m-vave/fm1_open, Apache-2.0). The FM-1 names its voices its own way;
which is which was found by their parameters. The bank has no marimba, harmonica or clavinet."""
import hashlib, re, sys
src = open(sys.argv[1]).read()
b = [int(x) for x in re.findall(r'\d+', src[src.index('{'):])]
o, a = [], 0
while a < len(b):                                # (a byte over 127: a match, 3 to 130 long, 1 or 2 bytes of distance)
    t = b[a]; a += 1
    if t < 128:
        o.append(t)
        continue
    d = b[a] & 127
    if b[a] & 128:
        a += 1
        d |= b[a] << 7
    a += 1
    for _ in range(t - 125):
        o.append(o[-d])
assert hashlib.sha256(bytes(o)).hexdigest() == 'ecad0b8620f9d784d46c8da1e3c5de02c40214649ed8dec218026431046aad25'
bank = [o[i * 128:i * 128 + 128] for i in range(128)]


def op(r, l, ol, c, f=0, det=7, kvs=0, rs=0, ams=0, bp=39, ld=0, rd=0, lc=0, rc=0, mode=0):
    return [*r, *l, bp, ld, rd, lc | rc << 2, rs | det << 3, ams | kvs << 2, ol, mode | c << 1, f]


def voice(ops, alg, fb, tr=24, lfo=(35, 0, 0, 0), pms=0, wave=0):
    """ops: operator 1 first"""
    v = [x for q in reversed(ops) for x in q] + [99] * 4 + [50] * 4 + [alg - 1, fb | 8, *lfo, 1 | wave << 1 | pms << 4, tr]
    return v + [32] * 10


OFF = op([99, 99, 99, 99], [0, 0, 0, 0], 0, 1)
MARIMBA = voice([op([99, 46, 38, 48], [99, 62, 0, 0], 99, 1, kvs=2, rs=3, bp=48, rd=8),
                 op([99, 72, 60, 60], [99, 30, 0, 0], 62, 4, kvs=4, rs=3, bp=39, rd=30),
                 op([99, 62, 55, 60], [99, 45, 0, 0], 82, 4, det=9, kvs=3, rs=4, bp=48, rd=20),
                 op([99, 80, 70, 70], [99, 0, 0, 0], 60, 7, kvs=5, rs=3, bp=39, rd=30),
                 op([99, 82, 76, 76], [99, 0, 0, 0], 76, 1, kvs=5, rs=2, bp=60, rd=10),
                 op([99, 84, 80, 80], [99, 0, 0, 0], 80, 10, f=40, kvs=5, rs=2)], 5, 3)
HARMONICA = voice([op([62, 40, 40, 62], [99, 94, 92, 0], 97, 1, det=6, kvs=1, rs=1, ams=1),
                   op([58, 45, 40, 60], [99, 90, 88, 0], 76, 2, kvs=3, rs=1, bp=51, rd=12),
                   op([56, 40, 40, 62], [99, 94, 92, 0], 92, 2, det=9, kvs=1, rs=1, ams=1),
                   op([60, 45, 40, 60], [99, 88, 86, 0], 72, 1, kvs=3, rs=1, bp=51, rd=12),
                   op([66, 40, 40, 64], [99, 92, 90, 0], 84, 1, det=7, kvs=2, rs=1),
                   op([70, 45, 40, 60], [99, 92, 90, 0], 78, 1, det=8, kvs=4, rs=1, bp=51, rd=14)],
                  5, 6, lfo=(38, 40, 14, 20), pms=3)
CLAV = voice([op([99, 40, 26, 72], [99, 86, 0, 0], 99, 1, kvs=2, rs=3),
              op([99, 52, 30, 60], [99, 84, 40, 0], 82, 2, kvs=5, rs=3, bp=48, rd=14),
              op([99, 58, 40, 60], [99, 76, 0, 0], 72, 5, kvs=5, rs=3, bp=48, rd=24),
              op([99, 46, 30, 72], [99, 80, 0, 0], 93, 1, det=9, kvs=2, rs=3),
              op([99, 50, 34, 60], [99, 82, 30, 0], 84, 3, kvs=5, rs=3, bp=48, rd=16),
              op([99, 66, 44, 60], [99, 70, 0, 0], 72, 6, kvs=5, rs=3, bp=48, rd=24)], 3, 5)
LIST = [('E.PIANO 1', bank[0], 'PIANO 1 (1)'), ('BASS 1', bank[55], 'SYN BASS6 (56)'), ('BRASS 1', bank[64], 'BRASS 1 (65)'),
        ('TUB BELLS', bank[120], 'TUB BELLS (121)'), ('MARIMBA', MARIMBA, ''), ('HARMONICA', HARMONICA, ''),
        ('CLAV 1', CLAV, ''), ('HARP 1', bank[104], 'TIBET (105)'), ('VOICE 5', bank[83], 'VOICE 5 (84)')]
if __name__ == '__main__':
    print('''/* OM-1 - ORIG's voices, in the DX7's packed layout (operator 6 first, 17 bytes each; then the pitch envelope,
 * algorithm, feedback, LFO, transpose). Written by tools/orig_voices.py: do not edit.
 *
 * SPDX-License-Identifier: Apache-2.0
 * The voices marked with a bank place are M-VAVE's original V15 factory voices, from fm1_open
 * (https://github.com/m-vave/fm1_open, app/fm_factory.inc, Apache-2.0), their parameters unchanged and their
 * names left out. The others were made for OM-1. */
static const uint8_t ORIG_VOICE[9][118] = {''')
    for name, v, where in LIST:
        assert len(v) == 128 and all(0 <= x < 128 for x in v), name
        print(f"    {{   /* {name}: {'the FM-1 bank, ' + where if where else 'made for OM-1'} */")
        for i in range(0, 118, 24):
            print('        ' + ','.join(map(str, v[i:min(i + 24, 118)])) + ',')
        print('    },')
    print('};')
