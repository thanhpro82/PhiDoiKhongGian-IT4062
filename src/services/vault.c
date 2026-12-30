#define _GNU_SOURCE     /* O_TMPFILE */
#include "services.h"
#include "vault_job.h"

#ifndef _WIN32
    #include <stdlib.h>
    #include <sys/statvfs.h>
#endif

#define VAULT_DIR       "data/vault"        /* Thu muc chung cho tep cua moi khach */
#define DISK_RESERVE    (200ULL << 20)      /* Luon chua lai cho du lieu cua server game */
#define DISK_CHECK_STEP (1L << 20)

/* === TEP TAM === */

/*
 * Tep khong co ten: hai khach gui tep trung ten khong the dung nhau, va he dieu hanh tu xoa khi tep dong lai, ke ca
 * khi server bi kill -9.
 */
static FILE *temp_file(void) {
#ifdef _WIN32
    /* Windows bat buoc co ten; "D" (FILE_FLAG_DELETE_ON_CLOSE) xoa tep khi dong, "T" chi ghi ra dia khi thieu RAM */
    static volatile LONG serial;
    char name[64];
    snprintf(name, sizeof(name), VAULT_DIR "/%lu-%ld.tmp", GetCurrentProcessId(), InterlockedIncrement(&serial));
    return fopen(name, "w+bTD");
#else
    int fd = -1;
    #ifdef O_TMPFILE
    fd = open(VAULT_DIR, O_TMPFILE | O_EXCL | O_RDWR | O_CLOEXEC, 0600);
    #endif
    if (fd < 0) {               /* He thong tep khong ho tro O_TMPFILE (vd /mnt/c cua WSL): xoa ten ngay sau khi tao */
        char name[] = VAULT_DIR "/XXXXXX";
        fd = mkstemp(name);
        if (fd < 0) return NULL;
        unlink(name);
    }
    FILE *file = fdopen(fd, "w+");
    if (!file) close(fd);
    return file;
#endif
}

static int disk_has_room(void) {
#ifdef _WIN32
    ULARGE_INTEGER free_bytes;
    return GetDiskFreeSpaceExA(VAULT_DIR, &free_bytes, NULL, NULL) && free_bytes.QuadPart >= DISK_RESERVE;
#else
    struct statvfs disk;
    return statvfs(VAULT_DIR, &disk) == 0 && (unsigned long long)disk.f_bavail * disk.f_frsize >= DISK_RESERVE;
#endif
}

/* Kiem tra lai dia sau moi MB: luc bat dau con cho, nhung nhieu khach cung gui tep lon van co the lam day dia */
static int store(VaultJob *job, FILE *file, const void *data, size_t size) {
    long before = job->written;
    job->written += (long)size;
    if (before / DISK_CHECK_STEP != job->written / DISK_CHECK_STEP && !disk_has_room()) return 0;
    return fwrite(data, 1, size, file) == size;
}

static int rewind_file(FILE *file) {
    return fflush(file) == 0 && fseek(file, 0, SEEK_SET) == 0;
}

/* === MOT TEP === */

void vault_job_reset(VaultJob *job) {
    if (job->upload) fclose(job->upload);
    if (job->result) fclose(job->result);
    memset(job, 0, sizeof(*job));
}

/* Chi can phan dau de biet khung sai: tra loi ngay, khong doi mot payload co the khong bao gio den */
static int header_allowed(const VaultJob *job, const VaultFrame *frame) {
    switch (frame->opcode) {
        case VAULT_ENCRYPT:
        case VAULT_DECRYPT: return !job->upload && frame->length <= VAULT_KEY_MAX;
        case VAULT_DATA:    return job->upload && job->written + (long)frame->length <= VAULT_FILE_MAX;
        case VAULT_ERROR:   return frame->length == 0;
        default:            return 0;
    }
}

static int begin_file(VaultJob *job, const VaultFrame *frame) {
    int shift = vault_parse_key(frame->payload, frame->length);
    if (shift < 0 || !disk_has_room()) return 0;
    job->shift = frame->opcode == VAULT_DECRYPT ? (26 - shift) % 26 : shift;
    job->upload = temp_file();
    return job->upload != NULL;
}

static int end_file(VaultJob *job) {
    job->result = temp_file();
    return job->result && rewind_file(job->upload);
}

VaultStep vault_job_feed(VaultJob *job, VaultInput *in) {
    VaultFrame frame;
    while (vault_peek(in, &frame)) {
        if (!header_allowed(job, &frame)) return VAULT_REFUSED;
        if (!frame.payload) break;
        vault_drop(in, &frame);

        if (frame.opcode == VAULT_ERROR) return VAULT_GONE;
        if (frame.opcode != VAULT_DATA) {
            if (!begin_file(job, &frame)) return VAULT_REFUSED;
        } else if (frame.length > 0) {
            if (!store(job, job->upload, frame.payload, frame.length)) return VAULT_REFUSED;
        } else {
            return end_file(job) ? VAULT_RECEIVED : VAULT_REFUSED;
        }
    }
    return VAULT_MORE;
}

int vault_job_transform(VaultJob *job) {
    unsigned char chunk[VAULT_CHUNK];
    size_t got = fread(chunk, 1, sizeof(chunk), job->upload);
    vault_caesar(chunk, got, job->shift);
    if (ferror(job->upload) || !store(job, job->result, chunk, got)) return -1;
    if (got == sizeof(chunk)) return 1;
    return rewind_file(job->result) ? 0 : -1;
}

size_t vault_job_result(VaultJob *job, unsigned char *frame) {
    size_t got = fread(frame + VAULT_HEADER, 1, VAULT_CHUNK, job->result);
    if (ferror(job->result)) return 0;
    vault_put_header(frame, VAULT_DATA, got);
    if (got == 0) vault_job_reset(job);
    return VAULT_HEADER + got;
}

VaultStep vault_welcome(int served, int mine, int mine_served) {
    if (mine >= VAULT_SOCKETS / 2) return VAULT_GONE;
    return served < VAULT_CLIENTS && mine_served < VAULT_PER_ADDRESS ? VAULT_MORE : VAULT_REFUSED;
}

int vault_discard(VaultInput *in) {
    VaultFrame frame;
    while (vault_peek(in, &frame) && frame.payload) {
        vault_drop(in, &frame);
        if (frame.opcode == VAULT_DATA && frame.length == 0) return 1;
    }
    return 0;
}

int vault_run(const ServiceConfig *cfg) {
    make_directory("data");
    make_directory(VAULT_DIR);
    /* Socket cua khach thua huong tuy chon nay. Neu khong, thuat toan Nagle giu khung ket thuc 3 byte lai toi 40 ms. */
    int nodelay = 1;
    setsockopt(cfg->sock, IPPROTO_TCP, TCP_NODELAY, (const char *)&nodelay, sizeof(nodelay));
    return strcmp(cfg->engine, "poll") == 0 ? vault_poll(cfg->sock) : vault_threads(cfg->sock);
}
