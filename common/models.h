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
    char password_hash[128];
    char token[49];
    long long recover_until;
    long long blocked_until;
    unsigned failures;
    int coins;
    Ship ship;
    int team_id;        /* -1 neu chua tham gia doi nao */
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
    long long challenge_until;
    int ready[MAX_TEAM_MEMBERS];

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

typedef struct {
    int active;
    int team_a_id;
    int team_b_id;
    int turn_side;
    int turn_user;
    int next_member[2];
    unsigned int turn_number;
    long long turn_deadline;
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
    long send_wait_ms;      /* Tong thoi gian Server da phai cho gui du lieu trong vong poll() hien tai */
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
