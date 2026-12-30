/* MENU CUA DICH VU OBSERVER: danh sach tran, xem truc tiep, ai dang xem (xem docs/services/OBSERVER.md) */

#include "services.h"
#include "console.h"
#include "link.h"
#include "live_match.h"
#include "parse.h"
#include "screens.h"

#include <stdio.h>
#include <string.h>

enum {
    REPLY_LIMIT_MS = 35000,     /* Dang nhap: OBSERVER tu bao loi sau 30 giay neu server game khong tra loi */
    BAR_WIDTH = 20
};

static Link g_link = { .sock = INVALID_SOCK };
static LiveMatch g_matches[LIVE_SLOTS];     /* Cac tran dang xem */

/* Cho cau tra loi. Ket noi game van duoc phuc vu trong luc cho: in thong bao, gui PING. */
static int wait_reply(char *reply, size_t size) {
    long long deadline = now_ms() + REPLY_LIMIT_MS;
    int got = 0;
    while (got == 0 && now_ms() < deadline) {
        console_wait(INVALID_SOCK, 0);
        while ((got = link_recv(&g_link, reply, size, 200)) == 1 && strncmp(reply, "210 ", 4) == 0) {}
    }
    if (got == 1) {
        make_printable(reply);
        return 1;
    }
    print_error("Mat ket noi voi OBSERVER.");
    link_close(&g_link);
    return 0;
}

static int ask(const char *command, char *reply, size_t size) {
    link_send(&g_link, command, 1000);      /* Neu hong, lan doc ngay sau se bao mat ket noi */
    return wait_reply(reply, size);
}

/* === MAN HINH TRAN DAU === */

static void print_title(const LiveMatch *m) {
    long long left = m->deadline - now_ms();
    printf("%sTran #%lu: %s vs %s (%dv%d) | Luot %u: %s, con %lld giay%s\n", C_BOLD, m->id, m->team[0], m->team[1],
           m->size, m->size, m->turn, m->pilot, left > 0 ? (left + 999) / 1000 : 0, C_RESET);
}

/* Moi tau mot dong kem thanh HP; dau '>' chi nguoi dang giu luot */
static void print_ships(const LiveMatch *m) {
    for (int i = 0; i < 2 * m->size; ++i) {
        const LiveShip *s = &m->ships[i];
        int hp = s->hp < 0 ? 0 : s->hp > SHIP_MAX_HP ? SHIP_MAX_HP : s->hp;
        int full = (hp * BAR_WIDTH + SHIP_MAX_HP - 1) / SHIP_MAX_HP;    /* Lam tron len: con 1 HP van con mot vach */
        const char *color = hp > SHIP_MAX_HP / 2 ? C_GREEN : hp > SHIP_MAX_HP / 5 ? C_YELLOW : C_RED;
        printf("  %-12s %c %-12s %s[%.*s%.*s]%s HP %4d | giap %d", i % m->size ? "" : m->team[i / m->size],
               strcmp(s->pilot, m->pilot) == 0 ? '>' : ' ', s->pilot, color, full, "####################",
               BAR_WIDTH - full, "....................", C_RESET, s->hp, s->armor);
        if (s->shield > 0) printf(" | khien %d", s->shield);
        printf("%s\n", hp ? "" : " | DA BI HA");
    }
}

static void print_event(unsigned long id, const LiveEvent *e) {
    static const char *const WORDS[][2] = {
        { "PASS", "bo qua luot" }, { "TIMEOUT", "het gio" }, { "SKIP", "mat luot (dang mat mang)" },
        { "OFFLINE", "mat ket noi" }, { "ONLINE", "da ket noi lai" },
    };
    printf("%s[#%lu %02d:%02d]%s %s ", C_CYAN, id, e->at_ms / 60000, e->at_ms / 1000 % 60, C_RESET, e->actor);
    if (strcmp(e->kind, "HIT") == 0)
        printf("ban %s bang %s: sat thuong %d (khien chan %d, giap chan %d, HP -%d) -> con HP %d, giap %d%s", e->target,
               e->weapon, e->damage, e->shield, e->armor_lost, e->hp_lost, e->hp, e->armor, e->hp ? "" : " | DA BI HA");
    if (strcmp(e->kind, "DEFEND") == 0) printf("phong thu (khien %d)", e->shield);
    for (size_t i = 0; i < sizeof(WORDS) / sizeof(WORDS[0]); ++i)
        if (strcmp(e->kind, WORDS[i][0]) == 0) printf("%s", WORDS[i][1]);
    printf("\n");
}

/* In mot dong dien bien bang loi; bang hai doi duoc ve lai dau moi luot */
static void show(char *line) {
    unsigned long id;
    char kind[8];
    int at = 0;
    make_printable(line);
    if (strcmp(line, "210 GAME OFFLINE") == 0) print_error("OBSERVER mat lien lac voi server game, dang noi lai...");
    if (strcmp(line, "210 GAME ONLINE") == 0) printf("[*] OBSERVER da noi lai voi server game.\n");
    if (sscanf(line, "210 FEED %lu %7s%n", &id, kind, &at) != 2 || !id) return;

    const char *fields = line + at;
    LiveMatch fresh, *m = live_find(g_matches, id);
    LiveEvent event;
    if (strcmp(kind, "STATE") == 0) {
        if (!live_parse_state(fields, &fresh)) return;
        if (!m) m = live_find(g_matches, 0);
        if (m) *m = fresh;
    }
    if (!m) return;
    if (strcmp(kind, "LOG") == 0) {
        if (live_apply_log(m, fields, &event)) print_event(id, &event);
    } else if (strcmp(kind, "RESULT") == 0) {
        char notice[RECORD_LINE_LEN + 16];
        snprintf(notice, sizeof(notice), "BATTLE_RESULT%s", fields);    /* Cung bang ket qua nhu trong menu game */
        show_notice(notice, "");
        m->id = 0;
    } else if (strcmp(kind, "GONE") == 0) {
        print_error("Tran #%lu khong con tren server game.", id);
        m->id = 0;
    } else {
        if (strcmp(kind, "TURN") == 0) live_apply_turn(m, fields);
        print_title(m);
        print_ships(m);
    }
}

