#include "records.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
    #include <io.h>
    #define file_open(path, flags) _open((path), (flags) | _O_BINARY, _S_IREAD | _S_IWRITE)
    #define file_seek _lseeki64
    #define file_write(fd, buf, n) _write((fd), (buf), (unsigned)(n))
    #define file_sync _commit
    #define file_truncate _chsize_s
    #define file_close _close
    #define strcasecmp _stricmp
#else
    #include <strings.h>
    #include <unistd.h>
    #define file_open(path, flags) open((path), (flags), 0644)
    #define file_seek lseek
    #define file_write(fd, buf, n) write((fd), (buf), (n))
    #define file_sync fsync
    #define file_truncate ftruncate
    #define file_close close
#endif

static const char *const OUTCOMES[] = { "VICTORY", "SURRENDER", "FORFEIT", "CANCELLED" };
static const char *const METRICS[] = { "WINS", "RATE", "DAMAGE", "1V1", "2V2", "3V3" };

/* === MOT TRAN <-> MOT DONG === */

const char *record_outcome_name(MatchOutcome outcome) {
    return OUTCOMES[outcome];
}

int record_format(const MatchRecord *m, char *buf, size_t size) {
    int n = snprintf(buf, size, "%lu %lld %lld %dv%d %s %s %s %s %c %u",
                     m->id, m->ended_at, m->duration_ms, m->size, m->size, OUTCOMES[m->outcome],
                     m->winner < 0 ? "-" : m->team[m->winner], m->team[0], m->team[1],
                     m->first_side ? 'B' : 'A', m->turns);
    for (int i = 0; i < m->pilot_count && n > 0 && (size_t)n < size; ++i) {
        const MatchPilot *p = &m->pilots[i];
        n += snprintf(buf + n, size - (size_t)n, " %c:%s:%lld:%d",
                      p->side ? 'B' : 'A', p->user, p->damage, p->hp);
    }
    return n > 0 && (size_t)n < size;
}

int record_parse(const char *line, MatchRecord *m) {
    char outcome[16], winner[NAME_LEN], first;
    int size2, used = 0;
    memset(m, 0, sizeof(*m));
    if (sscanf(line, "%lu %lld %lld %dv%d %15s %31s %31s %31s %c %u%n",
               &m->id, &m->ended_at, &m->duration_ms, &m->size, &size2, outcome, winner,
               m->team[0], m->team[1], &first, &m->turns, &used) != 11 || !used) return 0;
    if (m->id == 0 || m->id > MATCH_ID_MAX) return 0;
    if (m->size < 1 || m->size > MAX_TEAM_MEMBERS || size2 != m->size || (first != 'A' && first != 'B')) return 0;
    m->first_side = first == 'B';

    int kind = -1;
    for (int i = 0; i < (int)(sizeof(OUTCOMES) / sizeof(OUTCOMES[0])); ++i)
        if (strcmp(outcome, OUTCOMES[i]) == 0) kind = i;
    if (kind < 0) return 0;
    m->outcome = (MatchOutcome)kind;
    if (m->outcome == OUTCOME_CANCELLED) m->winner = -1;
    else if (strcmp(winner, m->team[0]) == 0) m->winner = 0;
    else if (strcmp(winner, m->team[1]) == 0) m->winner = 1;
    else return 0;

    for (line += used; *line == ' '; line += used) {
        MatchPilot *p = &m->pilots[m->pilot_count];
        char side;
        used = 0;
        if (m->pilot_count == 2 * m->size ||
            sscanf(line, " %c:%31[^: ]:%lld:%d%n", &side, p->user, &p->damage, &p->hp, &used) != 4 ||
            !used || (side != 'A' && side != 'B')) return 0;
        p->side = side == 'B';
        m->pilot_count++;
    }
    return *line == '\0' && m->pilot_count == 2 * m->size;
}

/* === THONG KE === */

static PilotStats *stats_entry(RecordStore *rs, const char *user) {
    for (int i = 0; i < rs->pilot_count; ++i)
        if (strcmp(rs->pilots[i].user, user) == 0) return &rs->pilots[i];
    if (rs->pilot_count == MAX_RANKED) return NULL;
    PilotStats *s = &rs->pilots[rs->pilot_count++];
    memset(s, 0, sizeof(*s));
    snprintf(s->user, sizeof(s->user), "%s", user);
    return s;
}

