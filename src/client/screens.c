#include "screens.h"
#include "console.h"
#include "protocol.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

typedef struct {
    char side;
    char user[NAME_LEN];
    long long damage;
    int hp;
} PilotRow;

typedef struct {
    unsigned long id;
    long long ended_at;
    long long duration_ms;
    char mode[8];
    char outcome[16];
    char winner[NAME_LEN];
    char team[2][NAME_LEN];
    unsigned turns;
    int pilot_count;
    PilotRow pilots[2 * MAX_TEAM_MEMBERS];
} MatchRow;

void make_printable(char *text) {
    for (unsigned char *c = (unsigned char *)text; *c; ++c) {
        if (iscntrl(*c)) *c = '?';
        /* Ten doi co the la UTF-8, ma nhieu terminal coi U+0080 - U+009F (C2 80 - C2 9F) cung la lenh dieu khien */
        else if (c[0] == 0xC2 && c[1] >= 0x80 && c[1] < 0xA0) c[0] = c[1] = '?';
    }
}

/* === TACH DU LIEU === */

/* Chep phan ke tiep cua "dau | phan 1 | phan 2 ..." vao `row`; tra ve vi tri cua no de goi tiep, NULL khi het */
static const char *next_row(const char *at, char *row, size_t size) {
    at = strstr(at, " | ");
    if (!at) return NULL;
    at += 3;
    const char *end = strstr(at, " | ");
    snprintf(row, size, "%.*s", end ? (int)(end - at) : (int)strlen(at), at);
    return at;
}

static int wider(int width, const char *text) {
    int length = (int)strlen(text);
    return length > width ? length : width;
}

/*
 * Be rong cot ten: vua du cho ten dai nhat trong bang, nen bang thang cot ma van gon khi ten ngan. `format` lay ra toi
 * da hai ten tu moi hang.
 */
static int name_width(const char *reply, const char *format) {
    char row[RECORD_LINE_LEN];
    int width = 8;
    for (const char *at = reply; (at = next_row(at, row, sizeof(row))) != NULL;) {
        char name[2][NAME_LEN] = { "", "" };
        sscanf(row, format, name[0], name[1]);
        width = wider(wider(width, name[0]), name[1]);
    }
    return width;
}

static int parse_match(const char *row, MatchRow *m) {
    int used = 0;
    memset(m, 0, sizeof(*m));
    if (sscanf(row, "%lu %lld %lld %7s %15s %31s %31s %31s %*c %u%n", &m->id, &m->ended_at, &m->duration_ms, m->mode,
               m->outcome, m->winner, m->team[0], m->team[1], &m->turns, &used) != 9 || !used) return 0;
    while (m->pilot_count < 2 * MAX_TEAM_MEMBERS) {
        PilotRow *p = &m->pilots[m->pilot_count];
        row += used;
        used = 0;
        if (sscanf(row, " %c:%31[^: ]:%lld:%d%n", &p->side, p->user, &p->damage, &p->hp, &used) != 4 || !used) break;
        m->pilot_count++;
    }
    return m->pilot_count > 0;
}

/* === DINH DANG === */

static const char *duration(long long ms, char buf[32]) {
    snprintf(buf, 32, "%lld:%02d.%d", ms / 60000, (int)(ms / 1000 % 60), (int)(ms / 100 % 10));
    return buf;
}

static const char *local_time(long long epoch, char buf[32]) {
    time_t t = (time_t)epoch;
    const struct tm *tm = localtime(&t);
    if (!tm || !strftime(buf, 32, "%d/%m/%Y %H:%M", tm)) snprintf(buf, 32, "?");
    return buf;
}

/* "Red thang Blue (dau hang)" */
static void print_outcome(const MatchRow *m) {
    if (strcmp(m->winner, "-") == 0) {
        printf("%s - %s: bi huy, khong ai thang\n", m->team[0], m->team[1]);
        return;
    }
    printf("%s%s thang%s %s (%s)\n", C_GREEN, m->winner, C_RESET, m->team[strcmp(m->winner, m->team[0]) == 0],
           strcmp(m->outcome, "VICTORY") == 0 ? "ha het tau" : strcmp(m->outcome, "SURRENDER") == 0 ? "dau hang"
                                                                                                    : "bo cuoc");
}

