/*
 * DICH VU OBSERVER: xem truc tiep moi tran dau (HW7 bai 2: select(); HW5 bai 1: dang nhap / dang xuat)
 *
 * Mot luong, mot vong select() phuc vu tat ca, nen khong ham nao o day duoc phep cho:
 *   - mot ket noi toi server game (lenh WATCH 1) nhan dien bien cua moi tran, giu cho bang tran dau luon dung;
 *   - moi khach co vong dem vao / ra rieng (server/net.h). Mot dong dien bien duoc chep vao vong dem cua tung nguoi
 *     xem; khach khong chiu doc chi lam day vong dem cua chinh minh roi bi ngat;
 *   - moi lan dang nhap la mot ket noi rieng toi server game, vi so khop mat khau mat vai tram ms.
 *
 * Lenh: LOGIN, LOGOUT, WHO, MATCHES, WATCH <id|ALL>, UNWATCH, QUIT. Xem docs/services/OBSERVER.md.
 */

#ifdef _WIN32
    #define FD_SETSIZE 256      /* fd_set cua Winsock mac dinh chi chua 64 socket; phai dat truoc moi #include */
#endif

#include "services.h"
#include "link.h"
#include "live_match.h"
#include "net.h"
#include "parse.h"

#include <stdio.h>
#include <string.h>

enum {
    MAX_VIEWERS = 100,
    MAX_CHECKS = 32,            /* Dang nhap cung luc: server game chi co MAX_CLIENTS cho, phai chua cho nguoi choi */
    MAX_PER_ADDRESS = 32,       /* Mot may khong duoc giu het cho, cung khong duoc bat ca phong cho minh dang nhap */
    RETRY_MS = 1000,            /* Nhip noi lai server game */
    GREETING_LIMIT_MS = 5000,   /* Noi ma khong duoc phuc vu trong thoi gian nay: bo, noi lai tu dau */
    LOGIN_LIMIT_MS = 30000,     /* Mat khau co the phai xep hang sau nhieu nguoi khac */
    WATCH_ALL = -1
};

/* Socket lang nghe, ket noi WATCH, cac khach va cac ket noi dang nhap */
_Static_assert(2 + MAX_VIEWERS + MAX_CHECKS <= FD_SETSIZE, "fd_set khong du cho");

typedef struct {
    ClientSession net;          /* sock = INVALID_SOCK: cho trong. busy = 1: dang cho ket qua dang nhap. */
    char user[NAME_LEN];        /* "": chua dang nhap */
    long match;                 /* So hieu tran dang xem, WATCH_ALL, hoac 0 */
    Link login;                 /* Ket noi hoi mat khau; net.busy ma chua mo: dang xep hang */
    char request[2 * 64 + 8];   /* Lenh AUTH se gui ngay sau loi chao cua server game */
    long long login_until;
} Viewer;

static Viewer g_viewers[MAX_VIEWERS];
static unsigned long g_next_id = 1;

static int g_game_port;
static Link g_game;             /* Ket noi WATCH */
static int g_online;            /* 1 khi server game da chap nhan WATCH */
static long long g_game_timer;  /* Chua online: luc noi lai (socket dong) hoac luc bo cuoc (socket mo) */

static LiveMatch g_matches[LIVE_SLOTS];
static int g_snapshot;          /* So dong STATE con thieu cua toan canh ma server game dang gui */

/* === KET NOI TOI SERVER GAME === */

/*
 * fd_set cua Linux la mang bit co dinh: FD_SET() voi so hieu >= FD_SETSIZE ghi ra ngoai mang. Windows luu danh sach
 * socket nen gia tri khong quan trong, chi so luong bi gioi han.
 */
static int fits_fd_set(socket_t sock) {
#ifdef _WIN32
    return IS_VALIDSOCKET(sock);
#else
    return sock >= 0 && sock < FD_SETSIZE;
#endif
}

/*
 * SO_LINGER 0: dong bang RST, khong qua TIME_WAIT. Moi lan dang nhap la mot ket noi, nen neu khong mot khach gui LOGIN
 * don dap se chiem het cong tam cua may (Windows: 16384 cong, moi cong bi giu 2 phut).
 */
