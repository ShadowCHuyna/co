#include "coro.h"
#include <stddef.h>
#include <unistd.h>

#define _GNU_SOURCE

#include <ucontext.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/mman.h>

typedef struct coro {
    ucontext_t ctx;       // сохраняемый контекст корутины 
    ucontext_t parent;    // контекст последнего вызывающего
    char *map;            // mmap-база (guard-страница + стек)
    size_t map_size;

    bool free_pending;
    CORO_STATE_t state;
    void* recv; // значение coro_resume_v() 
    void* send; // значение coro_yield_v() 

    coro_sched_t* sched;
    bool sleeping;
    struct coro *prev;
    struct coro *next;
} coro_t;

static __thread coro_t* coro_current = NULL;

static void coro_trampoline(coro_t *coro, coro_fn fn, void* arg) {
    coro_current = coro;
    fn(arg);
    coro_exit();
}

static void coro_free_mem(coro_t *coro) {
    if (coro->map) munmap(coro->map, coro->map_size);
    free(coro);
}

coro_t *coro_new(coro_fn fn, void *arg, size_t stack_size) {
    coro_t *coro = calloc(1, sizeof(*coro));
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
    makecontext(&coro->ctx, (void (*)(void))coro_trampoline, 3, coro, fn, arg);
    return coro;
}

void coro_free(coro_t *coro) {
    if (!coro) return;
    if (coro_current == coro) {
        coro->free_pending = true;
        return;
    }
    coro_free_mem(coro);
}

coro_t* coro_self(void) {
    return coro_current;
}

CORO_STATE_t coro_state(const coro_t *coro) { return coro->state; }

void* coro_resumed_value() {
    if (!coro_current) {
        fprintf(stderr, "coro: coro_collect_resumed_value() call outside of coroutine\n");
        abort();
    }
    return coro_current->recv;
}

void* coro_yielded_value(const coro_t *coro) { return coro->send; }


CORO_RESUME_STATUS_t coro_resume(coro_t *coro) { return coro_resume_v(coro, NULL); }

CORO_RESUME_STATUS_t coro_resume_v(coro_t *coro, void* value) {
    if (!coro || coro->state == CORO_DEAD || coro->state == CORO_RUNNING) return CORO_ERROR;

    coro->state = CORO_RUNNING;
    coro_current = coro;
    coro->recv = value;

    if (swapcontext(&coro->parent, &coro->ctx) == -1) {
        coro->state = CORO_DEAD;
        return CORO_ERROR;
    }

    if (coro->free_pending) { // корутина удалила себя сама 
        coro_free_mem(coro);
        return CORO_OK;
    }
    return coro->state == CORO_DEAD ? CORO_OK : CORO_YIELDED;
}

void coro_yield(void) { coro_yield_v(NULL); }

void coro_yield_v(void* value) {
    coro_t *coro = coro_current;
    if (!coro) {
        fprintf(stderr, "coro: coro_yield() call outside of coroutine\n");
        abort();
    }

    coro->send = value;
    coro->state = CORO_SUSPENDED;
    coro_current = NULL;
    if (swapcontext(&coro->ctx, &coro->parent) == -1) abort();
}

void coro_exit(void) {
    coro_t* coro = coro_current;
    if (!coro) {
        fprintf(stderr, "coro: coro_exit() call outside of coroutine\n");
        abort();
    }
    coro->state = CORO_DEAD;
    coro_free(coro);
    coro_current = NULL;
    swapcontext(&coro->ctx, &coro->parent);
}


typedef struct queue {
    coro_t *head;
    coro_t *tail;
    size_t lenght;
} queue_t;

typedef struct coro_sched {
    size_t stack_size;
    queue_t runing;
    queue_t sleeping;
} coro_sched_t;

static void qpush(coro_sched_t* sched, coro_t* coro) {
    if (!sched || !coro) return;

    coro->next = NULL;
    if (sched->runing.tail)
        sched->runing.tail->next = coro;
    else
        sched->runing.head = coro;

    sched->runing.tail = coro;

    sched->runing.lenght++;
}

static coro_t* qpop(coro_sched_t* sched) {
    if (!sched || !sched->runing.head) return NULL;

    coro_t* coro = sched->runing.head;
    sched->runing.head = coro->next;
    if (!sched->runing.head) sched->runing.tail = NULL;
    coro->next = NULL;

    sched->runing.lenght--;
    return coro;
}

