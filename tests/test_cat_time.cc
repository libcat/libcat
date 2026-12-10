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

/* cat_api.h does not aggregate the interrupt header yet */
#include "cat_interrupt.h"

TEST(cat_time, nsec)
{
    cat_nsec_t s = cat_time_nsec();
    ASSERT_EQ(cat_sys_usleep(100), 0);
    ASSERT_GT(cat_time_nsec() - s, 10);
}

TEST(cat_time, msec)
{
    cat_msec_t s = cat_time_msec();
    const cat_nsec_t start = cat_time_nsec();
    const cat_nsec_t timeout = static_cast<cat_nsec_t>(TEST_IO_TIMEOUT) * 1000 * 1000;
    // The fast clock may not tick during one native wait; bound observed progress with the precise monotonic clock.
    do {
        ASSERT_EQ(cat_sys_usleep(3000), 0);
    } while (cat_time_msec() - s <= 1 && cat_time_nsec() - start < timeout);
    ASSERT_GT(cat_time_msec() - s, 1);
}

TEST(cat_time, nsec2)
{
    cat_nsec_t s = cat_time_nsec2();
    ASSERT_EQ(cat_sys_usleep(100), 0);
    ASSERT_GT(cat_time_nsec2() - s, 10);
}

TEST(cat_time, msec2)
{
    cat_nsec_t s = cat_time_msec2();
    ASSERT_EQ(cat_sys_usleep(3000), 0);
    ASSERT_GT(cat_time_msec2() - s, 1);
}

TEST(cat_time, microtime)
{
    double s = cat_microtime();
    ASSERT_EQ(cat_sys_usleep(3000), 0);
    ASSERT_GT(cat_microtime() - s, 0.001);
}

TEST(cat_time, msec_cached)
{
    ASSERT_TRUE(cat_coroutine_wait_all()); // call it before timing test
    cat_msec_t s = cat_time_msec_cached();
    ASSERT_EQ(cat_time_msec_cached() - s, 0);
    ASSERT_EQ(cat_time_msleep(3), 0);
    ASSERT_GT(cat_time_msec_cached() - s, 0);
}

TEST(cat_time, msleep)
{
    ASSERT_TRUE(cat_coroutine_wait_all()); // call it before timing test
    cat_msec_t s = cat_time_msec();
    ASSERT_EQ(cat_time_msleep(10), 0);
    s = cat_time_msec() - s;
    ASSERT_GE(s, 5);
}

TEST(cat_time, usleep)
{
    ASSERT_TRUE(cat_coroutine_wait_all()); // call it before timing test
    cat_msec_t s = cat_time_msec();
    ASSERT_EQ(cat_time_usleep(10 * 1000), 0);
    s = cat_time_msec() - s;
    ASSERT_GE(s, 5);
}

TEST(cat_time, nanosleep)
{
    ASSERT_TRUE(cat_coroutine_wait_all()); // call it before timing test
    cat_msec_t s = cat_time_msec();
    cat_timespec time = { 0, 10 * 1000 * 1000 };
    ASSERT_EQ(cat_time_nanosleep(&time, nullptr), 0);
    s = cat_time_msec() - s;
    ASSERT_GE(s, 5);
}

TEST(cat_time, sleep_zero)
{
    cat_coroutine_switches_t switches = cat_coroutine_get_global_switches();
    cat_event_round_t round = cat_event_get_round();
    ASSERT_TRUE(cat_time_delay(0));
    ASSERT_GT(cat_coroutine_get_global_switches(), switches);
    ASSERT_GT(cat_event_get_round(), round);
}

static std::string time_format_msec(cat_msec_t msec)
{
    char *s = cat_time_format_msec(msec);
    DEFER(cat_free(s));
    return std::string(s);
}

