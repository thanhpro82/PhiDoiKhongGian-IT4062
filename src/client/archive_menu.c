#include "services.h"
#include "console.h"
#include "parse.h"
#include "protocol.h"
#include "stp.h"

#include <ctype.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>

/*
 * MENU ARCHIVE: tai ve bao cao tran dau va tep dung chung, gui tep cua minh len, bang giao thuc STP tren UDP.
 * Noi dung den tu mang (danh sach tep, cau tra loi) deu duoc kiem tra truoc khi in ra hoac dung lam ten tep tren may nay.
 */
enum {
    GIVE_UP_MS = 10000,         /* Khong tien trien lau hon: coi nhu mat lien lac */
    FIRST_REPEAT_MS = 200,      /* Lap lai yeu cau mo phien sau 0.2, 0.4, 0.8, 1, 1 ... giay */
    LAST_REPEAT_MS = 1000,
    REFUSALS = 3,               /* So lan may kia bao "khong co ai o cong nay" thi thoi, khong doi du 10 giay */
    PACKETS_PER_ROUND = 64,
    LINES_SHOWN = 40,
    LOCAL_PATH = 512
};

/* === MOT LAN TRUYEN === */

typedef struct {
    int upload;
    StpStore store;             /* Noi doc / ghi. Tai ve ma khong co tep: cap phat vung nho khi biet kich thuoc. */
    uint32_t size;
    uint32_t id, cookie;
    int started;                /* Server da nhan yeu cau; truoc do chi lap lai goi OPEN */
    int repeat_wait;
    long long repeat_at, give_up;
    union {
        StpSender out;
        StpReceiver in;
    };
    enum { RUNNING, DONE, FAILED } outcome;
    int refusals;
    char message[256];          /* Cau tra loi cuoi cung cua server, hoac ly do that bai */
} Transfer;

static socket_t open_socket(const ServiceContext *ctx) {
    int room = 256 * 1024;      /* Du cho ca cua so 64 goi */
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = inet_addr(ctx->host);
    addr.sin_port = htons((unsigned short)ctx->port);
    socket_t sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (!IS_VALIDSOCKET(sock)) return INVALID_SOCK;
    setsockopt(sock, SOL_SOCKET, SO_RCVBUF, (const char *)&room, sizeof(room));
    setsockopt(sock, SOL_SOCKET, SO_SNDBUF, (const char *)&room, sizeof(room));
    /* connect(): kernel chi dua len goi den tu dung dia chi cua server */
    if (set_nonblocking(sock) == 0 && connect(sock, (struct sockaddr *)&addr, sizeof(addr)) == 0) return sock;
    close_socket(sock);
    return INVALID_SOCK;
}

static void fail(Transfer *t, const char *reason) {
    t->outcome = FAILED;
    snprintf(t->message, sizeof(t->message), "%s", reason);
}

static void start_receiving(Transfer *t, uint32_t size) {
    t->size = size;
    if (size > STP_MAX_FILE) {
        fail(t, "Server bao mot kich thuoc khong hop le.");
        return;
    }
    if (t->store.file == STP_NO_FILE && !(t->store.memory = malloc((size_t)size + 1))) {
        fail(t, "Khong du bo nho.");
        return;
    }
    stp_receiver_start(&t->in, t->id, t->store, size);
    t->started = 1;
}

