#ifndef TEST_COMMON_H
#define TEST_COMMON_H

#include <check.h>
#include "coro.h"

extern coro_sched_t *test_sched;

void test_run(coro_fn fn, void *arg);

#endif
