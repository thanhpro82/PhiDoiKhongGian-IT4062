/*
 * IT4062 - Lap trinh mang - Project De tai 18: "Phi doi khong gian"
 * TCP Server dung poll() (I/O Multiplexing)
 * Sinh vien: Nguyen Tuan Thanh - MSSV: 20235833
 */

#include "compat.h"
#include "protocol.h"
#include "models.h"
#include "auth.h"
#include "team.h"
#include "chest.h"
#include "shop.h"
#include "battle.h"

#include <stdio.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

static GameServer g_server;

/*
 * Tong thoi gian toi da (ms) Server chiu cho 1 client "nhan" du lieu trong 1 vong poll().
 * Client khong doc (hoac doc nho giot) vuot qua ngan sach nay se bi ngat ket noi, nen 1 client
 * xau khong the lam cham nhung nguoi choi khac qua SEND_STALL_BUDGET_MS moi vong lap.
 */
#define SEND_STALL_BUDGET_MS 500

long long now_ms(void) {
#ifdef _WIN32
    return (long long)GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
#endif
}

/*
 * Gui toan bo thong diep toi client. Socket o che do non-blocking: neu bo dem gui day thi cho
 * POLLOUT, nhung tong thoi gian cho cua client trong vong poll() hien tai khong vuot qua
 * SEND_STALL_BUDGET_MS. Het ngan sach hoac loi -> danh dau `closing` de vong lap chinh ngat.
 */
int send_to_client(ClientSession *cli, const char *msg) {
    if (!cli || cli->closing || !IS_VALIDSOCKET(cli->sock)) return 0;
    int len = (int)strlen(msg);
    int total = 0;
    while (total < len) {
        int s = send(cli->sock, msg + total, len - total, 0);
        if (s > 0) {
            total += s;
            continue;
        }
        if (s < 0 && is_wouldblock()) {
            long remaining = SEND_STALL_BUDGET_MS - cli->send_wait_ms;
            if (remaining > 0) {
                struct pollfd pfd;
                pfd.fd = cli->sock;
                pfd.events = POLLOUT;
                pfd.revents = 0;
                long long t0 = now_ms();
                int ready = poll(&pfd, 1, (int)remaining);
                cli->send_wait_ms += (long)(now_ms() - t0);
                if (ready > 0 && (pfd.revents & POLLOUT)) continue;
#ifndef _WIN32
                if (ready < 0 && errno == EINTR) continue;
#endif
            }
            printf("[!] Client %s:%d khong nhan du lieu kip thoi, se ngat ket noi.\n",
                   cli->ip, cli->port);
            fflush(stdout);
        }
        cli->closing = 1;
        return 0;
    }
    return 1;
}

void notify_user(GameServer *gs, const char *username, const char *msg) {
    int uid = auth_find_user(gs, username);
    if (uid < 0) return;
    for (int i = 0; i < gs->client_count; ++i) {
        if (gs->clients[i].user_idx == uid) {
            send_to_client(&gs->clients[i], msg);
            break;
        }
    }
}

void notify_team(GameServer *gs, int team_id, const char *msg) {
    if (team_id < 0 || team_id >= MAX_TEAMS || !gs->teams[team_id].active) return;
    Team *t = &gs->teams[team_id];
    for (int i = 0; i < t->member_count; ++i) {
        notify_user(gs, t->members[i], msg);
    }
}