/* Tra ve 1 neu goi nay lam cuoc truyen tien them */
static int take_packet(Transfer *t, const StpPacket *p, long long now) {
    if (p->type == STP_COOKIE && !t->started) {
        int first = !t->cookie;
        t->cookie = p->seq;
        if (first) {                    /* Cac cookie sau thi cho nhip lap lai, de hai ben khong doi dap lien tuc */
            t->repeat_at = now;
            t->repeat_wait = FIRST_REPEAT_MS;
        }
        return first;
    }
    if (p->type == STP_RESULT) {
        fail(t, "");
        for (size_t i = 0; i < p->length && i + 1 < sizeof(t->message); ++i) {
            t->message[i] = isprint(p->payload[i]) ? (char)p->payload[i] : '?';
            t->message[i + 1] = '\0';
        }
        if (t->upload && t->message[0] == '2') t->outcome = DONE;
    } else if (p->type == STP_RESET) {
        fail(t, "Server khong con phien nay (vua khoi dong lai?). Hay thu lai.");
    } else if (t->upload && p->type == STP_ACK) {
        int begins = !t->started;
        if (begins) stp_sender_start(&t->out, t->id, t->store, t->size);
        t->started = 1;
        return stp_sender_ack(&t->out, p, now) || begins;
    } else if (!t->upload && (p->type == STP_DATA || p->type == STP_END)) {
        if (!t->started) start_receiving(t, p->ack);
        int taken = t->started ? stp_receiver_take(&t->in, p) : 0;
        if (taken < 0) fail(t, "Khong ghi duoc tep: o dia day hoac bi loi.");
        if (taken <= 0 || !stp_receiver_done(&t->in)) return taken;
        if (stp_receiver_intact(&t->in)) t->outcome = DONE;
        else fail(t, "CRC32 cua ca tep khong khop. Hay thu lai.");
    }
    return 0;
}

static void receive_packets(Transfer *t, socket_t sock, long long now) {
    uint8_t packet[STP_PACKET_MAX + 1];
    for (int i = 0; i < PACKETS_PER_ROUND && t->outcome == RUNNING; ++i) {
        StpPacket p;
        int got = (int)recv(sock, (char *)packet, sizeof(packet), 0);
        if (got < 0 && is_wouldblock()) return;
        if (got < 0 && !is_interrupted() && !t->started && ++t->refusals >= REFUSALS)
            fail(t, "Khong co dich vu ARCHIVE nao o dia chi nay.");
        if (got < 0 || !stp_unpack(packet, (size_t)got, &p) || p.session != t->id) continue;
        if (take_packet(t, &p, now)) t->give_up = now + GIVE_UP_MS;
    }
}

/* Gui moi thu can gui ngay; tra ve thoi diem phai quay lai */
static long long send_pending(Transfer *t, socket_t sock, const char *request, long long now) {
    uint8_t packet[STP_PACKET_MAX];
    int size;
    if (!t->started) {
        if (now >= t->repeat_at) {
            size = (int)stp_pack(packet, STP_OPEN, t->id, 0, t->cookie, request, strlen(request));
            send(sock, (const char *)packet, size, 0);
            t->repeat_at = now + t->repeat_wait;
            t->repeat_wait = t->repeat_wait * 2 < LAST_REPEAT_MS ? t->repeat_wait * 2 : LAST_REPEAT_MS;
        }
        return t->repeat_at;
    }
    if (!t->upload) {
        /* Server im lang thi nhac lai ACK: mot server vua khoi dong lai se bao ngay la no khong con phien nay */
        if (t->in.ack_due || now >= t->repeat_at) {
            send(sock, (const char *)packet, (int)stp_receiver_ack(&t->in, packet), 0);
            t->repeat_at = now + LAST_REPEAT_MS;
        }
        return t->repeat_at;
    }
    while ((size = stp_sender_next(&t->out, now, packet)) > 0) send(sock, (const char *)packet, size, 0);
    if (size < 0) fail(t, "Khong doc duoc tep dang gui.");
    return stp_sender_wake(&t->out);
}

/* Cho goi tin toi luc `until`; ket noi game van duoc phuc vu. Tra ve 1 neu nguoi dung nhan Enter de huy. */
static int wait_packet(socket_t sock, long long until, int *keyboard) {
    char line[8];
    long long left = until - now_ms();
    int wait = left < 0 ? 0 : left < 500 ? (int)left : 500;
    if (*keyboard) {
        if (!(console_wait(sock, wait) & CONSOLE_LINE)) return 0;
        if (console_read(NULL, line, sizeof(line))) return 1;
        *keyboard = 0;                          /* Het dau vao: khong con ai de huy, cu truyen cho xong */
    }
    struct pollfd p = { .fd = sock, .events = POLLIN };
    console_wait(INVALID_SOCK, 0);
    poll(&p, 1, wait);
    return 0;
}

