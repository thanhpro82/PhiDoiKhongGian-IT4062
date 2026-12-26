#include "shop.h"
#include "auth.h"
#include "battle.h"
#include <limits.h>
#include <stdio.h>
#include <string.h>

static int save_purchase(GameServer *gs, ClientSession *cli, const Ship *ship, int cost) {
    User *user = &gs->users[cli->user_idx];
    if (user->coins < cost) {
        send_to_client(cli, "403 Khong du coin.\n");
        return 0;
    }

    Ship previous_ship = user->ship;
    user->ship = *ship;
    user->coins -= cost;
    if (!auth_save_accounts(gs)) {
        user->ship = previous_ship;
        user->coins += cost;
        send_to_client(cli, "500 Khong the luu giao dich. Vui long thu lai.\n");
        return 0;
    }
    return 1;
}

void cmd_shop_buy(GameServer *gs, ClientSession *cli, const char *item) {
    if (cli->user_idx < 0) {
        send_to_client(cli, "401 Vui long dang nhap truoc!\n");
        return;
    }

    const User *user = &gs->users[cli->user_idx];
    Ship ship = user->ship;
    int cost;
    if (strcasecmp(item, "AMMO30") == 0) {
        if (ship.ammo30 > INT_MAX - AMMO30_PER_BOX) {
            send_to_client(cli, "409 Da dat gioi han dan 30mm.\n");
            return;
        }
        cost = COST_AMMO30_BOX;
        ship.ammo30 += AMMO30_PER_BOX;
    } else if (strcasecmp(item, "LASER") == 0) {
        if ((long long)ship.cannon30_cnt + ship.laser_cnt >= SHIP_MAX_CANNONS) {
            send_to_client(cli, "409 Da het slot phao.\n");
            return;
        }
        cost = COST_LASER_CANNON;
        ++ship.laser_cnt;
    } else if (strcasecmp(item, "POWER") == 0) {
        if (ship.laser_cnt < 1) {
            send_to_client(cli, "409 Can co phao laze truoc khi mua bo nguon.\n");
            return;
        }
        if (ship.laser_charges > INT_MAX - LASER_SHOTS_PER_POWER) {
            send_to_client(cli, "409 Da dat gioi han luot ban laze.\n");
            return;
        }
        cost = COST_LASER_POWER;
        ship.laser_charges += LASER_SHOTS_PER_POWER;
    } else if (strcasecmp(item, "MISSILE") == 0) {
        if (ship.missiles >= SHIP_MAX_MISSILES) {
            send_to_client(cli, "409 Da het slot ten lua.\n");
            return;
        }
        cost = COST_MISSILE;
        ++ship.missiles;
    } else {
        int armor;
        if (strcasecmp(item, "ARMOR_BASIC") == 0) {
            cost = COST_ARMOR_BASIC;
            armor = ARMOR_BASIC_VAL;
        } else if (strcasecmp(item, "ARMOR_REINFORCED") == 0) {
            cost = COST_ARMOR_REINFORCED;
            armor = ARMOR_REINFORCED_VAL;
        } else {
            send_to_client(cli, "400 Vat pham khong hop le.\n");
            return;
        }
        /* Khong cho lap giap giua tran (giap bi tieu hao khi trung dan) */
        if (battle_user_in_match(gs, cli->user_idx)) {
            send_to_client(cli, "409 Khong the lap giap khi dang trong tran dau!\n");
            return;
        }
        if (ship.armor_layers >= SHIP_MAX_ARMOR_LAYERS || ship.armor > INT_MAX - armor) {
            send_to_client(cli, "409 Da dat gioi han giap.\n");
            return;
        }
        ship.armor += armor;
        ++ship.armor_layers;
    }

    if (save_purchase(gs, cli, &ship, cost)) {
        char response[128];
        snprintf(response, sizeof(response), "200 Da mua %s voi gia %d coin (So du: %d).\n",
                 item, cost, user->coins);
        send_to_client(cli, response);
    }
}

void cmd_ship_repair(GameServer *gs, ClientSession *cli, int hp_amount) {
    if (cli->user_idx < 0) {
        send_to_client(cli, "401 Vui long dang nhap truoc!\n");
        return;
    }
    if (hp_amount <= 0) {
        send_to_client(cli, "400 Cu phap: SHIP_REPAIR <hp_amount duong>\n");
        return;
    }

    /* Phi thuyen bi ha (HP 0) phai nam ngoai cuoc chien cho toi khi tran dau ket thuc */
    if (battle_user_in_match(gs, cli->user_idx)) {
        send_to_client(cli, "409 Khong the sua chua tau khi dang trong tran dau!\n");
        return;
    }

    const User *user = &gs->users[cli->user_idx];
    Ship ship = user->ship;
    if (ship.hp >= SHIP_MAX_HP) {
        send_to_client(cli, "409 Tau da day HP.\n");
        return;
    }
    long long missing_hp = SHIP_MAX_HP - (long long)ship.hp;
    int repaired_hp = hp_amount < missing_hp ? hp_amount : (int)missing_hp;
    int cost = repaired_hp * COST_REPAIR_PER_HP;
    ship.hp += repaired_hp;

    if (save_purchase(gs, cli, &ship, cost)) {
        char response[128];
        snprintf(response, sizeof(response), "200 Da sua %d HP voi gia %d coin (HP: %d/%d, So du: %d).\n",
                 repaired_hp, cost, ship.hp, SHIP_MAX_HP, user->coins);
        send_to_client(cli, response);
    }
}
