#include "session.h"
#include "console.h"
#include "link.h"
#include "screens.h"

#include <stdio.h>
#include <string.h>

enum {
    CONNECT_MS = 5000,          /* Noi lan dau */
    RETRY_MS = 900,             /* Noi lai va gui RESUME khoang moi giay mot lan */
    ATTEMPT_MS = 3000,          /* Mot lan noi lai im lang lau hon thi bo: TCP cho moi luc mot lau hon de gui lai SYN */
    PASSWORD_MS = 30000,        /* LOGIN / REGISTER co the phai xep hang sau nhieu nguoi khac */
    SLOW_MS = 2000,             /* Cho lau hon thi bao, de nguoi dung biet chuong trinh khong treo */
    QUIT_MS = 2000,
    LINES_PER_CALL = 64,
    QUEUE_SIZE = 128            /* Du cho moi PING gui trong luc cho PASSWORD_MS, ke ca voi moc hen gio ngan */
};

typedef enum { DOWN, CONNECTING, JOINING, UP } Phase;

/*
 * Server tra loi dung thu tu cac yeu cau. Moi yeu cau da gui vi vay de lai mot muc trong hang doi nay, va phan hoi ke
 * tiep luon thuoc ve muc dau hang: PONG khong the bi nham thanh tra loi cua mot lenh.
 */
typedef enum { GREETING, PONG, SEAT, TICKET, STATE, BATTLE, RESULT, ANSWER } Purpose;

Session session;

static struct in_addr g_ip;
static int g_port;
static Link g_link = { .sock = INVALID_SOCK };
static Phase g_phase;

static Purpose g_queue[QUEUE_SIZE];
static unsigned g_first, g_count;
static long long g_waiting_since;   /* Lan cuoi co phan hoi, hoac luc hang doi het rong neu muon hon */
static long long g_last_sent;
static int g_patience = HEARTBEAT_MS;

static char g_ticket[49];           /* Ve khoi phuc phien: chi nam trong bo nho, khong bao gio duoc in ra */
static long long g_next_try;
static long long g_seat_until;      /* Sau luc nay thi thoi hoi lai: server da bo cho ngoi */
static int g_told_waiting;

static char *g_reply;               /* Noi nhan phan hoi cua lenh trong session_ask(); NULL khi da nhan xong */
static size_t g_reply_size;

/* === MAT KET NOI === */

static void hang_up(void) {
    link_close(&g_link);
    g_phase = DOWN;
    g_count = 0;
}

static void become_guest(void) {
    g_ticket[0] = session.user[0] = '\0';
    session.turn = 0;
    session.my_turn = 0;
}

static void lose(const char *reason) {
    int was_up = g_phase == UP;
    hang_up();
    if (!was_up) return;        /* Chi la mot lan noi lai khong thanh */
    session.online = 0;
    session.my_turn = 0;
    g_told_waiting = 0;
    console_break();
    print_error("Mat ket noi voi server: %s.", reason);
    if (g_ticket[0]) {
        g_seat_until = now_ms() + RECOVERY_MS;
        printf("[*] Dang tu noi lai. Cho cua %s duoc giu %d giay; nhap 0 o menu chinh de thoi cho.\n",
               session.user, RECOVERY_MS / 1000);
    } else {
        printf("[*] Dang tu noi lai%s...\n", session.user[0] ? "; sau do hay dang nhap lai (menu 2)" : "");
        become_guest();
    }
}

/* === GUI YEU CAU === */

static void expect_reply(Purpose purpose) {
    if (g_count == 0) g_waiting_since = now_ms();
    g_queue[(g_first + g_count++) % QUEUE_SIZE] = purpose;
}

/* Cac lenh deu ngan: bo dem gui cua kernel chi day khi dau ben kia da ngung nhan tu lau */
static int request(const char *line, Purpose purpose) {
    if (g_count == QUEUE_SIZE || !link_send(&g_link, line, 0)) {
        lose("khong gui duoc du lieu");
        return 0;
    }
    g_last_sent = now_ms();
    expect_reply(purpose);
    return 1;
}

static void ask_for_seat(void) {
    char command[64];
    snprintf(command, sizeof(command), "RESUME %s", g_ticket);
    g_next_try = now_ms() + RETRY_MS;
    request(command, SEAT);
}

/*
 * Server chi canh chung su im lang cua mot ket noi ke tu PING dau tien cua no. Vi vay moi ket noi mo dau bang PING: mang
 * dut hay chuong trinh treo ngay sau do cung duoc phat hien trong vai giay.
 */
static int start_heartbeat(void) {
    return request("PING", PONG);
}