int record_counts(const MatchRecord *m) {
    long long damage = 0;
    for (int i = 0; i < m->pilot_count; ++i) damage += m->pilots[i].damage;
    return m->outcome != OUTCOME_CANCELLED && damage > 0;
}

/* Noi duy nhat cong mot tran vao lich su + thong ke trong RAM */
static void apply_match(RecordStore *rs, const MatchRecord *m) {
    if (m->id > rs->last_id) rs->last_id = m->id;
    rs->recent[rs->recent_next] = *m;
    rs->recent_next = (rs->recent_next + 1) % HISTORY_RECENT;
    if (rs->recent_count < HISTORY_RECENT) rs->recent_count++;

    int counts = record_counts(m);
    for (int i = 0; i < m->pilot_count; ++i) {
        PilotStats *s = stats_entry(rs, m->pilots[i].user);
        if (!s) continue;
        s->last[s->played++ % (HISTORY_MAX_REPLY + 1)] = *m;
        if (!counts) continue;
        s->damage += m->pilots[i].damage;
        if (m->pilots[i].side == m->winner) {
            s->wins++;
            s->mode_wins[m->size - 1]++;
        } else {
            s->losses++;
        }
    }
}

const PilotStats *records_find(const RecordStore *rs, const char *user) {
    for (int i = 0; i < rs->pilot_count; ++i)
        if (strcmp(rs->pilots[i].user, user) == 0) return &rs->pilots[i];
    return NULL;
}

int stats_rate_permille(const PilotStats *s) {
    int total = s->wins + s->losses;
    return total ? (int)((1000LL * s->wins + total / 2) / total) : 0;
}

int records_metric(const char *name) {
    for (int i = 0; i < (int)(sizeof(METRICS) / sizeof(METRICS[0])); ++i)
        if (strcasecmp(name, METRICS[i]) == 0) return i;
    return -1;
}

const char *records_metric_name(RankMetric metric) {
    return METRICS[metric];
}

/* So sanh a/b chinh xac (khong lam tron): > 0 neu a co ti le thang cao hon */
static long long compare_rate(const PilotStats *a, const PilotStats *b) {
    return (long long)a->wins * (b->wins + b->losses) - (long long)b->wins * (a->wins + a->losses);
}

static int ranks_before(const PilotStats *a, const PilotStats *b, RankMetric metric) {
    long long key[4] = {0};
    int keys = 0;
    if (metric == RANK_RATE) {
        /* 1 tran thang duy nhat (100%) khong dung tren nguoi thang 9/10 tran */
        key[keys++] = (a->wins + a->losses >= RATE_MIN_MATCHES) - (b->wins + b->losses >= RATE_MIN_MATCHES);
        key[keys++] = compare_rate(a, b);
        key[keys++] = a->wins - b->wins;
        key[keys++] = (a->damage > b->damage) - (a->damage < b->damage);
    } else {
        if (metric == RANK_DAMAGE) key[keys++] = (a->damage > b->damage) - (a->damage < b->damage);
        if (metric >= RANK_1V1) key[keys++] = a->mode_wins[metric - RANK_1V1] - b->mode_wins[metric - RANK_1V1];
        key[keys++] = a->wins - b->wins;
        key[keys++] = compare_rate(a, b);
        if (metric != RANK_DAMAGE) key[keys++] = (a->damage > b->damage) - (a->damage < b->damage);
    }
    for (int i = 0; i < keys; ++i)
        if (key[i] != 0) return key[i] > 0;
    return strcmp(a->user, b->user) < 0;
}

int records_rank(const RecordStore *rs, RankMetric metric, int order[MAX_RANKED]) {
    int count = 0;
    for (int i = 0; i < rs->pilot_count; ++i) {
        if (rs->pilots[i].wins + rs->pilots[i].losses == 0) continue;
        int at = count++;
        while (at > 0 && ranks_before(&rs->pilots[i], &rs->pilots[order[at - 1]], metric)) {
            order[at] = order[at - 1];
            --at;
        }
        order[at] = i;
    }
    return count;
}

/* === LICH SU === */

const MatchRecord *records_recent(const RecordStore *rs, int back) {
    if (back < 0 || back >= rs->recent_count) return NULL;
    return &rs->recent[(rs->recent_next - 1 - back + 2 * HISTORY_RECENT) % HISTORY_RECENT];
}

const MatchRecord *records_last(const PilotStats *s, int back) {
    if (back > HISTORY_MAX_REPLY || (unsigned)back >= s->played) return NULL;
    return &s->last[(s->played - 1 - (unsigned)back) % (HISTORY_MAX_REPLY + 1)];
}

