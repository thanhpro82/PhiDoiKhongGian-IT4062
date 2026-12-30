#include "auth.h"
#include "credentials.h"
#include "battle.h"
#include "net.h"
#include "team.h"
#include <errno.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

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

/* Doi cac luong phu bam xong `pending` mat khau dang van ban cua file cu */
static int finish_migration(GameServer *gs, int pending) {
    int ok = 1;
    while (pending > 0) {
        PasswordJob job;
        if (!workers_collect(&job)) {
            struct pollfd wake;
            wake.fd = workers_wakeup_socket();
            wake.events = POLLIN;
            wake.revents = 0;
            poll(&wake, 1, 1000);
            workers_clear_wakeup();
            continue;
        }
        pending--;
        if (job.ok) memcpy(gs->users[job.user_idx].password_hash, job.hash, sizeof(job.hash));
        else ok = 0;
    }
    return ok;
}

/*
 * Moi dong co the la:
 *   13 cot: dinh dang hien tai, hai cot cuoi la `status locked_until` (Status 0 = khoa, 1 = hoat dong);
 *   11 cot: ban cu, chua co trang thai;
 *    3 cot: `UserID Password Status` dung nhu de bai HW5, phi thuyen lay cau hinh ban dau. Mat khau phai la
 *           dang chu: mot dong co san chuoi bam ma chi con 3 cot la dong 13 cot bi cat mat phan sau.
 * Bat ky dong nao sai dinh dang deu lam server dung khoi dong, tranh ghi de mat du lieu.
 */
int auth_load_accounts(GameServer *gs) {
    FILE *f = fopen(ACCOUNTS_FILE, "r");
    if (!f) return errno == ENOENT ? 0 : -1;
    int migrating = 0, converted = 0, valid = 1, line_number = 0;

    gs->user_count = 0;
    char line[RECORD_LINE_LEN + 16];
    while (valid && fgets(line, sizeof(line), f)) {
        line_number++;
        if (strncmp(line, PENDING_MATCH, strlen(PENDING_MATCH)) == 0) {
            line[strcspn(line, "\r\n")] = '\0';
            records_recover(&gs->records, line + strlen(PENDING_MATCH));
            continue;
        }
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
        valid = 0;
        if (gs->user_count >= MAX_USERS || (!strchr(line, '\n') && !feof(f))) break;

        User u;
        memset(&u, 0, sizeof(u));
        u.team_id = -1;
        u.status = 1;
        char extra;
        int parsed = sscanf(line, "%31s %127s %d %d %d %d %d %d %d %d %d %d %lld %c",
                            u.username, u.password_hash, &u.coins,
                            &u.ship.hp, &u.ship.armor,
                            &u.ship.cannon30_cnt, &u.ship.ammo30,
                            &u.ship.laser_cnt, &u.ship.laser_charges,
                            &u.ship.missiles, &u.ship.armor_layers,
                            &u.status, &u.locked_until, &extra);
        if (parsed == 3 && !valid_hash(u.password_hash)) {
            u.status = u.coins;
            u.coins = 0;
            auth_init_default_ship(&u.ship);
            converted = 1;
        } else if (parsed != 11 && parsed != 13) break;
        if ((u.status != 0 && u.status != 1) || auth_find_user(gs, u.username) >= 0) break;
        if (!valid_hash(u.password_hash)) {
            PasswordJob job;
            memset(&job, 0, sizeof(job));
            if (strlen(u.password_hash) >= sizeof(job.password)) break;
            job.kind = JOB_MIGRATE;
            job.user_idx = gs->user_count;
            strcpy(job.password, u.password_hash);
            if (!workers_submit(&job)) break;
            wipe_secret(&job, sizeof(job));
            migrating++;
        }
        gs->users[gs->user_count++] = u;
        valid = 1;
    }
    if (!valid) fprintf(stderr, "[AUTH] Dong %d cua " ACCOUNTS_FILE " khong hop le.\n", line_number);
    if (ferror(f)) valid = 0;
    fclose(f);
    if (!finish_migration(gs, migrating)) valid = 0;
    if (valid && (migrating || converted) && !auth_save_accounts(gs)) valid = 0;
    return valid ? gs->user_count : -1;
}

