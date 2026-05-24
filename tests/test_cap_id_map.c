#include "otsl/cap_id_map.h"
#include <stdio.h>
#include <string.h>

static int s_failures = 0;

#define TEST_ASSERT(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); \
        s_failures++; \
        return 1; \
    } \
} while (0)

int test_load_valid(void)
{
    int rc = cap_id_map_load("configs/cap_id_map.json");
    TEST_ASSERT(rc == OTSL_OK, "load valid cap_id_map.json");
    return 0;
}

int test_pid_to_capid_known(void)
{
    cap_id_t cid;
    int rc;

    rc = cap_id_map_pid_to_capid("Power", &cid);
    TEST_ASSERT(rc == OTSL_OK && cid == 1, "Power -> cap_id=1");

    rc = cap_id_map_pid_to_capid("Brightness", &cid);
    TEST_ASSERT(rc == OTSL_OK && cid == 2, "Brightness -> cap_id=2");

    rc = cap_id_map_pid_to_capid("ColorTemp", &cid);
    TEST_ASSERT(rc == OTSL_OK && cid == 3, "ColorTemp -> cap_id=3");

    rc = cap_id_map_pid_to_capid("Relay", &cid);
    TEST_ASSERT(rc == OTSL_OK && cid == 16, "Relay -> cap_id=16");

    rc = cap_id_map_pid_to_capid("AirConMode", &cid);
    TEST_ASSERT(rc == OTSL_OK && cid == 256, "AirConMode -> cap_id=256");

    rc = cap_id_map_pid_to_capid("SelfTest", &cid);
    TEST_ASSERT(rc == OTSL_OK && cid == 332, "SelfTest -> cap_id=332");

    return 0;
}

int test_pid_to_capid_unknown(void)
{
    cap_id_t cid;
    int rc = cap_id_map_pid_to_capid("NonExistent", &cid);
    TEST_ASSERT(rc != OTSL_OK, "NonExistent pid returns error");
    return 0;
}

int test_capid_to_pid_known(void)
{
    const char *pid;
    int rc;

    rc = cap_id_map_capid_to_pid(1, &pid);
    TEST_ASSERT(rc == OTSL_OK && strcmp(pid, "Power") == 0,
                "cap_id=1 -> Power");

    rc = cap_id_map_capid_to_pid(16, &pid);
    TEST_ASSERT(rc == OTSL_OK && strcmp(pid, "Relay") == 0,
                "cap_id=16 -> Relay");

    rc = cap_id_map_capid_to_pid(332, &pid);
    TEST_ASSERT(rc == OTSL_OK && strcmp(pid, "SelfTest") == 0,
                "cap_id=332 -> SelfTest");

    return 0;
}

int test_capid_to_pid_unknown(void)
{
    const char *pid;
    int rc = cap_id_map_capid_to_pid(0, &pid);
    TEST_ASSERT(rc != OTSL_OK, "cap_id=0 returns error (reserved)");

    rc = cap_id_map_capid_to_pid(999, &pid);
    TEST_ASSERT(rc != OTSL_OK, "cap_id=999 out of range");

    rc = cap_id_map_capid_to_pid(100, &pid);
    TEST_ASSERT(rc != OTSL_OK, "cap_id=100 unmapped");

    return 0;
}

int test_reload_clears_previous(void)
{
    int rc = cap_id_map_load("configs/cap_id_map.json");
    TEST_ASSERT(rc == OTSL_OK, "reload valid config");

    cap_id_t cid;
    rc = cap_id_map_pid_to_capid("Power", &cid);
    TEST_ASSERT(rc == OTSL_OK && cid == 1, "Power still accessible after reload");

    return 0;
}

typedef int (*test_func_t)(void);

int main(void)
{
    test_func_t tests[] = {
        test_load_valid,
        test_pid_to_capid_known,
        test_pid_to_capid_unknown,
        test_capid_to_pid_known,
        test_capid_to_pid_unknown,
        test_reload_clears_previous,
    };
    int n_tests = sizeof(tests) / sizeof(tests[0]);

    for (int i = 0; i < n_tests; i++) {
        printf("  Running test %d/%d...\n", i + 1, n_tests);
        if (tests[i]() == 0) {
            printf("  PASS\n");
        }
    }

    if (s_failures == 0) {
        printf("All %d tests passed.\n", n_tests);
        return 0;
    } else {
        printf("%d test(s) failed.\n", s_failures);
        return 1;
    }
}
