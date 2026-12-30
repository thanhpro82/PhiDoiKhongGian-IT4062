/*
 * VAULT, mo hinh poll() (HW7 Bai 1): mot luong phuc vu moi khach, moi khach la mot may trang thai.
 *
 *   RECEIVING --het tep--> TRANSFORMING --> SENDING --gui xong--> RECEIVING (tep ke tiep)
 *       +------- loi ----------+---------------+----> REFUSING --> DISCARDING --> ngat
 *
 * Moi vong lap, moi khach chi duoc MOT viec nho: mot lan recv(), mot doan tep hoac mot lan send(). Nho vay tep 16 MB
 * cua nguoi nay khong bat nguoi khac cho, va khong ham nao o day duoc phep cho mang.
 */
#include "vault_job.h"
#include "protocol.h"

#include <stdlib.h>

typedef enum { RECEIVING, TRANSFORMING, SENDING, REFUSING, DISCARDING } Phase;

typedef struct {
    socket_t sock;
    struct in_addr address;
    Phase phase;
    long long deadline;         /* Ngat neu toi luc nay van khong co tien trien */
    VaultJob job;
    VaultInput in;
    size_t pending, sent;       /* out[sent .. pending) con phai gui */
    unsigned char out[VAULT_HEADER + VAULT_CHUNK];
} Visitor;

static Visitor *g_visitors[VAULT_SOCKETS];
static int g_count;

static void refuse(Visitor *v) {
    vault_job_reset(&v->job);
    vault_put_header(v->out, VAULT_ERROR, 0);
    v->sent = 0;
    v->pending = VAULT_HEADER;
    v->phase = REFUSING;
    v->deadline = now_ms() + VAULT_LINGER_MS;
}

/* Cac ham duoi day tra ve 1: da lam duoc viec, 0: chua lam duoc gi, -1: phai ngat khach nay */

static int digest(Visitor *v) {
    if (v->phase == DISCARDING) return vault_discard(&v->in) ? -1 : 1;
    switch (vault_job_feed(&v->job, &v->in)) {
        case VAULT_MORE:     return 1;
        case VAULT_RECEIVED: v->phase = TRANSFORMING; return 1;
        case VAULT_REFUSED:  refuse(v); return 1;
        default:             return -1;
    }
}

static int receive(Visitor *v) {
    int got = vault_fill(&v->in, v->sock);
    if (got <= 0) return got < 0 && (is_wouldblock() || is_interrupted()) ? 0 : -1;
    if (v->phase == RECEIVING) v->deadline = now_ms() + VAULT_IDLE_MS;
    return digest(v);
}

static int transform(Visitor *v) {
    int left = vault_job_transform(&v->job);
    v->deadline = now_ms() + VAULT_IDLE_MS;
    if (left == 0) v->phase = SENDING;
    else if (left < 0) refuse(v);
    return 1;
}

static int deliver(Visitor *v) {
    if (v->sent == v->pending) {
        v->sent = 0;
        v->pending = vault_job_result(&v->job, v->out);
        if (v->pending == 0) {
            refuse(v);
            return 1;
        }
    }
    int sent = (int)send(v->sock, (const char *)v->out + v->sent, v->pending - v->sent, 0);
    if (sent < 0) return is_wouldblock() || is_interrupted() ? 0 : -1;
    v->sent += (size_t)sent;
    if (v->phase == SENDING) v->deadline = now_ms() + VAULT_IDLE_MS;
    if (v->sent < v->pending || v->pending > VAULT_HEADER) return 1;

    /* Vua gui xong khung cuoi cung. Nhung gi khach gui trong luc cho da nam san trong bo dem: phai xet ngay, poll()
     * se khong bao lai. */
    if (v->phase == REFUSING) shutdown(v->sock, SHUT_WR);
    v->phase = v->phase == REFUSING ? DISCARDING : RECEIVING;
    return digest(v);
}

static int advance(Visitor *v) {
    switch (v->phase) {
        case RECEIVING:
        case DISCARDING:   return receive(v);
        case TRANSFORMING: return transform(v);
        default:           return deliver(v);
    }
}

