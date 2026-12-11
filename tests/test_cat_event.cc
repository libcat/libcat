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
  |         codinghuang <2812240764@qq.com>                                  |
  +--------------------------------------------------------------------------+
 */

#include "test.h"
#include "cat_thread_sync.h"

#ifndef CAT_OS_WIN
TEST(cat_event, fork)
{
    // it should has not effect for anything
    cat_event_fork();
}
#endif

TEST(cat_event, defer)
{
    bool done = false;
    cat_event_loop_defer_task_t * task =
        cat_event_loop_defer_task_create([](cat_event_loop_defer_task_t *task, cat_data_t *data) {
            *((bool *) data) = true;
        }, &done);
    ASSERT_NE(task, nullptr);
    DEFER(cat_event_loop_defer_task_close(task));
    ASSERT_TRUE(cat_time_delay(0));
    ASSERT_TRUE(done);
}

TEST(cat_event, defer_in_defer)
{
    uint64_t round = cat_event_get_round();
    bool done1 = false;
    bool done2 = false;
    bool done3 = false;
    ASSERT_TRUE(defer([&] {
        ASSERT_TRUE(defer([&] {
            ASSERT_TRUE(defer([&] {
                ASSERT_EQ(cat_event_get_round(), round + 3);
                done3 = true;
            }));
            ASSERT_EQ(cat_event_get_round(), round + 2);
            done2 = true;
        }));
        ASSERT_EQ(cat_event_get_round(), round + 1);
        done1 = true;
    }));
    ASSERT_TRUE(cat_time_delay(0));
    ASSERT_TRUE(done1);
    ASSERT_TRUE(cat_time_delay(0));
    ASSERT_TRUE(done2);
    ASSERT_TRUE(cat_time_delay(0));
    ASSERT_TRUE(done3);
}

TEST(cat_event, defer_not_blocking)
{
    ASSERT_TRUE(cat_coroutine_wait_all());
    ASSERT_TRUE(defer([]{}));
    ASSERT_TRUE(cat_coroutine_wait_all()); // not blocking
}

/** defer tasks should make backend time be zero,
 * io defer tasks should have no affect on backend time. */
TEST(cat_event, defer_backend_time)
{
    ASSERT_TRUE(cat_coroutine_wait_all());
    ASSERT_TRUE(defer([]{}));
    ASSERT_EQ(uv_backend_timeout(&CAT_EVENT_G(loop)), 0);

    ASSERT_TRUE(cat_coroutine_wait_all());
    co([] {
        ASSERT_TRUE(cat_time_delay(1));
    });
    ASSERT_EQ(uv_backend_timeout(&CAT_EVENT_G(loop)), 1);
    ASSERT_TRUE(defer([]{}));
    ASSERT_EQ(uv_backend_timeout(&CAT_EVENT_G(loop)), 0);

    ASSERT_TRUE(cat_coroutine_wait_all());
    ASSERT_NE(cat_event_io_defer_task_create([](cat_event_io_defer_task_t *task, cat_data_t *data) {
        cat_event_io_defer_task_close(task);
    }, nullptr), nullptr);
    ASSERT_EQ(uv_backend_timeout(&CAT_EVENT_G(loop)), 0);

    ASSERT_TRUE(cat_coroutine_wait_all());
    co([] {
        ASSERT_TRUE(cat_time_delay(1));
    });
    ASSERT_EQ(uv_backend_timeout(&CAT_EVENT_G(loop)), 1);
    ASSERT_NE(cat_event_io_defer_task_create([](cat_event_io_defer_task_t *task, cat_data_t *data) {
        cat_event_io_defer_task_close(task);
    }, nullptr), nullptr);
    ASSERT_EQ(uv_backend_timeout(&CAT_EVENT_G(loop)), 1);
}

TEST(cat_event, defer_order)
{
    int i;

    ASSERT_TRUE(cat_coroutine_wait_all());

    i = 0;
    ASSERT_TRUE(defer([&i]{
        ASSERT_EQ(i, 0);
        i = 1;
        ASSERT_TRUE(defer([&i]{
            ASSERT_EQ(i, 3);
        }));
    }));
    ASSERT_TRUE(defer([&i]{
        ASSERT_EQ(i, 1);
        i = 2;
    }));
    ASSERT_TRUE(defer([&i]{
        ASSERT_EQ(i, 2);
        i = 3;
    }));
    ASSERT_EQ(i, 0);
    ASSERT_TRUE(cat_coroutine_wait_all());
    ASSERT_EQ(i, 3);

    i = 0;
    ASSERT_NE(cat_event_io_defer_task_create([](cat_event_io_defer_task_t *task, cat_data_t *data) {
        ASSERT_EQ(*((int *) data), 0);
        *((int *) data) = 1;
        cat_event_io_defer_task_close(task);
        ASSERT_NE(cat_event_io_defer_task_create([](cat_event_io_defer_task_t *task, cat_data_t *data) {
            ASSERT_EQ(*((int *) data), 3);
            cat_event_io_defer_task_close(task);
        }, data), nullptr);
    }, &i), nullptr);
    ASSERT_NE(cat_event_io_defer_task_create([](cat_event_io_defer_task_t *task, cat_data_t *data) {
        ASSERT_EQ(*((int *) data), 1);
        *((int *) data) = 2;
        cat_event_io_defer_task_close(task);
    }, &i), nullptr);
    ASSERT_NE(cat_event_io_defer_task_create([](cat_event_io_defer_task_t *task, cat_data_t *data) {
        ASSERT_EQ(*((int *) data), 2);
        *((int *) data) = 3;
        cat_event_io_defer_task_close(task);
    }, &i), nullptr);
    ASSERT_EQ(i, 0);
    ASSERT_TRUE(cat_time_delay(0));
    ASSERT_EQ(i, 3);
}

TEST(cat_event, wait)
{
    bool done = false;
    co([&] {
        ASSERT_TRUE(cat_time_delay(1));
        done = true;
    });
    ASSERT_TRUE(cat_coroutine_wait_all());
    ASSERT_TRUE(done);
}

TEST(cat_event, runtime_shutdown_function)
{
    ASSERT_NE(cat_event_register_runtime_shutdown_task([] (cat_data_t *data) {
        ASSERT_EQ((int) (intptr_t) data, CAT_MAGIC_NUMBER);
    }, (cat_data_t *) (intptr_t) CAT_MAGIC_NUMBER), nullptr);

    cat_event_shutdown_task_t *task;
    ASSERT_NE((task = cat_event_register_runtime_shutdown_task([] (cat_data_t *data) {
        ASSERT_TRUE(0 && "never here");
    }, (cat_data_t *) (intptr_t) CAT_MAGIC_NUMBER)), nullptr);
    cat_event_unregister_runtime_shutdown_task(task);
}

#ifdef CAT_OS_UNIX_LIKE

#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

TEST(cat_event, real_fork)
{
#ifdef CAT_COROUTINE_USE_THREAD_CONTEXT
    SKIP_IF_(1, "Unable to test it with thread-context");
#endif
    SKIP_IF_TSAN("ThreadSanitizer does not support fork with threads");
    cat_socket_t server;
    cat_socket_t dummy, dummy_peer;
    int port;
    char buffer[TEST_BUFFER_SIZE_STD];
    ssize_t nread;

    ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP), &server);
    DEFER(cat_socket_close(&server));
    ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_HOST), 0));
    ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));
    port = cat_socket_get_sock_port(&server);
    ASSERT_GT(port, 0);

    // dummy should be closed in sub-process
    ASSERT_EQ(cat_socket_create(&dummy, CAT_SOCKET_TYPE_TCP), &dummy);
    DEFER(cat_socket_close(&dummy));
    ASSERT_TRUE(cat_socket_connect_to(&dummy, CAT_STRL(TEST_LISTEN_HOST), port));
    ASSERT_EQ(cat_socket_create(&dummy_peer, cat_socket_get_simple_type(&server)), &dummy_peer);
    DEFER(cat_socket_close(&dummy_peer));
    ASSERT_TRUE(cat_socket_accept(&server, &dummy_peer));
    ASSERT_TRUE(cat_socket_send(&dummy_peer, CAT_STRS("PING")));

    cat_pid_t pid = fork();
    SKIP_IF_(pid < 0, "Fork failed");
    if (pid > 0) {
        cat_msec_t s = cat_time_msec();
        cat_socket_t connection;
        ASSERT_EQ(cat_socket_create(&connection, cat_socket_get_simple_type(&server)), &connection);
        DEFER(cat_socket_close(&connection));
        ASSERT_TRUE(cat_socket_accept(&server, &connection));
        ASSERT_GT(nread = cat_socket_recv(&connection, CAT_STRS(buffer)), 0);
        ASSERT_EQ(std::string(buffer, nread - 1), "Forked\n");
        int wstatus;
        cat_pid_t dead_pid;
        dead_pid = waitpid(pid, &wstatus, 0);
        ASSERT_EQ(dead_pid, pid);
        ASSERT_EQ(WIFEXITED(wstatus), 1);
        ASSERT_EQ(WEXITSTATUS(wstatus), 0);
        s = cat_time_msec() - s;
        ASSERT_GE(s, 5);
    } else if (pid == 0) {
        cat_event_fork();
        cat_socket_close_all();
        if (cat_socket_check_liveness(&dummy)) {
            fprintf(stderr, "dummy socket should be closed\n");
            _exit(1);
        }
        if (cat_time_delay(10) != CAT_RET_OK) {
            fprintf(stderr, "time delay failed\n");
            _exit(1);
        }
        cat_socket_t client;
        if (cat_socket_create(&client, CAT_SOCKET_TYPE_TCP) != &client) {
            fprintf(stderr, "socket create failed\n");
            _exit(1);
        }
        DEFER(cat_socket_close(&client));
        if (!cat_socket_connect_to(&client, CAT_STRL(TEST_LISTEN_HOST), port)) {
            fprintf(stderr, "socket connect failed\n");
            _exit(1);
        }
        if (!cat_socket_send(&client, CAT_STRS("Forked\n"))) {
            fprintf(stderr, "socket send failed\n");
            _exit(1);
        }
        _exit(0);
    } else {
        CAT_NEVER_HERE("Should be skipped");
    }
}
#endif

