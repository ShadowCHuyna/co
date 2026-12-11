// make example E=loop
#define CO_IMPLEMENTATION
#include "co.h"

#include <stdio.h>

void co_1() {
    for (int i = 0; i < 5; i++) {
        printf("coro 1: %d\n", i);
        co_yield();
    }
}

void co_2() {
    for (int i = 0; i < 5; i++) {
        printf("coro 2: %d\n", i);
        co_yield();
    }
}

int main(void) {
    co_sched_t sched;
    co_sched_init(&sched);

    co_sched_spawn(&sched, (co_fn)co_1, NULL);
    co_sched_spawn(&sched, (co_fn)co_2, NULL);

    co_sched_run(&sched);

    co_sched_free(&sched);
    return 0;
}