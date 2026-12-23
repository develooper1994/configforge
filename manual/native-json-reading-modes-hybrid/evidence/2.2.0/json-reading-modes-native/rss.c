#define _DEFAULT_SOURCE
#include <stdio.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/resource.h>
int main(int argc,char** argv) {
    pid_t pid; int status; struct rusage ru;
    if(argc<2) return 2;
    pid=fork();
    if(pid<0) return 2;
    if(pid==0){ execv(argv[1],argv+1); _exit(127); }
    if(wait4(pid,&status,0,&ru)!=pid || !WIFEXITED(status)) return 2;
    fprintf(stderr,"peak %ld\n",ru.ru_maxrss);
    return WEXITSTATUS(status);
}