/* === CAC BANG === */

static int show_stats(const char *reply) {
    char user[NAME_LEN], rate[16];
    int matches, wins, losses, mode[MAX_TEAM_MEMBERS], rank, total;
    long long damage;
    if (sscanf(reply, "200 STATS | User: %31s | Matches: %d | Wins: %d | Losses: %d | WinRate: %15s | 1v1: %d | 2v2: %d | "
                      "3v3: %d | Damage: %lld | Rank: %d/%d", user, &matches, &wins, &losses, rate, &mode[0], &mode[1],
               &mode[2], &damage, &rank, &total) != 11) return 0;
    printf("%s-> THONG KE CUA %s%s\n", C_GREEN, user, C_RESET);
    printf("  %4s %6s %5s %6s %10s %10s %10s %11s  %s\n", "Tran", "Thang", "Thua", "Ti le", "Thang 1v1", "Thang 2v2",
           "Thang 3v3", "Sat thuong", "Hang");
    printf("  %4d %6d %5d %6s %10d %10d %10d %11lld  ", matches, wins, losses, rate, mode[0], mode[1], mode[2], damage);
    if (rank) printf("%d/%d\n", rank, total);
    else printf("-\n");
    return 1;
}

static int show_leaderboard(const char *reply) {
    char metric[16], row[RECORD_LINE_LEN];
    int count;
    if (sscanf(reply, "200 LEADERBOARD %15s %d", metric, &count) != 2) return 0;
    const int width = name_width(reply, "%*s %31s");
    printf("%s-> BANG XEP HANG THEO %s%s\n", C_GREEN, metric, C_RESET);
    if (count == 0) printf("  Chua co tran dau nao duoc tinh.\n");
    else printf("  %4s  %-*s %6s %5s %7s %11s %4s %4s %4s\n", "Hang", width, "Phi cong", "Thang", "Thua", "Ti le",
                "Sat thuong", "1v1", "2v2", "3v3");
    for (const char *at = reply; (at = next_row(at, row, sizeof(row))) != NULL;) {
        char user[NAME_LEN];
        int rank, wins, losses, rate, mode[MAX_TEAM_MEMBERS];
        long long damage;
        if (sscanf(row, "%d %31s %d %d %d %lld %d %d %d", &rank, user, &wins, &losses, &rate, &damage, &mode[0],
                   &mode[1], &mode[2]) != 9) {
            printf("  %s\n", row);
            continue;
        }
        printf("  %4d  %-*s %6d %5d %4d.%d%% %11lld %4d %4d %4d\n", rank, width, user, wins, losses, rate / 10, rate % 10,
               damage, mode[0], mode[1], mode[2]);
    }
    return 1;
}

static int show_history(const char *reply) {
    int count;
    char row[RECORD_LINE_LEN];
    if (sscanf(reply, "200 HISTORY %d", &count) != 1) return 0;
    printf("%s-> LICH SU: %d TRAN GAN NHAT%s\n", C_GREEN, count, C_RESET);
    if (count == 0) printf("  Chua co tran dau nao.\n");
    else printf("  %5s  %-16s  %7s  %3s  %4s  %s\n", "Tran", "Ket thuc", "Dai", "The", "Luot", "Ket qua");
    for (const char *at = reply; (at = next_row(at, row, sizeof(row))) != NULL;) {
        MatchRow m;
        char length[32], ended[32];
        if (!parse_match(row, &m)) {
            printf("  %s\n", row);
            continue;
        }
        printf("  %5lu  %-16s  %7s  %3s  %4u  ", m.id, local_time(m.ended_at, ended), duration(m.duration_ms, length),
               m.mode, m.turns);
        print_outcome(&m);
        for (int side = 0; side < 2; ++side) {
            const char *mark = ": ";
            printf("         %s", m.team[side]);
            for (int i = 0; i < m.pilot_count; ++i) {
                const PilotRow *p = &m.pilots[i];
                if ((p->side == 'B') != side) continue;
                printf("%s%s gay %lld, con HP %d", mark, p->user, p->damage, p->hp);
                mark = "; ";
            }
            printf("\n");
        }
    }
    return 1;
}

