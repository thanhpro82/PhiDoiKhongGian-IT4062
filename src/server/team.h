#ifndef TEAM_H
#define TEAM_H

#include "models.h"

int  team_find_by_name(const GameServer *gs, const char *name);
int  team_is_leader(const Team *t, const char *username);

void cmd_team_create(GameServer *gs, ClientSession *cli, const char *team_name);
void cmd_team_list(GameServer *gs, ClientSession *cli);
void cmd_team_directory(GameServer *gs, ClientSession *cli);
void cmd_team_info(GameServer *gs, ClientSession *cli);
void cmd_team_invite(GameServer *gs, ClientSession *cli, const char *target_user);
void cmd_team_accept_invite(GameServer *gs, ClientSession *cli, const char *team_name);
void cmd_team_request(GameServer *gs, ClientSession *cli, const char *team_name);
void cmd_team_approve(GameServer *gs, ClientSession *cli, const char *target_user);
void cmd_team_kick(GameServer *gs, ClientSession *cli, const char *target_user);
void cmd_team_leave(GameServer *gs, ClientSession *cli);

/* Goi khi nguoi choi user_idx roi mang (LOGOUT / mat ket noi): neu ho la Doi truong va doi
 * con thanh vien truc tuyen, quyen Doi truong duoc chuyen cho thanh vien truc tuyen dau tien. */
void team_expire(GameServer *gs);
int team_all_ready(const Team *t);
void cmd_team_ready(GameServer *gs, ClientSession *cli, const char *value);
void team_on_player_offline(GameServer *gs, int user_idx);

/* Goi sau khi nguoi choi user_idx dang nhap: neu Doi truong cua doi ho dang ngoai tuyen,
 * nguoi vua dang nhap tiep quan quyen Doi truong (tranh doi bi "mat" Doi truong). */
void team_on_player_online(GameServer *gs, int user_idx);

#endif /* TEAM_H */
