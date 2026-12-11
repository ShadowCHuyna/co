// make example E=echo_server
#define CO_IMPLEMENTATION
#include "co.h"

#include <string.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>

#define PORT_DEFAULT 8000
#define BUF_SIZE     4096

static void echo_conn(void *arg) {
    int fd = (int)(intptr_t)arg;
    char buf[BUF_SIZE];

    int n;
    while ((n = co_recv(fd, buf, BUF_SIZE, 0)) > 0) {
        int off = 0;
        while (off < n) {
            int w = co_send(fd, buf + off, n - off, MSG_NOSIGNAL);
            if (w <= 0) { n = -1; break; }
            off += w;
        }
        if (n < 0) break;
    }

    co_shutdown(fd, SHUT_RDWR);
    co_close(fd);
}

static void accept_loop(void *arg) {
    int lfd = co_socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_addr.s_addr = htonl(INADDR_ANY),
        .sin_port = htons(PORT_DEFAULT),
    };
    if (bind(lfd, (struct sockaddr *)&addr, sizeof(addr)) != 0 ||
        listen(lfd, 128) != 0) {
        perror("bind/listen");
        return;
    }

    for (;;) {
        int fd = co_accept(lfd, NULL, NULL);
        if (fd < 0) break;
        if (!co_sched_spawn(co_self()->sched, echo_conn, (void *)(intptr_t)fd))
            co_close(fd);
    }
}

int main(void) {
    co_sched_t sched;
    co_sched_init(&sched);

    co_sched_spawn(&sched, accept_loop, NULL);
    co_sched_run(&sched);

    co_sched_free(&sched);
    return 0;
}