static void sleeping_remove(coro_sched_t* sched, coro_t* coro) {
    if (!sched || !coro) return;
    if (coro->prev)
        coro->prev->next = coro->next;
    else
        sched->sleeping.head = coro->next;

    if (coro->next)
        coro->next->prev = coro->prev;
    else
        sched->sleeping.tail = coro->prev;

    coro->prev = coro->next = NULL;

    sched->sleeping.lenght--;
}

static coro_t* sleeping_pop(coro_sched_t* sched) {
    coro_t *coro = sched->sleeping.head;
    if (coro) sleeping_remove(sched, coro);
    return coro;
}

coro_sched_t *coro_sched_new(size_t stack_size) {
    coro_sched_t* sched = calloc(1, sizeof(coro_sched_t));
    sched->stack_size = stack_size ? stack_size : CORO_DEFAULT_STACK;
    return sched;
}

void coro_sched_free(coro_sched_t *sched) {
    coro_t* coro;
    while ((coro = qpop(sched))) coro_free(coro);
    while ((coro = sleeping_pop(sched))) coro_free(coro);
}

void coro_spawn(coro_sched_t *sched, coro_fn fn, void *arg) {
    if (!sched) return;
    if(sched->stack_size==0) sched->stack_size = CORO_DEFAULT_STACK;
    coro_t *coro = coro_new(fn, arg, sched->stack_size);
    if (!coro) return;
    coro->sched=sched;

    qpush(sched, coro);
}

void coro_sched_run(coro_sched_t *sched) {
    if (!sched) return;
    coro_t* coro;
    while ((coro = qpop(sched))) {
        if(coro_resume(coro)==CORO_OK) coro_free(coro);
        else qpush(sched, coro);
    }
}

void coro_wake(coro_t *coro) { coro_wake_v(coro, NULL); }

void coro_wake_v(coro_t *coro, void* value) {
    if(!coro->sched) return;
    sleeping_remove(coro->sched, coro);
    coro->recv = value;
    qpush(coro->sched, coro);
}

void coro_sleep(coro_t* coro) {
    if (coro->sleeping || coro->sched==NULL) return;
    coro->next = NULL;
    coro->prev = coro->sched->sleeping.tail;
    if (coro->sched->sleeping.tail)
        coro->sched->sleeping.tail->next = coro;
    else
        coro->sched->sleeping.head = coro;
    coro->sched->sleeping.tail = coro;

    coro->sleeping = true;
    coro->sched->sleeping.lenght++;
}

// ============== async ==============

#include <errno.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <unistd.h>


int async_read(int fd, void *buf, size_t nbytes) {
    struct io_uring_sqe sqe = {};
    coro_submit(sqe);
    coro_sleep(coro_current);
}



unsigned *sring_tail, 
         *sring_mask, 
         *sring_array, 
         *cring_head, 
         *cring_tail, 
         *cring_mask;

struct io_uring_sqe *sqes;
struct io_uring_cqe *cqes;
int ring_fd;

#define io_uring_smp_store_release(p, v) \
    atomic_store_explicit((_Atomic typeof(*(p)) *)(p), (v), memory_order_release)

#define io_uring_smp_load_acquire(p) \
    atomic_load_explicit((_Atomic typeof(*(p)) *)(p), memory_order_acquire)

int io_uring_setup(unsigned entries, struct io_uring_params *p) {
//   int ret = syscall(__NR_io_uring_setup, entries, p);
//   return (ret < 0) ? -errno : ret;
}

int io_uring_enter(int ring_fd, unsigned int to_submit, unsigned int min_complete, unsigned int flags) {
//   int ret = syscall(__NR_io_uring_enter, ring_fd, to_submit, min_complete, flags, NULL, 0);
//   return (ret < 0) ? -errno : ret;
}

int coro_submit(struct io_uring_sqe sqe) {
    unsigned tail = *sring_tail;
    unsigned index = tail & *sring_mask;

    sqe.user_data = (__u64)coro_current;

    sqes[index] = sqe;
    sring_array[index] = index;
    tail++;

    io_uring_smp_store_release(sring_tail, tail);

    int ret = io_uring_enter(ring_fd, 1, 1, IORING_ENTER_GETEVENTS);
    if (ret < 0) {
        perror("io_uring_enter");
        return -1;
    }

    return ret;
}

static void io_uring_step() {

}