#ifndef SESSION_H
#define SESSION_H

#include "compat.h"
#include "protocol.h"

/*
 * PHIEN CHOI: ket noi toi server game, giu song bang PING, tu noi lai va khoi phuc cho ngoi (Issue #15)
 *
 * session_serve() la mot may trang thai khong bao gio cho. console.h goi no lien tuc trong luc doi nguoi dung, nen mat
 * mang duoc xu ly nhu nhau o menu chinh, giua cau do va ben trong menu cua cac dich vu.
 *
 * Lenh da gui ma chua co tra loi thi KHONG BAO GIO duoc gui lai: server co the da thuc hien no (tru coin, ban mat dan).
 * Sau khi noi lai, client hoi trang thai that va de nguoi choi quyet dinh.
 */
typedef struct {
    char user[NAME_LEN];    /* "" neu chua dang nhap */
    int online;             /* 0: dang mat ket noi hoac dang cho server tra lai cho ngoi */
    unsigned connection;    /* So thu tu ket noi: doi gia tri nghia la da noi lai */
    unsigned turn;          /* Luot hien tai cua tran dang dau, 0 neu khong co */
    int my_turn;
    int notices;            /* So thong bao da in tu lan xem truoc (menu 23) */
} Session;
extern Session session;

/* Noi lan dau va in loi chao cua server. Tra ve 0 neu khong duoc. */
int session_open(struct in_addr ip, int port);

/* Ham nen cho console_background() */
socket_t session_serve(void);

/*
 * Gui mot lenh va cho phan hoi chinh. Tra ve 0 (da in ly do) neu dang mat ket noi nen chua gui, hoac neu ket noi dut
 * truoc khi co tra loi.
 */
int session_ask(const char *command, char *reply, size_t size);

/* Thoi cho khoi phuc, tro thanh khach. Tra ve 0 neu khong co cho ngoi nao dang cho. */
int session_give_up(void);

/* Bao cho server biet la chu dong roi di (server khong giu cho nua), roi dong ket noi */
void session_quit(void);

#endif /* SESSION_H */
