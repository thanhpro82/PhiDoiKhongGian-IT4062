#ifndef DECODER_MENU_H
#define DECODER_MENU_H

#include "compat.h"

/*
 * BO GIAI MA TIN HIEU (HW8 Bai 1), phia client: gui tung xau bang lenh DECODE va nhan phan chu so, phan chu cai bang
 * readv(), toi khi nguoi dung nhap xau rong. Dung ket noi rieng, khong can dang nhap, nen khong co thong bao 210 nao
 * chen vao giua hai xau. Phia server: src/server/decoder.h
 */
void decoder_menu(struct in_addr ip, int port);

#endif /* DECODER_MENU_H */
