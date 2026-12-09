#!/usr/bin/env python3
"""Run an SDK-patched RTOS image's hooks under unicorn, without hardware.

  emu.py patched.img test.py                 boot-time patch (rtospatch.py output)
  emu.py --live stock.img patch.elf test.py  live patch: segments written, sdk_live_init run

The test script gets an `emu` object:
  emu.enter(addr, frame=None)   run from a hooked instruction (fake caller frame for the
                                displaced epilogue) until it returns to emu.RET
  emu.call(addr, *args)         call a function and return r0
  emu.timers                    [(func, type, arg)] created through osTimerNew
  emu.fire_timers(n)            call every periodic timer callback n times
  emu.rd32(a) / emu.wr32(a, v) / emu.mem(a, n)
  emu.bb_reader = fn(addr)->u32 value source for baseband reads (default: address)
  emu.log                       log_printf calls (fmt string, args)
  emu.check(cond, msg)          assertion that prints PASS/FAIL
  emu.cli(line)                 live mode: run a registered shell command, return its result
  emu.commands                  live mode: {name: definition address} registered by the patch
Firmware services are stubbed: osTimerNew/Start/Stop, malloc, log_printf, bb_read32/bb_write32,
rf_read. Unknown firmware calls run for real (they may touch MMIO, which reads 0).
"""
import struct, sys, os
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UcError
from unicorn.arm_const import *

HDR = 0x40
SYM = {'osTimerNew': 0x8a005f8c, 'osTimerStart': 0x8a0060b0, 'osTimerStop': 0x8a006124, 'malloc': 0x8a0050c4,
       'log_printf': 0x8a0180a0, 'bb_read32': 0x8a1af6e0, 'bb_write32': 0x8a1af6e8, 'rf_read': 0x8a07e790,
       'FreeRTOS_CLIRegisterCommand': 0x8a00bb04, 'cli_unregister_command': 0x8a00bba8, 'free': 0x8a00522c,
       'vPortEnterCritical': 0x8a00467c, 'vPortExitCritical': 0x8a004720}
R = [UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3]


