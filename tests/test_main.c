#include <check.h>
#include <stdlib.h>

Suite *core_suite(void);
Suite *join_suite(void);
Suite *file_suite(void);
Suite *event_suite(void);
Suite *socket_suite(void);
Suite *mutex_suite(void);

int main(void) {
    SRunner *sr = srunner_create(core_suite());
    srunner_add_suite(sr, join_suite());
    srunner_add_suite(sr, file_suite());
    srunner_add_suite(sr, event_suite());
    srunner_add_suite(sr, socket_suite());
    srunner_add_suite(sr, mutex_suite());

    srunner_run_all(sr, CK_NORMAL);
    int failed = srunner_ntests_failed(sr);
    srunner_free(sr);

    return failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
