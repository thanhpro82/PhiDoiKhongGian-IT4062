#include "stats.h"
#include "auth.h"
#include "parse.h"

#include <stdio.h>
#include <string.h>

/*
 * Ten phi cong ma lenh hoi toi: `user` neu co, khong thi chinh nguoi goi. Dich vu PORTAL (cung may voi server)
 * hoi thay cho khach cua no nen khong can dang nhap, nhung phai noi ro ten. NULL: da gui phan hoi loi.
 */
static const char *subject(const GameServer *gs, ClientSession *cli, const char *user) {
    if (cli->user_idx < 0 && !(cli->local && user[0])) {
        send_to_client(cli, "401 Vui long dang nhap truoc!\n");
        return NULL;
    }
    if (!user[0]) return gs->users[cli->user_idx].username;
    if (auth_find_user(gs, user) < 0 && !records_find(&gs->records, user)) {
        send_to_client(cli, "404 Khong tim thay phi cong nay!\n");
        return NULL;
    }
    return user;
}

void cmd_stats(GameServer *gs, ClientSession *cli, const char *user) {
    user = subject(gs, cli, user);
    if (!user) return;
    char resp[512];
    records_format_stats(&gs->records, user, resp, sizeof(resp));
    send_to_client(cli, resp);
}

/* LEADERBOARD [tieu chi] [so hang]: hai tham so deu tuy chon */
void cmd_leaderboard(GameServer *gs, ClientSession *cli, const char *arg1, const char *arg2) {
    if (cli->user_idx < 0 && !cli->local) {
        send_to_client(cli, "401 Vui long dang nhap truoc!\n");
        return;
    }
    long limit = 10;
    int metric = RANK_WINS, valid = 1;
    if (arg1[0]) {
        metric = records_metric(arg1);
        if (metric < 0) {
            metric = RANK_WINS;
            valid = !arg2[0] && parse_number(arg1, 1, LEADERBOARD_MAX, &limit);
        }
    }
    if (arg2[0] && !parse_number(arg2, 1, LEADERBOARD_MAX, &limit)) valid = 0;
    if (!valid) {
        send_to_client(cli, "400 Cu phap: LEADERBOARD [WINS|RATE|DAMAGE|1V1|2V2|3V3] [so hang 1-50]\n");
        return;
    }
    char resp[MAX_RESPONSE_LEN];
    records_format_leaderboard(&gs->records, (RankMetric)metric, (int)limit, resp, sizeof(resp));
    send_to_client(cli, resp);
}

/* HISTORY [so tran] [phi cong | *]: mac dinh la cac tran cua chinh minh, '*' la moi tran */
void cmd_history(GameServer *gs, ClientSession *cli, const char *arg1, const char *arg2) {
    int everyone = strcmp(arg2, "*") == 0 && (cli->user_idx >= 0 || cli->local);
    const char *user = everyone ? NULL : subject(gs, cli, arg2);
    if (!user && !everyone) return;
    long limit = 10;
    if (arg1[0] && !parse_number(arg1, 1, HISTORY_MAX_REPLY, &limit)) {
        send_to_client(cli, "400 Cu phap: HISTORY [so tran 1-16] [phi cong | *]\n");
        return;
    }
    char resp[MAX_RESPONSE_LEN];
    records_format_history(&gs->records, user, (int)limit, resp, sizeof(resp));
    send_to_client(cli, resp);
}
