/* Phia client cua BEACON (UDP): phan giai ten mien (HW8.2) va tim server game trong mang LAN */

#include "beacon.h"
#include "console.h"
#include "link.h"
#include "parse.h"
#include "services.h"

#include <stdio.h>
#include <string.h>

#ifndef _WIN32
    #include <ifaddrs.h>
#endif

enum { MAX_NETWORKS = 32, MAX_SERVERS = 32, DISCOVER_ROUNDS = 2, ROUND_MS = 500 };

/*
 * UDP khong bao mat goi: hoi lai voi thoi gian cho tang dan. Tong thoi gian phai dai hon mot lan tra cuu cham
 * (Windows can gan 5 giay de ket luan mot dia chi IP khong co ten).
 */
static const int WAIT_MS[] = { 1000, 2000, 3000, 4000 };
#define TRIES ((int)(sizeof(WAIT_MS) / sizeof(WAIT_MS[0])))

/* Cho toi khi `sock` doc duoc, van phuc vu ket noi game trong luc cho. Tra ve 0 khi qua `deadline`. */
static int wait_datagram(socket_t sock, long long deadline) {
    long long left;
    while ((left = deadline - now_ms()) > 0) {
        int events = console_wait(sock, (int)left);
        if (events & CONSOLE_DATA) return 1;
        if (!(events & CONSOLE_LINE)) continue;
        /* Dong ke tiep da duoc go truoc nen console_wait() khong ngu nua: ngu o day, tung quang ngan */
        struct pollfd p;
        p.fd = sock;
        p.events = POLLIN;
        p.revents = 0;
        if (poll(&p, 1, left < 100 ? (int)left : 100) > 0) return 1;
    }
    return 0;
}

/* === PHAN GIAI TEN MIEN === */

/* 1: co cau tra loi; 0: khong ai tra loi; -1: he dieu hanh bao khong co dich vu o dia chi nay */
static int ask(socket_t sock, const char *question, char *answer, size_t size) {
    static unsigned number;
    char request[BEACON_QUESTION_MAX + 16];
    int length = snprintf(request, sizeof(request), "#%u %s", ++number, question);
    size_t tag = strcspn(request, " ") + 1;

    for (int turn = 0; turn < TRIES; ++turn) {
        if (turn > 0) printf("(Chua co tra loi, hoi lai lan %d)\n", turn);
        send(sock, request, (size_t)length, 0);
        long long deadline = now_ms() + WAIT_MS[turn];
        while (wait_datagram(sock, deadline)) {
            int got = (int)recv(sock, answer, size - 1, 0);
            if (got < 0 && (is_wouldblock() || is_interrupted())) continue;
            if (got < 0) return -1;
            answer[got] = '\0';
            /* So khac: cau tra loi den muon cua mot cau hoi truoc */
            if (strncmp(answer, request, tag) != 0) continue;
            memmove(answer, answer + tag, (size_t)got - tag + 1);
            return 1;
        }
    }
    return 0;
}

/* Du lieu tu mang khong duoc phep dieu khien terminal */
static void print_answer(char *answer) {
    for (char *c = answer; *c; ++c)
        if ((*c < ' ' || *c > '~') && *c != '\n') *c = '?';
    printf("%s\n", answer);
}

/* connect() tren UDP: kernel chi giao datagram cua dung dich vu nay, va bao loi neu cong do dang dong */
static socket_t open_socket(const ServiceContext *ctx) {
    struct sockaddr_in service;
    memset(&service, 0, sizeof(service));
    service.sin_family = AF_INET;
    service.sin_port = htons((unsigned short)ctx->port);
    socket_t sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (!IS_VALIDSOCKET(sock)) return INVALID_SOCK;
    if (resolve_host(ctx->host, &service.sin_addr) && set_nonblocking(sock) == 0 &&
        connect(sock, (struct sockaddr *)&service, sizeof(service)) == 0) return sock;
    close_socket(sock);
    return INVALID_SOCK;
}

