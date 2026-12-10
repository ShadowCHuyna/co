#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

#include "coro.h"

void coro_1() {
    int fd = open("README.md", O_RDONLY);
    char buf[128];
    int r = async_read(fd, buf, 128-1);
    printf("r: %d\n", r);
    buf[r] = 10;
    printf("buf: %s\n", buf);
}

// void coro_2() {
//     for (int i = 0; i < 5; i++) {
//         printf("coro 2: %d\n", i);
//         coro_yield();
//     }
// }

int main() {
    coro_sched_t* sched = coro_sched_new(0);

    coro_spawn(sched, (coro_fn)coro_1, nullptr);
    // coro_spawn(sched, (coro_fn)coro_2, nullptr);

    coro_sched_run(sched);

    coro_sched_free(sched);
    return 0;
}