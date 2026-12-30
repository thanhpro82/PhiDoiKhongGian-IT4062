/*
 * MODULE: QUAN LY DOI CHOI (TEAM)
 * Phu trach: Thanh vien 1 (Nguyen Tuan Thanh)
 * Tham khao dac ta lenh trong docs/PROTOCOL.md (muc 3)
 */

#include "team.h"
#include "auth.h"
#include "battle.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* === HAM TIEN ICH NOI BO === */

static int team_is_in_battle(const Team *t) {
    return (t && t->active && t->match_id >= 0);
}

static int team_find_member(const Team *t, const char *username) {
    if (!t || !t->active) return -1;
    for (int i = 0; i < t->member_count; ++i) {
        if (strcmp(t->members[i], username) == 0) {
            return i;
        }
    }
    return -1;
}

static int team_find_invite(const Team *t, const char *username) {
    if (!t || !t->active) return -1;
    for (int i = 0; i < t->invite_count; ++i) {
        if (strcmp(t->invites[i], username) == 0) {
            return i;
        }
    }
    return -1;
}

static int team_find_request(const Team *t, const char *username) {
    if (!t || !t->active) return -1;
    for (int i = 0; i < t->request_count; ++i) {
        if (strcmp(t->join_requests[i], username) == 0) {
            return i;
        }
    }
    return -1;
}

static void team_remove_invite_at(Team *t, int idx) {
    if (!t || idx < 0 || idx >= t->invite_count) return;
    for (int i = idx; i < t->invite_count - 1; ++i) {
        t->invite_until[i] = t->invite_until[i + 1];
        strncpy(t->invites[i], t->invites[i + 1], NAME_LEN - 1);
        t->invites[i][NAME_LEN - 1] = '\0';
    }
    t->invite_count--;
    t->invites[t->invite_count][0] = '\0';
}

static void team_remove_request_at(Team *t, int idx) {
    if (!t || idx < 0 || idx >= t->request_count) return;
    for (int i = idx; i < t->request_count - 1; ++i) {
        t->request_until[i] = t->request_until[i + 1];
        strncpy(t->join_requests[i], t->join_requests[i + 1], NAME_LEN - 1);
        t->join_requests[i][NAME_LEN - 1] = '\0';
    }
    t->request_count--;
    t->join_requests[t->request_count][0] = '\0';
}

/* Loi moi hoac don xin khong con gia tri: bao cho ca nguoi gui lan nguoi nhan, de khong ai ngoi cho mot loi da mat */
static void notify_void(GameServer *gs, const Team *t, const char *format, const char *username, const char *reason) {
    char note[256];
    snprintf(note, sizeof(note), format, username, t->name, reason);
    /* Tru doi truong vua tu giai tan doi va phi cong vua vao doi khac: ho biet roi */
    int leader = auth_find_user(gs, t->leader), pilot = auth_find_user(gs, username);
    if (leader >= 0 && gs->users[leader].team_id >= 0) notify_user(gs, t->leader, note);
    if (pilot >= 0 && gs->users[pilot].team_id < 0) notify_user(gs, username, note);
}

static void drop_invite(GameServer *gs, Team *t, int index, const char *reason) {
    notify_void(gs, t, "210 Loi moi '%s' gia nhap doi '%s' %s.\n", t->invites[index], reason);
    team_remove_invite_at(t, index);
}

static void drop_request(GameServer *gs, Team *t, int index, const char *reason) {
    notify_void(gs, t, "210 Don cua '%s' xin gia nhap doi '%s' %s.\n", t->join_requests[index], reason);
    team_remove_request_at(t, index);
}

/* Phi cong vua vao doi `joined`: moi loi moi va don xin khac cua nguoi do khong con gia tri */
static void team_cleanup_user_pending(GameServer *gs, const char *username, int joined) {
    const char *reason = "da bi huy: phi cong da vao doi khac";
    for (int i = 0; i < MAX_TEAMS; ++i) {
        Team *t = &gs->teams[i];
        int invite = team_find_invite(t, username), request = team_find_request(t, username);
        if (i == joined) {
            team_remove_invite_at(t, invite);
            team_remove_request_at(t, request);
            continue;
        }
        if (invite >= 0) drop_invite(gs, t, invite, reason);
        if (request >= 0) drop_request(gs, t, request, reason);
    }
}

static int team_member_online(const GameServer *gs, const char *username) {
    int uid = auth_find_user(gs, username);
    if (uid < 0) return 0;
    for (int i = 0; i < gs->client_count; ++i) {
        if (gs->clients[i].user_idx == uid) return 1;
    }
    return 0;
}

/* Chon nguoi ke nhiem Doi truong: uu tien thanh vien dang truc tuyen (khac `exclude`) */
static const char *team_pick_successor(const GameServer *gs, const Team *t, const char *exclude) {
    const char *fallback = NULL;
    for (int i = 0; i < t->member_count; ++i) {
        if (exclude && strcmp(t->members[i], exclude) == 0) continue;
        if (team_member_online(gs, t->members[i])) return t->members[i];
        if (!fallback) fallback = t->members[i];
    }
    return fallback;
}

/* === HAM CONG KHAI === */