static int dial_game(Link *link) {
    struct in_addr loopback;
    struct linger reset = { 1, 0 };
    loopback.s_addr = htonl(INADDR_LOOPBACK);
    if (!link_start(link, loopback, g_game_port)) return 0;
    setsockopt(link->sock, SOL_SOCKET, SO_LINGER, (const char *)&reset, sizeof(reset));
    if (fits_fd_set(link->sock)) return 1;
    link_close(link);
    return 0;
}

/* `watched` la Viewer.match hoac tham so cua lenh WATCH */
static int covers(long watched, unsigned long id) {
    return watched == WATCH_ALL || watched == (long)id;
}

/* Gui mot dong toi moi nguoi dang xem tran `id` (0: moi nguoi dang xem, bat ke tran nao) */
static void broadcast(unsigned long id, const char *line) {
    for (int i = 0; i < MAX_VIEWERS; ++i) {
        Viewer *v = &g_viewers[i];
        if (v->match && (!id || covers(v->match, id))) send_to_client(&v->net, line);
    }
}

/* Dong cuoi cung ve mot tran: ai chi xem tran nay thi khong con xem gi, vi so hieu co the duoc cap lai */
static void end_match(LiveMatch *m, const char *last_line) {
    broadcast(m->id, last_line);
    for (int i = 0; i < MAX_VIEWERS; ++i)
        if (g_viewers[i].match == (long)m->id) g_viewers[i].match = 0;
    m->id = 0;
}

static void lose_match(LiveMatch *m) {
    char line[48];
    snprintf(line, sizeof(line), "210 FEED %lu GONE\n", m->id);
    end_match(m, line);
}

/* Toan canh da du: tran nao khong duoc nhac toi thi da ket thuc trong luc mat lien lac */
static void drop_stale_matches(void) {
    for (int i = 0; i < LIVE_SLOTS; ++i)
        if (g_matches[i].id && g_matches[i].stale) lose_match(&g_matches[i]);
}

static void on_snapshot(int count) {
    g_online = 1;
    broadcast(0, "210 GAME ONLINE\n");
    for (int i = 0; i < LIVE_SLOTS; ++i) g_matches[i].stale = 1;
    g_snapshot = count;
    if (count == 0) drop_stale_matches();
}

/* Server game khoi dong lai se cap lai so hieu cua tran chua dau xong, nen cung so hieu chua chac la cung mot tran */
static int same_squads(const LiveMatch *a, const LiveMatch *b) {
    int same = a->size == b->size && memcmp(a->team, b->team, sizeof(a->team)) == 0;
    for (int i = 0; same && i < 2 * a->size; ++i) same = strcmp(a->ships[i].pilot, b->ships[i].pilot) == 0;
    return same;
}

static void on_state(unsigned long id, const char *fields, const char *line) {
    LiveMatch fresh, *m = live_find(g_matches, id);
    if (live_parse_state(fields, &fresh)) {
        if (m && !same_squads(m, &fresh)) {
            lose_match(m);
            m = NULL;
        }
        if (!m) m = live_find(g_matches, 0);
        if (m) {
            *m = fresh;
            broadcast(id, line);
        }
    }
    if (g_snapshot > 0 && --g_snapshot == 0) drop_stale_matches();
}

static void on_feed(unsigned long id, const char *kind, const char *fields, const char *line) {
    if (strcmp(kind, "STATE") == 0) {
        on_state(id, fields, line);
        return;
    }
    LiveMatch *m = live_find(g_matches, id);
    if (!m) return;     /* TURN 1 cua tran moi den truoc STATE; toan canh do da gom ca no */
    if (strcmp(kind, "RESULT") == 0) {
        end_match(m, line);
        return;
    }
    LiveEvent event;
    if (strcmp(kind, "TURN") == 0) live_apply_turn(m, fields);
    else live_apply_log(m, fields, &event);
    broadcast(id, line);
}

static void on_game_line(const char *line) {
    unsigned long id;
    char kind[8];
    int count, at = 0;
    if (strncmp(line, "220 ", 4) == 0) link_send(&g_game, "WATCH 1", 0);
    else if (sscanf(line, "200 WATCH 1 %d", &count) == 1) on_snapshot(count);
    else if (sscanf(line, "210 FEED %lu %7s%n", &id, kind, &at) == 2 && id) on_feed(id, kind, line + at, line);
}

