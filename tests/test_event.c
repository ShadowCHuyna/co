#include "test_common.h"

#include <errno.h>
#include <poll.h>
#include <time.h>
#include <unistd.h>

typedef struct event_ctx {
    int p[2];
    int rc;
    int read_rc;
    int join_rc;
    long elapsed_ms;
} event_ctx;

static long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static void sleep_coro(void *arg) {
    event_ctx *c = arg;
    long start = now_ms();
    c->rc = async_sleep_ms(80);
    c->elapsed_ms = now_ms() - start;
}

START_TEST(test_sleep) {
    event_ctx c = {0};
    test_run(sleep_coro, &c);
    ck_assert_int_eq(c.rc, 0);
    ck_assert(c.elapsed_ms >= 70);
}
END_TEST

static void poll_timeout_coro(void *arg) {
    event_ctx *c = arg;
    long start = now_ms();
    c->rc = async_poll(c->p[0], POLLIN, 50);
    c->elapsed_ms = now_ms() - start;
}

START_TEST(test_poll_timeout) {
    event_ctx c = {0};
    ck_assert(pipe(c.p) == 0);
    test_run(poll_timeout_coro, &c);
    ck_assert_int_eq(c.rc, 0);
    ck_assert(c.elapsed_ms >= 40);
    close(c.p[0]);
    close(c.p[1]);
}
END_TEST

static void poll_ready_coro(void *arg) {
    event_ctx *c = arg;
    char ch = 0;
    c->rc = async_poll(c->p[0], POLLIN, 1000);
    if (c->rc == POLLIN)
        c->read_rc = async_read(c->p[0], &ch, 1);
    if (c->read_rc == 1 && ch == 'z')
        c->join_rc = 1;
}

START_TEST(test_poll_ready) {
    event_ctx c = {0};
    ck_assert(pipe(c.p) == 0);
    ck_assert_int_eq(write(c.p[1], "z", 1), 1);
    test_run(poll_ready_coro, &c);
    ck_assert_int_eq(c.rc, POLLIN);
    ck_assert_int_eq(c.read_rc, 1);
    ck_assert_int_eq(c.join_rc, 1);
    close(c.p[0]);
    close(c.p[1]);
}
END_TEST

static void cancel_target(void *arg) {
    event_ctx *c = arg;
    char ch;
    c->read_rc = async_read(c->p[0], &ch, 1);
}

static void cancel_parent(void *arg) {
    event_ctx *c = arg;
    coro_t *t = coro_spawn(test_sched, cancel_target, c);
    coro_yield();
    coro_yield();
    c->rc = async_cancel(t);
    c->join_rc = coro_join(t);
}

START_TEST(test_cancel) {
    event_ctx c = {0};
    ck_assert(pipe(c.p) == 0);
    test_run(cancel_parent, &c);
    ck_assert_int_eq(c.rc, 0);
    ck_assert_int_eq(c.read_rc, -ECANCELED);
    ck_assert_int_eq(c.join_rc, 0);
    close(c.p[0]);
    close(c.p[1]);
}
END_TEST

static void cancel_null_coro(void *arg) {
    event_ctx *c = arg;
    c->rc = async_cancel(NULL);
}

START_TEST(test_cancel_null) {
    event_ctx c = {0};
    test_run(cancel_null_coro, &c);
    ck_assert_int_eq(c.rc, -EINVAL);
}
END_TEST

Suite *event_suite(void) {
    Suite *s = suite_create("event");
    TCase *tc = tcase_create("event");
    tcase_set_timeout(tc, 10);
    tcase_add_test(tc, test_sleep);
    tcase_add_test(tc, test_poll_timeout);
    tcase_add_test(tc, test_poll_ready);
    tcase_add_test(tc, test_cancel);
    tcase_add_test(tc, test_cancel_null);
    suite_add_tcase(s, tc);
    return s;
}
