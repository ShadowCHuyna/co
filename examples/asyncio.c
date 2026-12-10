#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

#include "coro.h"

#define BUFF_SIZE 1024

void coro_1(char* file_pth) {
    int fd = open(file_pth, O_RDONLY);
    if (fd < 0) { perror("open err"); return; }
    char buf[BUFF_SIZE];
    printf("============ coro_1: start async_read ============\n");
    int r = async_read(fd, buf, BUFF_SIZE-1);
    printf("============ coro_1: end async_read ============\n");
    if (r < 0) { perror("async_read coro_1"); close(fd); return; }
    buf[r] = 0;
    printf("coro_1\nr: %d\nbuf: %s\n", r, buf);
    async_close(fd);
}

void coro_2(char* file_pth) {
    int fd = open(file_pth, O_RDONLY);
    if (fd < 0) { perror("open err"); return; }
    char buf[BUFF_SIZE];
    printf("============ coro_2: start async_read ============\n");
    int r = async_read(fd, buf, BUFF_SIZE-1);
    printf("============ coro_2: end async_read ============\n");
    if (r < 0) { perror("async_read coro_2"); close(fd); return; }
    buf[r] = 0;
    printf("coro_2\nr: %d\nbuf: %s\n", r, buf);
    async_close(fd);
}

int main() {
    coro_sched_t* sched = coro_sched_new(0);

    coro_spawn(sched, (coro_fn)coro_1, "README.md");
    coro_spawn(sched, (coro_fn)coro_2, ".gitignore");

    coro_sched_run(sched);

    coro_sched_free(sched);
    return 0;
}