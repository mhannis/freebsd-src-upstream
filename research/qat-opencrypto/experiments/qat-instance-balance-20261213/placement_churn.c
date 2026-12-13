/* Synthetic QAT correctness test: concurrent variable AAD on one session.
 * Independent OpenSSL references; not a throughput benchmark.
 */
#include <sys/types.h>
#include <sys/ioctl.h>
#include <sys/cpuset.h>
#include <sys/sysctl.h>
#include <crypto/cryptodev.h>
#include <openssl/evp.h>
#include <pthread.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const unsigned aad_sizes[] = {0, 1, 7, 8, 12, 16, 20, 31, 32, 63, 64, 128, 240};
#define VARIANTS (sizeof(aad_sizes) / sizeof(aad_sizes[0]))
static int fd, bits, iterations;
static unsigned session_ids[64];
static unsigned char key[32];
static pthread_barrier_t barrier;
struct vector {
    unsigned char iv[12], aad[240], plain[160], cipher[160], tag[16];
    unsigned length, aad_length;
};
struct worker { unsigned id, good, bad_tags, errors; };

static void die(const char *msg) { perror(msg); exit(1); }

static void *worker_main(void *arg)
{
    struct worker *w = arg;
    struct vector v[VARIANTS];
    unsigned char output[160], tag[16];
    int count, tail;

    memset(v, 0, sizeof(v));
    for (unsigned j = 0; j < VARIANTS; j++) {
        v[j].length = 128 + 16 * (j % 3);
        v[j].aad_length = aad_sizes[j];
        v[j].iv[0] = w->id; v[j].iv[1] = j;
        for (unsigned n = 0; n < sizeof(v[j].aad); n++) v[j].aad[n] = n + j;
        for (unsigned n = 0; n < sizeof(v[j].plain); n++) v[j].plain[n] = n ^ w->id;
        EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
        if (ctx == NULL ||
            !EVP_EncryptInit_ex(ctx, bits == 128 ? EVP_aes_128_gcm() : EVP_aes_256_gcm(), NULL, key, v[j].iv) ||
            !EVP_EncryptUpdate(ctx, NULL, &count, v[j].aad, v[j].aad_length) ||
            !EVP_EncryptUpdate(ctx, v[j].cipher, &count, v[j].plain, v[j].length) ||
            !EVP_EncryptFinal_ex(ctx, v[j].cipher + count, &tail) ||
            !EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, 16, v[j].tag)) die("OpenSSL reference");
        EVP_CIPHER_CTX_free(ctx);
    }
    pthread_barrier_wait(&barrier);
    for (int i = 0; i < iterations; i++) {
        struct vector *p = &v[(i + w->id * 7) % VARIANTS];
        struct crypt_aead op = {0};
        op.ses = session_ids[w->id]; op.len = p->length;
        op.aad = p->aad; op.aadlen = p->aad_length;
        op.iv = p->iv; op.ivlen = sizeof(p->iv); op.tag = tag;
        op.op = COP_ENCRYPT; op.src = p->plain; op.dst = output;
        memset(tag, 0, sizeof(tag));
        if (ioctl(fd, CIOCCRYPTAEAD, &op) ||
            memcmp(output, p->cipher, p->length) || memcmp(tag, p->tag, 16)) {
            fprintf(stderr, "encrypt failed worker=%u iteration=%d aad=%u errno=%d\n", w->id, i, p->aad_length, errno);
            w->errors++; break;
        }
        w->good++;
        op.op = COP_DECRYPT; op.src = p->cipher;
        memcpy(tag, p->tag, 16);
        if (ioctl(fd, CIOCCRYPTAEAD, &op) || memcmp(output, p->plain, p->length)) {
            fprintf(stderr, "decrypt failed worker=%u iteration=%d aad=%u errno=%d\n", w->id, i, p->aad_length, errno);
            w->errors++; break;
        }
        w->good++;
        if (i % 17 == 0) {
            tag[0] ^= 1;
            errno = 0;
            if (ioctl(fd, CIOCCRYPTAEAD, &op) != -1 || errno != EBADMSG) {
                fprintf(stderr, "invalid tag accepted worker=%u iteration=%d errno=%d\n", w->id, i, errno);
                w->errors++; break;
            }
            w->bad_tags++;
        }
    }
    return NULL;
}

