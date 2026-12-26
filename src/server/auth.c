#include "auth.h"
#include "credentials.h"
#include "battle.h"
#include <errno.h>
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
    if (!f) return errno == ENOENT ? 0 : -1;
    int migrated = 0;

    gs->user_count = 0;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
        if (gs->user_count >= MAX_USERS || (!strchr(line, '\n') && !feof(f))) goto invalid;

        User u;
        memset(&u, 0, sizeof(u));
        u.team_id = -1;
        char extra;
        int parsed = sscanf(line, "%31s %127s %d %d %d %d %d %d %d %d %d %c",
                            u.username, u.password_hash, &u.coins,
                            &u.ship.hp, &u.ship.armor,
                            &u.ship.cannon30_cnt, &u.ship.ammo30,
                            &u.ship.laser_cnt, &u.ship.laser_charges,
                            &u.ship.missiles, &u.ship.armor_layers, &extra);
        if (parsed != 11 || auth_find_user(gs, u.username) >= 0) goto invalid;
        if (!valid_hash(u.password_hash)) {
            char legacy[NAME_LEN];
            if (strlen(u.password_hash) >= sizeof(legacy)) goto invalid;
            strcpy(legacy, u.password_hash);
            if (!hash_password(legacy, u.password_hash)) goto invalid;
            migrated = 1;
        }
        gs->users[gs->user_count++] = u;
    }
    if (ferror(f)) goto invalid;
    fclose(f);
    if (migrated && !auth_save_accounts(gs)) return -1;
    return gs->user_count;
invalid:
    fclose(f);
    return -1;
}

int auth_save_accounts(const GameServer *gs) {
    const char *temp_path = ACCOUNTS_FILE ".tmp";
    FILE *f = fopen(temp_path, "w");
    if (!f) {
        perror("Khong the luu file accounts.txt");
        return 0;
    }
    fprintf(f, "# username password_hash coins hp armor cannon30_cnt ammo30 laser_cnt laser_charges missiles armor_layers\n");
    for (int i = 0; i < gs->user_count; ++i) {
        const User *u = &gs->users[i];
        fprintf(f, "%s %s %d %d %d %d %d %d %d %d %d\n",
                u->username, u->password_hash, u->coins,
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
    if (!hash_password(pass, u->password_hash)) {
        gs->user_count--;
        send_to_client(cli, "500 Password service unavailable.\n");
        return;
    }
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
    User *account = idx < 0 ? NULL : &gs->users[idx];
    if (account && account->blocked_until > now_ms()) {
        send_to_client(cli, "429 Too many attempts. Try again in 60 seconds.\n");
        return;
    }
    if (!account || !verify_password(pass, account->password_hash)) {
        if (account && ++account->failures >= 5) {
            account->failures = 0;
            account->blocked_until = now_ms() + 60000;
        }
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

    account->failures = 0;
    account->token[0] = 0;
    account->recover_until = 0;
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
    gs->users[cli->user_idx].token[0] = 0;
    cli->user_idx = -1;
    cli->active_question_idx = -1;
    send_to_client(cli, resp);
}

/* Only the latest ticket may resume a disconnected session. */
void cmd_session(GameServer *gs, ClientSession *cli, const char *ticket) {
    int idx = cli->user_idx;
    if (ticket) {
        if (idx >= 0) {
            send_to_client(cli, "409 Already signed in.\n");
            return;
        }
        for (int i = 0; i < gs->user_count; i++) {
            User *u = &gs->users[i];
            if (u->recover_until > now_ms() && !strcmp(u->token, ticket)) {
                idx = i;
                break;
            }
        }
    }
    if (idx < 0) {
        send_to_client(cli, "401 Session unavailable.\n");
        return;
    }
    User *u = &gs->users[idx];
    if (!make_token(u->token)) {
        send_to_client(cli, "500 Session service unavailable.\n");
        return;
    }
    u->recover_until = 0;
    cli->user_idx = idx;
    cli->active_question_idx = -1;
    char reply[80];
    snprintf(reply, sizeof(reply), "200 SESSION %s\n", u->token);
    send_to_client(cli, reply);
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