TEST(cat_event, busy)
{
    co([] {
        ASSERT_TRUE(cat_time_delay(0));
    });
    testing::internal::CaptureStderr();
    ASSERT_FALSE(cat_event_runtime_close());
    ASSERT_EQ(cat_get_last_error_code(), CAT_EBUSY);
    std::string output = testing::internal::GetCapturedStderr();
    ASSERT_NE(output.find("Event loop close failed, reason: Resource busy or locked"), std::string::npos);
}

TEST(cat_event, yield_from_defer)
{
    defer([] {
        ASSERT_FALSE(cat_coroutine_yield(nullptr, nullptr));
        ASSERT_EQ(cat_get_last_error_code(), CAT_EMISUSE);
    });
    ASSERT_TRUE(cat_coroutine_wait_all());
}

TEST(cat_event, handle_diagnostics_output_and_active_filter)
{
    uv_timer_t timer;
    ASSERT_EQ(uv_timer_init(&CAT_EVENT_G(loop), &timer), 0);
    DEFER(uv_close(reinterpret_cast<uv_handle_t *>(&timer), nullptr); cat_time_delay(0));
    const std::string address = string_format("%p", static_cast<void *>(&timer));
    for (cat_os_fd_t output : {CAT_STDOUT_FILENO, CAT_STDERR_FILENO, cat_os_fd_t(-1)}) {
        SCOPED_TRACE(output);
        const bool to_stderr = output == CAT_STDERR_FILENO;
        if (to_stderr) {
            testing::internal::CaptureStderr();
        } else {
            testing::internal::CaptureStdout();
        }
        cat_event_print_all_handles(output);
        const std::string all = to_stderr ? testing::internal::GetCapturedStderr() : testing::internal::GetCapturedStdout();
        ASSERT_NE(all.find(address), std::string::npos);
        if (to_stderr) {
            testing::internal::CaptureStderr();
        } else {
            testing::internal::CaptureStdout();
        }
        cat_event_print_active_handles(output);
        const std::string active = to_stderr ? testing::internal::GetCapturedStderr() : testing::internal::GetCapturedStdout();
        ASSERT_EQ(active.find(address), std::string::npos);
    }
}

static void test_cat_event_nested_timer_cb(uv_timer_t *handle)
{
    *static_cast<bool *>(handle->data) = true;
}

static void test_cat_event_outer_timer_cb(uv_timer_t *handle)
{
    uv_timer_t *nested = static_cast<uv_timer_t *>(handle->data);
    ASSERT_EQ(uv_timer_start(nested, test_cat_event_nested_timer_cb, 0, 0), 0);
    /* the nested timer was started in this round, so it must not have fired yet */
    *static_cast<bool *>(handle->loop->data) = *static_cast<bool *>(nested->data);
}

TEST(cat_event, timer_started_in_callback_waits_for_next_round)
{
    /* A timer keeps the round it was started in, and uv__run_timers skips it while
     * its round is the loop round. So a zero timeout timer started from another
     * timer callback cannot fire in the same round. This is the contract that pairs
     * with uv_crun incrementing the loop round */
    uv_timer_t outer;
    uv_timer_t nested;
    ASSERT_EQ(uv_timer_init(&CAT_EVENT_G(loop), &outer), 0);
    DEFER(uv_close(reinterpret_cast<uv_handle_t *>(&outer), nullptr); cat_time_delay(0));
    ASSERT_EQ(uv_timer_init(&CAT_EVENT_G(loop), &nested), 0);
    DEFER(uv_close(reinterpret_cast<uv_handle_t *>(&nested), nullptr); cat_time_delay(0));

    bool nested_fired = false;
    bool nested_fired_in_same_round = false;

    outer.data = &nested;
    nested.data = &nested_fired;
    CAT_EVENT_G(loop).data = &nested_fired_in_same_round;

    ASSERT_EQ(uv_timer_start(&outer, test_cat_event_outer_timer_cb, 0, 0), 0);
    ASSERT_TRUE(cat_coroutine_wait_all());
    ASSERT_FALSE(nested_fired_in_same_round);
    ASSERT_TRUE(nested_fired);
}

#ifdef CAT_OS_UNIX_LIKE
TEST(cat_event, poll_start_does_not_waste_extra_event_loop_round)
{
    int p[2];
    ASSERT_EQ(pipe(p), 0);
    DEFER({
        close(p[0]);
        close(p[1]);
    });

    ASSERT_TRUE(cat_coroutine_wait_all());
    cat_event_round_t r0 = cat_event_get_round();
    cat_pollfd_events_t revents = POLLNONE;
    ASSERT_EQ(cat_poll_one(p[0], POLLIN, &revents, 30), CAT_RET_NONE);
    ASSERT_EQ(cat_event_get_round() - r0, 1U);
}

namespace {

struct test_fork_poll_ctx_s {
    uv_poll_t poll1;
    uv_poll_t poll2;
    int p1[2];
    int p2[2];
    cat_coroutine_t *waiter;
    int other_rfd;
    int other_wfd;
    int poll1_count;
    int poll2_count;
    int *other_count;
    bool triggered;
};

void test_fork_poll_cb(uv_poll_t *handle, int status, int events)
{
    (void) status;
    (void) events;
    auto *ctx = static_cast<test_fork_poll_ctx_s *>(handle->data);
    if (handle == &ctx->poll1) {
        ctx->poll1_count++;
    } else {
        ctx->poll2_count++;
    }
    if (!ctx->triggered) {
        ctx->triggered = true;
        if (handle == &ctx->poll1) {
            ctx->other_rfd = ctx->p2[0];
            ctx->other_wfd = ctx->p2[1];
            ctx->other_count = &ctx->poll2_count;
        } else {
            ctx->other_rfd = ctx->p1[0];
            ctx->other_wfd = ctx->p1[1];
            ctx->other_count = &ctx->poll1_count;
        }
        cat_coroutine_schedule(ctx->waiter, EVENT, "Poll fork test");
    }
}

} // namespace

TEST(cat_event, fork_inside_io_poll_callback_unwinds_parent_batch)
{
#ifdef CAT_COROUTINE_USE_THREAD_CONTEXT
    SKIP_IF_(1, "Unable to test fork with thread-context");
#endif
    SKIP_IF_TSAN("ThreadSanitizer does not support fork with threads");

    test_fork_poll_ctx_s ctx = {};
    ASSERT_EQ(pipe(ctx.p1), 0);
    DEFER({
        close(ctx.p1[0]);
        close(ctx.p1[1]);
    });
    ASSERT_EQ(pipe(ctx.p2), 0);
    DEFER({
        close(ctx.p2[0]);
        close(ctx.p2[1]);
    });

    ASSERT_EQ(uv_poll_init(&CAT_EVENT_G(loop), &ctx.poll1, ctx.p1[0]), 0);
    ASSERT_EQ(uv_poll_init(&CAT_EVENT_G(loop), &ctx.poll2, ctx.p2[0]), 0);
    ctx.poll1.data = &ctx;
    ctx.poll2.data = &ctx;
    ASSERT_EQ(uv_poll_start(&ctx.poll1, UV_READABLE, test_fork_poll_cb), 0);
    ASSERT_EQ(uv_poll_start(&ctx.poll2, UV_READABLE, test_fork_poll_cb), 0);
    DEFER({
        uv_close(reinterpret_cast<uv_handle_t *>(&ctx.poll1), nullptr);
        uv_close(reinterpret_cast<uv_handle_t *>(&ctx.poll2), nullptr);
        cat_coroutine_wait_all();
    });

    ASSERT_EQ(write(ctx.p1[1], "a", 1), 1);
    ASSERT_EQ(write(ctx.p2[1], "b", 1), 1);

    cat_coroutine_t *main_co = cat_coroutine_get_current();
    cat_pid_t child_pid = -1;
    ctx.waiter = co([&] {
        ASSERT_EQ(cat_time_delay(CAT_TIMEOUT_FOREVER), CAT_RET_NONE);
        child_pid = fork();
        if (child_pid == 0) {
            cat_event_fork();
            (void) uv_poll_stop(&ctx.poll1);
            (void) uv_poll_stop(&ctx.poll2);
            /* Re-arm only the sibling watcher after draining its pipe */
            char ch;
            if (read(ctx.other_rfd, &ch, 1) != 1) {
                _exit(2);
            }
            uv_poll_t *other_poll = (ctx.other_rfd == ctx.p2[0]) ? &ctx.poll2 : &ctx.poll1;
            if (uv_poll_start(other_poll, UV_READABLE, test_fork_poll_cb) != 0) {
                _exit(3);
            }
            if (cat_time_delay(15) != CAT_RET_OK) {
                _exit(4);
            }
            if (*ctx.other_count != 0) {
                _exit(10 + *ctx.other_count);
            }
            if (write(ctx.other_wfd, "z", 1) != 1) {
                _exit(5);
            }
            if (cat_time_delay(15) != CAT_RET_OK) {
                _exit(6);
            }
            if (*ctx.other_count < 1) {
                _exit(20);
            }
            _exit(0);
        }
        (void) uv_poll_stop(&ctx.poll1);
        (void) uv_poll_stop(&ctx.poll2);
        cat_coroutine_schedule(main_co, EVENT, "Poll fork parent done");
    });

    ASSERT_EQ(cat_time_delay(CAT_TIMEOUT_FOREVER), CAT_RET_NONE);
    SKIP_IF_(child_pid < 0, "Fork failed");

    int wstatus = 0;
    ASSERT_EQ(waitpid(child_pid, &wstatus, 0), child_pid);
    ASSERT_TRUE(WIFEXITED(wstatus));
    ASSERT_EQ(WEXITSTATUS(wstatus), 0);
}

