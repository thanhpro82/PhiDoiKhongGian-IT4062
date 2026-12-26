#include "auth.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

void auth_init_default_ship(Ship *ship) {
    ship->hp            = SHIP_MAX_HP;
    ship->armor         = SHIP_INIT_ARMOR;
    ship->cannon30_cnt  = SHIP_INIT_CANNON30;
    ship->ammo30        = SHIP_INIT_AMMO30;
    ship->laser_cnt     = 0;
    ship->laser_charges = 0;
    ship->missiles      = 0;
    ship->armor_layers  = 0;
}

int auth_find_user(const GameServer *gs, const char *username) {
    for (int i = 0; i < gs->user_count; ++i) {
        if (strcmp(gs->users[i].username, username) == 0) {
            return i;
        }
    }
    return -1;
}

int auth_load_accounts(GameServer *gs) {
    FILE *f = fopen(ACCOUNTS_FILE, "r");
    if (!f) {
        return 0;
    }

    gs->user_count = 0;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
        if (gs->user_count >= MAX_USERS) break;

        User u;
        memset(&u, 0, sizeof(u));
        u.team_id = -1;
        int parsed = sscanf(line, "%31s %31s %d %d %d %d %d %d %d %d %d",
                            u.username, u.password, &u.coins,
                            &u.ship.hp, &u.ship.armor,
                            &u.ship.cannon30_cnt, &u.ship.ammo30,
                            &u.ship.laser_cnt, &u.ship.laser_charges,
                            &u.ship.missiles, &u.ship.armor_layers);
        if (parsed == 11) {
            gs->users[gs->user_count++] = u;
        }
    }
    fclose(f);
    return gs->user_count;
}

int auth_save_accounts(const GameServer *gs) {
    const char *temp_path = ACCOUNTS_FILE ".tmp";
    FILE *f = fopen(temp_path, "w");
    if (!f) {
        perror("Khong the luu file accounts.txt");
        return 0;
    }
    fprintf(f, "# username password coins hp armor cannon30_cnt ammo30 laser_cnt laser_charges missiles armor_layers\n");
    for (int i = 0; i < gs->user_count; ++i) {
        const User *u = &gs->users[i];
        fprintf(f, "%s %s %d %d %d %d %d %d %d %d %d\n",
                u->username, u->password, u->coins,
                u->ship.hp, u->ship.armor,
                u->ship.cannon30_cnt, u->ship.ammo30,
                u->ship.laser_cnt, u->ship.laser_charges,
                u->ship.missiles, u->ship.armor_layers);
    }
    int write_ok = !ferror(f);
    if (fclose(f) == 0 && write_ok) {
        /* Chi thay file goc sau khi ban moi da duoc ghi day du. */
#ifdef _WIN32
        if (MoveFileExA(temp_path, ACCOUNTS_FILE, MOVEFILE_REPLACE_EXISTING)) return 1;
#else
        if (rename(temp_path, ACCOUNTS_FILE) == 0) return 1;
#endif
    }
    remove(temp_path);
    fprintf(stderr, "Khong the luu file accounts.txt\n");
    return 0;
}

/* Ten dang nhap: 1-31 ky tu, chi gom chu, so, '_', '-', '.' (an toan cho file & giao thuc) */
static int auth_valid_username(const char *s) {
    size_t len = strlen(s);
    if (len == 0 || len >= NAME_LEN) return 0;
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (!isalnum(c) && c != '_' && c != '-' && c != '.') return 0;
    }
    return 1;
}

/* Mat khau: 1-31 ky tu ASCII in duoc, khong chua khoang trang */
static int auth_valid_password(const char *s) {
    size_t len = strlen(s);
    if (len == 0 || len >= NAME_LEN) return 0;
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x21 || c > 0x7e) return 0;
    }
    return 1;
}

