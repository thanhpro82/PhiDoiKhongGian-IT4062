#ifndef LIVE_MATCH_H
#define LIVE_MATCH_H

#include "protocol.h"

/*
 * TRANG THAI MOT TRAN DANG DIEN RA, dung lai tu cac dong "210 FEED <id> STATE|TURN|LOG ..." cua server game.
 *
 * Dich vu OBSERVER (bang tran dau) va client (man hinh xem truc tiep) dung chung module nay, nen hai ben khong the
 * hieu cung mot dong theo hai cach khac nhau. Sau moi dong, trang thai phai bang dung BATTLE_STATUS UI cua server game.
 */
typedef struct {
    char pilot[NAME_LEN];
    int hp;
    int armor;
    int shield;
} LiveShip;

typedef struct {
    unsigned long id;                       /* 0: vi tri trong cua bang */
    char team[2][NAME_LEN];
    int size;                               /* So phi thuyen moi ben */
    LiveShip ships[2 * MAX_TEAM_MEMBERS];   /* [0, size) la doi A, [size, 2 * size) la doi B */
    unsigned turn;
    char pilot[NAME_LEN];                   /* Nguoi dang giu luot */
    long long deadline;                     /* Luot nay het gio luc nao (now_ms) */
    int turn_ms;
    int stale;                              /* OBSERVER: tran co tu truoc khi mat lien lac, chua duoc bao lai */
} LiveMatch;

/* Mot dong LOG. Cac so chi co voi HIT; rieng `shield` con la khien vua bat voi DEFEND. */
typedef struct {
    unsigned turn;
    int at_ms;                              /* Ke tu khi tran bat dau */
    char kind[8];                           /* HIT, DEFEND, PASS, TIMEOUT, SKIP, OFFLINE, ONLINE */
    char actor[NAME_LEN];
    char target[NAME_LEN];
    char weapon[12];
    int damage, shield, armor_lost, hp_lost, hp, armor;
} LiveEvent;

/* Gap doi MAX_MATCHES: ngay sau khi noi lai, cac tran cu chua kip xoa nam canh cac tran server game vua bao */
#define LIVE_SLOTS      (2 * MAX_MATCHES)
#define LIVE_STATE_LEN  1024                /* Du cho 3v3 voi moi ten dai toi da */

/* Tran co so hieu `id` (0: mot vi tri trong), hoac NULL */
LiveMatch *live_find(LiveMatch table[LIVE_SLOTS], unsigned long id);

/*
 * Toan canh <-> cac truong cua STATE:
 *   <doi A> <n> (<phi cong> <hp> <giap>)* <doi B> <n> (...)* TURN <luot> <phi cong> <ms con lai>
 *   MATCH <id> <ms moi luot> SHIELDS <k> (<phi cong> <diem>)*
 */
int  live_parse_state(const char *fields, LiveMatch *m);
void live_format_state(const LiveMatch *m, char buf[LIVE_STATE_LEN]);

/* Ap dung noi dung cua mot dong TURN / LOG len tran. Tra ve 0 neu dong khong dung dinh dang. */
int  live_apply_turn(LiveMatch *m, const char *fields);
int  live_apply_log(LiveMatch *m, const char *fields, LiveEvent *event);

#endif /* LIVE_MATCH_H */
