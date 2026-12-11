#ifndef CO_H_
#define CO_H_

#include <stddef.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <sys/socket.h>
#include <ucontext.h>

#ifndef CORO_DEFAULT_STACK
    #define CORO_DEFAULT_STACK (256u * 1024u)
#endif
#ifndef CORO_GUARD_PAGE
    #define CORO_GUARD_PAGE    4096u
#endif
#ifndef IO_URING_QUEUE_DEPTH
    #define IO_URING_QUEUE_DEPTH 128
#endif

#ifndef CO_PUBDEF
    #ifdef __cplusplus
        #define HT_PUBDEF extern "C"
    #else
        #define CO_PUBDEF extern
    #endif
#endif

typedef enum CORO_STATE {
    CORO_NEW       = 0, // создана, ещё не запускалась 
    CORO_RUNNING   = 1, // выполняется 
    CORO_SUSPENDED = 2, // приостановлена в co_yield() 
    CORO_DEAD      = 3  // функция корутины завершилась 
} CORO_STATE_t;

typedef enum CORO_RESUME_STATUS {
    CORO_OK     =  0, // корутина завершила свою функцию 
    CORO_YIELDED = 1, // корутина вызвала co_yield(); значение через co_value()
    CORO_ERROR  = -1
} CORO_RESUME_STATUS_t;

typedef struct co_sched co_sched_t;
typedef struct co {
    ucontext_t ctx;
    ucontext_t parent;
    char *map;            // mmap (guard-страница + стек)
    size_t map_size;

    bool free_pending;
    CORO_STATE_t state;
    void* recv; // значение переданное co_resume_v() 
    void* send; // значение переданное co_yield_v() 

    co_sched_t* sched;
    bool sleeping;
    struct co *prev;
    struct co *next;

    size_t inflight;

    struct co_waiter *waiters;
    struct co *dead_next;
} co_t;

typedef void (*co_fn)(void *arg);

CO_PUBDEF co_t *co_new(co_fn fn, void *arg, size_t stack_size);
CO_PUBDEF int co_init(co_t *coro, co_fn fn, void *arg, size_t stack_size);

CO_PUBDEF void co_destroy(co_t *coro);

CO_PUBDEF co_t* co_self(void);
CO_PUBDEF void* co_resumed_value();

CO_PUBDEF CORO_STATE_t co_state(const co_t *coro);
CO_PUBDEF CORO_RESUME_STATUS_t co_resume(co_t *coro);
CO_PUBDEF CORO_RESUME_STATUS_t co_resume_v(co_t *coro, void* value);
CO_PUBDEF void* co_yielded_value(const co_t *coro);

CO_PUBDEF void co_yield(void);
CO_PUBDEF void co_yield_v(void* value);

CO_PUBDEF int co_join(co_t *coro);
CO_PUBDEF int co_join_all(co_t **coros, size_t n);
CO_PUBDEF int co_join_any(co_t **coros, size_t n);

CO_PUBDEF void co_exit(void);


CO_PUBDEF co_sched_t *co_sched_new(size_t stack_size);
CO_PUBDEF void co_sched_free(co_sched_t *sched);
CO_PUBDEF co_t *co_sched_spawn(co_sched_t *sched, co_fn fn, void *arg);
CO_PUBDEF void co_sched_run(co_sched_t *sched);
CO_PUBDEF void co_sched_stop(co_sched_t *sched);

CO_PUBDEF void co_sched_wake(co_t *coro);
CO_PUBDEF void co_sched_wake_v(co_t *coro, void* value);
CO_PUBDEF void co_sleep(co_t* coro);


CO_PUBDEF int co_read(int fd, void *buf, size_t nbytes);
CO_PUBDEF int co_write(int fd, const void *buf, size_t n);
CO_PUBDEF int co_pread(int fd, void *buf, size_t n, off_t off);
CO_PUBDEF int co_pwrite(int fd, const void *buf, size_t n, off_t off);
CO_PUBDEF int co_readv(int fd, const struct iovec *iov, int iovcnt, off_t off);
CO_PUBDEF int co_writev(int fd, const struct iovec *iov, int iovcnt, off_t off);
CO_PUBDEF int co_close(int fd);
CO_PUBDEF int co_fsync(int fd, unsigned flags);
CO_PUBDEF int co_cancel(co_t *coro);

CO_PUBDEF int co_poll(int fd, unsigned events, int timeout_ms);
CO_PUBDEF int co_sleep_ms(unsigned ms);

CO_PUBDEF int co_socket(int domain, int type, int protocol);
CO_PUBDEF int co_accept(int fd, struct sockaddr *addr, socklen_t *addrlen);
CO_PUBDEF int co_connect(int fd, const struct sockaddr *addr, socklen_t addrlen);
CO_PUBDEF int co_send(int fd, const void *buf, size_t n, int flags);
CO_PUBDEF int co_recv(int fd, void *buf, size_t n, int flags);
CO_PUBDEF int co_sendmsg(int fd, const struct msghdr *msg, unsigned flags);
CO_PUBDEF int co_recvmsg(int fd, struct msghdr *msg, unsigned flags);
CO_PUBDEF int co_shutdown(int fd, int how);

typedef struct co_mutex_waiter {
    co_t *coro;
    struct co_mutex_waiter *next;
} co_mutex_waiter_t;

typedef struct co_mutex {
    co_t *owner;
    co_mutex_waiter_t *waiters_head;
    co_mutex_waiter_t *waiters_tail;
} co_mutex_t;

CO_PUBDEF int co_mutex_lock(co_mutex_t *m);
CO_PUBDEF int co_mutex_unlock(co_mutex_t *m);
CO_PUBDEF int co_mutex_try_lock(co_mutex_t *m);

#endif