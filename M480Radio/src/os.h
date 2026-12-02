/* os.h - 엔진이 쓰는 최소한의 OS 기능 (Windows CE / Win32 / 리눅스 시험용) */
#ifndef M480R_OS_H
#define M480R_OS_H

#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
typedef CRITICAL_SECTION os_mutex;
#define os_mutex_init(m)   InitializeCriticalSection(m)
#define os_mutex_free(m)   DeleteCriticalSection(m)
#define os_lock(m)         EnterCriticalSection(m)
#define os_unlock(m)       LeaveCriticalSection(m)
static __inline unsigned long os_ms(void) { return (unsigned long)GetTickCount(); }
static __inline void os_sleep(int ms) { Sleep((DWORD)ms); }
typedef HANDLE os_thread;
typedef DWORD (WINAPI *os_thread_fn)(LPVOID);
#define OS_THREAD_FN(name) DWORD WINAPI name(LPVOID arg)
#define OS_THREAD_RET return 0
static __inline os_thread os_thread_start(os_thread_fn fn, void *arg)
{
#ifdef _WIN32_WCE
    return CreateThread(NULL, 0x20000, fn, arg, 0x00010000 /* STACK_SIZE_PARAM_IS_A_RESERVATION */, NULL);
#else
    return CreateThread(NULL, 0x20000, fn, arg, 0, NULL);
#endif
}
static __inline void os_thread_join(os_thread t) { if (t) { WaitForSingleObject(t, 8000); CloseHandle(t); } }
#define snprintf_ _snprintf
#else
#include <pthread.h>
#include <time.h>
#include <unistd.h>
typedef pthread_mutex_t os_mutex;
#define os_mutex_init(m)   pthread_mutex_init(m, NULL)
#define os_mutex_free(m)   pthread_mutex_destroy(m)
#define os_lock(m)         pthread_mutex_lock(m)
#define os_unlock(m)       pthread_mutex_unlock(m)
static inline unsigned long os_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}
static inline void os_sleep(int ms) { usleep((useconds_t)ms * 1000); }
typedef pthread_t os_thread;
typedef void *(*os_thread_fn)(void *);
#define OS_THREAD_FN(name) void *name(void *arg)
#define OS_THREAD_RET return NULL
static inline os_thread os_thread_start(os_thread_fn fn, void *arg)
{
    pthread_t t;
    if (pthread_create(&t, NULL, fn, arg)) return 0;
    return t;
}
static inline void os_thread_join(os_thread t) { if (t) pthread_join(t, NULL); }
#include <stdio.h>
#define snprintf_ snprintf
#endif

/* 늘어나는 바이트 버퍼 */
typedef struct { unsigned char *p; int len, cap; } RBuf;

static __inline int rb_reserve(RBuf *b, int extra)
{
    if (b->len + extra + 1 > b->cap) {
        int nc = b->cap ? b->cap : 4096;
        unsigned char *np;
        while (nc < b->len + extra + 1) nc *= 2;
        np = (unsigned char *)realloc(b->p, (size_t)nc);
        if (!np) return 0;
        b->p = np;
        b->cap = nc;
    }
    return 1;
}
static __inline int rb_add(RBuf *b, const void *d, int n)
{
    if (n <= 0) return 1;
    if (!rb_reserve(b, n)) return 0;
    memcpy(b->p + b->len, d, (size_t)n);
    b->len += n;
    b->p[b->len] = 0;
    return 1;
}
static __inline void rb_clear(RBuf *b) { b->len = 0; if (b->p) b->p[0] = 0; }
static __inline void rb_free(RBuf *b) { free(b->p); b->p = NULL; b->len = b->cap = 0; }

#endif
