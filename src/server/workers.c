#include "workers.h"
#include "credentials.h"
#include "threads.h"

#include <string.h>

#define MAX_JOBS (2 * MAX_CLIENTS)

typedef struct {
    PasswordJob items[MAX_JOBS];
    int head;
    int count;
} JobQueue;

static JobQueue g_waiting;      /* Luong chinh -> luong phu */
static JobQueue g_finished;     /* Luong phu -> luong chinh */
static int g_in_flight;         /* Tong so viec chua duoc luong chinh nhan lai (khong vuot qua MAX_JOBS) */
static Mutex g_lock;            /* Bao ve ca 3 bien tren */
static Semaphore g_available;   /* So viec trong g_waiting */
static socket_t g_wake[2] = { INVALID_SOCK, INVALID_SOCK };

static void queue_push(JobQueue *q, const PasswordJob *job) {
    q->items[(q->head + q->count) % MAX_JOBS] = *job;
    q->count++;
}

static int queue_pop(JobQueue *q, PasswordJob *job) {
    if (q->count == 0) return 0;
    *job = q->items[q->head];
    wipe_secret(q->items[q->head].password, sizeof(q->items[q->head].password));
    q->head = (q->head + 1) % MAX_JOBS;
    q->count--;
    return 1;
}

static void worker_main(void *unused) {
    (void)unused;
    PasswordJob job;
    while (1) {
        semaphore_wait(&g_available);
        mutex_lock(&g_lock);
        int got = queue_pop(&g_waiting, &job);
        mutex_unlock(&g_lock);
        if (!got) continue;

        /* Phan nang nhat: khong giu khoa trong khi tinh */
        if (job.kind == JOB_LOGIN || job.kind == JOB_AUTH) job.ok = verify_password(job.password, job.hash);
        else job.ok = hash_password(job.password, job.hash);
        wipe_secret(job.password, sizeof(job.password));

        mutex_lock(&g_lock);
        queue_push(&g_finished, &job);
        mutex_unlock(&g_lock);
        send(g_wake[1], "x", 1, 0);     /* Day bo dem cung khong sao: poll() da co san tin danh thuc */
    }
}

int workers_start(void) {
    if (!mutex_init(&g_lock) || !semaphore_init(&g_available, 0) || !make_wake_pair(g_wake)) return 0;
    int started = 0;
    for (int i = 0; i < AUTH_WORKERS; ++i) started += thread_start(worker_main, NULL);
    return started > 0;
}

int workers_submit(const PasswordJob *job) {
    mutex_lock(&g_lock);
    int accepted = g_in_flight < MAX_JOBS;
    if (accepted) {
        queue_push(&g_waiting, job);
        g_in_flight++;
    }
    mutex_unlock(&g_lock);
    if (accepted) semaphore_post(&g_available);
    return accepted;
}

int workers_cancel(unsigned long client_id) {
    int found = 0, user_idx = -1;
    mutex_lock(&g_lock);
    for (int i = 0; i < g_waiting.count; ++i) {
        PasswordJob *job = &g_waiting.items[(g_waiting.head + i) % MAX_JOBS];
        if (!found && job->client_id != client_id) continue;
        /* Don cac viec phia sau len mot cho; tin hieu semaphore du ra chi lam mot luong thuc day roi ngu lai */
        if (found) g_waiting.items[(g_waiting.head + i - 1) % MAX_JOBS] = *job;
        else user_idx = job->user_idx;
        found = 1;
    }
    if (found) {
        g_waiting.count--;
        g_in_flight--;
        PasswordJob *last = &g_waiting.items[(g_waiting.head + g_waiting.count) % MAX_JOBS];
        wipe_secret(last->password, sizeof(last->password));
    }
    mutex_unlock(&g_lock);
    return user_idx;
}

int workers_collect(PasswordJob *done) {
    mutex_lock(&g_lock);
    int got = queue_pop(&g_finished, done);
    if (got) g_in_flight--;
    mutex_unlock(&g_lock);
    return got;
}

socket_t workers_wakeup_socket(void) {
    return g_wake[0];
}

void workers_clear_wakeup(void) {
    char drop[64];
    while (recv(g_wake[0], drop, sizeof(drop), 0) > 0) {}
}
