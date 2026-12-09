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
  | Author: Twosee <twose@qq.com>                                            |
  +--------------------------------------------------------------------------+
 */

#include "test.h"

TEST(cat_process, echo)
{
#ifdef CAT_OS_WIN
    const char *args[] = { "cmd.exe", "/c", "echo", "Hello libcat", NULL };
#else
    const char *args[] = { "/bin/echo", "Hello libcat", NULL };
    if (!file_exists(args[0])) {
        args[0] = "/usr/bin/echo";
    }
    SKIP_IF(!file_exists(args[0]));
#endif
    cat_process_t *process;
    cat_process_options_t options = { nullptr };
    cat_process_stdio_container_t stdio[3] = { { 0 } };

    options.file = args[0];
    options.args = args;

    stdio[0].flags = CAT_PROCESS_STDIO_FLAG_IGNORE;
    stdio[1].flags = CAT_PROCESS_STDIO_FLAG_INHERIT_FD;
    stdio[1].data.fd = CAT_STDOUT_FILENO;
    stdio[2].flags = CAT_PROCESS_STDIO_FLAG_INHERIT_FD;
    stdio[2].data.fd = CAT_STDERR_FILENO;
    options.stdio = stdio;
    options.stdio_count = CAT_ARRAY_SIZE(stdio);

    testing::internal::CaptureStdout();
    ([&] {
        ASSERT_NE((process = cat_process_run(&options)), nullptr);
        DEFER(cat_process_close(process));
        ASSERT_TRUE(cat_process_wait_ex(process, TEST_IO_TIMEOUT));
    })();
    std::string output = testing::internal::GetCapturedStdout();
    ASSERT_NE(output.find("Hello libcat"), std::string::npos);
}

/* uv_spawn() removes the handle from the loop queue when it fails, so a failed
 * cat_process_run() must not close that handle: closing it makes the loop remove the node
 * a second time and leaves the queue pointing at freed memory, which the next socket that
 * is created and closed walks into */

TEST(cat_process, spawn_failure_leaves_the_loop_queue_intact)
{
    for (cat_socket_type_t type : {
        CAT_SOCKET_TYPE_UDP,
        CAT_SOCKET_TYPE_UDP4,
        CAT_SOCKET_TYPE_TCP,
        CAT_SOCKET_TYPE_TCP4,
        CAT_SOCKET_TYPE_PIPE,
    }) {
        SCOPED_TRACE(type);

        /* the socket stays alive while the process fails, because its close releases the
         * memory that a corrupted loop handle queue keeps pointing at */
        cat_socket_t *socket = cat_socket_create(nullptr, type);
        ASSERT_NE(socket, nullptr);

        cat_process_options_t options = { nullptr };
        const char *args[] = { "/asdfghjkl", NULL };
        options.file = args[0];
        options.args = args;
        options.stdio_count = 1;
        cat_process_stdio_container_t stdio[1] = { { 0 } };
        stdio[0].flags = CAT_PROCESS_STDIO_FLAG_INHERIT_FD;
        stdio[0].data.fd = CAT_OS_INVALID_FD;
        options.stdio = stdio;

        ASSERT_EQ(cat_process_run(&options), nullptr);
        ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);
        ASSERT_TRUE(cat_time_delay(0));
        ASSERT_TRUE(cat_socket_close(socket));

        /* a second round proves the queue stayed usable for the handles after it */
        cat_socket_t *again = cat_socket_create(nullptr, type);
        ASSERT_NE(again, nullptr);
        ASSERT_TRUE(cat_time_delay(0));
        ASSERT_TRUE(cat_socket_close(again));
    }
}

/* A stdio stream that the process owns must not stay registered in the loop when the
 * spawn fails: the stream outlives the freed cat_process_t and the loop walks it during
 * shutdown, and the failed spawn also leaves the process handle in the queue unless the
 * exec failure removes it */

