/*
  +--------------------------------------------------------------------------+
  | libcat                                                                   |
  +--------------------------------------------------------------------------+
  | Licensed under the Apache License, Version 2.0 (the "License");          |
  | you may not use this file except in compliance with the License.         |
  | You may obtain a copy of the License at                                  |
  | http://www.apache.org/licenses/LICENSE-2.0                               |
  | Unless required by applicable law or agreed to in writing, software      |
  | distributed under the License is distributed on an "AS IS" BASIS,        |
  | WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied. |
  | See the License for the specific language governing permissions and      |
  | limitations under the License. See accompanying LICENSE file.            |
  +--------------------------------------------------------------------------+
  | Author: Twosee <twosee@php.net>                                          |
  +--------------------------------------------------------------------------+
 */

#include "test.h"

// FIXME: How to watch signal on Windows?
#ifndef CAT_OS_WIN

TEST(cat_signal, wait)
{
    SKIP_IF(has_debugger() || !cat_env_is_true("TEST_SIGNAL", cat_false));
    const std::array<int, 4> signals{ CAT_SIGINT, CAT_SIGTERM, CAT_SIGUSR1, CAT_SIGUSR2 };
    bool killed, wait_done;
    wait_group wg;
    DEFER({
        wg();
        ASSERT_TRUE(wait_done);
    });

    for (int signum : signals) {
        killed = wait_done = false;

        co([&, signum] {
            wg++;
            DEFER(wg--);
            ASSERT_TRUE(cat_signal_wait(signum, TEST_IO_TIMEOUT));
            ASSERT_TRUE(killed);
            wait_done = true;
        });

        ASSERT_TRUE(cat_kill(cat_getpid(), signum));
        killed = true;
        ASSERT_FALSE(wait_done);
    }
}

TEST(cat_signal, wait_multi)
{
    SKIP_IF(has_debugger() || !cat_env_is_true("TEST_SIGNAL", cat_false));
    wait_group wg;
    for (size_t n = TEST_MAX_CONCURRENCY; n--;) {
        co([&] {
            wg++;
            DEFER(wg--);
            ASSERT_TRUE(cat_signal_wait(CAT_SIGUSR1, TEST_IO_TIMEOUT));
        });
    }
    ASSERT_TRUE(cat_kill(cat_getpid(), CAT_SIGUSR1));
}

/* A one shot start let the kernel drop the handler after the first delivery,
 * so a second signal ended the process while another waiter was still armed. */
TEST(cat_signal, a_second_signal_finds_its_handler)
{
    SKIP_IF(has_debugger() || !cat_env_is_true("TEST_SIGNAL", cat_false));
    int woken = 0, waits = 0;
    wait_group wg;
    for (int i = 0; i < 2; i++) {
        co([&] {
            wg++;
            DEFER(wg--);
            for (int round = 0; round < 2; round++) {
                __atomic_add_fetch(&waits, 1, __ATOMIC_SEQ_CST);
                if (cat_signal_wait(CAT_SIGUSR1, TEST_IO_TIMEOUT)) {
                    __atomic_add_fetch(&woken, 1, __ATOMIC_SEQ_CST);
                }
            }
        });
    }

    auto wait_for = [](int *value, int target) {
        for (int i = 0; i < 2000 && __atomic_load_n(value, __ATOMIC_SEQ_CST) < target; i++) {
            cat_time_msleep(1);
        }
        return __atomic_load_n(value, __ATOMIC_SEQ_CST) >= target;
    };

    ASSERT_TRUE(wait_for(&waits, 2));
    ASSERT_TRUE(cat_kill(cat_getpid(), CAT_SIGUSR1));
    ASSERT_TRUE(wait_for(&woken, 2));
    /* both arm again before the second signal, which used to kill the process */
    ASSERT_TRUE(wait_for(&waits, 4));
    ASSERT_TRUE(cat_kill(cat_getpid(), CAT_SIGUSR1));
    ASSERT_TRUE(wait_for(&woken, 4));
}

TEST(cat_signal, invalid_kill)
{
    const std::array<int, 2> invalid_signals{ CAT_SIGKILL, CAT_SIGSTOP };

    for (int signum : invalid_signals) {
        EXPECT_FALSE(cat_signal_wait(signum, TEST_IO_TIMEOUT));
        EXPECT_EQ(CAT_EINVAL, cat_get_last_error_code());
    }
}

TEST(cat_signal, timeout)
{
    ASSERT_FALSE(cat_signal_wait(CAT_SIGUSR1, 1));
    ASSERT_EQ(CAT_ETIMEDOUT, cat_get_last_error_code());
}

TEST(cat_signal, cancel)
{
    cat_coroutine_t *coroutine = co([&] {
        ASSERT_FALSE(cat_signal_wait(CAT_SIGUSR1, TEST_IO_TIMEOUT));
        ASSERT_EQ(CAT_ECANCELED, cat_get_last_error_code());
    });
    cat_coroutine_resume(coroutine, nullptr, nullptr);
}

#include <fstream>
#include <sys/resource.h>

#if GTEST_HAS_DEATH_TEST
TEST(cat_signal, init_failure_frees_handle)
{
    ASSERT_EXIT(([&] {
        struct rlimit original;
        if (getrlimit(RLIMIT_NOFILE, &original) != 0) {
            std::exit(2);
        }
        int saved_pipefd0 = CAT_EVENT_G(loop).signal_pipefd[0];
        int saved_pipefd1 = CAT_EVENT_G(loop).signal_pipefd[1];
        CAT_EVENT_G(loop).signal_pipefd[0] = -1;
        CAT_EVENT_G(loop).signal_pipefd[1] = -1;

        struct rlimit low_fds = original;
        low_fds.rlim_cur = 0;
        if (setrlimit(RLIMIT_NOFILE, &low_fds) != 0) {
            low_fds.rlim_cur = 1;
            if (setrlimit(RLIMIT_NOFILE, &low_fds) != 0) {
                std::exit(3);
            }
        }
        cat_bool_t ok = cat_signal_wait(CAT_SIGUSR1, TEST_IO_TIMEOUT);
        cat_errno_t err = cat_get_last_error_code();
        (void) setrlimit(RLIMIT_NOFILE, &original);
        CAT_EVENT_G(loop).signal_pipefd[0] = saved_pipefd0;
        CAT_EVENT_G(loop).signal_pipefd[1] = saved_pipefd1;

        if (ok || err != CAT_EMFILE) {
            std::exit(4);
        }
        std::exit(0);
    }()), testing::ExitedWithCode(0), "");
}
#endif

TEST(cat_signal, send_failed)
{
    ASSERT_FALSE(cat_kill(INT_MAX, CAT_SIGTERM));
    ASSERT_EQ(cat_get_last_error_code(), CAT_ESRCH);
    ASSERT_FALSE(cat_kill(cat_getpid(), INT_MAX));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);
#ifdef CAT_OS_LINUX
    std::ifstream proc_file("/proc/1/status");
    if (proc_file.good()) {
        std::string line;
        getline(proc_file, line);
        if (line.find("systemd") != std::string::npos) {
            ASSERT_FALSE(cat_kill(1, CAT_SIGTERM));
            ASSERT_EQ(cat_get_last_error_code(), CAT_EPERM);
        }
    }
#endif
}

#endif
