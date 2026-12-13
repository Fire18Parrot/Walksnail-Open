/* iwstats_test -- exercise SIOCGIWSTATS, the ioctl that used to crash the
 * vendor kernel when the driver was built without CONFIG_WEXT_PRIV.
 *   usage: iwstats_test [ifname]
 */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include <linux/wireless.h>

int main(int argc, char **argv)
{
    const char *ifn = argc > 1 ? argv[1] : "wlan0";
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) { perror("socket"); return 1; }

    struct iwreq wrq;
    memset(&wrq, 0, sizeof(wrq));
    strncpy(wrq.ifr_name, ifn, IFNAMSIZ - 1);
    char extra[sizeof(struct iw_statistics)] = {0};
    wrq.u.data.pointer = extra;
    wrq.u.data.length = sizeof(extra);

    if (ioctl(s, SIOCGIWSTATS, &wrq) < 0) {
        perror("SIOCGIWSTATS");
        return 2;
    }
    struct iw_statistics st;
    memcpy(&st, extra, sizeof(st));
    printf("ok: %s qual=%d level=%d noise=%d updated=0x%x\n",
           ifn, st.qual.qual, st.qual.level, st.qual.noise, st.qual.updated);
    return 0;
}
