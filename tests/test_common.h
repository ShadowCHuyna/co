#ifndef TEST_COMMON_H
#define TEST_COMMON_H

#include "co.h"

#include <check.h>

extern co_sched_t *test_sched;

void test_run(co_fn fn, void *arg);

#endif