TEST(cat_time, format_msec)
{
    ASSERT_EQ(time_format_msec(1ULL), "1ms");
    ASSERT_EQ(time_format_msec(10ULL), "10ms");
    ASSERT_EQ(time_format_msec(100ULL), "100ms");
    ASSERT_EQ(time_format_msec(1000ULL), "1s0ms");
    ASSERT_EQ(time_format_msec(1001ULL), "1s1ms");
    ASSERT_EQ(time_format_msec(60ULL * 1000ULL), "1m0s0ms");
    ASSERT_EQ(time_format_msec(60ULL * 1000ULL + 1000ULL + 1ULL), "1m1s1ms");
    ASSERT_EQ(time_format_msec(60ULL * 60ULL * 1000ULL), "1h0m0s0ms");
    ASSERT_EQ(time_format_msec(24ULL * 60ULL * 60ULL * 1000ULL + 60ULL * 60ULL * 1000ULL + 60ULL * 1000ULL + 1000ULL + 1ULL), "1d1h1m1s1ms");
    ASSERT_EQ(time_format_msec(365ULL * 24ULL * 60ULL * 60ULL * 1000ULL), "365d0h0m0s0ms");
}

TEST(cat_time, delay_cancel)
{
    cat_coroutine_t *coroutine = co([] {
        ASSERT_EQ(cat_time_delay(CAT_TIMEOUT_FOREVER), CAT_RET_NONE);
    });
    ASSERT_TRUE(cat_coroutine_resume(coroutine, nullptr, nullptr));
}

TEST(cat_time, sleep_cancel)
{
    cat_coroutine_t *coroutine = co([] {
        ASSERT_EQ(cat_time_sleep(1), 1);
        ASSERT_EQ(cat_get_last_error_code(), CAT_ECANCELED);
    });
    ASSERT_TRUE(cat_coroutine_resume(coroutine, nullptr, nullptr));
}

TEST(cat_time, msleep_cancel)
{
    cat_coroutine_t *coroutine = co([] {
        ASSERT_EQ(cat_time_msleep(1), 1);
        ASSERT_EQ(cat_get_last_error_code(), CAT_ECANCELED);
    });
    ASSERT_TRUE(cat_coroutine_resume(coroutine, nullptr, nullptr));
}

TEST(cat_time, msleep_cancel2)
{
    ASSERT_TRUE(cat_coroutine_wait_all()); // call it before timing test
    cat_coroutine_t *waiter = cat_coroutine_get_current();
    bool done = false;
    co([&] {
        ASSERT_EQ(cat_time_msleep(10), 0);
        done = true;
        // cancel the sleep of main
        cat_coroutine_resume(waiter, nullptr, nullptr);
    });
    cat_msec_t s = cat_time_msec();
    ASSERT_GT(cat_time_msleep(100), 0);
    s = cat_time_msec() - s;
    ASSERT_GE(s, 5);
    ASSERT_EQ(done, true);
    ASSERT_EQ(cat_time_msleep(1), 0);
    ASSERT_EQ(cat_time_msleep(1), 0);
    ASSERT_EQ(cat_time_msleep(1), 0);
}

TEST(cat_time, usleep_cancel)
{
    cat_coroutine_t *coroutine = co([] {
        ASSERT_EQ(cat_time_usleep(1000), -1);
        ASSERT_EQ(cat_get_last_error_code(), CAT_ECANCELED);
    });
    ASSERT_TRUE(cat_coroutine_resume(coroutine, nullptr, nullptr));
}

TEST(cat_time, nanosleep_cancel)
{
    cat_coroutine_t *coroutine = co([] {
        struct cat_timespec req;
        struct cat_timespec rem;
        req.tv_sec = 1;
        req.tv_nsec = 1000 * 1000;
        ASSERT_EQ(cat_time_nanosleep(&req, &rem), -1);
        ASSERT_EQ(rem.tv_sec, 1);
        ASSERT_EQ(rem.tv_nsec, 1000 * 1000);
        ASSERT_EQ(cat_get_last_error_code(), CAT_ECANCELED);
    });
    ASSERT_TRUE(cat_coroutine_resume(coroutine, nullptr, nullptr));
}

