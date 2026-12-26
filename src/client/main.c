/*
 * IT4062 - Lap trinh mang - Project De tai 18: "Phi doi khong gian"
 * TCP Client CLI tuong tac theo menu
 *
 * - Gui lenh dang dong van ban (ket thuc bang '\n') theo docs/PROTOCOL.md
 * - Thong bao day (210) tu Server duoc in ra:
 *     + Linux/macOS (terminal): ngay lap tuc khi dang cho chon menu (poll stdin + socket)
 *     + Windows: truoc moi lan hien menu / sau moi lenh, hoac chon "Kiem tra thong bao"
 */

#include "compat.h"
#include "protocol.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#ifdef _WIN32
    #include <io.h>
    #define stdin_is_tty() _isatty(_fileno(stdin))
    #define stdout_is_tty() _isatty(_fileno(stdout))
#else
    #include <termios.h>
    #define stdin_is_tty() isatty(STDIN_FILENO)
    #define stdout_is_tty() isatty(STDOUT_FILENO)
#endif

/* In loi socket: Winsock bao loi qua WSAGetLastError() chu khong qua errno */
static void socket_perror(const char *what) {
#ifdef _WIN32
    fprintf(stderr, "%s: loi Winsock %d\n", what, WSAGetLastError());
#else
    perror(what);
#endif
}

enum {
    MENU_CHOICE_NOTIFY = 23,
    MENU_MAX_CHOICE = 26,
    MAX_INVALID_CHOICES = 3
};

/* === MAU SAC (ANSI) - chi bat khi stdout la terminal va khong dat NO_COLOR === */
static int g_color = 0;
#define C_RESET  (g_color ? "\033[0m"  : "")
#define C_GREEN  (g_color ? "\033[32m" : "")
#define C_RED    (g_color ? "\033[31m" : "")
#define C_YELLOW (g_color ? "\033[33m" : "")
#define C_CYAN   (g_color ? "\033[36m" : "")
#define C_BOLD   (g_color ? "\033[1m"  : "")

static char g_user[NAME_LEN] = "";

static void init_color(void) {
    if (getenv("NO_COLOR") || !stdout_is_tty()) return;
#ifdef _WIN32
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (out == INVALID_HANDLE_VALUE || !GetConsoleMode(out, &mode)) return;
    if (!SetConsoleMode(out, mode | 0x0004 /* ENABLE_VIRTUAL_TERMINAL_PROCESSING */)) return;
#endif
    g_color = 1;
}

/* === NHAP LIEU === */

static void trim_newline(char *s) {
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\r' || s[len - 1] == '\n')) {
        s[len - 1] = '\0';
        len--;
    }
}

/* Doc 1 dong tu stdin (bo phan thua neu qua dai). Tra ve 0 khi gap EOF. */
static int read_line(const char *label, char *buf, size_t size) {
    if (label) {
        printf("%s", label);
        fflush(stdout);
    }
    if (!fgets(buf, (int)size, stdin)) {
        buf[0] = '\0';
        return 0;
    }
    if (!strchr(buf, '\n')) {
        int ch;
        while ((ch = getchar()) != '\n' && ch != EOF) {}
    }
    trim_newline(buf);
    return 1;
}

/* Doc 1 tham so dang "1 tu" (khong rong, khong chua khoang trang). Tra ve -1 khi EOF. */
static int read_token(const char *label, char *buf, size_t size) {
    if (!read_line(label, buf, size)) return -1;
    char *start = buf;
    while (isspace((unsigned char)*start)) ++start;
    size_t len = strlen(start);
    while (len > 0 && isspace((unsigned char)start[len - 1])) start[--len] = '\0';
    memmove(buf, start, len + 1);

    if (len == 0) {
        printf("%s[!] Khong duoc de trong.%s\n", C_RED, C_RESET);
        return 0;
    }
    for (size_t i = 0; i < len; ++i) {
        if (isspace((unsigned char)buf[i])) {
            printf("%s[!] Gia tri khong duoc chua khoang trang.%s\n", C_RED, C_RESET);
            return 0;
        }
    }
    return 1;
}

static int parse_menu_choice(const char *input) {
    char *end;
    errno = 0;
    long choice = strtol(input, &end, 10);
    if (end == input || errno == ERANGE || choice < 0 || choice > MENU_MAX_CHOICE) {
        return -1;
    }

    while (isspace((unsigned char)*end)) ++end;
    return *end == '\0' ? (int)choice : -1;
}

/* === MANG === */