void beacon_menu(const ServiceContext *ctx) {
    char line[2 * BEACON_QUESTION_MAX], answer[BEACON_ANSWER_MAX + 1];
    socket_t sock = open_socket(ctx);
    if (!IS_VALIDSOCKET(sock)) {
        print_error("Khong mo duoc socket UDP toi %s:%d.", ctx->host, ctx->port);
        return;
    }
    printf("\n%s=== BEACON: TEN MIEN <-> DIA CHI IP ===%s\n", C_BOLD, C_RESET);
    while (console_read("Ten mien hoac dia chi IP (de trong: thoat): ", line, sizeof(line))) {
        size_t length = strlen(line);
        while (length > 0 && strchr(" \t", line[length - 1])) line[--length] = '\0';
        const char *question = line + strspn(line, " \t");
        if (!*question) break;
        if (!beacon_is_name(question)) {
            print_error("Chi gom chu cai, chu so, '-', '_', '.' va dai toi da %d ky tu.", BEACON_QUESTION_MAX);
            continue;
        }
        int result = ask(sock, question, answer, sizeof(answer));
        if (result > 0) print_answer(answer);
        else if (result < 0) print_error("Khong co dich vu BEACON o %s:%d.", ctx->host, ctx->port);
        else print_error("BEACON o %s:%d khong tra loi sau %d lan hoi.", ctx->host, ctx->port, TRIES);
    }
    close_socket(sock);
}

/* === TIM SERVER GAME === */

typedef struct {
    struct in_addr own;         /* Dia chi cua may nay trong mang do */
    struct in_addr broadcast;
} Network;

typedef struct {
    struct in_addr ip;
    int port;
    long players, matches;      /* -1: BEACON chua hoi duoc server game */
} Server;

/* Moi mang ma may nay noi vao. 255.255.255.255 thuong chi di ra mot card mang, nen can dia chi quang ba tung mang */
static int list_networks(socket_t sock, Network *list) {
    int count = 0;
#ifdef _WIN32
    INTERFACE_INFO info[MAX_NETWORKS];
    DWORD size = 0;
    if (WSAIoctl(sock, SIO_GET_INTERFACE_LIST, NULL, 0, info, sizeof(info), &size, NULL, NULL) != 0) return 0;
    for (; count < (int)(size / sizeof(info[0])); ++count) {
        /* Windows dien iiBroadcastAddress = 255.255.255.255 cho moi card mang: phai tu tinh tu mat na */
        list[count].own = info[count].iiAddress.AddressIn.sin_addr;
        list[count].broadcast.s_addr = list[count].own.s_addr | ~info[count].iiNetmask.AddressIn.sin_addr.s_addr;
    }
#else
    struct ifaddrs *all;
    (void)sock;
    if (getifaddrs(&all) != 0) return 0;
    for (const struct ifaddrs *i = all; i && count < MAX_NETWORKS; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !i->ifa_netmask) continue;
        list[count].own = ((const struct sockaddr_in *)i->ifa_addr)->sin_addr;
        list[count].broadcast.s_addr = list[count].own.s_addr |
                                       ~((const struct sockaddr_in *)i->ifa_netmask)->sin_addr.s_addr;
        ++count;
    }
    freeifaddrs(all);
#endif
    return count;
}

/* Khong gui duoc (vi du may khong co duong ra mang) khong phai la loi: con cac dia chi khac */
static void send_discover(socket_t sock, unsigned ip, int port) {
    struct sockaddr_in to;
    memset(&to, 0, sizeof(to));
    to.sin_family = AF_INET;
    to.sin_addr.s_addr = ip;
    to.sin_port = htons((unsigned short)port);
    sendto(sock, BEACON_DISCOVER, strlen(BEACON_DISCOVER), 0, (struct sockaddr *)&to, sizeof(to));
}

