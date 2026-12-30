#ifndef WORKERS_H
#define WORKERS_H

#include "compat.h"
#include "protocol.h"

/*
 * NHOM LUONG TINH MAT KHAU, de vong lap cua tran dau khong phai dung lai cho
 *
 * PBKDF2 mat vai tram ms moi lan. Neu chay ngay trong vong poll(), moi lan co nguoi dang nhap ca server
 * se dung hinh. Vi vay luong chinh chi xep viec vao hang doi (mutex + semaphore), AUTH_WORKERS luong tinh,
 * roi danh thuc poll() qua workers_wakeup_socket(). Luong phu KHONG dung toi GameServer: moi thu can thiet
 * duoc chep vao PasswordJob, nen trang thai game van chi co mot luong so huu.
 */
typedef enum { JOB_LOGIN, JOB_AUTH, JOB_REGISTER, JOB_MIGRATE } JobKind;

typedef struct {
    JobKind kind;
    unsigned long client_id;    /* So hieu phien cho ket qua; phien co the da ngat khi viec xong */
    int user_idx;               /* Tai khoan lien quan (-1 voi REGISTER) */
    char username[NAME_LEN];
    char password[NAME_LEN];
    char hash[128];             /* LOGIN / AUTH: ban bam de so khop; REGISTER / MIGRATE: ban bam moi */
    int ok;                     /* LOGIN / AUTH: mat khau dung; REGISTER / MIGRATE: da bam xong */
} PasswordJob;

int  workers_start(void);                       /* 1 neu tao duoc it nhat 1 luong */
int  workers_submit(const PasswordJob *job);    /* 0 neu hang doi day */
/* Bo viec CHUA bat dau cua phien nay. Tra ve user_idx cua viec do, hoac -1 neu khong co (hay da dang chay). */
int  workers_cancel(unsigned long client_id);
int  workers_collect(PasswordJob *done);        /* 1 neu lay duoc mot viec da xong */
socket_t workers_wakeup_socket(void);           /* POLLIN khi co viec da xong */
void workers_clear_wakeup(void);

#endif /* WORKERS_H */
