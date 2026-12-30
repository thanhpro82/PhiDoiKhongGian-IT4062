#include "services.h"
#include "link.h"
#include "parse.h"
#include "protocol.h"
#include "stp.h"

#include <ctype.h>
#include <limits.h>
#include <stdlib.h>

#ifndef _WIN32
    #include <dirent.h>
    #include <sys/statvfs.h>
#endif

/*
 * ARCHIVE (UDP): tai ve bao cao tran dau, chia se tep giua cac phi cong bang giao thuc STP (common/stp.h).
 *
 * UDP khong co ket noi, nen mot luong voi mot socket phuc vu moi khach: goi den duoc dua ve dung phien cua no theo
 * {dia chi, cong, so hieu phien}, va khong viec nao trong vong lap duoc phep cho. Dia chi cua goi dau tien co the la
 * gia mao, nen server chi dap lai mot cookie va khong ghi nho gi cho toi khi dia chi do gui lai dung cookie ay.
 */
#define SHARED_DIR      "data/shared"
#define UPLOAD_PREFIX   "upload-"       /* Tep dang nhan do dang nam trong SHARED_DIR, ngoai thu muc cua moi phi cong */
#define MIN_DISK_FREE   (200LL * 1024 * 1024)

enum {
    MAX_SESSIONS = 64,
    MAX_PER_ADDRESS = 32,       /* Mot may khong the chiem het cho cua nhung nguoi khac */
    MAX_RESULTS = 512,
    RESULT_KEPT_MS = 60000,
    COOKIE_STEP_MS = 30000,     /* Cookie song 30-60 giay: goi mo dau cu het han truoc khi ket qua cua phien bi quen */
    TICKET_LIMIT_MS = 3000,     /* Cho server game xac nhan ve */
    MAX_FILES = 20,             /* Cua moi phi cong; tong dung luong toi da bang STP_MAX_FILE */
    MAX_LISTED = REPORTS_KEPT + MAX_RANKED * HISTORY_MAX_REPLY + MAX_USERS * MAX_FILES,
    LIST_FRESH_MS = 1000,       /* Nhieu nguoi cung xem danh sach: doc thu muc nhieu nhat moi giay mot lan */
    RECEIVE_BATCH = 256,
    SEND_BATCH = 32,            /* POLLOUT bao con nua bo dem gui: 32 goi luon vua, khong goi nao mat ngay tai server */
    SESSION_BATCH = 8,
    FOLDER_LEN = 128,           /* data/shared/u_ va 31 ky tu, moi ky tu dai nhat 3 byte sau khi ma hoa */
    PATH_LEN = 512
};

/* === THU MUC === */

typedef struct {
    char name[260];
    int is_folder;
    long long size, time;
} Entry;

typedef void (*Visitor)(const char *folder, const Entry *e, void *arg);

/*
 * look_up(): thong tin cua chinh `path`; scan(): goi `visit` cho tung muc cua thu muc. Ca hai chi thay tep thuong va
 * thu muc that. Lien ket (symlink, junction) coi nhu khong ton tai, nen khong ai dan duoc dich vu ra khoi data/.
 */
#ifdef _WIN32