/* Giu ket noi WATCH: doc het cac dong da den, noi lai moi giay khi mat. Bang tran dau van con khi mat lien lac. */
static void serve_game(int ready, long long now) {
    int got = 0;
    if (!IS_VALIDSOCKET(g_game.sock)) {
        if (now < g_game_timer) return;
        g_game_timer = now + (dial_game(&g_game) ? GREETING_LIMIT_MS : RETRY_MS);
        return;
    }
    if (ready) {
        char line[MAX_RESPONSE_LEN + 1];
        while ((got = link_recv(&g_game, line, MAX_RESPONSE_LEN, 0)) == 1) {
            strcat(line, "\n");
            on_game_line(line);
        }
    }
    if (got == 0 && (g_online || now < g_game_timer)) return;
    link_close(&g_game);
    g_game_timer = now + RETRY_MS;
    if (g_online) broadcast(0, "210 GAME OFFLINE\n");
    g_online = 0;
}

/* === KHACH === */

static void drop_viewer(Viewer *v) {
    close_socket(v->net.sock);
    link_close(&v->login);      /* Server game thoi tinh mat khau cho nguoi khong con o day */
    v->net.sock = INVALID_SOCK;
    v->net.busy = 0;
    v->user[0] = '\0';
    v->match = 0;
}

/*
 * Tim cho cho khach moi tu may `ip`. Het cho trong bang, hoac het phan cua rieng may nay, thi khach chua dang nhap ket
 * noi lau nhat (cua ca bang, hoac cua may nay) phai nhuong: mo that nhieu ket noi roi im lang khong chan duoc ai.
 */
static Viewer *take_slot(const char *ip) {
    Viewer *empty = NULL, *oldest = NULL, *oldest_here = NULL;
    int here = 0;
    for (int i = 0; i < MAX_VIEWERS; ++i) {
        Viewer *v = &g_viewers[i];
        if (!IS_VALIDSOCKET(v->net.sock)) {
            if (!empty) empty = v;
            continue;
        }
        int same = strcmp(v->net.ip, ip) == 0;
        here += same;
        if (v->user[0] || (v->net.busy && !v->net.eof)) continue;       /* Dang xem, hoac dang cho ket qua dang nhap */
        if (!oldest || v->net.id < oldest->net.id) oldest = v;
        if (same && (!oldest_here || v->net.id < oldest_here->net.id)) oldest_here = v;
    }
    Viewer *v = here >= MAX_PER_ADDRESS ? oldest_here : empty ? empty : oldest;
    if (v && v != empty) drop_viewer(v);
    return v;
}

/* Moi vong chi nhan mot khach; select() se bao lai neu con nguoi cho */
static void accept_viewer(socket_t listener) {
    struct sockaddr_in peer;
    socklen_t len = sizeof(peer);
    socket_t sock = accept(listener, (struct sockaddr *)&peer, &len);
    if (!IS_VALIDSOCKET(sock)) return;
    set_nonblocking(sock);
    const char *ip = inet_ntoa(peer.sin_addr);
    Viewer *v = fits_fd_set(sock) ? take_slot(ip) : NULL;
    if (!v) {
        static const char FULL[] = "503 OBSERVER da du nguoi xem. Thu lai sau.\n";
        send(sock, FULL, sizeof(FULL) - 1, 0);
        close_socket(sock);
        return;
    }
    int nodelay = 1;
    setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, (const char *)&nodelay, sizeof(nodelay));
    detect_dead_peer(sock);
    memset(&v->net, 0, sizeof(v->net));
    v->net.sock = sock;
    v->net.id = g_next_id++;
    v->net.port = ntohs(peer.sin_port);
    snprintf(v->net.ip, sizeof(v->net.ip), "%s", ip);
    send_to_client(&v->net, "220 OBSERVER: xem truc tiep cac tran dau. Dang nhap: LOGIN <username> <password>\n");
}

