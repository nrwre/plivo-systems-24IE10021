/* receiver: rebuild the stream from DATA + PARITY and push each frame to the
 * player the moment we have it (the player owns the deadline, so no local
 * jitter buffer - buffering would only make us later).
 *
 * in  47002: our DATA / PARITY
 * out 47020: seq[4 BE] + 160B payload
 *
 * recovery: parity holds XOR of k members that are `stride` apart. if exactly
 * one member is missing it's parity XOR (the others). retry on both parity and
 * late-data arrival so packet order doesn't matter.
 */
#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define PAYLOAD 160
#define TYPE_DATA 0x00
#define TYPE_PARITY 0x01

static int out_fd;
static struct sockaddr_in player;

static unsigned char *buf;        // n * PAYLOAD, indexed by seq
static unsigned char *have, *sent;
static unsigned char *ppl;        // parity payload, keyed by group base
static unsigned char *pk, *pstride, *phave;
static long N;

static void push(unsigned int seq) {
    if (seq >= (unsigned)N || sent[seq]) return;
    unsigned char out[4 + PAYLOAD];
    unsigned int be = htonl(seq);
    memcpy(out, &be, 4);
    memcpy(out + 4, buf + (long)seq * PAYLOAD, PAYLOAD);
    sendto(out_fd, out, sizeof out, 0, (struct sockaddr *)&player, sizeof player);
    sent[seq] = 1;
}

static void recover(unsigned int b) {
    if (b >= (unsigned)N || !phave[b]) return;
    int k = pk[b], s = pstride[b] < 1 ? 1 : pstride[b];

    int miss = -1, holes = 0;
    for (int j = 0; j < k; j++) {
        unsigned int m = b + (unsigned)j * s;
        if (m >= (unsigned)N) return;
        if (!have[m]) { holes++; miss = m; }
    }
    if (holes != 1) return;

    unsigned char *dst = buf + (long)miss * PAYLOAD;
    memcpy(dst, ppl + (long)b * PAYLOAD, PAYLOAD);
    for (int j = 0; j < k; j++) {
        unsigned int m = b + (unsigned)j * s;
        if ((int)m == miss) continue;
        unsigned char *o = buf + (long)m * PAYLOAD;
        for (int i = 0; i < PAYLOAD; i++) dst[i] ^= o[i];
    }
    have[miss] = 1;
    push(miss);
}

int main(void) {
    double dur = 60.0;
    const char *d = getenv("DURATION_S");
    if (d) dur = atof(d);
    N = (long)(dur * 1000.0 / 20.0) + 2000;

    buf     = calloc((size_t)N * PAYLOAD, 1);
    have    = calloc((size_t)N, 1);
    sent    = calloc((size_t)N, 1);
    ppl     = calloc((size_t)N * PAYLOAD, 1);
    pk      = calloc((size_t)N, 1);
    pstride = calloc((size_t)N, 1);
    phave   = calloc((size_t)N, 1);
    if (!buf || !have || !sent || !ppl || !pk || !pstride || !phave) {
        perror("calloc");
        return 1;
    }

    int in_fd = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in me = {0};
    me.sin_family = AF_INET;
    me.sin_port = htons(47002);
    me.sin_addr.s_addr = inet_addr("127.0.0.1");
    if (bind(in_fd, (struct sockaddr *)&me, sizeof me) < 0) {
        perror("bind 47002");
        return 1;
    }

    out_fd = socket(AF_INET, SOCK_DGRAM, 0);
    player.sin_family = AF_INET;
    player.sin_port = htons(47020);
    player.sin_addr.s_addr = inet_addr("127.0.0.1");

    unsigned char p[2048];
    for (;;) {
        ssize_t n = recvfrom(in_fd, p, sizeof p, 0, NULL, NULL);
        if (n < 1) continue;

        if (p[0] == TYPE_DATA && n >= 1 + 4 + PAYLOAD) {
            unsigned int seq = ntohl(*(unsigned int *)(p + 1));
            if (seq >= (unsigned)N) continue;
            if (!have[seq]) {
                memcpy(buf + (long)seq * PAYLOAD, p + 5, PAYLOAD);
                have[seq] = 1;
                push(seq);
            }
            // this frame may be the last piece of a nearby group
            for (int back = 0; back < 64; back++) {
                if ((unsigned)back > seq) break;
                if (phave[seq - back]) recover(seq - back);
            }
        } else if (p[0] == TYPE_PARITY && n >= 1 + 4 + 2 + PAYLOAD) {
            unsigned int b = ntohl(*(unsigned int *)(p + 1));
            int k = p[5], s = p[6];
            if (b >= (unsigned)N || k <= 0) continue;
            if (!phave[b]) {
                memcpy(ppl + (long)b * PAYLOAD, p + 7, PAYLOAD);
                pk[b] = k;
                pstride[b] = s < 1 ? 1 : s;
                phave[b] = 1;
            }
            recover(b);
        }
    }
    return 0;
}
