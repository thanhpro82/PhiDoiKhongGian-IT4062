#include "stp.h"

#include <ctype.h>
#include <limits.h>

#ifndef _WIN32
    #include <sys/random.h>
#endif

enum { MAGIC = 0x5354, VERSION = 1, MAP_SIZE = 8, CRC_SIZE = 4 };

enum {
    FIRST_RTO_MS = 300,     /* Khi chua do duoc RTT */
    MARGIN_MS = 50,         /* RTO luon dai hon RTT it nhat tung nay: now_ms() tren Windows 16 ms moi nhay mot lan */
    MAX_RTO_MS = 1000,
    MIN_WINDOW = 8,         /* Cua so luc dau va khi mang xau nhat: 10 KB, khong lam nghen ca duong truyen cham */
    REORDER_LIMIT = 3       /* Goi bi coi la mat khi goi phat sau no tung nay lan da toi noi */
};

/* === GOI TIN === */

static void put32(uint8_t *p, uint32_t value) {
    for (int i = 0; i < 4; ++i) p[i] = (uint8_t)(value >> (24 - 8 * i));
}

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

/* CRC-32 cua Ethernet / zlib; moi lan 4 bit nen bang chi can 16 phan tu */
uint32_t stp_crc32(uint32_t crc, const void *data, size_t size) {
    static const uint32_t TABLE[16] = {
        0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac, 0x76dc4190, 0x6b6b51f4, 0x4db26158, 0x5005713c,
        0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c, 0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c
    };
    crc = ~crc;
    for (const uint8_t *p = data; size > 0; --size) {
        crc ^= *p++;
        crc = crc >> 4 ^ TABLE[crc & 15];
        crc = crc >> 4 ^ TABLE[crc & 15];
    }
    return ~crc;
}

static uint32_t packet_crc(const uint8_t *packet, size_t length) {
    return stp_crc32(stp_crc32(0, packet, STP_HEADER - CRC_SIZE), packet + STP_HEADER, length);
}

size_t stp_pack(uint8_t out[STP_PACKET_MAX], int type, uint32_t session, uint32_t seq, uint32_t ack,
                const void *payload, size_t length) {
    out[0] = MAGIC >> 8;
    out[1] = MAGIC & 0xff;
    out[2] = VERSION;
    out[3] = (uint8_t)type;
    put32(out + 4, session);
    put32(out + 8, seq);
    put32(out + 12, ack);
    out[16] = (uint8_t)(length >> 8);
    out[17] = (uint8_t)length;
    if (payload) memcpy(out + STP_HEADER, payload, length);
    put32(out + 18, packet_crc(out, length));
    return STP_HEADER + length;
}

int stp_unpack(const uint8_t *data, size_t size, StpPacket *p) {
    if (size < STP_HEADER || size > STP_PACKET_MAX || data[0] != MAGIC >> 8 || data[1] != (MAGIC & 0xff) ||
        data[2] != VERSION) return 0;
    p->type = data[3];
    p->session = get32(data + 4);
    p->seq = get32(data + 8);
    p->ack = get32(data + 12);
    p->length = (size_t)data[16] << 8 | data[17];
    p->payload = data + STP_HEADER;
    return p->length == size - STP_HEADER && get32(data + 18) == packet_crc(data, p->length);
}

uint32_t stp_random(void) {
    uint32_t value;
#ifdef _WIN32
    /* RtlGenRandom, tim luc chay vi khong phai ban MinGW nao cung khai bao no */
    typedef BOOLEAN (WINAPI *RandomFn)(PVOID, ULONG);
    RandomFn fill = (RandomFn)(void *)GetProcAddress(LoadLibraryA("advapi32.dll"), "SystemFunction036");
    int ok = fill && fill(&value, sizeof(value));
#else
    int ok = getrandom(&value, sizeof(value), 0) == (ssize_t)sizeof(value);
#endif
    return ok ? value : (uint32_t)now_ms();
}

