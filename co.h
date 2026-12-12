#ifndef CO_H_
#define CO_H_

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <stddef.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <sys/socket.h>
#include <ucontext.h>
#include <stdbool.h>
#include <linux/io_uring.h>

#ifndef CORO_DEFAULT_STACK
    #define CORO_DEFAULT_STACK (256u * 1024u)
#endif
#ifndef CORO_DEFAULT_GUARD_PAGE
    #define CORO_DEFAULT_GUARD_PAGE    4096u
#endif
#ifndef IO_URING_DEFAULT_QUEUE_DEPTH
    #define IO_URING_DEFAULT_QUEUE_DEPTH 256
#endif

#ifndef CO_PUBDEF
    #ifdef __cplusplus
        #define CO_PUBDEF extern "C"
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
    size_t joiners;
} co_t;

typedef struct co_io_uring {
    unsigned *sring_tail,
             *sring_mask,
             *sring_array,
             *cring_head,
             *cring_tail,
             *cring_mask;

    struct io_uring_sqe *sqes;
    struct io_uring_cqe *cqes;
    int ring_fd;

    void *sq_ptr;
    size_t sring_sz;
    void *cq_ptr;
    size_t cring_sz;
    size_t sqes_sz;
} co_io_uring_t;

typedef struct queue {
    co_t *head;
    co_t *tail;
} queue_t;

typedef struct co_sched {
    size_t stack_size;
    size_t guard_page;
    co_io_uring_t io_uring;
    queue_t runing;
    queue_t sleeping;
    size_t co_count;
    size_t io_inflight;
    co_t* io_loop;
    bool stop;
} co_sched_t;

typedef void (*co_fn)(void *arg);

struct co_init_opt {
    size_t stack_size;
    size_t guard_page;
};

CO_PUBDEF int co_init_(co_t *coro, co_fn fn, void *arg, struct co_init_opt opt);

#define co_init(coro, fn, arg, ...) \
    co_init_((coro), (fn), (arg), (struct co_init_opt){__VA_ARGS__})

CO_PUBDEF void co_destroy(co_t *coro);

CO_PUBDEF co_t* co_self(void);
CO_PUBDEF void* co_resumed_value(void);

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


struct co_sched_init_args {
    size_t io_uring_queue_depth;
    size_t stack_size;
    size_t guard_page;
};

CO_PUBDEF int co_sched_init_(co_sched_t *sched, struct co_sched_init_args opt);

#define co_sched_init(sched, ...) \
    co_sched_init_((sched), (struct co_sched_init_args){__VA_ARGS__})

CO_PUBDEF void co_sched_free(co_sched_t *sched);
CO_PUBDEF co_t *co_sched_spawn(co_sched_t *sched, co_fn fn, void *arg);
CO_PUBDEF void co_sched_run(co_sched_t *sched);
CO_PUBDEF void co_sched_stop(co_sched_t *sched);

CO_PUBDEF void co_sched_wake(co_t *coro);
CO_PUBDEF void co_sched_wake_v(co_t *coro, void* value);
CO_PUBDEF void co_suspend(co_t* coro);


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

#ifdef CO_IMPLEMENTATION

#include <unistd.h>

#include <stdlib.h>
#include <stdio.h>
#include <sys/mman.h>

#include <errno.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>

#include <linux/io_uring.h>
#include <linux/time_types.h>

static _Thread_local co_t* co_current = NULL;

static void co_trampoline(co_t *coro, co_fn fn, void* arg) {
    co_current = coro;
    fn(arg);
    co_exit();
}

static void sleeping_remove(co_sched_t* sched, co_t* coro);
static void co_reap(co_t *coro);
static void co_sched_wake_joiners(co_t *coro);

static void co_free_mem(co_t *coro) {
    if (coro->sched && coro->sleeping)
        sleeping_remove(coro->sched, coro);
    if (coro->map) { munmap(coro->map, coro->map_size); coro->map = NULL; coro->map_size = 0; }
}

