#ifndef GRAB_FILE
#define GRAB_FILE "/tmp/keygrab.test"
#endif
#ifndef RESERVE_FILE
#define RESERVE_FILE "/tmp/keyreserve.test"
#endif
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <signal.h>

#ifndef UI_PORT
#define UI_PORT 6222
#endif
#ifndef MIRROR_PORT
#define MIRROR_PORT 6223
#endif

static int bindudp(int port){
    int s=socket(AF_INET,SOCK_DGRAM,0); struct sockaddr_in a={0};
    a.sin_family=AF_INET; a.sin_port=htons(port); a.sin_addr.s_addr=htonl(0x7f000001);
    if(bind(s,(void*)&a,sizeof a)){perror("bind");_exit(2);} 
    fcntl(s,F_SETFL,O_NONBLOCK); return s;
}
static int rd(int s,unsigned char*b){ usleep(20000); return recv(s,b,16,0); }
static int fails=0;
#define CHECK(c,m) do{ if(!(c)){printf("FAIL: %s\n",m);fails++;} else printf("ok:   %s\n",m);}while(0)
static void setgrab(long pid){ if(pid<0){unlink(GRAB_FILE);return;} FILE*f=fopen(GRAB_FILE,"w"); fprintf(f,"%ld\n",pid); fclose(f);} 

int main(void){ signal(SIGPIPE,SIG_IGN); setvbuf(stdout,NULL,_IOLBF,0);
    int ui=bindudp(UI_PORT), mir=bindudp(MIRROR_PORT);
    int cl=socket(AF_INET,SOCK_DGRAM,0);
    struct sockaddr_in to={0}; to.sin_family=AF_INET; to.sin_port=htons(UI_PORT); to.sin_addr.s_addr=htonl(0x7f000001);
    unsigned char key[3]={0x40,4,1}, b[16]; int n;

    setgrab(-1);
    sendto(cl,key,3,0,(void*)&to,sizeof to);
    n=rd(ui,b); CHECK(n==3&&b[1]==4&&b[2]==1,"no grab: UI receives key");
    n=rd(mir,b); CHECK(n==4&&b[0]==0x40&&b[1]==4&&b[2]==1&&b[3]==0,"no grab: mirror gets 40 04 01 00");

    setgrab(getpid());
    sendto(cl,key,3,0,(void*)&to,sizeof to);
    n=rd(ui,b); CHECK(n<0,"live grab: UI receives nothing (sendto)");
    n=rd(mir,b); CHECK(n==4&&b[3]==1,"live grab: mirror gets key with grabbed=1");

    connect(cl,(void*)&to,sizeof to);
    n=send(cl,key,3,0); CHECK(n==3,"live grab: send() reports success");
    n=rd(ui,b); CHECK(n<0,"live grab: UI receives nothing (send/connected)");
    n=rd(mir,b); CHECK(n==4&&b[3]==1,"live grab: mirror gets send() key");

    pid_t c=fork(); if(!c)_exit(0); waitpid(c,0,0);
    setgrab(c);
    n=send(cl,key,3,0); CHECK(n==3,"dead owner: send ok");
    n=rd(ui,b); CHECK(n==3,"dead owner: grab lapses, UI receives key");
    rd(mir,b);

    setgrab(-1);
    unsigned char other[5]={1,2,3,4,5};
    n=send(cl,other,5,0); CHECK(n==5,"non-key packet passes");
    n=rd(ui,b); CHECK(n==5,"non-key packet reaches UI");
    n=rd(mir,b); CHECK(n<0,"non-key packet is not mirrored");

    setgrab(getpid());
    n=send(cl,other,5,0); n=rd(ui,b); CHECK(n==5,"non-key packet passes even during grab");
    rd(mir,b);

    /* other destination port must be untouched */
    int o=bindudp(7777); struct sockaddr_in t2=to; t2.sin_port=htons(7777);
    (void)sendto(cl,key,3,0,(void*)&t2,sizeof t2); n=rd(o,b); CHECK(n==3,"3-byte 0x40 packet to other port untouched");
    n=rd(mir,b); CHECK(n<0,"other port not mirrored");

    /* reserved gesture: RESERVE_FILE "<pid> <key> <flag>" */
    setgrab(-1);
    { FILE*r=fopen(RESERVE_FILE,"w"); fprintf(r,"%d 4 1\n",(int)getpid()); fclose(r); }
    sendto(cl,key,3,0,(void*)&to,sizeof to);
    n=rd(ui,b); CHECK(n<0,"reserved 4/1: UI receives nothing");
    n=rd(mir,b); CHECK(n==4&&b[1]==4&&b[2]==1&&b[3]==1,"reserved 4/1: mirrored with grabbed=1");
    { unsigned char k2[3]={0x40,4,0}; sendto(cl,k2,3,0,(void*)&to,sizeof to); }
    n=rd(ui,b); CHECK(n==3&&b[2]==0,"reserved 4/1: short 4/0 still reaches UI");
    rd(mir,b);
    { pid_t d=fork(); if(!d)_exit(0); waitpid(d,0,0);
      FILE*r=fopen(RESERVE_FILE,"w"); fprintf(r,"%d 4 1\n",(int)d); fclose(r); }
    sendto(cl,key,3,0,(void*)&to,sizeof to);
    n=rd(ui,b); CHECK(n==3,"reserved by dead pid: gesture reaches UI");
    rd(mir,b);
    unlink(RESERVE_FILE);

    /* error path keeps errno */
    int bad=socket(AF_INET,SOCK_STREAM,0); errno=0; n=send(bad,"abc",3,0);
    CHECK(n==-1&&errno==EPIPE||errno==ENOTCONN||errno==EDESTADDRREQ,"errno propagates on failure");

    setgrab(-1);
    printf(fails?"RESULT: %d FAILED\n":"RESULT: all passed\n",fails); return fails!=0;
}
