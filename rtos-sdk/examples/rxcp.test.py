# Emulator test for examples/rxcp.c (make EX=rxcp test)
reg = {'v': 0x9551460c}
emu.bb_reader = lambda a: reg['v'] if a == 0x60680234 else 0
def wr(u, acc, addr, size, val, _):
    if addr == 0x60680234: reg['v'] = val & 0xffffffff
from unicorn import UC_HOOK_MEM_WRITE
emu.u.hook_add(UC_HOOK_MEM_WRITE, wr, begin=0x60680234, end=0x60680237)
emu.call(0x8a079e14, 1)
emu.check(reg['v'] == 0x9551060c, 'RX CP forced to 0 (0x9551460c -> 0x9551060c)')
emu.call(0x8a079e14, 3)
emu.check(reg['v'] == 0x9551060c, 'still 0 after asking for 3')
emu.check(emu.rd32(0x8e7ffff8) == 0x53444b31, 'runtime init ran through the REPLACE trampoline')
