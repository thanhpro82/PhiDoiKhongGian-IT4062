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
#include "battle_log.h"
#include "credentials.h"
#include "decoder.h"
#include "link.h"
#include "net.h"
#include "parse.h"
#include "services.h"
#include "stats.h"
#include "workers.h"

#include <stdio.h>
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

static GameServer g_server;
static unsigned long g_next_client_id = 1;
static volatile sig_atomic_t g_stop;

static void request_stop(int sig) {
    (void)sig;
    g_stop = 1;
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

/* Thuc hien moi viec da den han truoc khi xu ly lenh, de lenh luon duoc xet theo trang thai moi nhat */
static void advance_clock(GameServer *gs) {
    auth_tick(gs);
    team_expire(gs);
    battle_tick(gs);
}

/* Khong can dang nhap: client hoi cong cua cac dich vu, BEACON hoi so nguoi choi de gioi thieu server */
static void cmd_services(const GameServer *gs, ClientSession *cli) {
    int players = 0;
    for (int i = 0; i < gs->client_count; ++i) players += gs->clients[i].user_idx >= 0;
    char list[128], resp[192];
    services_describe(list, sizeof(list));
    snprintf(resp, sizeof(resp), "200 SERVICES%s PLAYERS %d MATCHES %d\n", list, players, gs->match_count);
    send_to_client(cli, resp);
}

/* Tra ve 0 neu khong co lenh nao ten nhu vay */
static int dispatch_command(GameServer *gs, ClientSession *cli, const char *line) {
    char cmd[32] = "";
    char arg1[64] = "";
    char arg2[64] = "";
    char arg3[64] = "";
    int parsed = sscanf(line, "%31s %63s %63s %63s", cmd, arg1, arg2, arg3);
    if (parsed <= 0) return 0;
    /* Phan con lai cua dong lenh sau ten lenh, giu nguyen khoang trang */
    const char *rest = line + strspn(line, " \t");
    rest += strcspn(rest, " \t");

    /* Client gui lenh moi tuc la con song va da nhan nhung gi server gui truoc do: ket qua tran vua roi, ve moi. Rieng
     * PING duoc gui theo dong ho: no co the da len duong tu truoc khi dut mang */
    if (cli->user_idx >= 0) {
        if (strcasecmp(cmd, "PING") != 0) gs->users[cli->user_idx].missed_result = 0;
        if (strcasecmp(cmd, "SESSION") != 0) gs->users[cli->user_idx].old_token[0] = '\0';
    }
    advance_clock(gs);

    if (strcasecmp(cmd, "REGISTER") == 0) {
        cmd_register(gs, cli, arg1, parsed > 3 ? " " : arg2);   /* Co khoang trang: tu choi, khong tu y cat ngan */
    } else if (strcasecmp(cmd, "LOGIN") == 0) {
        cmd_login(gs, cli, arg1, arg2);
    } else if (strcasecmp(cmd, "SESSION") == 0) {
        cmd_session(gs, cli, NULL);
    } else if (strcasecmp(cmd, "RESUME") == 0) {
        cmd_session(gs, cli, arg1);
    } else if (strcasecmp(cmd, "PING") == 0) {
        cli->heartbeat = 1;
        send_to_client(cli, "200 PONG\n");
    } else if (strcasecmp(cmd, "AUTH") == 0) {
        cmd_auth(gs, cli, arg1, arg2);
    } else if (strcasecmp(cmd, "TICKET") == 0) {
        cmd_ticket(gs, cli);
    } else if (strcasecmp(cmd, "TICKET_CHECK") == 0) {
        cmd_ticket_check(gs, cli, arg1);
    } else if (strcasecmp(cmd, "SERVICES") == 0) {
        cmd_services(gs, cli);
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
        cmd_chest_answer(gs, cli, rest);
    } else if (strcasecmp(cmd, "SHOP_LIST") == 0) {
        cmd_shop_list(cli);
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
        cmd_attack(gs, cli, arg1, arg2, arg3);
    } else if (strcasecmp(cmd, "FIRE") == 0) {
        cmd_fire(gs, cli, arg1, arg2);
    } else if (strcasecmp(cmd, "DEFEND") == 0) {
        cmd_defend(gs, cli, arg1);
    } else if (strcasecmp(cmd, "BATTLE_PASS") == 0) {
        cmd_battle_pass(gs, cli, arg1);
    } else if (strcasecmp(cmd, "BATTLE_SURRENDER") == 0) {
        cmd_battle_surrender(gs, cli);
    } else if (strcasecmp(cmd, "BATTLE_LOG") == 0) {
        cmd_battle_log(gs, cli, arg1);
    } else if (strcasecmp(cmd, "REMATCH") == 0) {
        cmd_rematch(gs, cli);
    } else if (strcasecmp(cmd, "WATCH") == 0) {
        cmd_watch(gs, cli, arg1);
    } else if (strcasecmp(cmd, "STATS") == 0) {
        cmd_stats(gs, cli, arg1);
    } else if (strcasecmp(cmd, "LEADERBOARD") == 0) {
        cmd_leaderboard(gs, cli, arg1, arg2);
    } else if (strcasecmp(cmd, "HISTORY") == 0) {
        cmd_history(gs, cli, arg1, arg2);
    } else if (strcasecmp(cmd, "DECODE") == 0) {
        cmd_decode(cli, *rest ? rest + 1 : rest);      /* Moi khoang trang con lai la mot phan cua xau: Error */
    } else if (strcasecmp(cmd, "QUIT") == 0 || strcasecmp(cmd, "EXIT") == 0) {
        if (cli->user_idx >= 0) auth_forget_session(&gs->users[cli->user_idx]);  /* Chu dong roi di: khong giu cho */
        send_to_client(cli, "221 Tam biet phi cong!\n");
        cli->in.length = 0;
        cli->eof = 1;           /* Gui not hang doi roi ngat */
    } else {
        send_to_client(cli, "400 Lenh khong hop le! Xem docs/PROTOCOL.md de biet cac lenh ho tro.\n");
        return 0;
    }
    return 1;
}

/*
 * Xu ly cac dong lenh hoan chinh da nhan. Dung lai (dat `more`) khi:
 *  - client dang cho ket qua dang nhap (`busy`): giu dung thu tu cac lenh gui lien nhau;
 *  - hang doi gui sap day: client phai doc bot phan hoi thi moi duoc phuc vu tiep;
 *  - da xu ly LINES_PER_ROUND lenh, hoac mot lenh phai ghi file tai khoan (cham): nhuong cho client khac.
 */
static void process_lines(GameServer *gs, ClientSession *cli) {
    char line[BUFF_SIZE];
    const unsigned saves = gs->saves;
    cli->more = 0;
    for (int n = 0; !cli->closing; ++n) {
        if (cli->busy) return;                  /* auth_finish_job() se dat lai `more` */
        if (n == LINES_PER_ROUND || gs->saves != saves || !net_can_reply(cli)) {
            cli->more = 1;
            return;
        }
        int got = net_next_line(cli, line);
        if (got == 0) return;
        if (got < 0) continue;

        /* Chi ghi ten lenh: LOGIN va REGISTER chua mat khau, va mot chu la cung co the la mat khau go nham cho */
        char verb[32] = "";
        if (sscanf(line, "%31s", verb) != 1) continue;
        int known = dispatch_command(gs, cli, line);
        if (strcasecmp(verb, "PING") != 0) {
            printf("[CMD %s:%d] %s\n", cli->ip, cli->port, known ? verb : "(khong co lenh nay)");
            fflush(stdout);
        }
    }
}

/*
 * Ngat ket noi phien thu idx: dong socket, go dang nhap, bao module Doi & Tran dau
 * (chuyen quyen Doi truong / xu thua doi bo cuoc), roi thu gon mang clients[].
 */
static void drop_client(int idx) {
    ClientSession *cli = &g_server.clients[idx];
    if (cli->busy) auth_client_gone(&g_server, cli->id);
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
    if (idx < last) g_server.clients[idx] = g_server.clients[last];
    g_server.client_count--;
}

/* Ngat cac phien bi danh dau. Viec ngat 1 phien gui thong bao cho phien khac va co the lam phien
 * do bi danh dau theo (hang doi day), nen lap lai cho toi khi khong con phien nao. */
static void sweep_closing(void) {
    for (int k = 0; k < g_server.client_count;) {
        if (g_server.clients[k].closing) {
            drop_client(k);
            k = 0;
        } else ++k;
    }
}

/*
 * Bang client day: nhuong cho cho nguoi moi bang cach ngat ket noi chua dang nhap lau nhat. Neu tu choi nguoi
 * moi thi 128 ket noi bo khong se chan phi cong vua rot mang quay lai tran dau. Dich vu di kem khong bi ngat.
 */
static int make_room(void) {
    if (g_server.client_count < MAX_CLIENTS) return 1;
    int oldest = -1;
    for (int i = 0; i < g_server.client_count; ++i) {
        const ClientSession *cli = &g_server.clients[i];
        if (cli->user_idx >= 0 || cli->busy || cli->local) continue;
        if (oldest < 0 || cli->id < g_server.clients[oldest].id) oldest = i;
    }
    if (oldest < 0) return 0;
    drop_client(oldest);
    return 1;
}

static void accept_clients(socket_t server_sock) {
    while (1) {
        struct sockaddr_in caddr;
        socklen_t clen = sizeof(caddr);
        socket_t csock = accept(server_sock, (struct sockaddr *)&caddr, &clen);
        if (!IS_VALIDSOCKET(csock)) return;
        if (!make_room()) {
            close_socket(csock);
            continue;
        }

        int nodelay = 1;    /* Cac thong diep da duoc gom boi writev(), khong can Nagle cho them */
        setsockopt(csock, IPPROTO_TCP, TCP_NODELAY, (const char *)&nodelay, sizeof(nodelay));
        set_nonblocking(csock);
        detect_dead_peer(csock);
        ClientSession *cli = &g_server.clients[g_server.client_count++];
        memset(cli, 0, sizeof(ClientSession));
        cli->id = g_next_client_id++;
        cli->sock = csock;
        cli->user_idx = -1;
        cli->active_question_idx = -1;
        cli->last_heard = now_ms();
        strncpy(cli->ip, inet_ntoa(caddr.sin_addr), sizeof(cli->ip) - 1);
        cli->port = ntohs(caddr.sin_port);
        cli->local = (ntohl(caddr.sin_addr.s_addr) >> 24) == 127;

        printf("[+] Ket noi moi tu %s:%d (Tong client: %d)\n", cli->ip, cli->port, g_server.client_count);
        fflush(stdout);
        send_to_client(cli, "220 WELCOME TO PHI DOI KHONG GIAN SERVER (IT4062)\n");
    }
}

/* Vi tri trong mang pollfd */
enum { POLL_LISTEN, POLL_WORKERS, POLL_CLIENTS };

static void watch(struct pollfd *slot, socket_t sock, short events) {
    slot->fd = sock;
    slot->events = events;
    slot->revents = 0;
}

/* Moi vong lap dat lai cac su kien can theo doi; tra ve so phan tu */
static int prepare_poll(struct pollfd *fds, socket_t server_sock) {
    watch(&fds[POLL_LISTEN], server_sock, POLLIN);
    watch(&fds[POLL_WORKERS], workers_wakeup_socket(), POLLIN);
    for (int i = 0; i < g_server.client_count; ++i) {
        const ClientSession *cli = &g_server.clients[i];
        short events = 0;
        if (!cli->eof && cli->in.length < INPUT_RING_SIZE) events |= POLLIN;
        if (cli->out.length > 0) events |= POLLOUT;
        /* Da nhan EOF va khong con gi de gui: bo qua socket, neu khong poll() se bao POLLHUP lien tuc */
        watch(&fds[POLL_CLIENTS + i], events || !cli->eof ? cli->sock : INVALID_SOCK, events);
    }
    return POLL_CLIENTS + g_server.client_count;
}

/*
 * poll() ngu den moc thoi gian gan nhat, nho vay luot choi va han giu cho ket thuc dung luc thay vi theo
 * nhip co dinh. Cac viec khong can chinh xac (mo khoa tai khoan, ghi lai lich su, tim client da chet)
 * duoc lam it nhat moi giay mot lan.
 */
static int next_timeout(void) {
    for (int i = 0; i < g_server.client_count; ++i) {
        const ClientSession *cli = &g_server.clients[i];
        if (cli->more && !cli->busy && net_can_reply(cli)) return 0;
    }
    long long now = now_ms(), wait = 1000;
    long long deadline[2] = { battle_next_deadline(&g_server), auth_next_deadline(&g_server) };
    for (int i = 0; i < 2; ++i)
        if (deadline[i] >= 0 && deadline[i] - now < wait) wait = deadline[i] - now;
    return wait > 0 ? (int)wait : 0;
}

/* Viec nen, moi giay mot lan */
static void housekeeping(void) {
    static long long next;
    long long now = now_ms();
    if (now < next) return;
    next = now + 1000;
    records_flush(&g_server.records);
    if (g_server.unsaved) auth_save_accounts(&g_server);
    services_reap();
}

static void serve_clients(const struct pollfd *fds, int polled) {
    for (int i = 0; i < polled; ++i) {
        ClientSession *cli = &g_server.clients[i];
        short events = fds[POLL_CLIENTS + i].revents;
        if (cli->closing) continue;
        if (events & (POLLERR | POLLNVAL)) {
            cli->closing = 1;
            continue;
        }
        if (events & POLLOUT) net_flush(cli);
        if (events & (POLLIN | POLLHUP)) net_receive(cli);
        if ((events & POLLIN) || cli->more) process_lines(&g_server, cli);
    }
}

/* Cuoi vong lap: gui moi thu vua tao ra (moi client 1 lan writev) va tim phien can ngat */
static void flush_clients(void) {
    long long now = now_ms();
    for (int i = 0; i < g_server.client_count; ++i) {
        ClientSession *cli = &g_server.clients[i];
        net_flush(cli);
        net_check_stalled(cli, now);
        if (cli->eof && !cli->busy && !cli->more && cli->out.length == 0) cli->closing = 1;
    }
}

typedef struct {
    long port;
    int local;
    enum { SERVICES_FIXED, SERVICES_RANDOM, SERVICES_OFF } services;    /* Cong cua cac dich vu di kem */
} Options;

static const char *const USAGE =
    "Cu phap: %s Port_Number [--local] [--services fixed|random|off] [--vault-engine threads|poll]\n"
    "            [--first-turn random|challenger|defender] [--turn-seconds 5-300]\n"
    "Vi du:   %s 5500\n";

/* Vi tri cua `value` trong danh sach lua chon ngan cach boi '|', hoac -1 */
static int choice(const char *value, const char *options) {
    size_t len = strlen(value);
    for (int index = 0; len > 0; ++index) {
        size_t word = strcspn(options, "|");
        if (word == len && strncmp(options, value, len) == 0) return index;
        if (options[word] == '\0') break;
        options += word + 1;
    }
    return -1;
}

static int parse_options(int argc, char *argv[], Options *opt) {
    memset(opt, 0, sizeof(*opt));
    g_server.turn_ms = BATTLE_TURN_MS;
    if (argc < 2 || !parse_number(argv[1], 1, 65535, &opt->port)) return 0;
    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "--local") == 0) {
            opt->local = 1;
            continue;
        }
        const char *name = argv[i], *value = i + 1 < argc ? argv[++i] : "";
        int picked;
        if (strcmp(name, "--services") == 0) opt->services = picked = choice(value, "fixed|random|off");
        else if (strcmp(name, "--first-turn") == 0) g_server.first_turn = picked = choice(value, "random|challenger|defender");
        else if (strcmp(name, "--vault-engine") == 0) {
            picked = choice(value, "threads|poll");
            services_set_vault_engine(value);
        } else if (strcmp(name, "--turn-seconds") == 0) {
            long seconds = 0;
            picked = parse_number(value, 5, 300, &seconds) ? 0 : -1;
            g_server.turn_ms = (int)seconds * 1000;
        } else return 0;
        if (picked < 0) return 0;
    }
    return 1;
}

