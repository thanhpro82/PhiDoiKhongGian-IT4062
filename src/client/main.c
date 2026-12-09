/*
 * IT4062 - Lap trinh mang - Project De tai 18: "Phi doi khong gian"
 * TCP Client CLI tuong tac theo menu
 * Sinh vien: Nguyen Tuan Thanh - MSSV: 20235833
 */

#include "compat.h"
#include "protocol.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

enum {
    MENU_MAX_CHOICE = 21,
    MAX_INVALID_CHOICES = 3
};

static void trim_newline(char *s) {
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\r' || s[len - 1] == '\n')) {
        s[len - 1] = '\0';
        len--;
    }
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

/* Doc cac thong bao day (210) dang cho trong socket ma khong chan */
static void drain_notifications(socket_t sock) {
    struct pollfd pfd;
    pfd.fd = sock;
    pfd.events = POLLIN;
    pfd.revents = 0;

    while (poll(&pfd, 1, 0) > 0 && (pfd.revents & POLLIN)) {
        char line[BUFF_SIZE];
        if (!recv_line(sock, line, sizeof(line))) break;
        printf("[THONG BAO] %s\n", line);
        pfd.revents = 0;
    }
}

/* Gui lenh va nhan phan hoi chinh (tu dong in ra cac dong 210 chen ngang neu co) */
static int request_command(socket_t sock, const char *cmd, char *resp, size_t resp_size) {
    drain_notifications(sock);
    if (!send_line(sock, cmd)) return 0;

    while (1) {
        if (!recv_line(sock, resp, resp_size)) return 0;
        if (strncmp(resp, "210 ", 4) == 0) {
            printf("[THONG BAO] %s\n", resp);
            continue;
        }
        return 1;
    }
}

