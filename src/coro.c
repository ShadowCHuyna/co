#include "coro.h"
#include <stddef.h>

#define _GNU_SOURCE

#include <ucontext.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/mman.h>

typedef struct coro {
    ucontext_t ctx;       // сохраняемый контекст корутины 
    ucontext_t parent;    // контекст последнего вызывающего (перезаписывается при каждом возобновлении)
    char *map;            // mmap-база (guard-страница + стек)
    size_t map_size;
    size_t stack_size;

    coro_fn fn;
    void* arg;

    bool del_pending;
    CORO_STATE_t    state;
    void* rec; // значение coro_resume_v() 
    void* send; // значение coro_yield_v() 

    bool sleeping;
    struct coro *prev;

    struct coro *next; // следующий элемент в очереди планировщика
} coro_t;

static __thread coro_t* coro_current = nullptr;

static void coro_trampoline(void *p) {
    coro_t *co = p;
    coro_current = co;
    co->fn(co->arg);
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

    coro->fn=fn;
    coro->arg=arg;
    coro->map = base;
    coro->map_size = map_size;
    coro->stack_size = stack_size;
    coro->state = CORO_NEW;

    if (getcontext(&coro->ctx) == -1) goto fail;

    coro->ctx.uc_stack.ss_sp = base + CORO_GUARD_PAGE;
    coro->ctx.uc_stack.ss_size = coro->stack_size;
    coro->ctx.uc_link = NULL; 
    makecontext(&coro->ctx, (void (*)(void))coro_trampoline, 1, coro);
    return coro;

fail:
    munmap(base, map_size);
    free(coro);
    return NULL;
}

void coro_free(coro_t *coro) {
    if (!coro) return;
    if (coro_current == coro) {
        coro->del_pending = true;
        return;
    }
    coro_free_mem(coro);
}

coro_t* coro_self(void) {
    return coro_current;
}

CORO_STATE_t coro_state(const coro_t *coro) { return coro ? coro->state : CORO_ERROR; }

void* coro_collect_resumed_value() {
    if (coro_current == nullptr) {
        fprintf(stderr, "coro: coro_collect_resumed_value() call outside of coroutine\n");
        abort();
    }
    return coro_current->rec;
}

void* coro_collect_yielded_value(const coro_t *coro) { return coro->send; }


CORO_RESUME_STATUS_t coro_resume(coro_t *coro) {
    return coro_resume_v(coro, nullptr);
}

CORO_RESUME_STATUS_t coro_resume_v(coro_t *coro, void* value) {
    if (!coro || coro->state == CORO_DEAD || coro->state == CORO_RUNNING) return CORO_ERROR;

    coro->state = CORO_RUNNING;
    coro_current = coro;
    coro->rec = value;

    if (swapcontext(&coro->parent, &coro->ctx) == -1) {
        coro->state = CORO_DEAD;
        return CORO_ERROR;
    }

    if (coro->del_pending) { // корутина удалила себя сама 
        coro_free_mem(coro);
        return CORO_OK;
    }
    return coro->state == CORO_DEAD ? CORO_OK : CORO_YIELDED;
}

void coro_yield(void) {
    coro_yield_v(nullptr);
}

void coro_yield_v(void* value) {
    coro_t *coro = coro_current;
    if (coro == nullptr) {
        fprintf(stderr, "coro: coro_yield() call outside of coroutine\n");
        abort();
    }

    coro->send = value;
    coro->state = CORO_SUSPENDED;
    coro_current = nullptr;
    if (swapcontext(&coro->ctx, &coro->parent) == -1) abort();
}

void coro_exit(void) {
    coro_t* coro = coro_current;
    if (coro == nullptr) {
        fprintf(stderr, "coro: coro_exit() call outside of coroutine\n");
        abort();
    }
    coro->state = CORO_DEAD;
    coro_current = nullptr;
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

    coro->next = nullptr;
    if (sched->runing.tail)
        sched->runing.tail->next = coro;
    else
        sched->runing.head = coro;

    sched->runing.tail = coro;

    sched->runing.lenght++;
}

static coro_t* qpop(coro_sched_t* sched) {
    if (!sched || !sched->runing.head) return nullptr;

    coro_t* coro = sched->runing.head;
    sched->runing.head = coro->next;
    if (!sched->runing.head) sched->runing.tail = nullptr;
    coro->next = nullptr;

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

    coro->prev = coro->next = nullptr;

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

void coro_wake(coro_sched_t* sched, coro_t *coro) {
    coro_wake_v(sched, coro, nullptr);
}

void coro_wake_v(coro_sched_t* sched, coro_t *coro, void* value) {
    sleeping_remove(sched, coro);
    coro->rec = value;
    qpush(sched, coro);
}

void coro_sleep(coro_sched_t* sched, coro_t* coro) {
    if (coro->sleeping) return;
    coro->next = nullptr;
    coro->prev = sched->sleeping.tail;
    if (sched->sleeping.tail)
        sched->sleeping.tail->next = coro;
    else
        sched->sleeping.head = coro;
    sched->sleeping.tail = coro;

    coro->sleeping = true;
    sched->sleeping.lenght++;
}