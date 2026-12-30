#ifndef THREADS_H
#define THREADS_H

/* Lop mong tren pthread (Linux) / Win32: chi gom nhung gi du an can. */

#ifdef _WIN32
    #include "compat.h"
    typedef CRITICAL_SECTION Mutex;
#else
    #include <pthread.h>
    typedef pthread_mutex_t Mutex;
#endif

/* Semaphore dem: `wait` ngu den khi gia tri > 0 roi giam 1; `post` tang 1 va danh thuc 1 luong. */
typedef struct {
#ifdef _WIN32
    HANDLE handle;
#else
    pthread_mutex_t lock;
    pthread_cond_t cond;
    unsigned value;
#endif
} Semaphore;

typedef void (*ThreadFn)(void *arg);

int  mutex_init(Mutex *m);
void mutex_lock(Mutex *m);
void mutex_unlock(Mutex *m);

int  semaphore_init(Semaphore *s, unsigned value);
void semaphore_wait(Semaphore *s);
void semaphore_post(Semaphore *s);

/*
 * Chay fn(arg) tren mot luong tach roi (detached). Luong moi chan moi tin hieu, nen SIGCHLD / SIGIO /
 * SIGTERM luon do luong chinh nhan. Tra ve 1 neu tao duoc.
 */
int thread_start(ThreadFn fn, void *arg);

#endif /* THREADS_H */
