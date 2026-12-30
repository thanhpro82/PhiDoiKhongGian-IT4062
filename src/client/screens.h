#ifndef SCREENS_H
#define SCREENS_H

/* TRINH BAY: doi cac dong cua giao thuc game thanh bang va cau chu. Dong nao khong hieu thi in nguyen van. */

/* Thay ky tu dieu khien bang '?': du lieu tu mang khong duoc phep dieu khien terminal */
void make_printable(char *text);

/* Phan hoi cua mot lenh: bang neu la STATS, LEADERBOARD, HISTORY hoac BATTLE_LOG, con lai moi muc mot dong */
void show_reply(const char *reply);

/* Thong bao day, da bo ma "210 ". `user` la phi cong dang choi o cua so nay. */
void show_notice(const char *text, const char *user);

#endif /* SCREENS_H */
