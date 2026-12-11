#include "test_common.h"
#include <stdlib.h>

co_sched_t *test_sched = NULL;

void test_run(co_fn fn, void *arg) {
    test_sched = calloc(1, sizeof(*test_sched));
    co_sched_init(test_sched, 0);
    ck_assert_ptr_nonnull(test_sched);
    ck_assert_ptr_nonnull(co_sched_spawn(test_sched, fn, arg));
    co_sched_run(test_sched);
    co_sched_free(test_sched);
    free(test_sched);
    test_sched = NULL;
}