static int dispatch_command(GameServer *gs, ClientSession *cli, const char *line) {
    char cmd[32] = "";
    char arg1[64] = "";
    char arg2[64] = "";
    int parsed = sscanf(line, "%31s %63s %63s", cmd, arg1, arg2);
    if (parsed <= 0) return 0;
    team_expire(gs);
    battle_tick(gs);

    if (strcasecmp(cmd, "REGISTER") == 0) {
        cmd_register(gs, cli, arg1, arg2);
    } else if (strcasecmp(cmd, "LOGIN") == 0) {
        int was_logged_in = cli->user_idx >= 0;
        cmd_login(gs, cli, arg1, arg2);
        if (!was_logged_in && cli->user_idx >= 0) team_on_player_online(gs, cli->user_idx);
    } else if (strcasecmp(cmd, "SESSION") == 0) {
        cmd_session(gs, cli, NULL);
    } else if (strcasecmp(cmd, "RESUME") == 0) {
        int previous = cli->user_idx;
        cmd_session(gs, cli, arg1);
        if (previous < 0 && cli->user_idx >= 0) team_on_player_online(gs, cli->user_idx);
    } else if (strcasecmp(cmd, "TEAM_READY") == 0) {
        cmd_team_ready(gs, cli, arg1);
    } else if (strcasecmp(cmd, "LOGOUT") == 0) {
        int uid = cli->user_idx;
        cmd_logout(gs, cli);
        if (uid >= 0 && cli->user_idx < 0) {
            team_on_player_offline(gs, uid);
            battle_on_player_offline(gs, uid);
        }
    } else if (strcasecmp(cmd, "STATUS") == 0) {
        cmd_status(gs, cli);
    } else if (strcasecmp(cmd, "TEAM_CREATE") == 0) {
        cmd_team_create(gs, cli, arg1);
    } else if (strcasecmp(cmd, "TEAM_LIST") == 0) {
        if (strcasecmp(arg1, "UI") == 0) cmd_team_directory(gs, cli);
        else cmd_team_list(gs, cli);
    } else if (strcasecmp(cmd, "TEAM_INFO") == 0) {
        cmd_team_info(gs, cli);
    } else if (strcasecmp(cmd, "TEAM_INVITE") == 0) {
        cmd_team_invite(gs, cli, arg1);
    } else if (strcasecmp(cmd, "TEAM_ACCEPT_INVITE") == 0) {
        cmd_team_accept_invite(gs, cli, arg1);
    } else if (strcasecmp(cmd, "TEAM_REQUEST") == 0) {
        cmd_team_request(gs, cli, arg1);
    } else if (strcasecmp(cmd, "TEAM_APPROVE") == 0) {
        cmd_team_approve(gs, cli, arg1);
    } else if (strcasecmp(cmd, "TEAM_KICK") == 0) {
        cmd_team_kick(gs, cli, arg1);
    } else if (strcasecmp(cmd, "TEAM_LEAVE") == 0) {
        cmd_team_leave(gs, cli);
    } else if (strcasecmp(cmd, "CHEST_OPEN") == 0) {
        cmd_chest_open(gs, cli, parsed == 2 ? arg1 : "");
    } else if (strcasecmp(cmd, "CHEST_ANSWER") == 0) {
        /* Lay phan dap an sau lenh CHEST_ANSWER (cho phep co khoang trang) */
        const char *ans = line + strspn(line, " \t");
        ans += strcspn(ans, " \t");
        cmd_chest_answer(gs, cli, ans);
    } else if (strcasecmp(cmd, "SHOP_BUY") == 0) {
        cmd_shop_buy(gs, cli, parsed == 2 ? arg1 : "");
    } else if (strcasecmp(cmd, "SHIP_REPAIR") == 0) {
        char *end;
        errno = 0;
        long hp = strtol(arg1, &end, 10);
        int valid = parsed == 2 && *end == '\0' && errno != ERANGE && hp > 0 && hp <= INT_MAX;
        cmd_ship_repair(gs, cli, valid ? (int)hp : 0);
    } else if (strcasecmp(cmd, "CHALLENGE_SEND") == 0) {
        cmd_challenge_send(gs, cli, arg1);
    } else if (strcasecmp(cmd, "CHALLENGE_ACCEPT") == 0) {
        cmd_challenge_accept(gs, cli, arg1);
    } else if (strcasecmp(cmd, "CHALLENGE_DECLINE") == 0) {
        cmd_challenge_decline(gs, cli, arg1);
    } else if (strcasecmp(cmd, "BATTLE_STATUS") == 0) {
        cmd_battle_status(gs, cli, strcasecmp(arg1, "UI") == 0);
    } else if (strcasecmp(cmd, "ATTACK") == 0) {
        cmd_attack(gs, cli, arg1, arg2);
    } else if (strcasecmp(cmd, "BATTLE_PASS") == 0) {
        cmd_battle_pass(gs, cli);
    } else if (strcasecmp(cmd, "BATTLE_SURRENDER") == 0) {
        cmd_battle_surrender(gs, cli);
    } else if (strcasecmp(cmd, "QUIT") == 0 || strcasecmp(cmd, "EXIT") == 0) {
        if (cli->user_idx >= 0) gs->users[cli->user_idx].token[0] = 0;
        send_to_client(cli, "221 Tam biet phi cong!\n");
        return -1;
    } else {
        send_to_client(cli, "400 Lenh khong hop le! Xem docs/PROTOCOL.md de biet cac lenh ho tro.\n");
    }
    return 0;
}

