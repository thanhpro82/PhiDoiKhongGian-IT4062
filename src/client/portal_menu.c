/*
 * Menu cua dich vu PORTAL: ho so, bang xep hang va lich su tran dau, mo duoc o nhieu cua so cung luc.
 * Giao thuc: docs/services/PORTAL.md
 */
#include "services.h"
#include "console.h"
#include "link.h"
#include "parse.h"
#include "protocol.h"
#include "screens.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

enum {
    LOGIN = 1, MY_PROFILE, PROFILE, LEADERBOARD, HISTORY, WHOAMI, LOGOUT, MENU_MAX = LOGOUT,
    CONNECT_LIMIT_MS = 4000,
    REPLY_LIMIT_MS = 40000      /* Dai hon thoi gian PORTAL cho server game: de PORTAL tu giai thich vi sao cham */
};

/* === KET NOI === */

/* Cho mot dong tung doan ngan, de ket noi game van duoc phuc vu (thong bao, PING) khi PORTAL tra loi cham */
static int receive(Link *link, char *line, size_t size, int limit_ms) {
    long long deadline = now_ms() + limit_ms;
    int got;
    while ((got = link_recv(link, line, size, 200)) == 0 && now_ms() < deadline) console_wait(INVALID_SOCK, 0);
    if (got == 1) make_printable(line);
    return got == 1;
}

/* Tra ve 0 (da bao loi) neu khong vao duoc PORTAL */
static int enter(const ServiceContext *ctx, Link *link) {
    char greeting[MAX_RESPONSE_LEN];
    struct in_addr ip;
    if (!resolve_host(ctx->host, &ip) || !link_open(link, ip, ctx->port, CONNECT_LIMIT_MS)) {
        print_error("Khong ket noi duoc toi PORTAL %s:%d.", ctx->host, ctx->port);
        return 0;
    }
    int got = receive(link, greeting, sizeof(greeting), CONNECT_LIMIT_MS);
    if (got && strncmp(greeting, "220 ", 4) == 0) return 1;
    if (got) print_reply(greeting);
    else print_error("PORTAL %s:%d khong tra loi.", ctx->host, ctx->port);
    link_close(link);
    return 0;
}

/* Gui lenh va lay phan hoi. Tra ve 0 (da bao loi) neu ket noi da ket thuc. */
static int ask(Link *link, const char *command, char *reply, size_t size) {
    /* PORTAL chi tu gui mot dong khi no dong cua so (im lang qua lau): khong duoc nham voi phan hoi cua lenh nay */
    int farewell = link_recv(link, reply, size, 0);
    if (farewell == 0 && link_send(link, command, CONNECT_LIMIT_MS) && receive(link, reply, size, REPLY_LIMIT_MS))
        return 1;
    if (farewell > 0) print_reply(reply);
    else print_error("Mat ket noi voi PORTAL.");
    return 0;
}

/* Dang nhap va dang xuat cung cap nhat `user`, tai khoan cua cua so nay */
static void show(long choice, const char *reply, char user[NAME_LEN]) {
    char name[NAME_LEN];
    int windows;
    if (sscanf(reply, "200 AUTH %31s", name) == 1) {
        memcpy(user, name, sizeof(name));
        printf("%s-> Cua so nay da dang nhap bang tai khoan %s.%s\n", C_GREEN, user, C_RESET);
    } else if (sscanf(reply, "200 WHOAMI %31s %d", name, &windows) == 2) {
        printf("%s-> Tai khoan %s dang mo %d cua so PORTAL.%s\n", C_GREEN, name, windows, C_RESET);
    } else {
        show_reply(reply);
        if (choice == LOGOUT) user[0] = '\0';
    }
}

/* === MENU === */

static void print_menu(const char *user) {
    printf("\n%s=========== PORTAL - CONG THONG TIN PHI CONG ===========%s\n", C_BOLD, C_RESET);
    if (user[0]) printf(" Tai khoan cua cua so nay: %s%s%s\n", C_GREEN, user, C_RESET);
    else printf(" Chua dang nhap\n");
    printf(" 1. Dang nhap        2. Ho so cua toi      3. Ho so phi cong khac\n");
    printf(" 4. Bang xep hang    5. Lich su tran dau   6. Cac cua so dang mo\n");
    printf(" 7. Dang xuat        0. Quay lai\n");
    printf("========================================================\n");
}

/* Tra ve 1 neu co lenh can gui, 0 neu nhap sai (da bao loi), -1 neu het dau vao */
static int build_command(long choice, const char *account, const char *user, char *command, size_t size) {
    char name[128], text[128], prompt[160];
    int ok;
    switch (choice) {
        case LOGIN:
            if (user[0]) {
                print_error("Cua so nay dang dung tai khoan %s. Hay dang xuat truoc.", user);
                return 0;
            }
            /* Da dang nhap o menu game: moi cua so chi giu mot tai khoan, nen chi hoi mat khau */
            snprintf(name, sizeof(name), "%s", account);
            if (!account[0] && (ok = console_token("Ten dang nhap: ", name, sizeof(name))) <= 0) return ok;
            snprintf(prompt, sizeof(prompt), "Mat khau cua %s: ", name);
            if ((ok = console_token(prompt, text, sizeof(text))) <= 0) return ok;
            snprintf(command, size, "LOGIN %s %s", name, text);
            return 1;
        case MY_PROFILE:
            snprintf(command, size, "PROFILE");
            return 1;
        case PROFILE:
            if ((ok = console_token("Ten phi cong: ", name, sizeof(name))) <= 0) return ok;
            snprintf(command, size, "PROFILE %s", name);
            return 1;
        case LEADERBOARD:
            printf("Tieu chi: WINS, RATE, DAMAGE, 1V1, 2V2, 3V3\n");
            if (!console_read("Tieu chi va so hang (Enter = WINS 10): ", text, sizeof(text))) return -1;
            snprintf(command, size, "LEADERBOARD %s", text);
            return 1;
        case HISTORY:
            if (!console_read("So tran va / hoac phi cong, * = moi nguoi (Enter = 10 tran cua toi): ", text, sizeof(text)))
                return -1;
            /* Ten phi cong cung co the bat dau bang chu so: khi do go ca so tran, vi du "10 7up" */
            snprintf(command, size, "HISTORY %s%s", text[0] && !isdigit((unsigned char)text[0]) ? "10 " : "", text);
            return 1;
        case WHOAMI:
            snprintf(command, size, "WHOAMI");
            return 1;
        default:
            snprintf(command, size, "LOGOUT");
            return 1;
    }
}

void portal_menu(const ServiceContext *ctx) {
    char input[64], command[512], reply[MAX_RESPONSE_LEN], user[NAME_LEN] = "";
    Link link;
    if (!enter(ctx, &link)) return;
    while (1) {
        long choice = 0;
        print_menu(user);
        int typed = console_token("Chon chuc nang [0-7]: ", input, sizeof(input));
        if (typed == 0) continue;
        if (typed > 0 && !parse_number(input, 0, MENU_MAX, &choice)) {
            print_error("Vui long nhap so nguyen tu 0 den %d.", MENU_MAX);
            continue;
        }
        if (choice == 0) break;         /* Quay lai, hoac het dau vao */
        int built = build_command(choice, ctx->user, user, command, sizeof(command));
        if (built < 0) break;
        if (built == 0) continue;
        if (!ask(&link, command, reply, sizeof(reply))) {
            link_close(&link);
            return;
        }
        show(choice, reply, user);
    }
    if (ask(&link, "QUIT", reply, sizeof(reply))) print_reply(reply);
    link_close(&link);
}
