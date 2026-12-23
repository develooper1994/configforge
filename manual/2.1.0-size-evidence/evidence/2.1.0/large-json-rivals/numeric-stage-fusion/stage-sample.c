/* Research-only Linux x86-64 instruction sampler. No alloc/syscalls in handler. */
#define _GNU_SOURCE
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/time.h>
#include <ucontext.h>
#define SAMPLE_CAP 20000
static volatile sig_atomic_t used;
static uintptr_t slots[SAMPLE_CAP];
static void hit(int signo, siginfo_t *info, void *context) {
    ucontext_t *uc = (ucontext_t *)context;
    sig_atomic_t i = used;
    (void)signo;
    (void)info;
    if (i < SAMPLE_CAP) {
        slots[i] = (uintptr_t)uc->uc_mcontext.gregs[REG_RIP];
        used = i + 1;
    }
}
void stage_start(void) {
    struct sigaction sa = {0};
    struct itimerval it = {{0,0},{0,0}};
    const char *arg=getenv("CF_SAMPLE_US");
    long us;
    if(!arg) return;
    us=strtol(arg,NULL,10);
    if(us<1000 || us>100000) exit(61);
    sa.sa_sigaction = hit;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    if(sigemptyset(&sa.sa_mask) || sigaction(SIGPROF, &sa, NULL)) exit(62);
    it.it_value.tv_usec=us;
    it.it_interval.tv_usec=us;
    if(setitimer(ITIMER_PROF,&it,NULL)) exit(63);
}
void stage_end(void) {
    sigset_t mask;
    struct itimerval it = {{0,0},{0,0}};
    sig_atomic_t i;
    if(!getenv("CF_SAMPLE_US")) return;
    if(sigemptyset(&mask)||sigaddset(&mask,SIGPROF)||sigprocmask(SIG_BLOCK,&mask,NULL)||
       setitimer(ITIMER_PROF,&it,NULL)) exit(64);
    if (used==SAMPLE_CAP) exit(65);
    for(i=0;i<used;++i) fprintf(stderr,"%#lx\n",(unsigned long)slots[i]);
}
