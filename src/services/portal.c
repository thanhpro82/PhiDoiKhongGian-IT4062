/*
 * PORTAL: cong thong tin phi cong (TCP), moi cua so mot tien trinh
 *
 * Mot tai khoan chi co MOT phien choi tren server game, nhung duoc mo ho so, bang xep hang va lich su tran dau o nhieu
 * cua so cung luc. Moi ket noi toi day la mot cua so va giu dung mot tai khoan.
 *
 * MO HINH: moi khach mot tien trinh con.
 *   - Cha chi accept(), fork() va don cac con da ket thuc. No khong doc byte nao cua khach.
 *   - Con phuc vu mot khach, xong tung lenh mot, va DUOC PHEP CHO: server game co the mat vai giay de so khop mat khau,
 *     khach co the khong chiu doc. Chi khach do phai cho, vi moi khach khac da co tien trinh rieng. Day la diem manh
 *     cua mo hinh nay; mot vong poll() / select() phuc vu moi nguoi thi khong bao gio duoc cho nhu vay.
 * Windows khong co fork(): moi khach mot luong, chay cung mot ham serve_visitor().
 *
 * PORTAL khong giu so lieu nao. Moi cau hoi duoc chuyen cho server game, nen luat khoa tai khoan va moi con so o day
 * luon giong trong game.
 */
#include "services.h"
#include "link.h"
#include "protocol.h"

#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
    #include "threads.h"
#else
    #include <sys/mman.h>
    #include <sys/wait.h>
#endif

#define MAX_VISITORS    64
#define MAX_PER_ADDRESS (MAX_VISITORS / 2)
#define GAME_REPLY_MS   30000   /* Mat khau co the phai xep hang sau nhieu nguoi khac dang dang nhap */
#define WORD_LEN        64      /* 1 tham so: ten va mat khau hop le deu ngan hon */

#define COMMAND_LIST    "LOGIN, LOGOUT, WHOAMI, PROFILE, LEADERBOARD, HISTORY, QUIT"

static const ServiceConfig *g_cfg;

/* === BANG CUA SO: moi khach mot cho === */

/* `open` duoc ghi SAU `user`, nen ai thay open = 1 thi doc duoc ten day du */
typedef struct {
    atomic_int open;            /* 1: cua so nay dang dang nhap bang `user` */
    char user[NAME_LEN];
} Slot;

#ifdef _WIN32
static Slot g_slots[MAX_VISITORS];
static Mutex g_lock;            /* Cac luong dung chung bo nho: moi lan dung bang phai giu khoa */
static void lock_slots(void)   { mutex_lock(&g_lock); }
static void unlock_slots(void) { mutex_unlock(&g_lock); }
#else
/*
 * Vung nho dung chung (mmap), vi moi tien trinh co bo nho rieng. Khong dung khoa: tien trinh dang giu khoa co the bi
 * kill -9 va lam treo tat ca, con bo xu ly tin hieu thi khong duoc phep cho khoa. Thay vao do moi cho luon chi co mot
 * nguoi ghi: con khi no con song, cha khi con da chet.
 */
static Slot *g_slots;
static void lock_slots(void)   {}
static void unlock_slots(void) {}
#endif

static void open_window(Slot *me, const char *user) {
    lock_slots();
    snprintf(me->user, sizeof(me->user), "%s", user);
    atomic_store(&me->open, 1);
    unlock_slots();
}

static void close_window(Slot *me) {
    lock_slots();
    atomic_store(&me->open, 0);
    unlock_slots();
}

static int count_windows(const char *user) {
    int count = 0;
    lock_slots();
    for (int i = 0; i < MAX_VISITORS; ++i)
        count += atomic_load(&g_slots[i].open) && strcmp(g_slots[i].user, user) == 0;
    unlock_slots();
    return count;
}

/* === CHO NGOI === */