/* Nap du lieu; tra ve thong bao loi neu server khong the chay an toan */
static const char *load_data(int *users, int *questions) {
    make_directory("data");
    make_directory(REPORT_DIR);
    if (!lock_file(LOCK_FILE)) return "Mot server khac dang dung chung thu muc data/ nay.";
    if (!credentials_init() || !workers_start()) return "Khong khoi tao duoc nhom luong tinh mat khau.";
    /* Lich su truoc: accounts.txt co the mang theo mot tran chua kip ghi vao do */
    if (records_load(&g_server.records) < 0) return "Khong doc duoc lich su tran dau " HISTORY_FILE ".";
    *users = auth_load_accounts(&g_server);
    if (*users < 0) return "Khong doc duoc tep tai khoan " ACCOUNTS_FILE ".";
    g_server.last_match_id = g_server.records.last_id;
    *questions = chest_load_questions(&g_server);
    return NULL;
}

static void print_banner(const Options *opt, int users, int questions) {
    char services[128];
    services_describe(services, sizeof(services));
    printf("===================================================================\n");
    printf("  IT4062 - PROJECT DE TAI 18: TRO CHOI 'PHI DOI KHONG GIAN'\n");
    printf("  TCP Server (poll) | Tai khoan: %d | Cau hoi kho bau: %d | Tran da dau: %lu\n",
           users, questions, g_server.records.last_id);
    printf("  Dang lang nghe tai cong: %ld ...\n", opt->port);
    if (services[0]) printf("  Dich vu:%s\n", services);
    printf("===================================================================\n\n");
    fflush(stdout);
}

