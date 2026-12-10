#include "test_common.h"

#include <stdint.h>
#include <stdlib.h>

static void empty_coro(void *arg) {
    (void)arg;
}

static void *resume_seen;
static void *yield_sent;

static void yielding_coro(void *arg) {
    (void)arg;
    resume_seen = coro_resumed_value();
    yield_sent = resume_seen;
    coro_yield_v(yield_sent);
}

static int ran;

static void flag_coro(void *arg) {
    (void)arg;
    ran = 1;
}

static int stopped_ran;
static int stopped_after_yield;
static int other_ran;

static void stopper_coro(void *arg) {
    stopped_ran = 1;
    coro_sched_stop((coro_sched_t *)arg);
    coro_yield();
    stopped_after_yield = 1;
}

static void other_coro(void *arg) {
    (void)arg;
    other_ran = 1;
}

START_TEST(test_new_state) {
    coro_t *c = coro_new(empty_coro, NULL, 0);
    ck_assert_ptr_nonnull(c);
    ck_assert_int_eq(coro_state(c), CORO_NEW);
    coro_free(c);
}
END_TEST

START_TEST(test_resume_yield_value) {
    resume_seen = NULL;
    yield_sent = NULL;

    coro_t *c = coro_new(yielding_coro, NULL, 0);
    ck_assert_ptr_nonnull(c);

    ck_assert_int_eq(coro_resume_v(c, (void *)(uintptr_t)0x1234), CORO_YIELDED);
    ck_assert_ptr_eq(resume_seen, (void *)(uintptr_t)0x1234);
    ck_assert_ptr_eq(coro_yielded_value(c), (void *)(uintptr_t)0x1234);
    ck_assert_int_eq(coro_state(c), CORO_SUSPENDED);

    ck_assert_int_eq(coro_resume(c), CORO_OK);
}
END_TEST

START_TEST(test_spawn_returns_handle) {
    ran = 0;
    test_run(flag_coro, NULL);
    ck_assert_int_eq(ran, 1);
}
END_TEST

START_TEST(test_sched_stop) {
    stopped_ran = 0;
    stopped_after_yield = 0;
    other_ran = 0;

    coro_sched_t *s = coro_sched_new(0);
    ck_assert_ptr_nonnull(s);
    ck_assert_ptr_nonnull(coro_spawn(s, stopper_coro, s));
    ck_assert_ptr_nonnull(coro_spawn(s, other_coro, NULL));

    coro_sched_run(s);
    coro_sched_free(s);

    ck_assert_int_eq(stopped_ran, 1);
    ck_assert_int_eq(stopped_after_yield, 0);
    ck_assert_int_eq(other_ran, 0);
}
END_TEST

START_TEST(test_sched_run_empty) {
    coro_sched_t *s = coro_sched_new(0);
    ck_assert_ptr_nonnull(s);
    coro_sched_run(s);
    coro_sched_free(s);
}
END_TEST

Suite *core_suite(void) {
    Suite *s = suite_create("core");
    TCase *tc = tcase_create("core");
    tcase_set_timeout(tc, 10);
    tcase_add_test(tc, test_new_state);
    tcase_add_test(tc, test_resume_yield_value);
    tcase_add_test(tc, test_spawn_returns_handle);
    tcase_add_test(tc, test_sched_stop);
    tcase_add_test(tc, test_sched_run_empty);
    suite_add_tcase(s, tc);
    return s;
}