class Emu:
    RET = 0x7f000100

    def __init__(self, img):
        d = open(img, 'rb').read()
        size, = struct.unpack_from('<I', d, 0x10)
        p = d[HDR:HDR + size]
        u = self.u = Uc(UC_ARCH_ARM, UC_MODE_ARM)
        u.mem_map(0x8a000000, 0x500000); u.mem_write(0x8a000000, p)
        u.mem_map(0x8a500000, 0x5b00000)                        # RTOS data/heap/reserved DDR
        u.mem_map(0x60600000, 0x100000)                         # radio MMIO
        u.mem_map(0x7f000000, 0x100000)                         # test stacks
        u.mem_map(0x88700000, 0x100000)                         # live-patch window (VA of PA 0x8e700000)
        self.timers, self.log, self.bb_writes, self.heap, self.fails = [], [], [], 0x8d000000, 0
        self.bb_reader = lambda a: a & 0xffffffff
        self.rf_reader = lambda cs, reg: (cs * 16 + reg) & 0xff
        u.hook_add(UC_HOOK_CODE, self._stub, begin=0x8a000000, end=0x8a37ffff)
        u.hook_add(UC_HOOK_MEM_READ, self._mmio_rd, begin=0x60600000, end=0x606fffff)
        u.hook_add(UC_HOOK_MEM_WRITE, self._mmio_wr, begin=0x60600000, end=0x606fffff)
        u.hook_add(UC_HOOK_CODE, self._sysreg, begin=0x8a380000, end=0x8a3fffff)
        u.hook_add(UC_HOOK_CODE, self._sysreg, begin=0x88700000, end=0x887fffff)
        self.cnt = 0
        self.unregistered, self.freed = [], []

    # ---- stubs ----
    def _ret(self, v):
        self.u.reg_write(UC_ARM_REG_R0, v & 0xffffffff); self.u.reg_write(UC_ARM_REG_PC, self.u.reg_read(UC_ARM_REG_LR))

    def _stub(self, u, addr, size, _):
        a = [u.reg_read(r) for r in R]
        if addr == SYM['osTimerNew']: self.timers.append((a[0], a[1], a[2])); self._ret(0x1000 + len(self.timers))
        elif addr == SYM['osTimerStart'] or addr == SYM['osTimerStop']: self._ret(0)
        elif addr == SYM['malloc']: self.heap += (a[0] + 7) & ~7; self._ret(self.heap - ((a[0] + 7) & ~7))
        elif addr == SYM['log_printf']: self.log.append((self.cstr(a[1]), a[2:])); self._ret(0)
        elif addr == SYM['bb_read32']: self._ret(self.bb_reader(a[0]))
        elif addr == SYM['bb_write32']: self.bb_writes.append((a[0], a[1])); self._ret(0)
        elif addr == SYM['FreeRTOS_CLIRegisterCommand']:       # append a node like the firmware does
            node = self.heap; self.heap += 8; self.wr32(node, a[0]); self.wr32(node + 4, 0)
            tail = self.rd32(0x8a464aa8); self.wr32(tail + 4, node); self.wr32(0x8a464aa8, node); self._ret(1)
        elif addr in (SYM['vPortEnterCritical'], SYM['vPortExitCritical']): self._ret(0)
        elif addr == SYM['free']: self.freed.append(a[0]); self._ret(0)
        elif addr == SYM['cli_unregister_command']: self.unregistered.append(self.cstr(a[0])); self._ret(0)
        elif addr == SYM['rf_read']: u.mem_write(a[2], bytes([self.rf_reader(a[0], a[1])])); self._ret(0)

    def _mmio_rd(self, u, acc, addr, size, val, _):
        self.cnt += 1
        u.mem_write(addr, struct.pack('<I', self.bb_reader(addr))[:size])

    def _mmio_wr(self, u, acc, addr, size, val, _):
        self.bb_writes.append((addr, val))

    def _sysreg(self, u, addr, size, _):                       # mrrc cntvct -> read counter
        w, = struct.unpack('<I', bytes(u.mem_read(addr, 4)))
        if (w & 0x0ff00fff) == 0x0c500f1e:
            self.cnt += 1                                          # time passes while spinning on the counter too
            rt, rt2 = (w >> 12) & 15, (w >> 16) & 15
            u.reg_write(UC_ARM_REG_R0 + rt, self.cnt * 62 & 0xffffffff); u.reg_write(UC_ARM_REG_R0 + rt2, 0)
            u.reg_write(UC_ARM_REG_PC, addr + 4)

    # ---- API ----
    def cstr(self, a):
        try: return bytes(self.u.mem_read(a, 120)).split(b'\0')[0].decode(errors='replace')
        except UcError: return '?'

    def rd32(self, a): return struct.unpack('<I', bytes(self.u.mem_read(a, 4)))[0]
    def wr32(self, a, v): self.u.mem_write(a, struct.pack('<I', v & 0xffffffff))
    def mem(self, a, n): return bytes(self.u.mem_read(a, n))

    def enter(self, addr, frame=None, count=5_000_000):
        """frame: words at sp for the displaced epilogue; default suits 'ldm sp,{r4-r7,fp,sp,pc}'."""
        sp = 0x7f000800
        frame = frame or [4, 5, 6, 7, 0xfb, sp + 0x40, self.RET]
        self.u.mem_write(sp, struct.pack('<%dI' % len(frame), *frame))
        self.u.reg_write(UC_ARM_REG_SP, sp)
        for i, r in enumerate([UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R8, UC_ARM_REG_R9, UC_ARM_REG_R10, UC_ARM_REG_R11]):
            self.u.reg_write(r, 0x40 + i)
        self.u.emu_start(addr, self.RET, count=count)
        return self.u.reg_read(UC_ARM_REG_SP)

    def call(self, addr, *args, count=50_000_000):
        self.u.reg_write(UC_ARM_REG_SP, 0x7f0f0000); self.u.reg_write(UC_ARM_REG_LR, self.RET)
        for r, v in zip(R, args): self.u.reg_write(r, v)
        keep = [self.u.reg_read(r) for r in (UC_ARM_REG_R4, UC_ARM_REG_R11)]
        self.u.reg_write(UC_ARM_REG_R4, 0x44); self.u.reg_write(UC_ARM_REG_R11, 0x4b)
        self.u.emu_start(addr, self.RET, count=count)
        self.check(self.u.reg_read(UC_ARM_REG_R4) == 0x44 and self.u.reg_read(UC_ARM_REG_R11) == 0x4b,
                   f'callee-saved registers preserved by {addr:#x}')
        return self.u.reg_read(UC_ARM_REG_R0)

    def load_elf(self, elf):
        from rtospatch import elf_sections
        _, ph, syms = elf_sections(elf); blob = open(elf, 'rb').read()
        for typ, off, vaddr, paddr, filesz, *_ in ph:
            if typ == 1 and filesz: self.u.mem_write(paddr, blob[off:off + filesz])
        return syms

    def live_load(self, elf):
        """As rtosload does it: phy_irq_debug (a static definition in the list) runs the init."""
        SLOT_DEF = 0x8a465748
        if SLOT_DEF not in self.commands.values():               # the stock list holds it from boot
            node = self.heap; self.heap += 8; self.wr32(node, SLOT_DEF); self.wr32(node + 4, 0)
            tail = self.rd32(0x8a464aa8); self.wr32(tail + 4, node); self.wr32(0x8a464aa8, node)
        syms = self.load_elf(elf); stock = self.rd32(SLOT_DEF + 8)
        self.wr32(SLOT_DEF + 8, syms['sdk_live_init'])
        self.cli('phy_irq_debug')
        self.wr32(SLOT_DEF + 8, stock)
        return syms

    @property
    def commands(self):                                        # the firmware's command list, as registered
        out, n = {}, self.rd32(0x8a464aa4)
        while n: d = self.rd32(n); out[self.cstr(self.rd32(d))] = d; n = self.rd32(n + 4)
        return out

    def cli(self, line):
        name = line.split()[0]; d = self.commands[name]
        buf, cmd = 0x7f080000, 0x7f081000
        self.u.mem_write(cmd, line.encode() + b'\0')
        return self.call(self.rd32(d + 8), buf, 0x400, cmd)

    def fire_timers(self, n=1):
        for _ in range(n):
            for fn, typ, arg in list(self.timers): self.call(fn, arg)

    def check(self, cond, msg):
        if not cond: self.fails += 1
        if not cond or os.environ.get('EMU_VERBOSE'): print(('PASS ' if cond else 'FAIL ') + msg)


if __name__ == '__main__':
    sys.path.insert(0, os.path.dirname(__file__))
    if sys.argv[1] == '--live':
        emu = Emu(sys.argv[2]); emu.elf = sys.argv[3]; test = sys.argv[4]
        emu.live_load(emu.elf)
    else:
        emu = Emu(sys.argv[1]); test = sys.argv[2]
    exec(compile(open(test).read(), test, 'exec'), {'emu': emu, 'struct': struct})
    print('emulator test:', 'OK' if not emu.fails else f'{emu.fails} FAILED')
    sys.exit(1 if emu.fails else 0)