static int send_line(socket_t sock, const char *line) {
    char buf[BUFF_SIZE];
    snprintf(buf, sizeof(buf), "%s\n", line);
    int len = (int)strlen(buf);
    int total = 0;
    while (total < len) {
        int s = send(sock, buf + total, len - total, 0);
        if (s <= 0) return 0;
        total += s;
    }
    return 1;
}

static int recv_line(socket_t sock, char *out, size_t max_len) {
    size_t idx = 0;
    while (idx < max_len - 1) {
        char c;
        int r = recv(sock, &c, 1, 0);
        if (r <= 0) {
            if (idx == 0) return 0;
            break;
        }
        if (c == '\n') break;
        if (c != '\r') out[idx++] = c;
    }
    out[idx] = '\0';
    return 1;
}

/* === HIEN THI === */

/* In 1 dong theo dang "<code> A | B | C": moi phan tren 1 dong cho de doc */
static void print_segments(const char *prefix, const char *color, const char *line) {
    const char *seg = line;
    const char *sep;
    int first = 1;
    while ((sep = strstr(seg, " | ")) != NULL) {
        if (first) {
            printf("%s%s%.*s%s\n", color, prefix, (int)(sep - seg), seg, C_RESET);
        } else {
            printf("      %.*s\n", (int)(sep - seg), seg);
        }
        first = 0;
        seg = sep + 3;
    }
    if (first) {
        printf("%s%s%s%s\n", color, prefix, seg, C_RESET);
    } else {
        printf("      %s\n", seg);
    }
}

static void print_response(const char *resp) {
    const char *color = (resp[0] == '2') ? C_GREEN
                      : (resp[0] == '4' || resp[0] == '5') ? C_RED : "";
    print_segments("-> ", color, resp);
}

static void print_notification(const char *line) {
    /* Loai su kien nam ngay sau ma 210 (khong do theo ten doi / ten phi cong) */
    if (strncmp(line, "210 BATTLE_END ", 15) == 0) {
        printf("%s%s*************************************************%s\n", C_BOLD, C_YELLOW, C_RESET);
        print_segments("[KET THUC TRAN] ", C_YELLOW, line);
        printf("%s%s*************************************************%s\n", C_BOLD, C_YELLOW, C_RESET);
    } else if (strncmp(line, "210 BATTLE", 10) == 0) {
        print_segments("[CHIEN DAU] ", C_YELLOW, line);
    } else {
        print_segments("[THONG BAO] ", C_CYAN, line);
    }
}

/*
 * Doc va in cac thong bao day (210) dang cho trong socket ma khong chan.
 * Tra ve so dong da in, hoac -1 neu Server da dong ket noi.
 */
static int drain_notifications(socket_t sock) {
    int printed = 0;
    struct pollfd pfd;
    pfd.fd = sock;
    pfd.events = POLLIN;
    pfd.revents = 0;

    while (poll(&pfd, 1, 0) > 0) {
        if (pfd.revents & (POLLERR | POLLNVAL)) return -1;
        if (!(pfd.revents & (POLLIN | POLLHUP))) break;
        char line[MAX_RESPONSE_LEN];
        if (!recv_line(sock, line, sizeof(line))) return -1;
        if (printed == 0) printf("\n");
        if (strncmp(line, "210 ", 4) == 0) {
            print_notification(line);
        } else {
            print_response(line);
        }
        printed++;
        pfd.revents = 0;
    }
    return printed;
}

/*
 * Cho nguoi dung nhap lua chon menu. Tren terminal POSIX, dong thoi theo doi socket de
 * in thong bao 210 ngay khi den. Tra ve 1 khi stdin co du lieu, 0 neu mat ket noi Server.
 */
static int wait_for_user(socket_t sock, const char *prompt) {
#ifndef _WIN32
    if (stdin_is_tty()) {
        while (1) {
            struct pollfd p[2];
            p[0].fd = STDIN_FILENO; p[0].events = POLLIN; p[0].revents = 0;
            p[1].fd = sock;         p[1].events = POLLIN; p[1].revents = 0;
            if (poll(p, 2, -1) < 0) {
                if (errno == EINTR) continue;
                return 1;
            }
            if (p[0].revents) return 1;
            if (p[1].revents) {
                if (drain_notifications(sock) < 0) return 0;
                /* Phan nguoi dung dang go do bi thong bao che mat -> xoa de tranh chay nham lenh */
                tcflush(STDIN_FILENO, TCIFLUSH);
                printf("(Neu ban dang nhap do, hay nhap lai.)\n%s", prompt);
                fflush(stdout);
            }
        }
    }
#else
    (void)sock;
    (void)prompt;
#endif
    return 1;
}

