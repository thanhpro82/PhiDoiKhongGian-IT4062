#ifndef PROTOCOL_H
#define PROTOCOL_H

/* === HEN GIO === (tests/test_expiry.py bien dich lai voi gia tri nho hon bang -D) */
#ifndef RECOVERY_MS
#define RECOVERY_MS         30000   /* Mat mang: giu cho trong tran bang nay lau */
#endif
#ifndef LOBBY_TTL_MS
#define LOBBY_TTL_MS        60000   /* Loi moi vao doi / don xin vao doi / thach dau het han */
#endif
#ifndef BATTLE_TURN_MS
#define BATTLE_TURN_MS      12000   /* Thoi gian moi luot danh */
#endif
#ifndef ACCOUNT_LOCK_SECONDS
#define ACCOUNT_LOCK_SECONDS 60     /* Khoa tai khoan; 0 = khoa han, mo lai bang cach sua Status trong file */
#endif
#ifndef SEND_STALL_MS
#define SEND_STALL_MS       10000   /* Client khong nhan them byte nao trong thoi gian nay -> ngat */
#endif
#ifndef HEARTBEAT_MS
#define HEARTBEAT_MS        10000   /* Client da tung gui PING ma im lang lau hon -> coi nhu mat mang */
#endif
#define HEARTBEAT_SUSPECT_MS (HEARTBEAT_MS * 2 / 5)     /* Im lang lau hon: nguoi co ve duoc noi lai ngay */
#ifndef UPLOAD_TICKET_MS
#define UPLOAD_TICKET_MS    300000  /* Ve tai tep len ARCHIVE */
#endif

/* Cac dich vu di kem: khach im lang lau hon bi ngat de nhuong cho */
#ifndef PORTAL_IDLE_MS
#define PORTAL_IDLE_MS      600000
#endif
#ifndef VAULT_IDLE_MS
#define VAULT_IDLE_MS       60000
#endif
#ifndef STP_IDLE_MS
#define STP_IDLE_MS         30000   /* Phien truyen tep (ARCHIVE) khong nhan duoc goi nao */
#endif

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

/* === MANG (non-blocking, vong dem) === */
#define INPUT_RING_SIZE     (2 * BUFF_SIZE)         /* Du lieu da nhan, chua xu ly cua 1 client */
#define OUTPUT_RING_SIZE    (8 * MAX_RESPONSE_LEN)  /* Du lieu cho gui cua 1 client; day -> ngat client do */
#define LINES_PER_ROUND     32                      /* So lenh toi da cua 1 client moi vong lap (chia deu cho moi nguoi) */
#define CONTACT_BURST       20                      /* So loi moi, don xin, thach dau 1 tai khoan duoc gui lien mot mach... */
#define CONTACT_EVERY_MS    500                     /* ... roi cu bay nhieu lau them mot lan */

/* === TAI KHOAN === */
#define AUTH_WORKERS        4       /* So luong tinh PBKDF2 song song */
#define MAX_LOGIN_FAILURES  3       /* Sai QUA so lan nay lien tiep -> khoa tai khoan (Status 0) */

/* === FILE DU LIEU === */
#define ACCOUNTS_FILE       "data/accounts.txt"
#define QUESTIONS_FILE      "data/questions.txt"
#define HISTORY_FILE        "data/history.txt"      /* Moi dong 1 tran da ket thuc, chi ghi noi them */
#define REPORT_DIR          "data/battles"          /* Bao cao chi tiet tung tran: <id>.log */
#define REPORTS_KEPT        500                     /* Giu bay nhieu bao cao moi nhat, va moi tran con trong HISTORY cua ai do */
#define LOCK_FILE           "data/.lock"            /* Giu khoa suot thoi gian chay: moi thu muc data/ chi mot server */

/* === LICH SU & XEP HANG === */
#define MATCH_ID_MAX        999999999UL
#define MAX_RANKED          (2 * MAX_USERS)     /* So phi cong trong lich su, ke ca nguoi khong con tai khoan */
#define HISTORY_RECENT      1024    /* So tran gan nhat giu trong RAM */
#define HISTORY_MAX_REPLY   16      /* So tran toi da trong 1 phan hoi HISTORY */
#define LEADERBOARD_MAX     50      /* So hang toi da trong 1 phan hoi LEADERBOARD */
#define BATTLE_LOG_REPLY    50      /* So su kien toi da trong 1 phan hoi BATTLE_LOG */
#define RECORD_LINE_LEN     640     /* Do dai toi da 1 dong lich su */
#define RATE_MIN_MATCHES    3       /* Can du so tran nay moi duoc xep tren nguoi khac theo ti le thang */

/* === THONG SO PHI THUYEN & CAN BANG GAME (THEO DE TAI 18) === */
#define SHIP_MAX_HP             1000
#define SHIP_INIT_ARMOR         0
#define SHIP_INIT_CANNON30      1
#define SHIP_INIT_AMMO30        50

#define SHIP_MAX_CANNONS        4   /* Tong phao 30mm + phao laze toi da 4 khau */
#define SHIP_MAX_MISSILES       4   /* Toi da 4 qua ten lua */
#define SHIP_MAX_ARMOR_LAYERS   2   /* Toi da 2 lop giap */

/* Sat thuong vu khi */
#define DAM_CANNON30            200
#define DAM_LASER               400
#define DAM_LASER_EXTRA         100     /* Moi khau phao laze sau khau dau tien lam moi phat manh them */
#define DAM_MISSILE             950

/* Phong thu (DEFEND): khien tam hap thu sat thuong truoc giap, het hieu luc khi toi luot ke tiep cua
 * chinh phi cong do; khong duoc bat trong 2 luot lien tiep cua minh. So lieu: tools/balance_sim.py */
#define DEFEND_SHIELD           400
#define MAX_BATTLE_EVENTS       512     /* So su kien toi da trong nhat ky 1 tran */
#define MAX_PRESENCE_RUN        12      /* So su kien "mat mang", "tro lai" duoc ghi lien nhau */

/* Gia mua trang bi & sua chua (coin). Ly do cua tung con so: docs/BALANCE.md */
#define COST_AMMO30_BOX         100     /* 100 coin / thung 50 vien */
#define AMMO30_PER_BOX          50
#define COST_LASER_CANNON       900     /* 900 coin / 1 khau laze */
#define COST_LASER_POWER        100     /* 100 coin / 1 bo nguon (10 lan ban) */
#define LASER_SHOTS_PER_POWER   10
#define COST_MISSILE            800     /* 800 coin / 1 qua ten lua */
#define COST_ARMOR_BASIC        1000    /* 1000 coin / giap co ban (+500 Armor) */
#define ARMOR_BASIC_VAL         500
#define COST_ARMOR_REINFORCED   2500    /* 2500 coin / giap tang cuong (+1500 Armor) */
#define ARMOR_REINFORCED_VAL    1500
#define COST_REPAIR_PER_HP      1       /* 1 coin / 1 diem HP */

/* Phan thuong ruong kho bau (coin) */
#define REWARD_CHEST_BRONZE     150
#define REWARD_CHEST_SILVER     500
#define REWARD_CHEST_GOLD       2000

/* Thuong chien thang (coin) toi da cho MOI thanh vien doi thang: (tong sat thuong cua doi / so nguoi), xem
 * pay_reward() trong battle.c. Ha hai doi thu con day HP thi luon dat muc toi da. */
#define REWARD_BATTLE_WIN       1000

#endif /* PROTOCOL_H */
