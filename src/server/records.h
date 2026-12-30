#ifndef RECORDS_H
#define RECORDS_H

#include "protocol.h"
#include <stddef.h>
#include <stdio.h>

/*
 * LICH SU TRAN DAU & THONG KE (Issue #19, #20)
 *
 * data/history.txt la nguon du lieu DUY NHAT: moi tran da ket thuc la dung mot dong, chi ghi noi vao cuoi.
 * Bang thong ke duoc tinh lai tu file nay khi khoi dong va cap nhat bang cung mot ham khi co tran moi, nen
 * thong ke khong the lech voi lich su va mot tran khong the duoc tinh hai lan.
 *
 * Chi server game doc va ghi file nay; cac dich vu di kem hoi qua lenh STATS / LEADERBOARD / HISTORY.
 */
typedef enum { OUTCOME_VICTORY, OUTCOME_SURRENDER, OUTCOME_FORFEIT, OUTCOME_CANCELLED } MatchOutcome;

typedef struct {
    int side;               /* 0 = doi A (gui thach dau), 1 = doi B */
    char user[NAME_LEN];
    long long damage;       /* Sat thuong thuc te da gay ra (giap + HP bi mat, khong tinh phan khien chan) */
    int hp;                 /* HP con lai khi tran ket thuc */
} MatchPilot;

typedef struct {
    unsigned long id;
    long long ended_at;     /* Thoi diem ket thuc (epoch, giay) */
    long long duration_ms;
    int size;               /* 1, 2, 3 = 1v1, 2v2, 3v3 */
    MatchOutcome outcome;
    int winner;             /* 0 = A, 1 = B, -1 = tran bi huy */
    char team[2][NAME_LEN];
    int first_side;         /* Doi duoc di truoc */
    unsigned turns;
    int pilot_count;
    MatchPilot pilots[2 * MAX_TEAM_MEMBERS];
} MatchRecord;

typedef struct {
    char user[NAME_LEN];
    int wins;
    int losses;
    int mode_wins[MAX_TEAM_MEMBERS];    /* So tran thang 1v1, 2v2, 3v3 */
    long long damage;
    /* Cac tran gan nhat cua rieng nguoi nay (vong): nguoi khac dau nhieu toi dau cung khong day chung ra ngoai */
    MatchRecord last[HISTORY_MAX_REPLY + 1];
    unsigned played;                    /* So tran da dau, ke ca tran khong duoc tinh vao thong ke */
} PilotStats;

typedef enum { RANK_WINS, RANK_RATE, RANK_DAMAGE, RANK_1V1, RANK_2V2, RANK_3V3 } RankMetric;

typedef struct {
    MatchRecord recent[HISTORY_RECENT];     /* Vong: cac tran gan nhat cua moi nguoi */
    int recent_count;
    int recent_next;
    PilotStats pilots[MAX_RANKED];
    int pilot_count;
    unsigned long last_id;                  /* So hieu tran lon nhat da gap */
    long long good_size;                    /* Do dai phan hop le cua file (byte) */
    MatchRecord unsaved[MAX_MATCHES];       /* Tran da ket thuc nhung chua ghi duoc (vd: het dia) */
    int unsaved_count;
    const MatchRecord *staged;              /* Tran sap ket thuc trong lan luu accounts.txt nay, xem ben duoi */
} RecordStore;

/*
 * Nap toan bo lich su va cat bo dong cuoi bi ghi do dang (mat dien giua chung). Tra ve so tran, hoac -1 neu
 * khong doc duoc file. Chi server game goi: dich vu PORTAL hoi server game thay vi tu mo file.
 */
int records_load(RecordStore *rs);

/*
 * Tran co duoc tinh vao thong ke khong? SURRENDER va FORFEIT duoc tinh thang / thua nhu VICTORY. Tran bi huy,
 * hoac chua ai gay ra sat thuong nao, thi khong: neu tinh, hai tai khoan cua mot nguoi chi can thach dau roi
 * dau hang lien tuc la dung dau bang ma khong ton gi.
 */
int record_counts(const MatchRecord *match);

/*
 * Cong tran vua ket thuc vao thong ke va ghi xuong file. Tra ve 0 neu chua ghi duoc (se thu lai).
 * match->id duoc cap khi tran BAT DAU, nen cac tran song song co the ket thuc khong theo thu tu id.
 */
int records_add(RecordStore *rs, const MatchRecord *match);

/*
 * Tien thuong nam trong accounts.txt con ket qua tran nam trong history.txt. De server co chet dung giua hai lan
 * ghi thi chung van khop nhau, moi lan luu accounts.txt ghi kem cac tran chua chac chan da vao lich su (`staged`
 * va `unsaved`) duoi dang dong chu thich "#match <tran>". Khi khoi dong, tran nao thieu thi duoc ghi bo sung.
 */
#define PENDING_MATCH "#match "
int  records_write_pending(const RecordStore *rs, FILE *accounts);     /* so tran da ghi kem */
void records_recover(RecordStore *rs, const char *row);

/* Thu ghi lai cac tran con no. Tra ve 1 neu khong con tran nao cho ghi. */
int records_flush(RecordStore *rs);

/* Mot tran <-> mot dong van ban (khong co '\n') */
int record_format(const MatchRecord *match, char *buf, size_t size);
int record_parse(const char *line, MatchRecord *match);

/* Tran gan thu `back` (0 = moi nhat) cua moi nguoi / cua mot phi cong, hoac NULL */
const MatchRecord *records_recent(const RecordStore *rs, int back);
const MatchRecord *records_last(const PilotStats *pilot, int back);
/* Tran con nam trong HISTORY cua it nhat mot phi cong? */
int records_is_listed(const RecordStore *rs, unsigned long id);
const char *record_outcome_name(MatchOutcome outcome);

/* Phi cong da dau it nhat mot tran, hoac NULL */
const PilotStats *records_find(const RecordStore *rs, const char *user);
int  records_metric(const char *name);      /* RankMetric hoac -1 */
const char *records_metric_name(RankMetric metric);
/*
 * Sap xep cac phi cong co it nhat mot tran duoc tinh, tra ve so nguoi. Thu tu: tieu chi duoc chon, so tran thang,
 * ti le thang, sat thuong, cuoi cung la ten theo strcmp, nen ket qua luon xac dinh. Voi RATE, nguoi chua du
 * RATE_MIN_MATCHES tran xep sau.
 */
int  records_rank(const RecordStore *rs, RankMetric metric, int order[MAX_RANKED]);
int  stats_rate_permille(const PilotStats *s);

/* Dien mot dong tra loi hoan chinh */
int  records_format_stats(const RecordStore *rs, const char *user, char *buf, size_t size);
int  records_format_leaderboard(const RecordStore *rs, RankMetric metric, int limit, char *buf, size_t size);
int  records_format_history(const RecordStore *rs, const char *user, int limit, char *buf, size_t size);

#endif /* RECORDS_H */