TEST(cat_process, failed_spawn_leaves_no_stdio_stream_behind)
{
    for (auto stdio_flags : {
        (cat_process_stdio_flags_t) (CAT_PROCESS_STDIO_FLAG_CREATE_PIPE | CAT_PROCESS_STDIO_FLAG_READABLE_PIPE),
        (cat_process_stdio_flags_t) (CAT_PROCESS_STDIO_FLAG_CREATE_PIPE | CAT_PROCESS_STDIO_FLAG_WRITABLE_PIPE),
        (cat_process_stdio_flags_t) CAT_PROCESS_STDIO_FLAG_INHERIT_STREAM,
    }) {
        SCOPED_TRACE(stdio_flags);

        cat_socket_t *stream = cat_socket_create(nullptr, CAT_SOCKET_TYPE_PIPE);
        ASSERT_NE(stream, nullptr);

        cat_process_options_t options = { nullptr };
        const char *args[] = { "/asdfghjkl", NULL };
        options.file = args[0];
        options.args = args;
        options.stdio_count = 1;
        cat_process_stdio_container_t stdio[1] = { { 0 } };
        stdio[0].flags = stdio_flags;
        stdio[0].data.stream = stream;
        options.stdio = stdio;

        ASSERT_EQ(cat_process_run(&options), nullptr);
        /* a stream that is not a stream is rejected before spawn, and the spawn itself
         * fails on the missing executable */
        ASSERT_EQ(cat_get_last_error_code(),
            stdio_flags == CAT_PROCESS_STDIO_FLAG_INHERIT_STREAM ? CAT_EINVAL : CAT_ENOENT);
        ASSERT_TRUE(cat_time_delay(0));

        /* the stream is still owned by the caller and must still be usable */
        ASSERT_TRUE(cat_socket_is_available(stream));
        ASSERT_TRUE(cat_socket_close(stream));

        /* a handle created after the failure proves the queue is still intact */
        cat_socket_t *again = cat_socket_create(nullptr, CAT_SOCKET_TYPE_PIPE);
        ASSERT_NE(again, nullptr);
        ASSERT_TRUE(cat_time_delay(0));
        ASSERT_TRUE(cat_socket_close(again));
    }
}

TEST(cat_process, invalid_stream)
{
    cat_process_options_t options = { nullptr };
    const char *args[] = { "/asdfghjkl", NULL };
    options.file = args[0];
    options.args = args;

    cat_socket_t *non_stream;
    ASSERT_NE(non_stream = cat_socket_create(nullptr, CAT_SOCKET_TYPE_UDP), nullptr);
    DEFER(cat_socket_close(non_stream));

    cat_process_stdio_container_t stdio[1];
    stdio[0].flags = CAT_PROCESS_STDIO_FLAG_INHERIT_STREAM;
    stdio[0].data.stream = non_stream;
    options.stdio = stdio;
    options.stdio_count = 1;

    ASSERT_EQ(cat_process_run(&options), nullptr);
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);
}

TEST(cat_process, run_failed)
{
    cat_process_options_t options = { nullptr };
    options.file = "/asdfghjkl";
    options.args = NULL;

    cat_process_stdio_container_t stdio[1];
    stdio[0].flags = CAT_PROCESS_STDIO_FLAG_INHERIT_FD;
    stdio[0].data.fd = CAT_OS_INVALID_FD;
    options.stdio = stdio;
    options.stdio_count = 1;

    ASSERT_EQ(cat_process_run(&options), nullptr);
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);
}