namespace {

struct test_fork_async_ctx_s {
    uv_async_t a1;
    uv_async_t a2;
    cat_coroutine_t *waiter;
    uv_async_t *other_async;
    int a1_count;
    int a2_count;
    int *other_count;
    bool triggered;
};

void test_fork_async_cb(uv_async_t *handle)
{
    auto *ctx = static_cast<test_fork_async_ctx_s *>(handle->data);
    if (handle == &ctx->a1) {
        ctx->a1_count++;
    } else {
        ctx->a2_count++;
    }
    if (!ctx->triggered) {
        ctx->triggered = true;
        if (handle == &ctx->a1) {
            ctx->other_async = &ctx->a2;
            ctx->other_count = &ctx->a2_count;
        } else {
            ctx->other_async = &ctx->a1;
            ctx->other_count = &ctx->a1_count;
        }
        cat_coroutine_schedule(ctx->waiter, EVENT, "Async fork test");
    }
}

} // namespace

TEST(cat_event, fork_inside_async_callback_preserves_remaining_handles)
{
#ifdef CAT_COROUTINE_USE_THREAD_CONTEXT
    SKIP_IF_(1, "Unable to test fork with thread-context");
#endif
    SKIP_IF_TSAN("ThreadSanitizer does not support fork with threads");

    test_fork_async_ctx_s ctx = {};
    ASSERT_EQ(uv_async_init(&CAT_EVENT_G(loop), &ctx.a1, test_fork_async_cb), 0);
    ASSERT_EQ(uv_async_init(&CAT_EVENT_G(loop), &ctx.a2, test_fork_async_cb), 0);
    ctx.a1.data = &ctx;
    ctx.a2.data = &ctx;
    DEFER({
        uv_close(reinterpret_cast<uv_handle_t *>(&ctx.a1), nullptr);
        uv_close(reinterpret_cast<uv_handle_t *>(&ctx.a2), nullptr);
        cat_coroutine_wait_all();
    });

    cat_coroutine_t *main_co = cat_coroutine_get_current();
    cat_pid_t child_pid = -1;
    ctx.waiter = co([&] {
        ASSERT_EQ(cat_time_delay(CAT_TIMEOUT_FOREVER), CAT_RET_NONE);
        child_pid = fork();
        if (child_pid == 0) {
            cat_event_fork();
            if (cat_time_delay(15) != CAT_RET_OK) {
                _exit(2);
            }
            /* Parent's pending wakeup on the sibling handle must not fire in the child */
            if (*ctx.other_count != 0) {
                _exit(10 + *ctx.other_count);
            }
            /* The sibling handle must remain linked in loop->async_handles and usable */
            if (uv_async_send(ctx.other_async) != 0) {
                _exit(3);
            }
            if (cat_time_delay(15) != CAT_RET_OK) {
                _exit(4);
            }
            if (*ctx.other_count != 1) {
                _exit(20 + *ctx.other_count);
            }
            _exit(0);
        }
        cat_coroutine_schedule(main_co, EVENT, "Async fork parent done");
    });

    ASSERT_EQ(uv_async_send(&ctx.a1), 0);
    ASSERT_EQ(uv_async_send(&ctx.a2), 0);
    ASSERT_EQ(cat_time_delay(CAT_TIMEOUT_FOREVER), CAT_RET_NONE);
    SKIP_IF_(child_pid < 0, "Fork failed");

    int wstatus = 0;
    ASSERT_EQ(waitpid(child_pid, &wstatus, 0), child_pid);
    ASSERT_TRUE(WIFEXITED(wstatus));
    ASSERT_EQ(WEXITSTATUS(wstatus), 0);
}

namespace {

struct test_fork_signal_ctx_s {
    uv_signal_t *sig1;
    uv_signal_t *sig2;
    uv_signal_t *first_sig;
    uv_signal_t *other_sig;
    cat_coroutine_t *waiter;
    int sig1_count;
    int sig2_count;
    int *other_count;
    bool triggered;
};

void test_fork_signal_free_cb(uv_handle_t *handle)
{
    delete reinterpret_cast<uv_signal_t *>(handle);
}

void test_fork_signal_cb(uv_signal_t *handle, int signum)
{
    (void) signum;
    auto *ctx = static_cast<test_fork_signal_ctx_s *>(handle->data);
    if (handle == ctx->sig1) {
        ctx->sig1_count++;
    } else {
        ctx->sig2_count++;
    }
    if (!ctx->triggered) {
        ctx->triggered = true;
        ctx->first_sig = handle;
        if (handle == ctx->sig1) {
            ctx->other_sig = ctx->sig2;
            ctx->other_count = &ctx->sig2_count;
        } else {
            ctx->other_sig = ctx->sig1;
            ctx->other_count = &ctx->sig1_count;
        }
        cat_coroutine_schedule(ctx->waiter, EVENT, "Signal fork test");
    }
}

} // namespace

TEST(cat_event, fork_inside_signal_callback_unwinds_parent_batch)
{
#ifdef CAT_COROUTINE_USE_THREAD_CONTEXT
    SKIP_IF_(1, "Unable to test fork with thread-context");
#endif
    SKIP_IF_TSAN("ThreadSanitizer does not support fork with threads");

    test_fork_signal_ctx_s ctx = {};
    ctx.sig1 = new uv_signal_t;
    ctx.sig2 = new uv_signal_t;
    ASSERT_EQ(uv_signal_init(&CAT_EVENT_G(loop), ctx.sig1), 0);
    ASSERT_EQ(uv_signal_init(&CAT_EVENT_G(loop), ctx.sig2), 0);
    ctx.sig1->data = &ctx;
    ctx.sig2->data = &ctx;
    ASSERT_EQ(uv_signal_start(ctx.sig1, test_fork_signal_cb, SIGUSR1), 0);
    ASSERT_EQ(uv_signal_start(ctx.sig2, test_fork_signal_cb, SIGUSR1), 0);
    DEFER({
        uv_close(reinterpret_cast<uv_handle_t *>(ctx.sig1), test_fork_signal_free_cb);
        uv_close(reinterpret_cast<uv_handle_t *>(ctx.sig2), test_fork_signal_free_cb);
        cat_coroutine_wait_all();
    });

    cat_coroutine_t *main_co = cat_coroutine_get_current();
    cat_pid_t child_pid = -1;
    ctx.waiter = co([&] {
        ASSERT_EQ(cat_time_delay(CAT_TIMEOUT_FOREVER), CAT_RET_NONE);
        child_pid = fork();
        if (child_pid == 0) {
            cat_event_fork();
            if (cat_time_delay(15) != CAT_RET_OK) {
                _exit(2);
            }
            if (*ctx.other_count != 0) {
                _exit(10 + *ctx.other_count);
            }
            if (ctx.first_sig->dispatched_signals != ctx.first_sig->caught_signals) {
                _exit(20);
            }
            /* Queue a real signal in the child and close immediately to verify deferred close safety */
            if (kill(getpid(), SIGUSR1) != 0) {
                _exit(3);
            }
            uv_close(reinterpret_cast<uv_handle_t *>(ctx.sig1), test_fork_signal_free_cb);
            uv_close(reinterpret_cast<uv_handle_t *>(ctx.sig2), test_fork_signal_free_cb);
            if (cat_time_delay(15) != CAT_RET_OK) {
                _exit(4);
            }
            _exit(0);
        }
        cat_coroutine_schedule(main_co, EVENT, "Signal fork parent done");
    });

    ASSERT_EQ(kill(getpid(), SIGUSR1), 0);
    ASSERT_EQ(cat_time_delay(CAT_TIMEOUT_FOREVER), CAT_RET_NONE);
    SKIP_IF_(child_pid < 0, "Fork failed");

    int wstatus = 0;
    ASSERT_EQ(waitpid(child_pid, &wstatus, 0), child_pid);
    ASSERT_TRUE(WIFEXITED(wstatus));
    ASSERT_EQ(WEXITSTATUS(wstatus), 0);
}