static void print_menu(void) {
    printf("\n=================== PHI DOI KHONG GIAN ===================\n");
    printf(" [TAI KHOAN]   1. Dang ky       2. Dang nhap     3. Dang xuat\n");
    printf("               4. Xem trang thai tau (STATUS)\n");
    printf(" [DOI CHOI]    5. Tao doi       6. DS cac doi    7. Thong tin doi\n");
    printf("               8. Moi vao doi   9. Nhan loi moi 10. Xin vao doi\n");
    printf("              11. Duyet vao doi 12. Kick thanh vien 13. Roi doi\n");
    printf(" [KHO BAU]    14. Mo ruong tra loi cau hoi (Dong/Bac/Vang)\n");
    printf(" [CUA HANG]   15. Mua trang bi  16. Sua chua tau (1 coin/HP)\n");
    printf(" [CHIEN DAU]  17. Thach dau doi 18. Nhan thach dau\n");
    printf("              19. Xem tran dau  20. Tan cong (ATTACK)\n");
    printf("              21. Kiem tra thong bao   0. Thoat\n");
    printf("==========================================================\n");
    printf("Chon chuc nang [0-%d]: ", MENU_MAX_CHOICE);
    fflush(stdout);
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

    socket_t sock = socket(AF_INET, SOCK_STREAM, 0);
    if (!IS_VALIDSOCKET(sock)) {
        perror("socket failed");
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
        perror("Ket noi that bai");
        close_socket(sock);
        cleanup_sockets();
        return 1;
    }

    char resp[BUFF_SIZE];
    if (recv_line(sock, resp, sizeof(resp))) {
        printf("[Server] %s\n", resp);
    }

    char choice_buf[64];
    char cmd[BUFF_SIZE];
    char a1[128], a2[128];
    int invalid_choices = 0;

    while (1) {
        drain_notifications(sock);
        print_menu();

        if (!fgets(choice_buf, sizeof(choice_buf), stdin)) break;
        int choice = -1;
        if (strchr(choice_buf, '\n') || feof(stdin)) {
            choice = parse_menu_choice(choice_buf);
        } else {
            /* Discard the rest of a long line so it counts as one attempt. */
            int ch;
            while ((ch = getchar()) != '\n' && ch != EOF) {}
        }

        if (choice < 0) {
            ++invalid_choices;
            printf("[!] Please enter a whole number from 0 to %d (%d/%d invalid attempts).\n",
                   MENU_MAX_CHOICE, invalid_choices, MAX_INVALID_CHOICES);
            if (invalid_choices == MAX_INVALID_CHOICES) {
                printf("[!] Disconnecting after %d invalid choices in a row.\n", MAX_INVALID_CHOICES);
                break;
            }
            continue;
        }
        invalid_choices = 0;

        if (choice == 0) {
            request_command(sock, "QUIT", resp, sizeof(resp));
            printf("-> %s\n", resp);
            break;
        } else if (choice == 1) {
            printf("Username: "); fgets(a1, sizeof(a1), stdin); trim_newline(a1);
            printf("Password: "); fgets(a2, sizeof(a2), stdin); trim_newline(a2);
            snprintf(cmd, sizeof(cmd), "REGISTER %s %s", a1, a2);
        } else if (choice == 2) {
            printf("Username: "); fgets(a1, sizeof(a1), stdin); trim_newline(a1);
            printf("Password: "); fgets(a2, sizeof(a2), stdin); trim_newline(a2);
            snprintf(cmd, sizeof(cmd), "LOGIN %s %s", a1, a2);
        } else if (choice == 3) {
            snprintf(cmd, sizeof(cmd), "LOGOUT");
        } else if (choice == 4) {
            snprintf(cmd, sizeof(cmd), "STATUS");
        } else if (choice == 5) {
            printf("Ten doi muon tao: "); fgets(a1, sizeof(a1), stdin); trim_newline(a1);
            snprintf(cmd, sizeof(cmd), "TEAM_CREATE %s", a1);
        } else if (choice == 6) {
            snprintf(cmd, sizeof(cmd), "TEAM_LIST");
        } else if (choice == 7) {
            snprintf(cmd, sizeof(cmd), "TEAM_INFO");
        } else if (choice == 8) {
            printf("Username muon moi: "); fgets(a1, sizeof(a1), stdin); trim_newline(a1);
            snprintf(cmd, sizeof(cmd), "TEAM_INVITE %s", a1);
        } else if (choice == 9) {
            printf("Ten doi muon chap nhan loi moi: "); fgets(a1, sizeof(a1), stdin); trim_newline(a1);
            snprintf(cmd, sizeof(cmd), "TEAM_ACCEPT_INVITE %s", a1);
        } else if (choice == 10) {
            printf("Ten doi muon xin gia nhap: "); fgets(a1, sizeof(a1), stdin); trim_newline(a1);
            snprintf(cmd, sizeof(cmd), "TEAM_REQUEST %s", a1);
        } else if (choice == 11) {
            printf("Username can phe duyet: "); fgets(a1, sizeof(a1), stdin); trim_newline(a1);
            snprintf(cmd, sizeof(cmd), "TEAM_APPROVE %s", a1);
        } else if (choice == 12) {
            printf("Username can xoa khoi doi: "); fgets(a1, sizeof(a1), stdin); trim_newline(a1);
            snprintf(cmd, sizeof(cmd), "TEAM_KICK %s", a1);
        } else if (choice == 13) {
            snprintf(cmd, sizeof(cmd), "TEAM_LEAVE");
        } else if (choice == 14) {
            printf("Chon loai ruong (BRONZE=100c / SILVER=500c / GOLD=2000c): ");
            fgets(a1, sizeof(a1), stdin); trim_newline(a1);
            snprintf(cmd, sizeof(cmd), "CHEST_OPEN %s", a1);
            if (!request_command(sock, cmd, resp, sizeof(resp))) {
                printf("[!] Mat ket noi voi server!\n");
                break;
            }
            printf("-> %s\n", resp);
            if (strncmp(resp, "200 QUESTION|", 13) == 0) {
                printf("Nhap cau tra loi cua ban: ");
                fgets(a2, sizeof(a2), stdin); trim_newline(a2);
                snprintf(cmd, sizeof(cmd), "CHEST_ANSWER %s", a2);
            } else {
                continue;
            }
        } else if (choice == 15) {
            printf("Vat pham (AMMO30=100c | LASER=1000c | POWER=100c | MISSILE=2000c | ARMOR_BASIC=1000c | ARMOR_REINFORCED=2000c): ");
            fgets(a1, sizeof(a1), stdin); trim_newline(a1);
            snprintf(cmd, sizeof(cmd), "SHOP_BUY %s", a1);
        } else if (choice == 16) {
            printf("So diem HP muon sua (1 coin / 1 HP): ");
            fgets(a1, sizeof(a1), stdin); trim_newline(a1);
            snprintf(cmd, sizeof(cmd), "SHIP_REPAIR %s", a1);
        } else if (choice == 17) {
            printf("Ten doi muon thach dau: "); fgets(a1, sizeof(a1), stdin); trim_newline(a1);
            snprintf(cmd, sizeof(cmd), "CHALLENGE_SEND %s", a1);
        } else if (choice == 18) {
            printf("Ten doi da gui thach dau: "); fgets(a1, sizeof(a1), stdin); trim_newline(a1);
            snprintf(cmd, sizeof(cmd), "CHALLENGE_ACCEPT %s", a1);
        } else if (choice == 19) {
            snprintf(cmd, sizeof(cmd), "BATTLE_STATUS");
        } else if (choice == 20) {
            printf("Username muc tieu: "); fgets(a1, sizeof(a1), stdin); trim_newline(a1);
            printf("Vu khi (CANNON30 / LASER / MISSILE): "); fgets(a2, sizeof(a2), stdin); trim_newline(a2);
            snprintf(cmd, sizeof(cmd), "ATTACK %s %s", a1, a2);
        } else {
            drain_notifications(sock);
            printf("[*] Da kiem tra thong bao.\n");
            continue;
        }

        if (!request_command(sock, cmd, resp, sizeof(resp))) {
            printf("[!] Mat ket noi voi server!\n");
            break;
        }
        printf("-> %s\n", resp);
    }

    close_socket(sock);
    cleanup_sockets();
    return 0;
}