/* Dia chi cua khach ngoi o tung cho, 0: con trong. Tren Linux chi tien trinh cha dung bang nay. */
static volatile uint32_t g_from[MAX_VISITORS];

/*
 * Cho trong cho mot khach den tu `from`, hoac -1. Khach chua dang nhap cung giu cho toi PORTAL_IDLE_MS, nen neu khong
 * dem theo dia chi thi mot may chi can mo 64 ket noi roi im lang la khong ai khac vao duoc.
 */
static int find_place(uint32_t from) {
    int place = -1, same = 0;
    for (int i = 0; i < MAX_VISITORS; ++i) {
        if (g_from[i] == 0) place = i;
        same += g_from[i] == from;
    }
    return same < MAX_PER_ADDRESS ? place : -1;
}

/* === PHUC VU MOT KHACH (giong nhau tren Linux va Windows) === */

enum { CMD_LOGIN, CMD_LOGOUT, CMD_WHOAMI, CMD_PROFILE, CMD_LEADERBOARD, CMD_HISTORY, CMD_QUIT, COMMAND_COUNT };

static const struct {
    const char *name;
    int min_args, max_args;
    const char *args;
} COMMANDS[COMMAND_COUNT] = {
    [CMD_LOGIN]       = { "LOGIN",       2, 2, " <username> <password>" },
    [CMD_LOGOUT]      = { "LOGOUT",      0, 0, "" },
    [CMD_WHOAMI]      = { "WHOAMI",      0, 0, "" },
    [CMD_PROFILE]     = { "PROFILE",     0, 1, " [username]" },
    [CMD_LEADERBOARD] = { "LEADERBOARD", 0, 2, " [WINS|RATE|DAMAGE|1V1|2V2|3V3] [so hang 1-50]" },
    [CMD_HISTORY]     = { "HISTORY",     0, 2, " [so tran 1-16] [username|*]" },
    [CMD_QUIT]        = { "QUIT",        0, 0, "" },
};

/* Khong ky tu dieu khien nao cua khach duoc lot vao dong lenh gui cho server game */
static int is_printable(const char *word) {
    for (; *word; ++word)
        if ((unsigned char)*word <= ' ' || *word == 127) return 0;
    return 1;
}

static void relay(const char *question, char *reply, size_t size) {
    if (!ask_game(g_cfg->game_port, question, reply, size, GAME_REPLY_MS))
        snprintf(reply, size, "503 Server game khong tra loi. Hay thu lai sau.");
}

/*
 * Tra loi mot dong lenh; reply rong neu dong trong. Tra ve 0 neu khach muon ket thuc.
 *
 * Ten lenh gui cho server game luon do ham nay viet, khach chi dien duoc toi da hai tu da kiem tra. Gia tri cua chung
 * (so hang, tieu chi, ten phi cong) do server game xet, de luat chi nam o mot noi.
 */
