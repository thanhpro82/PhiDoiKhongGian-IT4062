#include "threads.h"

#include <stdlib.h>

typedef struct {
    ThreadFn fn;
    void *arg;
} ThreadStart;

#ifdef _WIN32

#include <process.h>

int  mutex_init(Mutex *m)   { InitializeCriticalSection(m); return 1; }
void mutex_lock(Mutex *m)   { EnterCriticalSection(m); }
void mutex_unlock(Mutex *m) { LeaveCriticalSection(m); }

int semaphore_init(Semaphore *s, unsigned value) {
    s->handle = CreateSemaphoreA(NULL, (LONG)value, 0x7fffffff, NULL);
    return s->handle != NULL;
}
void semaphore_wait(Semaphore *s) { WaitForSingleObject(s->handle, INFINITE); }
void semaphore_post(Semaphore *s) { ReleaseSemaphore(s->handle, 1, NULL); }

static unsigned __stdcall run_thread(void *raw) {
    ThreadStart start = *(ThreadStart *)raw;
    free(raw);
    start.fn(start.arg);
    return 0;
}

int thread_start(ThreadFn fn, void *arg) {
    ThreadStart *start = malloc(sizeof(*start));
    if (!start) return 0;
    start->fn = fn;
    start->arg = arg;
    HANDLE handle = (HANDLE)_beginthreadex(NULL, 0, run_thread, start, 0, NULL);
    if (!handle) {
        free(start);
        return 0;
    }
    CloseHandle(handle);
    return 1;
}

#else

#include <signal.h>

int  mutex_init(Mutex *m)   { return pthread_mutex_init(m, NULL) == 0; }
void mutex_lock(Mutex *m)   { pthread_mutex_lock(m); }
void mutex_unlock(Mutex *m) { pthread_mutex_unlock(m); }

int semaphore_init(Semaphore *s, unsigned value) {
    s->value = value;
    return pthread_mutex_init(&s->lock, NULL) == 0 && pthread_cond_init(&s->cond, NULL) == 0;
}

void semaphore_wait(Semaphore *s) {
    pthread_mutex_lock(&s->lock);
    while (s->value == 0) pthread_cond_wait(&s->cond, &s->lock);
    s->value--;
    pthread_mutex_unlock(&s->lock);
}

void semaphore_post(Semaphore *s) {
    pthread_mutex_lock(&s->lock);
    s->value++;
    pthread_cond_signal(&s->cond);
    pthread_mutex_unlock(&s->lock);
}

static void *run_thread(void *raw) {
    ThreadStart start = *(ThreadStart *)raw;
    free(raw);
    start.fn(start.arg);
    return NULL;
}

int thread_start(ThreadFn fn, void *arg) {
    ThreadStart *start = malloc(sizeof(*start));
    if (!start) return 0;
    start->fn = fn;
    start->arg = arg;

    pthread_t thread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attr, 1024 * 1024);

    sigset_t all, old;
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &old);
    int rc = pthread_create(&thread, &attr, run_thread, start);
    pthread_sigmask(SIG_SETMASK, &old, NULL);
    pthread_attr_destroy(&attr);
    if (rc != 0) free(start);
    return rc == 0;
}

#endif
