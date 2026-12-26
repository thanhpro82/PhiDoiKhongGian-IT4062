#ifndef PROTOCOL_H
#define PROTOCOL_H

/* === GIOI HAN HE THONG === */
#define MAX_CLIENTS         128
#define MAX_USERS           256
#define MAX_TEAMS           64
#define MAX_TEAM_MEMBERS    3
#define MAX_PENDING_ITEMS   16
#define MAX_QUESTIONS       128
#define MAX_MATCHES         32
#define BUFF_SIZE           2048    /* Do dai toi da 1 dong lenh Client -> Server */
#define MAX_RESPONSE_LEN    8192    /* Do dai toi da 1 dong phan hoi Server -> Client */
#define NAME_LEN            32

/* === FILE DU LIEU === */
#define ACCOUNTS_FILE       "data/accounts.txt"
#define QUESTIONS_FILE      "data/questions.txt"

/* === THONG SO PHI THUYEN & CAN BANG GAME (THEO DE TAI 18) === */
#define SHIP_MAX_HP             1000
#define SHIP_INIT_ARMOR         0
#define SHIP_INIT_CANNON30      1
#define SHIP_INIT_AMMO30        50

#define SHIP_MAX_CANNONS        4   /* Tong phao 30mm + phao laze toi da 4 khau */
#define SHIP_MAX_MISSILES       4   /* Toi da 4 qua ten lua */
#define SHIP_MAX_ARMOR_LAYERS   2   /* Toi da 2 lop giap */

/* Sat thuong vu khi */
#define DAM_CANNON30            10
#define DAM_LASER               100
#define DAM_MISSILE             800
#define BATTLE_STEP_MS          20
#define MAX_PILOTS              (2 * MAX_TEAM_MEMBERS)
#define MAX_SHOTS               128

/* Gia mua trang bi & sua chua (coin) */
#define COST_AMMO30_BOX         100     /* 100 coin / thung 50 vien */
#define AMMO30_PER_BOX          50
#define COST_LASER_CANNON       1000    /* 1000 coin / 1 khau laze */
#define COST_LASER_POWER        100     /* 100 coin / 1 bo nguon (10 lan ban) */
#define LASER_SHOTS_PER_POWER   10
#define COST_MISSILE            2000    /* 2000 coin / 1 qua ten lua */
#define COST_ARMOR_BASIC        1000    /* 1000 coin / giap co ban (+500 Armor) */
#define ARMOR_BASIC_VAL         500
#define COST_ARMOR_REINFORCED   2000    /* 2000 coin / giap tang cuong (+1500 Armor) */
#define ARMOR_REINFORCED_VAL    1500
#define COST_REPAIR_PER_HP      1       /* 1 coin / 1 diem HP */

/* Phan thuong ruong kho bau (coin) */
#define REWARD_CHEST_BRONZE     100
#define REWARD_CHEST_SILVER     500
#define REWARD_CHEST_GOLD       2000

/* Thuong chien thang (coin) cho MOI thanh vien doi thang khi ha toan bo phi thuyen doi phuong.
 * Thang do doi phuong bo cuoc / dau hang khong duoc thuong (tranh thong dong cay coin). */
#define REWARD_BATTLE_WIN       1000

#endif /* PROTOCOL_H */