int main(int argc, char *argv[]) {
#ifndef _WIN32
    signal(SIGPIPE, SIG_IGN);
#endif
    init_sockets();
    srand((unsigned int)time(NULL));
    if (argc > 1 && strcmp(argv[1], "--service") == 0) return service_main(argc, argv);

    Options opt;
    if (!parse_options(argc, argv, &opt)) {
        fprintf(stderr, USAGE, argv[0], argv[0]);
        return 1;
    }

    socket_t server_sock = open_server_socket(SOCK_STREAM, (int)opt.port, opt.local);
    if (!IS_VALIDSOCKET(server_sock)) {
        fprintf(stderr, "Khong mo duoc cong %ld: co the mot chuong trinh khac dang dung.\n", opt.port);
        cleanup_sockets();
        return 1;
    }
    set_nonblocking(server_sock);

    /* Tach cac tien trinh dich vu truoc khi co luong nao va truoc khi mat khau, tai khoan nam trong bo nho */
    if (opt.services != SERVICES_OFF)
        services_start((int)opt.port, opt.services == SERVICES_FIXED ? (int)opt.port + 1 : 0, server_sock, opt.local);

    int users = 0, questions = 0;
    const char *problem = load_data(&users, &questions);
    if (!problem && listen(server_sock, 64) != 0) problem = "Khong the lang nghe ket noi.";
    if (problem) {
        fprintf(stderr, "%s Server dung lai.\n", problem);
        services_stop();
        close_socket(server_sock);
        cleanup_sockets();
        return 1;
    }
    signal(SIGINT, request_stop);
    signal(SIGTERM, request_stop);
    print_banner(&opt, users, questions);

    static struct pollfd fds[POLL_CLIENTS + MAX_CLIENTS];
    while (!g_stop) {
        int polled = prepare_poll(fds, server_sock);
        int ready = poll(fds, (nfds_t)polled, next_timeout());
        if (ready < 0) {
            if (is_interrupted()) continue;
            perror("Loi poll()");
            break;
        }
        polled -= POLL_CLIENTS;             /* Client moi them ben duoi chua co ket qua poll() */

        advance_clock(&g_server);
        if (fds[POLL_WORKERS].revents & POLLIN) {
            PasswordJob job;
            workers_clear_wakeup();
            while (workers_collect(&job)) auth_finish_job(&g_server, &job);
        }
        serve_clients(fds, polled);
        if (fds[POLL_LISTEN].revents & POLLIN) accept_clients(server_sock);
        flush_clients();
        sweep_closing();
        housekeeping();
    }

    /* Dung co trat tu: ghi not lich su con no, tra lai moi cong roi moi thoat */
    printf("Dang dung server...\n");
    close_socket(server_sock);
    for (int i = 0; i < g_server.client_count; ++i) close_socket(g_server.clients[i].sock);
    services_stop();
    records_flush(&g_server.records);
    if (g_server.unsaved) auth_save_accounts(&g_server);
    cleanup_sockets();
    return 0;
}