TEST(cat_time, nanosleep_inval)
{
    struct cat_timespec req;
    req.tv_sec = -1;
    req.tv_nsec = 0;
    ASSERT_EQ(cat_time_nanosleep(&req, nullptr), -1);
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);
    req.tv_sec = 0;
    req.tv_nsec = -1;
    ASSERT_EQ(cat_time_nanosleep(&req, nullptr), -1);
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);
    req.tv_sec = 1;
    req.tv_nsec = 999999999 + 1;
    ASSERT_EQ(cat_time_nanosleep(&req, nullptr), -1);
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);
}

TEST(cat_time, tv2to)
{
    struct timeval tv;
    ASSERT_EQ(cat_time_tv2to(nullptr), -1);
    tv.tv_sec = -1;
    tv.tv_usec = 0;
    ASSERT_EQ(cat_time_tv2to(&tv), -1);
    tv.tv_sec = 1;
    tv.tv_usec = 1;
    ASSERT_EQ(cat_time_tv2to(&tv), 1000);
    tv.tv_usec = 1000;
    ASSERT_EQ(cat_time_tv2to(&tv), 1001);
    if (sizeof(tv.tv_sec) >= sizeof(int64_t)) {
        tv.tv_sec = static_cast<decltype(tv.tv_sec)>(INT64_MAX / 1000 + 1);
        tv.tv_usec = 0;
        ASSERT_EQ(cat_time_tv2to(&tv), INT64_MAX);
        tv.tv_sec = static_cast<decltype(tv.tv_sec)>(INT64_MIN);
        tv.tv_usec = 0;
        ASSERT_EQ(cat_time_tv2to(&tv), CAT_TIMEOUT_FOREVER);
    }
}

TEST(cat_time, blocking)
{
    cat_coroutine_t *coroutine = co([] {
        cat_msec_t r = cat_time_msleep(1);
        ASSERT_EQ(r, 1);
        ASSERT_EQ(cat_get_last_error_code(), CAT_ECANCELED);
    });
    cat_sys_usleep(10);
    ASSERT_TRUE(cat_time_delay(0));
    ASSERT_TRUE(cat_coroutine_resume(coroutine, nullptr, nullptr));
}

/* A delay must not come back before the time it was asked to wait. Coming back later is
 * allowed, because a busy scheduler or the clock resolution can push the wakeup out, but
 * an early return breaks anything that relies on the delay having elapsed.
 *
 * The timer has a millisecond resolution, so a delay may legitimately come back that much
 * early. Compare in microseconds, because a millisecond comparison would round the one
 * millisecond of allowed granularity away and report a compliant delay as early */

#define TEST_DELAY_GRANULARITY_US 1000

TEST(cat_time, delay_does_not_return_early)
{
    for (cat_timeout_t timeout : { (cat_timeout_t) 10, (cat_timeout_t) 50, (cat_timeout_t) 200 }) {
        SCOPED_TRACE(timeout);
        co([timeout] {
            cat_msec_t begin = cat_time_nsec();
            ASSERT_EQ(cat_time_delay(timeout), CAT_RET_OK);
            cat_msec_t elapsed_us = (cat_time_nsec() - begin) / 1000;
            EXPECT_GE(elapsed_us + TEST_DELAY_GRANULARITY_US, (cat_msec_t) timeout * 1000)
                << "returned after " << elapsed_us << "us, before the " << timeout << "ms it was given";
        });
        ASSERT_TRUE(cat_coroutine_wait_all());
    }
}

#ifndef CAT_OS_WIN
#include <unistd.h>
#endif

namespace {

/* The read end is the interrupt source, the write end stands in for the signal
 * handler that forwards the signal */
struct time_interrupt_pipe_s {
    cat_os_socket_t fds[2];
    int write_count;

