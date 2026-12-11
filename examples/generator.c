#define CO_IMPLEMENTATION
#include "co.h"

#include <stdio.h>

void generator(int* count) {
    for (int i = 0; i < *count; i++)
        co_yield_v(&i);
}

int main() {
    co_t coro; 
    co_init(&coro, (co_fn)generator, &(int){5}, 0);
    
    while (co_resume(&coro) == CORO_YIELDED) {
        int out = *(int*)co_yielded_value(&coro);
        printf("generated out: %d\n", out);
    }

    return 0;
}