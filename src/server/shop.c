/*
 * MODULE: CUA HANG TRANG BI & SUA CHUA TAU (SHOP / REPAIR)
 * Phu trach: Thanh vien 2
 * Tham khao dac ta lenh trong docs/PROTOCOL.md (Muc 2.4) va common/protocol.h
 */

#include "shop.h"
#include "auth.h"
#include <stdio.h>
#include <string.h>

void cmd_shop_buy(GameServer *gs, ClientSession *cli, const char *item) {
    (void)gs; (void)item;
    /* TODO (TV2):
     * Kiem tra dang nhap, du coin va gioi han trang bi tren phi thuyen:
     * - AMMO30           : 100 coin  -> +50 vien dan 30mm
     * - LASER            : 1000 coin -> +1 khau phao laze (tong cannon30_cnt + laser_cnt <= 4)
     * - POWER            : 100 coin  -> +10 lan ban laze (can co >= 1 phao laze)
     * - MISSILE          : 2000 coin -> +1 ten lua (missiles <= 4)
     * - ARMOR_BASIC      : 1000 coin -> +500 Armor, +1 lop giap (armor_layers <= 2)
     * - ARMOR_REINFORCED : 2000 coin -> +1500 Armor, +1 lop giap (armor_layers <= 2)
     * Sau khi mua thanh cong, goi auth_save_accounts(gs) de luu file.
     */
    send_to_client(cli, "501 [TODO - TV2] Chuc nang SHOP_BUY chua duoc cai dat.\n");
}

void cmd_ship_repair(GameServer *gs, ClientSession *cli, int hp_amount) {
    (void)gs; (void)hp_amount;
    /* TODO (TV2):
     * 1. Kiem tra dang nhap va hp_amount > 0
     * 2. Tinh luong HP con thieu (SHIP_MAX_HP - u->ship.hp), khong sua vuot 1000 HP
     * 3. Tinh chi phi = hp_thuc_sua * COST_REPAIR_PER_HP (1 coin / 1 HP)
     * 4. Tru coin, cong HP, goi auth_save_accounts(gs) va phan hoi 200
     */
    send_to_client(cli, "501 [TODO - TV2] Chuc nang SHIP_REPAIR chua duoc cai dat.\n");
}
