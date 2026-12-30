#include "net.h"

#include <stdio.h>
#include <string.h>

/*
 * Vi tri [start, start + count) tren vong dem tuong ung voi 1 hoac 2 doan nho lien tuc.
 * Tra ve so doan da dien vao iov.
 */
static int ring_segments(char *data, unsigned capacity, unsigned start, unsigned count, struct iovec iov[2]) {
    if (count == 0) return 0;
    start %= capacity;
    unsigned first = capacity - start < count ? capacity - start : count;
    iov[0].iov_base = data + start;
    iov[0].iov_len = first;
    if (first == count) return 1;
    iov[1].iov_base = data;
    iov[1].iov_len = count - first;
    return 2;
}

/* === NHAN === */

void net_receive(ClientSession *cli) {
    InputRing *in = &cli->in;
    unsigned space = INPUT_RING_SIZE - in->length;
    if (space == 0 || cli->eof) return;

    struct iovec iov[2];
    int count = ring_segments(in->data, INPUT_RING_SIZE, in->head + in->length, space, iov);
    int got = sock_readv(cli->sock, iov, count);
    if (got > 0) {
        in->length += (unsigned)got;
        cli->last_heard = now_ms();
    } else if (got == 0) cli->eof = 1;
    else if (!is_wouldblock() && !is_interrupted()) cli->closing = 1;
}

static void input_drop(InputRing *in, unsigned count) {
    in->head = (in->head + count) % INPUT_RING_SIZE;
    in->length -= count;
}

/* Khoang cach tu dau vong dem den '\n' dau tien trong `limit` byte, hoac -1 */
static int input_find_newline(const InputRing *in, unsigned limit) {
    if (limit > in->length) limit = in->length;
    for (unsigned done = 0; done < limit;) {
        unsigned at = (in->head + done) % INPUT_RING_SIZE;
        unsigned run = INPUT_RING_SIZE - at < limit - done ? INPUT_RING_SIZE - at : limit - done;
        const char *hit = memchr(in->data + at, '\n', run);
        if (hit) return (int)(done + (unsigned)(hit - (in->data + at)));
        done += run;
    }
    return -1;
}

int net_next_line(ClientSession *cli, char line[BUFF_SIZE]) {
    InputRing *in = &cli->in;

    if (cli->discarding) {
        /* Bo phan con lai cua mot dong qua dai, khong de duoi cua no thanh lenh moi */
        int nl = input_find_newline(in, in->length);
        input_drop(in, nl < 0 ? in->length : (unsigned)nl + 1);
        if (nl < 0) return 0;
        cli->discarding = 0;
    }

    int length = input_find_newline(in, BUFF_SIZE);
    if (length < 0) {
        if (in->length < BUFF_SIZE) return 0;
        cli->discarding = 1;
        send_to_client(cli, "400 Dong lenh qua dai!\n");
        return -1;
    }

    struct iovec part[2];
    int parts = ring_segments(in->data, INPUT_RING_SIZE, in->head, (unsigned)length, part);
    size_t copied = 0;
    for (int i = 0; i < parts; ++i) {
        memcpy(line + copied, part[i].iov_base, part[i].iov_len);
        copied += part[i].iov_len;
    }
    input_drop(in, (unsigned)length + 1);
    if (length > 0 && line[length - 1] == '\r') --length;
    line[length] = '\0';
    if (memchr(line, '\0', (size_t)length)) {
        send_to_client(cli, "400 Dong lenh chua ky tu khong hop le!\n");
        return -1;
    }
    return 1;
}

/* === GUI === */

int net_can_reply(const ClientSession *cli) {
    return OUTPUT_RING_SIZE - cli->out.length >= MAX_RESPONSE_LEN;
}

static void output_sent(ClientSession *cli, unsigned count) {
    OutputRing *out = &cli->out;
    out->head = (out->head + count) % OUTPUT_RING_SIZE;
    out->length -= count;
    cli->last_progress = now_ms();
}

/* Chep vao cuoi hang doi. Hang doi day nghia la client khong chiu doc -> ngat, khong cho. */
static int output_append(ClientSession *cli, const char *data, size_t size) {
    OutputRing *out = &cli->out;
    if (size > OUTPUT_RING_SIZE - out->length) {
        printf("[!] Client %s:%d khong nhan du lieu kip thoi, se ngat ket noi.\n", cli->ip, cli->port);
        fflush(stdout);
        cli->closing = 1;
        return 0;
    }
    struct iovec part[2];
    int parts = ring_segments(out->data, OUTPUT_RING_SIZE, out->head + out->length, (unsigned)size, part);
    for (int i = 0; i < parts; ++i) {
        memcpy(part[i].iov_base, data, part[i].iov_len);
        data += part[i].iov_len;
    }
    if (out->length == 0) cli->last_progress = now_ms();
    out->length += (unsigned)size;
    return 1;
}

int send_to_client(ClientSession *cli, const char *msg) {
    if (!cli || cli->closing || !IS_VALIDSOCKET(cli->sock)) return 0;
    size_t size = strlen(msg);
    if (size > OUTPUT_RING_SIZE - cli->out.length) net_flush(cli);
    return !cli->closing && output_append(cli, msg, size);
}

void net_flush(ClientSession *cli) {
    OutputRing *out = &cli->out;
    while (out->length > 0 && !cli->closing && IS_VALIDSOCKET(cli->sock)) {
        struct iovec part[2];
        int parts = ring_segments(out->data, OUTPUT_RING_SIZE, out->head, out->length, part);
        int sent = sock_writev(cli->sock, part, parts);
        if (sent > 0) {
            output_sent(cli, (unsigned)sent);
        } else if (sent < 0 && is_interrupted()) {
            continue;
        } else {
            if (sent < 0 && !is_wouldblock()) cli->closing = 1;
            return;
        }
    }
}

int send_iov(ClientSession *cli, const struct iovec *iov, int count) {
    if (!cli || cli->closing || !IS_VALIDSOCKET(cli->sock)) return 0;

    struct iovec all[SOCK_IOV_MAX];
    int used = ring_segments(cli->out.data, OUTPUT_RING_SIZE, cli->out.head, cli->out.length, all);
    for (int i = 0; i < count && used < SOCK_IOV_MAX; ++i) all[used++] = iov[i];

    int sent = sock_writev(cli->sock, all, used);
    if (sent < 0) {
        if (!is_wouldblock() && !is_interrupted()) {
            cli->closing = 1;
            return 0;
        }
        sent = 0;
    }
    unsigned from_queue = (unsigned)sent < cli->out.length ? (unsigned)sent : cli->out.length;
    if (from_queue) output_sent(cli, from_queue);
    size_t skip = (size_t)sent - from_queue;    /* So byte cua cac manh moi da duoc gui */

    for (int i = 0; i < count; ++i) {
        size_t done = skip < iov[i].iov_len ? skip : iov[i].iov_len;
        skip -= done;
        if (done < iov[i].iov_len &&
            !output_append(cli, (const char *)iov[i].iov_base + done, iov[i].iov_len - done)) return 0;
    }
    return 1;
}

void net_check_stalled(ClientSession *cli, long long now) {
    if (cli->closing) return;
    int stuck = cli->out.length > 0 && now - cli->last_progress >= SEND_STALL_MS;
    int silent = cli->heartbeat && !cli->eof && now - cli->last_heard >= HEARTBEAT_MS;
    if (!stuck && !silent) return;
    printf("[!] Client %s:%d %s, se ngat ket noi.\n", cli->ip, cli->port,
           stuck ? "khong nhan them du lieu" : "khong con gui PING");
    fflush(stdout);
    cli->closing = 1;
}
