#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/netdevice.h>
#include <linux/etherdevice.h>
#include <linux/stddef.h>
static int __init abiprobe2_init(void)
{
    struct net_device *d; unsigned char *b; int i;
    printk(KERN_INFO "ABIP: MINE szND=%zu szSKB=%zu L1=%u\n",
           sizeof(struct net_device), sizeof(struct sk_buff), (unsigned)L1_CACHE_BYTES);
    printk(KERN_INFO "ABIP: MINE off mtu=%zu type=%zu num_rx=%zu real_rx=%zu num_tx=%zu real_tx=%zu txqlen=%zu gso_max=%zu gso_segs=%zu\n",
        offsetof(struct net_device,mtu), offsetof(struct net_device,type),
        offsetof(struct net_device,num_rx_queues), offsetof(struct net_device,real_num_rx_queues),
        offsetof(struct net_device,num_tx_queues), offsetof(struct net_device,real_num_tx_queues),
        offsetof(struct net_device,tx_queue_len), offsetof(struct net_device,gso_max_size),
        offsetof(struct net_device,gso_max_segs));
    d = alloc_etherdev_mqs(0,1,1);
    if(!d){ printk(KERN_INFO "ABIP: alloc failed\n"); return 0; }
    b=(unsigned char*)d;
    for(i=0;i<1024;i+=2){
        unsigned int v=*(unsigned int*)(b+i); unsigned short h=*(unsigned short*)(b+i);
        if(v==1500) printk(KERN_INFO "ABIP: VND 1500 @%d (mtu)\n",i);
        if(v==65536) printk(KERN_INFO "ABIP: VND 65536 @%d (gso_max_size)\n",i);
        if(h==65535) printk(KERN_INFO "ABIP: VND 65535 @%d (gso_max_segs)\n",i);
        if(v==1000) printk(KERN_INFO "ABIP: VND 1000 @%d (tx_queue_len)\n",i);
    }
    printk(KERN_INFO "ABIP: VND netdev_priv-d=%ld\n",(long)((unsigned char*)netdev_priv(d)-b));
    free_netdev(d); printk(KERN_INFO "ABIP: done\n"); return 0;
}
module_init(abiprobe2_init);
MODULE_LICENSE("GPL");
static void __exit abiprobe2_exit(void){}
module_exit(abiprobe2_exit);
