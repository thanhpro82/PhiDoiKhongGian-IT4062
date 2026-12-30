#ifndef MODELS_H
#define MODELS_H

#include "compat.h"
#include "protocol.h"
#include "records.h"

typedef struct {
    int hp;
    int armor;
    int cannon30_cnt;   /* Mac dinh 1 khau */
    int ammo30;         /* Mac dinh 50 vien */
    int laser_cnt;      /* So khau phao laze */
    int laser_charges;  /* Tong so lan ban laze con lai */
    int missiles;       /* So qua ten lua (toi da 4) */
    int armor_layers;   /* So lop giap da trang bi (toi da 2) */
} Ship;

typedef struct {
    char username[NAME_LEN];
    char password_hash[128];
    char token[49];         /* Ve khoi phuc phien moi nhat (lenh SESSION / RESUME) */
    char old_token[49];     /* Ve vua doi: con dung duoc toi khi client chung to da nhan ve moi */
    long long recover_until;/* Khac 0: mat mang, giu cho den thoi diem nay (now_ms) */
    char upload_ticket[49]; /* Ve tai tep len dich vu ARCHIVE */
    long long upload_until;
    int missed_result;      /* 1 neu tran vua roi da ket thuc ma chua chac phi cong nay biet ket qua */
    long long contact_clock;/* Gioi han so loi moi gui cho nguoi khac, xem may_contact() */
    int status;             /* 1: hoat dong, 0: bi khoa (luu trong accounts.txt) */
    long long locked_until; /* Thoi diem tu mo khoa (epoch, giay); 0 khi status = 0 nghia la khoa han */
    int failures;           /* So lan sai mat khau lien tiep */
    int checking;           /* 1 neu dang co mot lan kiem tra mat khau cua tai khoan nay o luong phu */
    int coins;
    Ship ship;
    int team_id;        /* -1 neu chua tham gia doi nao */
    unsigned char quiz_seen[MAX_QUESTIONS];
    int quiz_last[4];  /* question index + 1; retained across sessions */
} User;

typedef struct {
    int active;
    char name[NAME_LEN];
    char leader[NAME_LEN];
    char members[MAX_TEAM_MEMBERS][NAME_LEN];
    int member_count;

    /* Danh sach nguoi choi duoc doi truong moi */
    char invites[MAX_PENDING_ITEMS][NAME_LEN];
    int invite_count;
    long long invite_until[MAX_PENDING_ITEMS];
    int ready[MAX_TEAM_MEMBERS];

    /* Danh sach nguoi choi xin gia nhap doi (cho doi truong duyet) */
    char join_requests[MAX_PENDING_ITEMS][NAME_LEN];
    int request_count;
    long long request_until[MAX_PENDING_ITEMS];

    /*
     * Loi thach dau cua doi o vi tri i gui doi nay con han toi challenge_until[i] (0: khong co). Bi tu choi thi loi do
     * khong tra loi duoc nua, nhung doi i chi duoc gui lai khi no het han. Nhieu doi cung gui duoc, nen khong ai
     * chiem cho cua ai.
     */
    long long challenge_until[MAX_TEAMS];
    int challenge_refused[MAX_TEAMS];
    int match_id;       /* Vi tri trong matches[], -1 neu khong dang trong tran dau */

    /* Dau lai (REMATCH): nhan dang doi bang so hieu, vi ten co the duoc doi khac dung lai */
    unsigned long serial;
    unsigned long last_opponent;    /* serial cua doi thu trong tran vua roi (0: chua dau) */
    unsigned long last_match;       /* So hieu tran vua roi */
    int rematch_second;             /* 1 neu khi dau lai doi nay di sau */
} Team;

typedef enum {
    CHEST_NONE = 0,
    CHEST_BRONZE,
    CHEST_SILVER,
    CHEST_GOLD
} ChestTier;

typedef struct {
    ChestTier tier;
    char question[256];
    char answer[64];
} QuizQuestion;

typedef enum { WEAPON_NONE = 0, WEAPON_CANNON30, WEAPON_LASER, WEAPON_MISSILE } WeaponType;

typedef enum { EVENT_HIT, EVENT_DEFEND, EVENT_PASS, EVENT_TIMEOUT, EVENT_SKIP, EVENT_OFFLINE, EVENT_ONLINE } EventKind;

/* Mot dong trong nhat ky tran dau */
typedef struct {
    EventKind kind;
    unsigned turn;
    int at_ms;              /* Ke tu khi tran bat dau */
    int actor;              /* Vi tri trong users[] */
    int target;             /* Cac truong duoi day chi dung cho EVENT_HIT (va shield cho EVENT_DEFEND) */
    WeaponType weapon;
    int damage;             /* Sat thuong cua vu khi */
    int shield;             /* Phan khien hap thu; EVENT_DEFEND: khien vua bat */
    int armor_lost;
    int hp_lost;
    int hp;                 /* Muc tieu con lai */
    int armor;
} BattleEvent;

