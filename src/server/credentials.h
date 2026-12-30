#ifndef CREDENTIALS_H
#define CREDENTIALS_H
#include <stddef.h>
int make_token(char out[49]);
/* Tung dong xu bang bo sinh so ngau nhien cua thu vien mat ma: khong ai doan truoc duoc ket qua */
int random_bit(void);
int hash_password(const char *password, char out[128]);
int verify_password(const char *password, const char *encoded);
int valid_hash(const char *encoded);
/* Goi 1 lan o luong chinh truoc khi tao luong phu. Tra ve 0 neu he thong khong co thu vien mat ma. */
int credentials_init(void);
/* Xoa mat khau khoi bo nho; trinh bien dich khong duoc phep bo qua lenh ghi nay */
void wipe_secret(void *data, size_t size);
#endif