#define TEST_PROCESS_START(test_suite_name, test_name, child) \
TEST(test_suite_name, test_name) { \
    if (cat_env_is_true("TEST_CAT_PROCESS_IS_CHILD", cat_false)) { \
        child(); \
        return; \
    } \
    \
    const cat_const_string_t *exepath; \
    ASSERT_NE(exepath = cat_exepath(), nullptr); \
    \
    cat_socket_t *pipe_stdin; \
    ASSERT_NE(pipe_stdin = cat_socket_create(nullptr, CAT_SOCKET_TYPE_PIPE), nullptr); \
    DEFER2(cat_socket_close(pipe_stdin), 1); \
    \
    cat_socket_t *pipe_stdout; \
    ASSERT_NE(pipe_stdout = cat_socket_create(nullptr, CAT_SOCKET_TYPE_PIPE), nullptr); \
    DEFER2(cat_socket_close(pipe_stdout), 2); \
    \
    cat_socket_t *pipe_stderr; \
    ASSERT_NE(pipe_stderr = cat_socket_create(nullptr, CAT_SOCKET_TYPE_PIPE), nullptr); \
    DEFER2(cat_socket_close(pipe_stderr), 3); \
    \
    cat_process_t *process; \
    cat_process_options_t options = { nullptr }; \
    const char *args[] = { exepath->data, "--gtest_filter=cat_process." #test_name, NULL }; \
    const char *env[] = { "TEST_CAT_PROCESS_IS_CHILD=1", NULL }; \
    cat_process_stdio_container_t stdio[3] = { { 0 } }; \
    \
    options.file = args[0]; \
    options.args = args; \
    options.env = env; \
    \
    stdio[0].flags = CAT_PROCESS_STDIO_FLAG_CREATE_PIPE | CAT_PROCESS_STDIO_FLAG_READABLE_PIPE; \
    stdio[0].data.stream = pipe_stdin; \
    stdio[1].flags = CAT_PROCESS_STDIO_FLAG_CREATE_PIPE | CAT_PROCESS_STDIO_FLAG_WRITABLE_PIPE; \
    stdio[1].data.stream = pipe_stdout; \
    stdio[2].flags = CAT_PROCESS_STDIO_FLAG_CREATE_PIPE | CAT_PROCESS_STDIO_FLAG_WRITABLE_PIPE; \
    stdio[2].data.stream = pipe_stderr; \
    options.stdio = stdio; \
    options.stdio_count = CAT_ARRAY_SIZE(stdio); \
    \
    ASSERT_NE((process = cat_process_run(&options)), nullptr); \
    DEFER2(cat_process_close(process), 4); \

#define TEST_PROCESS_END() \
}

#define GREETING_STRING "Hello libcat"

static void greeter()
{
    fprintf(stderr, GREETING_STRING);
}

static bool wait_for_greetings(cat_socket_t *pipe)
{
    bool ret = false;
    ([&] {
        char buffer[CAT_STRLEN(GREETING_STRING)];
        ssize_t nread = cat_socket_read(pipe, CAT_STRS(buffer));
        ASSERT_EQ(nread, sizeof(buffer));
        ASSERT_EQ(std::string(buffer, nread), std::string(GREETING_STRING));
        ret = true;
    })();
    return ret;
}

TEST_PROCESS_START(cat_process, greeter, greeter) {
    ASSERT_TRUE(wait_for_greetings(pipe_stderr));
    ASSERT_GT(cat_process_get_pid(process), 0);
    ASSERT_TRUE(cat_process_wait_ex(process, TEST_IO_TIMEOUT));
    ASSERT_TRUE(cat_process_has_exited(process));
    ASSERT_EQ(cat_process_get_exit_status(process), 0);
    ASSERT_EQ(cat_process_get_term_signal(process), 0);
} TEST_PROCESS_END()

TEST_PROCESS_START(cat_process, multi_wait, greeter) {
    ASSERT_TRUE(wait_for_greetings(pipe_stderr));
    wait_group wg;
    for (int n = 10; n--;) {
        co([&] {
            wg++;
            DEFER(wg--);
            ASSERT_TRUE(cat_process_wait_ex(process, TEST_IO_TIMEOUT));
            ASSERT_TRUE(cat_process_has_exited(process));
        });
    }
} TEST_PROCESS_END()

TEST_PROCESS_START(cat_process, kill, [] {
    greeter();
    cat_sys_sleep(TEST_IO_TIMEOUT * 10);
}) {
    ASSERT_TRUE(wait_for_greetings(pipe_stderr));
#ifdef CAT_OS_UNIX_LIKE
    {
        cat_pid_t pid = process->u.process.pid;
        process->u.process.pid = (cat_pid_t) INT_MAX;
        ASSERT_FALSE(cat_process_kill(process, CAT_SIGTERM));
        ASSERT_EQ(cat_get_last_error_code(), CAT_ESRCH);
        process->u.process.pid = pid;
    }
#endif
    ASSERT_FALSE(cat_process_has_exited(process));
#ifdef CAT_OS_WIN
    /* Windows does not map SIGTERM, so the kill uses the signal that it maps */
    ASSERT_FALSE(cat_process_kill(process, CAT_SIGTERM));
    ASSERT_EQ(cat_get_last_error_code(), CAT_ENOSYS);
    ASSERT_TRUE(cat_process_kill(process, CAT_SIGKILL));
#else
    ASSERT_TRUE(cat_process_kill(process, CAT_SIGTERM));
#endif
    ASSERT_TRUE(cat_process_wait_ex(process, TEST_IO_TIMEOUT));
    ASSERT_FALSE(cat_process_kill(process, CAT_SIGTERM));
    ASSERT_EQ(cat_get_last_error_code(), CAT_ESRCH);
#ifndef CAT_OS_WIN
    ASSERT_EQ(cat_process_get_exit_status(process), 0);
    ASSERT_EQ(cat_process_get_term_signal(process), CAT_SIGTERM);
#else
    /* it seems that exit status will be 1
     * if the process was terminated on Windows */
    ASSERT_EQ(cat_process_get_exit_status(process), 1);
    ASSERT_EQ(cat_process_get_term_signal(process), CAT_SIGKILL);
#endif
} TEST_PROCESS_END();

/* The Windows process group flag is accepted on every platform. A Unix-like
 * platform ignores it, and the child still runs. */
TEST(cat_process, new_process_group_flag_spawns_the_child)
{
    if (cat_env_is_true("TEST_CAT_PROCESS_IS_CHILD", cat_false)) {
        exit(7);
        return;
    }

    const cat_const_string_t *exepath;
    ASSERT_NE(exepath = cat_exepath(), nullptr);

    const char *args[] = {
        exepath->data,
        "--gtest_filter=cat_process.new_process_group_flag_spawns_the_child",
        NULL,
    };
    const char *env[] = { "TEST_CAT_PROCESS_IS_CHILD=1", NULL };
    cat_process_stdio_container_t stdio[3] = { { 0 } };
    stdio[0].flags = CAT_PROCESS_STDIO_FLAG_IGNORE;
    stdio[1].flags = CAT_PROCESS_STDIO_FLAG_IGNORE;
    stdio[2].flags = CAT_PROCESS_STDIO_FLAG_IGNORE;

    cat_process_options_t options = { nullptr };
    options.file = args[0];
    options.args = args;
    options.env = env;
    options.stdio = stdio;
    options.stdio_count = CAT_ARRAY_SIZE(stdio);
    options.flags = CAT_PROCESS_FLAG_WINDOWS_NEW_PROCESS_GROUP;

    cat_process_t *process;
    ASSERT_NE(process = cat_process_run(&options), nullptr);
    DEFER(cat_process_close(process));

    ASSERT_TRUE(cat_process_wait_ex(process, TEST_IO_TIMEOUT));
    ASSERT_TRUE(cat_process_has_exited(process));
    ASSERT_EQ(cat_process_get_exit_status(process), 7);
}

/* A normal exit reports the exit code and no signal. */
TEST_PROCESS_START(cat_process, status_of_a_normal_exit, [] {
    exit(7);
}) {
    ASSERT_TRUE(cat_process_wait_ex(process, TEST_IO_TIMEOUT));
    cat_process_status_t status = cat_process_get_status(process);
    ASSERT_TRUE(status.exited);
    ASSERT_FALSE(status.signaled);
    ASSERT_EQ(status.exit_code, 7);
    ASSERT_EQ(status.term_signal, -1);
} TEST_PROCESS_END();

/* A killed process reports the signal and no exit code. */
TEST_PROCESS_START(cat_process, status_of_a_killed_process, [] {
    greeter();
    cat_sys_sleep(TEST_IO_TIMEOUT * 10);
}) {
    ASSERT_TRUE(wait_for_greetings(pipe_stderr));
    ASSERT_TRUE(cat_process_kill(process, CAT_SIGKILL));
    ASSERT_TRUE(cat_process_wait_ex(process, TEST_IO_TIMEOUT));
    cat_process_status_t status = cat_process_get_status(process);
    ASSERT_TRUE(status.exited);
    ASSERT_TRUE(status.signaled);
    ASSERT_EQ(status.exit_code, -1);
    ASSERT_EQ(status.term_signal, CAT_SIGKILL);
} TEST_PROCESS_END();

/* A process that still runs reports neither a code nor a signal. */
TEST_PROCESS_START(cat_process, status_of_a_running_process, [] {
    greeter();
    cat_sys_sleep(TEST_IO_TIMEOUT * 10);
}) {
    ASSERT_TRUE(wait_for_greetings(pipe_stderr));
    cat_process_status_t status = cat_process_get_status(process);
    ASSERT_FALSE(status.exited);
    ASSERT_FALSE(status.signaled);
    ASSERT_EQ(status.exit_code, -1);
    ASSERT_EQ(status.term_signal, -1);
    /* the kill only cleans up, and SIGKILL is the one signal both platforms map */
    ASSERT_TRUE(cat_process_kill(process, CAT_SIGKILL));
    ASSERT_TRUE(cat_process_wait_ex(process, TEST_IO_TIMEOUT));
} TEST_PROCESS_END();

TEST_PROCESS_START(cat_process, cancel_wait, [] {
    do {
        char buffer[CAT_STRLEN(GREETING_STRING) + 1];
        char *line = fgets(CAT_STRS(buffer), stdin);
        ASSERT_EQ(line, buffer);
        ASSERT_EQ(strlen(line), CAT_STRLEN(GREETING_STRING));
        ASSERT_STREQ(line, GREETING_STRING);
    } while (0);
    greeter();
}) {
    cat_coroutine_t *coroutine = co([&] {
        ASSERT_FALSE(cat_process_wait_ex(process, TEST_IO_TIMEOUT));
        ASSERT_EQ(cat_get_last_error_code(), CAT_ECANCELED);
    });
    ASSERT_TRUE(cat_coroutine_resume(coroutine, nullptr, nullptr));
    ASSERT_TRUE(cat_socket_send(pipe_stdin, CAT_STRS(GREETING_STRING)));
    ASSERT_TRUE(wait_for_greetings(pipe_stderr));
    ASSERT_TRUE(cat_process_wait(process));
    ASSERT_TRUE(cat_process_has_exited(process));
} TEST_PROCESS_END();

TEST_PROCESS_START(cat_process, exit_1, [] {
    exit(1);
}) {
    ASSERT_TRUE(cat_process_wait_ex(process, TEST_IO_TIMEOUT));
    ASSERT_TRUE(cat_process_has_exited(process));
    ASSERT_EQ(cat_process_get_exit_status(process), 1);
    ASSERT_EQ(cat_process_get_term_signal(process), 0);
} TEST_PROCESS_END();

/* Close is refused while a coroutine waits for the process, because the object
 * goes away in the close callback. */
TEST_PROCESS_START(cat_process, close_with_a_waiter_is_refused, [] {
    greeter();
    cat_sys_sleep(TEST_IO_TIMEOUT * 10);
}) {
    ASSERT_TRUE(wait_for_greetings(pipe_stderr));

    bool wait_done = false;
    cat_coroutine_t *waiter = co([&] {
        ASSERT_TRUE(cat_process_wait_ex(process, TEST_IO_TIMEOUT));
        wait_done = true;
    });
    ASSERT_NE(waiter, nullptr);

    ASSERT_FALSE(cat_process_close(process));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EBUSY);

    /* the object is untouched, so the wait and the close still work */
    ASSERT_TRUE(cat_process_kill(process, CAT_SIGKILL));
    ASSERT_TRUE(cat_process_wait_ex(process, TEST_IO_TIMEOUT));
    ASSERT_TRUE(wait_done);
    ASSERT_TRUE(cat_process_has_exited(process));
} TEST_PROCESS_END();