    time_interrupt_pipe_s()
    {
        fds[0] = CAT_OS_INVALID_SOCKET;
        fds[1] = CAT_OS_INVALID_SOCKET;
        write_count = 0;
    }

    ~time_interrupt_pipe_s()
    {
        if (fds[0] != CAT_OS_INVALID_SOCKET) {
#ifdef CAT_OS_WIN
            closesocket(fds[0]);
#else
            close(fds[0]);
#endif
        }
        if (fds[1] != CAT_OS_INVALID_SOCKET) {
#ifdef CAT_OS_WIN
            closesocket(fds[1]);
#else
            close(fds[1]);
#endif
        }
    }

    bool open()
    {
#ifdef CAT_OS_WIN
        SOCKET listener = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listener == INVALID_SOCKET) {
            return false;
        }
        struct sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        int addr_len = (int) sizeof(addr);
        if (::bind(listener, reinterpret_cast<struct sockaddr *>(&addr), addr_len) != 0 ||
            ::getsockname(listener, reinterpret_cast<struct sockaddr *>(&addr), &addr_len) != 0 ||
            ::listen(listener, 1) != 0) {
            closesocket(listener);
            return false;
        }
        SOCKET writer = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (writer == INVALID_SOCKET) {
            closesocket(listener);
            return false;
        }
        if (::connect(writer, reinterpret_cast<struct sockaddr *>(&addr), addr_len) != 0) {
            closesocket(writer);
            closesocket(listener);
            return false;
        }
        SOCKET reader = ::accept(listener, nullptr, nullptr);
        closesocket(listener);
        if (reader == INVALID_SOCKET) {
            closesocket(writer);
            return false;
        }
        u_long nonblock = 1;
        BOOL nodelay = TRUE;
        if (ioctlsocket(reader, FIONBIO, &nonblock) != 0 ||
            setsockopt(writer, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&nodelay), sizeof(nodelay)) != 0) {
            closesocket(reader);
            closesocket(writer);
            return false;
        }
        fds[0] = reader;
        fds[1] = writer;
        return true;
#else
        return pipe(fds) == 0;
#endif
    }

    bool write_byte()
    {
#ifdef CAT_OS_WIN
        if (send(fds[1], "!", 1, 0) != 1) {
            return false;
        }
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(fds[0], &rfds);
        struct timeval tv = {0, 10000};
        (void) ::select(0, &rfds, nullptr, nullptr, &tv);
#else
        if (write(fds[1], "!", 1) != 1) {
            return false;
        }
#endif
        write_count++;
        return true;
    }
};

/* A timer callback runs after the poll of its round, so a byte written here is
 * reported to the waiter in the next loop round */
void time_interrupt_write(cat_time_timeout_t *timer, cat_data_t *data)
{
    time_interrupt_pipe_s *pipe = (time_interrupt_pipe_s *) data;

    (void) timer;
    ASSERT_TRUE(pipe->write_byte());
}

cat_msec_t time_elapsed_msec(cat_nsec_t begin)
{
    return (cat_time_nsec() - begin) / (1000 * 1000);
}

} // namespace

/* The elapsed interval starts before the writer timer is armed. Arming it takes a
 * real interval on a loaded runner, and a later start would leave that interval
 * out of the measurement */
TEST(cat_time, wait_ex_is_interrupted_by_a_source)
{
    time_interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));
    DEFER(cat_interrupt_source_clear());
    cat_nsec_t begin = cat_time_nsec();
    cat_time_timeout_t *writer = cat_time_timeout_init(time_interrupt_write, &pipe, 10);
    ASSERT_NE(writer, nullptr);
    DEFER(cat_time_timeout_close(writer));
    bool ret = cat_time_wait_ex(1000, CAT_TIME_FLAG_INTERRUPTIBLE);
    cat_msec_t elapsed = time_elapsed_msec(begin);

    ASSERT_FALSE(ret);
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINTR);
    ASSERT_GE(elapsed, 5);
    ASSERT_LT(elapsed, 500);
}

