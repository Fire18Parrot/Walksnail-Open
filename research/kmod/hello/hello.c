#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
static int __init hello_init(void){ printk(KERN_INFO "walksnail-hello: loaded, vermagic probe OK\n"); return 0; }
static void __exit hello_exit(void){ printk(KERN_INFO "walksnail-hello: unloaded\n"); }
module_init(hello_init); module_exit(hello_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("vermagic/ABI load-path probe");