#ifdef CAT_OS_LINUX
TEST(cat_event, fork_inside_io_uring_fs_callback_does_not_crash)
{
#ifdef CAT_COROUTINE_USE_THREAD_CONTEXT
    SKIP_IF_(1, "Unable to test fork with thread-context");
#endif
    SKIP_IF_TSAN("ThreadSanitizer does not support fork with threads");

    ASSERT_TRUE(cat_coroutine_wait_all());
    cat_pid_t outer_pid = fork();
    SKIP_IF_(outer_pid < 0, "Fork failed");

    if (outer_pid == 0) {
        setenv("UV_USE_IO_URING", "1", 1);
        (void) uv_loop_configure(&CAT_EVENT_G(loop), UV_LOOP_USE_IO_URING_SQPOLL);
        cat_event_fork();

        cat_pid_t inner_pid = -1;
        co([&] {
            cat_stat_t st;
            if (cat_fs_stat(".", &st) != 0) {
                _exit(2);
            }
            inner_pid = fork();
            if (inner_pid == 0) {
                cat_event_fork();
                if (cat_time_delay(10) != CAT_RET_OK) {
                    _exit(3);
                }
                _exit(0);
            }
        });

        if (!cat_coroutine_wait_all() || inner_pid < 0) {
            _exit(4);
        }
        int inner_status = 0;
        if (waitpid(inner_pid, &inner_status, 0) != inner_pid) {
            _exit(5);
        }
        if (!WIFEXITED(inner_status) || WEXITSTATUS(inner_status) != 0) {
            _exit(6);
        }
        _exit(0);
    }

    int wstatus = 0;
    ASSERT_EQ(waitpid(outer_pid, &wstatus, 0), outer_pid);
    ASSERT_TRUE(WIFEXITED(wstatus));
    ASSERT_EQ(WEXITSTATUS(wstatus), 0);
}
#endif

#include <fcntl.h>

namespace {

struct test_fork_timer_ctx_s {
    uv_timer_t t1;
    uv_timer_t t2;
    uv_timer_t *other_timer;
    cat_coroutine_t *waiter;
    int t1_count;
    int t2_count;
    int *other_count;
    bool triggered;
};

void test_fork_timer_cb(uv_timer_t *handle)
{
    auto *ctx = static_cast<test_fork_timer_ctx_s *>(handle->data);
    if (handle == &ctx->t1) {
        ctx->t1_count++;
    } else {
        ctx->t2_count++;
    }
    if (!ctx->triggered) {
        ctx->triggered = true;
        if (handle == &ctx->t1) {
            ctx->other_timer = &ctx->t2;
            ctx->other_count = &ctx->t2_count;
        } else {
            ctx->other_timer = &ctx->t1;
            ctx->other_count = &ctx->t1_count;
        }
        cat_coroutine_schedule(ctx->waiter, EVENT, "Timer fork test");
    }
}

} // namespace

TEST(cat_event, fork_inside_timer_callback_restores_sibling_timers_immediately)
{
#ifdef CAT_COROUTINE_USE_THREAD_CONTEXT
    SKIP_IF_(1, "Unable to test fork with thread-context");
#endif
    SKIP_IF_TSAN("ThreadSanitizer does not support fork with threads");

    test_fork_timer_ctx_s ctx = {};
    ASSERT_EQ(uv_timer_init(&CAT_EVENT_G(loop), &ctx.t1), 0);
    ASSERT_EQ(uv_timer_init(&CAT_EVENT_G(loop), &ctx.t2), 0);
    ctx.t1.data = &ctx;
    ctx.t2.data = &ctx;
    DEFER({
        uv_close(reinterpret_cast<uv_handle_t *>(&ctx.t1), nullptr);
        uv_close(reinterpret_cast<uv_handle_t *>(&ctx.t2), nullptr);
        cat_coroutine_wait_all();
    });

    cat_coroutine_t *main_co = cat_coroutine_get_current();
    cat_pid_t child_pid = -1;
    ctx.waiter = co([&] {
        ASSERT_EQ(cat_time_delay(CAT_TIMEOUT_FOREVER), CAT_RET_NONE);
        child_pid = fork();
        if (child_pid == 0) {
            cat_event_fork();
            /* Before yielding back to the scheduler, the sibling timer must
             * already be restored to timer_heap and marked active */
            if (!uv_is_active(reinterpret_cast<const uv_handle_t *>(ctx.other_timer))) {
                _exit(10);
            }
            if (uv_backend_timeout(&CAT_EVENT_G(loop)) != 0) {
                _exit(11);
            }
            if (cat_time_delay(10) != CAT_RET_OK) {
                _exit(12);
            }
            if (*ctx.other_count != 1) {
                _exit(20 + *ctx.other_count);
            }
            _exit(0);
        }
        cat_coroutine_schedule(main_co, EVENT, "Timer fork parent done");
    });

    ASSERT_EQ(uv_timer_start(&ctx.t1, test_fork_timer_cb, 1, 0), 0);
    ASSERT_EQ(uv_timer_start(&ctx.t2, test_fork_timer_cb, 1, 0), 0);
    ASSERT_EQ(cat_time_delay(CAT_TIMEOUT_FOREVER), CAT_RET_NONE);
    SKIP_IF_(child_pid < 0, "Fork failed");

    int wstatus = 0;
    ASSERT_EQ(waitpid(child_pid, &wstatus, 0), child_pid);
    ASSERT_TRUE(WIFEXITED(wstatus));
    ASSERT_EQ(WEXITSTATUS(wstatus), 0);
}

namespace {

struct test_fork_tp_ctx_s {
    uv_loop_t *target_loop;
    uv_sem_t inflight_started;
    uv_sem_t queued_finished;
    uv_sem_t mutex_locked;
    int block_pipe[2];
    int unlock_pipe[2];
    int queued_after_count;
    int pending_work_count;
    int pending_after_count;
    int child_after_count;
};

void test_fork_tp_inflight_work(uv_work_t *req)
{
    auto *ctx = static_cast<test_fork_tp_ctx_s *>(req->data);
    uv_sem_post(&ctx->inflight_started);
    char ch;
    while (read(ctx->block_pipe[0], &ch, 1) == -1 && errno == EINTR) {
    }
}

void test_fork_tp_noop_after(uv_work_t *req, int status)
{
    (void) req;
    (void) status;
}

void test_fork_tp_queued_work(uv_work_t *req)
{
    auto *ctx = static_cast<test_fork_tp_ctx_s *>(req->data);
    uv_sem_post(&ctx->queued_finished);
}

void test_fork_tp_queued_after(uv_work_t *req, int status)
{
    (void) status;
    auto *ctx = static_cast<test_fork_tp_ctx_s *>(req->data);
    ctx->queued_after_count++;
}

void test_fork_tp_pending_work(uv_work_t *req)
{
    auto *ctx = static_cast<test_fork_tp_ctx_s *>(req->data);
    ctx->pending_work_count++;
}

void test_fork_tp_pending_after(uv_work_t *req, int status)
{
    (void) status;
    auto *ctx = static_cast<test_fork_tp_ctx_s *>(req->data);
    ctx->pending_after_count++;
}

void test_fork_tp_child_work(uv_work_t *req)
{
    (void) req;
}

void test_fork_tp_child_after(uv_work_t *req, int status)
{
    (void) status;
    auto *ctx = static_cast<test_fork_tp_ctx_s *>(req->data);
    ctx->child_after_count++;
}

void test_fork_tp_lock_holder(void *arg)
{
    auto *ctx = static_cast<test_fork_tp_ctx_s *>(arg);
    uv_mutex_lock(&ctx->target_loop->wq_mutex);
    uv_sem_post(&ctx->mutex_locked);
    char ch;
    while (read(ctx->unlock_pipe[0], &ch, 1) == -1 && errno == EINTR) {
    }
    uv_mutex_unlock(&ctx->target_loop->wq_mutex);
}

} // namespace