int main(int argc, char **argv)
{
    struct crypt_find_op find = {.crid = -1};
    struct session2_op session = {0};
    unsigned good = 0, bad = 0, errors = 0;
    if (argc != 4) { fprintf(stderr, "bits threads iterations\n"); return 2; }
    bits = atoi(argv[1]); int threads = atoi(argv[2]); iterations = atoi(argv[3]);
    if ((bits != 128 && bits != 256) || threads < 1 || threads > 64 || iterations < 1 || iterations > 10000) return 2;
    fd = open("/dev/crypto", O_RDWR); if (fd < 0) die("open crypto");
    strcpy(find.name, "qat_ocf0");
    if (ioctl(fd, CIOCFINDDEV, &find)) die("find QAT");
    session.cipher = CRYPTO_AES_NIST_GCM_16;
    session.keylen = bits / 8; session.key = key; session.crid = find.crid;
    session.ivlen = 12; session.maclen = 16;
    cpuset_t original, single;
    if (cpuset_getaffinity(CPU_LEVEL_WHICH, CPU_WHICH_TID, -1, sizeof(original), &original)) die("get affinity");
    CPU_ZERO(&single); CPU_SET(0, &single);
    if (cpuset_setaffinity(CPU_LEVEL_WHICH, CPU_WHICH_TID, -1, sizeof(single), &single)) die("pin creator");
    for (int i = 0; i < threads; i++) {
        if (ioctl(fd, CIOCGSESSION2, &session)) die("create session");
        session_ids[i] = session.ses;
    }
    if (cpuset_setaffinity(CPU_LEVEL_WHICH, CPU_WHICH_TID, -1, sizeof(original), &original)) die("restore affinity");
    char placement[4096]; size_t length = sizeof(placement);
    if (sysctlbyname("dev.qat_ocf.0.instance_sessions", placement, &length, NULL, 0)) die("read placement");
    fprintf(stderr, "placement=%s\n", placement);
    /* Releasing alternate creation slots leaves holes in the balanced case.
     * Refill must prefer those holes instead of blindly continuing a cursor. */
    for (int i = 0; i < threads; i += 2)
        if (ioctl(fd, CIOCFSESSION, &session_ids[i])) die("release alternate session");
    length = sizeof(placement);
    if (sysctlbyname("dev.qat_ocf.0.instance_sessions", placement, &length, NULL, 0)) die("read released placement");
    fprintf(stderr, "released=%s\n", placement);
    for (int i = 0; i < threads; i += 2) {
        if (ioctl(fd, CIOCGSESSION2, &session)) die("refill session");
        session_ids[i] = session.ses;
    }
    length = sizeof(placement);
    if (sysctlbyname("dev.qat_ocf.0.instance_sessions", placement, &length, NULL, 0)) die("read refilled placement");
    fprintf(stderr, "refilled=%s\n", placement);
    pthread_t *ids = calloc(threads, sizeof(*ids));
    struct worker *workers = calloc(threads, sizeof(*workers));
    if (!ids || !workers) die("allocate workers");
    pthread_barrier_init(&barrier, NULL, threads + 1);
    for (int i = 0; i < threads; i++) {
        workers[i].id = i;
        if (pthread_create(&ids[i], NULL, worker_main, &workers[i])) die("create worker");
    }
    pthread_barrier_wait(&barrier);
    for (int i = 0; i < threads; i++) {
        pthread_join(ids[i], NULL);
        good += workers[i].good; bad += workers[i].bad_tags; errors += workers[i].errors;
    }
    for (int i = 0; i < threads; i++)
        if (ioctl(fd, CIOCFSESSION, &session_ids[i])) die("free session");
    close(fd); free(ids); free(workers);
    printf("{\"bits\":%d,\"threads\":%d,\"iterations\":%d,\"verified_operations\":%u,\"invalid_tags_rejected\":%u,\"errors\":%u}\n",
        bits, threads, iterations, good, bad, errors);
    return errors ? 1 : 0;
}