int stp_valid_name(const char *name) {
    static const char ALLOWED[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-";
    static const char *const DEVICES[] = { "con", "prn", "aux", "nul", "com", "lpt" };
    size_t length = strlen(name), stem = strcspn(name, ".");
    if (length == 0 || length > STP_NAME_MAX || strspn(name, ALLOWED) != length) return 0;
    if (name[0] == '.' || name[length - 1] == '.') return 0;
    /* Voi Windows, "con.txt" va "COM1" la thiet bi du nam trong thu muc nao */
    for (int i = 0; i < 6; ++i) {
        if (strncasecmp(name, DEVICES[i], 3) != 0) continue;
        if (i < 4 ? stem == 3 : stem == 4 && isdigit((unsigned char)name[3])) return 0;
    }
    return 1;
}

/* === NOI DUNG === */

#ifdef _WIN32

long long stp_open(StpStore *store, const char *path) {
    LARGE_INTEGER size;
    store->memory = NULL;
    store->file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (store->file == STP_NO_FILE) return -1;
    if (GetFileType(store->file) == FILE_TYPE_DISK && GetFileSizeEx(store->file, &size)) return size.QuadPart;
    stp_close(store);
    return -1;
}

int stp_create(StpStore *store, const char *path) {
    store->memory = NULL;
    store->file = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    return store->file != STP_NO_FILE;
}

void stp_close(StpStore *store) {
    if (store->file != STP_NO_FILE) CloseHandle(store->file);
    store->file = STP_NO_FILE;
}

static int read_at(StpFile file, uint32_t offset, void *data, uint32_t length) {
    OVERLAPPED at = { .Offset = offset };
    DWORD done = 0;
    return ReadFile(file, data, length, &done, &at) && done == length;
}

static int write_at(StpFile file, uint32_t offset, const void *data, uint32_t length) {
    OVERLAPPED at = { .Offset = offset };
    DWORD done = 0;
    return WriteFile(file, data, length, &done, &at) && done == length;
}

#else

long long stp_open(StpStore *store, const char *path) {
    struct stat info;
    store->memory = NULL;
    store->file = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);    /* O_NONBLOCK: khong bi treo neu do la mot FIFO */
    if (store->file == STP_NO_FILE) return -1;
    if (fstat(store->file, &info) == 0 && S_ISREG(info.st_mode)) return info.st_size;
    stp_close(store);
    return -1;
}

