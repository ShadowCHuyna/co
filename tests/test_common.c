#include "test_common.h"

coro_sched_t *test_sched = NULL;

void test_run(coro_fn fn, void *arg) {
    test_sched = coro_sched_new(0);
    ck_assert_ptr_nonnull(test_sched);
    ck_assert_ptr_nonnull(coro_spawn(test_sched, fn, arg));
    coro_sched_run(test_sched);
    coro_sched_free(test_sched);
    test_sched = NULL;
}
