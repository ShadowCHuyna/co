// make example E=generator
#define CO_IMPLEMENTATION
#include "co.h"
#include <stdio.h>

void generator(int count) {
    for (int i = 0; i < count; i++)
        co_yield_v((void*)i);
}

int main() {
    co_t coro; 
    co_init(&coro, (co_fn)generator, (void*)5);
    
    while (co_resume(&coro) == CORO_YIELDED)
        printf("generated out: %d\n", (int)co_yielded_value(&coro));

    return 0;
}