static void show_progress(const Transfer *t, long long now, long long *shown_at, int *shown) {
    if (!t->started || t->outcome != RUNNING || t->store.file == STP_NO_FILE || now - *shown_at < 500) return;
    uint32_t arrived = t->upload ? t->out.base : t->in.next, blocks = t->upload ? t->out.blocks : t->in.blocks;
    int tenth = (int)(arrived * 10 / (blocks + 1));
    if (tenth <= *shown) return;
    *shown = tenth;
    *shown_at = now;
    printf("   %d%% cua %u KB (nhan Enter de huy)\n", tenth * 10, (t->size + 1023) / 1024);
}

/* Thuc hien mot yeu cau LIST / GET / PUT tu dau den cuoi. Tra ve 1 neu thanh cong; neu khong thi da in ly do. */
static int transfer(const ServiceContext *ctx, const char *request, Transfer *t) {
    long long now = now_ms(), began = now, shown_at = now;
    int shown = 0;
    /* Chi huy duoc cuoc truyen tep; dong da go truoc (dau vao la duong ong) thi danh cho loi nhac ke tiep */
    int keyboard = t->store.file != STP_NO_FILE && !(console_wait(INVALID_SOCK, 0) & CONSOLE_LINE);
    socket_t sock = open_socket(ctx);
    if (!IS_VALIDSOCKET(sock)) {
        print_error("Khong mo duoc socket UDP.");
        return 0;
    }
    t->id = stp_random();
    t->repeat_at = now;
    t->repeat_wait = FIRST_REPEAT_MS;
    t->give_up = now + GIVE_UP_MS;

    while (t->outcome == RUNNING) {
        long long wake = send_pending(t, sock, request, now);
        if (wait_packet(sock, wake < t->give_up ? wake : t->give_up, &keyboard)) fail(t, "Da huy.");
        now = now_ms();
        receive_packets(t, sock, now);
        if (t->outcome == RUNNING && now >= t->give_up) fail(t, "Mat lien lac voi dich vu ARCHIVE.");
        show_progress(t, now, &shown_at, &shown);
    }

    uint8_t last[STP_PACKET_MAX];
    if (t->outcome == FAILED) {
        send(sock, (const char *)last, (int)stp_pack(last, STP_RESET, t->id, 0, 0, NULL, 0), 0);
    } else if (!t->upload) {
        /* Khong con ai o lai tra loi neu xac nhan cuoi cung bi mat, nen gui no ba lan; mat ca ba thi server tu don phien */
        size_t length = stp_receiver_ack(&t->in, last);
        for (int i = 0; i < 3; ++i) send(sock, (const char *)last, (int)length, 0);
    }
    close_socket(sock);

    if (isdigit((unsigned char)t->message[0])) print_reply(t->message);
    else if (t->outcome == FAILED) print_error("%s", t->message);
    if (t->outcome == DONE && t->upload && t->out.resent) printf("   (da gui lai %u khoi bi mat)\n", t->out.resent);
    if (t->outcome == DONE && !t->upload && t->store.file != STP_NO_FILE)
        printf("   Nhan du %u byte trong %.1f giay.\n", t->size, (double)(now - began) / 1000);
    return t->outcome == DONE;
}

/* === DANH SACH TEP === */

typedef struct {
    char path[104];
    unsigned size;
    long long time;
} Item;

static char *g_list;            /* Danh sach nhan duoc gan nhat, moi muc mot chuoi ket thuc bang '\0' */
static size_t g_list_size;
static const char *g_shown = "";    /* So thu tu dang hien tren man hinh tinh trong phan co tien to nay */

static const char *base_name(const char *path) {
    const char *base = path;
    for (; *path; ++path) if (*path == '/' || *path == '\\') base = path + 1;
    return base;
}

/* Ten tep tren kho; phan cuoi cung con duoc dung lam ten goi y khi luu ve may nay */
static int valid_path(const char *path) {
    const char *base = base_name(path);
    for (const char *p = path; *p; ++p) if (!isalnum((unsigned char)*p) && !strchr("._-/", *p)) return 0;
    return base != path && stp_valid_name(base);
}

