#define _DEFAULT_SOURCE
#include <stdio.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/resource.h>
int main(int argc,char **argv) {
  pid_t p;
  int status;
  struct rusage r;
  if(argc < 2) return 2;
  p=fork();
  if(p<0) return 2;
  if(!p){execv(argv[1],argv+1);_exit(127);}
  if(wait4(p,&status,0,&r)!=p || !WIFEXITED(status) || WEXITSTATUS(status)) return 3;
  fprintf(stderr,"%ld\n",r.ru_maxrss);
  return 0;
}