static int describe(const WIN32_FIND_DATAA *found, Entry *e) {
    const DWORD POINTS_ELSEWHERE = 0x20000000;      /* Tep do OneDrive dong bo cung la reparse point nhung khong co bit nay */
    if ((found->dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && (found->dwReserved0 & POINTS_ELSEWHERE)) return 0;
    snprintf(e->name, sizeof(e->name), "%s", found->cFileName);
    e->is_folder = (found->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    e->size = (long long)found->nFileSizeHigh << 32 | found->nFileSizeLow;
    long long ticks = (long long)found->ftLastWriteTime.dwHighDateTime << 32 | found->ftLastWriteTime.dwLowDateTime;
    e->time = ticks / 10000000 - 11644473600LL;     /* Tu nam 1601, don vi 100 ns -> epoch */
    return 1;
}

static int look_up(const char *path, Entry *e) {
    WIN32_FIND_DATAA found;
    HANDLE search = FindFirstFileA(path, &found);
    if (search == INVALID_HANDLE_VALUE) return 0;
    FindClose(search);
    return describe(&found, e);
}

static void scan(const char *folder, Visitor visit, void *arg) {
    char pattern[PATH_LEN];
    WIN32_FIND_DATAA found;
    snprintf(pattern, sizeof(pattern), "%s/*", folder);
    HANDLE search = FindFirstFileA(pattern, &found);
    if (search == INVALID_HANDLE_VALUE) return;
    do {
        Entry e;
        if (describe(&found, &e)) visit(folder, &e, arg);
    } while (FindNextFileA(search, &found));
    FindClose(search);
}

static long long disk_free(void) {
    ULARGE_INTEGER available;
    return GetDiskFreeSpaceExA(SHARED_DIR, &available, NULL, NULL) ? (long long)available.QuadPart : 0;
}

/* MoveFileEx tu choi thay mot tep dang co nguoi tai ve, con ReplaceFile thi khong (nhung doi tep cu phai co san) */
static int publish(const char *temp, const char *path) {
    return ReplaceFileA(path, temp, NULL, 0, NULL, NULL) || replace_file(temp, path);
}

#else

static int look_up(const char *path, Entry *e) {
    struct stat info;
    if (lstat(path, &info) != 0 || (!S_ISREG(info.st_mode) && !S_ISDIR(info.st_mode))) return 0;
    snprintf(e->name, sizeof(e->name), "%s", strrchr(path, '/') + 1);
    e->is_folder = S_ISDIR(info.st_mode);
    e->size = info.st_size;
    e->time = info.st_mtime;
    return 1;
}

static void scan(const char *folder, Visitor visit, void *arg) {
    const struct dirent *item;
    DIR *dir = opendir(folder);
    if (!dir) return;
    while ((item = readdir(dir))) {
        char path[PATH_LEN];
        Entry e;
        snprintf(path, sizeof(path), "%s/%s", folder, item->d_name);
        if (look_up(path, &e)) visit(folder, &e, arg);
    }
    closedir(dir);
}

static long long disk_free(void) {
    struct statvfs info;
    return statvfs(SHARED_DIR, &info) == 0 ? (long long)info.f_bavail * (long long)info.f_frsize : 0;
}

static int publish(const char *temp, const char *path) {
    return replace_file(temp, path);
}

#endif

static void remove_leftover(const char *folder, const Entry *e, void *arg) {
    char path[PATH_LEN];
    (void)arg;
    if (e->is_folder || strncmp(e->name, UPLOAD_PREFIX, strlen(UPLOAD_PREFIX)) != 0) return;
    snprintf(path, sizeof(path), "%s/%s", folder, e->name);
    remove(path);
}

/* === TEN TREN MANG -> DUONG DAN === (moi duong dan chi duoc ghep tu nhung phan da kiem tra tung ky tu) */

static int valid_report(const char *name) {
    size_t digits = strspn(name, "0123456789");
    return digits >= 1 && digits <= 9 && strcmp(name + digits, ".log") == 0;
}

/* Tep luon duoc luu bang chu thuong: "Plan.txt" va "plan.txt" la mot tep ca tren Linux lan Windows */
static int clean_name(const char *name, char out[STP_NAME_MAX + 1]) {
    if (!stp_valid_name(name)) return 0;
    do *out++ = (char)tolower((unsigned char)*name); while (*name++);
    return 1;
}

/* Cung quy tac voi luc dang ky: ten chi gom dau cham ("..") khong ton tai */
static int valid_user(const char *user) {
    static const char ALLOWED[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-";
    size_t length = strlen(user);
    return length < NAME_LEN && strspn(user, ALLOWED) == length && strspn(user, ".") < length;
}

/*
 * "Ann" -> data/shared/u_%41nn. Windows khong phan biet hoa thuong, nen neu dung thang ten thi "Ann" va "ann" se chung
 * mot thu muc; tien to u_ tranh cac ten danh rieng cho thiet bi ("con", "nul").
 */
static void folder_of(const char *user, char folder[FOLDER_LEN]) {
    static const char PLAIN[] = "abcdefghijklmnopqrstuvwxyz0123456789_-";
    int used = snprintf(folder, FOLDER_LEN, "%s/u_", SHARED_DIR);
    for (; *user; ++user)
        used += snprintf(folder + used, (size_t)(FOLDER_LEN - used), strchr(PLAIN, *user) ? "%c" : "%%%02x", *user);
}

/* Chieu nguoc lai. Tra ve 0 neu thu muc nay khong phai do folder_of() dat ten. */
static int user_of(const char *folder_name, char user[NAME_LEN]) {
    char expected[FOLDER_LEN];
    int used = 0;
    if (strncmp(folder_name, "u_", 2) != 0) return 0;
    for (const char *p = folder_name + 2; *p; ++p) {
        unsigned code = (unsigned char)*p;
        if (used == NAME_LEN - 1) return 0;
        if (*p == '%') {
            if (!isxdigit((unsigned char)p[1]) || !isxdigit((unsigned char)p[2])) return 0;
            sscanf(p + 1, "%2x", &code);
            p += 2;
        }
        user[used++] = (char)code;
    }
    user[used] = '\0';
    folder_of(user, expected);
    return valid_user(user) && strcmp(expected + strlen(SHARED_DIR "/"), folder_name) == 0;
}

/* Tra ve NULL va dien `path` neu tim thay, neu khong thi tra ve cau tra loi cho client */
static const char *find_file(const char *name, char path[PATH_LEN]) {
    static const char BAD_NAME[] = "400 Ten tep phai co dang battles/<so tran>.log hoac shared/<phi cong>/<ten tep>.";
    Entry e;
    if (strncmp(name, "battles/", 8) == 0) {
        if (!valid_report(name + 8)) return BAD_NAME;
        snprintf(path, PATH_LEN, "%s/%s", REPORT_DIR, name + 8);
    } else {
        char user[NAME_LEN] = "", file[STP_NAME_MAX + 1], folder[FOLDER_LEN];
        int start = 0;
        if (sscanf(name, "shared/%31[^/]/%n", user, &start) != 1 || !start || !valid_user(user) ||
            !clean_name(name + start, file)) return BAD_NAME;
        folder_of(user, folder);
        if (!look_up(folder, &e)) return "404 Phi cong nay chua chia se tep nao.";
        snprintf(path, PATH_LEN, "%s/%s", folder, file);
    }
    return look_up(path, &e) && !e.is_folder ? NULL : "404 Khong co tep nay.";
}

/* === DANH SACH TEP === (moi dong "<ten> <so byte> <thoi diem sua>") */

typedef struct {
    int users;                  /* Moi phien dang gui no va g_listing */
    uint32_t size;
    char text[];
} Listing;

static Listing *g_listing;
static long long g_listing_until;

static struct Listed {
    char path[104];
    uint32_t size;
    long long time;
} g_listed[MAX_LISTED];
static int g_listed_count;

static void release_listing(Listing *listing) {
    if (listing && --listing->users == 0) free(listing);
}

static void list_file(const char *folder, const Entry *e, void *prefix) {
    char name[STP_NAME_MAX + 1];
    (void)folder;
    int known = strcmp(prefix, "battles/") == 0 ? valid_report(e->name)
                                                : clean_name(e->name, name) && strcmp(name, e->name) == 0;
    if (!known || e->is_folder || e->size > STP_MAX_FILE || g_listed_count == MAX_LISTED) return;
    struct Listed *item = &g_listed[g_listed_count++];
    snprintf(item->path, sizeof(item->path), "%s%.*s", (const char *)prefix, STP_NAME_MAX, e->name);
    item->size = (uint32_t)e->size;
    item->time = e->time;
}

static void list_pilot(const char *parent, const Entry *e, void *arg) {
    char user[NAME_LEN], prefix[NAME_LEN + 8], folder[FOLDER_LEN];
    (void)parent;
    (void)arg;
    if (!e->is_folder || !user_of(e->name, user)) return;
    snprintf(prefix, sizeof(prefix), "shared/%s/", user);
    folder_of(user, folder);
    scan(folder, list_file, prefix);
}

/* Bao cao moi nhat truoc, sau do la tep dung chung theo ten */
static int compare_listed(const void *a, const void *b) {
    const char *x = ((const struct Listed *)a)->path, *y = ((const struct Listed *)b)->path;
    if (x[0] != 'b' || y[0] != 'b') return strcmp(x, y);
    size_t m = strlen(x), n = strlen(y);
    return m != n ? (m < n ? 1 : -1) : strcmp(y, x);
}

static Listing *current_listing(long long now) {
    if (g_listing && now < g_listing_until) return g_listing;
    g_listed_count = 0;
    scan(REPORT_DIR, list_file, "battles/");
    scan(SHARED_DIR, list_pilot, NULL);
    qsort(g_listed, (size_t)g_listed_count, sizeof(g_listed[0]), compare_listed);

    const size_t line_max = sizeof(g_listed[0].path) + 32;
    Listing *fresh = malloc(sizeof(*fresh) + (size_t)g_listed_count * line_max + 1);
    if (!fresh) return NULL;
    fresh->users = 1;
    fresh->size = 0;
    for (int i = 0; i < g_listed_count; ++i)
        fresh->size += (uint32_t)snprintf(fresh->text + fresh->size, line_max, "%s %u %lld\n", g_listed[i].path,
                                          g_listed[i].size, g_listed[i].time);
    release_listing(g_listing);
    g_listing = fresh;
    g_listing_until = now + LIST_FRESH_MS;
    return fresh;
}

/* === PHIEN === */

typedef struct {
    enum { FREE, CHECKING, RECEIVING, SENDING } state;      /* CHECKING: cho server game tra loi ve tai len */
    struct sockaddr_in peer;
    uint32_t id;
    long long deadline;         /* Khong co tien trien nao cho toi luc nay thi phien bi xoa */
    StpStore content;
    union {
        StpSender out;
        StpReceiver in;
    };
    Listing *listing;           /* Noi dung cua LIST */
    char user[NAME_LEN];        /* Tu day tro xuong: chi dung cho PUT */
    char name[STP_NAME_MAX + 1];
    char ticket[49];
    char temp[64];
    uint32_t size;
} Session;

/* Phien da xong: goi den muon khong duoc mo phien moi, va client nao chua nhan duoc cau tra loi se duoc nhac lai */
typedef struct {
    struct sockaddr_in peer;
    uint32_t id;
    long long until;
    char text[192];             /* Rong neu la phien tai ve: client da co du tep, khong con gi de noi */
} Result;

static socket_t g_sock;
static Session g_sessions[MAX_SESSIONS];
static Result g_results[MAX_RESULTS];

/* Cau hoi TICKET_CHECK dang gui toi server game (moi luc mot cau) */
static struct {
    Link link;
    Session *session;
    int asked;
} g_check;

static int same_peer(const struct sockaddr_in *a, const struct sockaddr_in *b) {
    return a->sin_addr.s_addr == b->sin_addr.s_addr && a->sin_port == b->sin_port;
}

/* Goi khong gui duoc cung nhu goi bi mat tren duong: ben nao can thi se gui lai */
static void send_packet(const struct sockaddr_in *peer, const uint8_t *packet, size_t size) {
    sendto(g_sock, (const char *)packet, (int)size, 0, (const struct sockaddr *)peer, sizeof(*peer));
}

static void reply(const struct sockaddr_in *peer, int type, uint32_t id, uint32_t seq, const char *text) {
    uint8_t packet[STP_PACKET_MAX];
    send_packet(peer, packet, stp_pack(packet, type, id, seq, 0, text, strlen(text)));
}

static void close_session(Session *s) {
    if (g_check.session == s) {
        link_close(&g_check.link);
        g_check.session = NULL;
    }
    stp_close(&s->content);
    if (s->temp[0]) remove(s->temp);
    release_listing(s->listing);
    memset(s, 0, sizeof(*s));
    s->content.file = STP_NO_FILE;
}

/*
 * Bang day thi ghi de ban ghi cu nhat, nhung luon chon phien tai ve truoc: ai cung mo duoc phien tai ve, con mat cau
 * tra loi cua mot phien tai len thi phi cong khong biet tep da duoc luu hay chua.
 */
static void remember(const Session *s, const char *text, long long now) {
    Result *slot = NULL;
    long long oldest = LLONG_MAX;
    for (int i = 0; i < MAX_RESULTS; ++i) {
        long long rank = g_results[i].until + (g_results[i].text[0] ? RESULT_KEPT_MS : 0);
        if (rank >= oldest) continue;
        oldest = rank;
        slot = &g_results[i];
    }
    slot->peer = s->peer;
    slot->id = s->id;
    slot->until = now + RESULT_KEPT_MS;
    snprintf(slot->text, sizeof(slot->text), "%s", text);
}

/* Don dep truoc roi moi tra loi: khi khach doc cau tra loi thi tep tam cua ho da khong con */
static void finish(Session *s, const char *text, long long now) {
    const struct sockaddr_in peer = s->peer;
    const uint32_t id = s->id;
    if (s->state != CHECKING) remember(s, text, now);
    close_session(s);
    if (text[0]) reply(&peer, STP_RESULT, id, 0, text);
}

/* === TAI LEN === */

typedef struct {
    const char *name;
    int files;
    long long bytes;
} Usage;

static void count_file(const char *folder, const Entry *e, void *arg) {
    Usage *usage = arg;
    (void)folder;
    if (e->is_folder || strcmp(e->name, usage->name) == 0) return;      /* Tep cung ten sap bi thay the */
    usage->files++;
    usage->bytes += e->size;
}

/* Ve dung: xet han muc roi mo tep tam. Tra ve NULL neu duoc phep gui. */
static const char *accept_upload(Session *s, const char *user, long long now) {
    char folder[FOLDER_LEN];
    Entry e;
    Usage usage = { .name = s->name, .files = 1, .bytes = s->size };
    long long disk_needed = MIN_DISK_FREE + s->size;
    for (int i = 0; i < MAX_SESSIONS; ++i) {
        const Session *other = &g_sessions[i];
        if (other->state != RECEIVING) continue;
        disk_needed += other->size;
        if (strcmp(other->user, user) != 0) continue;
        usage.files++;
        usage.bytes += other->size;
    }
    if (!valid_user(user)) return "401 Ten phi cong khong hop le.";
    folder_of(user, folder);
    make_directory(folder);
    if (!look_up(folder, &e) || !e.is_folder) return "500 Khong mo duoc thu muc cua ban.";
    scan(folder, count_file, &usage);
    if (usage.files > MAX_FILES || usage.bytes > STP_MAX_FILE)
        return "507 Vuot han muc: moi phi cong duoc 20 tep, tong cong 5 MB.";
    if (disk_free() < disk_needed) return "507 O dia cua server sap day.";

    snprintf(s->temp, sizeof(s->temp), "%s/%s%08x%08x", SHARED_DIR, UPLOAD_PREFIX, stp_random(), stp_random());
    if (!stp_create(&s->content, s->temp)) return "500 Khong tao duoc tep tam.";
    snprintf(s->user, sizeof(s->user), "%s", user);
    stp_receiver_start(&s->in, s->id, s->content, s->size);
    s->state = RECEIVING;
    s->deadline = now + STP_IDLE_MS;
    return NULL;
}

/*
 * Hoi server game ve cua phien cho lau nhat. Khong lenh nao o day cho: vong lap goi lai ham nay khi ket noi toi server
 * game co tin, con cac phien khac van chay. Tra ve 1 neu da co cau tra loi cho phien do.
 */
static int check_ticket(int game_port, long long now) {
    char line[256], user[NAME_LEN];
    int got = 0;
    if (!g_check.session) {
        for (int i = 0; i < MAX_SESSIONS; ++i) {
            Session *s = &g_sessions[i];
            if (s->state == CHECKING && (!g_check.session || s->deadline < g_check.session->deadline))
                g_check.session = s;
        }
        if (!g_check.session) return 0;
        struct in_addr loopback;
        loopback.s_addr = htonl(INADDR_LOOPBACK);
        link_start(&g_check.link, loopback, game_port);     /* Neu that bai, link_connected() se bao */
        g_check.asked = 0;
    }
    Session *s = g_check.session;
    if (!g_check.asked) {
        got = link_connected(&g_check.link, 0);
        if (got == 0) return 0;
        snprintf(line, sizeof(line), "TICKET_CHECK %s", s->ticket);
        g_check.asked = got > 0 && link_send(&g_check.link, line, 0);
        if (!g_check.asked) got = -1;
    }
    while (g_check.asked && (got = link_recv(&g_check.link, line, sizeof(line), 0)) == 1 && !strncmp(line, "220 ", 4)) {}
    if (got == 0) return 0;

    const char *problem = "503 Khong hoi duoc server game, hay thu lai sau.";
    if (got > 0) problem = sscanf(line, "200 TICKET_CHECK %31s", user) == 1 ? accept_upload(s, user, now)
                                                                            : "401 Ve tai len khong dung hoac da het han.";
    link_close(&g_check.link);
    g_check.session = NULL;
    if (problem) finish(s, problem, now);
    return 1;
}

/* Da nhan du moi khoi: chi khi CRC32 cua ca tep dung thi no moi mang ten that */
static void save_upload(Session *s, long long now) {
    char folder[FOLDER_LEN], path[PATH_LEN], text[192];
    if (!stp_receiver_intact(&s->in)) {
        finish(s, "400 CRC32 cua ca tep khong khop: tep da bi sua trong luc gui?", now);
        return;
    }
    folder_of(s->user, folder);
    snprintf(path, sizeof(path), "%s/%s", folder, s->name);
    stp_close(&s->content);
    if (!publish(s->temp, path)) {
        finish(s, "500 Khong luu duoc tep.", now);
        return;
    }
    s->temp[0] = '\0';
    g_listing_until = 0;
    snprintf(text, sizeof(text), "201 Da luu shared/%s/%s (%u byte).", s->user, s->name, s->size);
    printf("[ARCHIVE] %s\n", text);
    fflush(stdout);
    finish(s, text, now);
}

/* === MO PHIEN === */

#define ROTATE(x, bits) ((x) << (bits) | (x) >> (64 - (bits)))

static void sip_rounds(uint64_t v[4], int rounds) {
    while (rounds-- > 0) {
        v[0] += v[1]; v[1] = ROTATE(v[1], 13); v[1] ^= v[0]; v[0] = ROTATE(v[0], 32);
        v[2] += v[3]; v[3] = ROTATE(v[3], 16); v[3] ^= v[2];
        v[0] += v[3]; v[3] = ROTATE(v[3], 21); v[3] ^= v[0];
        v[2] += v[1]; v[1] = ROTATE(v[1], 17); v[1] ^= v[2]; v[2] = ROTATE(v[2], 32);
    }
}

/*
 * Nhu SYN cookie cua TCP: ham bam co khoa (SipHash-2-4) cua dia chi, so hieu phien va thoi gian. Server tinh lai duoc
 * nen khong phai nho gi; nguoi gia dia chi cua may khac khong nhan duoc cookie nen khong mo duoc phien.
 */
static uint32_t cookie_for(const struct sockaddr_in *peer, uint32_t id, long long step) {
    static uint64_t key[2];
    while (!key[0]) for (int i = 0; i < 2; ++i) key[i] = (uint64_t)stp_random() << 32 | stp_random();
    const uint64_t words[3] = { (uint64_t)peer->sin_addr.s_addr << 32 | id, (uint64_t)peer->sin_port << 48 ^ (uint64_t)step,
                                16ULL << 56 };
    uint64_t v[4] = { key[0] ^ 0x736f6d6570736575ULL, key[1] ^ 0x646f72616e646f6dULL,
                      key[0] ^ 0x6c7967656e657261ULL, key[1] ^ 0x7465646279746573ULL };
    for (int i = 0; i < 3; ++i) {
        v[3] ^= words[i];
        sip_rounds(v, 2);
        v[0] ^= words[i];
    }
    v[2] ^= 0xff;
    sip_rounds(v, 4);
    uint32_t cookie = (uint32_t)(v[0] ^ v[1] ^ v[2] ^ v[3]);
    return cookie ? cookie : 1;         /* 0 nghia la "chua co cookie" */
}

static const char *start_listing(Session *s, long long now) {
    s->listing = current_listing(now);
    if (!s->listing) return "503 Server het bo nho, hay thu lai sau.";
    s->listing->users++;
    s->content.memory = s->listing->text;
    stp_sender_start(&s->out, s->id, s->content, s->listing->size);
    s->state = SENDING;
    return NULL;
}

static const char *start_download(Session *s, const char *name) {
    char path[PATH_LEN];
    const char *problem = find_file(name, path);
    if (problem) return problem;
    long long size = stp_open(&s->content, path);
    if (size < 0) return "404 Khong doc duoc tep nay.";
    if (size > STP_MAX_FILE) return "413 Tep lon hon 5 MB.";
    stp_sender_start(&s->out, s->id, s->content, (uint32_t)size);
    s->state = SENDING;
    return NULL;
}

static const char *start_upload(Session *s, const char *name, const char *size, const char *ticket) {
    long bytes;
    if (!clean_name(name, s->name)) return "400 Ten tep chi gom 1-64 ky tu chu, so, '.', '_', '-' va khong duoc la ten thiet bi.";
    if (!parse_number(size, 0, STP_MAX_FILE, &bytes)) return "413 Kich thuoc phai tu 0 den 5242880 byte.";
    /* Ve duoc chep nguyen van vao lenh gui server game, nen khong ky tu la nao duoc lot qua */
    if (strlen(ticket) != 48 || strspn(ticket, "0123456789abcdef") != 48) return "401 Ve tai len khong dung hoac da het han.";
    snprintf(s->ticket, sizeof(s->ticket), "%s", ticket);
    s->size = (uint32_t)bytes;
    s->state = CHECKING;
    return NULL;
}

static Session *free_session(const struct sockaddr_in *peer) {
    Session *empty = NULL;
    int neighbours = 0;
    for (int i = 0; i < MAX_SESSIONS; ++i) {
        Session *s = &g_sessions[i];
        if (s->state == FREE) empty = s;
        else neighbours += s->peer.sin_addr.s_addr == peer->sin_addr.s_addr;
    }
    return neighbours < MAX_PER_ADDRESS ? empty : NULL;
}

/* Goi OPEN voi cookie dung: doc yeu cau va mo phien, hoac tra loi loi ngay ma khong ghi nho gi */
static void open_session(const struct sockaddr_in *peer, const StpPacket *p, long long now) {
    char line[256] = "", verb[8], name[128], size[16], ticket[64], extra[2];
    const char *problem = "400 Yeu cau phai la LIST, GET <ten tep> hoac PUT <ten tep> <so byte> <ve>.";
    int words = 0;
    if (p->length < sizeof(line) && !memchr(p->payload, '\0', p->length)) {
        memcpy(line, p->payload, p->length);
        words = sscanf(line, "%7s %127s %15s %63s %1s", verb, name, size, ticket, extra);
    }
    Session *s = free_session(peer);
    if (!s) {
        reply(peer, STP_RESULT, p->session, 0, "503 Dich vu dang ban, hay thu lai sau.");
        return;
    }
    s->peer = *peer;
    s->id = p->session;
    if (words == 1 && strcmp(verb, "LIST") == 0) problem = start_listing(s, now);
    else if (words == 2 && strcmp(verb, "GET") == 0) problem = start_download(s, name);
    else if (words == 4 && strcmp(verb, "PUT") == 0) problem = start_upload(s, name, size, ticket);
    s->deadline = now + (s->state == CHECKING ? TICKET_LIMIT_MS : STP_IDLE_MS);
    if (!problem) return;
    reply(peer, STP_RESULT, p->session, 0, problem);
    close_session(s);
}

/* === GOI DEN === */

static void session_packet(Session *s, const StpPacket *p, long long now) {
    int progress = 0;
    if (p->type == STP_RESET) {             /* Nguoi dung da huy; goi OPEN den muon khong duoc mo lai phien nay */
        remember(s, "", now);
        close_session(s);
    } else if (s->state == SENDING && p->type == STP_ACK) {
        progress = stp_sender_ack(&s->out, p, now);
        if (stp_sender_done(&s->out)) finish(s, "", now);
    } else if (s->state == RECEIVING && p->type == STP_OPEN) {
        s->in.ack_due = 1;                  /* Client chua nhan duoc loi cho phep gui */
    } else if (s->state == RECEIVING && (p->type == STP_DATA || p->type == STP_END)) {
        progress = stp_receiver_take(&s->in, p);
        if (progress < 0) finish(s, "507 Khong ghi duoc tep: o dia day hoac bi loi.", now);
        else if (stp_receiver_done(&s->in)) save_upload(s, now);
    }
    if (progress > 0 && s->state != FREE) s->deadline = now + STP_IDLE_MS;
}

static void handle_packet(const struct sockaddr_in *peer, const StpPacket *p, long long now) {
    for (int i = 0; i < MAX_SESSIONS; ++i) {
        Session *s = &g_sessions[i];
        if (s->state == FREE || s->id != p->session || !same_peer(&s->peer, peer)) continue;
        session_packet(s, p, now);
        return;
    }
    if (p->type != STP_OPEN && p->type != STP_DATA && p->type != STP_END && p->type != STP_ACK) return;
    for (int i = 0; i < MAX_RESULTS; ++i) {
        const Result *r = &g_results[i];
        if (now >= r->until || r->id != p->session || !same_peer(&r->peer, peer)) continue;
        if (r->text[0]) reply(peer, STP_RESULT, p->session, 0, r->text);
        return;
    }

    /* Dia chi chua chung minh la that: khong nho gi, va cau tra loi khong dai hon cau hoi */
    long long step = now / COOKIE_STEP_MS;
    if (p->type != STP_OPEN) {
        reply(peer, STP_RESET, p->session, 0, "");
    } else if (p->ack == cookie_for(peer, p->session, step) || p->ack == cookie_for(peer, p->session, step - 1)) {
        open_session(peer, p, now);
    } else {
        reply(peer, STP_COOKIE, p->session, cookie_for(peer, p->session, step), "");
    }
}

static void receive_packets(long long now) {
    uint8_t data[STP_PACKET_MAX + 1];       /* Them 1 byte de nhan ra goi dai hon quy dinh */
    for (int i = 0; i < RECEIVE_BATCH; ++i) {
        struct sockaddr_in peer;
        socklen_t length = sizeof(peer);
        StpPacket p;
        int got = (int)recvfrom(g_sock, (char *)data, sizeof(data), 0, (struct sockaddr *)&peer, &length);
        if (got < 0 && is_wouldblock()) return;
        /* Loi khac khong phai cua socket nay: Windows bao WSAECONNRESET khi mot client nao do da dong cong */
        if (got >= 0 && stp_unpack(data, (size_t)got, &p)) handle_packet(&peer, &p, now);
    }
}

/* === VONG LAP === */

static void send_acks(void) {
    uint8_t packet[STP_PACKET_MAX];
    for (int i = 0; i < MAX_SESSIONS; ++i) {
        Session *s = &g_sessions[i];
        if (s->state == RECEIVING && s->in.ack_due) send_packet(&s->peer, packet, stp_receiver_ack(&s->in, packet));
    }
}

/* Moi vong chi gui mot luong nho, va bat dau tu phien ke tiep phien vua gui: duong truyen duoc chia deu */
static void send_data(long long now) {
    static int turn;
    uint8_t packet[STP_PACKET_MAX];
    int budget = SEND_BATCH;
    for (int i = 0; i < MAX_SESSIONS && budget > 0; ++i) {
        turn = (turn + 1) % MAX_SESSIONS;
        Session *s = &g_sessions[turn];
        int size = 1;
        for (int n = 0; s->state == SENDING && n < SESSION_BATCH && budget > 0; ++n, --budget) {
            size = stp_sender_next(&s->out, now, packet);
            if (size <= 0) break;
            send_packet(&s->peer, packet, (size_t)size);
        }
        if (size < 0) finish(s, "500 Khong doc duoc tep.", now);
    }
}

static void drop_expired(long long now) {
    for (int i = 0; i < MAX_SESSIONS; ++i) {
        Session *s = &g_sessions[i];
        if (s->state == FREE || now < s->deadline) continue;
        if (s->state == CHECKING) finish(s, "503 Server game khong tra loi, hay thu lai sau.", now);
        else close_session(s);
    }
}

/* Dien cac socket can theo doi; tra ve thoi gian duoc phep ngu (ms) */
static int prepare_poll(struct pollfd fds[2], long long now) {
    long long wake = LLONG_MAX;
    int sending = 0;
    for (int i = 0; i < MAX_SESSIONS; ++i) {
        const Session *s = &g_sessions[i];
        if (s->state == FREE) continue;
        if (s->deadline < wake) wake = s->deadline;
        long long next = s->state == SENDING ? stp_sender_wake(&s->out) : LLONG_MAX;
        if (next <= now) sending = 1;
        else if (next < wake) wake = next;
    }
    fds[0].fd = g_sock;
    fds[0].events = sending ? POLLIN | POLLOUT : POLLIN;
    fds[1].fd = g_check.session ? g_check.link.sock : INVALID_SOCK;
    fds[1].events = g_check.asked ? POLLIN : POLLOUT;
    fds[0].revents = fds[1].revents = 0;
    return wake == LLONG_MAX ? -1 : wake > now ? (int)(wake - now) : 0;
}

int archive_run(const ServiceConfig *cfg) {
    int room = 1024 * 1024;     /* Nhieu khach gui cung luc: bo dem mac dinh se lam mat goi ngay tai server */
    g_sock = cfg->sock;
    setsockopt(g_sock, SOL_SOCKET, SO_RCVBUF, (const char *)&room, sizeof(room));
    setsockopt(g_sock, SOL_SOCKET, SO_SNDBUF, (const char *)&room, sizeof(room));
    if (set_nonblocking(g_sock) != 0) return 1;
    make_directory("data");
    make_directory(SHARED_DIR);
    /* Tep nhan do cua lan chay truoc. Neu mot server khac dang dung thu muc nay thi do la tep no dang nhan: de yen. */
    if (lock_file(SHARED_DIR "/.lock")) scan(SHARED_DIR, remove_leftover, NULL);
    for (int i = 0; i < MAX_SESSIONS; ++i) g_sessions[i].content.file = STP_NO_FILE;

    while (1) {
        struct pollfd fds[2];
        int timeout = prepare_poll(fds, now_ms());
        if (poll(fds, 2, timeout) < 0 && !is_interrupted()) return 1;
        long long now = now_ms();
        receive_packets(now);
        while (check_ticket(cfg->game_port, now)) {}
        drop_expired(now);
        send_acks();
        if (fds[0].revents & POLLOUT) send_data(now);
    }
}
