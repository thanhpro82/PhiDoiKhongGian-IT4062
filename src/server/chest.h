#ifndef CHEST_H
#define CHEST_H

#include "models.h"

int  chest_load_questions(GameServer *gs);
void cmd_chest_open(GameServer *gs, ClientSession *cli, const char *tier_str);
void cmd_chest_answer(GameServer *gs, ClientSession *cli, const char *answer);

#endif /* CHEST_H */
