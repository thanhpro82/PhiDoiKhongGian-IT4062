#ifndef STP_H
#define STP_H

#include "compat.h"

#include <stdint.h>

/*
 * STP: GIAO THUC TRUYEN TEP TIN CAY TREN UDP (HW5 - Bai 2), dung chung cho dich vu ARCHIVE va client.
 *
 * Module nay khong dung toi socket va dong ho: nguoi goi dua vao goi vua nhan va thoi diem hien tai, roi lay ra goi
 * can gui. Nho vay hai phia dung chung mot ben gui (StpSender) va mot ben nhan (StpReceiver).
 * Dien bien mot phien, cac moc hen gio va cach xu ly tung su co: docs/services/ARCHIVE.md
 *
 *   byte  0      2   3      4       8     12    16      18      22
 *         | "ST" | 1 | loai | phien | seq | ack | do dai | CRC32 | 0..1200 byte du lieu     (so theo thu tu byte mang)
 */
#define STP_HEADER      22
#define STP_PAYLOAD     1200    /* Goi IP dai nhat 1250 byte: khong bi phan manh tren cac duong truyen thuong gap */
#define STP_PACKET_MAX  (STP_HEADER + STP_PAYLOAD)
#define STP_WINDOW      64      /* So khoi toi da dang tren duong, bang so bit cua ban do trong goi ACK */
#define STP_MAX_FILE    (5L * 1024 * 1024)
#define STP_NAME_MAX    64

enum {
    STP_OPEN = 1,   /* client -> server: yeu cau dang van ban, ack = cookie (0: chua co) */
    STP_COOKIE,     /* server -> client: seq = cookie phai gui lai de chung minh dia chi la that */
    STP_DATA,       /* seq = so thu tu khoi, ack = kich thuoc ca tep */
    STP_END,        /* Khoi nam sau khoi du lieu cuoi cung: du lieu = CRC32 cua ca tep, ack = kich thuoc */
    STP_ACK,        /* ack = khoi dau tien con thieu, du lieu = ban do 64 bit cua cac khoi sau do */
    STP_RESULT,     /* server -> client: cau tra loi cuoi cung dang van ban "<ma> ..." */
    STP_RESET       /* Hai chieu: phien nay khong con */
};

typedef struct {
    int type;
    uint32_t session, seq, ack;
    size_t length;
    const uint8_t *payload;
} StpPacket;

/* Dong goi vao `out`; payload = NULL: du lieu da nam san tai out + STP_HEADER. Tra ve do dai ca goi. */
size_t stp_pack(uint8_t out[STP_PACKET_MAX], int type, uint32_t session, uint32_t seq, uint32_t ack,
                const void *payload, size_t length);
/* Tra ve 0 neu day khong phai mot goi STP nguyen ven */
int stp_unpack(const uint8_t *data, size_t size, StpPacket *p);

uint32_t stp_crc32(uint32_t crc, const void *data, size_t size);
/* So ngau nhien khong doan truoc duoc */
uint32_t stp_random(void);
/* Ten tep an toan tren ca Linux lan Windows: 1-64 ky tu [A-Za-z0-9._-], khong co dau cham o hai dau, khong phai ten thiet bi */
int stp_valid_name(const char *name);

/* === NOI DUNG DANG TRUYEN: mot tep, hoac mot vung nho (danh sach tep) === */
#ifdef _WIN32
    typedef HANDLE StpFile;
    #define STP_NO_FILE INVALID_HANDLE_VALUE
#else
    typedef int StpFile;
    #define STP_NO_FILE (-1)
#endif

typedef struct {
    char *memory;       /* Khac NULL: vung nho cua nguoi goi, du cho ca noi dung */
    StpFile file;
} StpStore;

/* Mo tep thuong de doc. Tra ve kich thuoc, hoac -1. Nguoi khac van thay va xoa duoc tep trong khi no dang duoc doc. */
long long stp_open(StpStore *store, const char *path);
/* Tao tep moi; that bai neu da co */
int stp_create(StpStore *store, const char *path);
void stp_close(StpStore *store);

/* === BEN GUI === */
typedef struct {
    long long sent_at;
    uint32_t order;             /* Goi thu may ma ben gui da phat di */
    uint8_t state;
    uint8_t resent;
} StpSlot;

typedef struct {
    uint32_t session;
    StpStore source;
    uint32_t size, blocks;      /* Khoi 0..blocks-1: du lieu; khoi `blocks`: END */
    uint32_t base, next;        /* Cac khoi truoc base da toi noi; next chua tung duoc gui */
    StpSlot slots[STP_WINDOW];  /* Cac khoi trong [base, next) */
    int in_flight;
    long long timer;            /* Moc tinh han gui lai */
    uint32_t order;             /* So goi da phat */
    uint32_t arrived;           /* order lon nhat biet chac da toi noi */
    uint32_t reduced;           /* order luc cua so bi thu nho gan nhat */
    double window, threshold;   /* So khoi duoc phep o tren duong; duoi threshold thi tang nhanh */
    double rtt, deviation;
    int measured, rto;
    uint32_t crc;               /* CRC32 cua phan da gui lan dau */
    uint32_t resent;            /* So lan phai gui lai, de bao cho nguoi dung */
} StpSender;

void stp_sender_start(StpSender *s, uint32_t session, StpStore source, uint32_t size);
/* Goi ke tiep can gui ngay luc nay: tra ve do dai, 0 neu phai cho, -1 neu khong doc duoc noi dung */
int stp_sender_next(StpSender *s, long long now, uint8_t out[STP_PACKET_MAX]);
/* Thoi diem can goi lai stp_sender_next(): 0 neu ngay bay gio */
long long stp_sender_wake(const StpSender *s);
/* Tra ve 1 neu goi ACK nay cho biet them khoi da toi noi */
int stp_sender_ack(StpSender *s, const StpPacket *p, long long now);
int stp_sender_done(const StpSender *s);

/* === BEN NHAN === */
typedef struct {
    uint32_t session;
    StpStore target;
    uint32_t size, blocks;
    uint32_t next;              /* Khoi dau tien con thieu */
    uint64_t seen;              /* Bit i: da co khoi next + i */
    uint32_t crc, expected;     /* CRC32 cua cac khoi truoc next; gia tri ben gui bao trong END */
    int ack_due;                /* Dang no ben gui mot goi ACK */
} StpReceiver;

void stp_receiver_start(StpReceiver *r, uint32_t session, StpStore target, uint32_t size);
/* Nhan goi DATA / END: 1 neu co them khoi moi, 0 neu goi lap hoac khong hop le, -1 neu khong ghi duoc noi dung */
int stp_receiver_take(StpReceiver *r, const StpPacket *p);
size_t stp_receiver_ack(StpReceiver *r, uint8_t out[STP_PACKET_MAX]);
int stp_receiver_done(const StpReceiver *r);
/* Sau khi da du moi khoi: ca tep co dung CRC32 khong */
int stp_receiver_intact(const StpReceiver *r);

#endif /* STP_H */
