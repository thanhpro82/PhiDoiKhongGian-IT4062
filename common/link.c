#include "link.h"

#include <stdint.h>

#ifndef _WIN32
    #include <netdb.h>
#endif

#define RING_SIZE ((unsigned)sizeof(((Link *)0)->data))

void detect_dead_peer(socket_t sock) {
    int on = 1;
    setsockopt(sock, SOL_SOCKET, SO_KEEPALIVE, (const char *)&on, sizeof(on));
#ifdef _WIN32
    struct tcp_keepalive ka;
    DWORD returned = 0;
    ka.onoff = 1;
    ka.keepalivetime = 5000;        /* 5s khong co du lieu -> bat dau tham do */
    ka.keepaliveinterval = 1000;    /* Windows luon tham do 10 lan */
    WSAIoctl(sock, SIO_KEEPALIVE_VALS, &ka, sizeof(ka), NULL, 0, &returned, NULL, NULL);
    #ifndef TCP_MAXRT
        #define TCP_MAXRT 5         /* Thieu trong header cua mot so ban MinGW */
    #endif
    DWORD seconds = SEND_STALL_MS / 1000;
    setsockopt(sock, IPPROTO_TCP, TCP_MAXRT, (const char *)&seconds, sizeof(seconds));
#else
    #if defined(TCP_KEEPIDLE) && defined(TCP_KEEPINTVL) && defined(TCP_KEEPCNT)
    int idle = 5, intvl = 2, cnt = 3;
    setsockopt(sock, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
    setsockopt(sock, IPPROTO_TCP, TCP_KEEPINTVL, &intvl, sizeof(intvl));
    setsockopt(sock, IPPROTO_TCP, TCP_KEEPCNT, &cnt, sizeof(cnt));
    #endif
    #ifdef TCP_USER_TIMEOUT
    unsigned int unacked = SEND_STALL_MS;
    setsockopt(sock, IPPROTO_TCP, TCP_USER_TIMEOUT, &unacked, sizeof(unacked));
    #endif
#endif
}

int resolve_host(const char *host, struct in_addr *ip) {
    struct addrinfo hints, *list = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, NULL, &hints, &list) != 0 || !list) return 0;
    struct sockaddr_in found;
    memcpy(&found, list->ai_addr, sizeof(found));
    freeaddrinfo(list);
    *ip = found.sin_addr;
    return 1;
}

static int time_left(long long deadline) {
    long long left = deadline - now_ms();
    return left > 0 ? (int)left : 0;
}

/* Cho socket san sang cho `events`. Tra ve 0 khi het thoi gian. */
static int wait_for(socket_t sock, short events, long long deadline) {
    while (1) {
        struct pollfd p;
        p.fd = sock;
        p.events = events;
        p.revents = 0;
        int ready = poll(&p, 1, time_left(deadline));
        if (ready > 0) return 1;
        if (ready < 0 && !is_interrupted()) return 1;   /* De loi hien ra o lan doc / ghi ngay sau do */
        if (ready == 0 && now_ms() >= deadline) return 0;
    }
}

void link_close(Link *link) {
    if (IS_VALIDSOCKET(link->sock)) close_socket(link->sock);
    link->sock = INVALID_SOCK;
    link->length = 0;
}

void link_adopt(Link *link, socket_t sock) {
    int nodelay = 1;
    link->sock = sock;
    link->head = link->length = 0;
    setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, (const char *)&nodelay, sizeof(nodelay));
    detect_dead_peer(sock);
    set_nonblocking(sock);
}

int link_start(Link *link, struct in_addr ip, int port) {
    socket_t sock = socket(AF_INET, SOCK_STREAM, 0);
    link->sock = INVALID_SOCK;
    if (!IS_VALIDSOCKET(sock)) return 0;
    link_adopt(link, sock);

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr = ip;
    addr.sin_port = htons((uint16_t)port);
    if (connect(link->sock, (struct sockaddr *)&addr, sizeof(addr)) == 0) return 1;
#ifdef _WIN32
    if (is_wouldblock()) return 1;
#else
    if (errno == EINPROGRESS) return 1;
#endif
    link_close(link);
    return 0;
}

int link_connected(const Link *link, int timeout_ms) {
    if (!IS_VALIDSOCKET(link->sock)) return -1;
#ifdef _WIN32
    /* WSAPoll khong bao loi "tu choi ket noi" tren Windows cu, con select() bao qua tap thu ba */
    fd_set writable, failed;
    FD_ZERO(&writable);
    FD_ZERO(&failed);
    FD_SET(link->sock, &writable);
    FD_SET(link->sock, &failed);
    struct timeval wait = { timeout_ms / 1000, timeout_ms % 1000 * 1000 };
    if (select(0, NULL, &writable, &failed, &wait) <= 0) return 0;
    if (FD_ISSET(link->sock, &failed)) return -1;
#else
    if (!wait_for(link->sock, POLLOUT, now_ms() + timeout_ms)) return 0;
#endif
    int error = 0;
    socklen_t size = sizeof(error);
    if (getsockopt(link->sock, SOL_SOCKET, SO_ERROR, (char *)&error, &size) != 0 || error) return -1;
    return 1;
}

