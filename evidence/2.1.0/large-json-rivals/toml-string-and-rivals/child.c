/* Fresh short-lived parent to avoid carrying Python's pre-exec RSS high-water. */
#define _DEFAULT_SOURCE 1
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
int main(int argc,char** argv) {
    int status;
    struct rusage usage;
    pid_t child;
    if(argc!=4)return 2;
    child=fork();
    if(child<0)return 2;
    if(child==0){execv(argv[1],argv+1);_exit(127);}
    while(wait4(child,&status,0,&usage)<0)if(errno!=EINTR)return 2;
    if(!WIFEXITED(status))return 2;
    if(WEXITSTATUS(status)==0)fprintf(stderr,"PEAK %ld\n",usage.ru_maxrss);
    return WEXITSTATUS(status);
}