/* Moi vong lap chi nhan mot khach: ai vua ket noi da bo di thi bi phat hien truoc khi den luot nguoi ke tiep, nen khong
 * chiem cho cua nguoi do */
static int admit(socket_t listener) {
    struct sockaddr_in peer;
    socklen_t length = sizeof(peer);
    socket_t sock = accept(listener, (struct sockaddr *)&peer, &length);
    if (!IS_VALIDSOCKET(sock)) return 0;
    Visitor *v = malloc(sizeof(*v));
    if (!v) {
        close_socket(sock);
        return 0;
    }
    set_nonblocking(sock);
    v->sock = sock;
    v->address = peer.sin_addr;
    v->phase = RECEIVING;
    v->deadline = now_ms() + VAULT_IDLE_MS;
    memset(&v->job, 0, sizeof(v->job));
    v->in.start = v->in.end = v->pending = v->sent = 0;

    int served = 0, mine = 0, mine_served = 0;
    for (int i = 0; i < g_count; ++i) {
        int same = g_visitors[i]->address.s_addr == v->address.s_addr;
        mine += same;
        if (g_visitors[i]->phase >= REFUSING) continue;
        served++;
        mine_served += same;
    }
    VaultStep step = vault_welcome(served, mine, mine_served);
    if (step == VAULT_GONE) {
        close_socket(sock);
        free(v);
        return 1;
    }
    if (step == VAULT_REFUSED) refuse(v);
    g_visitors[g_count++] = v;
    return 1;
}

static void drop(int index) {
    Visitor *v = g_visitors[index];
    vault_job_reset(&v->job);
    close_socket(v->sock);
    free(v);
    g_visitors[index] = g_visitors[--g_count];
}

static void watch(struct pollfd *slot, socket_t sock, short events) {
    slot->fd = sock;
    slot->events = events;
    slot->revents = 0;
}

/* Dien mang pollfd va tra ve thoi gian poll() duoc phep ngu */
static int prepare(struct pollfd *fds, socket_t listener) {
    static const short WANTED[] = { [RECEIVING] = POLLIN, [TRANSFORMING] = 0, [SENDING] = POLLOUT,
                                    [REFUSING] = POLLOUT, [DISCARDING] = POLLIN };
    long long nearest = -1;
    watch(&fds[0], listener, g_count < VAULT_SOCKETS ? POLLIN : 0);
    for (int i = 0; i < g_count; ++i) {
        const Visitor *v = g_visitors[i];
        long long wake = v->phase == TRANSFORMING ? 0 : v->deadline;
        if (nearest < 0 || wake < nearest) nearest = wake;
        watch(&fds[1 + i], v->sock, WANTED[v->phase]);
    }
    if (nearest < 0) return -1;
    long long left = nearest - now_ms();
    return left > 0 ? (int)left : 0;
}

int vault_poll(socket_t listener) {
    static struct pollfd fds[1 + VAULT_SOCKETS];
    set_nonblocking(listener);      /* Khach co the da bo di giua poll() va accept() */
    while (1) {
        int timeout = prepare(fds, listener);
        int ready = poll(fds, (nfds_t)(1 + g_count), timeout);
        if (ready < 0 && !is_interrupted()) {
            perror("VAULT: poll");
            return 1;
        }
        int progress = 0;
        /* Tu cuoi ve dau: drop() dua khach cuoi, da xet roi, vao cho trong */
        for (int i = g_count - 1; i >= 0; --i) {
            Visitor *v = g_visitors[i];
            int done = fds[1 + i].revents || v->phase == TRANSFORMING ? advance(v) : 0;
            if (done < 0 || now_ms() >= v->deadline) drop(i);
            progress |= done;
        }
        if (fds[0].revents) progress |= admit(listener);

        /*
         * poll() bao co viec nhung khong ai lam duoc gi: het descriptor nen accept() that bai, hoac (WSAPoll) khach da
         * dong chieu gui cua ho nen POLLHUP bat lien tuc trong khi bo dem gui dang day. Ngu mot chut thay vi quay vong.
         */
        if (ready > 0 && !progress) sleep_ms(10);
    }
}
