/*
 * Minimal Artosyn AR9201 (Sirius) machine for bring-up testing.
 *
 * This is intentionally tiny: enough to let a stock AR9201 kernel reach its
 * early console so we can study boot, not a cycle-accurate SoC model.
 *
 *   RAM        0x80000000  (size from -m)
 *   GICv2      0x2c001000 (GICD) / 0x2c002000 (GICC)
 *              0x2c004000 (GICH) / 0x2c006000 (GICV)
 *   UART0      0x40500000  (16550, reg-shift 2, 32-bit reg-io-width)
 *
 * Unmapped AR9201 MMIO (baseband 0x60600000, sysctl 0x60400000, ...) reads as
 * zero because MachineClass.ignore_memory_transaction_failures is set.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/units.h"
#include "qapi/error.h"
#include "qemu/error-report.h"
#include "qom/object.h"
#include "hw/core/boards.h"
#include "hw/core/qdev-properties.h"
#include "hw/core/cpu.h"
#include "hw/core/sysbus.h"
#include "hw/char/serial-mm.h"
#include "hw/intc/arm_gic.h"
#include "hw/intc/arm_gic_common.h"
#include "hw/misc/unimp.h"
#include "hw/arm/boot.h"
#include "system/address-spaces.h"
#include "system/system.h"
#include "target/arm/cpu.h"
#include "target/arm/gtimer.h"

#define TYPE_ARTOSYN_MACHINE MACHINE_TYPE_NAME("artosyn")
OBJECT_DECLARE_SIMPLE_TYPE(ArtosynMachineState, ARTOSYN_MACHINE)

#define ARTOSYN_RAM_BASE   0x80000000ULL
#define ARTOSYN_GIC_DIST   0x2c001000ULL
#define ARTOSYN_GIC_CPU    0x2c002000ULL
#define ARTOSYN_GIC_HYP    0x2c004000ULL
#define ARTOSYN_GIC_VCPU   0x2c006000ULL
#define ARTOSYN_UART0      0x40500000ULL
#define ARTOSYN_NUM_SPI    128
#define ARTOSYN_NUM_IRQ    (ARTOSYN_NUM_SPI + GIC_INTERNAL)

struct ArtosynMachineState {
    MachineState parent;
    struct arm_boot_info bootinfo;
};

static void artosyn_init(MachineState *machine)
{
    ArtosynMachineState *s = ARTOSYN_MACHINE(machine);
    MemoryRegion *sysmem = get_system_memory();
    MemoryRegion *ram = g_new(MemoryRegion, 1);
    DeviceState *gic;
    CPUState *cpu;
    int i;

    memory_region_init_ram(ram, NULL, "artosyn.ram", machine->ram_size,
                           &error_fatal);
    memory_region_add_subregion(sysmem, ARTOSYN_RAM_BASE, ram);

    cpu = cpu_create(machine->cpu_type);

    gic = qdev_new(TYPE_ARM_GIC);
    qdev_prop_set_uint32(gic, "num-irq", ARTOSYN_NUM_IRQ);
    qdev_prop_set_uint32(gic, "revision", 2);
    qdev_prop_set_uint32(gic, "num-cpu", 1);
    qdev_prop_set_bit(gic, "has-security-extensions", true);
    qdev_prop_set_bit(gic, "has-virtualization-extensions", true);
    sysbus_realize_and_unref(SYS_BUS_DEVICE(gic), &error_fatal);
    sysbus_mmio_map(SYS_BUS_DEVICE(gic), 0, ARTOSYN_GIC_DIST);
    sysbus_mmio_map(SYS_BUS_DEVICE(gic), 1, ARTOSYN_GIC_CPU);
    sysbus_mmio_map(SYS_BUS_DEVICE(gic), 2, ARTOSYN_GIC_HYP);
    sysbus_mmio_map(SYS_BUS_DEVICE(gic), 3, ARTOSYN_GIC_VCPU);

    sysbus_connect_irq(SYS_BUS_DEVICE(gic), 0,
                       qdev_get_gpio_in(DEVICE(cpu), ARM_CPU_IRQ));
    sysbus_connect_irq(SYS_BUS_DEVICE(gic), 1,
                       qdev_get_gpio_in(DEVICE(cpu), ARM_CPU_FIQ));
    sysbus_connect_irq(SYS_BUS_DEVICE(gic), 2,
                       qdev_get_gpio_in(DEVICE(cpu), ARM_CPU_VIRQ));
    sysbus_connect_irq(SYS_BUS_DEVICE(gic), 3,
                       qdev_get_gpio_in(DEVICE(cpu), ARM_CPU_VFIQ));

    /*
     * Generic timer PPIs. The AR9201 DTB lists <13 14 11 10>, i.e. INTIDs
     * 29/30/27/26 for secure-phys / ns-phys / hyp / virt.
     */
    {
        const struct { int gtimer; int intid; } timers[] = {
            { GTIMER_PHYS, 30 }, { GTIMER_VIRT, 26 },
            { GTIMER_HYP,  27 }, { GTIMER_SEC,  29 },
        };
        for (i = 0; i < ARRAY_SIZE(timers); i++) {
            qdev_connect_gpio_out(DEVICE(cpu), timers[i].gtimer,
                                  qdev_get_gpio_in(gic,
                                      ARTOSYN_NUM_SPI + timers[i].intid));
        }
    }

    /* UART0: DTB INTID 0x31 (SPI 49) -> GIC input line 17. */
    serial_mm_init(sysmem, ARTOSYN_UART0, 2,
                   qdev_get_gpio_in(gic, 49 - GIC_INTERNAL),
                   115200, serial_hd(0), DEVICE_LITTLE_ENDIAN);

    /* A few AR9201 blocks the kernel pokes early; keep them from aborting. */
    create_unimplemented_device("artosyn.sysctl", 0x60400000, 0x10000);
    create_unimplemented_device("artosyn.pinshare", 0x60633000, 0x1000);
    create_unimplemented_device("artosyn.baseband", 0x60680000, 0x1000);

    s->bootinfo.ram_size = machine->ram_size;
    s->bootinfo.loader_start = ARTOSYN_RAM_BASE;
    s->bootinfo.board_id = 0;
    s->bootinfo.psci_conduit = QEMU_PSCI_CONDUIT_DISABLED;

    /*
     * Only go through the Linux-kernel loader when -kernel was given.
     * Raw firmware (SPL/U-Boot) at a fixed link address is injected via
     * -device loader,file=...,addr=...,cpu-num=0 on the command line
     * instead, so the real reset vector/entry point is used untouched.
     */
    if (machine->kernel_filename) {
        arm_load_kernel(ARM_CPU(cpu), machine, &s->bootinfo);
    }
}

static void artosyn_machine_init(ObjectClass *oc, const void *data)
{
    MachineClass *mc = MACHINE_CLASS(oc);
    static const char * const valid_cpu_types[] = {
        ARM_CPU_TYPE_NAME("cortex-a7"),
        NULL
    };

    mc->desc = "Artosyn AR9201 (Sirius) bring-up stub";
    mc->init = artosyn_init;
    mc->valid_cpu_types = valid_cpu_types;
    mc->default_cpu_type = ARM_CPU_TYPE_NAME("cortex-a7");
    mc->max_cpus = 1;
    mc->min_cpus = 1;
    mc->ignore_memory_transaction_failures = true;
    mc->no_parallel = true;
}

static const TypeInfo artosyn_machine_type = {
    .name = TYPE_ARTOSYN_MACHINE,
    .parent = TYPE_MACHINE,
    .instance_size = sizeof(ArtosynMachineState),
    .class_init = artosyn_machine_init,
};

static void artosyn_machine_register_types(void)
{
    type_register_static(&artosyn_machine_type);
}

type_init(artosyn_machine_register_types)