TEST(cat_time, delay_ex_is_interrupted_by_a_source)
{
    time_interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));
    DEFER(cat_interrupt_source_clear());
    cat_nsec_t begin = cat_time_nsec();
    cat_time_timeout_t *writer = cat_time_timeout_init(time_interrupt_write, &pipe, 10);
    ASSERT_NE(writer, nullptr);
    DEFER(cat_time_timeout_close(writer));
    cat_ret_t ret = cat_time_delay_ex(1000, CAT_TIME_FLAG_INTERRUPTIBLE);
    cat_msec_t elapsed = time_elapsed_msec(begin);

    ASSERT_EQ(ret, CAT_RET_ERROR);
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINTR);
    ASSERT_GE(elapsed, 5);
    ASSERT_LT(elapsed, 500);
}

TEST(cat_time, msleep_ex_reports_the_remaining_time)
{
    time_interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));
    DEFER(cat_interrupt_source_clear());
    cat_nsec_t begin = cat_time_nsec();
    cat_time_timeout_t *writer = cat_time_timeout_init(time_interrupt_write, &pipe, 10);
    ASSERT_NE(writer, nullptr);
    DEFER(cat_time_timeout_close(writer));
    cat_msec_t remaining = cat_time_msleep_ex(1000, CAT_TIME_FLAG_INTERRUPTIBLE);
    cat_msec_t elapsed = time_elapsed_msec(begin);

    ASSERT_EQ(cat_get_last_error_code(), CAT_EINTR);
    /* the unslept time is what the deadline has left, neither the whole request
     * nor the zero that an expired timer reports */
    ASSERT_GT(remaining, 0);
    ASSERT_LE(remaining, 1000 - 5);
    ASSERT_GE(elapsed, 5);
    ASSERT_LT(elapsed, 500);
}

TEST(cat_time, wait_ex_forever_is_interrupted_by_a_source)
{
    time_interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));
    DEFER(cat_interrupt_source_clear());
    cat_time_timeout_t *writer = cat_time_timeout_init(time_interrupt_write, &pipe, 10);
    ASSERT_NE(writer, nullptr);
    DEFER(cat_time_timeout_close(writer));

    cat_bool_t interrupted = cat_false;
    /* CAT_TIMEOUT_FOREVER has no timer, so the main coroutine keeps the loop
     * alive with a delay while the child waits without a deadline */
    co([&] {
        interrupted = !cat_time_wait_ex(CAT_TIMEOUT_FOREVER, CAT_TIME_FLAG_INTERRUPTIBLE) &&
            cat_get_last_error_code() == CAT_EINTR;
    });
    ASSERT_EQ(cat_time_delay(100), CAT_RET_OK);
    ASSERT_TRUE(cat_coroutine_wait_all());

    ASSERT_TRUE(interrupted);
}

TEST(cat_time, delay_ex_forever_is_interrupted_by_a_source)
{
    time_interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));
    DEFER(cat_interrupt_source_clear());
    cat_time_timeout_t *writer = cat_time_timeout_init(time_interrupt_write, &pipe, 10);
    ASSERT_NE(writer, nullptr);
    DEFER(cat_time_timeout_close(writer));

    cat_bool_t interrupted = cat_false;
    co([&] {
        interrupted = cat_time_delay_ex(CAT_TIMEOUT_FOREVER, CAT_TIME_FLAG_INTERRUPTIBLE) == CAT_RET_ERROR &&
            cat_get_last_error_code() == CAT_EINTR;
    });
    ASSERT_EQ(cat_time_delay(100), CAT_RET_OK);
    ASSERT_TRUE(cat_coroutine_wait_all());

    ASSERT_TRUE(interrupted);
}

