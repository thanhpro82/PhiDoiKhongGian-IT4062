#ifndef SHOP_H
#define SHOP_H

#include "models.h"

void cmd_shop_buy(GameServer *gs, ClientSession *cli, const char *item);
void cmd_ship_repair(GameServer *gs, ClientSession *cli, int hp_amount);

#endif /* SHOP_H */
