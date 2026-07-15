/* sender: forward each frame once, plus an XOR parity every K frames so the
 * receiver can rebuild a single loss without a resend. Parity members are D
 * frames apart (interleaving) so a short burst doesn't kill one group.
 *
 * in  47010: harness frame = seq[4 BE] + 160B payload
 * out 47001: DATA  = 0x00 seq[4] payload[160]
 *            PARITY= 0x01 base[4] k[1] stride[1] xor[160]
 */
#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define PAYLOAD 160
#define HARNESS_FRAME (4 + PAYLOAD)
#define TYPE_DATA 0x00
#define TYPE_PARITY 0x01

#ifndef GROUP_K
#define GROUP_K 2
#endif
#ifndef ILEAVE_D
#define ILEAVE_D 2
#endif
#define MAX_LANES 64

int main(void) {
    const int K = GROUP_K, D = ILEAVE_D;

    int in_fd = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in me = {0};
    me.sin_family = AF_INET;
    me.sin_port = htons(47010);
    me.sin_addr.s_addr = inet_addr("127.0.0.1");
    if (bind(in_fd, (struct sockaddr *)&me, sizeof me) < 0) {
        perror("bind 47010");
        return 1;
    }

    int out_fd = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in relay = {0};
    relay.sin_family = AF_INET;
    relay.sin_port = htons(47001);
    relay.sin_addr.s_addr = inet_addr("127.0.0.1");

    unsigned char in[2048];
    unsigned char data[1 + 4 + PAYLOAD];
    unsigned char par[1 + 4 + 2 + PAYLOAD];

    // one running XOR per interleave lane
    static unsigned char acc[MAX_LANES][PAYLOAD];
    unsigned int base[MAX_LANES] = {0};
    int cnt[MAX_LANES] = {0};

    for (;;) {
        ssize_t n = recvfrom(in_fd, in, sizeof in, 0, NULL, NULL);
        if (n < HARNESS_FRAME) continue;

        unsigned int seq = ntohl(*(unsigned int *)in);   // keep BE bytes, host copy for math
        unsigned char *pl = in + 4;

        data[0] = TYPE_DATA;
        memcpy(data + 1, in, 4);
        memcpy(data + 5, pl, PAYLOAD);
        sendto(out_fd, data, sizeof data, 0, (struct sockaddr *)&relay, sizeof relay);

        int L = seq % D;
        if (cnt[L] == 0) base[L] = seq;
        for (int i = 0; i < PAYLOAD; i++) acc[L][i] ^= pl[i];
        cnt[L]++;

        if (cnt[L] == K) {
            unsigned int b = htonl(base[L]);
            par[0] = TYPE_PARITY;
            memcpy(par + 1, &b, 4);
            par[5] = K;
            par[6] = D;
            memcpy(par + 7, acc[L], PAYLOAD);
            sendto(out_fd, par, sizeof par, 0, (struct sockaddr *)&relay, sizeof relay);
            memset(acc[L], 0, PAYLOAD);
            cnt[L] = 0;
        }
    }
    return 0;
}
