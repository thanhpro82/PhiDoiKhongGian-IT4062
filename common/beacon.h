#ifndef BEACON_H
#define BEACON_H

#include <string.h>

/*
 * GIAO THUC BEACON (UDP): moi cau hoi va moi cau tra loi la mot datagram van ban
 *
 *   [#<so> ]<ten mien hoac dia chi IPv4>   ->   [#<so> ]<ket qua phan giai, dung cac cau cua HW8.2>
 *   [#<so> ]DISCOVER                       ->   [#<so> ]SPACE-SQUADRON <cong game> <so nguoi choi> <so tran>
 *
 * "#<so> " la tuy chon va duoc chep lai nguyen van, de nguoi hoi ghep dung cau tra loi khi phai hoi lai.
 */
#define BEACON_DISCOVER     "DISCOVER"
#define BEACON_CARD         "SPACE-SQUADRON"    /* Hai so sau la "-" khi BEACON chua hoi duoc server game */

#define BEACON_QUESTION_MAX 255     /* Khong ten mien nao dai hon (RFC 1035) */
#define BEACON_ANSWER_MAX   512     /* Nhu DNS: khong bi phan manh, va it khuech dai khi dia chi hoi bi gia mao */

/*
 * Cau hoi chi gom cac ky tu cua ten mien. Moi cau tra loi deu chua dau cach, tuc la khong bao gio la mot cau hoi:
 * nho vay ke gia mao dia chi khong the lam hai server (hoac server va dich vu echo) tra loi nhau mai mai.
 */
#define BEACON_DIGITS       "0123456789"
#define BEACON_CHARS        BEACON_DIGITS "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ" "-_."

static inline int beacon_is_name(const char *text) {
    size_t length = strlen(text);
    return length > 0 && length <= BEACON_QUESTION_MAX && strspn(text, BEACON_CHARS) == length;
}

#endif /* BEACON_H */