/* Gui lenh va nhan phan hoi chinh (tu dong in ra cac dong 210 chen ngang neu co) */
static int request_command(socket_t sock, const char *cmd, char *resp, size_t resp_size) {
    if (drain_notifications(sock) < 0) return 0;
    if (!send_line(sock, cmd)) return 0;

    while (1) {
        if (!recv_line(sock, resp, resp_size)) return 0;
        if (strncmp(resp, "210 ", 4) == 0) {
            print_notification(resp);
            continue;
        }
        return 1;
    }
}

static void print_menu(void) {
    printf("\n%s=================== PHI DOI KHONG GIAN ===================%s\n", C_BOLD, C_RESET);
    if (g_user[0]) {
        printf(" Phi cong: %s%s%s\n", C_GREEN, g_user, C_RESET);
    } else {
        printf(" Chua dang nhap\n");
    }
    printf(" [TAI KHOAN]   1. Dang ky        2. Dang nhap      3. Dang xuat\n");
    printf("               4. Xem trang thai tau (STATUS)\n");
    printf(" [DOI CHOI]    5. Tao doi        6. DS cac doi     7. Thong tin doi\n");
    printf("               8. Moi vao doi    9. Nhan loi moi  10. Xin vao doi\n");
    printf("              11. Duyet vao doi 12. Kick thanh vien 13. Roi doi\n");
    printf(" [KHO BAU]    14. Mo ruong tra loi cau hoi (Dong/Bac/Vang)\n");
    printf(" [CUA HANG]   15. Mua trang bi  16. Sua chua tau (1 coin/HP)\n");
    printf(" [CHIEN DAU]  17. Thach dau doi 18. Nhan thach dau 19. Tu choi thach dau\n");
    printf("              20. Xem tran dau  21. Tan cong (ATTACK) 22. Dau hang\n");
    printf("              24. Bo qua luot (BATTLE_PASS)\n");
    printf("              25. San sang     26. Chua san sang\n");
    printf(" [KHAC]       23. Kiem tra thong bao    0. Thoat\n");
    printf("==========================================================\n");
}

/* Cap nhat ten phi cong dang dang nhap dua theo lenh vua gui & phan hoi */
static void track_login_state(const char *cmd, const char *resp) {
    if (strncmp(resp, "200 ", 4) != 0) return;
    if (strncmp(cmd, "LOGIN ", 6) == 0) {
        sscanf(cmd + 6, "%31s", g_user);
    } else if (strcmp(cmd, "LOGOUT") == 0) {
        g_user[0] = '\0';
    }
}

