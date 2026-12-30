#ifndef NET_H
#define NET_H

#include "models.h"

/*
 * TANG MANG CUA SERVER GAME (non-blocking: khong ham nao cho mot client)
 *
 * Moi client co hai vong dem (ring buffer):
 *   in  : mot lan readv() do du lieu vao toi da 2 doan trong cua vong dem;
 *   out : moi thong diep duoc xep hang, cuoi moi vong poll() mot lan writev() day ca hang di.
 * Khong ham nao o day cho doi mang: client cham chi lam day vong dem cua chinh no.
 */

/* Mot lan readv() vao vong dem. Client dong chieu gui -> dat `eof`; loi -> dat `closing`. */
void net_receive(ClientSession *cli);

/*
 * Lay dong lenh ke tiep (bo '\n' va '\r' cuoi dong).
 *   1: co dong trong `line`   0: chua du du lieu   -1: dong sai (da tu tra loi 400), goi lai de lay dong sau
 */
int net_next_line(ClientSession *cli, char line[BUFF_SIZE]);

/* Con cho cho it nhat mot phan hoi dai nhat? Neu khong, tam ngung xu ly lenh cua client nay. */
int net_can_reply(const ClientSession *cli);

/* Ghi gom: gui hang doi dang cho + cac manh `iov` bang mot lan writev(), phan du duoc xep hang. */
int send_iov(ClientSession *cli, const struct iovec *iov, int count);

/* Day hang doi ra mang (goi khi co POLLOUT va cuoi moi vong lap) */
void net_flush(ClientSession *cli);

/*
 * Phat hien duong truyen da chet ma TCP chua bao loi (rut cap, may treo) -> danh dau ngat:
 *   - co du lieu cho gui nhung client khong nhan them byte nao trong SEND_STALL_MS;
 *   - client da tung gui PING dinh ky nhung im lang qua HEARTBEAT_MS.
 */
void net_check_stalled(ClientSession *cli, long long now);

#endif /* NET_H */
