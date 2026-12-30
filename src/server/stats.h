#ifndef STATS_H
#define STATS_H

#include "models.h"

/* THONG KE, XEP HANG & LICH SU (Issue #19, #20): lop lenh mong tren records.c */
void cmd_stats(GameServer *gs, ClientSession *cli, const char *user);
void cmd_leaderboard(GameServer *gs, ClientSession *cli, const char *arg1, const char *arg2);
void cmd_history(GameServer *gs, ClientSession *cli, const char *arg1, const char *arg2);

#endif /* STATS_H */