int auth_save_accounts(GameServer *gs) {
    const char *temp_path = ACCOUNTS_FILE ".tmp";
    gs->saves++;
    gs->unsaved = 1;
    FILE *f = fopen(temp_path, "w");
    if (!f) {
        perror("Khong the luu file accounts.txt");
        return 0;
    }
    fprintf(f, "# username password_hash coins hp armor cannon30_cnt ammo30 laser_cnt laser_charges missiles armor_layers "
               "status locked_until\n");
    int results = records_write_pending(&gs->records, f);
    for (int i = 0; i < gs->user_count; ++i) {
        const User *u = &gs->users[i];
        fprintf(f, "%s %s %d %d %d %d %d %d %d %d %d %d %lld\n",
                u->username, u->password_hash, u->coins,
                u->ship.hp, u->ship.armor,
                u->ship.cannon30_cnt, u->ship.ammo30,
                u->ship.laser_cnt, u->ship.laser_charges,
                u->ship.missiles, u->ship.armor_layers,
                u->status, u->locked_until);
    }
    int write_ok = !ferror(f);
    /* Co ket qua tran di kem thi luon ep xuong dia: lich su sap duoc ghi theo, khong duoc di truoc tien thuong */
    if (RENAME_NEEDS_FLUSH || results > 0) write_ok = flush_to_disk(f) && write_ok;
    if (fclose(f) == 0 && write_ok) {
        /* Chi thay file goc sau khi ban moi da duoc ghi day du. */
        if (replace_file(temp_path, ACCOUNTS_FILE)) {
            gs->unsaved = 0;
            return 1;
        }
    }
    remove(temp_path);
    fprintf(stderr, "Khong the luu file accounts.txt\n");
    return 0;
}

