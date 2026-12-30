#ifndef AUTH_H
#define AUTH_H

#include "models.h"
#include "workers.h"

void auth_init_default_ship(Ship *ship);
int  auth_load_accounts(GameServer *gs);
int  auth_save_accounts(GameServer *gs);
int  auth_find_user(const GameServer *gs, const char *username);

void cmd_register(GameServer *gs, ClientSession *cli, const char *user, const char *pass);
void cmd_login(GameServer *gs, ClientSession *cli, const char *user, const char *pass);
/* REGISTER / LOGIN chi gui viec cho luong phu; vong lap chinh goi ham nay khi co ket qua */
void auth_finish_job(GameServer *gs, const PasswordJob *job);
/* Phien dang cho ket qua mat khau da ngat ket noi: bo viec cua no neu chua bat dau */
void auth_client_gone(GameServer *gs, unsigned long client_id);
/* AUTH: dich vu di kem hoi xem mat khau dung khong ma khong mo phien phi cong; chung luat khoa voi LOGIN */
void cmd_auth(GameServer *gs, ClientSession *cli, const char *user, const char *pass);
/* Mo khoa cac tai khoan da het thoi gian khoa, huy cac ve khoi phuc da het han giu cho */
void auth_tick(GameServer *gs);
/* Thoi diem (now_ms) gan nhat mot phi cong mat mang het han giu cho, hoac -1 neu khong co ai */
long long auth_next_deadline(const GameServer *gs);
/* Phien da ket thuc han (dang xuat, QUIT, het han giu cho): moi ve cua no het tac dung */
void auth_forget_session(User *u);
void cmd_logout(GameServer *gs, ClientSession *cli);
/* Ve tai tep len dich vu ARCHIVE: phi cong xin bang TICKET, dich vu doi ve lay ten bang TICKET_CHECK */
void cmd_ticket(GameServer *gs, ClientSession *cli);
void cmd_ticket_check(GameServer *gs, ClientSession *cli, const char *ticket);
/* SESSION (ticket = NULL): cap ve khoi phuc; RESUME <ticket>: tiep tuc phien cu tren ket noi moi */
void cmd_session(GameServer *gs, ClientSession *cli, const char *ticket);
void cmd_status(GameServer *gs, ClientSession *cli);

#endif /* AUTH_H */
