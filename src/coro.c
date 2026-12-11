#define _GNU_SOURCE

#include "coro.h"
#include <stddef.h>
#include <unistd.h>

#include <ucontext.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/mman.h>

typedef struct coro {
    ucontext_t ctx;
    ucontext_t parent;
    char *map;            // mmap (guard-страница + стек)
    size_t map_size;

    bool free_pending;
    CORO_STATE_t state;
    void* recv; // значение co_resume_v() 
    void* send; // значение co_yield_v() 

    co_sched_t* sched;
    bool sleeping;
    struct coro *prev;
    struct coro *next;

    size_t inflight;

    struct co_waiter *waiters;
    struct coro *dead_next;
} co_t;

static __thread co_t* co_current = NULL;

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
    if (coro->map) munmap(coro->map, coro->map_size);
    free(coro);
}

co_t *co_new(co_fn fn, void *arg, size_t stack_size) {
    co_t *coro = calloc(1, sizeof(*coro));
    if (!coro) return NULL;

    if (!stack_size) stack_size = CORO_DEFAULT_STACK;
    stack_size = (stack_size + 4095) & ~(size_t)4095;

    size_t map_size = stack_size + CORO_GUARD_PAGE;

    char *base = mmap(NULL, map_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    if (base == MAP_FAILED) {
        free(coro);
        return NULL;
    }

    mprotect(base, CORO_GUARD_PAGE, PROT_NONE); /* guard page под стеком */

    coro->map = base;
    coro->map_size = map_size;
    coro->state = CORO_NEW;

    if (getcontext(&coro->ctx) == -1) {
        munmap(base, map_size);
        free(coro);
        return NULL;
    }

    coro->ctx.uc_stack.ss_sp = base + CORO_GUARD_PAGE;
    coro->ctx.uc_stack.ss_size = stack_size;
    coro->ctx.uc_link = NULL; 
    makecontext(&coro->ctx, (void (*)(void))co_trampoline, 3, coro, fn, arg);
    return coro;
}

void co_free(co_t *coro) {
    if (!coro) return;
    if (co_current == coro) {
        coro->free_pending = true;
        return;
    }
    co_free_mem(coro);
}

co_t* co_self(void) {
    return co_current;
}

CORO_STATE_t co_state(const co_t *coro) { return coro->state; }

void* co_resumed_value() {
    if (!co_current) {
        fprintf(stderr, "coro: co_collect_resumed_value() call outside of coroutine\n");
        abort();
    }
    return co_current->recv;
}

void* co_yielded_value(const co_t *coro) { return coro->send; }


CORO_RESUME_STATUS_t co_resume(co_t *coro) { return co_resume_v(coro, NULL); }

CORO_RESUME_STATUS_t co_resume_v(co_t *coro, void* value) {
    if (!coro || coro->state == CORO_DEAD || coro->state == CORO_RUNNING) return CORO_ERROR;

    coro->state = CORO_RUNNING;
    co_current = coro;
    coro->recv = value;

    if (swapcontext(&coro->parent, &coro->ctx) == -1) {
        coro->state = CORO_DEAD;
        return CORO_ERROR;
    }

    if (coro->free_pending) {
        if (coro->inflight == 0)
            co_reap(coro);
        return CORO_OK;
    }
    return coro->state == CORO_DEAD ? CORO_OK : CORO_YIELDED;
}

void co_yield(void) { co_yield_v(NULL); }

void co_yield_v(void* value) {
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

void co_exit(void) {
    co_t* coro = co_current;
    if (!coro) {
        fprintf(stderr, "coro: co_exit() call outside of coroutine\n");
        abort();
    }
    coro->state = CORO_DEAD;
    co_sched_wake_joiners(coro);
    co_free(coro);
    co_current = NULL;
    swapcontext(&coro->ctx, &coro->parent);
}

typedef struct io_uring {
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
} io_uring_t;

typedef struct queue {
    co_t *head;
    co_t *tail;
} queue_t;

static int setup_uring(io_uring_t* ring);
static void co_io_uring_loop(void* arg);

typedef struct co_sched {
    size_t stack_size;
    io_uring_t io_uring;
    queue_t runing;
    queue_t sleeping;
    size_t co_count;
    size_t io_inflight;
    co_t* io_loop;
    bool stop;
    co_t* dead;
} co_sched_t;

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

co_sched_t *co_sched_new(size_t stack_size) {
    co_sched_t* sched = calloc(1, sizeof(co_sched_t));
    if (!sched) return NULL;
    sched->stack_size = stack_size ? stack_size : CORO_DEFAULT_STACK;
    if(setup_uring(&sched->io_uring)!=0) {
        co_sched_free(sched);
        return NULL;
    }
    co_t* loop = co_sched_spawn(sched, co_io_uring_loop, NULL);
    if (!loop) {
        co_sched_free(sched);
        return NULL;
    }
    sched->io_loop = loop;
    sched->co_count--;
    return sched;
}

void co_sched_free(co_sched_t *sched) {
    if (!sched) return;

    co_t* coro;
    while ((coro = qpop(sched))) co_free_mem(coro);
    while ((coro = sleeping_pop(sched))) co_free_mem(coro);
    while (sched->dead) {
        co_t* dead = sched->dead;
        sched->dead = dead->dead_next;
        free(dead);
    }

    io_uring_t* ring = &sched->io_uring;
    if (ring->ring_fd >= 0) close(ring->ring_fd);
    if (ring->sq_ptr) munmap(ring->sq_ptr, ring->sring_sz);
    if (ring->cq_ptr && ring->cq_ptr != ring->sq_ptr)
        munmap(ring->cq_ptr, ring->cring_sz);
    if (ring->sqes) munmap(ring->sqes, ring->sqes_sz);

    free(sched);
}

co_t *co_sched_spawn(co_sched_t *sched, co_fn fn, void *arg) {
    if (!sched) return NULL;
    co_t *coro = co_new(fn, arg, sched->stack_size);
    if (!coro) return NULL;
    coro->sched=sched;

    sched->co_count++;
    qpush(sched, coro);

    return coro;
}

void co_sched_run(co_sched_t *sched) {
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

void co_sched_wake(co_t *coro) { co_sched_wake_v(coro, NULL); }

void co_sched_wake_v(co_t *coro, void* value) {
    if (!coro || !coro->sched || !coro->sleeping) return;
    sleeping_remove(coro->sched, coro);
    coro->recv = value;
    qpush(coro->sched, coro);
}

void co_sleep(co_t* coro) {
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

// ============== async ==============

#include <errno.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <unistd.h>

#include <linux/io_uring.h>
#include <linux/time_types.h>

#define io_uring_smp_store_release(p, v) \
    atomic_store_explicit((_Atomic typeof(*(p)) *)(p), (v), memory_order_release)

#define io_uring_smp_load_acquire(p) \
    atomic_load_explicit((_Atomic typeof(*(p)) *)(p), memory_order_acquire)

int io_uring_setup(unsigned entries, struct io_uring_params *p) {
    int ret = syscall(__NR_io_uring_setup, entries, p);
    return (ret < 0) ? -errno : ret;
}

int io_uring_enter(int ring_fd, unsigned int to_submit, unsigned int min_complete, unsigned int flags) {
    int ret = syscall(__NR_io_uring_enter, ring_fd, to_submit, min_complete, flags, NULL, 0);
    return (ret < 0) ? -errno : ret;
}

static int co_submit(struct io_uring_sqe sqe) {
    io_uring_t* ring = &co_current->sched->io_uring;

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

static int setup_uring(io_uring_t* ring) {
    struct io_uring_params p;
    void *sq_ptr, *cq_ptr;

    ring->ring_fd = -1;

    /* See io_uring_setup(2) for io_uring_params.flags you can set */
    memset(&p, 0, sizeof(p));
    ring->ring_fd = io_uring_setup(IO_URING_QUEUE_DEPTH, &p);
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
    io_uring_t* ring = &co_current->sched->io_uring;
    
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
        co_yield();
    }
}

static int co_io_wait(struct io_uring_sqe sqe);

int co_read(int fd, void *buf, size_t nbytes) {
    struct io_uring_sqe sqe = {};
    sqe.opcode = IORING_OP_READ;
    sqe.fd = fd;
    sqe.addr = (unsigned long)buf;
    sqe.len = nbytes;
    sqe.off = (__u64)-1;
    return co_io_wait(sqe);
}

int co_write(int fd, const void *buf, size_t n) {
    struct io_uring_sqe sqe = {};
    sqe.opcode = IORING_OP_WRITE;
    sqe.fd = fd;
    sqe.addr = (unsigned long)buf;
    sqe.len = n;
    sqe.off = (__u64)-1;
    return co_io_wait(sqe);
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
    coro->dead_next = coro->sched->dead;
    coro->sched->dead = coro;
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

void co_sched_stop(co_sched_t *sched) {
    if (sched) sched->stop = true;
}

int co_join(co_t *target) {
    if (!co_current || !target || target == co_current) return -EINVAL;
    if (target->state == CORO_DEAD) return 0;

    co_waiter_t w = {
        .coro = co_current,
        .target = target,
        .done = false,
        .next = target->waiters
    };
    target->waiters = &w;

    co_sleep(co_current);
    return 0;
}

int co_join_all(co_t **coros, size_t n) {
    if (!co_current || (!coros && n > 0)) return -EINVAL;
    for (size_t i = 0; i < n; i++) {
        int rc = co_join(coros[i]);
        if (rc < 0) return rc;
    }
    return 0;
}

int co_join_any(co_t **coros, size_t n) {
    if (!co_current || !coros || n == 0) return -EINVAL;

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
            if (found < 0) found = (int)i;
            continue;
        }
        nodes[i].next = t->waiters;
        t->waiters = &nodes[i];
    }

    if (found < 0) {
        co_sleep(co_current);
        for (size_t i = 0; i < n; i++) {
            if (nodes[i].done) {
                found = (int)i;
                break;
            }
        }
    }

    for (size_t i = 0; i < n; i++) {
        if (nodes[i].done || !nodes[i].target) continue;
        co_waiter_t **pp = &nodes[i].target->waiters;
        while (*pp) {
            if (*pp == &nodes[i]) {
                *pp = nodes[i].next;
                break;
            }
            pp = &(*pp)->next;
        }
    }

    free(nodes);
    return found;
}

static int co_io_wait(struct io_uring_sqe sqe) {
    int rc = co_submit(sqe);
    if (rc < 0) return rc;
    co_sleep(co_current);
    return (int)(intptr_t)co_resumed_value();
}

int co_pread(int fd, void *buf, size_t n, off_t off) {
    struct io_uring_sqe sqe = {};
    sqe.opcode = IORING_OP_READ;
    sqe.fd = fd;
    sqe.addr = (unsigned long)buf;
    sqe.len = n;
    sqe.off = off;
    return co_io_wait(sqe);
}

int co_pwrite(int fd, const void *buf, size_t n, off_t off) {
    struct io_uring_sqe sqe = {};
    sqe.opcode = IORING_OP_WRITE;
    sqe.fd = fd;
    sqe.addr = (unsigned long)buf;
    sqe.len = n;
    sqe.off = off;
    return co_io_wait(sqe);
}

int co_readv(int fd, const struct iovec *iov, int iovcnt, off_t off) {
    struct io_uring_sqe sqe = {};
    sqe.opcode = IORING_OP_READV;
    sqe.fd = fd;
    sqe.addr = (unsigned long)iov;
    sqe.len = iovcnt;
    sqe.off = off;
    return co_io_wait(sqe);
}

int co_writev(int fd, const struct iovec *iov, int iovcnt, off_t off) {
    struct io_uring_sqe sqe = {};
    sqe.opcode = IORING_OP_WRITEV;
    sqe.fd = fd;
    sqe.addr = (unsigned long)iov;
    sqe.len = iovcnt;
    sqe.off = off;
    return co_io_wait(sqe);
}

int co_close(int fd) {
    struct io_uring_sqe sqe = {};
    sqe.opcode = IORING_OP_CLOSE;
    sqe.fd = fd;
    return co_io_wait(sqe);
}

int co_fsync(int fd, unsigned flags) {
    struct io_uring_sqe sqe = {};
    sqe.opcode = IORING_OP_FSYNC;
    sqe.fd = fd;
    sqe.fsync_flags = flags;
    return co_io_wait(sqe);
}

static int co_submit_untracked(struct io_uring_sqe sqe) {
    io_uring_t* ring = &co_current->sched->io_uring;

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
    io_uring_t* ring = &co_current->sched->io_uring;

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

int co_sleep_ms(unsigned ms) {
    struct __kernel_timespec ts = {
        .tv_sec = (__s64)(ms / 1000),
        .tv_nsec = (__s64)(ms % 1000) * 1000000
    };
    struct io_uring_sqe sqe = {};
    sqe.opcode = IORING_OP_TIMEOUT;
    sqe.fd = -1;
    sqe.addr = (unsigned long)&ts;
    sqe.len = 1;
    int rc = co_io_wait(sqe);
    if (rc == -ETIME || rc == 0) return 0;
    return rc;
}

int co_poll(int fd, unsigned events, int timeout_ms) {
    struct io_uring_sqe poll = {};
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

    struct io_uring_sqe timeout = {};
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

    co_sleep(co_current);
    int res = (int)(intptr_t)co_resumed_value();
    if (res == -ECANCELED || res == -ETIME) return 0;
    return res;
}

int co_cancel(co_t *coro) {
    if (!coro) return -EINVAL;
    size_t n = coro->inflight;
    for (size_t i = 0; i < n; i++) {
        struct io_uring_sqe sqe = {};
        sqe.opcode = IORING_OP_ASYNC_CANCEL;
        sqe.fd = -1;
        sqe.addr = (unsigned long)coro;
        int rc = co_submit_untracked(sqe);
        if (rc < 0) return rc;
    }
    return 0;
}

int co_socket(int domain, int type, int protocol) {
    struct io_uring_sqe sqe = {};
    sqe.opcode = IORING_OP_SOCKET;
    sqe.fd = domain;
    sqe.off = (__u64)type;
    sqe.len = protocol;
    return co_io_wait(sqe);
}

int co_accept(int fd, struct sockaddr *addr, socklen_t *addrlen) {
    struct io_uring_sqe sqe = {};
    sqe.opcode = IORING_OP_ACCEPT;
    sqe.fd = fd;
    sqe.addr = (unsigned long)addr;
    sqe.off = (unsigned long)addrlen;
    return co_io_wait(sqe);
}

int co_connect(int fd, const struct sockaddr *addr, socklen_t addrlen) {
    struct io_uring_sqe sqe = {};
    sqe.opcode = IORING_OP_CONNECT;
    sqe.fd = fd;
    sqe.addr = (unsigned long)addr;
    sqe.off = addrlen;
    return co_io_wait(sqe);
}

int co_send(int fd, const void *buf, size_t n, int flags) {
    struct io_uring_sqe sqe = {};
    sqe.opcode = IORING_OP_SEND;
    sqe.fd = fd;
    sqe.addr = (unsigned long)buf;
    sqe.len = n;
    sqe.msg_flags = flags;
    return co_io_wait(sqe);
}

int co_recv(int fd, void *buf, size_t n, int flags) {
    struct io_uring_sqe sqe = {};
    sqe.opcode = IORING_OP_RECV;
    sqe.fd = fd;
    sqe.addr = (unsigned long)buf;
    sqe.len = n;
    sqe.msg_flags = flags;
    return co_io_wait(sqe);
}

int co_sendmsg(int fd, const struct msghdr *msg, unsigned flags) {
    struct io_uring_sqe sqe = {};
    sqe.opcode = IORING_OP_SENDMSG;
    sqe.fd = fd;
    sqe.addr = (unsigned long)msg;
    sqe.len = 1;
    sqe.msg_flags = flags;
    return co_io_wait(sqe);
}

int co_recvmsg(int fd, struct msghdr *msg, unsigned flags) {
    struct io_uring_sqe sqe = {};
    sqe.opcode = IORING_OP_RECVMSG;
    sqe.fd = fd;
    sqe.addr = (unsigned long)msg;
    sqe.len = 1;
    sqe.msg_flags = flags;
    return co_io_wait(sqe);
}

int co_shutdown(int fd, int how) {
    struct io_uring_sqe sqe = {};
    sqe.opcode = IORING_OP_SHUTDOWN;
    sqe.fd = fd;
    sqe.len = how;
    return co_io_wait(sqe);
}

int co_mutex_lock(co_mutex_t *m) {
    if (!m) return -EINVAL;
    co_t *self = co_current;
    if (!self) return -EINVAL;
    if (m->owner == self) return -EDEADLK;
    if (m->owner == NULL) {
        m->owner = self;
        return 0;
    }

    co_mutex_waiter_t w = { .coro = self, .next = NULL };
    if (m->waiters_tail)
        m->waiters_tail->next = &w;
    else
        m->waiters_head = &w;
    m->waiters_tail = &w;

    co_sleep(self);
    return 0;
}

int co_mutex_unlock(co_mutex_t *m) {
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

int co_mutex_try_lock(co_mutex_t *m) {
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