/*
 * Gui PING deu dan, ke ca khi dang cho tra loi cho LOGIN: server ngat client im lang qua HEARTBEAT_MS. Nguoc lai, qua
 * lau khong co phan hoi nao (cap bi rut, server treo) thi coi nhu ket noi da chet du TCP chua bao loi.
 */
static void watch_line(void) {
    long long now = now_ms();
    int limit = g_phase == UP ? g_patience : ATTEMPT_MS;
    if (g_count > 0 && now - g_waiting_since >= limit) {
        char reason[64];
        snprintf(reason, sizeof(reason), "khong co tra loi trong %d giay", limit / 1000);
        lose(reason);
    } else if (g_phase == UP && now - g_last_sent >= HEARTBEAT_MS / 5) request("PING", PONG);
}

/* === NHAN === */

/* Ket noi dung duoc tro lai; phien da duoc khoi phuc neu session.user khac rong */
static void joined(void) {
    g_phase = UP;
    session.online = 1;
    session.connection++;
    console_break();
    if (!session.user[0]) {
        printf("%s[*] Da noi lai voi server.%s\n", C_GREEN, C_RESET);
        return;
    }
    printf("%s[*] Da noi lai va khoi phuc phien cua %s. Trang thai hien tai:%s\n", C_GREEN, session.user, C_RESET);
    if (request("STATUS", STATE)) request("BATTLE_STATUS", BATTLE);
}

static void on_seat_reply(const char *line) {
    char ticket[sizeof(g_ticket)];
    if (sscanf(line, "200 SESSION %48s", ticket) == 1) {
        memcpy(g_ticket, ticket, sizeof(g_ticket));
        joined();
        return;
    }
    if (strncmp(line, "401", 3) != 0 && now_ms() < g_seat_until) {
        /* Server co the con tin vao ket noi cu trong vai giay: session_serve() se hoi lai */
        if (g_told_waiting) return;
        g_told_waiting = 1;
        console_break();
        printf("[*] Server da tra loi nhung chua tra lai cho cua %s, se hoi lai moi giay.\n", session.user);
        return;
    }
    console_break();
    print_error("Server khong con giu cho cua %s. Hay dang nhap lai (menu 2).", session.user);
    become_guest();
    joined();
}

static void on_battle_reply(const char *line) {
    if (line[0] == '2') {
        console_break();
        print_reply(line);
    } else if (session.turn) {
        /* Truoc khi mat mang con dang dau, bay gio thi khong: thong bao ket qua da lac mat tren ket noi cu */
        session.turn = 0;
        request("HISTORY 1", RESULT);
    }
}

static void on_reply(const char *line) {
    if (g_count == 0) return;       /* Khong ai hoi: dau ben kia khong theo giao thuc */
    Purpose purpose = g_queue[g_first];
    g_first = (g_first + 1) % QUEUE_SIZE;
    g_count--;
    g_waiting_since = now_ms();
    switch (purpose) {
        case GREETING:
            if (strncmp(line, "220 ", 4) != 0) hang_up();
            else if (start_heartbeat()) {
                if (g_ticket[0]) ask_for_seat();
                else joined();
            }
            break;
        case PONG:
            break;
        case SEAT:
            on_seat_reply(line);
            break;
        case TICKET:
            sscanf(line, "200 SESSION %48s", g_ticket);
            break;
        case STATE:
            console_break();
            print_reply(line);
            break;
        case BATTLE:
            on_battle_reply(line);
            break;
        case RESULT:
            console_break();
            show_reply(line);
            break;
        case ANSWER:
            snprintf(g_reply, g_reply_size, "%s", line);
            g_reply = NULL;
            break;
    }
}

static void note_turn(const char *line) {
    unsigned turn;
    char pilot[NAME_LEN];
    const char *at = strncmp(line, "200 BATTLE_STATUS |", 19) == 0 ? strstr(line, " | TURN ") : NULL;
    if (sscanf(line, "210 BATTLE_TURN %u %*s %31s", &turn, pilot) == 2 ||
        (at && sscanf(at, " | TURN %u %31s", &turn, pilot) == 2)) {
        session.turn = turn;
        session.my_turn = strcmp(pilot, session.user) == 0;
    } else if (strncmp(line, "210 BATTLE_END ", 15) == 0 || strncmp(line, "210 BATTLE_RESULT ", 18) == 0) {
        session.turn = 0;
        session.my_turn = 0;
    }
}

