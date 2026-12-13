/* Local QAT validation/benchmark harness. Uses only synthetic test data. */
#include <sys/types.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <crypto/cryptodev.h>
#include <openssl/evp.h>
#include <pthread.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define SAMPLES 32768
static pthread_barrier_t barrier;
struct worker {
    int bits, size, seconds, decrypt, hold, id;
    uint64_t operations, samples[SAMPLES];
    unsigned nsamples;
    int error;
};
static uint64_t ns(void) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}
static void die(const char *s) { perror(s); exit(1); }
static int cmp(const void *a, const void *b) {
    uint64_t x=*(const uint64_t *)a,y=*(const uint64_t *)b;
    return (x>y)-(x<y);
}
static void *run(void *arg) {
    struct worker *w=arg;
    unsigned char key[32]={0},iv[12]={0},aad[20]={0},tag[16],ref_tag[16];
    unsigned char *plain=calloc(1,w->size+16),*ref=calloc(1,w->size+16),*buf=calloc(1,w->size+16);
    struct crypt_find_op find={.crid=-1};
    struct session2_op session={0};
    struct crypt_aead op={0};
    int fd=open("/dev/crypto",O_RDWR),n,tail;
    if(fd<0 || !plain || !ref || !buf) die("allocate/open");
    strcpy(find.name,"qat_ocf0");
    if(ioctl(fd,CIOCFINDDEV,&find)) die("find QAT");
    key[0]=(unsigned char)w->id;
    for(int i=0;i<w->size;i++) plain[i]=(unsigned char)i;
    EVP_CIPHER_CTX *ctx=EVP_CIPHER_CTX_new();
    if(!ctx || !EVP_EncryptInit_ex(ctx,w->bits==128?EVP_aes_128_gcm():EVP_aes_256_gcm(),NULL,key,iv) ||
       !EVP_EncryptUpdate(ctx,NULL,&n,aad,sizeof(aad)) ||
       !EVP_EncryptUpdate(ctx,ref,&n,plain,w->size) ||
       !EVP_EncryptFinal_ex(ctx,ref+n,&tail) ||
       !EVP_CIPHER_CTX_ctrl(ctx,EVP_CTRL_GCM_GET_TAG,16,ref_tag)) die("OpenSSL reference");
    EVP_CIPHER_CTX_free(ctx);
    session.cipher=CRYPTO_AES_NIST_GCM_16; session.keylen=w->bits/8;
    session.key=key; session.crid=find.crid; session.ivlen=12; session.maclen=16;
    if(ioctl(fd,CIOCGSESSION2,&session)) die("QAT session");
    op.ses=session.ses; op.op=w->decrypt?COP_DECRYPT:COP_ENCRYPT;
    op.len=w->size; op.aadlen=sizeof(aad); op.ivlen=sizeof(iv);
    op.src=w->decrypt?ref:plain; op.dst=buf; op.aad=aad; op.iv=iv; op.tag=tag;
    memcpy(tag,ref_tag,16);
    if(ioctl(fd,CIOCCRYPTAEAD,&op) || memcmp(buf,w->decrypt?plain:ref,w->size) ||
       (!w->decrypt && memcmp(tag,ref_tag,16))) die("initial crypto verification");
    pthread_barrier_wait(&barrier);
    uint64_t end=ns()+(uint64_t)w->seconds*1000000000;
    if(w->hold) { puts("SESSION_READY"); fflush(stdout); sleep(w->seconds); }
    else do {
        int sample=(w->operations%64)==0 && w->nsamples<SAMPLES;
        uint64_t begin=sample?ns():0;
        if(ioctl(fd,CIOCCRYPTAEAD,&op)) {w->error=errno;break;}
        if(sample) w->samples[w->nsamples++]=ns()-begin;
        w->operations++;
        if((w->operations%1024)==0 &&
           (memcmp(buf,w->decrypt?plain:ref,w->size) || (!w->decrypt && memcmp(tag,ref_tag,16)))) {
            w->error=EILSEQ;break;
        }
    } while(ns()<end);
    op.op=COP_DECRYPT; op.src=ref; memcpy(tag,ref_tag,16); tag[0]^=1;
    if(ioctl(fd,CIOCCRYPTAEAD,&op)!=-1 || errno!=EBADMSG) w->error=EILSEQ;
    if(ioctl(fd,CIOCFSESSION,&session.ses)) w->error=errno;
    close(fd);free(plain);free(ref);free(buf);
    return NULL;
}
static double cpu(const struct rusage *r) {
    return r->ru_utime.tv_sec+r->ru_utime.tv_usec/1e6+r->ru_stime.tv_sec+r->ru_stime.tv_usec/1e6;
}
int main(int argc,char **argv) {
    if(argc!=6) {fprintf(stderr,"bits bytes threads seconds encrypt|decrypt|hold\n");return 2;}
    int bits=atoi(argv[1]),bytes=atoi(argv[2]),threads=atoi(argv[3]),seconds=atoi(argv[4]);
    if((bits!=128 && bits!=256)||bytes<1||bytes>65536||threads<1||threads>64||seconds<1||seconds>60) return 2;
    struct worker *w=calloc(threads,sizeof(*w)); pthread_t *t=calloc(threads,sizeof(*t));
    uint64_t *samples=calloc((size_t)threads*SAMPLES,sizeof(*samples)),ops=0; unsigned count=0;
    struct rusage before,after; int errors=0;
    pthread_barrier_init(&barrier,NULL,threads+1);
    for(int i=0;i<threads;i++) {
        w[i].bits=bits;w[i].size=bytes;w[i].seconds=seconds;w[i].id=i;
        w[i].decrypt=!strcmp(argv[5],"decrypt");w[i].hold=!strcmp(argv[5],"hold");
        if(pthread_create(&t[i],NULL,run,&w[i])) die("pthread_create");
    }
    getrusage(RUSAGE_SELF,&before); pthread_barrier_wait(&barrier); uint64_t start=ns();
    for(int i=0;i<threads;i++) {pthread_join(t[i],NULL);ops+=w[i].operations;errors+=w[i].error!=0;
        memcpy(samples+count,w[i].samples,w[i].nsamples*sizeof(*samples));count+=w[i].nsamples;}
    double elapsed=(ns()-start)/1e9;getrusage(RUSAGE_SELF,&after);qsort(samples,count,sizeof(*samples),cmp);
    printf("{\"bits\":%d,\"bytes\":%d,\"threads\":%d,\"mode\":\"%s\",\"operations\":%llu,\"seconds\":%.6f,\"gbps\":%.6f,\"cpu_seconds\":%.6f,\"p50_us\":%.3f,\"p95_us\":%.3f,\"p99_us\":%.3f,\"errors\":%d}\n",
        bits,bytes,threads,argv[5],(unsigned long long)ops,elapsed,ops*(double)bytes*8/elapsed/1e9,cpu(&after)-cpu(&before),
        count?samples[count/2]/1e3:0,count?samples[count*95/100]/1e3:0,count?samples[count*99/100]/1e3:0,errors);
    return errors?1:0;
}