static int parse_count(const char *text, long *out) {
    *out = -1;
    return strcmp(text, "-") == 0 || parse_number(text, 0, 99999, out);
}

/* Mot server co the tra loi nhieu lan: giu so lieu moi nhat. Tra ve so server da biet. */
static int note_server(Server *list, int count, struct in_addr ip, const char *reply) {
    char port[8], players[8], matches[8], extra;
    long number;
    Server s;
    if (sscanf(reply, BEACON_CARD " %7s %7s %7s %c", port, players, matches, &extra) != 3 ||
        !parse_number(port, 1, 65535, &number) || !parse_count(players, &s.players) ||
        !parse_count(matches, &s.matches)) return count;
    s.ip = ip;
    s.port = (int)number;
    int i = 0;
    while (i < count && (list[i].ip.s_addr != ip.s_addr || list[i].port != s.port)) ++i;
    if (i == MAX_SERVERS) return count;
    list[i] = s;
    return i < count ? count : count + 1;
}

static int collect_servers(socket_t sock, int beacon_port, Server *list) {
    Network net[MAX_NETWORKS];
    int count = 0, networks = list_networks(sock, net);
    for (int round = 0; round < DISCOVER_ROUNDS; ++round) {
        send_discover(sock, htonl(INADDR_LOOPBACK), beacon_port);
        send_discover(sock, htonl(INADDR_BROADCAST), beacon_port);
        for (int i = 0; i < networks; ++i) send_discover(sock, net[i].broadcast.s_addr, beacon_port);

        long long deadline = now_ms() + ROUND_MS;
        while (wait_datagram(sock, deadline)) {
            char reply[BEACON_ANSWER_MAX + 1];
            struct sockaddr_in from;
            socklen_t size = sizeof(from);
            int got = (int)recvfrom(sock, reply, sizeof(reply) - 1, 0, (struct sockaddr *)&from, &size);
            if (got <= 0) continue;     /* Windows bao WSAECONNRESET khi may nay khong chay BEACON */
            reply[got] = '\0';
            /* Server tren chinh may nay tra loi tu moi dia chi cua may: van chi la mot server */
            for (int i = 0; i < networks; ++i)
                if (from.sin_addr.s_addr == net[i].own.s_addr) from.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            count = note_server(list, count, from.sin_addr, reply);
        }
    }
    return count;
}

static void print_server(int number, const Server *s) {
    char address[32];
    snprintf(address, sizeof(address), "%s:%d", inet_ntoa(s->ip), s->port);
    if (s->players < 0 || s->matches < 0) printf("  %2d. %-22s chua co so lieu tu server game\n", number, address);
    else printf("  %2d. %-22s %ld phi cong, %ld tran dang dau\n", number, address, s->players, s->matches);
}

int beacon_find(int beacon_port, char *host, size_t host_size, int *game_port) {
    Server list[MAX_SERVERS];
    int on = 1;
    socket_t sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (!IS_VALIDSOCKET(sock)) {
        print_error("Khong mo duoc socket UDP.");
        return 0;
    }
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, (const char *)&on, sizeof(on));
    set_nonblocking(sock);
    printf("[*] Dang tim server trong mang LAN (BEACON, cong UDP %d)...\n", beacon_port);
    int count = collect_servers(sock, beacon_port, list);
    close_socket(sock);

    if (count == 0) {
        print_error("Khong tim thay server nao.");
        return 0;
    }
    for (int i = 0; i < count; ++i) print_server(i + 1, &list[i]);
    long choice = 1;
    while (count > 1) {
        char line[16];
        if (!console_read("Chon server (de trong: huy): ", line, sizeof(line)) || !line[0]) return 0;
        if (parse_number(line, 1, count, &choice)) break;
        print_error("Nhap mot so tu 1 den %d.", count);
    }
    snprintf(host, host_size, "%s", inet_ntoa(list[choice - 1].ip));
    *game_port = list[choice - 1].port;
    return 1;
}
