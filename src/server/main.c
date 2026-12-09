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

int send_to_client(ClientSession *cli, const char *msg) {
    if (!cli || !IS_VALIDSOCKET(cli->sock)) return 0;
    int len = (int)strlen(msg);
    int total = 0;
    while (total < len) {
        int s = send(cli->sock, msg + total, len - total, 0);
        if (s <= 0) {
            if (s < 0 && is_wouldblock()) continue;
            return 0;
        }
        total += s;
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

    if (strcasecmp(cmd, "REGISTER") == 0) {
        cmd_register(gs, cli, arg1, arg2);
    } else if (strcasecmp(cmd, "LOGIN") == 0) {
        cmd_login(gs, cli, arg1, arg2);
    } else if (strcasecmp(cmd, "LOGOUT") == 0) {
        int uid = cli->user_idx;
        cmd_logout(gs, cli);
        if (uid >= 0 && cli->user_idx < 0) battle_on_player_offline(gs, uid);
    } else if (strcasecmp(cmd, "STATUS") == 0) {
        cmd_status(gs, cli);
    } else if (strcasecmp(cmd, "TEAM_CREATE") == 0) {
        cmd_team_create(gs, cli, arg1);
    } else if (strcasecmp(cmd, "TEAM_LIST") == 0) {
        cmd_team_list(gs, cli);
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
        cmd_battle_status(gs, cli);
    } else if (strcasecmp(cmd, "ATTACK") == 0) {
        cmd_attack(gs, cli, arg1, arg2);
    } else if (strcasecmp(cmd, "QUIT") == 0 || strcasecmp(cmd, "EXIT") == 0) {
        send_to_client(cli, "221 Tam biet phi cong!\n");
        return -1;
    } else {
        send_to_client(cli, "400 Lenh khong hop le! Xem docs/PROTOCOL.md de biet cac lenh ho tro.\n");
    }
    return 0;
}

static int handle_client_read(GameServer *gs, ClientSession *cli) {
    int avail = BUFF_SIZE - 1 - cli->recv_len;
    if (avail <= 0) {
        cli->recv_len = 0;
        avail = BUFF_SIZE - 1;
    }

    int r = recv(cli->sock, cli->recv_buf + cli->recv_len, avail, 0);
    if (r == 0) return -1;
    if (r < 0) {
        if (is_wouldblock()) return 0;
        return -1;
    }

    cli->recv_len += r;
    cli->recv_buf[cli->recv_len] = '\0';

    char *nl;
    while ((nl = strchr(cli->recv_buf, '\n')) != NULL) {
        *nl = '\0';
        char cmd_line[BUFF_SIZE];
        strncpy(cmd_line, cli->recv_buf, sizeof(cmd_line) - 1);
        cmd_line[sizeof(cmd_line) - 1] = '\0';

        int consumed = (int)(nl - cli->recv_buf) + 1;
        cli->recv_len -= consumed;
        memmove(cli->recv_buf, nl + 1, cli->recv_len);
        cli->recv_buf[cli->recv_len] = '\0';

        size_t clen = strlen(cmd_line);
        if (clen > 0 && cmd_line[clen - 1] == '\r') {
            cmd_line[clen - 1] = '\0';
        }
        if (strlen(cmd_line) == 0) continue;

        printf("[CMD %s:%d] %s\n", cli->ip, cli->port, cmd_line);
        fflush(stdout);

        if (dispatch_command(gs, cli, cmd_line) < 0) {
            return -1;
        }
    }
    return 0;
}

int main(int argc, char *argv[]) {
    if (argc != 2) {
        fprintf(stderr, "Cu phap khoi dong: %s Port_Number\n", argv[0]);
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
    serv_addr.sin_addr.s_addr = htonl(INADDR_ANY);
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
        int ready = poll(fds, (nfds_t)(1 + g_server.client_count), -1);
        if (ready < 0) {
#ifndef _WIN32
            if (errno == EINTR) continue;
#endif
            perror("poll failed");
            break;
        }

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

        /* 2. Xu ly du lieu tu cac client */
        for (int i = 1; i <= g_server.client_count; ++i) {
            short rev = fds[i].revents;
            if (rev == 0) continue;

            ClientSession *cli = &g_server.clients[i - 1];
            int drop = 0;

            if (rev & (POLLERR | POLLNVAL)) {
                drop = 1;
            } else if (rev & POLLIN) {
                if (handle_client_read(&g_server, cli) < 0) {
                    drop = 1;
                }
            } else if (rev & POLLHUP) {
                drop = 1;
            }

            if (drop) {
                printf("[-] Ngat ket noi %s:%d\n", cli->ip, cli->port);
                fflush(stdout);
                close_socket(cli->sock);
                cli->sock = INVALID_SOCK;

                /* Go dang nhap truoc, roi bao module tran dau (co the xu thua doi da bo cuoc) */
                int uid = cli->user_idx;
                cli->user_idx = -1;
                cli->active_question_idx = -1;
                if (uid >= 0) battle_on_player_offline(&g_server, uid);

                int last = g_server.client_count - 1;
                if (i - 1 < last) {
                    g_server.clients[i - 1] = g_server.clients[last];
                    fds[i] = fds[last + 1];
                }
                g_server.client_count--;
                i--;
            }
        }
    }

    for (int i = 0; i < g_server.client_count; ++i) {
        close_socket(g_server.clients[i].sock);
    }
    close_socket(server_sock);
    cleanup_sockets();
    return 0;
}