/* A child that the close tests spawn without the test macros: the macros close
 * the object at the end, and these tests release it themselves. */
TEST(cat_process, close_child)
{
    if (!cat_env_is_true("TEST_CAT_PROCESS_IS_CHILD", cat_false)) {
        GTEST_SKIP() << "Only runs as a child process";
    }

    cat_sys_sleep(5000);
    exit(0);
}

static cat_process_t *run_close_child(void)
{
    const cat_const_string_t *exepath = cat_exepath();
    if (exepath == nullptr) {
        return nullptr;
    }

    const char *args[] = {
        exepath->data,
        "--gtest_filter=cat_process.close_child",
        NULL,
    };
    const char *env[] = { "TEST_CAT_PROCESS_IS_CHILD=1", NULL };
    cat_process_stdio_container_t stdio[3] = { { 0 } };
    stdio[0].flags = CAT_PROCESS_STDIO_FLAG_IGNORE;
    stdio[1].flags = CAT_PROCESS_STDIO_FLAG_IGNORE;
    stdio[2].flags = CAT_PROCESS_STDIO_FLAG_IGNORE;

    cat_process_options_t options = { nullptr };
    options.file = args[0];
    options.args = args;
    options.env = env;
    options.stdio = stdio;
    options.stdio_count = CAT_ARRAY_SIZE(stdio);

    return cat_process_run(&options);
}