/* Xay dung lenh tu lua chon menu. Tra ve 1 neu co lenh can gui, 0 neu bo qua, -1 neu EOF. */
static int build_command(int choice, char *cmd, size_t size) {
    char a1[128], a2[128];
    int ok;

#define TOKEN(label, buf) do { ok = read_token(label, buf, sizeof(buf)); if (ok <= 0) return ok; } while (0)

    switch (choice) {
        case 1:
            TOKEN("Username: ", a1);
            TOKEN("Password: ", a2);
            snprintf(cmd, size, "REGISTER %s %s", a1, a2);
            return 1;
        case 2:
            TOKEN("Username: ", a1);
            TOKEN("Password: ", a2);
            snprintf(cmd, size, "LOGIN %s %s", a1, a2);
            return 1;
        case 3:  snprintf(cmd, size, "LOGOUT"); return 1;
        case 4:  snprintf(cmd, size, "STATUS"); return 1;
        case 5:
            TOKEN("Ten doi muon tao: ", a1);
            snprintf(cmd, size, "TEAM_CREATE %s", a1);
            return 1;
        case 6:  snprintf(cmd, size, "TEAM_LIST"); return 1;
        case 7:  snprintf(cmd, size, "TEAM_INFO"); return 1;
        case 8:
            TOKEN("Username muon moi: ", a1);
            snprintf(cmd, size, "TEAM_INVITE %s", a1);
            return 1;
        case 9:
            TOKEN("Ten doi muon chap nhan loi moi: ", a1);
            snprintf(cmd, size, "TEAM_ACCEPT_INVITE %s", a1);
            return 1;
        case 10:
            TOKEN("Ten doi muon xin gia nhap: ", a1);
            snprintf(cmd, size, "TEAM_REQUEST %s", a1);
            return 1;
        case 11:
            TOKEN("Username can phe duyet: ", a1);
            snprintf(cmd, size, "TEAM_APPROVE %s", a1);
            return 1;
        case 12:
            TOKEN("Username can xoa khoi doi: ", a1);
            snprintf(cmd, size, "TEAM_KICK %s", a1);
            return 1;
        case 13: snprintf(cmd, size, "TEAM_LEAVE"); return 1;
        case 14:
            TOKEN("Chon loai ruong (BRONZE=100c / SILVER=500c / GOLD=2000c): ", a1);
            snprintf(cmd, size, "CHEST_OPEN %s", a1);
            return 1;
        case 15:
            printf("  AMMO30           = 100c  / thung 50 vien dan 30mm\n");
            printf("  LASER            = 1000c / 1 khau phao laze (Dam %d)\n", DAM_LASER);
            printf("  POWER            = 100c  / bo nguon laze 10 lan ban\n");
            printf("  MISSILE          = 2000c / 1 qua ten lua (Dam %d, toi da 4)\n", DAM_MISSILE);
            printf("  ARMOR_BASIC      = 1000c / +500 Armor (toi da 2 lop)\n");
            printf("  ARMOR_REINFORCED = 2000c / +1500 Armor (toi da 2 lop)\n");
            TOKEN("Vat pham: ", a1);
            snprintf(cmd, size, "SHOP_BUY %s", a1);
            return 1;
        case 16:
            TOKEN("So diem HP muon sua (1 coin / 1 HP): ", a1);
            snprintf(cmd, size, "SHIP_REPAIR %s", a1);
            return 1;
        case 17:
            TOKEN("Ten doi muon thach dau: ", a1);
            snprintf(cmd, size, "CHALLENGE_SEND %s", a1);
            return 1;
        case 18:
            TOKEN("Ten doi da gui thach dau: ", a1);
            snprintf(cmd, size, "CHALLENGE_ACCEPT %s", a1);
            return 1;
        case 19:
            TOKEN("Ten doi muon tu choi: ", a1);
            snprintf(cmd, size, "CHALLENGE_DECLINE %s", a1);
            return 1;
        case 20: snprintf(cmd, size, "BATTLE_STATUS"); return 1;
        case 21:
            TOKEN("Username muc tieu: ", a1);
            TOKEN("Vu khi (CANNON30 / LASER / MISSILE): ", a2);
            snprintf(cmd, size, "ATTACK %s %s", a1, a2);
            return 1;
        case 22:
            TOKEN("Xac nhan DAU HANG? Doi phuong se thang ngay (go YES de xac nhan): ", a1);
            if (strcasecmp(a1, "YES") != 0) {
                printf("[*] Da huy lenh dau hang.\n");
                return 0;
            }
            snprintf(cmd, size, "BATTLE_SURRENDER");
            return 1;
        case 25: snprintf(cmd, size, "TEAM_READY 1"); return 1;
        case 26: snprintf(cmd, size, "TEAM_READY 0"); return 1;
        case 24: snprintf(cmd, size, "BATTLE_PASS"); return 1;
        default:
            return 0;
    }
#undef TOKEN
}