TEST(cat_event, fork_with_inflight_and_queued_threadpool_work_resets_loop_state)
{
#ifdef CAT_COROUTINE_USE_THREAD_CONTEXT
    SKIP_IF_(1, "Unable to test fork with thread-context");
#endif
    SKIP_IF_TSAN("ThreadSanitizer does not support fork with threads");

    ASSERT_TRUE(cat_coroutine_wait_all());
    cat_pid_t outer_pid = fork();
    SKIP_IF_(outer_pid < 0, "Fork failed");

    if (outer_pid == 0) {
        /* Pin threadpool size to 1 so w_pending stays queued in global wq */
        (void) setenv("CAT_TPS", "1", 1);
        cat_event_fork();

        test_fork_tp_ctx_s ctx = {};
        ctx.target_loop = &CAT_EVENT_G(loop);
        if (pipe(ctx.block_pipe) != 0 || pipe(ctx.unlock_pipe) != 0) {
            _exit(2);
        }
        if (uv_sem_init(&ctx.inflight_started, 0) != 0 ||
            uv_sem_init(&ctx.queued_finished, 0) != 0 ||
            uv_sem_init(&ctx.mutex_locked, 0) != 0) {
            _exit(3);
        }

        uv_work_t w_queued = {};
        uv_work_t w_inflight = {};
        uv_work_t w_pending = {};
        w_queued.data = &ctx;
        w_inflight.data = &ctx;
        w_pending.data = &ctx;
        if (uv_queue_work(&CAT_EVENT_G(loop), &w_queued, test_fork_tp_queued_work, test_fork_tp_queued_after) != 0) {
            _exit(4);
        }
        uv_sem_wait(&ctx.queued_finished);
        /* Let the worker finish inserting w_queued into loop->wq */
        cat_sys_usleep(10 * 1000);

        if (uv_queue_work(&CAT_EVENT_G(loop), &w_inflight, test_fork_tp_inflight_work, test_fork_tp_noop_after) != 0 ||
            uv_queue_work(&CAT_EVENT_G(loop), &w_pending, test_fork_tp_pending_work, test_fork_tp_pending_after) != 0) {
            _exit(4);
        }
        uv_sem_wait(&ctx.inflight_started);

        uv_thread_t lock_tid;
        if (uv_thread_create(&lock_tid, test_fork_tp_lock_holder, &ctx) != 0) {
            _exit(5);
        }
        uv_sem_wait(&ctx.mutex_locked);

        cat_pid_t inner_pid = fork();
        if (inner_pid == 0) {
            alarm(3);
            cat_event_fork();
            /* Only the already-completed w_queued remains active until wq_async runs */
            if (CAT_EVENT_G(loop).active_reqs.count != 1) {
                _exit(10);
            }
            /* Canceling a parent request left in global wq must return UV_EBUSY
             * without grafting stale nodes onto the child's new global wq */
            if (uv_cancel(reinterpret_cast<uv_req_t *>(&w_pending)) != UV_EBUSY) {
                _exit(13);
            }
            if (uv_cancel(reinterpret_cast<uv_req_t *>(&w_inflight)) != UV_EBUSY) {
                _exit(14);
            }
            uv_work_t w_child = {};
            w_child.data = &ctx;
            if (uv_queue_work(&CAT_EVENT_G(loop), &w_child, test_fork_tp_child_work, test_fork_tp_child_after) != 0) {
                _exit(11);
            }
            if (!cat_coroutine_wait_all()) {
                _exit(12);
            }
            if (CAT_EVENT_G(loop).active_reqs.count != 0) {
                _exit(15);
            }
            if (ctx.queued_after_count != 1) {
                _exit(20 + ctx.queued_after_count);
            }
            if (ctx.pending_work_count != 0 || ctx.pending_after_count != 0) {
                _exit(25);
            }
            if (ctx.child_after_count != 1) {
                _exit(30 + ctx.child_after_count);
            }
            _exit(0);
        }

        (void) write(ctx.unlock_pipe[1], "u", 1);
        (void) uv_thread_join(&lock_tid);
        (void) write(ctx.block_pipe[1], "b", 1);
        (void) cat_coroutine_wait_all();

        if (inner_pid < 0) {
            _exit(6);
        }
        int inner_status = 0;
        if (waitpid(inner_pid, &inner_status, 0) != inner_pid) {
            _exit(7);
        }
        if (!WIFEXITED(inner_status)) {
            _exit(8);
        }
        _exit(WEXITSTATUS(inner_status));
    }

    int wstatus = 0;
    ASSERT_EQ(waitpid(outer_pid, &wstatus, 0), outer_pid);
    ASSERT_TRUE(WIFEXITED(wstatus));
    ASSERT_EQ(WEXITSTATUS(wstatus), 0);
}

namespace {

struct test_fork_other_sig_ctx_s {
    uv_sem_t ready;
    uv_sem_t stop;
    int dead_wfd;
};

void test_fork_other_sig_noop(uv_signal_t *handle, int signum)
{
    (void) handle;
    (void) signum;
}

void test_fork_child_sig_cb(uv_signal_t *handle, int signum)
{
    (void) signum;
    (*static_cast<int *>(handle->data))++;
}

void test_fork_other_sig_thread(void *arg)
{
    auto *ctx = static_cast<test_fork_other_sig_ctx_s *>(arg);
    uv_loop_t loop;
    uv_signal_t sig;
    if (uv_loop_init(&loop) != 0) {
        ctx->dead_wfd = -1;
        uv_sem_post(&ctx->ready);
        return;
    }
    (void) uv_signal_init(&loop, &sig);
    (void) uv_signal_start(&sig, test_fork_other_sig_noop, SIGUSR1);
    ctx->dead_wfd = loop.signal_pipefd[1];
    uv_sem_post(&ctx->ready);
    uv_sem_wait(&ctx->stop);
    uv_close(reinterpret_cast<uv_handle_t *>(&sig), nullptr);
    (void) uv_run(&loop, UV_RUN_DEFAULT);
    (void) uv_loop_close(&loop);
}

} // namespace

TEST(cat_event, fork_with_other_thread_signal_watcher_skips_other_loop_watcher)
{
#ifdef CAT_COROUTINE_USE_THREAD_CONTEXT
    SKIP_IF_(1, "Unable to test fork with thread-context");
#endif
    SKIP_IF_TSAN("ThreadSanitizer does not support fork with threads");

    ASSERT_TRUE(cat_coroutine_wait_all());
    cat_pid_t outer_pid = fork();
    SKIP_IF_(outer_pid < 0, "Fork failed");

    if (outer_pid == 0) {
        cat_event_fork();

        test_fork_other_sig_ctx_s ctx = {};
        ctx.dead_wfd = -1;
        if (uv_sem_init(&ctx.ready, 0) != 0 || uv_sem_init(&ctx.stop, 0) != 0) {
            _exit(2);
        }
        uv_thread_t tid;
        if (uv_thread_create(&tid, test_fork_other_sig_thread, &ctx) != 0) {
            _exit(3);
        }
        uv_sem_wait(&ctx.ready);
        if (ctx.dead_wfd < 0) {
            _exit(4);
        }

        cat_pid_t inner_pid = fork();
        if (inner_pid == 0) {
            alarm(3);
            cat_event_fork();

            int victim_pipe[2];
            if (pipe(victim_pipe) != 0) {
                _exit(5);
            }
            if (fcntl(victim_pipe[0], F_SETFL, O_NONBLOCK) == -1) {
                _exit(6);
            }
            /* Simulate fd reuse of the vanished thread's signal pipe write end */
            if (dup2(victim_pipe[1], ctx.dead_wfd) < 0) {
                _exit(7);
            }
            close(victim_pipe[1]);

            uv_signal_t child_sig;
            int child_sig_count = 0;
            if (uv_signal_init(&CAT_EVENT_G(loop), &child_sig) != 0) {
                _exit(8);
            }
            child_sig.data = &child_sig_count;
            if (uv_signal_start(&child_sig, test_fork_child_sig_cb, SIGUSR1) != 0) {
                _exit(9);
            }
            if (kill(getpid(), SIGUSR1) != 0) {
                _exit(10);
            }
            if (cat_time_delay(15) != CAT_RET_OK) {
                _exit(11);
            }

            char leaked[64];
            ssize_t n = read(victim_pipe[0], leaked, sizeof(leaked));
            if (n != -1 || (errno != EAGAIN && errno != EWOULDBLOCK)) {
                /* Vanished thread's watcher wrote signal bytes into the reused fd */
                _exit(20);
            }
            if (child_sig_count != 1) {
                _exit(30 + child_sig_count);
            }
            _exit(0);
        }

        uv_sem_post(&ctx.stop);
        (void) uv_thread_join(&tid);

        if (inner_pid < 0) {
            _exit(12);
        }
        int inner_status = 0;
        if (waitpid(inner_pid, &inner_status, 0) != inner_pid) {
            _exit(13);
        }
        if (!WIFEXITED(inner_status)) {
            _exit(14);
        }
        _exit(WEXITSTATUS(inner_status));
    }

    int wstatus = 0;
    ASSERT_EQ(waitpid(outer_pid, &wstatus, 0), outer_pid);
    ASSERT_TRUE(WIFEXITED(wstatus));
    ASSERT_EQ(WEXITSTATUS(wstatus), 0);
}

TEST(cat_event, fork_with_multiple_loops_and_closed_unforked_loop_keeps_signal_tree_valid)
{
#ifdef CAT_COROUTINE_USE_THREAD_CONTEXT
    SKIP_IF_(1, "Unable to test fork with thread-context");
#endif
    SKIP_IF_TSAN("ThreadSanitizer does not support fork with threads");

    ASSERT_TRUE(cat_coroutine_wait_all());
    cat_pid_t outer_pid = fork();
    SKIP_IF_(outer_pid < 0, "Fork failed");

    if (outer_pid == 0) {
        cat_event_fork();

        uv_loop_t extra_loop;
        uv_signal_t extra_sig;
        int extra_sig_count = 0;
        if (uv_loop_init(&extra_loop) != 0) {
            _exit(2);
        }
        if (uv_signal_init(&extra_loop, &extra_sig) != 0) {
            _exit(3);
        }
        extra_sig.data = &extra_sig_count;
        if (uv_signal_start(&extra_sig, test_fork_child_sig_cb, SIGUSR1) != 0) {
            _exit(4);
        }

        uv_loop_t unforked_loop;
        uv_signal_t unforked_sig;
        int unforked_sig_count = 0;
        if (uv_loop_init(&unforked_loop) != 0) {
            _exit(5);
        }
        if (uv_signal_init(&unforked_loop, &unforked_sig) != 0) {
            _exit(6);
        }
        unforked_sig.data = &unforked_sig_count;
        if (uv_signal_start(&unforked_sig, test_fork_child_sig_cb, SIGUSR1) != 0) {
            _exit(7);
        }
        int unforked_wfd = unforked_loop.signal_pipefd[1];

        cat_pid_t inner_pid = fork();
        if (inner_pid == 0) {
            alarm(3);
            cat_event_fork();
            if (uv_loop_fork(&extra_loop) != 0) {
                _exit(10);
            }

            int victim_pipe[2];
            if (pipe(victim_pipe) != 0 ||
                fcntl(victim_pipe[0], F_SETFL, O_NONBLOCK) == -1 ||
                dup2(victim_pipe[1], unforked_wfd) < 0) {
                _exit(11);
            }
            close(victim_pipe[1]);

            uv_signal_t main_sig;
            int main_sig_count = 0;
            if (uv_signal_init(&CAT_EVENT_G(loop), &main_sig) != 0) {
                _exit(12);
            }
            main_sig.data = &main_sig_count;
            if (uv_signal_start(&main_sig, test_fork_child_sig_cb, SIGUSR1) != 0) {
                _exit(13);
            }

            if (kill(getpid(), SIGUSR1) != 0 || cat_time_delay(15) != CAT_RET_OK) {
                _exit(14);
            }
            (void) uv_run(&extra_loop, UV_RUN_NOWAIT);

            char leaked[64];
            if (read(victim_pipe[0], leaked, sizeof(leaked)) != -1 ||
                (errno != EAGAIN && errno != EWOULDBLOCK)) {
                _exit(20);
            }
            if (main_sig_count != 1) {
                _exit(30 + main_sig_count);
            }
            if (extra_sig_count != 1) {
                _exit(40 + extra_sig_count);
            }

            /* Stopping/closing the unforked loop's watcher must not corrupt RB-tree */
            if (uv_signal_stop(&unforked_sig) != 0) {
                _exit(50);
            }
            if (kill(getpid(), SIGUSR1) != 0 || cat_time_delay(15) != CAT_RET_OK) {
                _exit(51);
            }
            (void) uv_run(&extra_loop, UV_RUN_NOWAIT);
            if (main_sig_count != 2 || extra_sig_count != 2) {
                _exit(60);
            }
            _exit(0);
        }

        uv_close(reinterpret_cast<uv_handle_t *>(&unforked_sig), nullptr);
        (void) uv_run(&unforked_loop, UV_RUN_DEFAULT);
        (void) uv_loop_close(&unforked_loop);
        uv_close(reinterpret_cast<uv_handle_t *>(&extra_sig), nullptr);
        (void) uv_run(&extra_loop, UV_RUN_DEFAULT);
        (void) uv_loop_close(&extra_loop);

        if (inner_pid < 0) {
            _exit(8);
        }
        int inner_status = 0;
        if (waitpid(inner_pid, &inner_status, 0) != inner_pid) {
            _exit(9);
        }
        if (!WIFEXITED(inner_status)) {
            _exit(70);
        }
        _exit(WEXITSTATUS(inner_status));
    }

    int wstatus = 0;
    ASSERT_EQ(waitpid(outer_pid, &wstatus, 0), outer_pid);
    ASSERT_TRUE(WIFEXITED(wstatus));
    ASSERT_EQ(WEXITSTATUS(wstatus), 0);
}

