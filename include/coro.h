#ifndef CORO_H_
#define CORO_H_

#include <stddef.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <sys/socket.h>

#ifndef CORO_DEFAULT_STACK
    #define CORO_DEFAULT_STACK (256u * 1024u)
#endif
#ifndef CORO_GUARD_PAGE
    #define CORO_GUARD_PAGE    4096u
#endif
#ifndef IO_URING_QUEUE_DEPTH
    #define IO_URING_QUEUE_DEPTH 128
#endif
typedef enum CORO_STATE {
    CORO_NEW       = 0, // создана, ещё не запускалась 
    CORO_RUNNING   = 1, // выполняется 
    CORO_SUSPENDED = 2, // приостановлена в coro_yield() 
    CORO_DEAD      = 3  // функция корутины завершилась 
} CORO_STATE_t;

typedef enum CORO_RESUME_STATUS {
    CORO_OK     =  0, // корутина завершила свою функцию 
    CORO_YIELDED = 1, // корутина вызвала coro_yield(); значение через coro_value()
    CORO_ERROR  = -1  // ошибка
} CORO_RESUME_STATUS_t;

typedef struct coro coro_t;
typedef void (*coro_fn)(void *arg);

coro_t *coro_new(coro_fn fn, void *arg, size_t stack_size);

void coro_free(coro_t *coro);

coro_t* coro_self(void);

void* coro_resumed_value();

void* coro_yielded_value(const coro_t *coro);

CORO_STATE_t coro_state(const coro_t *coro);

CORO_RESUME_STATUS_t coro_resume(coro_t *coro);

CORO_RESUME_STATUS_t coro_resume_v(coro_t *coro, void* value);

void coro_yield(void);

void coro_yield_v(void* value);

void coro_exit(void);

typedef struct coro_sched coro_sched_t;

coro_sched_t *coro_sched_new(size_t stack_size);

void coro_sched_free(coro_sched_t *sched);

coro_t *coro_spawn(coro_sched_t *sched, coro_fn fn, void *arg);

void coro_sched_run(coro_sched_t *sched);

void coro_wake(coro_t *coro);

void coro_wake_v(coro_t *coro, void* value);

void coro_sleep(coro_t* coro);

// asyncio

int async_read(int fd, void *buf, size_t nbytes);

int async_write(int fd, const void *buf, size_t n);

void coro_sched_stop(coro_sched_t *sched);

int coro_join(coro_t *coro);

int coro_join_all(coro_t **coros, size_t n);

int coro_join_any(coro_t **coros, size_t n);

int async_pread(int fd, void *buf, size_t n, off_t off);

int async_pwrite(int fd, const void *buf, size_t n, off_t off);

int async_readv(int fd, const struct iovec *iov, int iovcnt, off_t off);

int async_writev(int fd, const struct iovec *iov, int iovcnt, off_t off);

int async_close(int fd);

int async_fsync(int fd, unsigned flags);

int async_sleep_ms(unsigned ms);

int async_poll(int fd, unsigned events, int timeout_ms);

int async_cancel(coro_t *coro);

int async_socket(int domain, int type, int protocol);

int async_accept(int fd, struct sockaddr *addr, socklen_t *addrlen);

int async_connect(int fd, const struct sockaddr *addr, socklen_t addrlen);

int async_send(int fd, const void *buf, size_t n, int flags);

int async_recv(int fd, void *buf, size_t n, int flags);

int async_sendmsg(int fd, const struct msghdr *msg, unsigned flags);

int async_recvmsg(int fd, struct msghdr *msg, unsigned flags);

int async_shutdown(int fd, int how);

typedef struct coro_mutex_waiter {
    coro_t *coro;
    struct coro_mutex_waiter *next;
} coro_mutex_waiter_t;

typedef struct coro_mutex {
    coro_t *owner;
    coro_mutex_waiter_t *waiters_head;
    coro_mutex_waiter_t *waiters_tail;
} coro_mutex_t;

coro_mutex_t *coro_mutex_new(void);

void coro_mutex_free(coro_mutex_t *m);

int coro_mutex_lock(coro_mutex_t *m);

int coro_mutex_unlock(coro_mutex_t *m);

int coro_mutex_try_lock(coro_mutex_t *m);

#endif