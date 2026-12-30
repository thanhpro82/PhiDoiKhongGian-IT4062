/*
 * VAULT, mo hinh DA LUONG (HW6 Bai 1): luong chinh chi accept(), moi khach mot luong rieng.
 *
 * Moi luong lam viec tuan tu voi socket blocking: nhan het tep, ma hoa, gui ket qua, roi cho tep ke tiep. Trang thai
 * cua khach chinh la vi tri dang chay trong ma nguon; khach cham chi lam luong cua no phai cho.
 */
#include "vault_job.h"
#include "protocol.h"
#include "threads.h"

#include <stdint.h>

static Semaphore g_free;        /* So luong con duoc phep tao */
static Mutex g_lock;            /* Bao ve bang khach duoi day */
static struct {
    enum { NOBODY, REFUSED, SERVED } state;
    struct in_addr address;
} g_guests[VAULT_SOCKETS];

/* Tu day moi lan recv() / send() cho toi da `ms`; het han thi tra ve loi, giong nhu mat ket noi */
static void limit_wait(socket_t sock, int ms) {
#ifdef _WIN32
    DWORD limit = (DWORD)ms;
#else
    struct timeval limit = { ms / 1000, ms % 1000 * 1000 };
#endif
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (const char *)&limit, sizeof(limit));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, (const char *)&limit, sizeof(limit));
}

static int receive_more(socket_t sock, VaultInput *in) {
    int got;
    do got = vault_fill(in, sock); while (got < 0 && is_interrupted());
    return got > 0;
}

/* Gui het mot khung trong VAULT_IDLE_MS. Khong dem lai gio sau moi lan gui duoc mot phan: send() het gio van tra ve so
 * byte da vao bo dem, nen khach khong doc gi se giu cho lau gap nhieu lan. */
static int send_all(socket_t sock, const unsigned char *data, size_t size) {
    long long deadline = now_ms() + VAULT_IDLE_MS;
    while (size > 0) {
        int sent = (int)send(sock, (const char *)data, size, 0);
        if (sent < 0 && is_interrupted()) continue;
        if (sent <= 0) return 0;
        data += sent;
        size -= (size_t)sent;
        if (size > 0 && now_ms() >= deadline) return 0;
    }
    return 1;
}

/* Tra ve VAULT_MORE khi da gui xong ket qua: khach co the gui tep ke tiep */
static VaultStep serve_file(socket_t sock, VaultInput *in, VaultJob *job) {
    VaultStep step;
    while ((step = vault_job_feed(job, in)) == VAULT_MORE)
        if (!receive_more(sock, in)) return VAULT_GONE;
    if (step != VAULT_RECEIVED) return step;

    int left;
    while ((left = vault_job_transform(job)) > 0) {}
    if (left < 0) return VAULT_REFUSED;

    unsigned char frame[VAULT_HEADER + VAULT_CHUNK];
    size_t size;
    do {
        size = vault_job_result(job, frame);
        if (size == 0) return VAULT_REFUSED;
        if (!send_all(sock, frame, size)) return VAULT_GONE;
    } while (size > VAULT_HEADER);
    return VAULT_MORE;
}

static void refuse(socket_t sock, VaultInput *in) {
    long long deadline = now_ms() + VAULT_LINGER_MS;
    unsigned char frame[VAULT_HEADER];
    vault_put_header(frame, VAULT_ERROR, 0);
    if (!send_all(sock, frame, sizeof(frame))) return;
    shutdown(sock, SHUT_WR);
    while (!vault_discard(in)) {
        long long left = deadline - now_ms();
        if (left <= 0) return;
        limit_wait(sock, (int)left);
        if (!receive_more(sock, in)) return;
    }
}

/* Ghi khach vao mot dong trong cua bang (g_free bao dam luon con dong trong); `*place` la so dong do */
static VaultStep enter(struct in_addr from, int *place) {
    int served = 0, mine = 0, mine_served = 0;
    mutex_lock(&g_lock);
    for (int i = 0; i < VAULT_SOCKETS; ++i) {
        if (g_guests[i].state == NOBODY) {
            *place = i;
            continue;
        }
        int same = g_guests[i].address.s_addr == from.s_addr, busy = g_guests[i].state == SERVED;
        mine += same;
        served += busy;
        mine_served += same && busy;
    }
    VaultStep step = vault_welcome(served, mine, mine_served);
    g_guests[*place].address = from;
    g_guests[*place].state = step == VAULT_MORE ? SERVED : step == VAULT_REFUSED ? REFUSED : NOBODY;
    mutex_unlock(&g_lock);
    return step;
}

static void set_state(int place, int state) {
    mutex_lock(&g_lock);
    g_guests[place].state = state;
    mutex_unlock(&g_lock);
}

static void visit(void *arg) {
    socket_t sock = (socket_t)(uintptr_t)arg;
    struct sockaddr_in peer;
    socklen_t length = sizeof(peer);
    VaultInput in;
    in.start = in.end = 0;
    int place = 0;
    VaultStep step = getpeername(sock, (struct sockaddr *)&peer, &length) == 0 ? enter(peer.sin_addr, &place) : VAULT_GONE;
    if (step != VAULT_GONE) {
        if (step == VAULT_MORE) {
            VaultJob job;
            memset(&job, 0, sizeof(job));
            limit_wait(sock, VAULT_IDLE_MS);
            do step = serve_file(sock, &in, &job); while (step == VAULT_MORE);
            vault_job_reset(&job);
            set_state(place, REFUSED);
        }
        if (step == VAULT_REFUSED) refuse(sock, &in);
        set_state(place, NOBODY);
    }
    close_socket(sock);
    semaphore_post(&g_free);
}

int vault_threads(socket_t listener) {
    if (!mutex_init(&g_lock) || !semaphore_init(&g_free, VAULT_SOCKETS)) return 1;
    while (1) {
        semaphore_wait(&g_free);
        socket_t sock = accept(listener, NULL, NULL);
        if (IS_VALIDSOCKET(sock) && thread_start(visit, (void *)(uintptr_t)sock)) continue;

        /* Het descriptor hoac khong tao duoc luong: nghi mot chut thay vi quay vong vo ich */
        if (IS_VALIDSOCKET(sock)) close_socket(sock);
        semaphore_post(&g_free);
        sleep_ms(10);
    }
}