/* Close on a running process keeps it running, and the exit callback reaps it. */
TEST(cat_process, close_a_running_process_reaps_it_later)
{
    cat_process_t *process;
    ASSERT_NE(process = run_close_child(), nullptr);
    cat_pid_t pid = cat_process_get_pid(process);

    ASSERT_TRUE(cat_process_close(process));

    /* the object belongs to the loop now, and the process still runs */
    ASSERT_TRUE(cat_kill_ex(pid, 0));

    ASSERT_TRUE(cat_kill_ex(pid, CAT_SIGKILL));
    bool reaped = false;
    for (cat_timeout_t waited = 0; waited < TEST_IO_TIMEOUT; waited += 10) {
        if (!cat_kill_ex(pid, 0)) {
            reaped = true;
            break;
        }
        ASSERT_TRUE(cat_time_delay(10));
    }
    ASSERT_TRUE(reaped);
}

/* The object is not usable after a close, and the close happens once. */
TEST(cat_process, wait_after_close_is_refused)
{
    cat_process_t *process;
    ASSERT_NE(process = run_close_child(), nullptr);
    cat_pid_t pid = cat_process_get_pid(process);

    ASSERT_TRUE(cat_process_close(process));

    ASSERT_FALSE(cat_process_close(process));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);
    ASSERT_FALSE(cat_process_wait_ex(process, 10));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);
    ASSERT_FALSE(cat_process_kill(process, CAT_SIGKILL));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);

    /* stop the child by pid, the exit callback reaps and frees it */
    ASSERT_TRUE(cat_kill_ex(pid, CAT_SIGKILL));
    bool reaped = false;
    for (cat_timeout_t waited = 0; waited < TEST_IO_TIMEOUT; waited += 10) {
        if (!cat_kill_ex(pid, 0)) {
            reaped = true;
            break;
        }
        ASSERT_TRUE(cat_time_delay(10));
    }
    ASSERT_TRUE(reaped);
}

