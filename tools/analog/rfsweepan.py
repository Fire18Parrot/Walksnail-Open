#!/usr/bin/env python3
"""rfsweepan.py LOG: summarise an rfsweep.sh log. Flags trials whose gain-update statistics depart from the
register's baseline: a lower median interval or counts in the 2.7 / 8.0 us bins (a faster AGC window, the goal),
a stopped or slowed loop. Ends with the last started trial if the log stops early (hang)."""
import re, sys
base, fast, other, last, n = {}, [], [], None, 0
S = r'S up (\d+) med ([\d.]+) us 2\.7us (\d+) 8\.0us (\d+)'
for ln in open(sys.argv[1], errors='replace'):
    ln = ln.strip()
    if ln.startswith('@'): last = ln; continue
    m = re.match(r'([0-9a-f]{2}) base ([0-9a-f]{2}) ' + S, ln)
    if m: base[m[1]] = (int(m[3]), float(m[4]), int(m[5]) + int(m[6])); last = None; continue
    m = re.match(r'([0-9a-f]{2}) (\d) ([0-9a-f]+) ' + S, ln)
    if not m: continue
    n += 1; last = None
    r, b, val = m[1], m[2], m[3]; up, med, odd = int(m[4]), float(m[5]), int(m[6]) + int(m[7])
    bu, bm, bo = base.get(r, (0, 5.2, 0))
    tag = 'reg %s bit %s (=%s): up %d med %.2f odd %d | base up %d med %.2f odd %d' % (r, b, val, up, med, odd, bu, bm, bo)
    if med < bm - 0.6 or odd > max(5 * bo, bo + 40): fast.append(tag)
    elif up < bu * 0.4 or med > bm + 2: other.append(tag)
print('%d registers, %d trials' % (len(base), n))
print('\n== FASTER candidates (%d) ==' % len(fast)); print('\n'.join(fast) or 'none')
print('\n== slowed/stopped (%d) ==' % len(other)); print('\n'.join(other[:60]))
if len(other) > 60: print('... %d more' % (len(other) - 60))
if last: print('\nLAST STARTED TRIAL (no result): %s' % last)
