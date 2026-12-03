/*
 * MODULE: THACH DAU & CHIEN DAU THEO DOI (CHALLENGE & BATTLE)
 * Phu trach: Thanh vien 3
 * Tham khao dac ta lenh trong docs/PROTOCOL.md (Muc 2.5)
 */

#include "battle.h"
#include "auth.h"
#include "team.h"
#include <stdio.h>
#include <string.h>

void cmd_challenge_send(GameServer *gs, ClientSession *cli, const char *target_team) {
    (void)gs; (void)target_team;
    /* TODO (TV3):
     * 1. Chi Doi truong duoc gui loi moi thach dau, doi chua trong tran dau
     * 2. Kiem tra target_team ton tai, khac doi minh va chua trong tran dau
     * 3. Luu ten doi minh vao opp->pending_challenger
     * 4. Gui thong bao day (210) toi Doi truong doi phuong qua notify_user()
     */
    send_to_client(cli, "501 [TODO - TV3] Chuc nang CHALLENGE_SEND chua duoc cai dat.\n");
}

void cmd_challenge_accept(GameServer *gs, ClientSession *cli, const char *from_team) {
    (void)gs; (void)from_team;
    /* TODO (TV3):
     * 1. Chi Doi truong duoc chap nhan loi moi thach dau khop pending_challenger
     * 2. Tao Match moi trong gs->matches[], gan match_id cho ca 2 doi
     * 3. Gui thong bao 210 bat dau tran dau cho tat ca thanh vien 2 doi qua notify_team()
     */
    send_to_client(cli, "501 [TODO - TV3] Chuc nang CHALLENGE_ACCEPT chua duoc cai dat.\n");
}

void cmd_challenge_decline(GameServer *gs, ClientSession *cli, const char *from_team) {
    (void)gs; (void)from_team;
    /* TODO (TV3): Xoa pending_challenger va gui thong bao tu choi cho doi truong ben gui */
    send_to_client(cli, "501 [TODO - TV3] Chuc nang CHALLENGE_DECLINE chua duoc cai dat.\n");
}

void cmd_battle_status(GameServer *gs, ClientSession *cli) {
    (void)gs;
    /* TODO (TV3): Hien thi HP va Armor cua tat ca phi thuyen thuoc 2 doi trong tran dau */
    send_to_client(cli, "501 [TODO - TV3] Chuc nang BATTLE_STATUS chua duoc cai dat.\n");
}

void cmd_attack(GameServer *gs, ClientSession *cli, const char *target_user, const char *weapon) {
    (void)gs; (void)target_user; (void)weapon;
    /* TODO (TV3):
     * 1. Kiem tra nguoi ban dang trong tran dau va con song (HP > 0)
     * 2. Kiem tra target_user thuoc doi doi phuong va con song (HP > 0)
     * 3. Kiem tra & tru dan/nguon/ten lua theo loai vu khi:
     *    - CANNON30: ton 1 vien ammo30, Dam = 10
     *    - LASER   : can laser_cnt > 0, ton 1 laser_charges, Dam = 100
     *    - MISSILE : ton 1 missiles, Dam = 800
     * 4. Tinh sat thuong: moi 1 diem Armor giam 1 diem Dam, sat thuong du tru vao HP
     * 5. Luu file (auth_save_accounts), thong bao 210 cho 2 doi
     * 6. Neu tat ca phi thuyen doi phuong deu HP == 0 -> thong bao chien thang & ket thuc Match
     */
    send_to_client(cli, "501 [TODO - TV3] Chuc nang ATTACK chua duoc cai dat.\n");
}