void cmd_register(GameServer *gs, ClientSession *cli, const char *user, const char *pass) {
    if (!user[0] || !pass[0]) {
        send_to_client(cli, "400 Cu phap: REGISTER <username> <password>\n");
        return;
    }
    if (!auth_valid_username(user)) {
        send_to_client(cli, "400 Ten dang nhap chi gom chu, so, '_', '-', '.' (toi da 31 ky tu)!\n");
        return;
    }
    if (!auth_valid_password(pass)) {
        send_to_client(cli, "400 Mat khau phai co 1-31 ky tu, khong chua khoang trang!\n");
        return;
    }
    if (auth_find_user(gs, user) >= 0) {
        send_to_client(cli, "409 Tai khoan da ton tai!\n");
        return;
    }
    if (gs->user_count >= MAX_USERS) {
        send_to_client(cli, "409 He thong da dat gioi han tai khoan!\n");
        return;
    }

    User *u = &gs->users[gs->user_count++];
    memset(u, 0, sizeof(User));
    strncpy(u->username, user, NAME_LEN - 1);
    strncpy(u->password, pass, NAME_LEN - 1);
    u->coins = 0;
    u->team_id = -1;
    auth_init_default_ship(&u->ship);

    if (!auth_save_accounts(gs)) {
        gs->user_count--;
        send_to_client(cli, "500 Khong the luu tai khoan.\n");
        return;
    }

    char resp[256];
    snprintf(resp, sizeof(resp), "201 Dang ky tai khoan '%s' thanh cong! Hay dang nhap de choi.\n", u->username);
    send_to_client(cli, resp);
}

void cmd_login(GameServer *gs, ClientSession *cli, const char *user, const char *pass) {
    if (!user[0] || !pass[0]) {
        send_to_client(cli, "400 Cu phap: LOGIN <username> <password>\n");
        return;
    }
    if (cli->user_idx >= 0) {
        send_to_client(cli, "409 Ban da dang nhap roi. Hay LOGOUT truoc!\n");
        return;
    }

    int idx = auth_find_user(gs, user);
    if (idx < 0 || strcmp(gs->users[idx].password, pass) != 0) {
        send_to_client(cli, "401 Sai ten dang nhap hoac mat khau!\n");
        return;
    }

    /* Kiem tra tai khoan da dang nhap o phien khac chua */
    for (int i = 0; i < gs->client_count; ++i) {
        if (gs->clients[i].user_idx == idx) {
            send_to_client(cli, "409 Tai khoan nay dang hoat dong o phien khac!\n");
            return;
        }
    }

    cli->user_idx = idx;
    cli->active_question_idx = -1;

    char resp[256];
    snprintf(resp, sizeof(resp), "200 Dang nhap thanh cong! Xin chao phi cong '%s' (Coins: %d).\n",
             gs->users[idx].username, gs->users[idx].coins);
    send_to_client(cli, resp);
}

void cmd_logout(GameServer *gs, ClientSession *cli) {
    if (cli->user_idx < 0) {
        send_to_client(cli, "401 Ban chua dang nhap!\n");
        return;
    }
    char resp[256];
    snprintf(resp, sizeof(resp), "200 Da dang xuat tai khoan '%s'.\n", gs->users[cli->user_idx].username);
    cli->user_idx = -1;
    cli->active_question_idx = -1;
    send_to_client(cli, resp);
}

void cmd_status(GameServer *gs, ClientSession *cli) {
    if (cli->user_idx < 0) {
        send_to_client(cli, "401 Vui long dang nhap truoc!\n");
        return;
    }
    User *u = &gs->users[cli->user_idx];
    const char *team_name = (u->team_id >= 0 && gs->teams[u->team_id].active)
                            ? gs->teams[u->team_id].name : "Chua co doi";
    char resp[512];
    snprintf(resp, sizeof(resp),
             "200 STATUS | User: %s | Team: %s | Coins: %d | HP: %d/%d | Armor: %d (%d/%d lop) | "
             "Phao30mm: %d (%d vien) | PhaoLaze: %d (%d lan ban) | TenLua: %d/%d\n",
             u->username, team_name, u->coins,
             u->ship.hp, SHIP_MAX_HP, u->ship.armor, u->ship.armor_layers, SHIP_MAX_ARMOR_LAYERS,
             u->ship.cannon30_cnt, u->ship.ammo30,
             u->ship.laser_cnt, u->ship.laser_charges,
             u->ship.missiles, SHIP_MAX_MISSILES);
    send_to_client(cli, resp);
}
