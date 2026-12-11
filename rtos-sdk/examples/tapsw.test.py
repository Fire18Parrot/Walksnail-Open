# Emulator check: run sdk_tapsw over a tiny range and confirm the result record is written.
import sys
def test(m):
    m.run("sdk_tapsw 0x200 0x204")
    o = m.out(0x8e800000, 0x40)
    magic = int.from_bytes(o[0:4], 'little')
    assert magic == 0x57535054, hex(magic)
    trials = int.from_bytes(o[0x10:0x14], 'little')
    assert trials > 0
    print("tapsw: %d trials, magic ok" % trials)