User *require_logged_in(GameServer *gs, ClientSession *cli) {
    if (cli->user_idx < 0 || cli->user_idx >= gs->user_count) {
        send_to_client(cli, "401 Vui long dang nhap truoc!\n");
        return NULL;
    }
    return &gs->users[cli->user_idx];
}

int spend_contact(User *u) {
    long long now = now_ms();
    if (u->contact_clock < now) u->contact_clock = now;
    if (u->contact_clock - now > (CONTACT_BURST - 1) * CONTACT_EVERY_MS) return 0;
    u->contact_clock += CONTACT_EVERY_MS;
    return 1;
}

int may_contact(GameServer *gs, ClientSession *cli) {
    if (spend_contact(&gs->users[cli->user_idx])) return 1;
    send_to_client(cli, "429 Ban dang gui qua nhieu loi moi. Hay doi vai giay.\n");
    return 0;
}

void append_fmt(char *buf, size_t buf_size, size_t *pos, const char *fmt, ...) {
    if (*pos >= buf_size - 1) return;
    va_list args;
    va_start(args, fmt);
    int written = vsnprintf(buf + *pos, buf_size - *pos, fmt, args);
    va_end(args);
    if (written > 0) {
        size_t avail = buf_size - 1 - *pos;
        *pos += ((size_t)written < avail) ? (size_t)written : avail;
    }
}

void notify_team_except(GameServer *gs, int team_id, const char *exclude1, const char *exclude2, const char *msg) {
    if (team_id < 0 || team_id >= MAX_TEAMS || !gs->teams[team_id].active) return;
    Team *t = &gs->teams[team_id];
    for (int i = 0; i < t->member_count; ++i) {
        if (exclude1 && strcmp(t->members[i], exclude1) == 0) continue;
        if (exclude2 && strcmp(t->members[i], exclude2) == 0) continue;
        notify_user(gs, t->members[i], msg);
    }
}

