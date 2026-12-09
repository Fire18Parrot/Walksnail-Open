# Live mode: emu.py already wrote the segments and ran sdk_live_init.
emu.check(set(emu.commands) == {'sdk_ping', 'sdk_peek', 'phy_irq_debug'}, 'both commands registered')
emu.check(all(0x8d000000 <= d < 0x8e000000 for n, d in emu.commands.items() if n != 'phy_irq_debug'), 'registered definitions are heap copies')
emu.check(any('live patch' in f for f, _ in emu.log), 'load message logged')
emu.cli('sdk_ping'); emu.cli('sdk_ping')
emu.check([a[0] for f, a in emu.log if f.startswith('sdk_ping')] == [1, 2], 'ping counter in .bss counts 1, 2')
emu.wr32(0x8e000100, 0x11111111); emu.wr32(0x8e000104, 0x22222222)
emu.cli('sdk_peek 0x8e000100 2')
emu.check(emu.mem(0x8e800000, 20) == struct.pack('<5I', 0x4b454550, 0x8e000100, 2, 0x11111111, 0x22222222), 'peek result in SDK_OUT')
emu.cli('sdk_peek  0X8E000104')
emu.check(emu.rd32(0x8e800008) == 4 and emu.rd32(0x8e80000c) == 0x22222222, 'default N=4, extra spaces, 0X prefix')
n = len(emu.log); emu.cli('sdk_peek'); emu.check('usage' in emu.log[n][0], 'usage without an address')

# reload: a second live load drops this patch's commands (their code is overwritten) before registering
emu.live_load(emu.elf)
emu.check(sorted(emu.commands) == ['phy_irq_debug', 'sdk_peek', 'sdk_ping'], 'reload: each command once, bootstrap slot kept')
emu.check(0x8a465748 not in emu.freed, 'reload: the static bootstrap definition is never freed')
emu.check(emu.rd32(0x8a465750) == 0x8a04efe4, 'bootstrap slot restored')
emu.check(len(emu.freed) == 4, 'reload: the two old definitions and their list nodes freed')