/* Signal zero asks whether the process is still there, and changes nothing. */
TEST(cat_process, kill_ex_zero_checks_a_running_process)
{
    ASSERT_TRUE(cat_kill_ex(cat_getpid(), 0));
}

/* A pid that belongs to no process is reported, not guessed. */
TEST(cat_process, kill_ex_zero_reports_a_missing_process)
{
    ASSERT_FALSE(cat_kill_ex((cat_pid_t) INT_MAX, 0));
    ASSERT_EQ(cat_get_last_error_code(), CAT_ESRCH);
}

#ifdef CAT_OS_UNIX_LIKE
/* A signal that the platform maps reaches the child and ends it. */
TEST(cat_process, kill_ex_terminates_a_child)
{
    pid_t pid = fork();
    ASSERT_GE(pid, 0);
    if (pid == 0) {
        usleep(200 * 1000);
        _exit(0);
    }

    bool reaped = false;
    DEFER(if (!reaped) {
        kill(pid, SIGKILL);
        waitpid(pid, nullptr, 0);
    });

    ASSERT_TRUE(cat_kill_ex(pid, CAT_SIGTERM));

    int status = 0;
    ASSERT_EQ(cat_os_waitpid_ex(pid, &status, 0, TEST_IO_TIMEOUT), pid);
    reaped = true;
    ASSERT_TRUE(WIFSIGNALED(status));
    ASSERT_EQ(WTERMSIG(status), CAT_SIGTERM);
}
#endif

#ifdef CAT_OS_WIN

static volatile LONG ctrl_event_received = 0;

static BOOL WINAPI ctrl_event_handler(DWORD type)
{
    if (type != CTRL_C_EVENT && type != CTRL_BREAK_EVENT) {
        return FALSE;
    }

    InterlockedExchange(&ctrl_event_received, 1);

    return TRUE;
}

