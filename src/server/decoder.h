#ifndef DECODER_H
#define DECODER_H

#include "models.h"

/*
 * BO GIAI MA TIN HIEU (HW8 Bai 1): tach mot xau thanh phan chu so va phan chu cai, giu nguyen thu tu.
 * Lenh DECODE tra ca hai phan bang mot lan writev(); lenh FIRE dung cung ham tach de doc ma ban nhanh.
 */

/* Tra ve 0 neu xau rong hoac chua ky tu khac chu so / chu cai. Hai bo dem phai dai it nhat strlen(text) + 1. */
int  split_signal(const char *text, char *digits, char *letters);
void cmd_decode(ClientSession *cli, const char *text);

#endif /* DECODER_H */
