/* Synthetic independent CBC and HMAC checks; no throughput claims. */
#include <sys/types.h>
#include <sys/ioctl.h>
#include <crypto/cryptodev.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void check(int ok, const char *what) { if (!ok) { perror(what); exit(1); } }
int main(void)
{
    unsigned char key[32], iv[16], input[512], expected[512], output[512], tag[32], want[32];
    int fd = open("/dev/crypto", O_RDWR), len, tail; unsigned ntag, operations=0;
    struct crypt_find_op find = {.crid = -1};
    check(fd >= 0, "open"); strcpy(find.name, "qat_ocf0");
    check(ioctl(fd, CIOCFINDDEV, &find) == 0, "find qat");
    for (unsigned i=0;i<32;i++) key[i]=(unsigned char)i;
    for (unsigned i=0;i<16;i++) iv[i]=(unsigned char)(i+32);
    for (int bits=128; bits<=256; bits+=128) {
        struct session2_op s={0};
        s.cipher=CRYPTO_AES_CBC; s.key=key; s.keylen=bits/8; s.crid=find.crid;
        check(ioctl(fd,CIOCGSESSION2,&s)==0,"CBC session");
        for (unsigned iteration=0;iteration<200;iteration++) {
            unsigned size=16*(1+iteration%32);
            for (unsigned i=0;i<size;i++) input[i]=(unsigned char)(i+iteration);
            EVP_CIPHER_CTX *ctx=EVP_CIPHER_CTX_new(); check(ctx!=NULL,"ctx");
            check(EVP_EncryptInit_ex(ctx,bits==128?EVP_aes_128_cbc():EVP_aes_256_cbc(),NULL,key,iv)==1,"init");
            check(EVP_CIPHER_CTX_set_padding(ctx,0)==1,"padding");
            check(EVP_EncryptUpdate(ctx,expected,&len,input,size)==1,"update");
            check(EVP_EncryptFinal_ex(ctx,expected+len,&tail)==1,"final");
            EVP_CIPHER_CTX_free(ctx);
            struct crypt_op op={.ses=s.ses,.op=COP_ENCRYPT,.len=size,.src=input,.dst=output,.iv=iv};
            check(ioctl(fd,CIOCCRYPT,&op)==0,"CBC encrypt");
            check(memcmp(output,expected,size)==0,"CBC reference"); operations++;
            op.op=COP_DECRYPT;op.src=expected;
            check(ioctl(fd,CIOCCRYPT,&op)==0,"CBC decrypt");
            check(memcmp(output,input,size)==0,"CBC plaintext");operations++;
        }
        check(ioctl(fd,CIOCFSESSION,&s.ses)==0,"close CBC");
    }
    struct session2_op s={0}; s.mac=CRYPTO_SHA2_256_HMAC; s.mackey=key;s.mackeylen=32;s.crid=find.crid;
    check(ioctl(fd,CIOCGSESSION2,&s)==0,"HMAC session");
    for(unsigned iteration=0;iteration<200;iteration++) {
        unsigned size=1+iteration*13%512;
        for(unsigned i=0;i<size;i++) input[i]=(unsigned char)(i^iteration);
        check(HMAC(EVP_sha256(),key,32,input,size,want,&ntag)!=NULL && ntag==32,"HMAC ref");
        struct crypt_op op={.ses=s.ses,.op=COP_ENCRYPT,.len=size,.src=input,.mac=tag};
        check(ioctl(fd,CIOCCRYPT,&op)==0,"HMAC operation");
        check(memcmp(want,tag,32)==0,"HMAC compare");operations++;
    }
    check(ioctl(fd,CIOCFSESSION,&s.ses)==0,"close HMAC");close(fd);
    printf("{\"verified_operations\":%u,\"errors\":0}\n",operations);
    return 0;
}