int records_is_listed(const RecordStore *rs, unsigned long id) {
    for (int i = 0; i < rs->pilot_count; ++i) {
        for (int back = 0; back < HISTORY_MAX_REPLY; ++back) {
            const MatchRecord *m = records_last(&rs->pilots[i], back);
            if (m && m->id == id) return 1;
        }
    }
    return 0;
}

/* Tran nay da nam trong lich su chua? Chi doi chieu voi HISTORY_RECENT tran gan nhat. */
static int is_known(const RecordStore *rs, unsigned long id) {
    for (int i = 0; i < rs->recent_count; ++i)
        if (rs->recent[i].id == id) return 1;
    return 0;
}

int records_load(RecordStore *rs) {
    memset(rs, 0, sizeof(*rs));
    FILE *f = fopen(HISTORY_FILE, "rb");
    if (!f) return errno == ENOENT ? 0 : -1;

    char line[RECORD_LINE_LEN];
    long long offset = 0;
    int matches = 0, skipped = 0, torn = 0;
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        offset += (long long)len;
        if (len == 0 || line[len - 1] != '\n') {
            torn = 1;           /* Dong qua dai, hoac dong cuoi ghi do dang */
            continue;
        }
        rs->good_size = offset;
        if (torn) {
            torn = 0;
            skipped++;
            continue;
        }
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        if (len == 0 || line[0] == '#') continue;
        MatchRecord m;
        /* Mot dong bi chep lai trong file chi duoc tinh mot lan; id lon hon moi id da gap thi chac chan la moi */
        if (record_parse(line, &m) && (m.id > rs->last_id || !is_known(rs, m.id))) {
            apply_match(rs, &m);
            matches++;
        } else skipped++;
    }
    int failed = ferror(f);
    fclose(f);
    if (failed) return -1;
    if (skipped) fprintf(stderr, "[RECORDS] Bo qua %d dong khong hop le trong %s\n", skipped, HISTORY_FILE);
    if (torn) {
        int fd = file_open(HISTORY_FILE, O_RDWR);
        if (fd >= 0) {
            if (file_truncate(fd, rs->good_size) == 0)
                fprintf(stderr, "[RECORDS] Da cat dong cuoi ghi do dang trong %s\n", HISTORY_FILE);
            file_close(fd);
        }
    }
    return matches;
}

static int append_line(RecordStore *rs, const MatchRecord *m) {
    char line[RECORD_LINE_LEN];
    if (!record_format(m, line, sizeof(line) - 1)) return 0;
    strcat(line, "\n");
    size_t len = strlen(line), done = 0;

    int fd = file_open(HISTORY_FILE, O_RDWR | O_CREAT);
    if (fd < 0) return 0;
    /* Ghi tai cuoi phan hop le: neu lan truoc ghi do dang thi phan hong bi ghi de */
    int ok = file_seek(fd, rs->good_size, SEEK_SET) == rs->good_size;
    while (ok && done < len) {
        int n = (int)file_write(fd, line + done, len - done);
        if (n > 0) done += (size_t)n;
        else if (n == 0 || errno != EINTR) ok = 0;
    }
    ok = ok && file_truncate(fd, rs->good_size + (long long)len) == 0 && file_sync(fd) == 0;
    if (!ok && file_truncate(fd, rs->good_size) != 0) { /* Lan ghi sau se ghi de tai good_size */ }
    if (file_close(fd) != 0) ok = 0;
    if (ok) rs->good_size += (long long)len;
    return ok;
}

int records_flush(RecordStore *rs) {
    int saved = 0;
    while (saved < rs->unsaved_count && append_line(rs, &rs->unsaved[saved])) saved++;
    if (saved > 0) {
        rs->unsaved_count -= saved;
        memmove(rs->unsaved, rs->unsaved + saved, (size_t)rs->unsaved_count * sizeof(rs->unsaved[0]));
    }
    return rs->unsaved_count == 0;
}

int records_add(RecordStore *rs, const MatchRecord *m) {
    apply_match(rs, m);
    if (rs->unsaved_count < MAX_MATCHES) rs->unsaved[rs->unsaved_count++] = *m;
    else fprintf(stderr, "[RECORDS] Mat tran #%lu: qua nhieu tran chua ghi duoc\n", m->id);
    if (records_flush(rs)) return 1;
    fprintf(stderr, "[RECORDS] Chua ghi duoc tran #%lu xuong %s, se thu lai\n", m->id, HISTORY_FILE);
    return 0;
}