int main(int argc, char *argv[]) {
    if (argc != 3) {
        fprintf(stderr, "Cu phap khoi dong: %s IP_Addr Port_Number\n", argv[0]);
        fprintf(stderr, "Vi du: %s 127.0.0.1 5500\n", argv[0]);
        return 1;
    }

    const char *server_ip = argv[1];
    int port = atoi(argv[2]);
    if (port <= 0 || port > 65535) {
        fprintf(stderr, "So hieu cong khong hop le: %s\n", argv[2]);
        return 1;
    }

    init_sockets();
    init_color();

    socket_t sock = socket(AF_INET, SOCK_STREAM, 0);
    if (!IS_VALIDSOCKET(sock)) {
        socket_perror("socket failed");
        cleanup_sockets();
        return 1;
    }

    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port = htons((uint16_t)port);
    unsigned long ip = inet_addr(server_ip);
    if (ip == INADDR_NONE) {
        fprintf(stderr, "Dia chi IP khong hop le: %s\n", server_ip);
        close_socket(sock);
        cleanup_sockets();
        return 1;
    }
    serv_addr.sin_addr.s_addr = ip;

    printf("[*] Dang ket noi toi Server %s:%d...\n", server_ip, port);
    if (connect(sock, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        socket_perror("Ket noi that bai");
        close_socket(sock);
        cleanup_sockets();
        return 1;
    }

    char resp[MAX_RESPONSE_LEN];
    if (recv_line(sock, resp, sizeof(resp))) {
        printf("[Server] %s\n", resp);
    }

    char choice_buf[64];
    char cmd[BUFF_SIZE];
    char prompt[64];
    int invalid_choices = 0;
    int connected = 1;
    snprintf(prompt, sizeof(prompt), "Chon chuc nang [0-%d]: ", MENU_MAX_CHOICE);

    while (connected) {
        if (drain_notifications(sock) < 0) {
            printf("%s[!] Mat ket noi voi server!%s\n", C_RED, C_RESET);
            break;
        }
        print_menu();
        printf("%s", prompt);
        fflush(stdout);

        if (!wait_for_user(sock, prompt)) {
            printf("\n%s[!] Mat ket noi voi server!%s\n", C_RED, C_RESET);
            break;
        }
        if (!fgets(choice_buf, sizeof(choice_buf), stdin)) {
            /* EOF tren stdin: thoat lich su */
            request_command(sock, "QUIT", resp, sizeof(resp));
            break;
        }
        int choice = -1;
        if (strchr(choice_buf, '\n') || feof(stdin)) {
            choice = parse_menu_choice(choice_buf);
        } else {
            /* Bo phan con lai cua dong qua dai, tinh la 1 lan nhap sai */
            int ch;
            while ((ch = getchar()) != '\n' && ch != EOF) {}
        }

        if (choice < 0) {
            ++invalid_choices;
            printf("%s[!] Vui long nhap so nguyen tu 0 den %d (%d/%d lan nhap sai).%s\n",
                   C_RED, MENU_MAX_CHOICE, invalid_choices, MAX_INVALID_CHOICES, C_RESET);
            if (invalid_choices == MAX_INVALID_CHOICES) {
                printf("%s[!] Ngat ket noi sau %d lan nhap sai lien tiep.%s\n",
                       C_RED, MAX_INVALID_CHOICES, C_RESET);
                request_command(sock, "QUIT", resp, sizeof(resp));
                break;
            }
            continue;
        }
        invalid_choices = 0;

        if (choice == 0) {
            if (request_command(sock, "QUIT", resp, sizeof(resp))) print_response(resp);
            break;
        }
        if (choice == MENU_CHOICE_NOTIFY) {
            int n = drain_notifications(sock);
            if (n < 0) {
                printf("%s[!] Mat ket noi voi server!%s\n", C_RED, C_RESET);
                break;
            }
            if (n == 0) printf("[*] Khong co thong bao moi.\n");
            continue;
        }

        int built = build_command(choice, cmd, sizeof(cmd));
        if (built < 0) {
            request_command(sock, "QUIT", resp, sizeof(resp));
            break;
        }
        if (built == 0) continue;

        if (!request_command(sock, cmd, resp, sizeof(resp))) {
            printf("%s[!] Mat ket noi voi server!%s\n", C_RED, C_RESET);
            break;
        }
        track_login_state(cmd, resp);

        /* Ruong kho bau: Server tra ve cau hoi -> hoi dap an va gui CHEST_ANSWER */
        if (choice == 14 && strncmp(resp, "200 QUESTION|", 13) == 0) {
            char tier[16] = "", reward[16] = "";
            const char *q = resp + 13;
            const char *p1 = strchr(q, '|');
            const char *p2 = p1 ? strchr(p1 + 1, '|') : NULL;
            if (p1 && p2) {
                snprintf(tier, sizeof(tier), "%.*s", (int)(p1 - q), q);
                snprintf(reward, sizeof(reward), "%.*s", (int)(p2 - p1 - 1), p1 + 1);
                printf("%s-> Ruong %s (+%s coin)%s\n   Cau hoi: %s%s%s\n",
                       C_GREEN, tier, reward, C_RESET, C_BOLD, p2 + 1, C_RESET);
            } else {
                print_response(resp);
            }

            char answer[256];
            if (!read_line("Nhap cau tra loi cua ban: ", answer, sizeof(answer))) {
                request_command(sock, "QUIT", resp, sizeof(resp));
                break;
            }
            snprintf(cmd, sizeof(cmd), "CHEST_ANSWER %s", answer);
            if (!request_command(sock, cmd, resp, sizeof(resp))) {
                printf("%s[!] Mat ket noi voi server!%s\n", C_RED, C_RESET);
                break;
            }
        }
        print_response(resp);
    }

    close_socket(sock);
    cleanup_sockets();
    return 0;
}
