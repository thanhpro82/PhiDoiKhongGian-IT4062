/*
 * MODULE: QUAN LY DOI CHOI (TEAM)
 * Phu trach: Thanh vien 1
 * Tham khao dac ta lenh trong docs/PROTOCOL.md (Muc 2.2)
 */

#include "team.h"
#include "auth.h"
#include <stdio.h>
#include <string.h>

int team_find_by_name(const GameServer *gs, const char *name) {
    for (int i = 0; i < MAX_TEAMS; ++i) {
        if (gs->teams[i].active && strcmp(gs->teams[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

int team_is_leader(const Team *t, const char *username) {
    return (t && t->active && strcmp(t->leader, username) == 0);
}

void cmd_team_create(GameServer *gs, ClientSession *cli, const char *team_name) {
    (void)gs; (void)team_name;
    /* TODO (TV1):
     * 1. Kiem tra da dang nhap va chua thuoc doi nao (u->team_id < 0)
     * 2. Kiem tra trung ten doi (team_find_by_name)
     * 3. Tim slot trong trong gs->teams[], khoi tao doi moi, dat leader = username
     * 4. Them leader vao members[0], cap nhat u->team_id, tra ve ma 201
     */
    send_to_client(cli, "501 [TODO - TV1] Chuc nang TEAM_CREATE chua duoc cai dat.\n");
}

void cmd_team_list(GameServer *gs, ClientSession *cli) {
    (void)gs;
    /* TODO (TV1): Duyet gs->teams[], liet ke ten doi, doi truong, so thanh vien (x/3) */
    send_to_client(cli, "501 [TODO - TV1] Chuc nang TEAM_LIST chua duoc cai dat.\n");
}

void cmd_team_info(GameServer *gs, ClientSession *cli) {
    (void)gs;
    /* TODO (TV1): Hien thi thanh vien, danh sach yeu cau xin vao doi va loi moi thach dau */
    send_to_client(cli, "501 [TODO - TV1] Chuc nang TEAM_INFO chua duoc cai dat.\n");
}

void cmd_team_invite(GameServer *gs, ClientSession *cli, const char *target_user) {
    (void)gs; (void)target_user;
    /* TODO (TV1):
     * 1. Chi Doi truong moi duoc gui loi moi, kiem tra doi chua du 3 nguoi
     * 2. Kiem tra target_user ton tai va chua co doi
     * 3. Luu vao t->invites[], goi notify_user() gui thong bao 210 toi target_user
     */
    send_to_client(cli, "501 [TODO - TV1] Chuc nang TEAM_INVITE chua duoc cai dat.\n");
}

void cmd_team_accept_invite(GameServer *gs, ClientSession *cli, const char *team_name) {
    (void)gs; (void)team_name;
    /* TODO (TV1): Kiem tra co trong t->invites[] -> them vao t->members[], xoa khoi invites[] */
    send_to_client(cli, "501 [TODO - TV1] Chuc nang TEAM_ACCEPT_INVITE chua duoc cai dat.\n");
}

void cmd_team_request(GameServer *gs, ClientSession *cli, const char *team_name) {
    (void)gs; (void)team_name;
    /* TODO (TV1): Luu username vao t->join_requests[], notify_user() toi t->leader */
    send_to_client(cli, "501 [TODO - TV1] Chuc nang TEAM_REQUEST chua duoc cai dat.\n");
}

void cmd_team_approve(GameServer *gs, ClientSession *cli, const char *target_user) {
    (void)gs; (void)target_user;
    /* TODO (TV1): Chi Doi truong duoc duyet target_user trong t->join_requests[] vao doi */
    send_to_client(cli, "501 [TODO - TV1] Chuc nang TEAM_APPROVE chua duoc cai dat.\n");
}

void cmd_team_kick(GameServer *gs, ClientSession *cli, const char *target_user) {
    (void)gs; (void)target_user;
    /* TODO (TV1): Chi Doi truong duoc xoa thanh vien khac khoi t->members[], dat team_id = -1 */
    send_to_client(cli, "501 [TODO - TV1] Chuc nang TEAM_KICK chua duoc cai dat.\n");
}

void cmd_team_leave(GameServer *gs, ClientSession *cli) {
    (void)gs;
    /* TODO (TV1): Roi doi; neu doi khong con ai thi giai tan; neu la leader thi chuyen quyen */
    send_to_client(cli, "501 [TODO - TV1] Chuc nang TEAM_LEAVE chua duoc cai dat.\n");
}
