BB = 0x60680000
OUT = 0x8e800000
def out(i): return emu.rd32(OUT + 4 * i)
def word_stats(off): return struct.unpack('<4I', emu.mem(OUT + 0x100 + 4 * off, 16))
emu.check(set(emu.commands) == {'sdk_obs', 'phy_irq_debug'}, 'sdk_obs registered')

# 1. plain hold: every word static (reader returns its address) -> capture falls back to 0x528
emu.cli('sdk_obs 1')
emu.check(out(0) == 0x3153424f and out(1) == 1 and out(7) == 0, 'record header, seq 1, no error')
emu.check(out(5) > 0, f'watched {out(5)} rounds within the 1 ms budget')
emu.check(word_stats(0x118)[0] == BB + 0x118 and word_stats(0x118)[2] == 0, 'static word: first value, no changes')
emu.check(out(6) == 0x528, 'nothing changed -> capture 0x528')
emu.check(emu.bb_writes == [], 'no writes without OFF=VAL')

# 2. a counting word is found and captured; the known AGC words are not chosen
n = [0]
def reader(a):
    if a in (BB + 0x4a4, BB + 0x408): n[0] += 1; return n[0]
    return a
emu.bb_reader = reader
emu.cli('sdk_obs 1')
emu.check(word_stats(0x4a4)[2] > 0, 'counter word shows changes')
emu.check(out(6) == 0x4a4, f'capture picks 0x4a4 over AGC 0x408 (got {out(6):#x})')
cap = struct.unpack('<4096I', emu.mem(OUT + 0x2100, 4096 * 4))
emu.check(len(set(cap)) == 4096, 'capture holds 4096 back-to-back reads')
emu.bb_reader = lambda a: a

# 3. fenced writes are applied with the mask and restored in reverse order
emu.bb_writes.clear()
emu.cli('sdk_obs 1 0x118=0x0080183e 0x11c=0x0/0xff00')
w = emu.bb_writes
emu.check(w[0] == (BB + 0x118, 0x0080183e) and w[1] == (BB + 0x11c, (BB + 0x11c) & ~0xff00), f'masked writes applied: {[(hex(a), hex(v)) for a, v in w[:2]]}')
emu.check(w[-2:] == [(BB + 0x11c, BB + 0x11c), (BB + 0x118, BB + 0x118)], 'restored in reverse order to the values from before')
emu.check(out(4) == 2 and emu.rd32(OUT + 0x40) == 0x118, 'writes recorded in the header')

# 4. restart: stop/start sequence, then every touched register restored, BB_CTRL last
emu.bb_writes.clear()
emu.cli('sdk_obs 1 restart')
w = emu.bb_writes
emu.check((BB, (BB & ~4)) in w and (BB + 0x074, (BB + 0x074) & ~0xff00 | 0x8700) in w, 'step stop writes BB_CTRL bit 2 off, 0x074[15:8]=0x87')
emu.check(w[-6:] == [(BB + r, BB + r) for r in (0x070, 0x074, 0x150, 0x210, 0x224, 0x000)], 'restart registers restored, BB_CTRL last')
emu.check(out(3) == 1, 'restart flag recorded')

# 5. refusals: reset bits, bad offsets, bad duration -> nothing written
for bad, code in (('sdk_obs 1 0x0=0x1', 3), ('sdk_obs 1 0x0=0x4/0x400000', 3), ('sdk_obs 1 0x800=1', 2),
                  ('sdk_obs 1 0x119=1', 2), ('sdk_obs 0', 1), ('sdk_obs 1001', 1), ('sdk_obs 1 0x118', 1),
                  ('sdk_obs 1 0x4=1 0x8=2 0xc=3 0x10=4 0x14=5 0x18=6 0x1c=7 0x20=8 0x24=9', 1), ('sdk_obs 1 @0x60681000', 4), ('sdk_obs 1 @0x606a0000', 4)):
    emu.bb_writes.clear(); emu.cli(bad)
    emu.check(out(7) == code and emu.bb_writes == [], f'refused "{bad}" with error {code}')
emu.check(out(1) == 14, 'sequence counter in .bss')
emu.check(any('usage' in f for f, _ in emu.log), 'usage logged on error')

# 6. another window: @0x60648000 reads there, records the base, capture starts from word 0
seen = set()
cnt = [0]
def rd(a):
    seen.add(a & ~0x7ff)
    if a == 0x60648010: cnt[0] += 1; return cnt[0] & 1
    return a
emu.bb_reader = rd
emu.cli('sdk_obs 1 @0x60648000 0x118=1 0x11c=2 0x120=3 0x124=4 0x128=5')
emu.check(out(7) == 0 and emu.rd32(OUT + 0xe0) == 0x60648000, 'base recorded, five writes accepted')
emu.check(0x60648000 in seen, 'watched the requested window')
emu.check(out(6) == 0x10, f'capture picks the toggling word (got {out(6):#x})')
emu.bb_reader = lambda a: a

# 7. quiet: no baseband reads during the hold, writes still applied and restored
emu.bb_writes.clear(); reads = []
emu.bb_reader = lambda a: (reads.append(a), a)[1]
emu.cli('sdk_obs 1 quiet 0x118=0x5')
emu.check(out(7) == 0 and emu.bb_writes[0] == (BB + 0x118, 5) and emu.bb_writes[-1] == (BB + 0x118, BB + 0x118), 'quiet: write applied and restored')
emu.check(len(reads) < 600, f'quiet: only the 512-word snapshot and the write readback ({len(reads)} reads)')
emu.bb_reader = lambda a: a
