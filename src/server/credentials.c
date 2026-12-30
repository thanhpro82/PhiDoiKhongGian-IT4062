#include "credentials.h"
#include <string.h>

#define ITERATIONS 600000
#define PREFIX "pbkdf2-sha256$600000$"

#ifdef _WIN32
#include "compat.h"
/* Resolve CNG at runtime for MinGW distributions without bcrypt.lib. */
typedef LONG (WINAPI *OpenAlg)(void **, LPCWSTR, LPCWSTR, ULONG);
typedef LONG (WINAPI *CloseAlg)(void *, ULONG);
typedef LONG (WINAPI *Derive)(void *, PUCHAR, ULONG, PUCHAR, ULONG, ULONGLONG, PUCHAR, ULONG, ULONG);
typedef LONG (WINAPI *RandomBytes)(void *, PUCHAR, ULONG, ULONG);

static OpenAlg open_alg;
static CloseAlg close_alg;
static Derive derive_key;
static RandomBytes gen_random;

int credentials_init(void) {
    HMODULE dll = LoadLibraryExA("bcrypt.dll", NULL, 0x800); /* SYSTEM32 */
    if (!dll) return 0;
    open_alg   = (OpenAlg)(void *)GetProcAddress(dll, "BCryptOpenAlgorithmProvider");
    close_alg  = (CloseAlg)(void *)GetProcAddress(dll, "BCryptCloseAlgorithmProvider");
    derive_key = (Derive)(void *)GetProcAddress(dll, "BCryptDeriveKeyPBKDF2");
    gen_random = (RandomBytes)(void *)GetProcAddress(dll, "BCryptGenRandom");
    return open_alg && close_alg && derive_key && gen_random;
}
static int random_bytes(unsigned char *buf, int n) {
    return gen_random && gen_random(NULL, buf, (ULONG)n, 2) == 0;
}
static int derive(const char *pass, unsigned char *salt, unsigned char *key) {
    void *alg;
    if (!open_alg || open_alg(&alg, L"SHA256", NULL, 8) != 0) return 0;
    LONG status = derive_key(alg, (PUCHAR)pass, (ULONG)strlen(pass), salt, 16, ITERATIONS, key, 32, 0);
    close_alg(alg, 0);
    return status == 0;
}
#else
#include <openssl/evp.h>
#include <openssl/rand.h>
int credentials_init(void) { return RAND_status() == 1; }
static int random_bytes(unsigned char *buf, int n) { return RAND_bytes(buf, n) == 1; }
static int derive(const char *pass, unsigned char *salt, unsigned char *key) {
    return PKCS5_PBKDF2_HMAC(pass, -1, salt, 16, ITERATIONS, EVP_sha256(), 32, key) == 1;
}
#endif

static const char digits[] = "0123456789abcdef";
static void hex(char *out, const unsigned char *in, int n) {
    for (int i = 0; i < n; i++) {
        *out++ = digits[in[i] >> 4];
        *out++ = digits[in[i] & 15];
    }
    *out = 0;
}

int make_token(char out[49]) {
    unsigned char bytes[24];
    if (!random_bytes(bytes, sizeof(bytes))) return 0;
    hex(out, bytes, sizeof(bytes));
    return 1;
}

int random_bit(void) {
    unsigned char byte = 0;
    random_bytes(&byte, 1);
    return byte & 1;
}

int hash_password(const char *password, char out[128]) {
    unsigned char bytes[48];
    if (!random_bytes(bytes, 16) || !derive(password, bytes, bytes + 16)) return 0;
    strcpy(out, PREFIX);
    hex(out + strlen(PREFIX), bytes, 48);
    return 1;
}

int valid_hash(const char *encoded) {
    return !strncmp(encoded, PREFIX, strlen(PREFIX)) &&
           strlen(encoded) == strlen(PREFIX) + 96 &&
           strspn(encoded + strlen(PREFIX), digits) == 96;
}

int verify_password(const char *password, const char *encoded) {
    if (!valid_hash(encoded)) return 0;
    const char *p = encoded + strlen(PREFIX);
    unsigned char salt[16], key[32];
    for (int i = 0; i < 16; ++i) {
        int hi = strchr(digits, *p++) - digits;
        int lo = strchr(digits, *p++) - digits;
        salt[i] = hi * 16 + lo;
    }
    if (!derive(password, salt, key)) return 0;
    char actual[65];
    hex(actual, key, 32);
    volatile unsigned diff = 0;
    for (int i = 0; i < 64; ++i) diff |= actual[i] ^ p[i];
    return diff == 0;
}

void wipe_secret(void *data, size_t size) {
    volatile unsigned char *p = data;
    while (size--) *p++ = 0;
}
