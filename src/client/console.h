#ifndef CONSOLE_H
#define CONSOLE_H

#include "compat.h"

/*
 * NHAP / XUAT MAN HINH cua client, dung chung cho menu game va menu cua cac dich vu.
 *
 * Mot luong rieng doc ban phim, nen chuong trinh khong bao gio bi ket trong luc cho nguoi dung: moi ham cho o day
 * deu phuc vu ket noi game (console_background) va tuy chon theo doi them mot socket, giong nhau tren Windows va
 * Linux, voi terminal cung nhu khi dau vao la duong ong (bo kiem thu).
 */
void console_start(void);

/*
 * `serve` duoc goi it nhat moi nua giay va ngay khi socket ma no tra ve co du lieu: doc thong bao, gui PING, tu noi
 * lai. Truoc khi in gi, no phai goi console_break() de dong nhac dang hien khong bi de len.
 */
void console_background(socket_t (*serve)(void));
void console_break(void);

enum { CONSOLE_LINE = 1, CONSOLE_DATA = 2 };
/*
 * Cho toi khi nguoi dung nhap xong mot dong hoac het dau vao (CONSOLE_LINE), `sock` doc duoc (CONSOLE_DATA;
 * INVALID_SOCK neu khong can theo doi) hoac qua `timeout_ms` (-1: khong gioi han). Tra ve to hop cac bit tren.
 */
int console_wait(socket_t sock, int timeout_ms);

/* Hien loi nhac (NULL: khong) va doc mot dong. Tra ve 0 khi het dau vao. */
int console_read(const char *prompt, char *buf, size_t size);

/* Doc mot tham so khong rong, khong chua khoang trang. 1: hop le, 0: da bao loi, -1: het dau vao. */
int console_token(const char *prompt, char *buf, size_t size);

/* Tep `path` da co thi hoi truoc. Tra ve 1 neu duoc ghi. */
int console_may_overwrite(const char *path);

/* Mau chi bat khi dau ra la terminal va khong dat bien moi truong NO_COLOR */
extern int console_color;
#define C_RESET  (console_color ? "\033[0m"  : "")
#define C_GREEN  (console_color ? "\033[32m" : "")
#define C_RED    (console_color ? "\033[31m" : "")
#define C_YELLOW (console_color ? "\033[33m" : "")
#define C_CYAN   (console_color ? "\033[36m" : "")
#define C_BOLD   (console_color ? "\033[1m"  : "")

/* In mot dong "<ma> A | B | C": moi phan mot dong cho de doc */
void print_segments(const char *prefix, const char *color, const char *line);
/* Phan hoi cua server: xanh neu thanh cong, do neu loi */
void print_reply(const char *reply);
void print_error(const char *format, ...);

#endif /* CONSOLE_H */