TEST(cat_time, delay_ignores_a_source_without_the_flag)
{
    time_interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));
    DEFER(cat_interrupt_source_clear());
    cat_nsec_t begin = cat_time_nsec();
    cat_time_timeout_t *writer = cat_time_timeout_init(time_interrupt_write, &pipe, 10);
    ASSERT_NE(writer, nullptr);
    DEFER(cat_time_timeout_close(writer));

    cat_clear_last_error();
    cat_ret_t ret = cat_time_delay(100);
    cat_msec_t elapsed = time_elapsed_msec(begin);

    /* the default variant is not registered, so the signal leaves it alone */
    ASSERT_EQ(ret, CAT_RET_OK);
    ASSERT_NE(cat_get_last_error_code(), CAT_EINTR);
    ASSERT_GE(elapsed + TEST_DELAY_GRANULARITY_US / 1000, 100);
    ASSERT_LT(elapsed, 500);
}

TEST(cat_time, wait_ignores_a_source_without_the_flag)
{
    time_interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));
    DEFER(cat_interrupt_source_clear());
    cat_nsec_t begin = cat_time_nsec();
    cat_time_timeout_t *writer = cat_time_timeout_init(time_interrupt_write, &pipe, 10);
    ASSERT_NE(writer, nullptr);
    DEFER(cat_time_timeout_close(writer));

    cat_clear_last_error();
    bool ret = cat_time_wait(100);
    cat_msec_t elapsed = time_elapsed_msec(begin);

    /* a wake would return true, so the timeout result proves the signal did not
     * end the wait */
    ASSERT_FALSE(ret);
    ASSERT_EQ(cat_get_last_error_code(), CAT_ETIMEDOUT);
    ASSERT_GE(elapsed + TEST_DELAY_GRANULARITY_US / 1000, 100);
    ASSERT_LT(elapsed, 500);
}

TEST(cat_time, wait_ex_reports_the_timeout_without_a_signal)
{
    time_interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));
    DEFER(cat_interrupt_source_clear());

    cat_nsec_t begin = cat_time_nsec();
    bool ret = cat_time_wait_ex(10, CAT_TIME_FLAG_INTERRUPTIBLE);
    cat_msec_t elapsed = time_elapsed_msec(begin);

    /* registration alone must not turn the expiry into an interrupt */
    ASSERT_FALSE(ret);
    ASSERT_EQ(cat_get_last_error_code(), CAT_ETIMEDOUT);
    ASSERT_GE(elapsed + TEST_DELAY_GRANULARITY_US / 1000, 10);
    ASSERT_LT(elapsed, 500);
}

TEST(cat_time, a_signal_after_the_timeout_does_not_report_eintr)
{
    time_interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));
    DEFER(cat_interrupt_source_clear());
    cat_nsec_t begin = cat_time_nsec();
    /* the byte arrives after the wait has already expired, so the timeout wins */
    cat_time_timeout_t *writer = cat_time_timeout_init(time_interrupt_write, &pipe, 50);
    ASSERT_NE(writer, nullptr);
    DEFER(cat_time_timeout_close(writer));
    bool ret = cat_time_wait_ex(10, CAT_TIME_FLAG_INTERRUPTIBLE);
    cat_msec_t elapsed = time_elapsed_msec(begin);

    ASSERT_FALSE(ret);
    ASSERT_EQ(cat_get_last_error_code(), CAT_ETIMEDOUT);
    ASSERT_GE(elapsed + TEST_DELAY_GRANULARITY_US / 1000, 10);
    ASSERT_LT(elapsed, 50);

    /* let the late byte arrive and be drained with no waiter registered */
    ASSERT_EQ(cat_time_delay(60), CAT_RET_OK);
    ASSERT_EQ(pipe.write_count, 1);
}

namespace {

void timeout_noop(cat_time_timeout_t *timer, cat_data_t *data)
{
    (void) timer;
    (void) data;
}

} // namespace