/* Muc ke tiep sau vi tri `*at` co tien to g_shown */
static int next_item(size_t *at, Item *item) {
    while (*at < g_list_size) {
        const char *line = g_list + *at;
        *at += strlen(line) + 1;
        if (sscanf(line, "%103s %u %lld", item->path, &item->size, &item->time) == 3 && valid_path(item->path) &&
            strncmp(item->path, g_shown, strlen(g_shown)) == 0) return 1;
    }
    return 0;
}

static int show_list(const ServiceContext *ctx, const char *prefix) {
    Transfer t = { .store = { .file = STP_NO_FILE } };
    Item item;
    int count = 0;
    if (!transfer(ctx, "LIST", &t)) {
        free(t.store.memory);
        return 0;
    }
    free(g_list);
    g_list = t.store.memory;
    g_list_size = t.size;
    g_list[g_list_size] = '\0';
    for (size_t i = 0; i < g_list_size; ++i) if (g_list[i] == '\n') g_list[i] = '\0';

    g_shown = prefix;
    for (size_t at = 0; next_item(&at, &item); ++count) {
        if (count >= LINES_SHOWN) continue;
        char when[32] = "?";
        time_t seconds = (time_t)item.time;
        const struct tm *local = localtime(&seconds);
        if (local) strftime(when, sizeof(when), "%Y-%m-%d %H:%M", local);
        if (count == 0) printf("  %4s  %-48s %10s  %s\n", "So", "Tep", "Byte", "Luc");
        printf("  %4d  %-48s %10u  %s\n", count + 1, item.path, item.size, when);
    }
    if (count == 0) printf("  (chua co tep nao)\n");
    if (count > LINES_SHOWN) printf("  ... va %d tep nua: go dung ten de tai.\n", count - LINES_SHOWN);
    return 1;
}

/* Bo khoang trang hai dau. Tra ve 0 neu khong con gi. */
static int trim(char *text) {
    size_t start = strspn(text, " \t"), length = strlen(text + start);
    while (length > 0 && isspace((unsigned char)text[start + length - 1])) --length;
    memmove(text, text + start, length);
    text[length] = '\0';
    return length > 0;
}

/* Chon tep theo so thu tu tren man hinh hoac theo ten. Tra ve 0 neu nguoi dung khong chon. */
static int pick_file(const ServiceContext *ctx, const char *prefix, char path[104]) {
    char input[128];
    long number;
    if ((!g_list || strncmp(g_shown, prefix, strlen(prefix)) != 0) && !show_list(ctx, prefix)) return 0;
    if (!console_read("So thu tu hoac ten tep (Enter: thoi): ", input, sizeof(input)) || !trim(input)) return 0;
    if (parse_number(input, 1, 1000000, &number)) {
        Item item;
        size_t at = 0;
        while (number > 0 && next_item(&at, &item)) --number;
        if (number > 0) {
            print_error("Khong co so nay trong danh sach.");
            return 0;
        }
        snprintf(path, 104, "%s", item.path);
        return 1;
    }
    if (strlen(input) >= 104 || !valid_path(input)) {
        print_error("Ten tep phai viet nhu trong danh sach, vi du battles/12.log");
        return 0;
    }
    snprintf(path, 104, "%s", input);
    return 1;
}

/* === TAI VE === */

/* Hoi noi luu. Khong bao gio ghi de ma khong hoi. Tra ve 0 neu nguoi dung doi y. */
static int ask_target(const char *suggested, char path[LOCAL_PATH]) {
    char prompt[LOCAL_PATH + 64];
    struct stat info;
    snprintf(prompt, sizeof(prompt), "Luu vao tep hoac thu muc (Enter: %s): ", suggested);
    if (!console_read(prompt, path, LOCAL_PATH - 100)) return 0;
    if (!trim(path)) snprintf(path, LOCAL_PATH, "%s", suggested);

    size_t used = strlen(path);
    int slash = path[used - 1] == '/' || path[used - 1] == '\\';
    if (slash || (stat(path, &info) == 0 && S_ISDIR(info.st_mode)))
        snprintf(path + used, LOCAL_PATH - used, "%s%s", slash ? "" : "/", suggested);
    return console_may_overwrite(path);
}

/* Ten tam nam canh tep dich, de buoc doi ten cuoi cung khong phai chep sang o dia khac */
static void temp_beside(const char *path, char temp[LOCAL_PATH]) {
    snprintf(temp, LOCAL_PATH, "%.*s.%08x.part", LOCAL_PATH - 32, path, stp_random());
}

