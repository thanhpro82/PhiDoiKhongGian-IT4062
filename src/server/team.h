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

#endif /* TEAM_H */