namespace {

struct test_fork_oneshot_sig_ctx_s {
    uv_signal_t sig;
    cat_coroutine_t *waiter;
    int count;
};

void test_fork_oneshot_sig_cb(uv_signal_t *handle, int signum)
{
    (void) signum;
    auto *ctx = static_cast<test_fork_oneshot_sig_ctx_s *>(handle->data);
    ctx->count++;
    cat_coroutine_schedule(ctx->waiter, EVENT, "Oneshot signal fork test");
}

} // namespace

TEST(cat_event, fork_inside_oneshot_signal_callback_stops_handle_in_child)
{
#ifdef CAT_COROUTINE_USE_THREAD_CONTEXT
    SKIP_IF_(1, "Unable to test fork with thread-context");
#endif
    SKIP_IF_TSAN("ThreadSanitizer does not support fork with threads");

    test_fork_oneshot_sig_ctx_s ctx = {};
    ASSERT_EQ(uv_signal_init(&CAT_EVENT_G(loop), &ctx.sig), 0);
    ctx.sig.data = &ctx;
    DEFER({
        uv_close(reinterpret_cast<uv_handle_t *>(&ctx.sig), nullptr);
        cat_coroutine_wait_all();
    });

    cat_coroutine_t *main_co = cat_coroutine_get_current();
    cat_pid_t child_pid = -1;
    ctx.waiter = co([&] {
        ASSERT_EQ(cat_time_delay(CAT_TIMEOUT_FOREVER), CAT_RET_NONE);
        child_pid = fork();
        if (child_pid == 0) {
            alarm(3);
            cat_event_fork();
            if (cat_time_delay(10) != CAT_RET_OK) {
                _exit(10);
            }
            if (uv_is_active(reinterpret_cast<const uv_handle_t *>(&ctx.sig))) {
                _exit(20);
            }
            _exit(0);
        }
        cat_coroutine_schedule(main_co, EVENT, "Oneshot signal parent done");
    });

    ASSERT_EQ(uv_signal_start_oneshot(&ctx.sig, test_fork_oneshot_sig_cb, SIGUSR1), 0);
    ASSERT_EQ(kill(getpid(), SIGUSR1), 0);
    ASSERT_EQ(cat_time_delay(CAT_TIMEOUT_FOREVER), CAT_RET_NONE);
    SKIP_IF_(child_pid < 0, "Fork failed");

    int wstatus = 0;
    ASSERT_EQ(waitpid(child_pid, &wstatus, 0), child_pid);
    ASSERT_TRUE(WIFEXITED(wstatus));
    ASSERT_EQ(WEXITSTATUS(wstatus), 0);
}

namespace {

struct test_fork_pending_ctx_s {
    uv_pipe_t p1;
    uv_pipe_t p2;
    uv_write_t w1;
    uv_write_t w2;
    cat_coroutine_t *waiter;
    int w1_count;
    int w2_count;
    bool triggered;
};

void test_fork_pending_write_cb(uv_write_t *req, int status)
{
    (void) status;
    auto *ctx = static_cast<test_fork_pending_ctx_s *>(req->data);
    if (req == &ctx->w1) {
        ctx->w1_count++;
    } else {
        ctx->w2_count++;
    }
    if (!ctx->triggered) {
        ctx->triggered = true;
        cat_coroutine_schedule(ctx->waiter, EVENT, "Pending queue fork test");
    }
}

} // namespace

TEST(cat_event, fork_inside_pending_io_callback_preserves_sibling_pending_watchers)
{
#ifdef CAT_COROUTINE_USE_THREAD_CONTEXT
    SKIP_IF_(1, "Unable to test fork with thread-context");
#endif
    SKIP_IF_TSAN("ThreadSanitizer does not support fork with threads");

    int sv1[2] = { -1, -1 };
    int sv2[2] = { -1, -1 };
    ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, sv1), 0);
    ASSERT_EQ(socketpair(AF_UNIX, SOCK_STREAM, 0, sv2), 0);

    test_fork_pending_ctx_s ctx = {};
    ASSERT_EQ(uv_pipe_init(&CAT_EVENT_G(loop), &ctx.p1, 0), 0);
    ASSERT_EQ(uv_pipe_init(&CAT_EVENT_G(loop), &ctx.p2, 0), 0);
    ASSERT_EQ(uv_pipe_open(&ctx.p1, sv1[0]), 0);
    ASSERT_EQ(uv_pipe_open(&ctx.p2, sv2[0]), 0);
    ctx.w1.data = &ctx;
    ctx.w2.data = &ctx;
    DEFER({
        close(sv1[1]);
        close(sv2[1]);
        uv_close(reinterpret_cast<uv_handle_t *>(&ctx.p1), nullptr);
        uv_close(reinterpret_cast<uv_handle_t *>(&ctx.p2), nullptr);
        cat_coroutine_wait_all();
    });

    cat_coroutine_t *main_co = cat_coroutine_get_current();
    cat_pid_t child_pid = -1;
    ctx.waiter = co([&] {
        ASSERT_EQ(cat_time_delay(CAT_TIMEOUT_FOREVER), CAT_RET_NONE);
        child_pid = fork();
        if (child_pid == 0) {
            alarm(3);
            cat_event_fork();
            if (cat_time_delay(10) != CAT_RET_OK) {
                _exit(10);
            }
            if (ctx.w2_count != 1) {
                _exit(20 + ctx.w2_count);
            }
            if (CAT_EVENT_G(loop).active_reqs.count != 0) {
                _exit(30);
            }
            _exit(0);
        }
        cat_coroutine_schedule(main_co, EVENT, "Pending queue parent done");
    });

    char payload[] = "ok";
    uv_buf_t buf = uv_buf_init(payload, 2);
    ASSERT_EQ(uv_write(&ctx.w1, reinterpret_cast<uv_stream_t *>(&ctx.p1), &buf, 1, test_fork_pending_write_cb), 0);
    ASSERT_EQ(uv_write(&ctx.w2, reinterpret_cast<uv_stream_t *>(&ctx.p2), &buf, 1, test_fork_pending_write_cb), 0);
    ASSERT_EQ(cat_time_delay(CAT_TIMEOUT_FOREVER), CAT_RET_NONE);
    SKIP_IF_(child_pid < 0, "Fork failed");

    int wstatus = 0;
    ASSERT_EQ(waitpid(child_pid, &wstatus, 0), child_pid);
    ASSERT_TRUE(WIFEXITED(wstatus));
    ASSERT_EQ(WEXITSTATUS(wstatus), 0);
}

namespace {

struct test_fork_udp_mmsg_ctx_s {
    uv_udp_t rx;
    cat_coroutine_t *waiter;
    int dgram_count;
    int free_count;
    bool triggered;
    char mmsg_buf[2 * 65536];
};

void test_fork_udp_mmsg_alloc(uv_handle_t *handle, size_t suggested_size, uv_buf_t *buf)
{
    (void) suggested_size;
    auto *ctx = static_cast<test_fork_udp_mmsg_ctx_s *>(handle->data);
    buf->base = ctx->mmsg_buf;
    buf->len = sizeof(ctx->mmsg_buf);
}

void test_fork_udp_mmsg_recv(uv_udp_t *handle, ssize_t nread, const uv_buf_t *buf, const struct sockaddr *addr, unsigned flags)
{
    (void) buf;
    (void) addr;
    auto *ctx = static_cast<test_fork_udp_mmsg_ctx_s *>(handle->data);
    if (flags & UV_UDP_MMSG_FREE) {
        ctx->free_count++;
        return;
    }
    if (nread > 0) {
        ctx->dgram_count++;
        if (!ctx->triggered) {
            ctx->triggered = true;
            cat_coroutine_schedule(ctx->waiter, EVENT, "UDP recvmmsg fork test");
        }
    }
}

} // namespace