/* Tep moi chi mang ten that sau khi da nguyen ven */
static int keep(const char *temp, const char *target) {
    int ok = replace_file(temp, target);
    if (ok) printf("%s-> Da luu %s%s\n", C_GREEN, target, C_RESET);
    else print_error("Khong luu duoc tep %s.", target);
    return ok;
}

static int fetch(const ServiceContext *ctx, const char *path, const char *temp) {
    char request[128];
    Transfer t = { .upload = 0 };
    if (!stp_create(&t.store, temp)) {
        print_error("Khong tao duoc tep %s.", temp);
        return 0;
    }
    snprintf(request, sizeof(request), "GET %s", path);
    int ok = transfer(ctx, request, &t);
    stp_close(&t.store);
    return ok;
}

static void download(const ServiceContext *ctx) {
    char path[104], target[LOCAL_PATH], temp[LOCAL_PATH];
    if (!pick_file(ctx, "", path) || !ask_target(base_name(path), target)) return;
    temp_beside(target, temp);
    if (!fetch(ctx, path, temp) || !keep(temp, target)) remove(temp);
}

/* === GUI LEN === */

static int has_game(const ServiceContext *ctx) {
    if (ctx->game) return 1;
    print_error("Chuc nang nay can ve cua phi cong: hay dang nhap bang ./client Host Port roi mo ARCHIVE tu menu game.");
    return 0;
}

/* Hoi server game; tra ve 0 va in loi neu khong duoc tra loi 200 */
static int ask_game_for(const ServiceContext *ctx, const char *command, char *reply, size_t size) {
    if (!ctx->game(command, reply, size)) print_error("Mat ket noi voi server game.");
    else if (strncmp(reply, "200 ", 4) != 0) print_reply(reply);
    else return 1;
    return 0;
}

static int ask_local_file(const char *prompt, char path[LOCAL_PATH]) {
    StpStore file;
    if (!console_read(prompt, path, LOCAL_PATH) || !trim(path)) return 0;
    long long size = stp_open(&file, path);
    if (size >= 0) stp_close(&file);
    if (size < 0) print_error("Khong mo duoc tep %s.", path);
    else if (size > STP_MAX_FILE) print_error("Tep dai %lld byte, toi da la %ld byte.", size, STP_MAX_FILE);
    return size >= 0 && size <= STP_MAX_FILE;
}

/* Ten tren kho: goi y ten cua chinh tep do neu no hop le */
static int ask_remote_name(const char *local, const char *suffix, char name[STP_NAME_MAX + 1]) {
    char prompt[128] = "Ten tren kho: ", suggested[LOCAL_PATH], input[128];
    snprintf(suggested, sizeof(suggested), "%.*s%s", LOCAL_PATH - 16, base_name(local), suffix);
    int usable = stp_valid_name(suggested);
    if (usable) snprintf(prompt, sizeof(prompt), "Ten tren kho (Enter: %.64s): ", suggested);
    if (!console_read(prompt, input, sizeof(input))) return 0;
    if (!trim(input) && usable) snprintf(input, sizeof(input), "%.64s", suggested);
    if (!stp_valid_name(input)) {
        print_error("Ten chi gom 1-64 ky tu chu, so, '.', '_', '-', khong bat dau hay ket thuc bang dau cham.");
        return 0;
    }
    snprintf(name, STP_NAME_MAX + 1, "%.64s", input);
    return 1;
}

static int send_file(const ServiceContext *ctx, const char *path, const char *name) {
    char reply[MAX_RESPONSE_LEN], ticket[64], request[256];
    Transfer t = { .upload = 1 };
    if (!ask_game_for(ctx, "TICKET", reply, sizeof(reply)) || sscanf(reply, "200 TICKET %63s", ticket) != 1) return 0;
    long long size = stp_open(&t.store, path);
    if (size < 0 || size > STP_MAX_FILE) {
        print_error("Khong mo duoc tep %s.", path);
        stp_close(&t.store);
        return 0;
    }
    t.size = (uint32_t)size;
    snprintf(request, sizeof(request), "PUT %s %u %s", name, t.size, ticket);
    int ok = transfer(ctx, request, &t);
    stp_close(&t.store);
    return ok;
}