/*
 * Doc du lieu tu client va xu ly tung dong lenh hoan chinh (ket thuc bang '\n').
 * - Dong dai hon BUFF_SIZE - 2 byte bi bo qua TOAN BO (tra ve 400), khong de phan duoi
 *   cua dong bi hieu nham thanh 1 lenh moi.
 * - Dong chua byte NUL bi tu choi (400) thay vi lam ket phien.
 * Tra ve -1 neu client can bi ngat ket noi (dong ket noi, loi, hoac QUIT).
 */
static int handle_client_read(GameServer *gs, ClientSession *cli) {
    int avail = BUFF_SIZE - cli->recv_len;
    if (avail <= 0) {
        cli->recv_len = 0;
        cli->discarding = 1;
        avail = BUFF_SIZE;
    }

    int r = recv(cli->sock, cli->recv_buf + cli->recv_len, avail, 0);
    if (r == 0) return -1;
    if (r < 0) {
        if (is_wouldblock()) return 0;
        return -1;
    }
    cli->recv_len += r;

    while (cli->recv_len > 0 && !cli->closing) {
        char *nl = memchr(cli->recv_buf, '\n', (size_t)cli->recv_len);
        if (!nl) {
            if (cli->recv_len >= BUFF_SIZE) {
                /* Bo dem day ma chua gap '\n': bo qua phan con lai cua dong nay */
                if (!cli->discarding) {
                    send_to_client(cli, "400 Dong lenh qua dai!\n");
                }
                cli->discarding = 1;
                cli->recv_len = 0;
            }
            break;
        }

        int line_len = (int)(nl - cli->recv_buf);
        char cmd_line[BUFF_SIZE];
        memcpy(cmd_line, cli->recv_buf, (size_t)line_len);
        cmd_line[line_len] = '\0';
        cli->recv_len -= line_len + 1;
        memmove(cli->recv_buf, nl + 1, (size_t)cli->recv_len);

        if (cli->discarding) {
            /* Day la phan cuoi cua 1 dong qua dai da bao loi truoc do */
            cli->discarding = 0;
            continue;
        }
        if (line_len > 0 && cmd_line[line_len - 1] == '\r') {
            cmd_line[--line_len] = '\0';
        }
        if (line_len == 0) continue;
        if (memchr(cmd_line, '\0', (size_t)line_len)) {
            send_to_client(cli, "400 Dong lenh chua ky tu khong hop le!\n");
            continue;
        }

        /* Log command names only. LOGIN and REGISTER contain passwords. */
        char verb[32] = "";
        sscanf(cmd_line, "%31s", verb);
        printf("[CMD %s:%d] %s\n", cli->ip, cli->port, verb);
        fflush(stdout);

        if (dispatch_command(gs, cli, cmd_line) < 0) {
            return -1;
        }
    }
    return 0;
}

