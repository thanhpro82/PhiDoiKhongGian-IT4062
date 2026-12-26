#ifndef AUTH_H
#define AUTH_H

#include "models.h"

void auth_init_default_ship(Ship *ship);
int  auth_load_accounts(GameServer *gs);
int  auth_save_accounts(const GameServer *gs);
int  auth_find_user(const GameServer *gs, const char *username);

void cmd_register(GameServer *gs, ClientSession *cli, const char *user, const char *pass);
void cmd_login(GameServer *gs, ClientSession *cli, const char *user, const char *pass);
void cmd_logout(GameServer *gs, ClientSession *cli);
void cmd_session(GameServer *gs, ClientSession *cli, const char *ticket);
void cmd_status(GameServer *gs, ClientSession *cli);

#endif /* AUTH_H */