static void upload(const ServiceContext *ctx) {
    char path[LOCAL_PATH], name[STP_NAME_MAX + 1];
    if (has_game(ctx) && ask_local_file("Tep muon gui: ", path) && ask_remote_name(path, "", name))
        send_file(ctx, path, name);
}

/* === KE HOACH TAC CHIEN === (tep dung chung ai cung tai duoc, nen noi dung duoc dich vu VAULT ma hoa truoc) */

static int ask_key(long *key) {
    char input[32];
    if (console_token("Khoa (so nguyen): ", input, sizeof(input)) != 1) return 0;
    if (parse_number(input, -1000000000L, 1000000000L, key)) return 1;
    print_error("Khoa phai la mot so nguyen.");
    return 0;
}

static int vault_port(const ServiceContext *ctx) {
    char reply[MAX_RESPONSE_LEN];
    int port = 0;
    if (!ask_game_for(ctx, "SERVICES", reply, sizeof(reply))) return 0;
    const char *found = strstr(reply, " VAULT ");
    if (!found || sscanf(found, " VAULT %d", &port) != 1) print_error("Dich vu VAULT dang khong chay.");
    return port;
}

static void send_plan(const ServiceContext *ctx) {
    char path[LOCAL_PATH], temp[LOCAL_PATH], name[STP_NAME_MAX + 1];
    long key;
    int port = has_game(ctx) ? vault_port(ctx) : 0;
    if (!port || !ask_local_file("Tep ke hoach: ", path) || !ask_key(&key) || !ask_remote_name(path, ".enc", name)) return;
    temp_beside(path, temp);
    if (vault_transform(ctx->host, port, 0, key, path, temp) && send_file(ctx, temp, name))
        printf("   Hay bao khoa cho dong doi bang cach khac: ai cung tai duoc tep nay.\n");
    remove(temp);
}

static void open_plan(const ServiceContext *ctx) {
    char path[104], target[LOCAL_PATH], secret[LOCAL_PATH], plain[LOCAL_PATH], name[STP_NAME_MAX + 1];
    long key;
    int port = has_game(ctx) ? vault_port(ctx) : 0;
    if (!port || !pick_file(ctx, "shared/", path)) return;
    snprintf(name, sizeof(name), "%.64s", base_name(path));
    size_t length = strlen(name);
    if (length > 4 && strcmp(name + length - 4, ".enc") == 0) name[length - 4] = '\0';
    if (!ask_key(&key) || !ask_target(name, target)) return;
    temp_beside(target, secret);
    temp_beside(target, plain);
    if (!fetch(ctx, path, secret) || !vault_transform(ctx->host, port, 1, key, secret, plain) || !keep(plain, target))
        remove(plain);
    remove(secret);
}

/* === MENU === */

void archive_menu(const ServiceContext *ctx) {
    char input[32];
    while (1) {
        printf("\n%s=== ARCHIVE: BAO CAO TRAN DAU VA TEP DUNG CHUNG ===%s\n", C_BOLD, C_RESET);
        printf(" 1. Bao cao tran dau            2. Tep phi cong chia se\n");
        printf(" 3. Tai mot tep ve              4. Gui mot tep len\n");
        printf(" 5. Gui ke hoach da ma hoa      6. Tai va giai ma ke hoach\n");
        printf(" 0. Quay lai\n");
        if (!console_read("Chon [0-6]: ", input, sizeof(input))) break;
        trim(input);
        if (strcmp(input, "0") == 0) break;
        if (strcmp(input, "1") == 0) show_list(ctx, "battles/");
        else if (strcmp(input, "2") == 0) show_list(ctx, "shared/");
        else if (strcmp(input, "3") == 0) download(ctx);
        else if (strcmp(input, "4") == 0) upload(ctx);
        else if (strcmp(input, "5") == 0) send_plan(ctx);
        else if (strcmp(input, "6") == 0) open_plan(ctx);
        else print_error("Vui long chon tu 0 den 6.");
    }
    free(g_list);
    g_list = NULL;
}