static void finish_login(Viewer *v, const char *answer) {
    char text[MAX_RESPONSE_LEN + 1];
    if (sscanf(answer, "200 AUTH %31s", v->user) == 1)
        snprintf(text, sizeof(text), "200 Dang nhap thanh cong! Xin chao phi cong '%s'.\n", v->user);
    else snprintf(text, sizeof(text), "%s\n", answer);
    send_to_client(&v->net, text);
    link_close(&v->login);
    v->net.busy = 0;
    v->net.more = 1;        /* Cac lenh da den trong luc cho */
}

/* Cho nao trong thi nguoi cho lau nhat duoc di truoc */
static void start_logins(void) {
    int running = 0;
    for (int i = 0; i < MAX_VIEWERS; ++i) running += IS_VALIDSOCKET(g_viewers[i].login.sock);
    while (running < MAX_CHECKS) {
        Viewer *next = NULL;
        for (int i = 0; i < MAX_VIEWERS; ++i) {
            Viewer *v = &g_viewers[i];
            if (!v->net.busy || IS_VALIDSOCKET(v->login.sock)) continue;
            if (!next || v->login_until < next->login_until) next = v;
        }
        if (!next) return;
        if (dial_game(&next->login)) running++;
        else finish_login(next, "503 Khong lien lac duoc voi server game. Thu lai sau.");
    }
}

/* Ket noi dang nhap co du lieu, bi loi hoac qua han: loi chao -> gui AUTH, dong ke tiep la cau tra loi */
static void serve_login(Viewer *v, long long now) {
    char line[MAX_RESPONSE_LEN];
    int got = link_recv(&v->login, line, sizeof(line), 0);
    if (got == 1 && strncmp(line, "220 ", 4) == 0) got = link_send(&v->login, v->request, 0) ? 0 : -1;
    if (got == 1) finish_login(v, line);
    else if (got < 0 || now >= v->login_until)
        finish_login(v, "503 Server game khong tra loi. Thu lai sau.");
}

static void cmd_login(Viewer *v, const char *user, const char *password) {
    if (v->user[0]) {
        send_to_client(&v->net, "409 Ban da dang nhap roi. Hay LOGOUT truoc!\n");
        return;
    }
    if (!password[0]) {
        send_to_client(&v->net, "400 Cu phap: LOGIN <username> <password>\n");
        return;
    }
    snprintf(v->request, sizeof(v->request), "AUTH %s %s", user, password);
    v->login_until = now_ms() + LOGIN_LIMIT_MS;
    v->net.busy = 1;
}

/* Moi phi cong mot muc kem so cua so dang mo, vi mot tai khoan duoc dang nhap o nhieu noi */
static void cmd_who(Viewer *v) {
    char list[MAX_VIEWERS * (NAME_LEN + 8)] = "", text[sizeof(list) + 32];
    size_t used = 0;
    int pilots = 0;
    for (int i = 0; i < MAX_VIEWERS; ++i) {
        const char *user = g_viewers[i].user;
        int windows = 0, listed = !user[0];
        for (int j = 0; j < MAX_VIEWERS && !listed; ++j) {
            if (strcmp(g_viewers[j].user, user) != 0) continue;
            listed = j < i;
            windows++;
        }
        if (listed) continue;
        pilots++;
        used += (size_t)snprintf(list + used, sizeof(list) - used, " | %s %d", user, windows);
    }
    snprintf(text, sizeof(text), "200 WHO %d%s\n", pilots, list);
    send_to_client(&v->net, text);
}

/* So dau dong la tong so tran; neu ten qua dai lam dong vuot MAX_RESPONSE_LEN thi chi cac tran dau duoc liet ke */
static void cmd_matches(Viewer *v) {
    char text[MAX_RESPONSE_LEN], state[LIVE_STATE_LEN];
    int total = 0;
    for (int i = 0; i < LIVE_SLOTS; ++i) total += g_matches[i].id != 0;
    size_t used = (size_t)snprintf(text, sizeof(text), "200 MATCHES %d", total);
    for (int i = 0; i < LIVE_SLOTS; ++i) {
        if (!g_matches[i].id) continue;
        live_format_state(&g_matches[i], state);
        if (used + strlen(state) + 24 > sizeof(text)) break;
        used += (size_t)snprintf(text + used, sizeof(text) - used, " | %lu%s", g_matches[i].id, state);
    }
    strcpy(text + used, "\n");
    send_to_client(&v->net, text);
}

