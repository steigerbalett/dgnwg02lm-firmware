#pragma once
#include <stdint.h>
typedef void *os_thread_arg_t;
#ifdef HOST_THREADS	/* sim_ha.c: echte Threads */
#include <pthread.h>
#include <semaphore.h>
typedef int os_thread_t; typedef pthread_mutex_t os_mutex_t; typedef sem_t os_semaphore_t;
#else
typedef int os_thread_t; typedef int os_mutex_t; typedef int os_semaphore_t;
#endif
typedef struct { int x; } os_thread_stack_t;
#define os_thread_stack_define(n, s) os_thread_stack_t n
#define OS_PRIO_1 3
#define OS_PRIO_2 2
#define OS_PRIO_3 1
#define OS_PRIO_4 0
#define OS_WAIT_FOREVER 0xffffffff
#define OS_MUTEX_INHERIT 1
unsigned long host_ms(void);
#define os_ticks_get() host_ms()
static inline unsigned long os_ticks_to_msec(unsigned long t) { return t; }
static inline unsigned long os_msec_to_ticks(unsigned long t) { return t; }
void os_thread_sleep(unsigned long t);
int os_thread_create(os_thread_t *t, const char *n, void (*f)(os_thread_arg_t), void *a, os_thread_stack_t *s, int p);
#ifdef HOST_THREADS
static inline int os_mutex_get(os_mutex_t *m, unsigned long w) { return pthread_mutex_lock(m); }
static inline int os_mutex_create(os_mutex_t *m, const char *n, int f) { return pthread_mutex_init(m, 0); }
static inline int os_mutex_put(os_mutex_t *m) { return pthread_mutex_unlock(m); }
#else
static inline int os_mutex_get(os_mutex_t *m, unsigned long w) { return 0; }
static inline int os_mutex_create(os_mutex_t *m, const char *n, int f) { return 0; }
static inline int os_mutex_put(os_mutex_t *m) { return 0; }
#endif
#include <stdlib.h>
#define os_mem_alloc malloc
#define os_mem_free free
static inline void os_thread_self_complete(void *x) {}
static inline int os_get_free_size(void) { return 54321; }
#define OS_NO_WAIT 0
int os_semaphore_create(os_semaphore_t *s, const char *n);
int os_semaphore_get(os_semaphore_t *s, unsigned long w);
int os_semaphore_put(os_semaphore_t *s);