static void watch_live(const char *command) {
    char line[MAX_RESPONSE_LEN], typed[64];
    int got;
    memset(g_matches, 0, sizeof(g_matches));
    if (!ask(command, line, sizeof(line))) return;
    print_reply(line);
    if (strncmp(line, "200 ", 4) != 0) return;
    printf("[*] Dang xem truc tiep, nhan Enter de dung.\n");
    do {
        while ((got = link_recv(&g_link, line, sizeof(line), 0)) == 1) show(line);
    } while (got == 0 && !(console_wait(g_link.sock, -1) & CONSOLE_LINE));
    if (got == 0) console_read(NULL, typed, sizeof(typed));
    ask("UNWATCH", line, sizeof(line));
}

/* === MENU === */

static void list_matches(void) {
    char reply[MAX_RESPONSE_LEN];
    int total = 0, listed = 0;
    if (!ask("MATCHES", reply, sizeof(reply))) return;
    sscanf(reply, "200 MATCHES %d", &total);
    if (total == 0) printf("[*] Hien khong co tran nao dang dien ra.\n");
    strtok(reply, "|");
    for (const char *row; (row = strtok(NULL, "|"));) {
        LiveMatch m;
        unsigned long id;
        int at = 0;
        if (sscanf(row, "%lu%n", &id, &at) != 1 || !live_parse_state(row + at, &m)) continue;
        print_title(&m);
        listed++;
    }
    if (listed < total) printf("[*] Va %d tran khac.\n", total - listed);
}

static void list_viewers(void) {
    char reply[MAX_RESPONSE_LEN], user[NAME_LEN];
    int windows;
    if (!ask("WHO", reply, sizeof(reply))) return;
    printf("[*] Dang co mat tai OBSERVER:\n");
    strtok(reply, "|");
    for (const char *row; (row = strtok(NULL, "|"));)
        if (sscanf(row, "%31s %d", user, &windows) == 2) printf("  %-31s %d cua so\n", user, windows);
}

/* `user` la phi cong dang choi trong game (chi hoi mat khau) hoac "". Tra ve 0 neu nguoi dung muon quay lai. */
static int log_in(char user[64]) {
    char password[64], command[160], reply[MAX_RESPONSE_LEN];
    int known = user[0] != '\0';
    do {
        if (known) printf("[*] Dang nhap OBSERVER voi tai khoan '%s'.\n", user);
        else if (console_token("Username (Enter: quay lai): ", user, 64) <= 0) return 0;
        if (console_token("Password (Enter: quay lai): ", password, sizeof(password)) <= 0) return 0;
        snprintf(command, sizeof(command), "LOGIN %s %s", user, password);
        if (!ask(command, reply, sizeof(reply))) return 0;
        print_reply(reply);
    } while (strncmp(reply, "200 ", 4) != 0);
    return 1;
}

/* Tra ve 1 neu da dang xuat, 0 neu nguoi dung muon quay lai hoac mat ket noi */
static int main_menu(const char *user) {
    char input[64], command[80], reply[MAX_RESPONSE_LEN];
    while (IS_VALIDSOCKET(g_link.sock)) {
        printf("\n%s================ OBSERVER: XEM TRUC TIEP =================%s\n", C_BOLD, C_RESET);
        printf(" Phi cong: %s%s%s\n", C_GREEN, user, C_RESET);
        printf(" 1. Cac tran dang dien ra   2. Xem mot tran   3. Xem moi tran\n");
        printf(" 4. Ai dang co mat          5. Dang xuat      0. Quay lai\n");
        printf("==========================================================\n");
        long choice = -1;
        int ok = console_token("Chon [0-5]: ", input, sizeof(input));
        if (ok < 0) return 0;
        if (ok > 0 && !parse_number(input, 0, 5, &choice)) print_error("Vui long nhap so tu 0 den 5.");
        if (choice == 0) return 0;
        if (choice == 1) list_matches();
        if (choice == 2 && console_token("So hieu tran: ", input, sizeof(input)) > 0) {
            snprintf(command, sizeof(command), "WATCH %s", input);
            watch_live(command);
        }
        if (choice == 3) watch_live("WATCH ALL");
        if (choice == 4) list_viewers();
        if (choice == 5) return ask("LOGOUT", reply, sizeof(reply));
    }
    return 0;
}

void observer_menu(const ServiceContext *ctx) {
    struct in_addr ip;
    char user[64], greeting[MAX_RESPONSE_LEN];
    snprintf(user, sizeof(user), "%s", ctx->user);
    if (!resolve_host(ctx->host, &ip) || !link_open(&g_link, ip, ctx->port, 5000)) {
        print_error("Khong ket noi duoc toi OBSERVER %s:%d.", ctx->host, ctx->port);
        return;
    }
    if (wait_reply(greeting, sizeof(greeting))) {
        print_reply(greeting);
        while (strncmp(greeting, "220 ", 4) == 0 && log_in(user) && main_menu(user))
            user[0] = '\0';     /* Dang xuat xong co the vao bang tai khoan khac */
    }
    link_close(&g_link);
}
