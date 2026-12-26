#ifndef MODELS_H
#define MODELS_H

#include "compat.h"
#include "protocol.h"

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
    char password[NAME_LEN];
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

    /* Danh sach nguoi choi xin gia nhap doi (cho doi truong duyet) */
    char join_requests[MAX_PENDING_ITEMS][NAME_LEN];
    int request_count;

    /* Ten doi dang gui loi moi thach dau toi doi nay (rong neu khong co) */
    char pending_challenger[NAME_LEN];
    int match_id;       /* -1 neu khong dang trong tran dau */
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

typedef enum { WEAPON_NONE, WEAPON_CANNON30, WEAPON_LASER, WEAPON_MISSILE } WeaponType;

typedef struct {
    int uid, side, seq;
    double x, y;
    int dx, dy, aim_x, aim_y;
    WeaponType weapon;
    int trigger, tap, expires, ready, streaming;
} Pilot;

typedef struct {
    int owner, damage;
    WeaponType weapon;
    double x, y, vx, vy;
} Shot;

typedef struct {
    int active, team_a_id, team_b_id;
    unsigned id;
    long long next_step;
    int tick, pilot_count, shot_count;
    Pilot pilots[MAX_PILOTS];
    Shot shots[MAX_SHOTS];
} Match;

typedef struct {
    socket_t sock;
    char ip[64];
    int port;

    int user_idx;           /* -1 neu chua dang nhap */
    int active_question_idx;/* -1 neu khong dang mo ruong */

    char recv_buf[BUFF_SIZE];
    int recv_len;
    int discarding;         /* 1 neu dang bo qua phan con lai cua 1 dong qua dai */
    int closing;            /* 1 neu phien can bi ngat (vd: client khong doc du lieu) */
    char output[32768];
    int queued;
} ClientSession;

/* Trang thai dung chung cua toan bo Server */
typedef struct {
    User users[MAX_USERS];
    int user_count;

    Team teams[MAX_TEAMS];
    int team_count;

    QuizQuestion questions[MAX_QUESTIONS];
    int question_count;

    Match matches[MAX_MATCHES];
    int match_count;

    ClientSession clients[MAX_CLIENTS];
    int client_count;
} GameServer;

/* Ham tien ich gui thong diep cho 1 client hoac theo username (dinh nghia trong server/main.c) */
int send_to_client(ClientSession *cli, const char *msg);
void notify_user(GameServer *gs, const char *username, const char *msg);
void notify_team(GameServer *gs, int team_id, const char *msg);

#endif /* MODELS_H */