/* Nhan va xu ly toi da mot dong. Tra ve 0 neu khong co dong nao trong `wait_ms`. */
static int receive(int wait_ms) {
    char line[MAX_RESPONSE_LEN];
    int got = link_recv(&g_link, line, sizeof(line), wait_ms);
    if (got < 0) lose("duong truyen bi ngat hoac server da dong ket noi");
    if (got <= 0) return 0;
    make_printable(line);
    note_turn(line);
    if (strncmp(line, "210 ", 4) == 0) {
        session.notices++;
        console_break();
        show_notice(line + 4, session.user);
    } else on_reply(line);
    return 1;
}

/* === GIAO DIEN CHO CAC MENU === */

int session_open(struct in_addr ip, int port) {
    char greeting[MAX_RESPONSE_LEN];
    g_ip = ip;
    g_port = port;
    if (!link_open(&g_link, ip, port, CONNECT_MS) ||
        link_recv(&g_link, greeting, sizeof(greeting), CONNECT_MS) != 1 || strncmp(greeting, "220 ", 4) != 0) {
        link_close(&g_link);
        return 0;
    }
    make_printable(greeting);
    printf("[Server] %s\n", greeting);
    g_phase = UP;
    session.online = 1;
    start_heartbeat();
    return 1;
}

socket_t session_serve(void) {
    if (g_phase == CONNECTING) {
        int connected = link_connected(&g_link, 0);
        if (connected > 0) g_phase = JOINING;
        else if (connected < 0) hang_up();
    }
    if (g_phase >= JOINING) {
        for (int n = 0; n < LINES_PER_CALL && receive(0); ++n) {}
        if (g_phase == JOINING && g_count == 0 && now_ms() >= g_next_try) ask_for_seat();
    }
    if (g_phase != DOWN) watch_line();
    if (g_phase == DOWN && now_ms() >= g_next_try) {
        g_next_try = now_ms() + RETRY_MS;
        if (link_start(&g_link, g_ip, g_port)) {
            g_phase = CONNECTING;
            expect_reply(GREETING);
        }
    }
    return g_link.sock;
}

/* Ghi nhan phien tu lenh vua duoc tra loi thanh cong */
static void track_login(const char *command) {
    if (strcmp(command, "LOGOUT") == 0) become_guest();
    if (strncmp(command, "LOGIN ", 6) != 0) return;
    sscanf(command + 6, "%31s", session.user);
    /* Neu doi dang dau do thi hien luon tran dau */
    if (request("SESSION", TICKET)) request("BATTLE_STATUS", BATTLE);
}

int session_ask(const char *command, char *reply, size_t size) {
    int verb = (int)strcspn(command, " ");      /* Chi in ten lenh: phan sau co the la mat khau */
    session_serve();
    if (g_phase != UP) {
        print_error("Chua gui lenh %.*s vi dang mat ket noi voi server. Hay doi noi lai.", verb, command);
        return 0;
    }
    if (strncmp(command, "LOGIN ", 6) == 0 || strncmp(command, "REGISTER ", 9) == 0) g_patience = PASSWORD_MS;
    long long slow_at = now_ms() + SLOW_MS;
    g_reply = reply;
    g_reply_size = size;
    request(command, ANSWER);
    while (g_phase == UP && g_reply) {
        receive(100);
        if (g_phase == UP) watch_line();
        if (g_reply && slow_at && now_ms() >= slow_at) {
            slow_at = 0;
            printf("[*] Dang cho server tra loi...\n");
            fflush(stdout);
        }
    }
    g_patience = HEARTBEAT_MS;
    if (!g_reply) {
        if (strncmp(reply, "200 ", 4) == 0) track_login(command);
        return 1;
    }
    g_reply = NULL;
    print_error("Khong ro server da thuc hien lenh %.*s hay chua. Lenh KHONG duoc gui lai; hay xem trang thai sau khi "
                "noi lai.", verb, command);
    return 0;
}

int session_give_up(void) {
    if (g_phase == UP || !g_ticket[0]) return 0;
    hang_up();      /* Tra loi cho RESUME co the dang tren duong ve: bat dau lai bang ket noi khac */
    become_guest();
    printf("[*] Da thoi cho. Hay dang nhap lai khi co ket noi.\n");
    return 1;
}

void session_quit(void) {
    char line[MAX_RESPONSE_LEN];
    long long deadline = now_ms() + QUIT_MS, left = QUIT_MS;
    if (g_phase == UP && link_send(&g_link, "QUIT", 0)) {
        while (left > 0 && link_recv(&g_link, line, sizeof(line), (int)left) == 1) {
            left = deadline - now_ms();
            if (strncmp(line, "221 ", 4) != 0) continue;
            print_reply(line);
            break;
        }
    }
    hang_up();
}