/* Bat TCP keepalive de phat hien ket noi "chet" (mat mang khong co FIN/RST) */
static void enable_keepalive(socket_t sock) {
    int on = 1;
    setsockopt(sock, SOL_SOCKET, SO_KEEPALIVE, (const char *)&on, sizeof(on));
#ifdef _WIN32
    struct tcp_keepalive ka;
    DWORD returned = 0;
    ka.onoff = 1;
    ka.keepalivetime = 30000;       /* 30s khong co du lieu -> bat dau tham do */
    ka.keepaliveinterval = 5000;    /* tham do moi 5s */
    WSAIoctl(sock, SIO_KEEPALIVE_VALS, &ka, sizeof(ka), NULL, 0, &returned, NULL, NULL);
#else
    #if defined(TCP_KEEPIDLE) && defined(TCP_KEEPINTVL) && defined(TCP_KEEPCNT)
    int idle = 30, intvl = 5, cnt = 3;
    setsockopt(sock, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
    setsockopt(sock, IPPROTO_TCP, TCP_KEEPINTVL, &intvl, sizeof(intvl));
    setsockopt(sock, IPPROTO_TCP, TCP_KEEPCNT, &cnt, sizeof(cnt));
    #endif
#endif
}

/*
 * Ngat ket noi phien thu idx: dong socket, go dang nhap, bao module Doi & Tran dau
 * (chuyen quyen Doi truong / xu thua doi bo cuoc), roi thu gon mang clients[] & fds[].
 */
static void drop_client(int idx, struct pollfd *fds) {
    ClientSession *cli = &g_server.clients[idx];
    printf("[-] Ngat ket noi %s:%d\n", cli->ip, cli->port);
    fflush(stdout);
    close_socket(cli->sock);
    cli->sock = INVALID_SOCK;
    cli->closing = 1;

    int uid = cli->user_idx;
    cli->user_idx = -1;
    cli->active_question_idx = -1;
    if (uid >= 0) {
        User *u = &g_server.users[uid];
        if (u->token[0]) u->recover_until = now_ms() + RECOVERY_MS;
        team_on_player_offline(&g_server, uid);
        battle_on_player_offline(&g_server, uid);
    }

    int last = g_server.client_count - 1;
    if (idx < last) {
        g_server.clients[idx] = g_server.clients[last];
        fds[idx + 1] = fds[last + 1];
    }
    g_server.client_count--;
}

int main(int argc, char *argv[]) {
    int local = argc == 3 && strcmp(argv[2], "--local") == 0;
    if (argc != 2 && !local) {
        fprintf(stderr, "Cu phap khoi dong: %s Port_Number [--local]\n", argv[0]);
        fprintf(stderr, "Vi du: %s 5500\n", argv[0]);
        return 1;
    }

    int port = atoi(argv[1]);
    if (port <= 0 || port > 65535) {
        fprintf(stderr, "So hieu cong khong hop le: %s\n", argv[1]);
        return 1;
    }

    srand((unsigned int)time(NULL));
#ifndef _WIN32
    signal(SIGPIPE, SIG_IGN);
#endif
    init_sockets();

    memset(&g_server, 0, sizeof(g_server));
    int n_users = auth_load_accounts(&g_server);
    if (n_users < 0) {
        fprintf(stderr, "Failed to read or migrate accounts. Server stopped.\n");
        cleanup_sockets();
        return 1;
    }
    int n_qs    = chest_load_questions(&g_server);

    socket_t server_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (!IS_VALIDSOCKET(server_sock)) {
        perror("socket failed");
        cleanup_sockets();
        return 1;
    }

    int opt = 1;
    setsockopt(server_sock, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));

    struct sockaddr_in serv_addr;
    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_addr.s_addr = htonl(local ? INADDR_LOOPBACK : INADDR_ANY);
    serv_addr.sin_port = htons((uint16_t)port);

    if (bind(server_sock, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
        perror("bind failed");
        close_socket(server_sock);
        cleanup_sockets();
        return 1;
    }

    if (listen(server_sock, 64) < 0) {
        perror("listen failed");
        close_socket(server_sock);
        cleanup_sockets();
        return 1;
    }

    set_nonblocking(server_sock);

    printf("===================================================================\n");
    printf("  IT4062 - PROJECT DE TAI 18: TRO CHOI 'PHI DOI KHONG GIAN'\n");
    printf("  TCP Server (poll) | Tai khoan: %d | Cau hoi kho bau: %d\n", n_users, n_qs);
    printf("  Dang lang nghe tai cong: %d ...\n", port);
    printf("===================================================================\n\n");
    fflush(stdout);

    struct pollfd fds[MAX_CLIENTS + 1];
    memset(fds, 0, sizeof(fds));
    fds[0].fd = server_sock;
    fds[0].events = POLLIN;

    while (1) {
        int ready = poll(fds, (nfds_t)(1 + g_server.client_count), g_server.match_count ? 100 : -1);
        if (ready < 0) {
#ifndef _WIN32
            if (errno == EINTR) continue;
#endif
            perror("poll failed");
            break;
        }

        /* Moi vong poll(), moi client duoc cap lai ngan sach cho gui du lieu */
        for (int k = 0; k < g_server.client_count; ++k) {
            g_server.clients[k].send_wait_ms = 0;
        }
        battle_tick(&g_server);

        /* 1. Chap nhan ket noi moi */
        if (fds[0].revents & POLLIN) {
            while (1) {
                struct sockaddr_in caddr;
                socklen_t clen = sizeof(caddr);
                socket_t csock = accept(server_sock, (struct sockaddr *)&caddr, &clen);
                if (!IS_VALIDSOCKET(csock)) break;

                if (g_server.client_count >= MAX_CLIENTS) {
                    close_socket(csock);
                    continue;
                }

                set_nonblocking(csock);
                enable_keepalive(csock);
                int idx = g_server.client_count++;
                ClientSession *cli = &g_server.clients[idx];
                memset(cli, 0, sizeof(ClientSession));
                cli->sock = csock;
                cli->user_idx = -1;
                cli->active_question_idx = -1;
                strncpy(cli->ip, inet_ntoa(caddr.sin_addr), sizeof(cli->ip) - 1);
                cli->port = ntohs(caddr.sin_port);

                fds[idx + 1].fd = csock;
                fds[idx + 1].events = POLLIN;
                fds[idx + 1].revents = 0;

                printf("[+] Ket noi moi tu %s:%d (Tong client: %d)\n",
                       cli->ip, cli->port, g_server.client_count);
                fflush(stdout);

                send_to_client(cli, "220 WELCOME TO PHI DOI KHONG GIAN SERVER (IT4062)\n");
            }
        }

        /* 2. Xu ly du lieu tu cac client (chi danh dau `closing`, chua thu gon mang) */
        for (int i = 1; i <= g_server.client_count; ++i) {
            short rev = fds[i].revents;
            fds[i].revents = 0;
            ClientSession *cli = &g_server.clients[i - 1];
            if (rev == 0 || cli->closing) continue;

            if (rev & (POLLERR | POLLNVAL)) {
                cli->closing = 1;
            } else if (rev & POLLIN) {
                if (handle_client_read(&g_server, cli) < 0) {
                    cli->closing = 1;
                }
            } else if (rev & POLLHUP) {
                cli->closing = 1;
            }
        }

        /* 3. Ngat cac phien bi danh dau. Viec ngat 1 phien co the gui thong bao lam phien
         *    khac bi danh dau (client khong doc du lieu) -> lap lai cho toi khi het. */
        int swept;
        do {
            swept = 0;
            for (int k = 0; k < g_server.client_count; ++k) {
                if (g_server.clients[k].closing) {
                    drop_client(k, fds);
                    swept = 1;
                    break;
                }
            }
        } while (swept);
    }

    for (int i = 0; i < g_server.client_count; ++i) {
        close_socket(g_server.clients[i].sock);
    }
    close_socket(server_sock);
    cleanup_sockets();
    return 0;
}