static int show_battle_log(const char *reply) {
    static const char *const WORDS[][2] = {
        { "DEFEND", "phong thu" }, { "PASS", "bo qua" }, { "TIMEOUT", "het gio" }, { "SKIP", "mat luot" },
        { "OFFLINE", "mat mang" }, { "ONLINE", "noi lai" },
    };
    char row[RECORD_LINE_LEN];
    unsigned long match;
    int total, shown = 0;
    if (sscanf(reply, "200 BATTLE_LOG %lu %d", &match, &total) != 2) return 0;
    const int width = name_width(reply, "%*s %*s %*s %31s %31s");
    printf("%s-> NHAT KY TRAN #%lu%s\n", C_GREEN, match, C_RESET);
    printf("  %4s %7s  %-*s  %-9s  %-*s %4s %5s %4s %4s  %s\n", "Luot", "Luc", width, "Phi cong", "Hanh dong", width,
           "Muc tieu", "Dam", "Khien", "Giap", "HP", "Con HP/giap");
    for (const char *at = reply; (at = next_row(at, row, sizeof(row))) != NULL; ++shown) {
        char clock[32], kind[16], actor[NAME_LEN], target[NAME_LEN], weapon[16];
        long long ms;
        int turn, used = 0, damage, shield, armor_lost, hp_lost, hp, armor;
        if (sscanf(row, "%d %lld %15s %31s%n", &turn, &ms, kind, actor, &used) != 4 || !used) {
            printf("  %s\n", row);
            continue;
        }
        const char *action = kind;
        for (size_t i = 0; i < sizeof(WORDS) / sizeof(WORDS[0]); ++i)
            if (strcmp(kind, WORDS[i][0]) == 0) action = WORDS[i][1];
        int hit = sscanf(row + used, " %31s %15s %d %d %d %d %d %d", target, weapon, &damage, &shield, &armor_lost,
                         &hp_lost, &hp, &armor) == 8;
        printf("  %4d %7s  %-*s  %-9s", turn, duration(ms, clock), width, actor, hit ? weapon : action);
        if (hit) printf("  %-*s %4d %5d %4d %4d  %d/%d%s", width, target, damage, shield, armor_lost, hp_lost, hp, armor,
                        hp == 0 ? " BI HA" : "");
        printf("\n");
    }
    if (shown < total) printf("  (%d su kien gan nhat trong tong so %d)\n", shown, total);
    return 1;
}

void show_reply(const char *reply) {
    if (!show_stats(reply) && !show_leaderboard(reply) && !show_history(reply) && !show_battle_log(reply))
        print_reply(reply);
}

/* === THONG BAO === */

static void show_result(const MatchRow *m) {
    char length[32], ended[32];
    int team = wider(wider(3, m->team[0]), m->team[1]), user = 8;
    for (int i = 0; i < m->pilot_count; ++i) user = wider(user, m->pilots[i].user);
    printf("%s[KET QUA]%s Tran #%lu (%s): ", C_YELLOW, C_RESET, m->id, m->mode);
    print_outcome(m);
    printf("  %u luot trong %s, ket thuc %s\n", m->turns, duration(m->duration_ms, length),
           local_time(m->ended_at, ended));
    printf("  %-*s  %-*s  %10s  %10s\n", team, "Doi", user, "Phi cong", "Sat thuong", "HP con lai");
    for (int i = 0; i < m->pilot_count; ++i) {
        const PilotRow *p = &m->pilots[i];
        printf("  %-*s  %-*s  %10lld  %10d\n", team, m->team[p->side == 'B'], user, p->user, p->damage, p->hp);
    }
}