/* The header promises that a second close through the same pointer is harmless. */
TEST(cat_time, a_timeout_can_be_closed_twice)
{
    cat_time_timeout_t *timer = cat_time_timeout_init(timeout_noop, nullptr, 1000);
    ASSERT_NE(timer, nullptr);
    cat_time_timeout_close(timer);
    cat_time_timeout_close(timer);
    /* let the close callback run so the timer is released */
    ASSERT_EQ(cat_time_msleep(1), 0);
}

TEST(cat_time, wait_start_does_not_deduct_prior_cpu_work)
{
    ASSERT_EQ(cat_time_delay(1), CAT_RET_OK);
    cat_sys_usleep(80 * 1000);

    cat_timeout_t timeout = 50;
    CAT_TIME_WAIT_START() {
        ASSERT_EQ(cat_time_delay(5), CAT_RET_OK);
    } CAT_TIME_WAIT_END(timeout);

    ASSERT_GT(timeout, 10);
}

TEST(cat_time, cpu_work_after_timer_does_not_delay_other_timers)
{
    ASSERT_TRUE(cat_coroutine_wait_all());
    cat_nsec_t burner_end = 0;
    cat_msec_t post_burner_elapsed = -1;

    /* Arm a 300ms timer, then burn 350ms inside a 10ms timeout callback so real
     * time passes 300ms while loop->time stays near 10ms */
    co([&] {
        ASSERT_EQ(cat_time_msleep(300), 0);
        ASSERT_GT(burner_end, 0);
        post_burner_elapsed = time_elapsed_msec(burner_end);
    });

    cat_time_timeout_t *burner = cat_time_timeout_init([](cat_time_timeout_t *timer, cat_data_t *data) {
        (void) timer;
        cat_sys_usleep(350 * 1000);
        *static_cast<cat_nsec_t *>(data) = cat_time_nsec();
    }, &burner_end, 10);
    ASSERT_NE(burner, nullptr);
    DEFER(cat_time_timeout_close(burner); cat_time_delay(0));

    ASSERT_TRUE(cat_coroutine_wait_all());
    /* Without refreshing loop->time before polling, the 300ms timer sleeps an
     * extra ~290ms after burner returns instead of firing on the immediate poll */
    ASSERT_GE(post_burner_elapsed, 0);
    ASSERT_LT(post_burner_elapsed, 200);
}

TEST(cat_time, same_round_zero_delay_does_not_block_expired_timer)
{
    ASSERT_TRUE(cat_coroutine_wait_all());
    cat_event_round_t r0 = cat_event_get_round();
    cat_event_round_t ta_round = 0;
    cat_event_round_t tc_round = 0;

    co([&] {
        ASSERT_EQ(cat_time_msleep(25), 0);
        ta_round = cat_event_get_round();
    });

    cat_time_timeout_t *kick = cat_time_timeout_init(timeout_noop, nullptr, 1);
    ASSERT_NE(kick, nullptr);
    DEFER(cat_time_timeout_close(kick); cat_time_delay(0));

    ASSERT_NE(cat_event_io_defer_task_create([](cat_event_io_defer_task_t *task, cat_data_t *data) {
        auto *out_tc_round = static_cast<cat_event_round_t *>(data);
        cat_event_io_defer_task_close(task);
        /* Runs in the check phase of round r0 + 1: arm a same-round 0ms timer
         * whose deadline is earlier than the 25ms timer, then advance real time
         * past 25ms before uv__run_timers runs */
        co([out_tc_round] {
            ASSERT_EQ(cat_time_delay(0), CAT_RET_OK);
            *out_tc_round = cat_event_get_round();
        });
        cat_sys_usleep(35 * 1000);
    }, &tc_round), nullptr);

    ASSERT_TRUE(cat_coroutine_wait_all());
    ASSERT_EQ(ta_round, r0 + 1);
    ASSERT_EQ(tc_round, r0 + 2);
}
