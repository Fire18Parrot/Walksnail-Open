def test(m):
    m.run("sdk_erate 0x528 2 0x10")
    o = m.out(0x8e800000, 0x40)
    magic = int.from_bytes(o[0:4], 'little')
    assert magic == 0x45524154, hex(magic)
    n = int.from_bytes(o[0x14:0x18], 'little')
    assert n > 0
    print("erate: %d reads" % n)