TEST(cat_event, fork_inside_udp_recvmmsg_callback_unwinds_parent_batch)
{
#ifdef CAT_COROUTINE_USE_THREAD_CONTEXT
    SKIP_IF_(1, "Unable to test fork with thread-context");
#endif
    SKIP_IF_TSAN("ThreadSanitizer does not support fork with threads");

    auto *ctx = new test_fork_udp_mmsg_ctx_s();
    memset(ctx, 0, sizeof(*ctx));
    ASSERT_EQ(uv_udp_init_ex(&CAT_EVENT_G(loop), &ctx->rx, AF_INET | UV_UDP_RECVMMSG), 0);
    ctx->rx.data = ctx;
    DEFER({
        uv_close(reinterpret_cast<uv_handle_t *>(&ctx->rx), nullptr);
        cat_coroutine_wait_all();
        delete ctx;
    });

    if (!uv_udp_using_recvmmsg(&ctx->rx)) {
        SKIP_IF_(1, "recvmmsg is not supported on this platform");
    }

    struct sockaddr_in addr = {};
    ASSERT_EQ(uv_ip4_addr("127.0.0.1", 0, &addr), 0);
    ASSERT_EQ(uv_udp_bind(&ctx->rx, reinterpret_cast<const struct sockaddr *>(&addr), 0), 0);
    int namelen = sizeof(addr);
    ASSERT_EQ(uv_udp_getsockname(&ctx->rx, reinterpret_cast<struct sockaddr *>(&addr), &namelen), 0);

    int tx_fd = socket(AF_INET, SOCK_DGRAM, 0);
    ASSERT_GE(tx_fd, 0);
    DEFER(close(tx_fd));
    ASSERT_EQ(sendto(tx_fd, "one", 3, 0, reinterpret_cast<const struct sockaddr *>(&addr), sizeof(addr)), 3);
    ASSERT_EQ(sendto(tx_fd, "two", 3, 0, reinterpret_cast<const struct sockaddr *>(&addr), sizeof(addr)), 3);

    cat_coroutine_t *main_co = cat_coroutine_get_current();
    cat_pid_t child_pid = -1;
    ctx->waiter = co([&] {
        ASSERT_EQ(cat_time_delay(CAT_TIMEOUT_FOREVER), CAT_RET_NONE);
        child_pid = fork();
        if (child_pid == 0) {
            alarm(3);
            cat_event_fork();
            if (cat_time_delay(15) != CAT_RET_OK) {
                _exit(10);
            }
            if (ctx->dgram_count != 1) {
                _exit(20 + ctx->dgram_count);
            }
            if (ctx->free_count != 1) {
                _exit(30 + ctx->free_count);
            }
            _exit(0);
        }
        cat_coroutine_schedule(main_co, EVENT, "UDP recvmmsg parent done");
    });

    ASSERT_EQ(uv_udp_recv_start(&ctx->rx, test_fork_udp_mmsg_alloc, test_fork_udp_mmsg_recv), 0);
    ASSERT_EQ(cat_time_delay(CAT_TIMEOUT_FOREVER), CAT_RET_NONE);
    SKIP_IF_(child_pid < 0, "Fork failed");
    ASSERT_TRUE(cat_time_delay(5));
    EXPECT_EQ(ctx->dgram_count, 2);
    EXPECT_EQ(ctx->free_count, 1);

    int wstatus = 0;
    ASSERT_EQ(waitpid(child_pid, &wstatus, 0), child_pid);
    ASSERT_TRUE(WIFEXITED(wstatus));
    ASSERT_EQ(WEXITSTATUS(wstatus), 0);
}

namespace {

struct test_fork_sigterm_thread_ctx_s {
    uv_sem_t ready;
    uv_sem_t stop;
    int ok;
};

void test_fork_sigterm_thread(void *arg)
{
    auto *ctx = static_cast<test_fork_sigterm_thread_ctx_s *>(arg);
    uv_loop_t loop;
    uv_signal_t sig;
    if (uv_loop_init(&loop) != 0) {
        uv_sem_post(&ctx->ready);
        return;
    }
    if (uv_signal_init(&loop, &sig) == 0 &&
        uv_signal_start(&sig, test_fork_other_sig_noop, SIGTERM) == 0) {
        ctx->ok = 1;
    }
    uv_sem_post(&ctx->ready);
    uv_sem_wait(&ctx->stop);
    uv_close(reinterpret_cast<uv_handle_t *>(&sig), nullptr);
    (void) uv_run(&loop, UV_RUN_DEFAULT);
    (void) uv_loop_close(&loop);
}

} // namespace

TEST(cat_event, fork_restores_sig_dfl_for_signal_watched_only_by_unforked_loop)
{
#ifdef CAT_COROUTINE_USE_THREAD_CONTEXT
    SKIP_IF_(1, "Unable to test fork with thread-context");
#endif
    SKIP_IF_TSAN("ThreadSanitizer does not support fork with threads");

    ASSERT_TRUE(cat_coroutine_wait_all());
    cat_pid_t outer_pid = fork();
    SKIP_IF_(outer_pid < 0, "Fork failed");

    if (outer_pid == 0) {
        cat_event_fork();

        test_fork_sigterm_thread_ctx_s ctx = {};
        if (uv_sem_init(&ctx.ready, 0) != 0 || uv_sem_init(&ctx.stop, 0) != 0) {
            _exit(2);
        }
        uv_thread_t tid;
        if (uv_thread_create(&tid, test_fork_sigterm_thread, &ctx) != 0) {
            _exit(3);
        }
        uv_sem_wait(&ctx.ready);
        if (!ctx.ok) {
            _exit(4);
        }

        cat_pid_t inner_pid = fork();
        if (inner_pid == 0) {
            alarm(3);
            cat_event_fork();
            (void) kill(getpid(), SIGTERM);
            cat_sys_usleep(50 * 1000);
            /* SIGTERM must terminate the child via SIG_DFL instead of being swallowed */
            _exit(20);
        }

        uv_sem_post(&ctx.stop);
        (void) uv_thread_join(&tid);

        if (inner_pid < 0) {
            _exit(5);
        }
        int inner_status = 0;
        if (waitpid(inner_pid, &inner_status, 0) != inner_pid) {
            _exit(6);
        }
        if (!WIFSIGNALED(inner_status) || WTERMSIG(inner_status) != SIGTERM) {
            _exit(30);
        }
        _exit(0);
    }

    int wstatus = 0;
    ASSERT_EQ(waitpid(outer_pid, &wstatus, 0), outer_pid);
    ASSERT_TRUE(WIFEXITED(wstatus));
    ASSERT_EQ(WEXITSTATUS(wstatus), 0);
}

namespace {

struct test_fork_proc_exit_ctx_s {
    uv_process_t p1;
    uv_process_t p2;
    cat_coroutine_t *waiter;
    int p1_count;
    int p2_count;
    int64_t p1_status;
    int64_t p2_status;
    int *other_count;
    int64_t *other_status;
    int64_t expected_other_status;
    uv_process_t *other_proc;
    bool triggered;
};

void test_fork_proc_exit_cb(uv_process_t *handle, int64_t exit_status, int term_signal)
{
    (void) term_signal;
    auto *ctx = static_cast<test_fork_proc_exit_ctx_s *>(handle->data);
    if (handle == &ctx->p1) {
        ctx->p1_count++;
        ctx->p1_status = exit_status;
    } else {
        ctx->p2_count++;
        ctx->p2_status = exit_status;
    }
    if (!ctx->triggered) {
        ctx->triggered = true;
        if (handle == &ctx->p1) {
            ctx->other_proc = &ctx->p2;
            ctx->other_count = &ctx->p2_count;
            ctx->other_status = &ctx->p2_status;
            ctx->expected_other_status = 9;
        } else {
            ctx->other_proc = &ctx->p1;
            ctx->other_count = &ctx->p1_count;
            ctx->other_status = &ctx->p1_status;
            ctx->expected_other_status = 7;
        }
        cat_coroutine_schedule(ctx->waiter, EVENT, "Process exit fork test");
    }
}

} // namespace