/* Toan canh truoc, roi moi dong den sau duoc chuyen nguyen van: khong thieu, khong lap su kien nao */
static void cmd_watch(Viewer *v, const char *what) {
    char text[LIVE_STATE_LEN + 64], state[LIVE_STATE_LEN], name[16] = "ALL";
    long id = WATCH_ALL;
    int count = 0;
    if (strcasecmp(what, "ALL") != 0) {
        if (!parse_number(what, 1, MATCH_ID_MAX, &id)) {
            send_to_client(&v->net, "400 Cu phap: WATCH <so hieu tran | ALL>\n");
            return;
        }
        snprintf(name, sizeof(name), "%ld", id);
    }
    for (int i = 0; i < LIVE_SLOTS; ++i) count += g_matches[i].id && covers(id, g_matches[i].id);
    if (id != WATCH_ALL && count == 0) {
        snprintf(text, sizeof(text), "404 Tran #%s khong dang dien ra. Xem danh sach bang lenh MATCHES.\n", name);
        send_to_client(&v->net, text);
        return;
    }
    v->match = id;
    snprintf(text, sizeof(text), "200 WATCH %s %d\n", name, count);
    send_to_client(&v->net, text);
    for (int i = 0; i < LIVE_SLOTS; ++i) {
        if (!g_matches[i].id || !covers(id, g_matches[i].id)) continue;
        live_format_state(&g_matches[i], state);
        snprintf(text, sizeof(text), "210 FEED %lu STATE%s\n", g_matches[i].id, state);
        send_to_client(&v->net, text);
    }
    if (!g_online) send_to_client(&v->net, "210 GAME OFFLINE\n");     /* Toan canh nay la cua lan lien lac cuoi */
}

static void run_command(Viewer *v, const char *line) {
    char verb[32], arg1[64] = "", arg2[64] = "";
    if (sscanf(line, "%31s %63s %63s", verb, arg1, arg2) < 1) return;
    if (strcasecmp(verb, "QUIT") == 0) {
        send_to_client(&v->net, "221 Tam biet phi cong!\n");
        v->net.in.length = 0;
        v->net.eof = 1;         /* Gui not hang doi roi ngat */
    } else if (strcasecmp(verb, "LOGIN") == 0) {
        cmd_login(v, arg1, arg2);
    } else if (!v->user[0]) {
        send_to_client(&v->net, "401 Vui long dang nhap truoc!\n");
    } else if (strcasecmp(verb, "LOGOUT") == 0) {
        v->user[0] = '\0';
        v->match = 0;
        send_to_client(&v->net, "200 Da dang xuat.\n");
    } else if (strcasecmp(verb, "WHO") == 0) {
        cmd_who(v);
    } else if (strcasecmp(verb, "MATCHES") == 0) {
        cmd_matches(v);
    } else if (strcasecmp(verb, "WATCH") == 0) {
        cmd_watch(v, arg1);
    } else if (strcasecmp(verb, "UNWATCH") == 0) {
        v->match = 0;
        send_to_client(&v->net, "200 UNWATCH\n");
    } else {
        send_to_client(&v->net, "400 Lenh khong hop le! Dung LOGOUT, WHO, MATCHES, WATCH, UNWATCH hoac QUIT.\n");
    }
}

/* Nua vong dem con lai du cho cau tra loi dai nhat (WATCH ALL), nen khong lenh nao lam chinh nguoi gui bi ngat */
static int can_answer(const Viewer *v) {
    return !v->net.busy && v->net.out.length <= OUTPUT_RING_SIZE / 2;
}

/* Moi vong mot lenh cho moi khach: nguoi gui don dap khong lam nguoi khac phai doi. `more` = 1: co the con lenh nua. */
static void next_command(Viewer *v) {
    char line[BUFF_SIZE];
    if (!can_answer(v)) return;
    int got = net_next_line(&v->net, line);
    if (got > 0) run_command(v, line);
    v->net.more = got != 0;
}

/* === VONG SELECT === */

typedef struct {
    fd_set readable, writable, failed;
    socket_t top;
} Sets;

static void watch(Sets *sets, fd_set *set, socket_t sock) {
    FD_SET(sock, set);
    if (sock > sets->top) sets->top = sock;
}

