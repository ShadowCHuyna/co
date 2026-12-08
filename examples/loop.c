#include <stdio.h>

#include "coro.h"

void coro_1() {
    for (int i = 0; i < 5; i++) {
        printf("coro 1: %d\n", i);
        coro_yield();
    }
}

void coro_2() {
    for (int i = 0; i < 5; i++) {
        printf("coro 2: %d\n", i);
        coro_yield();
    }
}

int main() {
    coro_sched_t* sched = coro_sched_new(0);

    coro_spawn(sched, (coro_fn)coro_1, nullptr);
    coro_spawn(sched, (coro_fn)coro_2, nullptr);

    coro_sched_run(sched);

    coro_sched_free(sched);
    return 0;
}