/* Mot phi thuyen trong tran */
typedef struct {
    int uid;                /* Vi tri trong users[] */
    long long damage;       /* Tong sat thuong thuc te da gay ra: giap + HP bi mat, khong tinh khien */
    int shield;             /* Khien con lai cua lenh DEFEND */
    int defended;           /* 1 neu luot gan nhat cua phi cong nay la DEFEND: chua duoc bat lai */
} Fighter;

typedef struct {
    int active;
    unsigned long id;       /* So hieu tran, dung chung cho thong bao, lich su va bao cao */
    int team_a_id;          /* Doi gui thach dau (ben 0) */
    int team_b_id;          /* Doi chap nhan (ben 1) */
    int size;               /* So phi thuyen moi ben */
    Fighter fighters[2 * MAX_TEAM_MEMBERS]; /* [0, size) la ben 0, [size, 2 * size) la ben 1 */
    int first_side;
    long long started_at;   /* now_ms() */

    int turn_side;
    int turn_user;
    int next_member[2];
    unsigned int turn_number;
    long long turn_deadline;

    BattleEvent events[MAX_BATTLE_EVENTS];  /* Vong: khi day, su kien cu nhat bi ghi de */
    unsigned event_count;                   /* Tong so su kien tu dau tran */
} Match;

typedef enum { FIRST_RANDOM, FIRST_CHALLENGER, FIRST_DEFENDER } FirstTurnRule;

/* Vong dem: `length` byte bat dau tu `head`, quay vong ve dau mang (xem server/net.c) */
typedef struct {
    unsigned head;
    unsigned length;
    char data[INPUT_RING_SIZE];
} InputRing;

typedef struct {
    unsigned head;
    unsigned length;
    char data[OUTPUT_RING_SIZE];
} OutputRing;

typedef struct {
    unsigned long id;       /* So hieu khong lap lai: ket qua tu luong phu tim lai dung phien */
    socket_t sock;
    char ip[64];
    int port;
    int local;              /* 1 neu ket noi tu chinh may chay server (cac dich vu di kem) */

    int user_idx;           /* -1 neu chua dang nhap */
    int active_question_idx;/* -1 neu khong dang mo ruong */

    InputRing in;
    OutputRing out;
    long long last_progress;/* Lan cuoi client nhan them du lieu (de phat hien client treo) */
    int discarding;         /* 1 neu dang bo qua phan con lai cua 1 dong qua dai */
    int busy;               /* 1 neu dang cho luong phu tinh mat khau: lenh sau phai doi de giu thu tu */
    int more;               /* 1 neu con dong lenh da nhan nhung chua xu ly */
    int eof;                /* 1 neu client da gui xong (hoac QUIT): tra loi not lenh con lai roi moi ngat */
    int closing;            /* 1 neu phien can bi ngat (vd: client khong doc du lieu) */
    int watching;           /* 1 neu nhan dien bien moi tran dau (lenh WATCH, dung boi dich vu OBSERVER) */
    int heartbeat;          /* 1 neu client co gui PING dinh ky: im lang qua HEARTBEAT_MS nghia la mat mang */
    long long last_heard;   /* Lan cuoi nhan duoc du lieu */
} ClientSession;

/* Trang thai dung chung cua toan bo Server */
typedef struct {
    User users[MAX_USERS];
    int user_count;
    unsigned saves;                 /* So lan da ghi accounts.txt */
    int unsaved;                    /* Lan ghi gan nhat that bai: moi giay ghi lai mot lan */

    Team teams[MAX_TEAMS];
    int team_count;

    QuizQuestion questions[MAX_QUESTIONS];
    int question_count;

    Match matches[MAX_MATCHES];
    int match_count;
    unsigned long last_match_id;
    unsigned long last_team_serial;
    FirstTurnRule first_turn;
    int turn_ms;                    /* BATTLE_TURN_MS, tru khi server chay voi --turn-seconds */
    RecordStore records;    /* Lich su tran dau va thong ke */

    ClientSession clients[MAX_CLIENTS];
    int client_count;
} GameServer;

/* Ham tien ich gui thong diep cho 1 client hoac theo username (dinh nghia trong server/main.c) */
int send_to_client(ClientSession *cli, const char *msg);
void notify_user(GameServer *gs, const char *username, const char *msg);
void notify_team(GameServer *gs, int team_id, const char *msg);

#endif /* MODELS_H */