static int answer(Slot *me, const char *line, char *reply, size_t size) {
    char verb[32], arg[2][WORD_LEN] = { "", "" }, extra, question[2 * WORD_LEN + 32], user[NAME_LEN];
    int cmd = 0, args = sscanf(line, "%31s %63s %63s %c", verb, arg[0], arg[1], &extra) - 1;

    reply[0] = '\0';
    if (args < 0) return 1;
    while (cmd < COMMAND_COUNT && strcasecmp(verb, COMMANDS[cmd].name) != 0) ++cmd;
    if (cmd == COMMAND_COUNT) {
        snprintf(reply, size, "400 Lenh khong hop le! Cac lenh: " COMMAND_LIST);
        return 1;
    }
    if (args < COMMANDS[cmd].min_args || args > COMMANDS[cmd].max_args ||
        !is_printable(arg[0]) || !is_printable(arg[1])) {
        snprintf(reply, size, "400 Cu phap: %s%s", COMMANDS[cmd].name, COMMANDS[cmd].args);
        return 1;
    }
    if (!atomic_load(&me->open) && cmd != CMD_LOGIN && cmd != CMD_QUIT) {
        snprintf(reply, size, "401 Vui long dang nhap truoc!");
        return 1;
    }

    switch (cmd) {
        case CMD_LOGIN:
            if (atomic_load(&me->open)) {
                snprintf(reply, size, "409 Cua so nay dang dung tai khoan '%s'. Hay LOGOUT truoc!", me->user);
                break;
            }
            snprintf(question, sizeof(question), "AUTH %s %s", arg[0], arg[1]);
            relay(question, reply, size);
            if (sscanf(reply, "200 AUTH %31s", user) == 1) open_window(me, user);
            break;
        case CMD_LOGOUT:
            close_window(me);
            snprintf(reply, size, "200 Da dang xuat tai khoan '%s'.", me->user);
            break;
        case CMD_WHOAMI:
            snprintf(reply, size, "200 WHOAMI %s %d", me->user, count_windows(me->user));
            break;
        case CMD_PROFILE:
            snprintf(question, sizeof(question), "STATS %s", args > 0 ? arg[0] : me->user);
            relay(question, reply, size);
            break;
        case CMD_LEADERBOARD:
            snprintf(question, sizeof(question), "LEADERBOARD %s %s", arg[0], arg[1]);
            relay(question, reply, size);
            break;
        case CMD_HISTORY:
            snprintf(question, sizeof(question), "HISTORY %s %s", args > 0 ? arg[0] : "10",
                     args > 1 ? arg[1] : me->user);
            relay(question, reply, size);
            break;
        case CMD_QUIT:
            snprintf(reply, size, "221 Tam biet phi cong!");
            return 0;
    }
    return 1;
}

/* Khong bao gio goi exit(): tren Windows day chi la mot luong cua server game */
static void serve_visitor(Slot *me, socket_t sock) {
    char line[BUFF_SIZE], reply[MAX_RESPONSE_LEN];
    Link link;
    link_adopt(&link, sock);
    int staying = link_send(&link, "220 PORTAL PHI DOI KHONG GIAN. Cac lenh: " COMMAND_LIST, SEND_STALL_MS);
    while (staying) {
        int got = link_recv(&link, line, sizeof(line), PORTAL_IDLE_MS);
        if (got < 0) break;
        if (got == 0) {
            snprintf(reply, sizeof(reply), "221 Ban khong gui lenh nao qua lau nen PORTAL dong cua so nay.");
            staying = 0;
        } else if (strlen(line) == sizeof(line) - 1) {
            snprintf(reply, sizeof(reply), "400 Dong lenh qua dai!");
        } else {
            staying = answer(me, line, reply, sizeof(reply));
        }
        if (!staying) close_window(me);     /* Truoc loi chao: khach thay 221 thi WHOAMI da khong con dem cua so nay */
        if (reply[0] && !link_send(&link, reply, SEND_STALL_MS)) break;
    }
    close_window(me);
    link_close(&link);
}

/*
 * === NHAN KHACH ===
 *
 * start_visitor() tra ve 1 neu khach da co tien trinh / luong rieng (no se dong socket), 0 neu het cho hoac he dieu
 * hanh khong cho tao them.
 */

#ifdef _WIN32

static socket_t g_socks[MAX_VISITORS];

static void leave_place(int i) {
    lock_slots();
    g_from[i] = 0;
    unlock_slots();
}

static void visitor_thread(void *arg) {
    int i = (int)((Slot *)arg - g_slots);
    serve_visitor(&g_slots[i], g_socks[i]);
    leave_place(i);
}

static int start_visitor(socket_t sock, uint32_t from) {
    lock_slots();
    int i = find_place(from);
    if (i >= 0) g_from[i] = from;
    unlock_slots();
    if (i < 0) return 0;
    g_socks[i] = sock;
    if (thread_start(visitor_thread, &g_slots[i])) return 1;
    leave_place(i);
    return 0;
}

static int prepare(void) { return mutex_init(&g_lock); }

