#!/usr/bin/env python3
"""Link-time patcher for the A7 RTOS: place a patch ELF in the cave, wire its hooks, repack.

  rtospatch.py --base STOCK.img --elf patch.elf --out patched.img [--map out.map]

Hooks come from the ELF's .sdk_hooks section (see include/rtos.h):
  CALL_BEFORE addr fn : addr -> b tramp; tramp saves r0-r12/lr/APSR, runs sdk_runtime_init and
                        fn(struct sdk_regs *), restores, executes the displaced instruction, returns.
  REPLACE addr fn     : addr -> ldr pc,[pc,#-4] ; tramp (runtime init, then tail-jump to fn).
Needs capstone (to check/relocate the displaced instruction).
"""
import argparse, os, struct, subprocess, sys
from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM
from capstone.arm import ARM_REG_PC, ARM_OP_REG, ARM_OP_MEM, ARM_OP_IMM
sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', '..', 'tools'))
import rtos_img

BASE = 0x8a000000; CAVE = 0x8a380000; CAVE_END = 0x8a3ff000; TRAMP = 0x8a3ff000; TRAMP_END = 0x8a400000
HDR = 0x40

def elf_sections(path):
    d = open(path, 'rb').read()
    assert d[:4] == b'\x7fELF' and d[4] == 1, 'need ELF32'
    shoff, = struct.unpack_from('<I', d, 0x20); shentsize, shnum, shstrndx = struct.unpack_from('<HHH', d, 0x2e)
    sh = [struct.unpack_from('<10I', d, shoff + i * shentsize) for i in range(shnum)]
    strtab = sh[shstrndx]
    name = lambda o: d[strtab[4] + o:].split(b'\0')[0].decode()
    secs = {name(s[0]): dict(type=s[1], flags=s[2], addr=s[3], off=s[4], size=s[5], data=d[s[4]:s[4] + s[5]] if s[1] != 8 else b'') for s in sh}
    phoff, = struct.unpack_from('<I', d, 0x1c); phentsize, phnum = struct.unpack_from('<HH', d, 0x2a)
    ph = [struct.unpack_from('<8I', d, phoff + i * phentsize) for i in range(phnum)]
    syms = {}
    if '.symtab' in secs:
        st = secs['.symtab']; ss = secs['.strtab']['data']
        for i in range(0, st['size'], 16):
            n, v, sz, info, oth, shn = struct.unpack_from('<IIIBBH', st['data'], i)
            if n: syms[ss[n:].split(b'\0')[0].decode()] = v
    return secs, ph, syms

def b_to(src, dst, link=False):
    off = (dst - (src + 8)) >> 2
    assert -(1 << 23) <= off < (1 << 23), 'branch out of range'
    return (0xeb000000 if link else 0xea000000) | (off & 0xffffff)

md = Cs(CS_ARCH_ARM, CS_MODE_ARM); md.detail = True

def relocate(word, src, dst):
    """Return the displaced instruction re-encoded to run at dst, or raise."""
    i = next(md.disasm(struct.pack('<I', word), src))
    cond = word >> 28
    if i.mnemonic.rstrip('eqnehslocsccmiplvsvchilsgeltgtleal') in ('b', 'bl') and i.operands[0].type == ARM_OP_IMM:
        if cond == 0xf: raise SystemExit(f'{src:#x}: blx imm not supported')
        t = i.operands[0].imm; link = (word >> 24) & 1
        return (cond << 28) | (b_to(dst, t, link) & 0x0fffffff)
    _, written = i.regs_access()
    reads = set(i.regs_access()[0])
    for op in i.operands:
        if op.type == ARM_OP_REG: reads.add(op.reg)
        if op.type == ARM_OP_MEM: reads.update(r for r in (op.mem.base, op.mem.index) if r)
    if ARM_REG_PC in reads and not (i.mnemonic.startswith(('ldm', 'pop')) and i.operands[0].type == ARM_OP_REG and i.operands[0].reg != ARM_REG_PC):
        raise SystemExit(f'{src:#x}: displaced instruction "{i.mnemonic} {i.op_str}" reads pc; hook one instruction later')
    return word