static void show_turn(unsigned turn, const char *team, const char *pilot, int ms, const char *user) {
    if (strcmp(pilot, user) == 0)
        printf("%s%s[LUOT %u] DEN LUOT BAN (%d giay): 21 ban, 30 ban nhanh, 27 phong thu, 24 bo qua%s\n",
               C_BOLD, C_YELLOW, turn, ms / 1000, C_RESET);
    else printf("%s[LUOT %u]%s %s (doi %s) co %d giay de hanh dong\n", C_YELLOW, turn, C_RESET, pilot, team, ms / 1000);
}

/* Cac thong bao chi gom so va ten. Tra ve 0 neu `text` khong phai loai nay. */
static int show_event(const char *text, const char *user) {
    static const char *const WORDS[][2] = {
        { "BATTLE_PASS", "bo qua luot" }, { "BATTLE_TIMEOUT", "het gio, mat luot" },
        { "BATTLE_SKIP", "mat luot vi dang mat mang" }, { "offline", "vua mat ket noi" }, { "online", "vua tro lai" },
        { "Ready", "da san sang" }, { "Not ready", "chua san sang" },
    };
    char kind[16], name[NAME_LEN], team[NAME_LEN], state[16];
    unsigned turn;
    int value;
    MatchRow result;
    if (strncmp(text, "BATTLE_RESULT ", 14) == 0 && parse_match(text + 14, &result)) {
        show_result(&result);
        return 1;
    }
    if (sscanf(text, "BATTLE_TURN %u %31s %31s %d", &turn, team, name, &value) == 4) {
        show_turn(turn, team, name, value, user);
        return 1;
    }
    if (sscanf(text, "BATTLE_DEFEND %u %31s %d", &turn, name, &value) == 3) {
        printf("%s[LUOT %u]%s %s bat khien %d diem\n", C_YELLOW, turn, C_RESET, name, value);
        return 1;
    }
    int lobby = sscanf(text, "LOBBY | %31s %15[^\n]", name, state) == 2;
    if (!lobby && sscanf(text, "%15s %u %31s", kind, &turn, name) != 3) return 0;
    for (size_t i = 0; i < sizeof(WORDS) / sizeof(WORDS[0]); ++i) {
        if (strcmp(lobby ? state : kind, WORDS[i][0]) != 0) continue;
        if (lobby) printf("%s[PHONG CHO]%s %s %s\n", C_CYAN, C_RESET, name, WORDS[i][1]);
        else printf("%s[LUOT %u]%s %s %s\n", C_YELLOW, turn, C_RESET, name, WORDS[i][1]);
        return 1;
    }
    return 0;
}

void show_notice(const char *text, const char *user) {
    /* Server viet ten lenh cua giao thuc, con nguoi choi can so trong menu */
    static const char *const HINTS[][2] = {
        { "TEAM_ACCEPT_INVITE ", "9 de nhan loi moi" }, { "TEAM_APPROVE ", "11 de duyet" },
        { "CHALLENGE_ACCEPT ", "18 de nhan, 19 de tu choi" }, { "BATTLE_STATUS ", "20 de xem tran dau" },
    };
    if (show_event(text, user)) return;
    int battle = strncmp(text, "BATTLE", 6) == 0, end = strncmp(text, "BATTLE_END ", 11) == 0;
    size_t kind = strspn(text, "ABCDEFGHIJKLMNOPQRSTUVWXYZ_");      /* "LOAI | noi dung": loai danh cho chuong trinh */
    if (kind && strncmp(text + kind, " | ", 3) == 0) text += kind + 3;

    if (end) printf("%s%s*************************************************%s\n", C_BOLD, C_YELLOW, C_RESET);
    print_segments(end ? "[KET THUC TRAN] " : battle ? "[CHIEN DAU] " : "[THONG BAO] ", battle ? C_YELLOW : C_CYAN, text);
    if (end) printf("%s%s*************************************************%s\n", C_BOLD, C_YELLOW, C_RESET);
    for (size_t i = 0; i < sizeof(HINTS) / sizeof(HINTS[0]); ++i)
        if (strstr(text, HINTS[i][0])) printf("      (menu: %s)\n", HINTS[i][1]);
}