int link_open(Link *link, struct in_addr ip, int port, int timeout_ms) {
    if (!link_start(link, ip, port)) return 0;
    if (link_connected(link, timeout_ms) == 1) return 1;
    link_close(link);
    return 0;
}

int link_send(Link *link, const char *line, int timeout_ms) {
    if (!IS_VALIDSOCKET(link->sock)) return 0;
    long long deadline = now_ms() + timeout_ms;
    struct iovec part[2];
    part[0].iov_base = (void *)line;
    part[0].iov_len = strlen(line);
    part[1].iov_base = "\n";
    part[1].iov_len = 1;
    while (part[1].iov_len > 0) {
        int sent = sock_writev(link->sock, part, 2);
        if (sent < 0) {
            if (is_interrupted()) continue;
            if (!is_wouldblock() || !wait_for(link->sock, POLLOUT, deadline)) return 0;
            continue;
        }
        for (int i = 0; i < 2; ++i) {
            size_t done = (size_t)sent < part[i].iov_len ? (size_t)sent : part[i].iov_len;
            part[i].iov_base = (char *)part[i].iov_base + done;
            part[i].iov_len -= done;
            sent -= (int)done;
        }
    }
    return 1;
}

static int take_line(Link *link, char *line, size_t size) {
    for (unsigned i = 0; i < link->length; ++i) {
        if (link->data[(link->head + i) % RING_SIZE] != '\n') continue;
        size_t used = 0;
        for (unsigned j = 0; j < i; ++j) {
            char c = link->data[(link->head + j) % RING_SIZE];
            if (c != '\r' && used + 1 < size) line[used++] = c;
        }
        line[used] = '\0';
        link->head = (link->head + i + 1) % RING_SIZE;
        link->length -= i + 1;
        return 1;
    }
    return 0;
}

int link_recv(Link *link, char *line, size_t size, int timeout_ms) {
    long long deadline = now_ms() + timeout_ms;
    while (IS_VALIDSOCKET(link->sock)) {
        if (take_line(link, line, size)) return 1;
        unsigned space = RING_SIZE - link->length;
        if (space == 0) break;          /* Dai hon moi dong hop le: khong phai giao thuc nay */

        /* Phan trong cua vong dem gom 1 hoac 2 doan lien tuc */
        unsigned start = (link->head + link->length) % RING_SIZE;
        unsigned first = RING_SIZE - start < space ? RING_SIZE - start : space;
        struct iovec part[2];
        part[0].iov_base = link->data + start;
        part[0].iov_len = first;
        part[1].iov_base = link->data;
        part[1].iov_len = space - first;
        int got = sock_readv(link->sock, part, first < space ? 2 : 1);
        if (got > 0) link->length += (unsigned)got;
        else if (got == 0) break;
        else if (is_interrupted()) continue;
        else if (!is_wouldblock()) break;
        else if (!wait_for(link->sock, POLLIN, deadline)) return 0;
    }
    return -1;
}

int link_ask(Link *link, const char *command, char *reply, size_t size, int timeout_ms) {
    long long deadline = now_ms() + timeout_ms;
    if (!link_send(link, command, timeout_ms)) return 0;
    do {
        if (link_recv(link, reply, size, time_left(deadline)) != 1) return 0;
    } while (strncmp(reply, "210 ", 4) == 0);
    return 1;
}

int ask_game(int game_port, const char *command, char *reply, size_t size, int timeout_ms) {
    Link link;
    struct in_addr loopback;
    long long deadline = now_ms() + timeout_ms;
    loopback.s_addr = htonl(INADDR_LOOPBACK);
    if (!link_open(&link, loopback, game_port, timeout_ms)) return 0;
    /* Hoi xong thi huy ket noi (RST): khong con gi de gui, con dong binh thuong thi moi cau hoi giu mot cong tam thoi o
     * TIME_WAIT. Mot khach gui lenh lien tuc co the lam can 16384 cong do cua may Windows chi trong vai phut. */
    struct linger discard = { 1, 0 };
    setsockopt(link.sock, SOL_SOCKET, SO_LINGER, (const char *)&discard, sizeof(discard));
    int ok = link_recv(&link, reply, size, time_left(deadline)) == 1 && strncmp(reply, "220 ", 4) == 0 &&
             link_ask(&link, command, reply, size, time_left(deadline));
    link_close(&link);
    return ok;
}