def main():
    ap = argparse.ArgumentParser(); ap.add_argument('--base', required=True); ap.add_argument('--elf', required=True)
    ap.add_argument('--out', required=True); ap.add_argument('--map'); a = ap.parse_args()
    data, load_addr, size, _ = rtos_img.load(a.base)
    p = bytearray(data[HDR:HDR + size])
    secs, ph, syms = elf_sections(a.elf)
    log = []
    # 1. place every loadable segment by its load address (text/rodata/hooks/.data image)
    for typ, off, vaddr, paddr, filesz, memsz, flags, align in ph:
        if typ != 1 or not filesz: continue
        if not (CAVE <= paddr and paddr + filesz <= CAVE_END): raise SystemExit(f'segment {paddr:#x}+{filesz:#x} outside the cave')
        o = paddr - BASE; blob = open(a.elf, 'rb').read()[off:off + filesz]
        if any(p[o:o + filesz]): raise SystemExit(f'cave not empty at {paddr:#x}')
        p[o:o + filesz] = blob; log.append(f'segment {paddr:#010x} size {filesz:#x} (vaddr {vaddr:#x})')
    init = syms['sdk_runtime_init']
    hooks = secs.get('.sdk_hooks', {'data': b''})['data']
    seed = os.path.join(os.path.dirname(__file__), '..', '..', 'work', 'rtos-re', 'scripts', 'seed.txt')
    starts = {int(l.split()[0], 16) for l in open(seed) if l.strip()} if os.path.exists(seed) else set()
    t = TRAMP; used = set()
    def put(addr, words):
        o = addr - BASE
        if any(p[o:o + 4 * len(words)]): raise SystemExit(f'trampoline area not empty at {addr:#x}')
        for k, w in enumerate(words): struct.pack_into('<I', p, o + 4 * k, w)
    for k in range(0, len(hooks), 12):
        addr, kind, fn = struct.unpack_from('<III', hooks, k)
        if addr in used: raise SystemExit(f'two hooks at {addr:#x}')
        used.add(addr)
        orig, = struct.unpack_from('<I', p, addr - BASE)
        if kind == 1:   # CALL_BEFORE
            w = [0xe92d5fff, 0xe10f0000, 0xe52d0004, 0xe24dd004, None, 0xe28d0004, None,
                 0xe28dd004, 0xe49d0004, 0xe128f000, 0xe8bd5fff, None, None]
            w[4] = b_to(t + 16, init, True); w[6] = b_to(t + 24, fn, True)
            w[11] = relocate(orig, addr, t + 44); w[12] = b_to(t + 48, addr + 4)
            put(t, w); struct.pack_into('<I', p, addr - BASE, b_to(addr, t))
            log.append(f'CALL_BEFORE {addr:#x} -> {fn:#x} via {t:#x} (displaced {orig:08x})')
        elif kind == 2:  # REPLACE
            if starts and addr not in starts:
                raise SystemExit(f'REPLACE {addr:#x}: not a known function entry (callers branch elsewhere?); '
                                 f'nearest entries: {sorted(starts, key=lambda s: abs(s - addr))[:3]}')
            w =[0xe92d500f, b_to(t + 4, init, True), 0xe8bd500f, 0xe51ff004, fn]
            put(t, w); nxt, = struct.unpack_from('<I', p, addr + 4 - BASE)
            struct.pack_into('<II', p, addr - BASE, 0xe51ff004, t)
            log.append(f'REPLACE {addr:#x} -> {fn:#x} via {t:#x} (overwrote {orig:08x} {nxt:08x})')
        else: raise SystemExit(f'unknown hook kind {kind}')
        t += 64
        if t > TRAMP_END: raise SystemExit('too many hooks')
    open(a.out + '.payload', 'wb').write(p)
    subprocess.check_call([sys.executable, os.path.join(os.path.dirname(__file__), '..', '..', 'tools', 'rtos_img.py'),
                           'repack', a.base, a.out, '--payload', a.out + '.payload'])
    os.unlink(a.out + '.payload')
    print('\n'.join(log))
    if a.map: open(a.map, 'w').write('\n'.join(log) + '\n')

if __name__ == '__main__': main()