/* Windows bao mot ket noi bi tu choi qua tap thu ba, Linux bao qua tap doc */
static void watch_link(Sets *sets, const Link *link) {
    if (!IS_VALIDSOCKET(link->sock)) return;
    watch(sets, &sets->readable, link->sock);
    watch(sets, &sets->failed, link->sock);
}

static int link_ready(const Sets *sets, const Link *link) {
    return IS_VALIDSOCKET(link->sock) &&
           (FD_ISSET(link->sock, &sets->readable) || FD_ISSET(link->sock, &sets->failed));
}

static void prepare(Sets *sets, socket_t listener) {
    FD_ZERO(&sets->readable);
    FD_ZERO(&sets->writable);
    FD_ZERO(&sets->failed);
    sets->top = 0;
    watch(sets, &sets->readable, listener);
    watch_link(sets, &g_game);
    for (int i = 0; i < MAX_VIEWERS; ++i) {
        const Viewer *v = &g_viewers[i];
        if (!IS_VALIDSOCKET(v->net.sock)) continue;
        if (!v->net.eof && v->net.in.length < INPUT_RING_SIZE) watch(sets, &sets->readable, v->net.sock);
        if (v->net.out.length > 0) watch(sets, &sets->writable, v->net.sock);
        watch_link(sets, &v->login);
    }
}

/* Thuc day it nhat moi giay mot lan de ngat khach khong chiu doc va lan dang nhap qua han */
static struct timeval next_timeout(long long now) {
    long long wait = 1000;
    if (!g_online && g_game_timer - now < wait) wait = g_game_timer - now;
    for (int i = 0; i < MAX_VIEWERS; ++i)
        if (IS_VALIDSOCKET(g_viewers[i].net.sock) && g_viewers[i].net.more && can_answer(&g_viewers[i])) wait = 0;
    struct timeval tv = { 0, 0 };
    if (wait >= 1000) tv.tv_sec = 1;
    else if (wait > 0) tv.tv_usec = (int)wait * 1000;
    return tv;
}

static void serve_viewer(Viewer *v, const Sets *sets, long long now) {
    if (v->net.busy && (link_ready(sets, &v->login) || now >= v->login_until)) serve_login(v, now);
    if (FD_ISSET(v->net.sock, &sets->readable)) {
        net_receive(&v->net);
        v->net.more = 1;
    }
    if (v->net.more) next_command(v);
}

/* Cuoi vong: moi khach mot lan ghi cho moi thu vua tao ra, roi ngat nhung ai da di hoac khong chiu doc */
static void flush_viewers(long long now) {
    for (int i = 0; i < MAX_VIEWERS; ++i) {
        Viewer *v = &g_viewers[i];
        if (!IS_VALIDSOCKET(v->net.sock)) continue;
        net_flush(&v->net);
        net_check_stalled(&v->net, now);
        int left = v->net.eof && !v->net.busy && !v->net.more && v->net.out.length == 0;
        if (left || v->net.closing) drop_viewer(v);
    }
}

int observer_run(const ServiceConfig *cfg) {
    g_game_port = cfg->game_port;
    g_game.sock = INVALID_SOCK;
    for (int i = 0; i < MAX_VIEWERS; ++i) g_viewers[i].net.sock = g_viewers[i].login.sock = INVALID_SOCK;
    /* Non-blocking: khach co the bo di giua select() va accept() */
    if (!fits_fd_set(cfg->sock) || set_nonblocking(cfg->sock) != 0) return 1;

    while (1) {
        Sets sets;
        prepare(&sets, cfg->sock);
        struct timeval wait = next_timeout(now_ms());
        if (select((int)sets.top + 1, &sets.readable, &sets.writable, &sets.failed, &wait) < 0) {
            if (is_interrupted()) continue;
            perror("OBSERVER: select");
            return 1;
        }
        long long now = now_ms();
        serve_game(link_ready(&sets, &g_game), now);
        for (int i = 0; i < MAX_VIEWERS; ++i)
            if (IS_VALIDSOCKET(g_viewers[i].net.sock)) serve_viewer(&g_viewers[i], &sets, now);
        start_logins();
        if (FD_ISSET(cfg->sock, &sets.readable)) accept_viewer(cfg->sock);
        flush_viewers(now);
    }
}
