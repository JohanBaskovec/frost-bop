/* Test runner: runs every test (or those whose name contains an argument)
 * and exits non-zero if any check failed.
 *
 *   frostbop_tests              all tests
 *   frostbop_tests json ball    tests with "json" or "ball" in their name
 *
 * Tests marked ISOLATED run in a child process (this program again, with
 * --isolated <name>), for code with one-shot global state (data_init, the
 * key bindings). */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <sys/wait.h>
#endif

#include "test.h"
#include "tests.h"

int t_failures;

void t_fail(const char *file, int line, const char *fmt, ...) {
    t_failures++;
    fprintf(stderr, "    %s:%d: ", file, line);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}

typedef struct { const char *name; void (*fn)(void); int isolated; } Test;

static const Test tests[] = {
#define T(name) {#name, name, 0},
#define T_ISOLATED(name) {#name, name, 1},
    TEST_LIST
#undef T
#undef T_ISOLATED
};

static int selected(const char *name, int argc, char **argv) {
    if (argc < 2) return 1;
    for (int i = 1; i < argc; i++)
        if (strstr(name, argv[i])) return 1;
    return 0;
}

static const char *self;   /* argv[0] */

/* Run one test in this process; 1 if it passed. */
static int run_here(const Test *t) {
    stubs_reset();
    t_failures = 0;
    t->fn();
    return t_failures == 0;
}

/* Run one test; 1 if it passed. */
static int run(const Test *t) {
    if (!t->isolated) return run_here(t);
    char cmd[2048];
#ifdef _WIN32
    snprintf(cmd, sizeof cmd, "\"\"%s\" --isolated %s\"", self, t->name);   /* (cmd.exe strips the outer quotes) */
#else
    snprintf(cmd, sizeof cmd, "'%s' --isolated %s", self, t->name);
#endif
    fflush(NULL);
    int status = system(cmd);
#ifdef _WIN32
    if (status != 0 && status != 1) fprintf(stderr, "    exited with code %d\n", status);
    return status == 0;
#else
    if (status == -1) {
        perror("system");
        return 0;
    }
    if (WIFSIGNALED(status)) fprintf(stderr, "    crashed with signal %d\n", WTERMSIG(status));
    else if (WIFEXITED(status) && WEXITSTATUS(status) > 1) fprintf(stderr, "    exited with code %d\n", WEXITSTATUS(status));
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
#endif
}

static void set_env(const char *name, const char *value) {
#ifdef _WIN32
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

int main(int argc, char **argv) {
    self = argv[0];
    /* scratch files (scratch_dir) go next to the executable unless $FB_TEST_TMP says otherwise */
    if (!getenv("FB_TEST_TMP")) {
        char dir[1024];
        snprintf(dir, sizeof dir, "%s", argv[0]);
        char *slash = strrchr(dir, '/');
#ifdef _WIN32
        char *back = strrchr(dir, '\\');
        if (!slash || (back && back > slash)) slash = back;
#endif
        if (slash) snprintf(slash, sizeof dir - (size_t)(slash - dir), "/test-scratch");
        else snprintf(dir, sizeof dir, "test-scratch");
        set_env("FB_TEST_TMP", dir);
    }
    if (argc == 3 && !strcmp(argv[1], "--isolated")) {   /* the child of run() */
        for (size_t i = 0; i < sizeof tests / sizeof *tests; i++)
            if (!strcmp(tests[i].name, argv[2])) {
                int ok = run_here(&tests[i]);
                fflush(NULL);
                return ok ? 0 : 1;
            }
        fprintf(stderr, "no test %s\n", argv[2]);
        return 2;
    }
    int ran = 0, failed = 0;
    for (size_t i = 0; i < sizeof tests / sizeof *tests; i++) {
        if (!selected(tests[i].name, argc, argv)) continue;
        ran++;
        int ok = run(&tests[i]);
        if (!ok) failed++;
        printf("%s %s\n", ok ? "  ok  " : "  FAIL", tests[i].name);
    }
    printf("%d tests, %d failed\n", ran, failed);
    if (!ran) {
        fprintf(stderr, "no test matches\n");
        return 2;
    }
    return failed ? 1 : 0;
}
