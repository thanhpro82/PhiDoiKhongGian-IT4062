/*
 * IT4062 - Lap trinh mang - Project De tai 18: "Phi doi khong gian"
 * TCP Client CLI tuong tac theo menu
 *
 * - Gui lenh dang dong van ban (ket thuc bang '\n') theo docs/PROTOCOL.md
 * - Thong bao day (210) tu Server duoc in ngay khi den, ke ca luc dang cho nguoi dung nhap (xem console.h)
 * - Mat ket noi: tu noi lai va khoi phuc phien (xem session.h)
 * - ./client --find: tim server trong mang LAN thay vi go dia chi
 * - ./client --service TEN Host Cong: chi mo menu cua mot dich vu, khong can server game
 */

#include "compat.h"
#include "console.h"
#include "decoder_menu.h"
#include "link.h"
#include "parse.h"
#include "protocol.h"
#include "screens.h"
#include "services.h"
#include "session.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    CHOICE_QUIT = 0,
    CHOICE_CHEST = 14,
    CHOICE_SHOP = 15,
    CHOICE_SURRENDER = 22,
    CHOICE_NOTICES = 23,
    CHOICE_DECODER = 37,
    CHOICE_MAX = 39,
    BEACON_PORT = 5504      /* Cua server game chay o cong 5500, neu nguoi dung khong chi ra cong khac */
};

static struct in_addr g_ip;         /* Server game */
static int g_port;

/* === DICH VU DI KEM === */

static const struct {
    int choice;
    const char *name;
    void (*menu)(const ServiceContext *);
} SERVICES[] = {
    { 34, "PORTAL", portal_menu }, { 35, "OBSERVER", observer_menu }, { 36, "VAULT", vault_menu },
    { 38, "BEACON", beacon_menu }, { 39, "ARCHIVE", archive_menu },
};
#define SERVICE_COUNT (sizeof(SERVICES) / sizeof(SERVICES[0]))

/* Tra ve 1 neu `choice` la mot dich vu. Cong cua dich vu do server cho biet, vi no co the khac cong mac dinh. */
static int open_service(int choice) {
    char reply[MAX_RESPONSE_LEN], key[24];
    for (size_t i = 0; i < SERVICE_COUNT; ++i) {
        if (SERVICES[i].choice != choice) continue;
        if (!session_ask("SERVICES", reply, sizeof(reply))) return 1;
        snprintf(key, sizeof(key), " %s ", SERVICES[i].name);
        const char *found = strstr(reply, key);
        const int port = found ? atoi(found + strlen(key)) : 0;
        if (port < 1 || port > 65535) {
            print_error("Dich vu %s hien khong chay tren server nay.", SERVICES[i].name);
            return 1;
        }
        char host[INET_ADDRSTRLEN];
        snprintf(host, sizeof(host), "%s", inet_ntoa(g_ip));
        const ServiceContext ctx = { .host = host, .port = port, .user = session.user, .game = session_ask };
        SERVICES[i].menu(&ctx);
        return 1;
    }
    return 0;
}

/* === MENU GAME === */

static void print_status(void) {
    if (session.user[0]) printf("\n Phi cong: %s%s%s", C_GREEN, session.user, C_RESET);
    else printf("\n Chua dang nhap");
    if (!session.online) printf("   %sMAT KET NOI, dang tu noi lai%s", C_RED, C_RESET);
    else if (session.my_turn) printf("   %sLUOT %u LA CUA BAN%s", C_YELLOW, session.turn, C_RESET);
    printf("\n");
}

