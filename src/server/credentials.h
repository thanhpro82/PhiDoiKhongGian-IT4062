#ifndef CREDENTIALS_H
#define CREDENTIALS_H
int make_token(char out[49]);
int hash_password(const char *password, char out[128]);
int verify_password(const char *password, const char *encoded);
int valid_hash(const char *encoded);
#endif