int team_find_by_name(const GameServer *gs, const char *name) {
    for (int i = 0; i < MAX_TEAMS; ++i) {
        if (gs->teams[i].active && strcmp(gs->teams[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

int team_is_leader(const Team *t, const char *username) {
    return (t && t->active && strcmp(t->leader, username) == 0);
}

/* So byte noi tiep cua mot ky tu UTF-8 bat dau bang `first`; -1 neu khong ky tu nao bat dau nhu vay */
static int utf8_tail(unsigned char first) {
    return first < 0x80 ? 0 : first < 0xc2 ? -1 : first < 0xe0 ? 1 : first < 0xf0 ? 2 : first < 0xf5 ? 3 : -1;
}

/*
 * Ten doi tro thanh mot truong trong thong bao va lich su, va hien tren terminal cua nguoi khac. Vi vay ten phai la
 * UTF-8 dung, khong co ky tu phan cach cua giao thuc hay ky tu dieu khien (ke ca U+0080 - U+009F).
 */
static int team_valid_name(const char *name) {
    if (strcmp(name, "-") == 0) return 0;       /* "-" trong lich su nghia la khong co doi thang */
    for (const unsigned char *p = (const unsigned char *)name; *p;) {
        int more = utf8_tail(*p);
        if (more < 0 || *p < 0x20 || *p == 0x7f || *p == '|' || *p == '\'' || (*p == 0xc2 && p[1] < 0xa0)) return 0;
        for (++p; more > 0; --more, ++p)
            if ((*p & 0xc0) != 0x80) return 0;
    }
    return 1;
}

/* Giai tan doi: go cac thanh vien con lai, huy moi loi dang cho cua doi va tra lai cho trong */
static void team_disband(GameServer *gs, int tid) {
    Team *t = &gs->teams[tid];
    battle_cancel_challenges(gs, tid, "da giai tan");
    while (t->invite_count) drop_invite(gs, t, t->invite_count - 1, "da bi huy: doi da giai tan");
    while (t->request_count) drop_request(gs, t, t->request_count - 1, "da bi huy: doi da giai tan");
    for (int i = 0; i < t->member_count; ++i) {
        int uid = auth_find_user(gs, t->members[i]);
        if (uid >= 0) gs->users[uid].team_id = -1;
    }
    memset(t, 0, sizeof(Team));
    t->match_id = -1;
    if (gs->team_count > 0) gs->team_count--;
}

/* Doi bo hoang: khong con thanh vien nao truc tuyen hoac dang duoc giu cho sau khi mat mang */
static int team_is_abandoned(const GameServer *gs, const Team *t) {
    if (team_is_in_battle(t)) return 0;
    for (int i = 0; i < t->member_count; ++i) {
        int uid = auth_find_user(gs, t->members[i]);
        if (team_member_online(gs, t->members[i]) || (uid >= 0 && gs->users[uid].recover_until)) return 0;
    }
    return 1;
}

/* Cho cho doi moi, hoac -1. Khi het cho, doi bo hoang duoc lap som nhat phai nhuong lai. */
static int team_find_slot(GameServer *gs) {
    int oldest = -1;
    for (int i = 0; i < MAX_TEAMS; ++i) {
        const Team *t = &gs->teams[i];
        if (!t->active) return i;
        if ((oldest < 0 || t->serial < gs->teams[oldest].serial) && team_is_abandoned(gs, t)) oldest = i;
    }
    if (oldest >= 0) team_disband(gs, oldest);
    return oldest;
}

void cmd_team_create(GameServer *gs, ClientSession *cli, const char *team_name) {
    User *u = require_logged_in(gs, cli);
    if (!u) return;

    if (!team_name || !team_name[0]) {
        send_to_client(cli, "400 Cu phap: TEAM_CREATE <team_name>\n");
        return;
    }
    if (strlen(team_name) >= NAME_LEN) {
        send_to_client(cli, "400 Ten doi qua dai (toi da 31 byte, chu co dau tinh 2-3 byte)!\n");
        return;
    }
    if (!team_valid_name(team_name)) {
        send_to_client(cli, "400 Ten doi khong duoc chua ky tu |, ', ky tu dieu khien hay ky tu khong phai UTF-8, hoac chi la dau -!\n");
        return;
    }
    if (u->team_id >= 0 && u->team_id < MAX_TEAMS && gs->teams[u->team_id].active) {
        char resp[256];
        snprintf(resp, sizeof(resp),
                 "409 Ban da thuoc doi '%s'! Hay roi doi truoc khi tao doi moi.\n",
                 gs->teams[u->team_id].name);
        send_to_client(cli, resp);
        return;
    }
    if (team_find_by_name(gs, team_name) >= 0) {
        char resp[256];
        snprintf(resp, sizeof(resp), "409 Ten doi '%s' da ton tai!\n", team_name);
        send_to_client(cli, resp);
        return;
    }

    int slot = team_find_slot(gs);
    if (slot < 0) {
        send_to_client(cli, "409 He thong da dat gioi han so doi hoat dong!\n");
        return;
    }

    Team *t = &gs->teams[slot];
    memset(t, 0, sizeof(Team));
    t->active = 1;
    strncpy(t->name, team_name, NAME_LEN - 1);
    strncpy(t->leader, u->username, NAME_LEN - 1);
    strncpy(t->members[0], u->username, NAME_LEN - 1);
    t->member_count = 1;
    t->match_id = -1;
    t->serial = ++gs->last_team_serial;
    gs->team_count++;

    u->team_id = slot;
    team_cleanup_user_pending(gs, u->username, slot);

    char resp[256];
    snprintf(resp, sizeof(resp),
             "201 Tao doi '%s' thanh cong! Ban la Doi truong (1/%d thanh vien).\n",
             t->name, MAX_TEAM_MEMBERS);
    send_to_client(cli, resp);
}

void cmd_team_list(GameServer *gs, ClientSession *cli) {
    User *u = require_logged_in(gs, cli);
    if (!u) return;

    int active_cnt = 0;
    for (int i = 0; i < MAX_TEAMS; ++i) {
        if (gs->teams[i].active) active_cnt++;
    }

    if (active_cnt == 0) {
        send_to_client(cli, "200 TEAM_LIST | Hien tai chua co doi nao hoat dong.\n");
        return;
    }

    /* Du cho MAX_TEAMS doi voi ten doi & ten doi truong dai toi da */
    char resp[MAX_RESPONSE_LEN];
    size_t pos = 0;
    resp[0] = '\0';
    append_fmt(resp, sizeof(resp) - 1, &pos, "200 TEAM_LIST (%d doi)", active_cnt);

    for (int i = 0; i < MAX_TEAMS; ++i) {
        const Team *t = &gs->teams[i];
        if (!t->active) continue;
        const char *state = team_is_in_battle(t) ? "DANG DAU" : "DANG RANH";
        append_fmt(resp, sizeof(resp) - 1, &pos,
                   " | %s (Leader: %s, %d/%d, %s)",
                   t->name, t->leader, t->member_count, MAX_TEAM_MEMBERS, state);
    }

    resp[pos++] = '\n';
    resp[pos] = '\0';
    send_to_client(cli, resp);
}

/* Machine-readable directory. Include only the caller's pending actions,
 * so invitations can be recovered after reconnecting. */
void cmd_team_directory(GameServer *gs, ClientSession *cli) {
    User *u = require_logged_in(gs, cli);
    if (!u) return;
    const Team *mine = u->team_id >= 0 ? &gs->teams[u->team_id] : NULL;
    char resp[32 + MAX_TEAMS * (2 * NAME_LEN + 16)];
    size_t pos = 0;
    append_fmt(resp, sizeof(resp) - 1, &pos, "200 TEAMS");
    for (int i = 0; i < MAX_TEAMS; i++) {
        const Team *t = &gs->teams[i];
        if (!t->active) continue;
        append_fmt(resp, sizeof(resp) - 1, &pos, " %s %s %d %d %d %d %d",
                   t->name, t->leader, t->member_count, team_is_in_battle(t),
                   team_find_invite(t, u->username) >= 0,
                   team_find_request(t, u->username) >= 0,
                   mine && battle_is_challenged(t, u->team_id));
    }
    resp[pos++] = '\n';
    resp[pos] = '\0';
    send_to_client(cli, resp);
}

void cmd_team_info(GameServer *gs, ClientSession *cli) {
    User *u = require_logged_in(gs, cli);
    if (!u) return;

    if (u->team_id < 0 || u->team_id >= MAX_TEAMS || !gs->teams[u->team_id].active) {
        send_to_client(cli, "404 Ban chua tham gia doi nao!\n");
        return;
    }

    const Team *t = &gs->teams[u->team_id];

    char resp[MAX_RESPONSE_LEN];
    size_t pos = 0;
    resp[0] = '\0';

    append_fmt(resp, sizeof(resp) - 1, &pos,
               "200 TEAM_INFO | Doi: %s | Trang thai: %s | Doi truong: %s | Thanh vien (%d/%d): ",
               t->name, team_is_in_battle(t) ? "DANG DAU" : "DANG RANH", t->leader, t->member_count, MAX_TEAM_MEMBERS);

    for (int i = 0; i < t->member_count; ++i) {
        append_fmt(resp, sizeof(resp) - 1, &pos, "%s%s",
                   (i > 0 ? ", " : ""), t->members[i]);
    }

    append_fmt(resp, sizeof(resp) - 1, &pos, " | Loi moi da gui: ");
    if (t->invite_count == 0) {
        append_fmt(resp, sizeof(resp) - 1, &pos, "Khong co");
    } else {
        for (int i = 0; i < t->invite_count; ++i) {
            append_fmt(resp, sizeof(resp) - 1, &pos, "%s%s",
                       (i > 0 ? ", " : ""), t->invites[i]);
        }
    }

    append_fmt(resp, sizeof(resp) - 1, &pos, " | Xin gia nhap: ");
    if (t->request_count == 0) {
        append_fmt(resp, sizeof(resp) - 1, &pos, "Khong co");
    } else {
        for (int i = 0; i < t->request_count; ++i) {
            append_fmt(resp, sizeof(resp) - 1, &pos, "%s%s",
                       (i > 0 ? ", " : ""), t->join_requests[i]);
        }
    }

    append_fmt(resp, sizeof(resp) - 1, &pos, " | Thach dau cho duyet: ");
    int challenges = 0;
    for (int i = 0; i < MAX_TEAMS; ++i)
        if (battle_is_challenged(t, i))
            append_fmt(resp, sizeof(resp) - 1, &pos, "%s%s", challenges++ ? ", " : "", gs->teams[i].name);
    if (!challenges) append_fmt(resp, sizeof(resp) - 1, &pos, "Khong co");
    append_fmt(resp, sizeof(resp) - 1, &pos, " | Mode: %dv%d | Lobby: ", t->member_count, t->member_count);
    for (int i = 0; i < t->member_count; i++) {
        const char *state = !team_member_online(gs, t->members[i]) ? "Offline" :
                            t->ready[i] ? "Online/Ready" : "Online/Not ready";
        append_fmt(resp, sizeof(resp) - 1, &pos, "%s%s=%s", i ? ", " : "", t->members[i], state);
    }

    resp[pos++] = '\n';
    resp[pos] = '\0';
    send_to_client(cli, resp);
}

void cmd_team_invite(GameServer *gs, ClientSession *cli, const char *target_user) {
    User *u = require_logged_in(gs, cli);
    if (!u) return;

    if (!target_user || !target_user[0]) {
        send_to_client(cli, "400 Cu phap: TEAM_INVITE <username>\n");
        return;
    }
    if (u->team_id < 0 || u->team_id >= MAX_TEAMS || !gs->teams[u->team_id].active) {
        send_to_client(cli, "404 Ban chua tham gia doi nao!\n");
        return;
    }

    Team *t = &gs->teams[u->team_id];
    if (!team_is_leader(t, u->username)) {
        send_to_client(cli, "403 Chi Doi truong moi co quyen moi thanh vien!\n");
        return;
    }
    if (team_is_in_battle(t)) {
        send_to_client(cli, "409 Khong the moi thanh vien khi doi dang trong tran dau!\n");
        return;
    }
    if (t->member_count >= MAX_TEAM_MEMBERS) {
        char resp[256];
        snprintf(resp, sizeof(resp), "409 Doi da du %d/%d thanh vien!\n",
                 t->member_count, MAX_TEAM_MEMBERS);
        send_to_client(cli, resp);
        return;
    }
    if (strcmp(target_user, u->username) == 0) {
        send_to_client(cli, "400 Khong the tu moi chinh minh!\n");
        return;
    }

    int target_idx = auth_find_user(gs, target_user);
    if (target_idx < 0) {
        char resp[256];
        snprintf(resp, sizeof(resp), "404 Khong tim thay nguoi choi '%s'!\n", target_user);
        send_to_client(cli, resp);
        return;
    }

    User *target = &gs->users[target_idx];
    if (target->team_id >= 0 && target->team_id < MAX_TEAMS && gs->teams[target->team_id].active) {
        char resp[256];
        snprintf(resp, sizeof(resp), "409 Nguoi choi '%s' da thuoc mot doi khac!\n", target->username);
        send_to_client(cli, resp);
        return;
    }
    if (team_find_invite(t, target->username) >= 0) {
        char resp[256];
        snprintf(resp, sizeof(resp), "409 Ban da gui loi moi cho '%s' truoc do!\n", target->username);
        send_to_client(cli, resp);
        return;
    }
    if (t->invite_count >= MAX_PENDING_ITEMS) {
        send_to_client(cli, "409 Danh sach loi moi cua doi da day!\n");
        return;
    }
    if (!may_contact(gs, cli)) return;

    strncpy(t->invites[t->invite_count], target->username, NAME_LEN - 1);
    t->invites[t->invite_count][NAME_LEN - 1] = '\0';
    t->invite_until[t->invite_count++] = now_ms() + LOBBY_TTL_MS;

    char note[256];
    snprintf(note, sizeof(note),
             "210 Doi '%s' (Doi truong: %s) moi ban gia nhap doi! Dung lenh: TEAM_ACCEPT_INVITE %s\n",
             t->name, t->leader, t->name);
    notify_user(gs, target->username, note);

    char resp[256];
    snprintf(resp, sizeof(resp), "200 Da gui loi moi gia nhap doi '%s' toi '%s'.\n",
             t->name, target->username);
    send_to_client(cli, resp);
}

void cmd_team_accept_invite(GameServer *gs, ClientSession *cli, const char *team_name) {
    User *u = require_logged_in(gs, cli);
    if (!u) return;

    if (!team_name || !team_name[0]) {
        send_to_client(cli, "400 Cu phap: TEAM_ACCEPT_INVITE <team_name>\n");
        return;
    }
    if (u->team_id >= 0 && u->team_id < MAX_TEAMS && gs->teams[u->team_id].active) {
        char resp[256];
        snprintf(resp, sizeof(resp),
                 "409 Ban da thuoc doi '%s'! Hay roi doi truoc khi gia nhap doi khac.\n",
                 gs->teams[u->team_id].name);
        send_to_client(cli, resp);
        return;
    }

    int tid = team_find_by_name(gs, team_name);
    if (tid < 0) {
        char resp[256];
        snprintf(resp, sizeof(resp), "404 Khong tim thay doi '%s'!\n", team_name);
        send_to_client(cli, resp);
        return;
    }

    Team *t = &gs->teams[tid];
    int inv_idx = team_find_invite(t, u->username);
    if (inv_idx < 0) {
        char resp[256];
        snprintf(resp, sizeof(resp), "404 Ban khong co loi moi nao tu doi '%s'!\n", t->name);
        send_to_client(cli, resp);
        return;
    }
    if (team_is_in_battle(t)) {
        char resp[256];
        snprintf(resp, sizeof(resp),
                 "409 Doi '%s' dang trong tran dau, khong the gia nhap luc nay!\n", t->name);
        send_to_client(cli, resp);
        return;
    }
    if (t->member_count >= MAX_TEAM_MEMBERS) {
        team_remove_invite_at(t, inv_idx);
        char resp[256];
        snprintf(resp, sizeof(resp), "409 Doi '%s' da du %d/%d thanh vien!\n",
                 t->name, t->member_count, MAX_TEAM_MEMBERS);
        send_to_client(cli, resp);
        return;
    }

    strncpy(t->members[t->member_count], u->username, NAME_LEN - 1);
    t->members[t->member_count][NAME_LEN - 1] = '\0';
    t->member_count++;
    memset(t->ready, 0, sizeof(t->ready));
    u->team_id = tid;

    team_cleanup_user_pending(gs, u->username, tid);

    char note[256];
    snprintf(note, sizeof(note),
             "210 Nguoi choi '%s' da chap nhan loi moi va gia nhap doi '%s' (%d/%d).\n",
             u->username, t->name, t->member_count, MAX_TEAM_MEMBERS);
    notify_team_except(gs, tid, u->username, NULL, note);

    char resp[256];
    snprintf(resp, sizeof(resp),
             "200 Ban da gia nhap doi '%s' thanh cong (%d/%d thanh vien)!\n",
             t->name, t->member_count, MAX_TEAM_MEMBERS);
    send_to_client(cli, resp);
}

void cmd_team_request(GameServer *gs, ClientSession *cli, const char *team_name) {
    User *u = require_logged_in(gs, cli);
    if (!u) return;

    if (!team_name || !team_name[0]) {
        send_to_client(cli, "400 Cu phap: TEAM_REQUEST <team_name>\n");
        return;
    }
    if (u->team_id >= 0 && u->team_id < MAX_TEAMS && gs->teams[u->team_id].active) {
        char resp[256];
        snprintf(resp, sizeof(resp),
                 "409 Ban da thuoc doi '%s'! Hay roi doi truoc khi xin gia nhap doi khac.\n",
                 gs->teams[u->team_id].name);
        send_to_client(cli, resp);
        return;
    }

    int tid = team_find_by_name(gs, team_name);
    if (tid < 0) {
        char resp[256];
        snprintf(resp, sizeof(resp), "404 Khong tim thay doi '%s'!\n", team_name);
        send_to_client(cli, resp);
        return;
    }

    Team *t = &gs->teams[tid];
    if (team_is_in_battle(t)) {
        char resp[256];
        snprintf(resp, sizeof(resp),
                 "409 Doi '%s' dang trong tran dau, khong the xin gia nhap luc nay!\n", t->name);
        send_to_client(cli, resp);
        return;
    }
    if (t->member_count >= MAX_TEAM_MEMBERS) {
        char resp[256];
        snprintf(resp, sizeof(resp), "409 Doi '%s' da du %d/%d thanh vien!\n",
                 t->name, t->member_count, MAX_TEAM_MEMBERS);
        send_to_client(cli, resp);
        return;
    }
    if (team_find_request(t, u->username) >= 0) {
        char resp[256];
        snprintf(resp, sizeof(resp),
                 "409 Ban da gui yeu cau xin gia nhap doi '%s' truoc do!\n", t->name);
        send_to_client(cli, resp);
        return;
    }
    if (t->request_count >= MAX_PENDING_ITEMS) {
        char resp[256];
        snprintf(resp, sizeof(resp), "409 Danh sach yeu cau vao doi '%s' da day!\n", t->name);
        send_to_client(cli, resp);
        return;
    }
    if (!may_contact(gs, cli)) return;

    strncpy(t->join_requests[t->request_count], u->username, NAME_LEN - 1);
    t->join_requests[t->request_count][NAME_LEN - 1] = '\0';
    t->request_until[t->request_count++] = now_ms() + LOBBY_TTL_MS;

    char note[256];
    snprintf(note, sizeof(note),
             "210 Nguoi choi '%s' xin gia nhap doi '%s'! Dung lenh: TEAM_APPROVE %s\n",
             u->username, t->name, u->username);
    notify_user(gs, t->leader, note);

    char resp[256];
    snprintf(resp, sizeof(resp),
             "200 Da gui yeu cau xin gia nhap doi '%s'. Cho Doi truong '%s' phe duyet.\n",
             t->name, t->leader);
    send_to_client(cli, resp);
}

void cmd_team_approve(GameServer *gs, ClientSession *cli, const char *target_user) {
    User *u = require_logged_in(gs, cli);
    if (!u) return;

    if (!target_user || !target_user[0]) {
        send_to_client(cli, "400 Cu phap: TEAM_APPROVE <username>\n");
        return;
    }
    if (u->team_id < 0 || u->team_id >= MAX_TEAMS || !gs->teams[u->team_id].active) {
        send_to_client(cli, "404 Ban chua tham gia doi nao!\n");
        return;
    }

    int tid = u->team_id;
    Team *t = &gs->teams[tid];
    if (!team_is_leader(t, u->username)) {
        send_to_client(cli, "403 Chi Doi truong moi co quyen phe duyet thanh vien!\n");
        return;
    }
    if (team_is_in_battle(t)) {
        send_to_client(cli, "409 Khong the phe duyet thanh vien khi doi dang trong tran dau!\n");
        return;
    }

    int req_idx = team_find_request(t, target_user);
    if (req_idx < 0) {
        char resp[256];
        snprintf(resp, sizeof(resp),
                 "404 Khong tim thay yeu cau gia nhap cua '%s'!\n", target_user);
        send_to_client(cli, resp);
        return;
    }
    if (t->member_count >= MAX_TEAM_MEMBERS) {
        char resp[256];
        snprintf(resp, sizeof(resp), "409 Doi da du %d/%d thanh vien!\n",
                 t->member_count, MAX_TEAM_MEMBERS);
        send_to_client(cli, resp);
        return;
    }

    int target_idx = auth_find_user(gs, target_user);
    if (target_idx < 0) {
        team_remove_request_at(t, req_idx);
        char resp[256];
        snprintf(resp, sizeof(resp), "404 Khong tim thay nguoi choi '%s'!\n", target_user);
        send_to_client(cli, resp);
        return;
    }

    User *target = &gs->users[target_idx];
    if (target->team_id >= 0 && target->team_id < MAX_TEAMS && gs->teams[target->team_id].active) {
        team_remove_request_at(t, req_idx);
        char resp[256];
        snprintf(resp, sizeof(resp),
                 "409 Nguoi choi '%s' da gia nhap mot doi khac!\n", target->username);
        send_to_client(cli, resp);
        return;
    }

    strncpy(t->members[t->member_count], target->username, NAME_LEN - 1);
    t->members[t->member_count][NAME_LEN - 1] = '\0';
    t->member_count++;
    memset(t->ready, 0, sizeof(t->ready));
    target->team_id = tid;

    team_cleanup_user_pending(gs, target->username, tid);

    char target_note[256];
    snprintf(target_note, sizeof(target_note),
             "210 Yeu cau gia nhap doi '%s' cua ban da duoc Doi truong '%s' phe duyet (%d/%d)!\n",
             t->name, t->leader, t->member_count, MAX_TEAM_MEMBERS);
    notify_user(gs, target->username, target_note);

    char team_note[256];
    snprintf(team_note, sizeof(team_note),
             "210 Thanh vien moi '%s' da gia nhap doi '%s' (%d/%d).\n",
             target->username, t->name, t->member_count, MAX_TEAM_MEMBERS);
    notify_team_except(gs, tid, u->username, target->username, team_note);

    char resp[256];
    snprintf(resp, sizeof(resp),
             "200 Da phe duyet '%s' gia nhap doi '%s' (%d/%d thanh vien).\n",
             target->username, t->name, t->member_count, MAX_TEAM_MEMBERS);
    send_to_client(cli, resp);
}

void cmd_team_kick(GameServer *gs, ClientSession *cli, const char *target_user) {
    User *u = require_logged_in(gs, cli);
    if (!u) return;

    if (!target_user || !target_user[0]) {
        send_to_client(cli, "400 Cu phap: TEAM_KICK <username>\n");
        return;
    }
    if (u->team_id < 0 || u->team_id >= MAX_TEAMS || !gs->teams[u->team_id].active) {
        send_to_client(cli, "404 Ban chua tham gia doi nao!\n");
        return;
    }

    int tid = u->team_id;
    Team *t = &gs->teams[tid];
    if (!team_is_leader(t, u->username)) {
        send_to_client(cli, "403 Chi Doi truong moi co quyen xoa thanh vien!\n");
        return;
    }
    if (team_is_in_battle(t)) {
        send_to_client(cli, "409 Khong the xoa thanh vien khi doi dang trong tran dau!\n");
        return;
    }
    if (strcmp(target_user, u->username) == 0) {
        send_to_client(cli, "400 Doi truong khong the tu xoa chinh minh! Hay dung TEAM_LEAVE.\n");
        return;
    }

    int m_idx = team_find_member(t, target_user);
    if (m_idx < 0) {
        char resp[256];
        snprintf(resp, sizeof(resp),
                 "404 Thanh vien '%s' khong thuoc doi cua ban!\n", target_user);
        send_to_client(cli, resp);
        return;
    }

    for (int i = m_idx; i < t->member_count - 1; ++i) {
        strncpy(t->members[i], t->members[i + 1], NAME_LEN - 1);
        t->members[i][NAME_LEN - 1] = '\0';
    }
    t->member_count--;
    memset(t->ready, 0, sizeof(t->ready));
    t->members[t->member_count][0] = '\0';

    int target_idx = auth_find_user(gs, target_user);
    if (target_idx >= 0) {
        gs->users[target_idx].team_id = -1;
    }

    char kicked_note[256];
    snprintf(kicked_note, sizeof(kicked_note),
             "210 Ban da bi Doi truong '%s' xoa khoi doi '%s'.\n",
             t->leader, t->name);
    notify_user(gs, target_user, kicked_note);

    char team_note[256];
    snprintf(team_note, sizeof(team_note),
             "210 Thanh vien '%s' da bi xoa khoi doi '%s' (%d/%d).\n",
             target_user, t->name, t->member_count, MAX_TEAM_MEMBERS);
    notify_team_except(gs, tid, u->username, NULL, team_note);

    char resp[256];
    snprintf(resp, sizeof(resp),
             "200 Da xoa thanh vien '%s' khoi doi '%s' (%d/%d thanh vien).\n",
             target_user, t->name, t->member_count, MAX_TEAM_MEMBERS);
    send_to_client(cli, resp);
}

void cmd_team_leave(GameServer *gs, ClientSession *cli) {
    User *u = require_logged_in(gs, cli);
    if (!u) return;

    if (u->team_id < 0 || u->team_id >= MAX_TEAMS || !gs->teams[u->team_id].active) {
        send_to_client(cli, "404 Ban chua tham gia doi nao!\n");
        return;
    }

    int tid = u->team_id;
    Team *t = &gs->teams[tid];
    if (team_is_in_battle(t)) {
        send_to_client(cli, "409 Khong the roi doi khi doi dang trong tran dau!\n");
        return;
    }

    char team_name[NAME_LEN];
    strncpy(team_name, t->name, NAME_LEN - 1);
    team_name[NAME_LEN - 1] = '\0';

    int was_leader = team_is_leader(t, u->username);
    int m_idx = team_find_member(t, u->username);
    if (m_idx >= 0) {
        for (int i = m_idx; i < t->member_count - 1; ++i) {
            strncpy(t->members[i], t->members[i + 1], NAME_LEN - 1);
            t->members[i][NAME_LEN - 1] = '\0';
        }
        t->member_count--;
        memset(t->ready, 0, sizeof(t->ready));
        t->members[t->member_count][0] = '\0';
    }
    u->team_id = -1;

    if (t->member_count <= 0) {
        team_disband(gs, tid);
        char resp[256];
        snprintf(resp, sizeof(resp),
                 "200 Ban da roi doi '%s'. Doi khong con thanh vien nen da duoc giai tan.\n",
                 team_name);
        send_to_client(cli, resp);
        return;
    }

    if (was_leader) {
        strncpy(t->leader, team_pick_successor(gs, t, NULL), NAME_LEN - 1);
        t->leader[NAME_LEN - 1] = '\0';

        char note[256];
        snprintf(note, sizeof(note),
                 "210 Doi truong '%s' da roi doi '%s'. '%s' tro thanh Doi truong moi (%d/%d).\n",
                 u->username, team_name, t->leader, t->member_count, MAX_TEAM_MEMBERS);
        notify_team(gs, tid, note);

        char resp[256];
        snprintf(resp, sizeof(resp),
                 "200 Ban da roi doi '%s'. Quyen Doi truong da chuyen cho '%s'.\n",
                 team_name, t->leader);
        send_to_client(cli, resp);
    } else {
        char note[256];
        snprintf(note, sizeof(note),
                 "210 Thanh vien '%s' da roi khoi doi '%s' (%d/%d).\n",
                 u->username, team_name, t->member_count, MAX_TEAM_MEMBERS);
        notify_team(gs, tid, note);

        char resp[256];
        snprintf(resp, sizeof(resp), "200 Ban da roi khoi doi '%s'.\n", team_name);
        send_to_client(cli, resp);
    }
}

/* Trong tran, module Tran dau da bao viec nay */
static void notify_lobby(GameServer *gs, const User *u, const char *state) {
    char note[128];
    if (team_is_in_battle(&gs->teams[u->team_id])) return;
    snprintf(note, sizeof(note), "210 LOBBY | %s %s\n", u->username, state);
    notify_team_except(gs, u->team_id, u->username, NULL, note);
}

void team_on_player_offline(GameServer *gs, int user_idx) {
    if (user_idx < 0 || user_idx >= gs->user_count) return;
    const User *u = &gs->users[user_idx];
    int tid = u->team_id;
    if (tid < 0 || tid >= MAX_TEAMS || !gs->teams[tid].active) return;

    Team *t = &gs->teams[tid];
    int index = team_find_member(t, u->username);
    if (index >= 0) t->ready[index] = 0;
    notify_lobby(gs, u, "offline");
    if (!u->recover_until) team_on_seat_expired(gs, user_idx);
}

void team_on_seat_expired(GameServer *gs, int user_idx) {
    const User *u = &gs->users[user_idx];
    int tid = u->team_id;
    if (tid < 0 || !gs->teams[tid].active) return;
    Team *t = &gs->teams[tid];
    if (!team_is_leader(t, u->username) || team_member_online(gs, u->username)) return;

    /* Chi chuyen quyen khi co thanh vien khac dang truc tuyen de tiep quan */
    const char *next = team_pick_successor(gs, t, u->username);
    if (!next || !team_member_online(gs, next)) return;

    strncpy(t->leader, next, NAME_LEN - 1);
    t->leader[NAME_LEN - 1] = '\0';

    char note[256];
    snprintf(note, sizeof(note),
             "210 Doi truong '%s' da roi mang. '%s' tro thanh Doi truong moi cua doi '%s'.\n",
             u->username, t->leader, t->name);
    notify_team(gs, tid, note);
}

void team_on_player_online(GameServer *gs, int user_idx) {
    if (user_idx < 0 || user_idx >= gs->user_count) return;
    const User *u = &gs->users[user_idx];
    int tid = u->team_id;
    if (tid < 0 || tid >= MAX_TEAMS || !gs->teams[tid].active) return;

    Team *t = &gs->teams[tid];
    notify_lobby(gs, u, "online");
    if (team_is_leader(t, u->username) || team_member_online(gs, t->leader)) return;
    int leader = auth_find_user(gs, t->leader);
    if (leader >= 0 && gs->users[leader].recover_until) return;     /* Doi truong co the con quay lai */

    char old_leader[NAME_LEN];
    strncpy(old_leader, t->leader, NAME_LEN - 1);
    old_leader[NAME_LEN - 1] = '\0';
    strncpy(t->leader, u->username, NAME_LEN - 1);
    t->leader[NAME_LEN - 1] = '\0';

    char note[256];
    snprintf(note, sizeof(note),
             "210 Doi truong '%s' dang ngoai tuyen. '%s' tro thanh Doi truong moi cua doi '%s'.\n",
             old_leader, t->leader, t->name);
    notify_team(gs, tid, note);
}

void team_expire(GameServer *gs) {
    long long now = now_ms();
    for (int i = 0; i < MAX_TEAMS; i++) {
        Team *t = &gs->teams[i];
        if (!t->active) continue;
        for (int j = t->invite_count - 1; j >= 0; j--) {
            if (t->invite_until[j] <= now) drop_invite(gs, t, j, "da het han");
        }
        for (int j = t->request_count - 1; j >= 0; j--) {
            if (t->request_until[j] <= now) drop_request(gs, t, j, "da het han");
        }
        for (int from = 0; from < MAX_TEAMS; from++) {
            if (!t->challenge_until[from] || t->challenge_until[from] > now) continue;
            if (battle_is_challenged(t, from)) {
                char note[256];
                snprintf(note, sizeof(note), "210 CHALLENGE | Loi thach dau cua doi '%s' gui doi '%s' da het han.\n",
                         gs->teams[from].name, t->name);
                notify_team(gs, from, note);
                notify_team(gs, i, note);
            }
            t->challenge_until[from] = 0;
        }
    }
}

int team_all_ready(const Team *t) {
    for (int i = 0; i < t->member_count; i++)
        if (!t->ready[i]) return 0;
    return t->member_count > 0;
}

void cmd_team_ready(GameServer *gs, ClientSession *cli, const char *value) {
    User *u = require_logged_in(gs, cli);
    if (!u) return;
    if (u->team_id < 0) {
        send_to_client(cli, "404 Ban chua tham gia doi nao!\n");
        return;
    }
    Team *t = &gs->teams[u->team_id];
    int index = team_find_member(t, u->username);
    if (index < 0 || team_is_in_battle(t)) {
        send_to_client(cli, "409 Doi ban dang trong tran dau!\n");
        return;
    }
    if (strcmp(value, "1") && strcmp(value, "0")) {
        send_to_client(cli, "400 Cu phap: TEAM_READY <1|0>\n");
        return;
    }
    int ready = value[0] == '1';
    if (ready && u->ship.hp <= 0) {     /* San sang nghia la bay duoc ngay: sua tau xong moi bam, khi do ca doi duoc bao */
        send_to_client(cli, "409 Tau cua ban khong con HP! Hay sua tau truoc.\n");
        return;
    }
    if (t->ready[index] != ready) {
        if (!ready && !may_contact(gs, cli)) return;    /* Bat tat lien tuc cung lam ngap dong doi */
        t->ready[index] = ready;
        notify_lobby(gs, u, ready ? "Ready" : "Not ready");
    }
    send_to_client(cli, ready ? "200 Ban da san sang.\n" : "200 Ban da huy san sang.\n");
}
