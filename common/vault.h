#ifndef VAULT_H
#define VAULT_H

#include "compat.h"

/*
 * GIAO THUC MA HOA / GIAI MA TEP (HW6 Bai 1, HW7 Bai 1), dung chung cho client va ca hai mo hinh server cua VAULT
 *
 *   Khung:  Opcode (1 byte) | Length (2 byte, thu tu byte mang) | Payload (Length byte)
 *
 *   0 / 1   mo dau mot tep can ma hoa / giai ma; payload la khoa: so nguyen thap phan viet bang chu so
 *   2       du lieu cua tep; Length = 0: het tep
 *   3       bao loi, khong co payload; ket noi ket thuc sau khung nay
 *
 * Client gui tron mot tep, nhan ket qua cung bang cac khung 2, roi co the gui tep ke tiep tren cung ket noi.
 */
enum { VAULT_ENCRYPT = 0, VAULT_DECRYPT = 1, VAULT_DATA = 2, VAULT_ERROR = 3 };

#define VAULT_HEADER        3
#define VAULT_PAYLOAD_MAX   65535
#define VAULT_KEY_MAX       32                      /* So ky tu toi da cua khoa */
#define VAULT_FILE_MAX      (16L * 1024 * 1024)
#define VAULT_CHUNK         16384                   /* Du lieu trong moi khung ma chuong trinh nay gui di */

void vault_put_header(unsigned char *frame, int opcode, size_t length);

/* Khoa dang van ban -> do dich 0..25 (khoa lon hay am deu duoc), hoac -1 neu khong phai so nguyen */
int  vault_parse_key(const unsigned char *text, size_t length);

/* Ma Caesar: xoay vong cac chu cai A-Z, a-z di `shift` vi tri, giu nguyen moi byte khac */
void vault_caesar(unsigned char *data, size_t size, int shift);

/*
 * BO DEM NHAN: TCP la dong byte, mot lan recv() co the duoc nua phan dau cua mot khung hoac nhieu khung dinh nhau.
 * Bo dem chua duoc tron mot khung dai nhat, nen sau khi lay het cac khung da du thi luon con cho de nhan tiep.
 */
typedef struct {
    size_t start, end;              /* data[start .. end): da nhan, chua xu ly */
    unsigned char data[VAULT_HEADER + VAULT_PAYLOAD_MAX];
} VaultInput;

typedef struct {
    int opcode;
    size_t length;
    const unsigned char *payload;   /* NULL: chua nhan du. Tro vao VaultInput, het hieu luc sau vault_fill(). */
} VaultFrame;

/* Mot lan recv(), ket qua nhu recv(). Chi goi khi da lay het cac khung da du. */
int  vault_fill(VaultInput *in, socket_t sock);

/* Xem khung dau tien ma chua lay ra. Tra ve 0 neu chua nhan du Opcode va Length. */
int  vault_peek(const VaultInput *in, VaultFrame *frame);
void vault_drop(VaultInput *in, const VaultFrame *frame);

#endif /* VAULT_H */
