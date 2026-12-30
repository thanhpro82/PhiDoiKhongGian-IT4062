#ifndef SERVICES_H
#define SERVICES_H

#include "compat.h"

/*
 * CAC DICH VU DI KEM SERVER GAME
 *
 * Moi dich vu dung mot mo hinh server khac nhau va co viec that trong game:
 *   PORTAL   (TCP, cong + 1) cong thong tin phi cong, moi khach mot tien trinh con (fork)
 *   OBSERVER (TCP, cong + 2) xem truc tiep moi tran dau (select)
 *   VAULT    (TCP, cong + 3) ma hoa / giai ma tep, giao thuc Opcode-Length-Payload (da luong hoac poll)
 *   BEACON   (UDP, cong + 4) phan giai ten mien, tim server trong mang LAN (SIGIO)
 *   ARCHIVE  (UDP, cong + 5) tai bao cao tran dau va tep dung chung, truyen tin cay tren UDP
 *
 * Linux: moi dich vu la mot tien trinh con cua server game va tu tat theo no.
 * Windows (khong co fork): moi dich vu la mot luong. Vi vay ma cua dich vu khong duoc dung chung bien
 * voi server game; can gi tu game thi ket noi TCP toi 127.0.0.1:game_port nhu mot client binh thuong.
 */
typedef struct {
    const char *name;
    socket_t sock;          /* Da bind (va listen neu la TCP) */
    int port;
    int game_port;
    const char *engine;     /* Chi VAULT: "threads" hoac "poll" */
} ServiceConfig;

/* Chay cho toi khi tien trinh ket thuc; chi tra ve khi co loi khong the tiep tuc */
int portal_run(const ServiceConfig *cfg);
int observer_run(const ServiceConfig *cfg);
int vault_run(const ServiceConfig *cfg);
int beacon_run(const ServiceConfig *cfg);
int archive_run(const ServiceConfig *cfg);

/*
 * Mo cong va khoi dong ca nam dich vu tren cac cong lien tiep tu first_port (0: cong bat ky, hoi lai bang lenh
 * SERVICES). Phai goi TRUOC khi tao luong bat ky (fork chi chep luong goi no). `game_sock` la socket ma tien
 * trinh con khong duoc giu lai. Dich vu nao khong mo duoc cong thi bi tat, game van chay binh thuong.
 */
void services_start(int game_port, int first_port, socket_t game_sock, int local);
void services_set_vault_engine(const char *engine);

/* Dung moi dich vu va doi chung thoat, de cong duoc tra lai ngay cho lan khoi dong sau */
void services_stop(void);

#ifndef _WIN32
/*
 * Goi dau tien trong MOI tien trinh con vua fork: buoc no tat theo cha, ke ca khi cha bi kill -9. Cai dat nay
 * khong duoc ke thua, nen tien trinh con cua PORTAL cung phai tu goi. `parent` la getpid() lay truoc khi fork.
 */
void follow_parent(pid_t parent);
#endif

/* Goi dinh ky: ghi nhan tien trinh con da chet de SERVICES khong gioi thieu mot dich vu khong con chay */
void services_reap(void);

/* " PORTAL 5501 OBSERVER 5502 ..." (chi cac dich vu dang chay) */
void services_describe(char *buf, size_t size);

/*
 * Mo socket va bind; port = 0 de he dieu hanh chon. Tra ve INVALID_SOCK neu loi. Voi TCP, nguoi goi tu
 * listen() khi da san sang phuc vu: truoc do client nhan "tu choi ket noi" thay vi phai cho vo dinh.
 */
socket_t open_server_socket(int type, int port, int local);

/* Chay rieng mot dich vu: ./server --service TEN Cong [--game-port P] [--engine threads|poll] [--local] */
int service_main(int argc, char *argv[]);

#endif /* SERVICES_H */
