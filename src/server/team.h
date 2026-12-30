#ifndef TEAM_H
#define TEAM_H

#include "models.h"

/* === DUNG CHUNG VOI battle.c === */

/* Phi cong cua phien nay, hoac NULL (da tra loi 401) */
User *require_logged_in(GameServer *gs, ClientSession *cli);
/*
 * Loi moi, don xin vao doi, thach dau, san sang va RESUME deu lam hien thong bao o may nguoi khac. Moi tai khoan chi
 * duoc gui lien mot mach CONTACT_BURST lan, sau do cu CONTACT_EVERY_MS them mot lan. Khong co gioi han nay thi mot
 * nguoi lap lai TEAM_CREATE / TEAM_INVITE / TEAM_LEAVE se lam day hang doi cua nguoi nhan, khien nguoi do bi ngat ket
 * noi. Goi ngay truoc khi gui; tra ve 0 neu phai doi. may_contact() da tra loi 429 giup.
 */
int spend_contact(User *u);
int may_contact(GameServer *gs, ClientSession *cli);
/* Noi them vao chuoi dang dai `*pos`, khong bao gio tran `buf` */
void append_fmt(char *buf, size_t buf_size, size_t *pos, const char *fmt, ...);
/* Bao cho ca doi, tru hai nguoi (NULL neu khong tru ai) */
void notify_team_except(GameServer *gs, int team_id, const char *exclude1, const char *exclude2, const char *msg);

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

void team_expire(GameServer *gs);
int team_all_ready(const Team *t);
void cmd_team_ready(GameServer *gs, ClientSession *cli, const char *value);

/* Goi khi nguoi choi user_idx roi mang (LOGOUT / mat ket noi): neu ho la Doi truong va doi con thanh vien
 * truc tuyen, quyen Doi truong duoc chuyen cho thanh vien truc tuyen dau tien. Neu ho con duoc giu cho
 * (recover_until) thi viec chuyen quyen doi toi khi het han: rot mang vai giay khong lam mat doi. */
void team_on_player_offline(GameServer *gs, int user_idx);
void team_on_seat_expired(GameServer *gs, int user_idx);

/* Goi sau khi nguoi choi user_idx dang nhap: neu Doi truong cua doi ho dang ngoai tuyen,
 * nguoi vua dang nhap tiep quan quyen Doi truong (tranh doi bi "mat" Doi truong). */
void team_on_player_online(GameServer *gs, int user_idx);

#endif /* TEAM_H */
