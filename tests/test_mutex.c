#include "test_common.h"

#include <errno.h>
#include <stdlib.h>

typedef struct mutex_ctx {
    coro_mutex_t m;
    int rc[8];
    int n;
    int order[8];
    int order_n;
} mutex_ctx;

typedef struct waiter_arg {
    mutex_ctx *c;
    int id;
} waiter_arg;

static void put(mutex_ctx *c, int v) {
    if (c->n < 8) c->rc[c->n++] = v;
}

static void record(mutex_ctx *c, int id) {
    if (c->order_n < 8) c->order[c->order_n++] = id;
}

static void coro_basic(void *arg) {
    mutex_ctx *c = arg;
    put(c, coro_mutex_lock(&c->m));
    put(c, coro_mutex_lock(&c->m));
    put(c, coro_mutex_unlock(&c->m));
    put(c, coro_mutex_try_lock(&c->m));
    put(c, coro_mutex_unlock(&c->m));
}

START_TEST(test_mutex_basic) {
    mutex_ctx c = {0};
    test_run(coro_basic, &c);

    ck_assert_int_eq(c.n, 5);
    ck_assert_int_eq(c.rc[0], 0);
    ck_assert_int_eq(c.rc[1], -EDEADLK);
    ck_assert_int_eq(c.rc[2], 0);
    ck_assert_int_eq(c.rc[3], 0);
    ck_assert_int_eq(c.rc[4], 0);
}
END_TEST

static void coro_holder_hold(void *arg) {
    mutex_ctx *c = arg;
    coro_mutex_lock(&c->m);
    record(c, 1);
    coro_yield();
    coro_mutex_unlock(&c->m);
}

static void coro_try_contended(void *arg) {
    mutex_ctx *c = arg;
    put(c, coro_mutex_try_lock(&c->m));
}

START_TEST(test_mutex_try_lock_contended) {
    mutex_ctx c = {0};

    coro_sched_t *s = coro_sched_new(0);
    ck_assert_ptr_nonnull(s);
    ck_assert_ptr_nonnull(coro_spawn(s, coro_holder_hold, &c));
    ck_assert_ptr_nonnull(coro_spawn(s, coro_try_contended, &c));
    coro_sched_run(s);
    coro_sched_free(s);

    ck_assert_int_eq(c.n, 1);
    ck_assert_int_eq(c.rc[0], -EAGAIN);
}
END_TEST

static void coro_unlock_not_owner(void *arg) {
    mutex_ctx *c = arg;
    put(c, coro_mutex_unlock(&c->m));
}

START_TEST(test_mutex_unlock_not_owner) {
    mutex_ctx c = {0};

    test_run(coro_unlock_not_owner, &c);

    ck_assert_int_eq(c.n, 1);
    ck_assert_int_eq(c.rc[0], -EPERM);
}
END_TEST

static void coro_blocker_holder(void *arg) {
    mutex_ctx *c = arg;
    coro_mutex_lock(&c->m);
    record(c, 1);
    coro_yield();
    coro_yield();
    coro_mutex_unlock(&c->m);
    record(c, 3);
}

static void coro_blocker_waiter(void *arg) {
    waiter_arg *wa = arg;
    coro_mutex_lock(&wa->c->m);
    record(wa->c, wa->id);
    coro_mutex_unlock(&wa->c->m);
}

START_TEST(test_mutex_blocks_and_wakes) {
    mutex_ctx c = {0};

    waiter_arg wa = { .c = &c, .id = 2 };

    coro_sched_t *s = coro_sched_new(0);
    ck_assert_ptr_nonnull(s);
    ck_assert_ptr_nonnull(coro_spawn(s, coro_blocker_holder, &c));
    ck_assert_ptr_nonnull(coro_spawn(s, coro_blocker_waiter, &wa));
    coro_sched_run(s);
    coro_sched_free(s);

    ck_assert_int_eq(c.order_n, 3);
    ck_assert_int_eq(c.order[0], 1);
    ck_assert_int_eq(c.order[1], 3);
    ck_assert_int_eq(c.order[2], 2);
}
END_TEST

static void coro_fifo_holder(void *arg) {
    mutex_ctx *c = arg;
    coro_mutex_lock(&c->m);
    record(c, 0);
    coro_yield();
    coro_mutex_unlock(&c->m);
}

static void coro_fifo_waiter(void *arg) {
    waiter_arg *wa = arg;
    coro_mutex_lock(&wa->c->m);
    record(wa->c, wa->id);
    coro_mutex_unlock(&wa->c->m);
}

START_TEST(test_mutex_fifo_order) {
    mutex_ctx c = {0};

    waiter_arg wa[3] = {
        { .c = &c, .id = 1 },
        { .c = &c, .id = 2 },
        { .c = &c, .id = 3 },
    };

    coro_sched_t *s = coro_sched_new(0);
    ck_assert_ptr_nonnull(s);
    ck_assert_ptr_nonnull(coro_spawn(s, coro_fifo_holder, &c));
    for (int i = 0; i < 3; i++)
        ck_assert_ptr_nonnull(coro_spawn(s, coro_fifo_waiter, &wa[i]));
    coro_sched_run(s);
    coro_sched_free(s);

    ck_assert_int_eq(c.order_n, 4);
    for (int i = 0; i < 4; i++)
        ck_assert_int_eq(c.order[i], i);
}
END_TEST

START_TEST(test_mutex_outside_coroutine) {
    coro_mutex_t m = {0};
    ck_assert_ptr_nonnull(&m);
    ck_assert_int_eq(coro_mutex_lock(&m), -EINVAL);
    ck_assert_int_eq(coro_mutex_unlock(&m), -EINVAL);
    ck_assert_int_eq(coro_mutex_try_lock(&m), -EINVAL);
}
END_TEST

Suite *mutex_suite(void) {
    Suite *s = suite_create("mutex");
    TCase *tc = tcase_create("mutex");
    tcase_set_timeout(tc, 10);
    tcase_add_test(tc, test_mutex_basic);
    tcase_add_test(tc, test_mutex_try_lock_contended);
    tcase_add_test(tc, test_mutex_unlock_not_owner);
    tcase_add_test(tc, test_mutex_blocks_and_wakes);
    tcase_add_test(tc, test_mutex_fifo_order);
    tcase_add_test(tc, test_mutex_outside_coroutine);
    suite_add_tcase(s, tc);
    return s;
}
