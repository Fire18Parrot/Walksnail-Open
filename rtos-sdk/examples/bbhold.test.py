# Emulator test for examples/bbhold.c (run: make EX=bbhold test)
OUT = 0x8e800000
emu.wr32(OUT + 0x40, 0x31444652)                  # stale magic from another probe
emu.bb_reader = lambda a: (emu.cnt if a == 0x606804c0 else a) & 0xffffffff   # one "live" word
sp = emu.enter(0x8a096544)
emu.check(sp == 0x7f000840, 'hook returns through the displaced epilogue with the caller frame popped')
emu.check(len(emu.timers) == 1 and emu.timers[0][1] == 1, 'one periodic timer created')
emu.enter(0x8a096544)
emu.check(len(emu.timers) == 1, 'second rf8003s_init does not re-arm')
emu.fire_timers(8)
emu.check(emu.rd32(OUT + 0x4c) == 6, 'six passes, then stops')
for p in (0, 5):
    b = OUT + 0x1000 + p * 0x10000
    w = [struct.unpack_from('<4I', emu.mem(b + 0x100, 512 * 16), 16 * i) for i in range(512)]
    emu.check(all(w[i][0] == 0x60680000 + 4 * i and w[i][2] == 0 for i in range(512) if i != 0x130), f'pass {p} watch of static words')
    emu.check(w[0x130][2] == 127, f'pass {p} live word counted')
    emu.check(emu.rd32(b + 0x20 + 16) == 0x606804c0, f'pass {p} captures the most active word')
    cap = struct.unpack('<2048I', emu.mem(b + 0x2400 + 4 * 0x2000, 0x2000))
    emu.check(all(cap[i + 1] == cap[i] + 1 for i in range(2047)), f'pass {p} capture is back to back')
emu.check(emu.rd32(0x8e7ffff8) == 0x53444b31, 'SDK runtime init ran once')
