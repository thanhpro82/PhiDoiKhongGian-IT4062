#ifndef BATTLE_H
#define BATTLE_H

#include "models.h"

void cmd_challenge_send(GameServer *gs, ClientSession *cli, const char *target_team);
void cmd_challenge_accept(GameServer *gs, ClientSession *cli, const char *from_team);
void cmd_challenge_decline(GameServer *gs, ClientSession *cli, const char *from_team);
void cmd_battle_status(GameServer *gs, ClientSession *cli, int for_ui);
void cmd_attack(GameServer *gs, ClientSession *cli, const char *target_user, const char *weapon);
void cmd_input(GameServer *gs, ClientSession *cli, const char *line);
void battle_tick(GameServer *gs);
long long now_ms(void);
/* Doi truong dau hang: doi phuong thang ngay, khong ai duoc thuong coin */
void cmd_battle_surrender(GameServer *gs, ClientSession *cli);

/* Tra ve 1 neu nguoi choi user_idx thuoc mot doi dang trong tran dau */
int  battle_user_in_match(const GameServer *gs, int user_idx);

/*
 * Goi khi nguoi choi user_idx roi mang (LOGOUT / mat ket noi).
 * Phien cua nguoi choi phai da duoc go dang nhap (user_idx = -1) truoc khi goi.
 * Neu doi cua ho khong con ai truc tuyen trong tran -> doi do bi xu thua (bo cuoc).
 */
void battle_on_player_offline(GameServer *gs, int user_idx);

/*
 * Goi truoc khi doi team_id bi giai tan: huy moi loi moi thach dau ma doi nay
 * da gui toi cac doi khac (tranh viec doi moi trung ten "thua ke" loi moi cu).
 */
void battle_on_team_disband(GameServer *gs, int team_id);

#endif /* BATTLE_H */
