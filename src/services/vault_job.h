#ifndef VAULT_JOB_H
#define VAULT_JOB_H

#include "vault.h"

/*
 * DICH VU VAULT, phan chung cua hai mo hinh server
 *
 * vault_job_* lam cac buoc B3 - B5 cua bai cho mot tep: luu vao tep tam, ma hoa / giai ma, doc ket qua, xoa. Hai
 * engine chi con khac nhau o cach cho mang: vault_threads.c (HW6: moi khach mot luong, goi ham bi chan) va
 * vault_poll.c (HW7: mot luong, moi khach mot may trang thai).
 *
 * TU CHOI: tra loi Opcode 3 roi close() ngay la SAI. Neu client con dang gui, du lieu chua doc lam close() gui RST va
 * RST xoa luon khung bao loi trong bo dem cua client. Vi vay ca hai engine deu: gui Opcode 3, dong chieu gui
 * (shutdown), doc bo cho toi khung ket thuc, EOF hoac het VAULT_LINGER_MS roi moi close().
 */
#define VAULT_CLIENTS       32      /* So khach duoc phuc vu cung luc; khach thu 33 bi tu choi */
#define VAULT_PER_ADDRESS   (VAULT_CLIENTS / 2)     /* Mot may khong the giu het cho cua moi nguoi khac */
#define VAULT_SOCKETS       64      /* Gom ca cac khach dang bi tu choi; qua nua thi cho trong hang doi cua listen() */
#define VAULT_LINGER_MS     5000

#ifndef SHUT_WR
    #define SHUT_WR SD_SEND
#endif

typedef struct {
    int shift;          /* 0..25 */
    long written;       /* So byte da ghi vao ca hai tep tam */
    FILE *upload;       /* Du lieu khach gui; NULL: khong co tep nao dang nhan */
    FILE *result;
} VaultJob;

typedef enum {
    VAULT_MORE,         /* Can nhan them du lieu */
    VAULT_RECEIVED,     /* Da du mot tep: goi vault_job_transform() */
    VAULT_REFUSED,      /* Sai giao thuc, qua gioi han hoac loi tep: phai tra loi Opcode 3 */
    VAULT_GONE          /* Khach da ngat hoac tu bao loi: khong con ai de tra loi */
} VaultStep;

/* Xu ly moi khung da du trong bo dem, dung lai sau khung ket thuc tep */
VaultStep vault_job_feed(VaultJob *job, VaultInput *in);

/* Ma hoa / giai ma them mot doan. 1: con nua, 0: da xong, -1: loi */
int  vault_job_transform(VaultJob *job);

/* Lay khung ket qua ke tiep, dai nhat VAULT_HEADER + VAULT_CHUNK. Khung chi co phan dau la khung cuoi cung: luc do hai
 * tep tam da bi xoa. Tra ve do dai khung, 0 neu loi. */
size_t vault_job_result(VaultJob *job, unsigned char *frame);

/* Dong hai tep tam, tuc la xoa chung */
void vault_job_reset(VaultJob *job);

/*
 * Don mot khach moi: phuc vu (VAULT_MORE), tu choi (VAULT_REFUSED), hoac dong ngay (VAULT_GONE). `served`: so khach dang
 * duoc phuc vu; `mine`, `mine_served`: so ket noi cua rieng may nay. Khach bi tu choi con giu socket toi VAULT_LINGER_MS,
 * nen mot may cung khong duoc giu qua nua so socket.
 */
VaultStep vault_welcome(int served, int mine, int mine_served);

/* Bo cac khung da nhan. Tra ve 1 neu gap khung ket thuc: khach da gui xong. */
int  vault_discard(VaultInput *in);

/* Hai mo hinh server; `listener` la socket blocking da listen(). Chi tra ve khi khong the tiep tuc. */
int  vault_threads(socket_t listener);
int  vault_poll(socket_t listener);

#endif /* VAULT_JOB_H */
