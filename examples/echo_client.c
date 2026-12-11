// make example E=echo_client
#define CO_IMPLEMENTATION
#include "co.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>

#define PORT_DEFAULT 8000
#define BUF_SIZE     256

static void reader(void *arg) {
    int fd = (int)(intptr_t)arg;
    char buf[BUF_SIZE];

    int n;
    while ((n = co_recv(fd, buf, BUF_SIZE, 0)) > 0) {
        co_write(0, buf, n);
    }
}

static void sender(void *arg) {
    int fd = (int)(intptr_t)arg;
    char buf[BUF_SIZE];

    while (co_poll(STDIN_FILENO, POLLIN, -1) > 0) {
        int n = co_read(STDIN_FILENO, buf, BUF_SIZE);
        if (n <= 0) break;
        if (co_send(fd, buf, n, MSG_NOSIGNAL) != n) break;
    }

    co_shutdown(fd, SHUT_WR);
}

static void client(void *arg) {
    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_addr.s_addr = htonl(INADDR_LOOPBACK),
        .sin_port = htons(PORT_DEFAULT),
    };

    int fd = co_socket(AF_INET, SOCK_STREAM, 0);
    if (co_connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("connect");
        co_close(fd);
        return;
    }

    co_sched_t *sched = co_self()->sched;
    co_t *r = co_sched_spawn(sched, reader, (void *)(intptr_t)fd);
    co_t *s = co_sched_spawn(sched, sender, (void *)(intptr_t)fd);
    co_t *all[2] = { r, s };

    co_join_all(all, 2);
    co_close(fd);
}

int main(void) {
    co_sched_t sched;
    co_sched_init(&sched);

    co_sched_spawn(&sched, client, NULL);
    co_sched_run(&sched);

    co_sched_free(&sched);
    return 0;
}
