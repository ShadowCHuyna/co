#include "coro.h"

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
    char *stack_top;
    size_t stack_size;

    coro_fn fn;
    void* arg;

    bool del_pending;
    CORO_STATE_t    state;
    void* rec; // значение coro_resume_v() 
    void* send; // значение coro_yield_v() 
} coro_t;

static __thread coro_t* coro_current = nullptr;

static void coro_trampoline(void *p) {
    coro_t *co = p;
    coro_current = co;
    co->fn(co->arg);
    co->state = CORO_DEAD;
}

static void coro_free_mem(coro_t *coro) {
    if (coro->map) munmap(coro->map, coro->map_size);
    free(coro);
}

coro_t *coro_new(coro_fn fn, void *arg, size_t stack_size) {
    coro_t *coro = calloc(1, sizeof *coro);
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
    coro->stack_top = base + CORO_GUARD_PAGE + stack_size;
    coro->stack_size = stack_size;
    coro->state = CORO_NEW;

    if (getcontext(&coro->ctx) == -1) goto fail;

    coro->ctx.uc_stack.ss_sp = coro->stack_top;
    coro->ctx.uc_stack.ss_size = coro->stack_size;
    coro->ctx.uc_link = NULL; 
    makecontext(&coro->ctx, (void (*)(void))coro_trampoline, 1, coro);
    return coro;

fail:
    munmap(base, map_size);
    free(coro);
    return NULL;
}

void coro_delete(coro_t *coro) {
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
    coro_resume_v(coro, nullptr);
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

CORO_RESUME_STATUS_t coro_exit(void) {
    coro_t* coro = coro_current;
    if (coro == nullptr) {
        fprintf(stderr, "coro: coro_exit() call outside of coroutine\n");
        abort();
    }
    coro->state = CORO_DEAD;
    coro_current = nullptr;
    swapcontext(&coro->ctx, &coro->parent);
}