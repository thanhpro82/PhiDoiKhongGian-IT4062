#ifndef BATTLE_LOG_H
#define BATTLE_LOG_H

#include "models.h"

/*
 * NHAT KY TRAN DAU (Issue #18) & XEM TRUC TIEP
 *
 * Moi dien bien duoc them dung mot lan bang battle_log_add(), va tu do co:
 *   - lenh BATTLE_LOG: hai doi xem lai, ke ca sau khi ket noi lai hoac khi tran vua ket thuc;
 *   - dong "210 FEED": moi phien da gui WATCH 1 (dich vu OBSERVER);
 *   - bao cao data/battles/<id>.log: tai ve qua dich vu ARCHIVE.
 */
const char *weapon_name(WeaponType w);

/* Ghi mot su kien; `turn` va `at_ms` do ham nay dien */
void battle_log_add(GameServer *gs, Match *m, BattleEvent event);

/* "210 FEED <id tran> <noi dung>" toi moi phien dang theo doi */
void battle_feed(GameServer *gs, const Match *m, const char *format, ...);

/* Ghi bao cao de doc khi tran ket thuc (sau records_add), dong thoi xoa bao cao cu, xem REPORTS_KEPT */
void battle_log_report(const GameServer *gs, const Match *m, const MatchRecord *result);

void cmd_battle_log(GameServer *gs, ClientSession *cli, const char *count);

#endif /* BATTLE_LOG_H */