CO_PUBDEF int co_init_(co_t *coro, co_fn fn, void *arg, struct co_init_opt opt) {
    if (!coro) return -1;
    memset(coro, 0, sizeof(*coro)); 

    if (!opt.stack_size) opt.stack_size = CORO_DEFAULT_STACK;
    if(!opt.guard_page) opt.guard_page = CORO_DEFAULT_GUARD_PAGE;
    opt.stack_size = (opt.stack_size + 4095) & ~(size_t)4095;
    opt.guard_page = (opt.guard_page + 4095) & ~(size_t)4095;

    size_t map_size = opt.stack_size + opt.guard_page;

    char *base = mmap(NULL, map_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    if (base == MAP_FAILED) {
        return -1;
    }

    coro->map = base;
    coro->map_size = map_size;
    coro->state = CORO_NEW;

    // guard page под стеком
    if(mprotect(base, opt.guard_page, PROT_NONE)==-1) {
        co_free_mem(coro);
        return -1;
    }

    if (getcontext(&coro->ctx) == -1) {
        co_free_mem(coro);
        return -1;
    }

    coro->ctx.uc_stack.ss_sp = base + opt.guard_page;
    coro->ctx.uc_stack.ss_size = opt.stack_size;
    coro->ctx.uc_link = NULL; 
    makecontext(&coro->ctx, (void (*)(void))co_trampoline, 3, coro, fn, arg);
    return 0;
}

CO_PUBDEF void co_destroy(co_t *coro) {
    if (!coro) return;
    if (co_current == coro) {
        coro->free_pending = true;
        return;
    }
    co_free_mem(coro);
}

CO_PUBDEF co_t* co_self(void) {
    return co_current;
}

CO_PUBDEF CORO_STATE_t co_state(const co_t *coro) { return coro->state; }

CO_PUBDEF void* co_resumed_value(void) {
    if (!co_current) {
        fprintf(stderr, "coro: co_collect_resumed_value() call outside of coroutine\n");
        abort();
    }
    return co_current->recv;
}

CO_PUBDEF void* co_yielded_value(const co_t *coro) { return coro->send; }


CO_PUBDEF CORO_RESUME_STATUS_t co_resume(co_t *coro) { return co_resume_v(coro, NULL); }

CO_PUBDEF CORO_RESUME_STATUS_t co_resume_v(co_t *coro, void* value) {
    if (!coro || coro->state == CORO_DEAD || coro->state == CORO_RUNNING) return CORO_ERROR;

    coro->state = CORO_RUNNING;
    co_t* bu_current = co_current;
    co_current = coro;
    coro->recv = value;

    if (swapcontext(&coro->parent, &coro->ctx) == -1) {
        coro->state = CORO_DEAD;
        co_current = bu_current;
        co_reap(coro);
        return CORO_ERROR;
    }
    co_current = bu_current;

    if (coro->free_pending) {
        if (coro->inflight == 0)
            co_reap(coro);
        return CORO_OK;
    }
    return coro->state == CORO_DEAD ? CORO_OK : CORO_YIELDED;
}

CO_PUBDEF void co_yield(void) { co_yield_v(NULL); }

CO_PUBDEF void co_yield_v(void* value) {
    co_t *coro = co_current;
    if (!coro) {
        fprintf(stderr, "coro: co_yield() call outside of coroutine\n");
        abort();
    }

    coro->send = value;
    coro->state = CORO_SUSPENDED;
    co_current = NULL;
    if (swapcontext(&coro->ctx, &coro->parent) == -1) abort();
}

CO_PUBDEF void co_exit(void) {
    co_t* coro = co_current;
    if (!coro) {
        fprintf(stderr, "coro: co_exit() call outside of coroutine\n");
        abort();
    }
    coro->state = CORO_DEAD;
    co_sched_wake_joiners(coro);
    co_destroy(coro);
    co_current = NULL;
    swapcontext(&coro->ctx, &coro->parent);
}

static int setup_uring(co_io_uring_t* ring, size_t io_uring_queue_depth);
static void co_io_uring_loop(void* arg);

static void qpush(co_sched_t* sched, co_t* coro) {
    if (!sched || !coro) return;

    coro->next = NULL;
    if (sched->runing.tail)
        sched->runing.tail->next = coro;
    else
        sched->runing.head = coro;

    sched->runing.tail = coro;
}

static co_t* qpop(co_sched_t* sched) {
    if (!sched || !sched->runing.head) return NULL;

    co_t* coro = sched->runing.head;
    sched->runing.head = coro->next;
    if (!sched->runing.head) sched->runing.tail = NULL;
    coro->next = NULL;
    return coro;
}

static void sleeping_remove(co_sched_t* sched, co_t* coro) {
    if (!sched || !coro || !coro->sleeping) return;
    if (coro->prev)
        coro->prev->next = coro->next;
    else
        sched->sleeping.head = coro->next;

    if (coro->next)
        coro->next->prev = coro->prev;
    else
        sched->sleeping.tail = coro->prev;

    coro->prev = coro->next = NULL;
    coro->sleeping = false;
}

static co_t* sleeping_pop(co_sched_t* sched) {
    co_t *coro = sched->sleeping.head;
    if (coro) sleeping_remove(sched, coro);
    return coro;
}

static void io_uring_close(co_io_uring_t *ring) {
    if (!ring) return;
    if (ring->ring_fd >= 0) close(ring->ring_fd);
    void *sq = ring->sq_ptr;
    void *cq = ring->cq_ptr;
    if (sq) munmap(sq, ring->sring_sz);
    if (cq && cq != sq) munmap(cq, ring->cring_sz);
    if (ring->sqes) munmap(ring->sqes, ring->sqes_sz);
    ring->ring_fd = -1;
    ring->sq_ptr = ring->cq_ptr = NULL;
    ring->sqes = NULL;
    ring->sring_sz = ring->cring_sz = ring->sqes_sz = 0;
}

CO_PUBDEF int co_sched_init_(co_sched_t *sched, struct co_sched_init_args opt) {
    if (!sched) return -1;
    memset(sched, 0, sizeof(*sched));
    sched->stack_size = opt.stack_size ? opt.stack_size : CORO_DEFAULT_STACK;
    sched->guard_page = opt.guard_page ? opt.guard_page : CORO_DEFAULT_GUARD_PAGE;
    if(opt.io_uring_queue_depth==0) opt.io_uring_queue_depth = IO_URING_DEFAULT_QUEUE_DEPTH;
    if (setup_uring(&sched->io_uring, opt.io_uring_queue_depth) != 0) {
        io_uring_close(&sched->io_uring);
        return -1;
    }

    co_t* loop = co_sched_spawn(sched, co_io_uring_loop, NULL);
    if (!loop) {
        io_uring_close(&sched->io_uring);
        return -1;
    }
    sched->io_loop = loop;
    sched->co_count--;
    return 0;
}

CO_PUBDEF void co_sched_free(co_sched_t *sched) {
    if (!sched) return;

    co_t* coro;
    while ((coro = qpop(sched))) { co_free_mem(coro); free(coro); }
    while ((coro = sleeping_pop(sched))) { co_free_mem(coro); free(coro); }

    io_uring_close(&sched->io_uring);
}

CO_PUBDEF co_t *co_sched_spawn(co_sched_t *sched, co_fn fn, void *arg) {
    if (!sched) return NULL;
    co_t *coro = calloc(1, sizeof(*coro));
    int r = co_init(coro, fn, arg, .stack_size=sched->stack_size, .guard_page=sched->guard_page);
    if (r!=0) {
        free(coro);
        return NULL;
    } 
    coro->sched=sched;

    sched->co_count++;
    qpush(sched, coro);

    return coro;
}

CO_PUBDEF void co_sched_run(co_sched_t *sched) {
    if (!sched) return;
    co_t* coro;
    while (!sched->stop && (coro = qpop(sched))) {
        CORO_RESUME_STATUS_t status = co_resume_v(coro, coro->recv);

        if (status == CORO_YIELDED) {
            if (!coro->sleeping)
                qpush(sched, coro);
        } else if (status == CORO_OK) {
            if (coro != sched->io_loop && sched->co_count > 0)
                sched->co_count--;
        }
    }
}

CO_PUBDEF void co_sched_wake(co_t *coro) { co_sched_wake_v(coro, NULL); }

CO_PUBDEF void co_sched_wake_v(co_t *coro, void* value) {
    if (!coro || !coro->sched || !coro->sleeping) return;
    sleeping_remove(coro->sched, coro);
    coro->recv = value;
    qpush(coro->sched, coro);
}

CO_PUBDEF void co_suspend(co_t* coro) {
    if (coro->sleeping || coro->sched==NULL) return;
    coro->next = NULL;
    coro->prev = coro->sched->sleeping.tail;
    if (coro->sched->sleeping.tail)
        coro->sched->sleeping.tail->next = coro;
    else
        coro->sched->sleeping.head = coro;
    coro->sched->sleeping.tail = coro;

    coro->sleeping = true;
    co_yield();
}

#define io_uring_smp_store_release(p, v) \
    atomic_store_explicit((_Atomic unsigned *)(p), (v), memory_order_release)

#define io_uring_smp_load_acquire(p) \
    atomic_load_explicit((_Atomic unsigned *)(p), memory_order_acquire)

static int io_uring_setup(unsigned entries, struct io_uring_params *p) {
    int ret = syscall(__NR_io_uring_setup, entries, p);
    return (ret < 0) ? -errno : ret;
}

static int io_uring_enter(int ring_fd, unsigned int to_submit, unsigned int min_complete, unsigned int flags) {
    int ret = syscall(__NR_io_uring_enter, ring_fd, to_submit, min_complete, flags, NULL, 0);
    return (ret < 0) ? -errno : ret;
}

static int co_submit(struct io_uring_sqe sqe) {
    co_io_uring_t* ring = &co_current->sched->io_uring;

    unsigned tail = *ring->sring_tail;
    unsigned index = tail & *ring->sring_mask;

    sqe.user_data = (__u64)co_current;

    ring->sqes[index] = sqe;
    ring->sring_array[index] = index;
    tail++;

    io_uring_smp_store_release(ring->sring_tail, tail);

    /* учитываем запрос до enter: CQE может прийти сразу */
    co_current->inflight++;
    co_current->sched->io_inflight++;

    int ret = io_uring_enter(ring->ring_fd, 1, 0, 0);
    if (ret < 0) {
        if (co_current->inflight > 0) co_current->inflight--;
        if (co_current->sched->io_inflight > 0) co_current->sched->io_inflight--;
        perror("io_uring_enter");
        return -1;
    }

    return ret;
}

static int setup_uring(co_io_uring_t* ring, size_t io_uring_queue_depth) {
    struct io_uring_params p;
    void *sq_ptr, *cq_ptr;

    ring->ring_fd = -1;

    /* See io_uring_setup(2) for io_uring_params.flags you can set */
    memset(&p, 0, sizeof(p));
    ring->ring_fd = io_uring_setup(io_uring_queue_depth, &p);
    if (ring->ring_fd < 0) {
        perror("io_uring_setup");
        return 1;
    }

    /*
    * io_uring communication happens via 2 shared kernel-user space ring
    * buffers, which can be jointly mapped with a single mmap() call in
    * kernels >= 5.4.
    */

    ring->sring_sz = p.sq_off.array + p.sq_entries * sizeof(unsigned);
    ring->cring_sz = p.cq_off.cqes + p.cq_entries * sizeof(struct io_uring_cqe);

    /* Rather than check for kernel version, the recommended way is to
    * check the features field of the io_uring_params structure, which is a
    * bitmask. If IORING_FEAT_SINGLE_MMAP is set, we can do away with the
    * second mmap() call to map in the completion ring separately.
    */
    if (p.features & IORING_FEAT_SINGLE_MMAP) {
        if (ring->cring_sz > ring->sring_sz) ring->sring_sz = ring->cring_sz;
        ring->cring_sz = ring->sring_sz;
    }

    ring->sqes_sz = p.sq_entries * sizeof(struct io_uring_sqe);

    /* Map in the submission and completion queue ring buffers.
    *  Kernels < 5.4 only map in the submission queue, though.
    */
    sq_ptr = mmap(0, ring->sring_sz, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_POPULATE, ring->ring_fd, IORING_OFF_SQ_RING);
    if (sq_ptr == MAP_FAILED) {
        perror("mmap");
        return 1;
    }
    ring->sq_ptr = sq_ptr;

    if (p.features & IORING_FEAT_SINGLE_MMAP) {
        cq_ptr = sq_ptr;
    } else {
        /* Map in the completion queue ring buffer in older kernels separately */
        cq_ptr = mmap(0, ring->cring_sz, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_POPULATE, ring->ring_fd, IORING_OFF_CQ_RING);
        if (cq_ptr == MAP_FAILED) {
            perror("mmap");
            return 1;
        }
    }
    ring->cq_ptr = cq_ptr;

    /* Save useful fields for later easy reference */
    ring->sring_tail = sq_ptr + p.sq_off.tail;
    ring->sring_mask = sq_ptr + p.sq_off.ring_mask;
    ring->sring_array = sq_ptr + p.sq_off.array;

    /* Map in the submission queue entries array */
    ring->sqes = mmap(0, ring->sqes_sz, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_POPULATE, ring->ring_fd, IORING_OFF_SQES);
    if (ring->sqes == MAP_FAILED) {
        ring->sqes = NULL;
        perror("mmap");
        return 1;
    }

    /* Save useful fields for later easy reference */
    ring->cring_head = cq_ptr + p.cq_off.head;
    ring->cring_tail = cq_ptr + p.cq_off.tail;
    ring->cring_mask = cq_ptr + p.cq_off.ring_mask;
    ring->cqes = cq_ptr + p.cq_off.cqes;

    return 0;
}

static int read_from_cq(struct io_uring_cqe* cqe) {
    co_io_uring_t* ring = &co_current->sched->io_uring;
    
    /* Read barrier */
    unsigned head = io_uring_smp_load_acquire(ring->cring_head);
    /*
    * Remember, this is a ring buffer. If head == tail, it means that the
    * buffer is empty.
    * */
    if (head == *ring->cring_tail) return -1;

    /* Get the entry */
    *cqe = ring->cqes[head & (*ring->cring_mask)];
    head++;

    /* Write barrier so that update to the head are made visible */
    io_uring_smp_store_release(ring->cring_head, head);

    return 0;
}

static void co_io_uring_loop(void* arg) {
    (void)arg;
    co_sched_t* sched = co_current->sched;
    struct io_uring_cqe cqe = {0};

    while (!sched->stop && (sched->co_count || sched->io_inflight)) {
        while (read_from_cq(&cqe) == 0) {
            co_t* coro = (co_t*)cqe.user_data;
            if (!coro) continue;

            if (coro->inflight > 0) coro->inflight--;
            if (sched->io_inflight > 0) sched->io_inflight--;

            if (coro->state == CORO_DEAD) {
                if (coro->free_pending && coro->inflight == 0)
                    co_reap(coro);
                continue;
            }

            co_sched_wake_v(coro, (void*)(intptr_t)cqe.res);
        }

        if (!sched->runing.head) {
            if (sched->io_inflight == 0) break;

            int rc;
            do {
                rc = io_uring_enter(sched->io_uring.ring_fd, 0, 1, IORING_ENTER_GETEVENTS);
            } while (rc == -EINTR && !sched->stop);

            if (rc < 0 && rc != -EINTR) {
                perror("io_uring_enter");
                break;
            }
            continue;
        }

        co_yield();
    }
}

typedef struct co_waiter {
    co_t *coro;
    co_t *target;
    bool done;
    struct co_waiter *next;
} co_waiter_t;

static void co_reap(co_t *coro) {
    if (!coro->sched) {
        co_free_mem(coro);
        return;
    }
    if (coro->sleeping)
        sleeping_remove(coro->sched, coro);
    if (coro->map) {
        munmap(coro->map, coro->map_size);
        coro->map = NULL;
        coro->map_size = 0;
    }
    if (coro->joiners == 0)
        free(coro);
}

static void co_join_consume(co_t *target) {
    if (--target->joiners == 0 && target->state == CORO_DEAD && target->sched)
        free(target);
}

static void co_sched_wake_joiners(co_t *coro) {
    co_waiter_t *w = coro->waiters;
    coro->waiters = NULL;
    while (w) {
        co_waiter_t *next = w->next;
        w->next = NULL;
        w->done = true;
        co_sched_wake(w->coro);
        w = next;
    }
}

CO_PUBDEF void co_sched_stop(co_sched_t *sched) {
    if (sched) sched->stop = true;
}

CO_PUBDEF int co_join(co_t *target) {
    if (!co_current || !target || target == co_current || !co_current->sched) return -EINVAL;
    if (target->state == CORO_DEAD) return 0;

    co_waiter_t w = {
        .coro = co_current,
        .target = target,
        .done = false,
        .next = target->waiters
    };
    target->waiters = &w;
    target->joiners++;

    co_suspend(co_current);
    co_join_consume(target);
    return 0;
}

CO_PUBDEF int co_join_all(co_t **coros, size_t n) {
    if (!co_current || (!coros && n > 0) || !co_current->sched) return -EINVAL;
    for (size_t i = 0; i < n; i++)
        if (!coros[i] || coros[i] == co_current) return -EINVAL;

    co_waiter_t *nodes = calloc(n, sizeof(*nodes));
    if (!nodes) return -ENOMEM;

    for (size_t i = 0; i < n; i++) {
        nodes[i].coro = co_current;
        nodes[i].target = coros[i];
        nodes[i].done = false;
        nodes[i].next = NULL;
        if (coros[i]->state == CORO_DEAD) {
            nodes[i].done = true;
            nodes[i].target = NULL;
            continue;
        }
        nodes[i].next = coros[i]->waiters;
        coros[i]->waiters = &nodes[i];
        coros[i]->joiners++;
    }

    for (size_t i = 0; i < n; i++)
        while (!nodes[i].done) co_suspend(co_current);

    for (size_t i = 0; i < n; i++) {
        if (!nodes[i].target) continue;
        if (!nodes[i].done) {
            co_waiter_t **pp = &nodes[i].target->waiters;
            while (*pp) {
                if (*pp == &nodes[i]) { *pp = nodes[i].next; break; }
                pp = &(*pp)->next;
            }
        }
        co_join_consume(nodes[i].target);
    }

    free(nodes);
    return 0;
}

CO_PUBDEF int co_join_any(co_t **coros, size_t n) {
    if (!co_current || !coros || n == 0 || !co_current->sched) return -EINVAL;

    co_waiter_t *nodes = calloc(n, sizeof(*nodes));
    if (!nodes) return -ENOMEM;

    int found = -1;
    for (size_t i = 0; i < n; i++) {
        nodes[i].coro = co_current;
        nodes[i].target = coros[i];
        nodes[i].done = false;
        nodes[i].next = NULL;

        co_t *t = coros[i];
        if (!t || t == co_current || t->state == CORO_DEAD) {
            nodes[i].done = true;
            nodes[i].target = NULL;
            if (found < 0) found = (int)i;
            continue;
        }
        nodes[i].next = t->waiters;
        t->waiters = &nodes[i];
        t->joiners++;
    }

    if (found < 0) {
        co_suspend(co_current);
        for (size_t i = 0; i < n; i++) {
            if (nodes[i].done) {
                found = (int)i;
                break;
            }
        }
    }

    for (size_t i = 0; i < n; i++) {
        if (!nodes[i].target) continue;
        if (!nodes[i].done) {
            co_waiter_t **pp = &nodes[i].target->waiters;
            while (*pp) {
                if (*pp == &nodes[i]) {
                    *pp = nodes[i].next;
                    break;
                }
                pp = &(*pp)->next;
            }
        }
        co_join_consume(nodes[i].target);
    }

    free(nodes);
    return found;
}

static int co_io_wait(struct io_uring_sqe sqe) {
    int rc = co_submit(sqe);
    if (rc < 0) return rc;
    co_suspend(co_current);
    return (int)(intptr_t)co_resumed_value();
}

CO_PUBDEF int co_read(int fd, void *buf, size_t nbytes) {
    if(!co_current || !co_current->sched) return -1;
    struct io_uring_sqe sqe = {0};
    sqe.opcode = IORING_OP_READ;
    sqe.fd = fd;
    sqe.addr = (unsigned long)buf;
    sqe.len = nbytes;
    sqe.off = (__u64)-1;
    return co_io_wait(sqe);
}

CO_PUBDEF int co_write(int fd, const void *buf, size_t n) {
    if(!co_current || !co_current->sched) return -1;
    struct io_uring_sqe sqe = {0};
    sqe.opcode = IORING_OP_WRITE;
    sqe.fd = fd;
    sqe.addr = (unsigned long)buf;
    sqe.len = n;
    sqe.off = (__u64)-1;
    return co_io_wait(sqe);
}

CO_PUBDEF int co_pread(int fd, void *buf, size_t n, off_t off) {
    if(!co_current || !co_current->sched) return -1;
    struct io_uring_sqe sqe = {0};
    sqe.opcode = IORING_OP_READ;
    sqe.fd = fd;
    sqe.addr = (unsigned long)buf;
    sqe.len = n;
    sqe.off = off;
    return co_io_wait(sqe);
}

CO_PUBDEF int co_pwrite(int fd, const void *buf, size_t n, off_t off) {
    if(!co_current || !co_current->sched) return -1;
    struct io_uring_sqe sqe = {0};
    sqe.opcode = IORING_OP_WRITE;
    sqe.fd = fd;
    sqe.addr = (unsigned long)buf;
    sqe.len = n;
    sqe.off = off;
    return co_io_wait(sqe);
}

CO_PUBDEF int co_readv(int fd, const struct iovec *iov, int iovcnt, off_t off) {
    if(!co_current || !co_current->sched) return -1;
    struct io_uring_sqe sqe = {0};
    sqe.opcode = IORING_OP_READV;
    sqe.fd = fd;
    sqe.addr = (unsigned long)iov;
    sqe.len = iovcnt;
    sqe.off = off;
    return co_io_wait(sqe);
}

CO_PUBDEF int co_writev(int fd, const struct iovec *iov, int iovcnt, off_t off) {
    if(!co_current || !co_current->sched) return -1;
    struct io_uring_sqe sqe = {0};
    sqe.opcode = IORING_OP_WRITEV;
    sqe.fd = fd;
    sqe.addr = (unsigned long)iov;
    sqe.len = iovcnt;
    sqe.off = off;
    return co_io_wait(sqe);
}

CO_PUBDEF int co_close(int fd) {
    if(!co_current || !co_current->sched) return -1;
    struct io_uring_sqe sqe = {0};
    sqe.opcode = IORING_OP_CLOSE;
    sqe.fd = fd;
    return co_io_wait(sqe);
}

CO_PUBDEF int co_fsync(int fd, unsigned flags) {
    if(!co_current || !co_current->sched) return -1;
    struct io_uring_sqe sqe = {0};
    sqe.opcode = IORING_OP_FSYNC;
    sqe.fd = fd;
    sqe.fsync_flags = flags;
    return co_io_wait(sqe);
}

static int co_submit_untracked(struct io_uring_sqe sqe) {
    co_io_uring_t* ring = &co_current->sched->io_uring;

    unsigned tail = *ring->sring_tail;
    unsigned index = tail & *ring->sring_mask;

    sqe.user_data = 0;
    ring->sqes[index] = sqe;
    ring->sring_array[index] = index;
    tail++;

    io_uring_smp_store_release(ring->sring_tail, tail);

    int ret = io_uring_enter(ring->ring_fd, 1, 0, 0);
    if (ret < 0) {
        perror("io_uring_enter");
        return -1;
    }
    return ret;
}

static int co_submit_pair(struct io_uring_sqe a, struct io_uring_sqe b) {
    co_io_uring_t* ring = &co_current->sched->io_uring;

    unsigned tail = *ring->sring_tail;
    unsigned i0 = tail & *ring->sring_mask;
    unsigned i1 = (tail + 1) & *ring->sring_mask;

    ring->sqes[i0] = a;
    ring->sqes[i1] = b;
    ring->sring_array[i0] = i0;
    ring->sring_array[i1] = i1;

    io_uring_smp_store_release(ring->sring_tail, tail + 2);

    int ret = io_uring_enter(ring->ring_fd, 2, 0, 0);
    if (ret < 0) {
        perror("io_uring_enter");
        return -1;
    }
    return ret;
}

CO_PUBDEF int co_sleep_ms(unsigned ms) {
    if(!co_current || !co_current->sched) return -1;
    struct __kernel_timespec ts = {
        .tv_sec = (__s64)(ms / 1000),
        .tv_nsec = (__s64)(ms % 1000) * 1000000
    };
    struct io_uring_sqe sqe = {0};
    sqe.opcode = IORING_OP_TIMEOUT;
    sqe.fd = -1;
    sqe.addr = (unsigned long)&ts;
    sqe.len = 1;
    int rc = co_io_wait(sqe);
    if (rc == -ETIME || rc == 0) return 0;
    return rc;
}

CO_PUBDEF int co_poll(int fd, unsigned events, int timeout_ms) {
    if(!co_current || !co_current->sched) return -1;
    struct io_uring_sqe poll = {0};
    poll.opcode = IORING_OP_POLL_ADD;
    poll.fd = fd;
    poll.poll32_events = events;

    if (timeout_ms < 0)
        return co_io_wait(poll);

    struct __kernel_timespec ts = {
        .tv_sec = (__s64)(timeout_ms / 1000),
        .tv_nsec = (__s64)(timeout_ms % 1000) * 1000000
    };

    poll.flags = IOSQE_IO_LINK;
    poll.user_data = (__u64)co_current;

    struct io_uring_sqe timeout = {0};
    timeout.opcode = IORING_OP_LINK_TIMEOUT;
    timeout.fd = -1;
    timeout.addr = (unsigned long)&ts;
    timeout.len = 1;

    co_current->inflight++;
    co_current->sched->io_inflight++;

    int rc = co_submit_pair(poll, timeout);
    if (rc < 0) {
        if (co_current->inflight > 0) co_current->inflight--;
        if (co_current->sched->io_inflight > 0) co_current->sched->io_inflight--;
        return rc;
    }

    co_suspend(co_current);
    int res = (int)(intptr_t)co_resumed_value();
    if (res == -ECANCELED || res == -ETIME) return 0;
    return res;
}

CO_PUBDEF int co_cancel(co_t *coro) {
    if(!co_current || !co_current->sched) return -1;
    if (!coro) return -EINVAL;
    size_t n = coro->inflight;
    for (size_t i = 0; i < n; i++) {
        struct io_uring_sqe sqe = {0};
        sqe.opcode = IORING_OP_ASYNC_CANCEL;
        sqe.fd = -1;
        sqe.addr = (unsigned long)coro;
        int rc = co_submit_untracked(sqe);
        if (rc < 0) return rc;
    }
    return 0;
}

CO_PUBDEF int co_socket(int domain, int type, int protocol) {
    if(!co_current || !co_current->sched) return -1;
    struct io_uring_sqe sqe = {0};
    sqe.opcode = IORING_OP_SOCKET;
    sqe.fd = domain;
    sqe.off = (__u64)type;
    sqe.len = protocol;
    return co_io_wait(sqe);
}

CO_PUBDEF int co_accept(int fd, struct sockaddr *addr, socklen_t *addrlen) {
    if(!co_current || !co_current->sched) return -1;
    struct io_uring_sqe sqe = {0};
    sqe.opcode = IORING_OP_ACCEPT;
    sqe.fd = fd;
    sqe.addr = (unsigned long)addr;
    sqe.off = (unsigned long)addrlen;
    return co_io_wait(sqe);
}

CO_PUBDEF int co_connect(int fd, const struct sockaddr *addr, socklen_t addrlen) {
    if(!co_current || !co_current->sched) return -1;
    struct io_uring_sqe sqe = {0};
    sqe.opcode = IORING_OP_CONNECT;
    sqe.fd = fd;
    sqe.addr = (unsigned long)addr;
    sqe.off = addrlen;
    return co_io_wait(sqe);
}

CO_PUBDEF int co_send(int fd, const void *buf, size_t n, int flags) {
    if(!co_current || !co_current->sched) return -1;
    struct io_uring_sqe sqe = {0};
    sqe.opcode = IORING_OP_SEND;
    sqe.fd = fd;
    sqe.addr = (unsigned long)buf;
    sqe.len = n;
    sqe.msg_flags = flags;
    return co_io_wait(sqe);
}

CO_PUBDEF int co_recv(int fd, void *buf, size_t n, int flags) {
    if(!co_current || !co_current->sched) return -1;
    struct io_uring_sqe sqe = {0};
    sqe.opcode = IORING_OP_RECV;
    sqe.fd = fd;
    sqe.addr = (unsigned long)buf;
    sqe.len = n;
    sqe.msg_flags = flags;
    return co_io_wait(sqe);
}

CO_PUBDEF int co_sendmsg(int fd, const struct msghdr *msg, unsigned flags) {
    if(!co_current || !co_current->sched) return -1;
    struct io_uring_sqe sqe = {0};
    sqe.opcode = IORING_OP_SENDMSG;
    sqe.fd = fd;
    sqe.addr = (unsigned long)msg;
    sqe.len = 1;
    sqe.msg_flags = flags;
    return co_io_wait(sqe);
}

CO_PUBDEF int co_recvmsg(int fd, struct msghdr *msg, unsigned flags) {
    if(!co_current || !co_current->sched) return -1;
    struct io_uring_sqe sqe = {0};
    sqe.opcode = IORING_OP_RECVMSG;
    sqe.fd = fd;
    sqe.addr = (unsigned long)msg;
    sqe.len = 1;
    sqe.msg_flags = flags;
    return co_io_wait(sqe);
}

CO_PUBDEF int co_shutdown(int fd, int how) {
    if(!co_current || !co_current->sched) return -1;
    struct io_uring_sqe sqe = {0};
    sqe.opcode = IORING_OP_SHUTDOWN;
    sqe.fd = fd;
    sqe.len = how;
    return co_io_wait(sqe);
}

CO_PUBDEF int co_mutex_lock(co_mutex_t *m) {
    if(!co_current) return -EINVAL;
    if (!m) return -EINVAL;
    co_t *self = co_current;
    if (!self) return -EINVAL;
    if (m->owner == self) return -EDEADLK;
    if (m->owner == NULL) {
        m->owner = self;
        return 0;
    }
    if (!self->sched) return -EINVAL;

    co_mutex_waiter_t w = { .coro = self, .next = NULL };
    if (m->waiters_tail)
        m->waiters_tail->next = &w;
    else
        m->waiters_head = &w;
    m->waiters_tail = &w;

    co_suspend(self);
    return 0;
}

CO_PUBDEF int co_mutex_unlock(co_mutex_t *m) {
    if(!co_current) return -EINVAL;
    if (!m) return -EINVAL;
    co_t *self = co_current;
    if (!self) return -EINVAL;
    if (m->owner != self) return -EPERM;

    if (m->waiters_head) {
        co_mutex_waiter_t *w = m->waiters_head;
        m->waiters_head = w->next;
        if (!m->waiters_head) m->waiters_tail = NULL;
        m->owner = w->coro;
        co_sched_wake(w->coro);
    } else {
        m->owner = NULL;
    }
    return 0;
}

CO_PUBDEF int co_mutex_try_lock(co_mutex_t *m) {
    if(!co_current) return -EINVAL;
    if (!m) return -EINVAL;
    co_t *self = co_current;
    if (!self) return -EINVAL;
    if (m->owner == self) return -EDEADLK;
    if (m->owner == NULL) {
        m->owner = self;
        return 0;
    }
    return -EAGAIN;
}

#endif

#endif