#else

static volatile pid_t g_pids[MAX_VISITORS];     /* Tien trinh phuc vu o tung cho. Chi cha dung. */

/*
 * SIGCHLD khong xep hang: nhieu con ket thuc cung luc co the chi sinh mot tin hieu, nen phai lap toi khi khong con ai
 * de don. Chi dung nhung gi an toan trong bo xu ly tin hieu: waitpid(), bien volatile va bien atomic.
 */
static void reap_visitors(int sig) {
    (void)sig;
    int saved = errno;
    pid_t pid;
    while ((pid = waitpid(-1, NULL, WNOHANG)) > 0) {
        for (int i = 0; i < MAX_VISITORS; ++i) {
            if (g_pids[i] != pid) continue;
            atomic_store(&g_slots[i].open, 0);      /* Con bi kill -9 khong tu dong cua so cua no duoc */
            g_pids[i] = 0;
            g_from[i] = 0;
        }
    }
    errno = saved;
}

static int start_visitor(socket_t sock, uint32_t from) {
    sigset_t child_ended;
    sigemptyset(&child_ended);
    sigaddset(&child_ended, SIGCHLD);
    /* Con co the ket thuc truoc ca khi fork() tra ve o cha: hoan SIGCHLD toi khi pid da duoc ghi, neu khong
     * reap_visitors() khong biet no ngoi dau va cho do mat luon */
    sigprocmask(SIG_BLOCK, &child_ended, NULL);
    int i = find_place(from);
    pid_t parent = getpid(), pid = i >= 0 ? fork() : -1;
    if (pid == 0) {
        follow_parent(parent);
        close_socket(g_cfg->sock);      /* Neu con giu, cong chua duoc tra lai khi cha da tat */
        signal(SIGCHLD, SIG_DFL);
        sigprocmask(SIG_UNBLOCK, &child_ended, NULL);
        serve_visitor(&g_slots[i], sock);
        _exit(0);                       /* Khong phai exit(): bo dem stdio la ban chep cua cha */
    }
    if (pid > 0) {
        g_pids[i] = pid;
        g_from[i] = from;
    }
    sigprocmask(SIG_UNBLOCK, &child_ended, NULL);
    if (pid < 0) return 0;
    close_socket(sock);                 /* Chi con giu ket noi, nen khach thay no dong ngay khi con ket thuc */
    return 1;
}

static int prepare(void) {
    struct sigaction action = { .sa_handler = reap_visitors, .sa_flags = SA_NOCLDSTOP };
    sigemptyset(&action.sa_mask);
    g_slots = mmap(NULL, MAX_VISITORS * sizeof(Slot), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    return g_slots != MAP_FAILED && sigaction(SIGCHLD, &action, NULL) == 0;
}

#endif

static void refuse(socket_t sock) {
    char reply[96];
    Link link;
    snprintf(reply, sizeof(reply), "503 PORTAL dang het cho (%d cua so, moi may toi da %d). Hay thu lai sau.",
             MAX_VISITORS, MAX_PER_ADDRESS);
    link_adopt(&link, sock);
    link_send(&link, reply, 0);
    link_close(&link);
}

int portal_run(const ServiceConfig *cfg) {
    g_cfg = cfg;
    if (!prepare()) {
        perror("[PORTAL] Khong khoi tao duoc");
        return 1;
    }
    while (1) {
        struct sockaddr_in peer;
        socklen_t length = sizeof(peer);
        socket_t sock = accept(cfg->sock, (struct sockaddr *)&peer, &length);
        if (IS_VALIDSOCKET(sock)) {
            if (!start_visitor(sock, peer.sin_addr.s_addr)) refuse(sock);
        } else if (!is_interrupted()) {     /* EINTR: vua don mot con (SIGCHLD), nhan khach tiep */
            sleep_ms(50);                   /* Het descriptor hoac bo nho: cho bot thay vi quay vong lien tuc */
        }
    }
}
