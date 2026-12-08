#include <stdio.h>

#include "coro.h"

void generator(int* count) {
    for (int i = 0; i < *count; i++)
        coro_yield_v(&(int){i});
}

int main() {
    coro_t* coro = coro_new((coro_fn)generator, &(int){5}, 0);
    
    while (coro_resume(coro) == CORO_YIELDED) {
        int out = *(int*)coro_collect_yielded_value(coro);
        printf("generated out: %d\n", out);
    }

    coro_free(coro);

    return 0;
}