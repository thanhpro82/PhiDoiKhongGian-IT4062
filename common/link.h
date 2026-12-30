#ifndef LINK_H
#define LINK_H

#include "compat.h"
#include "protocol.h"

/*
 * MOT KET NOI TCP THEO DONG VAN BAN, phia chu dong ket noi. Dung chung cho client (game, PORTAL, OBSERVER) va cho
 * cac dich vu di kem khi hoi server game.
 *
 * Socket luon non-blocking. Moi ham cho toi da `timeout_ms` (0: khong cho) nen dau ben kia co treo cung khong
 * lam treo chuong trinh. Chuong trinh dung module nay phai bo qua SIGPIPE.
 */
typedef struct {
    socket_t sock;          /* INVALID_SOCK: da dong */
    unsigned head;          /* Vong dem nhan, duoc lam day bang readv() */
    unsigned length;
    char data[2 * MAX_RESPONSE_LEN];
} Link;

/* Dia chi IPv4 hoac ten mien. Tra ve 0 neu khong phan giai duoc. */
int resolve_host(const char *host, struct in_addr *ip);

int  link_open(Link *link, struct in_addr ip, int port, int timeout_ms);
/* Dung cho socket vua accept(): cac ham duoi day phuc vu duoc ca phia dich vu */
void link_adopt(Link *link, socket_t sock);
void link_close(Link *link);

/* Ban tach doi cua link_open() cho vong lap khong duoc phep cho. link_connected: 1 xong, 0 dang noi, -1 that bai */
int  link_start(Link *link, struct in_addr ip, int port);
int  link_connected(const Link *link, int timeout_ms);

/* Gui mot dong ('\n' duoc them vao). Tra ve 0 neu mat ket noi hoac qua thoi gian. */
int  link_send(Link *link, const char *line, int timeout_ms);

/* 1: da co mot dong (khong gom "\r\n"); 0: het thoi gian; -1: mat ket noi */
int  link_recv(Link *link, char *line, size_t size, int timeout_ms);

/* Gui lenh va lay phan hoi chinh, bo qua cac thong bao day 210. Tra ve 0 neu khong co phan hoi. */
int  link_ask(Link *link, const char *command, char *reply, size_t size, int timeout_ms);

/* Hoi server game tren chinh may nay mot cau roi ngat. Tra ve 0 neu khong lien lac duoc. */
int  ask_game(int game_port, const char *command, char *reply, size_t size, int timeout_ms);

/*
 * Phat hien ket noi "chet" khong co FIN/RST (rut cap, mat Wi-Fi, may tat dot ngot):
 *   - keepalive khi khong co du lieu qua lai;
 *   - gioi han thoi gian cho ACK khi co du lieu da gui: kernel nhan du lieu vao bo dem cua no nen chuong trinh
 *     khong the tu thay. Neu khong, dau ben kia van bi coi la con song hang phut.
 */
void detect_dead_peer(socket_t sock);

#endif /* LINK_H */