/* Chi in khi bat dau va khi nguoi dung nhan Enter: neu in sau moi lenh, no day bang ket qua ra khoi cua so 25 dong */
static void print_menu(void) {
    static const char *const BLOCKS[][2] = {
        { "TAI KHOAN ", "  1. Dang ky            2. Dang nhap          3. Dang xuat" },
        { "          ", "  4. Trang thai tau    23. Thong bao moi      0. Thoat" },
        { "DOI CHOI  ", "  5. Tao doi            6. Danh sach doi      7. Doi cua toi" },
        { "          ", "  8. Moi vao doi        9. Nhan loi moi      10. Xin vao doi" },
        { "          ", " 11. Duyet vao doi     12. Duoi thanh vien   13. Roi doi" },
        { "TRANG BI  ", " 14. Mo ruong lay coin 15. Mua trang bi      16. Sua tau" },
        { "THACH DAU ", " 17. Thach dau doi     18. Nhan thach dau    19. Tu choi" },
        { "          ", " 25. San sang          26. Chua san sang     29. Dau lai" },
        { "TRONG TRAN", " 20. Xem tran dau      21. Tan cong          30. Ban nhanh (ma L1)" },
        { "          ", " 27. Phong thu         24. Bo qua luot       22. Dau hang" },
        { "THANH TICH", " 28. Nhat ky tran      31. Thong ke          32. Bang xep hang" },
        { "          ", " 33. Lich su dau" },
        { "DICH VU   ", " 34. PORTAL (ho so)    35. OBSERVER (xem)    36. VAULT (ma hoa)" },
        { "          ", " 37. Giai ma tin hieu  38. BEACON (ten mien) 39. ARCHIVE (tep)" },
    };
    printf("\n%s============================== PHI DOI KHONG GIAN ==============================%s\n", C_BOLD, C_RESET);
    for (size_t i = 0; i < sizeof(BLOCKS) / sizeof(BLOCKS[0]); ++i)
        printf(" %s%s%s %s\n", C_CYAN, BLOCKS[i][0], C_RESET, BLOCKS[i][1]);
    printf("================================================================================\n");
}

static void print_price_list(void) {
    printf("  AMMO30           = %4dc / thung %d vien dan 30mm (Dam %d)\n", COST_AMMO30_BOX, AMMO30_PER_BOX, DAM_CANNON30);
    printf("  LASER            = %4dc / 1 khau phao laze (Dam %d, moi khau them +%d)\n", COST_LASER_CANNON, DAM_LASER,
           DAM_LASER_EXTRA);
    printf("  POWER            = %4dc / bo nguon laze %d lan ban\n", COST_LASER_POWER, LASER_SHOTS_PER_POWER);
    printf("  MISSILE          = %4dc / 1 qua ten lua (Dam %d, toi da %d)\n", COST_MISSILE, DAM_MISSILE, SHIP_MAX_MISSILES);
    printf("  ARMOR_BASIC      = %4dc / +%d Armor (toi da %d lop)\n", COST_ARMOR_BASIC, ARMOR_BASIC_VAL,
           SHIP_MAX_ARMOR_LAYERS);
    printf("  ARMOR_REINFORCED = %4dc / +%d Armor (toi da %d lop)\n", COST_ARMOR_REINFORCED, ARMOR_REINFORCED_VAL,
           SHIP_MAX_ARMOR_LAYERS);
}

/* Cac muc gui dung mot lenh. Muc khong co o day duoc xu ly rieng trong run_choice(). */
static const struct {
    const char *command;
    const char *ask[2];     /* Loi nhac cho tung tham so, NULL neu khong co */
    int optional;           /* Cho phep de trong */
    int in_turn;            /* Gui kem so luot */
} ENTRIES[CHOICE_MAX + 1] = {
    [1]  = { .command = "REGISTER", .ask = { "Username: ", "Password: " } },
    [2]  = { .command = "LOGIN", .ask = { "Username: ", "Password: " } },
    [3]  = { .command = "LOGOUT" },
    [4]  = { .command = "STATUS" },
    [5]  = { .command = "TEAM_CREATE", .ask = { "Ten doi muon tao: " } },
    [6]  = { .command = "TEAM_LIST" },
    [7]  = { .command = "TEAM_INFO" },
    [8]  = { .command = "TEAM_INVITE", .ask = { "Username muon moi: " } },
    [9]  = { .command = "TEAM_ACCEPT_INVITE", .ask = { "Ten doi muon chap nhan loi moi: " } },
    [10] = { .command = "TEAM_REQUEST", .ask = { "Ten doi muon xin gia nhap: " } },
    [11] = { .command = "TEAM_APPROVE", .ask = { "Username can phe duyet: " } },
    [12] = { .command = "TEAM_KICK", .ask = { "Username can xoa khoi doi: " } },
    [13] = { .command = "TEAM_LEAVE" },
    [14] = { .command = "CHEST_OPEN", .ask = { "Chon loai ruong (BRONZE=150c / SILVER=500c / GOLD=2000c): " } },
    [15] = { .command = "SHOP_BUY", .ask = { "Vat pham: " } },
    [16] = { .command = "SHIP_REPAIR", .ask = { "So diem HP muon sua (1 coin / 1 HP): " } },
    [17] = { .command = "CHALLENGE_SEND", .ask = { "Ten doi muon thach dau: " } },
    [18] = { .command = "CHALLENGE_ACCEPT", .ask = { "Ten doi da gui thach dau: " } },
    [19] = { .command = "CHALLENGE_DECLINE", .ask = { "Ten doi muon tu choi: " } },
    [20] = { .command = "BATTLE_STATUS" },
    [21] = { .command = "ATTACK", .ask = { "Username muc tieu: ", "Vu khi (CANNON30 / LASER / MISSILE): " }, .in_turn = 1 },
    [22] = { .command = "BATTLE_SURRENDER" },
    [24] = { .command = "BATTLE_PASS", .in_turn = 1 },
    [25] = { .command = "TEAM_READY 1" },
    [26] = { .command = "TEAM_READY 0" },
    [27] = { .command = "DEFEND", .in_turn = 1 },
    [28] = { .command = "BATTLE_LOG" },
    [29] = { .command = "REMATCH" },
    [30] = { .command = "FIRE", .ask = { "Ma ban = vu khi C/L/M + vi tri tau doi phuong trong menu 20 (vi du L1): " },
             .in_turn = 1 },
    [31] = { .command = "STATS", .ask = { "Phi cong (de trong: chinh ban): " }, .optional = 1 },
    [32] = { .command = "LEADERBOARD", .optional = 1,
             .ask = { "Xep theo WINS / RATE / DAMAGE / 1V1 / 2V2 / 3V3 (de trong: WINS): " } },
    [33] = { .command = "HISTORY 10", .ask = { "Phi cong (de trong: chinh ban, *: moi tran): " }, .optional = 1 },
};