int stp_create(StpStore *store, const char *path) {
    store->memory = NULL;
    store->file = open(path, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    return store->file != STP_NO_FILE;
}

void stp_close(StpStore *store) {
    if (store->file != STP_NO_FILE) close(store->file);
    store->file = STP_NO_FILE;
}

static int read_at(StpFile file, uint32_t offset, void *data, uint32_t length) {
    return pread(file, data, length, offset) == (ssize_t)length;
}

static int write_at(StpFile file, uint32_t offset, const void *data, uint32_t length) {
    return pwrite(file, data, length, offset) == (ssize_t)length;
}

#endif

static int store_read(const StpStore *store, uint32_t offset, void *data, uint32_t length) {
    if (!store->memory) return read_at(store->file, offset, data, length);
    memcpy(data, store->memory + offset, length);
    return 1;
}

static int store_write(const StpStore *store, uint32_t offset, const void *data, uint32_t length) {
    if (!store->memory) return write_at(store->file, offset, data, length);
    memcpy(store->memory + offset, data, length);
    return 1;
}

static uint32_t count_blocks(uint32_t size) {
    return (size + STP_PAYLOAD - 1) / STP_PAYLOAD;
}

static uint32_t block_length(uint32_t size, uint32_t block) {
    uint32_t left = size - block * STP_PAYLOAD;
    return left < STP_PAYLOAD ? left : STP_PAYLOAD;
}

/* === BEN GUI === */

enum { ON_THE_WAY, LOST, ARRIVED };
#define NOTHING UINT32_MAX

void stp_sender_start(StpSender *s, uint32_t session, StpStore source, uint32_t size) {
    memset(s, 0, sizeof(*s));
    s->session = session;
    s->source = source;
    s->size = size;
    s->blocks = count_blocks(size);
    s->window = MIN_WINDOW;
    s->threshold = STP_WINDOW;
    s->rto = FIRST_RTO_MS;
}

int stp_sender_done(const StpSender *s) {
    return s->base > s->blocks;
}

static StpSlot *slot_of(StpSender *s, uint32_t block) {
    return &s->slots[block % STP_WINDOW];
}

/* Khoi nen gui luc nay: khoi da mat truoc, roi toi khoi moi */
static uint32_t pick_block(const StpSender *s) {
    if (s->in_flight >= (int)s->window) return NOTHING;
    for (uint32_t b = s->base; b < s->next; ++b)
        if (s->slots[b % STP_WINDOW].state == LOST) return b;
    return s->next <= s->blocks && s->next - s->base < STP_WINDOW ? s->next : NOTHING;
}

/* Dong ho gui lai duoc dat lai moi khi co tien trien: chi khi moi xac nhan deu ngung lai thi moi coi la het gio */
static long long timeout_at(const StpSender *s) {
    return s->in_flight ? s->timer + s->rto : LLONG_MAX;
}

long long stp_sender_wake(const StpSender *s) {
    return pick_block(s) != NOTHING ? 0 : timeout_at(s);
}

static double half_window(const StpSender *s) {
    return s->window / 2 > MIN_WINDOW ? s->window / 2 : MIN_WINDOW;
}

/* Khong con xac nhan nao ve: coi moi goi tren duong la mat, gui lai cham va cho lau gap doi */
static void time_out(StpSender *s) {
    for (uint32_t b = s->base; b < s->next; ++b)
        if (slot_of(s, b)->state == ON_THE_WAY) slot_of(s, b)->state = LOST;
    s->in_flight = 0;
    s->threshold = half_window(s);
    s->window = MIN_WINDOW;
    s->reduced = s->order;
    s->rto = s->rto * 2 < MAX_RTO_MS ? s->rto * 2 : MAX_RTO_MS;
}

int stp_sender_next(StpSender *s, long long now, uint8_t out[STP_PACKET_MAX]) {
    if (now >= timeout_at(s)) time_out(s);
    uint32_t block = pick_block(s);
    if (block == NOTHING) return 0;

    int first = block == s->next, is_data = block < s->blocks;
    uint8_t *payload = out + STP_HEADER;
    uint32_t length = is_data ? block_length(s->size, block) : CRC_SIZE;
    if (!is_data) put32(payload, s->crc);
    else if (!store_read(&s->source, block * STP_PAYLOAD, payload, length)) return -1;
    else if (first) s->crc = stp_crc32(s->crc, payload, length);

    if (first) s->next++;
    else s->resent++;
    *slot_of(s, block) = (StpSlot){ .sent_at = now, .order = ++s->order, .state = ON_THE_WAY, .resent = !first };
    if (s->in_flight++ == 0) s->timer = now;
    return (int)stp_pack(out, is_data ? STP_DATA : STP_END, s->session, block, s->size, NULL, length);
}

/* RFC 6298 */
static void measure_rtt(StpSender *s, double sample) {
    if (s->measured) {
        double error = sample - s->rtt;
        s->deviation += ((error < 0 ? -error : error) - s->deviation) / 4;
        s->rtt += error / 8;
    } else {
        s->rtt = sample;
        s->deviation = sample / 2;
        s->measured = 1;
    }
    double rto = s->rtt + (4 * s->deviation > MARGIN_MS ? 4 * s->deviation : MARGIN_MS);
    s->rto = rto < MAX_RTO_MS ? (int)rto : MAX_RTO_MS;
}

/* Goi phat truoc `arrived` tu 3 goi tro len ma van chua toi: gui lai ngay, khong doi het RTO */
static void find_lost(StpSender *s) {
    for (uint32_t b = s->base; b < s->next; ++b) {
        StpSlot *slot = slot_of(s, b);
        if (slot->state != ON_THE_WAY || slot->order + REORDER_LIMIT > s->arrived) continue;
        slot->state = LOST;
        s->in_flight--;
        if (slot->order <= s->reduced) continue;    /* Cung mot dot mat goi: cua so chi giam mot lan */
        s->window = s->threshold = half_window(s);
        s->reduced = s->order;
    }
}

int stp_sender_ack(StpSender *s, const StpPacket *p, long long now) {
    if (p->length != MAP_SIZE || p->ack > s->next) return 0;
    uint64_t later = (uint64_t)get32(p->payload) << 32 | get32(p->payload + 4);
    long long sample = -1;
    int progress = 0;
    for (uint32_t b = s->base; b < s->next; ++b) {
        StpSlot *slot = slot_of(s, b);
        uint32_t bit = b - p->ack - 1;
        if (slot->state == ARRIVED || !(b < p->ack || (b > p->ack && bit < 64 && (later >> bit & 1)))) continue;
        if (slot->state == ON_THE_WAY) s->in_flight--;
        slot->state = ARRIVED;
        progress = 1;
        s->window += s->window < s->threshold ? 1 : 1 / s->window;
        if (slot->resent) continue;                 /* Khong biet lan gui nao da toi: khong do RTT (Karn) */
        sample = now - slot->sent_at;
        if (slot->order > s->arrived) s->arrived = slot->order;
    }
    if (progress) s->timer = now;
    if (s->window > STP_WINDOW) s->window = STP_WINDOW;
    while (s->base < s->next && slot_of(s, s->base)->state == ARRIVED) s->base++;
    if (sample >= 0) measure_rtt(s, (double)sample);
    find_lost(s);
    return progress;
}

/* === BEN NHAN === */

void stp_receiver_start(StpReceiver *r, uint32_t session, StpStore target, uint32_t size) {
    memset(r, 0, sizeof(*r));
    r->session = session;
    r->target = target;
    r->size = size;
    r->blocks = count_blocks(size);
    r->ack_due = 1;
}

int stp_receiver_done(const StpReceiver *r) {
    return r->next > r->blocks;
}

int stp_receiver_intact(const StpReceiver *r) {
    return r->crc == r->expected;
}

/*
 * Khoi den som duoc ghi ngay vao dung cho cua no trong tep, nen khong can bo dem sap xep trong RAM; khi khoang trong
 * phia truoc duoc lap day, no duoc doc lai de tinh tiep CRC32 cua ca tep.
 */
int stp_receiver_take(StpReceiver *r, const StpPacket *p) {
    uint32_t block = p->seq;
    int is_data = block < r->blocks;
    if (p->ack != r->size || block > r->blocks || p->type != (is_data ? STP_DATA : STP_END) ||
        p->length != (is_data ? block_length(r->size, block) : CRC_SIZE)) return 0;
    r->ack_due = 1;             /* Goi lap cung phai tra loi: co the chinh ACK lan truoc da bi mat */
    if (block < r->next || block - r->next >= STP_WINDOW || (r->seen >> (block - r->next) & 1)) return 0;

    if (!is_data) r->expected = get32(p->payload);
    else if (!store_write(&r->target, block * STP_PAYLOAD, p->payload, (uint32_t)p->length)) return -1;
    for (r->seen |= 1ULL << (block - r->next); r->seen & 1; r->seen >>= 1, r->next++) {
        if (r->next == r->blocks) continue;
        uint8_t early[STP_PAYLOAD];
        uint32_t length = block_length(r->size, r->next);
        if (r->next != block && !store_read(&r->target, r->next * STP_PAYLOAD, early, length)) return -1;
        r->crc = stp_crc32(r->crc, r->next == block ? p->payload : early, length);
    }
    return 1;
}

size_t stp_receiver_ack(StpReceiver *r, uint8_t out[STP_PACKET_MAX]) {
    uint8_t map[MAP_SIZE];
    uint64_t later = r->seen >> 1;      /* Bit 0 cua seen la khoi next, dang thieu */
    put32(map, (uint32_t)(later >> 32));
    put32(map + 4, (uint32_t)later);
    r->ack_due = 0;
    return stp_pack(out, STP_ACK, r->session, 0, r->next, map, sizeof(map));
}
