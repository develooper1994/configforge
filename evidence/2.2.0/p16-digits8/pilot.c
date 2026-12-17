#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "lanes/lanes.h"

static volatile unsigned long sink;
static uint32_t next(uint32_t *v) {
    *v ^= *v << 13; *v ^= *v >> 17; *v ^= *v << 5; return *v;
}
static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return (double)t.tv_sec * 1e9 + (double)t.tv_nsec;
}
static double run(const lanes_ops *o, unsigned char *p, size_t n) {
    unsigned long sum=0, v=0;
    size_t j,i;
    double t=now();
    for(j=0;j<1600000/n;j++)
        for(i=0;i<n;i++) if(o->digits8(p+i*8,&v)) sum+=v;
    sink=sum;
    return (now()-t)/(double)((1600000/n)*n);
}
int main(void) {
    uint32_t seeds[]={0x12345,0x9abc,0xcbc87321,0xe70ffca1,0xc60600f1}, state;
    unsigned char data[4104];
    const lanes_ops *p[]={lanes_scalar(),lanes_swar()};
    size_t sizes[]={1,2,8,512}, i,j,k,m,s,h;
    unsigned long a,b;
    if(!p[1])return 1;
    for(i=0;i<5;i++){
        state=seeds[i];
        for(j=0;j<200000;j++){
            for(k=0;k<8;k++) data[k]=(unsigned char)((j%5==0)?next(&state)%256:('0'+next(&state)%10));
            if(j%5==1){h=next(&state)%8;data[h]=(unsigned char)(next(&state)%256);}
            a=b=7777;
            if(p[0]->digits8(data,&a)!=p[1]->digits8(data,&b)||a!=b)return 2;
        }
    }
    for(i=0;i<5;i++)for(m=0;m<3;m++)for(s=0;s<4;s++){
        double ns[2]; unsigned char *q=data+i;
        size_t n=sizes[s];
        state=seeds[i]^(uint32_t)(m+1);
        for(j=0;j<n;j++){
            for(k=0;k<8;k++)q[8*j+k]=(unsigned char)('0'+next(&state)%10);
            if(m==2||(m==1&&(next(&state)%8==0))){
                h=next(&state)%8;q[8*j+h]=(unsigned char)('a'+next(&state)%26);
            }
        }
        (void)run(p[0],q,n);(void)run(p[1],q,n);
        for(j=0;j<9;j++){
            k=(i+j)%2;ns[k]=run(p[k],q,n);ns[1-k]=run(p[1-k],q,n);
            printf("%zu,%zu,%zu,%zu,%.3f,%.3f\n",i,m,n,j,ns[0],ns[1]);
        }
    }
    return 0;
}
