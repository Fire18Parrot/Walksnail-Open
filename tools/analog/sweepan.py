#!/usr/bin/env python3
"""sweepan.py LOG: summarise a bbsweep log. Prints per-word baselines, then only the trials whose gain-loop
statistics differ from that word's baseline: a shorter median interval (a faster loop, the goal), many more
"fast" intervals, a stopped or slowed loop, readback mismatches. Ends with the last "@OFF BIT" (hang point)."""
import re, sys
base, hits, last_at, n = {}, [], None, 0
for ln in open(sys.argv[1], errors='replace'):
    ln = ln.strip()
    if ln.startswith('@'): last_at = ln; continue
    m = re.match(r'([0-9a-f]{3}) base (\w+) up (\d+) med (\d+) fast (\d+)', ln)
    if m: base[m[1]] = tuple(int(x) for x in m.group(3, 4, 5)); last_at = None; continue
    m = re.match(r'([0-9a-f]{3})\s+(\S+)\s+(\w+) rb (\w+) up (\d+) med (\d+) fast (\d+) steps (\d+)(.*)', ln)
    if not m: continue
    n += 1; last_at = None
    off, tr, val, rb = m[1], m[2], m[3], m[4]; up, med, fast = int(m[5]), int(m[6]), int(m[7])
    bu, bm, bf = base.get(off, (0, 0, 0)); why = []
    if med and bm and med < bm * 0.9: why.append('FASTER med %d<%d' % (med, bm))
    if fast > max(3 * bf, bf + 50): why.append('fast %d (base %d)' % (fast, bf))
    if up < bu * 0.5: why.append('slower/stopped up %d (base %d) med %d' % (up, bu, med))
    if rb != val: why.append('rb %s != %s' % (rb, val))
    if 'MISMATCH' in m[9]: why.append('RESTORE-MISMATCH')
    if why: hits.append('%s %-6s %s: %s' % (off, tr, val, '; '.join(why)))
print('%d words, %d trials' % (len(base), n))
print('baseline med range: %d-%d ns' % (min(b[1] for b in base.values()), max(b[1] for b in base.values())) if base else '')
fast = [h for h in hits if 'FASTER' in h or 'fast ' in h]
print('\n== FASTER candidates (%d) ==' % len(fast)); print('\n'.join(fast) or 'none')
other = [h for h in hits if h not in fast]
print('\n== other effects (%d) ==' % len(other)); print('\n'.join(other[:80]))
if len(other) > 80: print('... %d more' % (len(other) - 80))
if last_at: print('\nLAST STARTED TRIAL (no result line): %s' % last_at)