TEST(cat_event, fork_inside_process_exit_callback_delivers_remaining_reaped_exits)
{
#ifdef CAT_COROUTINE_USE_THREAD_CONTEXT
    SKIP_IF_(1, "Unable to test fork with thread-context");
#endif
    SKIP_IF_TSAN("ThreadSanitizer does not support fork with threads");

    test_fork_proc_exit_ctx_s ctx = {};
    ctx.p1.data = &ctx;
    ctx.p2.data = &ctx;

    char sh_bin[] = "/bin/sh";
    char arg_c[] = "-c";
    char cmd1[] = "exit 7";
    char cmd2[] = "exit 9";
    char *args1[] = { sh_bin, arg_c, cmd1, nullptr };
    char *args2[] = { sh_bin, arg_c, cmd2, nullptr };

    uv_process_options_t opts1 = {};
    opts1.exit_cb = test_fork_proc_exit_cb;
    opts1.file = sh_bin;
    opts1.args = args1;

    uv_process_options_t opts2 = {};
    opts2.exit_cb = test_fork_proc_exit_cb;
    opts2.file = sh_bin;
    opts2.args = args2;

    cat_coroutine_t *main_co = cat_coroutine_get_current();
    cat_pid_t child_pid = -1;
    ctx.waiter = co([&] {
        ASSERT_EQ(cat_time_delay(CAT_TIMEOUT_FOREVER), CAT_RET_NONE);
        child_pid = fork();
        if (child_pid == 0) {
            alarm(3);
            cat_event_fork();
            if (cat_time_delay(15) != CAT_RET_OK) {
                _exit(10);
            }
            if (*ctx.other_count != 1) {
                _exit(20 + *ctx.other_count);
            }
            if (*ctx.other_status != ctx.expected_other_status) {
                _exit(30);
            }
            if (uv_is_active(reinterpret_cast<const uv_handle_t *>(ctx.other_proc))) {
                _exit(40);
            }
            _exit(0);
        }
        cat_coroutine_schedule(main_co, EVENT, "Process exit fork parent done");
    });

    ASSERT_EQ(uv_spawn(&CAT_EVENT_G(loop), &ctx.p1, &opts1), 0);
    DEFER({
        if (!uv_is_closing(reinterpret_cast<const uv_handle_t *>(&ctx.p1))) {
            uv_close(reinterpret_cast<uv_handle_t *>(&ctx.p1), nullptr);
        }
        cat_coroutine_wait_all();
    });
    ASSERT_EQ(uv_spawn(&CAT_EVENT_G(loop), &ctx.p2, &opts2), 0);
    DEFER({
        if (!uv_is_closing(reinterpret_cast<const uv_handle_t *>(&ctx.p2))) {
            uv_close(reinterpret_cast<uv_handle_t *>(&ctx.p2), nullptr);
        }
    });

    /* Wait with WNOWAIT until both children are zombies so uv__wait_children reaps both in one batch */
    for (uv_pid_t pid : { ctx.p1.pid, ctx.p2.pid }) {
        siginfo_t info = {};
        int wait_rc;
        do {
            wait_rc = waitid(P_PID, static_cast<id_t>(pid), &info, WEXITED | WNOWAIT);
        } while (wait_rc == -1 && errno == EINTR);
        ASSERT_EQ(wait_rc, 0);
    }
    ASSERT_EQ(cat_time_delay(CAT_TIMEOUT_FOREVER), CAT_RET_NONE);
    SKIP_IF_(child_pid < 0, "Fork failed");
    ASSERT_TRUE(cat_time_delay(5));
    EXPECT_EQ(ctx.p1_count, 1);
    EXPECT_EQ(ctx.p2_count, 1);
    EXPECT_EQ(ctx.p1_status, 7);
    EXPECT_EQ(ctx.p2_status, 9);

    int wstatus = 0;
    ASSERT_EQ(waitpid(child_pid, &wstatus, 0), child_pid);
    ASSERT_TRUE(WIFEXITED(wstatus));
    ASSERT_EQ(WEXITSTATUS(wstatus), 0);
}

namespace {

void test_fork_wake_thread(void *arg)
{
    cat_coroutine_wake(static_cast<cat_coroutine_t *>(arg));
}

} // namespace

TEST(cat_event, fork_with_queued_cross_thread_wake_recovers_in_child)
{
#ifdef CAT_COROUTINE_USE_THREAD_CONTEXT
    SKIP_IF_(1, "Unable to test fork with thread-context");
#endif
    SKIP_IF_TSAN("ThreadSanitizer does not support fork with threads");
#ifndef CAT_THREAD_SAFE
    SKIP_IF_(1, "Requires thread-safe build");
#endif

    ASSERT_TRUE(cat_coroutine_wait_all());
    cat_pid_t outer_pid = fork();
    SKIP_IF_(outer_pid < 0, "Fork failed");

    if (outer_pid == 0) {
        cat_event_fork();

        int wake_count = 0;
        cat_coroutine_t *sibling = co([&] {
            for (int round = 0; round < 2; round++) {
                (void) cat_time_delay(CAT_TIMEOUT_FOREVER);
                wake_count++;
            }
        });

        /* Queue a cross-thread wake without yielding to drain wakeup_queue yet */
        uv_thread_t parent_waker;
        if (uv_thread_create(&parent_waker, test_fork_wake_thread, sibling) != 0) {
            _exit(2);
        }
        (void) uv_thread_join(&parent_waker);

        cat_pid_t inner_pid = cat_os_fork();
        if (inner_pid == 0) {
            alarm(3);
            if (cat_time_delay(10) != CAT_RET_OK) {
                _exit(3);
            }
            if (wake_count != 1) {
                /* Pre-fork cross-thread wake must still be delivered in the child */
                _exit(10);
            }
            uv_thread_t child_waker;
            if (uv_thread_create(&child_waker, test_fork_wake_thread, sibling) != 0) {
                _exit(4);
            }
            (void) uv_thread_join(&child_waker);
            if (cat_time_delay(15) != CAT_RET_OK) {
                _exit(5);
            }
            if (wake_count != 2) {
                /* Post-fork cross-thread wake must also be delivered in the child */
                _exit(20);
            }
            _exit(0);
        }

        (void) cat_time_delay(15);
        if (inner_pid < 0 || wake_count != 1) {
            _exit(6);
        }
        cat_coroutine_resume(sibling, nullptr, nullptr);
        (void) cat_coroutine_wait_all();
        int inner_status = 0;
        if (waitpid(inner_pid, &inner_status, 0) != inner_pid) {
            _exit(7);
        }
        if (!WIFEXITED(inner_status)) {
            _exit(8);
        }
        _exit(WEXITSTATUS(inner_status));
    }

    int wstatus = 0;
    ASSERT_EQ(waitpid(outer_pid, &wstatus, 0), outer_pid);
    ASSERT_TRUE(WIFEXITED(wstatus));
    ASSERT_EQ(WEXITSTATUS(wstatus), 0);
}

#ifdef CAT_THREAD_SAFE
TEST(cat_event, fork_delivers_cross_thread_wake_queued_before_fork)
{
#ifdef CAT_COROUTINE_USE_THREAD_CONTEXT
    SKIP_IF_(1, "Unable to test fork with thread-context");
#endif
    SKIP_IF_TSAN("ThreadSanitizer does not support fork with threads");

    ASSERT_TRUE(cat_coroutine_wait_all());

    static cat_thread_wait_t wait;
    static int state; /* 0: waiting, 1: woken, 2: failed */
    state = 0;
    ASSERT_TRUE(cat_thread_wait_init(&wait));

    co([] {
        state = cat_thread_wait_park(&wait, 1000) ? 1 : 2;
    });
    ASSERT_EQ(state, 0);

    uv_thread_t poster;
    ASSERT_EQ(uv_thread_create(&poster, [](void *arg) {
        (void) cat_thread_wait_wake(static_cast<cat_thread_wait_t *>(arg));
    }, &wait), 0);
    ASSERT_EQ(uv_thread_join(&poster), 0);

    cat_pid_t pid = cat_os_fork();
    ASSERT_GE(pid, 0);
    if (pid == 0) {
        alarm(5);
        for (int i = 0; i < 300 && state == 0; i++) {
            (void) cat_time_delay(10);
        }
        _exit(state == 1 ? 0 : (state == 0 ? 10 : 11));
    }

    for (int i = 0; i < 300 && state == 0; i++) {
        (void) cat_time_delay(10);
    }
    EXPECT_EQ(state, 1);

    int status = 0;
    ASSERT_EQ(waitpid(pid, &status, 0), pid);
    ASSERT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 0);

    ASSERT_TRUE(cat_coroutine_wait_all());
    cat_thread_wait_destroy(&wait);
}
#endif

TEST(cat_event, runtime_shutdown_after_async_wakeup_keeps_async_watcher_armed)
{
#ifdef CAT_COROUTINE_USE_THREAD_CONTEXT
    SKIP_IF_(1, "Unable to test fork with thread-context");
#endif
    SKIP_IF_TSAN("ThreadSanitizer does not support fork with threads");

    ASSERT_TRUE(cat_coroutine_wait_all());
    cat_pid_t pid = fork();
    SKIP_IF_(pid < 0, "Fork failed");

    if (pid == 0) {
        alarm(2);
        cat_event_fork();

        /* Wake this coroutine from uv__async_io so the scheduler coroutine
         * suspends inside the backend I/O callback before post-callback rearm */
        if (!work(CAT_WORK_KIND_FAST_IO, [] {}, TEST_IO_TIMEOUT)) {
            _exit(2);
        }

        uv_work_t delayed = {};
        if (uv_queue_work(&CAT_EVENT_G(loop), &delayed,
            [](uv_work_t *) { cat_sys_usleep(10 * 1000); },
            [](uv_work_t *, int) {}) != 0) {
            _exit(3);
        }

        /* Shutdown polls the loop directly without returning to the suspended
         * scheduler frame first, so async_io_watcher must already be re-queued */
        if (!cat_event_runtime_shutdown()) {
            _exit(4);
        }
        _exit(0);
    }

    int wstatus = 0;
    ASSERT_EQ(waitpid(pid, &wstatus, 0), pid);
    ASSERT_TRUE(WIFEXITED(wstatus));
    ASSERT_EQ(WEXITSTATUS(wstatus), 0);
}
#endif
