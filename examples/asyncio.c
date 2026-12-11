// make example E=asyncio
#define CO_IMPLEMENTATION
#include "co.h"

#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

#define BUFF_SIZE 1024

void co_1(char* file_pth) {
    int fd = open(file_pth, O_RDONLY);
    if (fd < 0) { perror("open err"); return; }
    char buf[BUFF_SIZE];
    printf("============ co_1: start co_read ============\n");
    int r = co_read(fd, buf, BUFF_SIZE-1);
    printf("============ co_1: end co_read ============\n");
    if (r < 0) { perror("co_read co_1"); close(fd); return; }
    buf[r] = 0;
    printf("co_1\nr: %d\nbuf: %s\n", r, buf);
    co_close(fd);
}

void co_2(char* file_pth) {
    int fd = open(file_pth, O_RDONLY);
    if (fd < 0) { perror("open err"); return; }
    char buf[BUFF_SIZE];
    printf("============ co_2: start co_read ============\n");
    int r = co_read(fd, buf, BUFF_SIZE-1);
    printf("============ co_2: end co_read ============\n");
    if (r < 0) { perror("co_read co_2"); close(fd); return; }
    buf[r] = 0;
    printf("co_2\nr: %d\nbuf: %s\n", r, buf);
    co_close(fd);
}

int main() {
    co_sched_t sched; 
    co_sched_init(&sched);

    co_sched_spawn(&sched, (co_fn)co_1, "README.md");
    co_sched_spawn(&sched, (co_fn)co_2, ".gitignore");

    co_sched_run(&sched);

    co_sched_free(&sched);
    return 0;
}