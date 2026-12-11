#include "test_common.h"

#include <errno.h>
#include <stdlib.h>

typedef struct child_arg {
    int yields;
    int id;
} child_arg;

static int child_finished[3];

static void child_coro(void *arg) {
    child_arg *ca = arg;
    for (int i = 0; i < ca->yields; i++)
        co_yield();
    child_finished[ca->id] = 1;
}

static int join_rc;

static void join_parent(void *arg) {
    (void)arg;
    child_arg ca = { .yields = 3, .id = 0 };
    co_t *c = co_sched_spawn(test_sched, child_coro, &ca);
    join_rc = co_join(c);
}

START_TEST(test_join) {
    child_finished[0] = 0;
    join_rc = -1;
    test_run(join_parent, NULL);
    ck_assert_int_eq(join_rc, 0);
    ck_assert_int_eq(child_finished[0], 1);
}
END_TEST

static int join_all_rc;
static child_arg join_all_args[3];

static void join_all_parent(void *arg) {
    (void)arg;
    co_t *cs[3];
    for (int i = 0; i < 3; i++) {
        join_all_args[i].yields = i + 1;
        join_all_args[i].id = i;
        cs[i] = co_sched_spawn(test_sched, child_coro, &join_all_args[i]);
    }
    join_all_rc = co_join_all(cs, 3);
}

START_TEST(test_join_all) {
    for (int i = 0; i < 3; i++)
        child_finished[i] = 0;
    join_all_rc = -1;
    test_run(join_all_parent, NULL);
    ck_assert_int_eq(join_all_rc, 0);
    for (int i = 0; i < 3; i++)
        ck_assert_int_eq(child_finished[i], 1);
}
END_TEST

static int join_any_idx;

static void join_any_parent(void *arg) {
    (void)arg;
    child_arg slow = { .yields = 20, .id = 0 };
    child_arg fast = { .yields = 1, .id = 1 };
    co_t *cs[2] = {
        co_sched_spawn(test_sched, child_coro, &slow),
        co_sched_spawn(test_sched, child_coro, &fast)
    };
    join_any_idx = co_join_any(cs, 2);
    co_join(cs[0]);
    co_join(cs[1]);
}

START_TEST(test_join_any) {
    child_finished[0] = 0;
    child_finished[1] = 0;
    join_any_idx = -1;
    test_run(join_any_parent, NULL);
    ck_assert_int_eq(join_any_idx, 1);
    ck_assert_int_eq(child_finished[0], 1);
    ck_assert_int_eq(child_finished[1], 1);
}
END_TEST

static void join_dead_parent(void *arg) {
    (void)arg;
    child_arg ca = { .yields = 0, .id = 2 };
    co_t *c = co_sched_spawn(test_sched, child_coro, &ca);
    for (int i = 0; i < 5; i++)
        co_yield();
    join_rc = co_join(c);
}

START_TEST(test_join_already_dead) {
    child_finished[2] = 0;
    join_rc = -1;
    test_run(join_dead_parent, NULL);
    ck_assert_int_eq(child_finished[2], 1);
    ck_assert_int_eq(join_rc, 0);
}
END_TEST

static void join_self_parent(void *arg) {
    (void)arg;
    join_rc = co_join(co_self());
}

START_TEST(test_join_self_invalid) {
    join_rc = 0;
    test_run(join_self_parent, NULL);
    ck_assert_int_eq(join_rc, -EINVAL);
}
END_TEST

static void join_null_parent(void *arg) {
    (void)arg;
    join_rc = co_join(NULL);
}

START_TEST(test_join_null_invalid) {
    join_rc = 0;
    test_run(join_null_parent, NULL);
    ck_assert_int_eq(join_rc, -EINVAL);
}
END_TEST

Suite *join_suite(void) {
    Suite *s = suite_create("join");
    TCase *tc = tcase_create("join");
    tcase_set_timeout(tc, 10);
    tcase_add_test(tc, test_join);
    tcase_add_test(tc, test_join_all);
    tcase_add_test(tc, test_join_any);
    tcase_add_test(tc, test_join_already_dead);
    tcase_add_test(tc, test_join_self_invalid);
    tcase_add_test(tc, test_join_null_invalid);
    suite_add_tcase(s, tc);
    return s;
}