/* Ten dang nhap: 1-31 ky tu, chi gom chu, so, '_', '-', '.' va khong phai toan dau cham ("." va ".." la thu muc) */
static int auth_valid_username(const char *s) {
    size_t len = strlen(s);
    if (len == 0 || len >= NAME_LEN || strspn(s, ".") == len) return 0;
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

/* === KHOA TAI KHOAN (HW5: sai qua 3 lan -> khoa; Issue #16: tu mo sau ACCOUNT_LOCK_SECONDS) === */

/* So giay con bi khoa: 0 = dang hoat dong, -1 = khoa han */
static long long lock_remaining(const User *u) {
    if (u->status) return 0;
    if (u->locked_until == 0) return -1;
    long long left = u->locked_until - (long long)time(NULL);
    return left > 0 ? left : 0;
}

static void count_failure(GameServer *gs, User *u) {
    if (++u->failures <= MAX_LOGIN_FAILURES || !u->status) return;
    u->status = 0;
    u->locked_until = ACCOUNT_LOCK_SECONDS ? (long long)time(NULL) + ACCOUNT_LOCK_SECONDS : 0;
    printf("[AUTH] Khoa tai khoan '%s' (sai mat khau %d lan lien tiep).\n", u->username, u->failures);
    fflush(stdout);
    auth_save_accounts(gs);     /* Neu ghi loi, tai khoan van bi khoa trong RAM */
}

void auth_forget_session(User *u) {
    u->token[0] = u->old_token[0] = '\0';
    u->recover_until = u->upload_until = 0;
}

void auth_tick(GameServer *gs) {
    int changed = 0;
    long long now = now_ms();
    for (int i = 0; i < gs->user_count; ++i) {
        User *u = &gs->users[i];
        if (u->recover_until && u->recover_until <= now) {
            auth_forget_session(u);
            team_on_seat_expired(gs, i);
        }
        if (u->status || lock_remaining(u) != 0) continue;
        u->status = 1;
        u->locked_until = 0;
        u->failures = 0;
        changed = 1;
    }
    if (changed) auth_save_accounts(gs);
}

long long auth_next_deadline(const GameServer *gs) {
    long long next = -1;
    for (int i = 0; i < gs->user_count; ++i) {
        long long until = gs->users[i].recover_until;
        if (until && (next < 0 || until < next)) next = until;
    }
    return next;
}

/* === DANG KY / DANG NHAP: kiem tra o luong chinh, tinh PBKDF2 o luong phu === */

static void prepare_job(const ClientSession *cli, PasswordJob *job, const char *user, const char *pass) {
    job->client_id = cli->id;
    snprintf(job->username, sizeof(job->username), "%s", user);
    snprintf(job->password, sizeof(job->password), "%s", pass);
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
        send_to_client(cli, "400 Mat khau phai co 1-31 ky tu khong dau, khong chua khoang trang!\n");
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
    PasswordJob job;
    memset(&job, 0, sizeof(job));
    job.kind = JOB_REGISTER;
    job.user_idx = -1;
    prepare_job(cli, &job, user, pass);
    if (workers_submit(&job)) cli->busy = 1;    /* Cac lenh sau cua phien nay doi ket qua */
    else send_to_client(cli, "503 Server dang xu ly qua nhieu yeu cau. Thu lai sau.\n");
    wipe_secret(job.password, sizeof(job.password));
}

static void finish_register(GameServer *gs, ClientSession *cli, const PasswordJob *job) {
    /* Trong luc bam mat khau, mot phien khac co the da dang ky cung ten hoac dung het cho */
    if (auth_find_user(gs, job->username) >= 0) {
        send_to_client(cli, "409 Tai khoan da ton tai!\n");
        return;
    }
    if (gs->user_count >= MAX_USERS) {
        send_to_client(cli, "409 He thong da dat gioi han tai khoan!\n");
        return;
    }
    if (!job->ok) {
        send_to_client(cli, "500 Khong bam duoc mat khau. Vui long thu lai.\n");
        return;
    }
    User *u = &gs->users[gs->user_count++];
    memset(u, 0, sizeof(User));
    memcpy(u->username, job->username, sizeof(u->username));
    memcpy(u->password_hash, job->hash, sizeof(u->password_hash));
    u->status = 1;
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

/* Neu tai khoan dang bi khoa: tra loi 429 va tra ve 1 */
static int reject_locked(const User *u, ClientSession *cli) {
    long long locked = lock_remaining(u);
    if (!locked) return 0;
    char resp[160];
    if (locked < 0) snprintf(resp, sizeof(resp), "429 Tai khoan da bi khoa. Hay lien he nguoi quan ly server.\n");
    else snprintf(resp, sizeof(resp),
                  "429 Tai khoan dang bi khoa vi sai mat khau qua %d lan. Thu lai sau %lld giay.\n",
                  MAX_LOGIN_FAILURES, locked);
    send_to_client(cli, resp);
    return 1;
}

/*
 * Moi tai khoan chi co mot lan kiem tra mat khau chay tai mot thoi diem; cac lan khac nam cho o day. Nho vay
 * gui nhieu lan doan song song khong vuot duoc gioi han, ma nhieu cua so dang nhap dung cung luc van vao duoc
 * het. Moi phien co nhieu nhat mot viec (`busy`) nen MAX_CLIENTS cho la du.
 */
static PasswordJob g_parked[MAX_CLIENTS];
static int g_parked_count;

static void unpark(int index) {
    memmove(&g_parked[index], &g_parked[index + 1],
            (size_t)(g_parked_count - index - 1) * sizeof(g_parked[0]));
    wipe_secret(&g_parked[--g_parked_count], sizeof(g_parked[0]));
}

static ClientSession *find_session(GameServer *gs, unsigned long client_id) {
    for (int i = 0; i < gs->client_count; ++i)
        if (gs->clients[i].id == client_id && !gs->clients[i].closing) return &gs->clients[i];
    return NULL;
}

/* Lan kiem tra cua tai khoan nay vua xong (hoac bi huy): cho lan ke tiep trong hang bat dau */
static void next_check(GameServer *gs, int user_idx) {
    User *u = &gs->users[user_idx];
    u->checking = 0;
    for (int i = 0; i < g_parked_count && !u->checking;) {
        if (g_parked[i].user_idx != user_idx) {
            ++i;
            continue;
        }
        ClientSession *cli = find_session(gs, g_parked[i].client_id);
        if (cli && !reject_locked(u, cli)) {
            if (workers_submit(&g_parked[i])) u->checking = 1;
            else send_to_client(cli, "503 Server dang xu ly qua nhieu yeu cau. Thu lai sau.\n");
        }
        if (cli && !u->checking) {
            cli->busy = 0;
            cli->more = 1;
        }
        unpark(i);
    }
}

void auth_client_gone(GameServer *gs, unsigned long client_id) {
    for (int i = 0; i < g_parked_count; ++i) {
        if (g_parked[i].client_id != client_id) continue;
        unpark(i);
        return;
    }
    int user_idx = workers_cancel(client_id);
    if (user_idx >= 0) next_check(gs, user_idx);
}

/* Buoc chung cua LOGIN va AUTH: ap luat khoa roi giao viec so khop mat khau cho luong phu */
static void check_password(GameServer *gs, ClientSession *cli, const char *user, const char *pass, JobKind kind) {
    int idx = auth_find_user(gs, user);
    if (idx < 0) {
        send_to_client(cli, "401 Sai ten dang nhap hoac mat khau!\n");
        return;
    }
    User *u = &gs->users[idx];
    if (reject_locked(u, cli)) return;
    if (strlen(pass) >= NAME_LEN) {     /* Dai hon moi mat khau hop le: chac chan sai */
        count_failure(gs, u);
        send_to_client(cli, "401 Sai ten dang nhap hoac mat khau!\n");
        return;
    }
    PasswordJob job;
    memset(&job, 0, sizeof(job));
    job.kind = kind;
    job.user_idx = idx;
    memcpy(job.hash, u->password_hash, sizeof(job.hash));
    prepare_job(cli, &job, u->username, pass);
    if (u->checking) {
        g_parked[g_parked_count++] = job;
        cli->busy = 1;
    } else if (workers_submit(&job)) {
        u->checking = cli->busy = 1;
    } else send_to_client(cli, "503 Server dang xu ly qua nhieu yeu cau. Thu lai sau.\n");
    wipe_secret(job.password, sizeof(job.password));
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
    check_password(gs, cli, user, pass, JOB_LOGIN);
}

void cmd_auth(GameServer *gs, ClientSession *cli, const char *user, const char *pass) {
    if (!cli->local) {
        send_to_client(cli, "403 Lenh nay chi danh cho cac dich vu chay cung may voi server.\n");
        return;
    }
    if (!user[0] || !pass[0]) {
        send_to_client(cli, "400 Cu phap: AUTH <username> <password>\n");
        return;
    }
    check_password(gs, cli, user, pass, JOB_AUTH);
}

static void finish_login(GameServer *gs, ClientSession *cli, int idx) {
    /* Kiem tra tai khoan da dang nhap o phien khac chua */
    for (int i = 0; i < gs->client_count; ++i) {
        if (gs->clients[i].user_idx == idx) {
            send_to_client(cli, "409 Tai khoan nay dang hoat dong o phien khac! De xem ho so va bang xep hang o "
                                "nhieu cua so, hay dung dich vu PORTAL.\n");
            return;
        }
    }
    User *u = &gs->users[idx];
    auth_forget_session(u);
    cli->user_idx = idx;
    cli->active_question_idx = -1;

    char resp[256];
    snprintf(resp, sizeof(resp), "200 Dang nhap thanh cong! Xin chao phi cong '%s' (Coins: %d).\n",
             u->username, u->coins);
    send_to_client(cli, resp);
    battle_resend_result(gs, idx);      /* Truoc khi bao online: viec quay lai co the ket thuc ca tran dang cho */
    team_on_player_online(gs, idx);
    battle_on_player_online(gs, idx);
}

static void finish_check(GameServer *gs, ClientSession *cli, const PasswordJob *job) {
    User *u = &gs->users[job->user_idx];
    if (!job->ok) {
        count_failure(gs, u);
        send_to_client(cli, "401 Sai ten dang nhap hoac mat khau!\n");
        return;
    }
    u->failures = 0;
    if (!cli) return;
    if (job->kind == JOB_LOGIN) {
        finish_login(gs, cli, job->user_idx);
        return;
    }
    char resp[64];
    snprintf(resp, sizeof(resp), "200 AUTH %s\n", u->username);
    send_to_client(cli, resp);
}

void auth_finish_job(GameServer *gs, const PasswordJob *job) {
    /* NULL: phien da ngat trong luc cho; ket qua van duoc tinh vao so lan sai (send_to_client bo qua NULL) */
    ClientSession *cli = find_session(gs, job->client_id);
    if (cli) {
        cli->busy = 0;
        cli->more = 1;
    }
    if (job->kind == JOB_REGISTER) {
        finish_register(gs, cli, job);
        return;
    }
    finish_check(gs, cli, job);
    next_check(gs, job->user_idx);
}

void cmd_logout(GameServer *gs, ClientSession *cli) {
    if (cli->user_idx < 0) {
        send_to_client(cli, "401 Ban chua dang nhap!\n");
        return;
    }
    char resp[256];
    snprintf(resp, sizeof(resp), "200 Da dang xuat tai khoan '%s'.\n", gs->users[cli->user_idx].username);
    auth_forget_session(&gs->users[cli->user_idx]);
    cli->user_idx = -1;
    cli->active_question_idx = -1;
    send_to_client(cli, resp);
}

/* === KHOI PHUC PHIEN (Issue #15) === */

/*
 * Ket noi cu cua phi cong da chet chua? Da gui FIN hoac bi danh dau ngat thi chac chan; con neu cap mang bi rut
 * thi khong co tin hieu nao, chi thay client dang gui PING deu dan bong im lang.
 */
static int connection_is_dead(const ClientSession *cli) {
    return cli->closing || cli->eof || (cli->heartbeat && now_ms() - cli->last_heard >= HEARTBEAT_SUSPECT_MS);
}

static int ticket_matches(const char *expected, const char *ticket) {
    return expected[0] && strcmp(expected, ticket) == 0;
}

/*
 * Chi ve moi nhat duoc dung de khoi phuc, va moi lan dung lai doi ve khac. Hai truong hop thuc te cua
 * mang chap chon can xu ly rieng:
 *   - Cap mang bi rut: client da biet va noi lai, nhung server chua dong ket noi cu. Nguoi co ve dung duoc
 *     tiep quan phien neu ket noi cu co dau hieu da chet; phien dang hoat dong binh thuong thi khong ai lay
 *     duoc, ke ca khi co ve. Client nhan 401 nen thu lai vai giay truoc khi bo cuoc.
 *   - Phan hoi cua RESUME bi mat giua duong: client chi con ve cu. Ve cu (old_token) vi vay con hieu luc
 *     cho toi khi phien moi gui lenh dau tien, tuc la da nhan duoc ve moi.
 */
void cmd_session(GameServer *gs, ClientSession *cli, const char *ticket) {
    int idx = cli->user_idx;
    int resumed = 0;
    if (ticket) {
        if (idx >= 0) {
            send_to_client(cli, "409 Ban da dang nhap roi. Hay LOGOUT truoc!\n");
            return;
        }
        for (int i = 0; i < gs->user_count && idx < 0; i++) {
            const User *u = &gs->users[i];
            if (ticket_matches(u->token, ticket) || ticket_matches(u->old_token, ticket)) idx = i;
        }
    }
    if (idx < 0) {
        send_to_client(cli, ticket ? "401 Ve khong hop le hoac da het han.\n" : "401 Ban chua dang nhap!\n");
        return;
    }
    User *u = &gs->users[idx];
    if (ticket) {
        for (int i = 0; i < gs->client_count; ++i) {
            if (gs->clients[i].user_idx != idx || connection_is_dead(&gs->clients[i])) continue;
            send_to_client(cli, "409 Phien nay van dang hoat dong tren mot ket noi khac.\n");
            return;
        }
        if (!spend_contact(u)) {        /* Moi lan roi di va quay lai deu bao cho dong doi va doi thu */
            send_to_client(cli, "429 Ban ra vao qua nhieu lan. Hay doi mot giay.\n");
            return;
        }
    }
    char fresh[sizeof(u->token)];
    if (!make_token(fresh)) {
        send_to_client(cli, "500 Khong tao duoc ve. Vui long thu lai.\n");
        return;
    }
    if (ticket) {
        resumed = u->recover_until != 0;
        for (int i = 0; i < gs->client_count; ++i) {
            ClientSession *stale = &gs->clients[i];
            if (stale->user_idx != idx) continue;
            stale->user_idx = -1;       /* Khong con la phien cua phi cong nay: ngat ma khong tinh la roi mang */
            stale->closing = 1;
        }
    }
    /* Client chac chan dang giu ve no vua trinh: neu do la old_token thi giu nguyen */
    if (!ticket || ticket_matches(u->token, ticket)) memcpy(u->old_token, u->token, sizeof(u->old_token));
    memcpy(u->token, fresh, sizeof(u->token));
    u->recover_until = 0;
    cli->user_idx = idx;
    char reply[80];
    snprintf(reply, sizeof(reply), "200 SESSION %s\n", u->token);
    send_to_client(cli, reply);
    if (ticket) battle_resend_result(gs, idx);
    if (resumed) {
        team_on_player_online(gs, idx);
        battle_on_player_online(gs, idx);
    }
}

/* === VE TAI TEP (dich vu ARCHIVE) === */

void cmd_ticket(GameServer *gs, ClientSession *cli) {
    if (cli->user_idx < 0) {
        send_to_client(cli, "401 Vui long dang nhap truoc!\n");
        return;
    }
    User *u = &gs->users[cli->user_idx];
    if (!make_token(u->upload_ticket)) {
        send_to_client(cli, "500 Khong tao duoc ve. Vui long thu lai.\n");
        return;
    }
    u->upload_until = now_ms() + UPLOAD_TICKET_MS;
    char reply[80];
    snprintf(reply, sizeof(reply), "200 TICKET %s\n", u->upload_ticket);
    send_to_client(cli, reply);
}

void cmd_ticket_check(GameServer *gs, ClientSession *cli, const char *ticket) {
    if (!cli->local) {
        send_to_client(cli, "403 Lenh nay chi danh cho cac dich vu chay cung may voi server.\n");
        return;
    }
    for (int i = 0; i < gs->user_count; ++i) {
        const User *u = &gs->users[i];
        if (u->upload_until <= now_ms() || !ticket_matches(u->upload_ticket, ticket)) continue;
        char reply[80];
        snprintf(reply, sizeof(reply), "200 TICKET_CHECK %s\n", u->username);
        send_to_client(cli, reply);
        return;
    }
    send_to_client(cli, "404 Ve khong hop le hoac da het han.\n");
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
