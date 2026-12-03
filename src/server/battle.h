#ifndef BATTLE_H
#define BATTLE_H

#include "models.h"

void cmd_challenge_send(GameServer *gs, ClientSession *cli, const char *target_team);
void cmd_challenge_accept(GameServer *gs, ClientSession *cli, const char *from_team);
void cmd_challenge_decline(GameServer *gs, ClientSession *cli, const char *from_team);
void cmd_battle_status(GameServer *gs, ClientSession *cli);
void cmd_attack(GameServer *gs, ClientSession *cli, const char *target_user, const char *weapon);

#endif /* BATTLE_H */