/*
 * Hoi cac tham so roi ghep thanh lenh. Tra ve 1 neu co lenh de gui, 0 neu bo qua, -1 neu het dau vao.
 *
 * So luot duoc chot ngay khi chon muc, neu luc do la luot cua minh: go cham den het gio thi server tu choi lenh thay vi
 * de no roi vao luot sau. Chuan bi san trong luot cua doi phuong thi khong bi rang buoc nhu vay.
 */
static int build_command(int choice, char *command, size_t size) {
    const unsigned my_turn = session.my_turn ? session.turn : 0;
    size_t used = (size_t)snprintf(command, size, "%s", ENTRIES[choice].command);
    for (int i = 0; i < 2 && ENTRIES[choice].ask[i]; ++i) {
        char value[128];
        if (ENTRIES[choice].optional) {
            if (!console_read(ENTRIES[choice].ask[i], value, sizeof(value))) return -1;
        } else {
            int ok = console_token(ENTRIES[choice].ask[i], value, sizeof(value));
            if (ok <= 0) return ok;
        }
        used += (size_t)snprintf(command + used, size - used, " %s", value);
    }
    const unsigned turn = my_turn ? my_turn : session.turn;
    if (ENTRIES[choice].in_turn && turn) snprintf(command + used, size - used, " %u", turn);
    return 1;
}

/*
 * Ruong kho bau: hoi dap an cho toi khi server cham xong cau hoi dang mo. Cau hoi gan voi ket noi, nen mat khi noi lai.
 * Tra ve 0 neu het dau vao.
 */
static int answer_quiz(const char *question) {
    char tier[16], reward[16], answer[256], command[BUFF_SIZE], reply[MAX_RESPONSE_LEN];
    int text = 0;
    if (sscanf(question, "200 QUESTION|%15[^|]|%15[^|]|%n", tier, reward, &text) == 2 && text)
        printf("%s-> Ruong %s (+%s coin)%s\n   Cau hoi: %s%s%s\n", C_GREEN, tier, reward, C_RESET, C_BOLD,
               question + text, C_RESET);
    else print_reply(question);
    const unsigned connection = session.connection;
    do {
        if (!console_read("Nhap cau tra loi cua ban: ", answer, sizeof(answer))) return 0;
        if (session.connection != connection || !session.online) {
            print_error("Cau hoi nay da bi huy vi mat ket noi. Hay mo ruong khac.");
            return 1;
        }
        snprintf(command, sizeof(command), "CHEST_ANSWER %s", answer);
        if (!session_ask(command, reply, sizeof(reply))) return 1;
        print_reply(reply);
    } while (reply[0] != '2');
    return 1;
}