/* A console break event reaches the child group, and the child handles it. */
TEST(cat_process, kill_ex_sends_a_console_control_event)
{
    if (cat_env_is_true("TEST_CAT_PROCESS_IS_CHILD", cat_false)) {
        if (!SetConsoleCtrlHandler(ctrl_event_handler, TRUE)) {
            exit(1);
        }
        greeter();
        for (int round = 0; round < 1000; round++) {
            if (InterlockedCompareExchange(&ctrl_event_received, 0, 0) != 0) {
                exit(42);
            }
            cat_sys_sleep(10);
        }
        exit(55);
    }

    if (GetConsoleWindow() == NULL) {
        SKIP_IF_(1, "The test needs a console");
    }

    const cat_const_string_t *exepath;
    ASSERT_NE(exepath = cat_exepath(), nullptr);

    const char *args[] = {
        exepath->data,
        "--gtest_filter=cat_process.kill_ex_sends_a_console_control_event",
        NULL,
    };
    const char *env[] = { "TEST_CAT_PROCESS_IS_CHILD=1", NULL };
    cat_socket_t *pipe_stdout;
    cat_socket_t *pipe_stderr;
    ASSERT_NE(pipe_stdout = cat_socket_create(nullptr, CAT_SOCKET_TYPE_PIPE), nullptr);
    DEFER(cat_socket_close(pipe_stdout));
    ASSERT_NE(pipe_stderr = cat_socket_create(nullptr, CAT_SOCKET_TYPE_PIPE), nullptr);
    DEFER(cat_socket_close(pipe_stderr));

    cat_process_stdio_container_t stdio[3] = { { 0 } };
    stdio[0].flags = CAT_PROCESS_STDIO_FLAG_IGNORE;
    stdio[1].flags = CAT_PROCESS_STDIO_FLAG_CREATE_PIPE | CAT_PROCESS_STDIO_FLAG_WRITABLE_PIPE;
    stdio[1].data.stream = pipe_stdout;
    stdio[2].flags = CAT_PROCESS_STDIO_FLAG_CREATE_PIPE | CAT_PROCESS_STDIO_FLAG_WRITABLE_PIPE;
    stdio[2].data.stream = pipe_stderr;

    cat_process_options_t options = { nullptr };
    options.file = args[0];
    options.args = args;
    options.env = env;
    options.stdio = stdio;
    options.stdio_count = CAT_ARRAY_SIZE(stdio);
    options.flags = CAT_PROCESS_FLAG_WINDOWS_NEW_PROCESS_GROUP;

    cat_process_t *process;
    ASSERT_NE(process = cat_process_run(&options), nullptr);
    DEFER(cat_process_close(process));

    ASSERT_TRUE(wait_for_greetings(pipe_stderr));

    ASSERT_TRUE(cat_process_kill(process, CAT_SIGBREAK));
    ASSERT_TRUE(cat_process_wait_ex(process, TEST_IO_TIMEOUT));

    cat_process_status_t status = cat_process_get_status(process);
    ASSERT_TRUE(status.exited);
    ASSERT_EQ(status.exit_code, 42);
}

/* A Ctrl+C event can not be limited to a process group, so SIGINT terminates. */
TEST(cat_process, kill_ex_sigint_terminates_the_child)
{
    if (cat_env_is_true("TEST_CAT_PROCESS_SLEEPING_CHILD", cat_false)) {
        cat_sys_sleep(10000);
        exit(55);
    }

    const cat_const_string_t *exepath;
    ASSERT_NE(exepath = cat_exepath(), nullptr);

    const char *args[] = {
        exepath->data,
        "--gtest_filter=cat_process.kill_ex_sigint_terminates_the_child",
        NULL,
    };
    const char *env[] = { "TEST_CAT_PROCESS_SLEEPING_CHILD=1", NULL };

    cat_process_options_t options = { nullptr };
    options.file = args[0];
    options.args = args;
    options.env = env;
    options.flags = CAT_PROCESS_FLAG_WINDOWS_NEW_PROCESS_GROUP;

    cat_process_t *process;
    ASSERT_NE(process = cat_process_run(&options), nullptr);
    DEFER(cat_process_close(process));

    ASSERT_TRUE(cat_process_kill(process, CAT_SIGINT));
    ASSERT_TRUE(cat_process_wait_ex(process, TEST_IO_TIMEOUT));

    cat_process_status_t status = cat_process_get_status(process);
    ASSERT_TRUE(status.exited);
    ASSERT_TRUE(status.signaled);
    ASSERT_EQ(status.term_signal, CAT_SIGINT);
    ASSERT_EQ(status.exit_code, -1);
}

