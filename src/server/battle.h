#ifndef BATTLE_H
#define BATTLE_H

#include "models.h"

void cmd_challenge_send(GameServer *gs, ClientSession *cli, const char *target_team);
void cmd_challenge_accept(GameServer *gs, ClientSession *cli, const char *from_team);
void cmd_challenge_decline(GameServer *gs, ClientSession *cli, const char *from_team);
void cmd_rematch(GameServer *gs, ClientSession *cli);
void cmd_battle_status(GameServer *gs, ClientSession *cli, int for_ui);

/* Hanh dong trong luot. `turn` la so luot tuy chon ("" neu khong co): lenh bi tu choi khi luot da doi. */
void cmd_attack(GameServer *gs, ClientSession *cli, const char *target_user, const char *weapon, const char *turn);
void cmd_fire(GameServer *gs, ClientSession *cli, const char *code, const char *turn);
void cmd_defend(GameServer *gs, ClientSession *cli, const char *turn);
void cmd_battle_pass(GameServer *gs, ClientSession *cli, const char *turn);
void cmd_watch(GameServer *gs, ClientSession *cli, const char *value);
void battle_tick(GameServer *gs);
/* Thoi diem (now_ms) luot choi gan nhat het gio, hoac -1 neu khong co */
long long battle_next_deadline(const GameServer *gs);
/* Doi truong dau hang: doi phuong thang ngay va duoc thuong theo sat thuong da gay ra */
void cmd_battle_surrender(GameServer *gs, ClientSession *cli);

/* Tra ve 1 neu nguoi choi user_idx thuoc mot doi dang trong tran dau */
int  battle_user_in_match(const GameServer *gs, int user_idx);

/*
 * Goi khi nguoi choi user_idx roi mang (LOGOUT / mat ket noi) hoac dang nhap / khoi phuc phien.
 * Khi roi mang, phien phai da duoc go dang nhap (user_idx = -1) truoc khi goi.
 */
void battle_on_player_offline(GameServer *gs, int user_idx);
void battle_on_player_online(GameServer *gs, int user_idx);
/* Phi cong vua co ket noi moi: gui lai ket qua tran vua roi neu chua chac ho da biet */
void battle_resend_result(GameServer *gs, int user_idx);

/* Doi `t` dang co mot loi thach dau cua doi o vi tri `from` cho tra loi */
int battle_is_challenged(const Team *t, int from);
/* Doi `tid` vao tran hoac giai tan: huy moi loi thach dau no gui va nhan, bao cho cac doi kia. `reason`: "da vao tran" */
void battle_cancel_challenges(GameServer *gs, int tid, const char *reason);

#endif /* BATTLE_H */