/* Tra ve 0 neu het dau vao */
static int run_choice(int choice) {
    char command[BUFF_SIZE], reply[MAX_RESPONSE_LEN], confirm[16];
    if (choice == CHOICE_NOTICES) {
        if (session.notices) printf("[*] %d thong bao moi da hien o phia tren.\n", session.notices);
        else printf("[*] Khong co thong bao moi.\n");
        session.notices = 0;
        return 1;
    }
    if (choice == CHOICE_DECODER) {
        decoder_menu(g_ip, g_port);
        return 1;
    }
    if (open_service(choice)) return 1;

    if (choice == CHOICE_SHOP) print_price_list();
    if (choice == CHOICE_SURRENDER) {
        int ok = console_token("Xac nhan DAU HANG? Doi phuong se thang ngay (go YES de xac nhan): ", confirm,
                               sizeof(confirm));
        if (ok < 0) return 0;
        if (!ok || strcasecmp(confirm, "YES") != 0) {
            printf("[*] Da huy lenh dau hang.\n");
            return 1;
        }
    }
    int built = build_command(choice, command, sizeof(command));
    if (built <= 0) return built == 0;
    if (!session_ask(command, reply, sizeof(reply))) return 1;
    if (choice == CHOICE_CHEST && strncmp(reply, "200 QUESTION|", 13) == 0) return answer_quiz(reply);
    show_reply(reply);
    return 1;
}

static void play(void) {
    char input[64], prompt[64];
    snprintf(prompt, sizeof(prompt), "Chon chuc nang [0-%d] (Enter: xem menu): ", CHOICE_MAX);

    print_menu();
    while (1) {
        session_serve();        /* Thong bao den cung phan hoi vua roi phai nam tren dong trang thai */
        print_status();
        if (!console_read(prompt, input, sizeof(input))) return;

        long choice = 0;
        input[strcspn(input, " \t")] = '\0';
        if (!input[0]) {
            print_menu();
            continue;
        }
        if (!parse_number(input, 0, CHOICE_MAX, &choice)) {     /* Go sai khong duoc lam mat tran dang dau */
            print_error("Vui long nhap so nguyen tu 0 den %d.", CHOICE_MAX);
            continue;
        }
        if (choice == CHOICE_QUIT) {
            if (session_give_up()) continue;
            return;
        }
        if (!run_choice((int)choice)) return;
    }
}

/* === KHOI DONG === */

static int usage(const char *program) {
    fprintf(stderr, "Cu phap khoi dong: %s Host Port_Number\n"
                    "                   %s --find [cong_BEACON]\n"
                    "                   %s --service PORTAL|OBSERVER|VAULT|BEACON|ARCHIVE Host Port_Number\n"
                    "Vi du: %s 127.0.0.1 5500\n", program, program, program, program);
    return 1;
}

int main(int argc, char *argv[]) {
    char found[256];
    const char *host = found;
    long port = 0, beacon_port = BEACON_PORT;
    size_t service = SERVICE_COUNT;
    const int find = argc >= 2 && strcmp(argv[1], "--find") == 0;
    if (find) {
        if (argc > 3 || (argc == 3 && !parse_number(argv[2], 1, 65535, &beacon_port))) return usage(argv[0]);
    } else {
        const int alone = argc == 5 && strcmp(argv[1], "--service") == 0;
        if ((argc != 3 && !alone) || !parse_number(argv[argc - 1], 1, 65535, &port)) return usage(argv[0]);
        for (size_t i = 0; alone && i < SERVICE_COUNT; ++i) if (strcasecmp(argv[2], SERVICES[i].name) == 0) service = i;
        if (alone && service == SERVICE_COUNT) return usage(argv[0]);
        host = argv[argc - 2];
    }

    init_sockets();
#ifndef _WIN32
    signal(SIGPIPE, SIG_IGN);
#endif
    console_start();
    if (find) {
        int game_port = 0;
        if (!beacon_find((int)beacon_port, found, sizeof(found), &game_port)) {
            fprintf(stderr, "Khong co server nao duoc chon. Neu biet dia chi, hay chay: %s Host Port_Number\n", argv[0]);
            return 1;
        }
        port = game_port;
    }
    if (!resolve_host(host, &g_ip)) {
        fprintf(stderr, "Khong tim thay may chu: %s\n", host);
        return 1;
    }
    char address[INET_ADDRSTRLEN];
    snprintf(address, sizeof(address), "%s", inet_ntoa(g_ip));
    g_port = (int)port;
    if (service < SERVICE_COUNT) {
        const ServiceContext ctx = { .host = address, .port = g_port, .user = "" };
        SERVICES[service].menu(&ctx);
        return 0;
    }

    printf("[*] Dang ket noi toi Server %s:%d...\n", address, g_port);
    fflush(stdout);
    if (!session_open(g_ip, g_port)) {
        fprintf(stderr, "Ket noi that bai.\n");
        return 1;
    }
    console_background(session_serve);
    play();
    session_quit();
    return 0;
}