int records_write_pending(const RecordStore *rs, FILE *accounts) {
    int count = rs->unsaved_count + (rs->staged != NULL);
    for (int i = 0; i < count; ++i) {
        char row[RECORD_LINE_LEN];
        if (record_format(i < rs->unsaved_count ? &rs->unsaved[i] : rs->staged, row, sizeof(row)))
            fprintf(accounts, PENDING_MATCH "%s\n", row);
    }
    return count;
}

void records_recover(RecordStore *rs, const char *row) {
    MatchRecord m;
    if (!record_parse(row, &m) || is_known(rs, m.id)) return;
    /* Id qua cu: chac chan da ghi, chi la khong con trong `recent` nen khong doi chieu duoc nua */
    if (m.id + HISTORY_RECENT / 2 <= rs->last_id) return;
    fprintf(stderr, "[RECORDS] Ghi bo sung tran #%lu: server da dung ngay sau khi tran ket thuc\n", m.id);
    records_add(rs, &m);
}

/* === PHAN HOI DANG VAN BAN === */

static int append_text(char *buf, size_t size, size_t *pos, const char *text) {
    size_t len = strlen(text);
    if (*pos + len + 1 >= size) return 0;
    memcpy(buf + *pos, text, len + 1);
    *pos += len;
    return 1;
}

int records_format_stats(const RecordStore *rs, const char *user, char *buf, size_t size) {
    static const PilotStats none;
    const PilotStats *s = records_find(rs, user);
    int order[MAX_RANKED], rank = 0, total = records_rank(rs, RANK_WINS, order);
    for (int i = 0; s && i < total; ++i)
        if (&rs->pilots[order[i]] == s) rank = i + 1;
    if (!s) s = &none;
    int rate = stats_rate_permille(s);
    return snprintf(buf, size,
                    "200 STATS | User: %s | Matches: %d | Wins: %d | Losses: %d | WinRate: %d.%d%% | "
                    "1v1: %d | 2v2: %d | 3v3: %d | Damage: %lld | Rank: %d/%d\n",
                    user, s->wins + s->losses, s->wins, s->losses, rate / 10, rate % 10,
                    s->mode_wins[0], s->mode_wins[1], s->mode_wins[2], s->damage, rank, total);
}

int records_format_leaderboard(const RecordStore *rs, RankMetric metric, int limit, char *buf, size_t size) {
    int order[MAX_RANKED], total = records_rank(rs, metric, order);
    if (limit > total) limit = total;
    char row[160];
    size_t pos = 0;
    buf[0] = '\0';
    snprintf(row, sizeof(row), "200 LEADERBOARD %s %d", records_metric_name(metric), limit);
    append_text(buf, size - 1, &pos, row);
    for (int i = 0; i < limit; ++i) {
        const PilotStats *s = &rs->pilots[order[i]];
        snprintf(row, sizeof(row), " | %d %s %d %d %d %lld %d %d %d", i + 1, s->user, s->wins, s->losses,
                 stats_rate_permille(s), s->damage, s->mode_wins[0], s->mode_wins[1], s->mode_wins[2]);
        if (!append_text(buf, size - 1, &pos, row)) break;
    }
    return append_text(buf, size, &pos, "\n");
}

int records_format_history(const RecordStore *rs, const char *user, int limit, char *buf, size_t size) {
    const PilotStats *pilot = user ? records_find(rs, user) : NULL;
    const MatchRecord *found[HISTORY_MAX_REPLY];
    int count = 0;
    if (limit > HISTORY_MAX_REPLY) limit = HISTORY_MAX_REPLY;
    while (count < limit) {
        const MatchRecord *m = pilot ? records_last(pilot, count) : user ? NULL : records_recent(rs, count);
        if (!m) break;
        found[count++] = m;
    }
    char row[RECORD_LINE_LEN];
    size_t pos = 0;
    buf[0] = '\0';
    snprintf(row, sizeof(row), "200 HISTORY %d", count);
    append_text(buf, size - 1, &pos, row);
    for (int i = 0; i < count; ++i) {
        append_text(buf, size - 1, &pos, " | ");
        if (record_format(found[i], row, sizeof(row))) append_text(buf, size - 1, &pos, row);
    }
    return append_text(buf, size, &pos, "\n");
}
