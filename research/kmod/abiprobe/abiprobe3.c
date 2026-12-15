#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/netdevice.h>
#include <linux/etherdevice.h>
#include <linux/stddef.h>
static int __init abiprobe3_init(void){
  struct net_device *d; unsigned char *b; int i;
  printk(KERN_INFO "ABIP3: MINE szND=%zu szSKB=%zu\n", sizeof(struct net_device), sizeof(struct sk_buff));
  printk(KERN_INFO "ABIP3: MINE mtu=%zu txqlen=%zu gso_max=%zu gso_segs=%zu num_tx=%zu num_rx=%zu\n",
    offsetof(struct net_device,mtu),offsetof(struct net_device,tx_queue_len),
    offsetof(struct net_device,gso_max_size),offsetof(struct net_device,gso_max_segs),
    offsetof(struct net_device,num_tx_queues),offsetof(struct net_device,num_rx_queues));
  d=alloc_etherdev_mqs(0,1,1); if(!d){printk("ABIP3: alloc fail\n");return 0;}
  b=(unsigned char*)d;
  for(i=0;i<1400;i+=2){ unsigned int v=*(unsigned int*)(b+i); unsigned short h=*(unsigned short*)(b+i);
    if(v==1500)printk(KERN_INFO "ABIP3: VND mtu(1500) @%d\n",i);
    if(v==1000)printk(KERN_INFO "ABIP3: VND txqlen(1000) @%d\n",i);
    if(v==65536)printk(KERN_INFO "ABIP3: VND 65536 @%d\n",i);
    if(h==65535)printk(KERN_INFO "ABIP3: VND 65535(u16) @%d\n",i);
  }
  free_netdev(d); printk(KERN_INFO "ABIP3: done\n"); return 0;
}
static void __exit abiprobe3_exit(void){}
module_init(abiprobe3_init); module_exit(abiprobe3_exit); MODULE_LICENSE("GPL");