/* Windows does not map SIGTERM, by design. */
TEST(cat_process, kill_ex_rejects_sigterm_on_windows)
{
    ASSERT_FALSE(cat_kill_ex(cat_getpid(), CAT_SIGTERM));
    ASSERT_EQ(cat_get_last_error_code(), CAT_ENOSYS);
}

#endif

/* A spawn starts the child and then fails to attach a stdio pipe. The handle is
 * already in the loop, so freeing the object would leave a dangling queue node
 * for the next SIGCHLD walk. */
TEST(cat_process, spawn_failure_after_exec_keeps_the_running_handle)
{
    if (!file_exists("/bin/true")) {
        GTEST_SKIP() << "/bin/true is not available";
    }

    /* libuv requires a named pipe for CREATE_PIPE; a bound pipe already owns an
     * fd, so opening it for the child fails after the child was started */
    std::string path = get_random_path();
    cat_socket_t pipe;
    ASSERT_EQ(cat_socket_create(&pipe, CAT_SOCKET_TYPE_PIPE), &pipe);
    DEFER(cat_fs_unlink(path.c_str()));
    DEFER(cat_socket_close(&pipe));
    ASSERT_TRUE(cat_socket_bind_to(&pipe, path.data(), path.length(), 0));

    const char *args[] = { "/bin/true", NULL };
    cat_process_options_t options = { nullptr };
    options.file = args[0];
    options.args = args;
    cat_process_stdio_container_t stdio[1] = { { 0 } };
    stdio[0].flags = CAT_PROCESS_STDIO_FLAG_CREATE_PIPE | CAT_PROCESS_STDIO_FLAG_READABLE_PIPE;
    stdio[0].data.stream = &pipe;
    options.stdio = stdio;
    options.stdio_count = 1;

    ASSERT_EQ(cat_process_run(&options), nullptr);
    ASSERT_EQ(cat_get_last_error_code(), CAT_EBUSY);

    /* run the loop so the child is reaped and the process queue is walked */
    for (int i = 0; i < 500; i++) {
        ASSERT_TRUE(cat_time_delay(1));
    }
}

TEST(cat_process, run_rejects_a_negative_stdio_count)
{
    const char *args[] = { "/bin/true", NULL };
    cat_process_options_t options = { nullptr };
    options.file = args[0];
    options.args = args;
    options.stdio = NULL;
    options.stdio_count = -1;

    ASSERT_EQ(cat_process_run(&options), nullptr);
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);
}

TEST(cat_process, close_an_exited_process_refuses_the_second_close)
{
#ifdef CAT_OS_WIN
    const char *args[] = { "cmd.exe", "/c", "exit", "0", NULL };
#else
    const char *args[] = { "/bin/true", NULL };
    if (!file_exists(args[0])) {
        args[0] = "/usr/bin/true";
    }
    if (!file_exists(args[0])) {
        GTEST_SKIP() << "true is not available";
    }
#endif
    cat_process_options_t options = { nullptr };
    options.file = args[0];
    options.args = args;

    cat_process_t *process;
    ASSERT_NE(process = cat_process_run(&options), nullptr);
    ASSERT_TRUE(cat_process_wait_ex(process, TEST_IO_TIMEOUT));

    /* the first close hands the handle to the loop, the second must not close it
     * again */
    ASSERT_TRUE(cat_process_close(process));
    ASSERT_FALSE(cat_process_close(process));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);

    /* let the loop run the close callback that frees the object */
    ASSERT_TRUE(cat_time_delay(10));
}

TEST(cat_process, null_handles_are_refused)
{
    ASSERT_FALSE(cat_process_wait_ex(nullptr, 0));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);

    ASSERT_FALSE(cat_process_kill(nullptr, CAT_SIGTERM));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);
}
