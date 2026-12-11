#include "test_common.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

typedef struct sock_ctx {
    struct sockaddr_in addr;
    int lfd;
    int afd;
    int cfd;
    int rc_socket;
    int rc_bind;
    int rc_listen;
    int rc_getsockname;
    int rc_connect;
    int rc_send;
    int rc_sendmsg;
    int rc_recv;
    int rc_recvmsg;
    int rc_shutdown_srv;
    int rc_shutdown_cli;
    int rc_close_srv;
    int rc_close_cli;
    int rc_close_lfd;
    int rc_join;
    char srv_buf[16];
    char cli_buf[16];
} sock_ctx;

static void socket_server(void *arg) {
    sock_ctx *c = arg;
    c->afd = co_accept(c->lfd, NULL, NULL);
    if (c->afd < 0) return;

    c->rc_recv = co_recv(c->afd, c->srv_buf, 5, 0);

    struct iovec iov = { .iov_base = (void *)"world", .iov_len = 5 };
    struct msghdr mh = { .msg_iov = &iov, .msg_iovlen = 1 };
    c->rc_sendmsg = co_sendmsg(c->afd, &mh, 0);

    c->rc_shutdown_srv = co_shutdown(c->afd, SHUT_RDWR);
    c->rc_close_srv = co_close(c->afd);
}

static void socket_client(void *arg) {
    sock_ctx *c = arg;
    c->cfd = co_socket(AF_INET, SOCK_STREAM, 0);
    if (c->cfd < 0) return;

    c->rc_connect = co_connect(c->cfd, (struct sockaddr *)&c->addr, sizeof(c->addr));
    c->rc_send = co_send(c->cfd, "hello", 5, 0);

    struct iovec iov = { .iov_base = c->cli_buf, .iov_len = 5 };
    struct msghdr mh = { .msg_iov = &iov, .msg_iovlen = 1 };
    c->rc_recvmsg = co_recvmsg(c->cfd, &mh, 0);

    c->rc_shutdown_cli = co_shutdown(c->cfd, SHUT_RDWR);
    c->rc_close_cli = co_close(c->cfd);
}

static void socket_parent(void *arg) {
    sock_ctx *c = arg;
    c->rc_socket = co_socket(AF_INET, SOCK_STREAM, 0);
    c->lfd = c->rc_socket;
    if (c->lfd < 0) return;

    c->addr.sin_family = AF_INET;
    c->addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    c->addr.sin_port = 0;

    c->rc_bind = bind(c->lfd, (struct sockaddr *)&c->addr, sizeof(c->addr));
    c->rc_listen = listen(c->lfd, 16);
    socklen_t alen = sizeof(c->addr);
    c->rc_getsockname = getsockname(c->lfd, (struct sockaddr *)&c->addr, &alen);
    if (c->rc_bind != 0 || c->rc_listen != 0 || c->rc_getsockname != 0)
        return;

    co_t *srv = co_sched_spawn(test_sched, socket_server, c);
    co_t *cli = co_sched_spawn(test_sched, socket_client, c);
    co_t *all[2] = { srv, cli };
    c->rc_join = co_join_all(all, 2);
    c->rc_close_lfd = co_close(c->lfd);
}

START_TEST(test_tcp_exchange) {
    sock_ctx c = {0};
    test_run(socket_parent, &c);

    ck_assert(c.rc_socket >= 0);
    ck_assert_int_eq(c.rc_bind, 0);
    ck_assert_int_eq(c.rc_listen, 0);
    ck_assert_int_eq(c.rc_getsockname, 0);
    ck_assert_int_eq(c.rc_join, 0);

    ck_assert(c.afd >= 0);
    ck_assert(c.rc_connect >= 0);

    ck_assert_int_eq(c.rc_send, 5);
    ck_assert_int_eq(c.rc_recv, 5);
    ck_assert(memcmp(c.srv_buf, "hello", 5) == 0);

    ck_assert_int_eq(c.rc_sendmsg, 5);
    ck_assert_int_eq(c.rc_recvmsg, 5);
    ck_assert(memcmp(c.cli_buf, "world", 5) == 0);

    ck_assert_int_eq(c.rc_shutdown_srv, 0);
    ck_assert_int_eq(c.rc_shutdown_cli, 0);
    ck_assert_int_eq(c.rc_close_srv, 0);
    ck_assert_int_eq(c.rc_close_cli, 0);
    ck_assert_int_eq(c.rc_close_lfd, 0);
}
END_TEST

Suite *socket_suite(void) {
    Suite *s = suite_create("socket");
    TCase *tc = tcase_create("socket");
    tcase_set_timeout(tc, 10);
    tcase_add_test(tc, test_tcp_exchange);
    suite_add_tcase(s, tc);
    return s;
}
