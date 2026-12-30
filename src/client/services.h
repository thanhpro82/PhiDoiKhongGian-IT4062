#ifndef CLIENT_SERVICES_H
#define CLIENT_SERVICES_H

#include <stddef.h>

/*
 * MENU CUA CAC DICH VU DI KEM (xem src/services/services.h)
 *
 * Moi ham tu mo ket noi toi dich vu, chay toi khi nguoi dung muon quay lai menu chinh, va khong dung toi ket noi game
 * ngoai ctx->game. Chung chay duoc ca trong menu game lan mot minh: ./client --service TEN Host Cong
 */
typedef struct {
    const char *host;       /* Dia chi IPv4 cua dich vu */
    int port;
    const char *user;       /* Phi cong dang dang nhap o menu game, "" neu chua */
    /* Gui mot lenh cho server game va lay phan hoi; NULL khi chay mot minh. Tra ve 0 neu mat ket noi. */
    int (*game)(const char *command, char *reply, size_t size);
} ServiceContext;

void portal_menu(const ServiceContext *ctx);
void observer_menu(const ServiceContext *ctx);
void vault_menu(const ServiceContext *ctx);
void beacon_menu(const ServiceContext *ctx);
void archive_menu(const ServiceContext *ctx);

/*
 * Ma hoa (decrypt = 0) hoac giai ma tep `input` qua dich vu VAULT, ghi ket qua ra `output`. Tra ve 0 va in loi neu
 * that bai. Dung boi menu VAULT va boi menu ARCHIVE khi gui ke hoach tac chien cho dong doi.
 */
int vault_transform(const char *host, int port, int decrypt, long key, const char *input, const char *output);

/* Tim server game trong mang LAN qua dich vu BEACON. Tra ve 1 va dien dia chi neu nguoi dung chon duoc mot server. */
int beacon_find(int beacon_port, char *host, size_t host_size, int *game_port);

#endif /* CLIENT_SERVICES_H */
