#include "test_common.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/uio.h>
#include <unistd.h>

typedef struct file_ctx {
    const char *path;
    int rc[5];
    char buf[64];
    char buf2[64];
} file_ctx;

static void make_temp(char *path, size_t n) {
    snprintf(path, n, "/tmp/plib4_test_XXXXXX");
    int fd = mkstemp(path);
    ck_assert(fd >= 0);
    close(fd);
}

static void write_read_coro(void *arg) {
    file_ctx *c = arg;
    int fd = open(c->path, O_RDWR | O_CREAT | O_TRUNC, 0600);
    c->rc[0] = fd;
    if (fd < 0) return;

    c->rc[1] = async_write(fd, "hello", 5);
    lseek(fd, 0, SEEK_SET);
    c->rc[2] = async_read(fd, c->buf, 5);
    c->rc[3] = async_pread(fd, c->buf2, 5, 0);
    c->rc[4] = async_close(fd);
}

START_TEST(test_write_read) {
    char path[64];
    make_temp(path, sizeof(path));
    file_ctx c = { .path = path };

    test_run(write_read_coro, &c);

    ck_assert(c.rc[0] >= 0);
    ck_assert_int_eq(c.rc[1], 5);
    ck_assert_int_eq(c.rc[2], 5);
    ck_assert(memcmp(c.buf, "hello", 5) == 0);
    ck_assert_int_eq(c.rc[3], 5);
    ck_assert(memcmp(c.buf2, "hello", 5) == 0);
    ck_assert_int_eq(c.rc[4], 0);

    unlink(path);
}
END_TEST

static void pwrite_pread_coro(void *arg) {
    file_ctx *c = arg;
    int fd = open(c->path, O_RDWR | O_CREAT | O_TRUNC, 0600);
    c->rc[0] = fd;
    if (fd < 0) return;

    c->rc[1] = async_pwrite(fd, "WORLD", 5, 10);
    c->rc[2] = async_pread(fd, c->buf, 5, 10);
    c->rc[3] = async_fsync(fd, 0);
    c->rc[4] = async_close(fd);
}

START_TEST(test_pwrite_pread) {
    char path[64];
    make_temp(path, sizeof(path));
    file_ctx c = { .path = path };

    test_run(pwrite_pread_coro, &c);

    ck_assert(c.rc[0] >= 0);
    ck_assert_int_eq(c.rc[1], 5);
    ck_assert_int_eq(c.rc[2], 5);
    ck_assert(memcmp(c.buf, "WORLD", 5) == 0);
    ck_assert_int_eq(c.rc[3], 0);
    ck_assert_int_eq(c.rc[4], 0);

    unlink(path);
}
END_TEST

static void vectors_coro(void *arg) {
    file_ctx *c = arg;
    int fd = open(c->path, O_RDWR | O_CREAT | O_TRUNC, 0600);
    c->rc[0] = fd;
    if (fd < 0) return;

    struct iovec wv[2] = {
        { .iov_base = (void *)"AB", .iov_len = 2 },
        { .iov_base = (void *)"CD", .iov_len = 2 }
    };
    struct iovec rv[2] = {
        { .iov_base = c->buf, .iov_len = 2 },
        { .iov_base = c->buf + 2, .iov_len = 2 }
    };

    c->rc[1] = async_writev(fd, wv, 2, 0);
    c->rc[2] = async_readv(fd, rv, 2, 0);
    c->rc[3] = async_close(fd);
}

START_TEST(test_vectors) {
    char path[64];
    make_temp(path, sizeof(path));
    file_ctx c = { .path = path };

    test_run(vectors_coro, &c);

    ck_assert(c.rc[0] >= 0);
    ck_assert_int_eq(c.rc[1], 4);
    ck_assert_int_eq(c.rc[2], 4);
    ck_assert(memcmp(c.buf, "ABCD", 4) == 0);
    ck_assert_int_eq(c.rc[3], 0);

    unlink(path);
}
END_TEST

static void close_error_coro(void *arg) {
    file_ctx *c = arg;
    int fd = open(c->path, O_RDWR | O_CREAT | O_TRUNC, 0600);
    c->rc[0] = fd;
    if (fd < 0) return;

    c->rc[1] = async_close(fd);
    c->rc[2] = async_pread(fd, c->buf, 1, 0);
}

START_TEST(test_close_then_io) {
    char path[64];
    make_temp(path, sizeof(path));
    file_ctx c = { .path = path };

    test_run(close_error_coro, &c);

    ck_assert(c.rc[0] >= 0);
    ck_assert_int_eq(c.rc[1], 0);
    ck_assert_int_eq(c.rc[2], -EBADF);

    unlink(path);
}
END_TEST

Suite *file_suite(void) {
    Suite *s = suite_create("file");
    TCase *tc = tcase_create("file");
    tcase_set_timeout(tc, 10);
    tcase_add_test(tc, test_write_read);
    tcase_add_test(tc, test_pwrite_pread);
    tcase_add_test(tc, test_vectors);
    tcase_add_test(tc, test_close_then_io);
    suite_add_tcase(s, tc);
    return s;
}
