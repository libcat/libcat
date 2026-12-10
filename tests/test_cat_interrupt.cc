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
  | Author: Yun Dou <dixyes@gmail.com>                                       |
  +--------------------------------------------------------------------------+
 */

#include "test.h"

/* cat_api.h does not aggregate the interrupt header yet */
#include "cat_interrupt.h"
#include "cat_poll.h"
#ifdef CAT_THREAD_SAFE
#include "cat_thread.h"
#endif

#ifndef CAT_OS_WIN
#include <unistd.h>
#endif

namespace {

struct interrupt_probe_s {
    cat_interrupt_waiter_t waiter;
    int wake_count;
    cat_bool_t self_unregister;
    cat_bool_t registered;
};

void interrupt_probe_wake(cat_interrupt_waiter_t *waiter)
{
    interrupt_probe_s *probe = cat_container_of(waiter, interrupt_probe_s, waiter);

    probe->wake_count++;

    if (probe->self_unregister) {
        /* The dispatch walk must survive a waiter that leaves the queue from
         * its own wake callback */
        cat_interrupt_waiter_unregister(waiter);
        probe->registered = cat_false;
    }
}

void interrupt_probe_init(interrupt_probe_s *probe, cat_bool_t self_unregister = cat_false)
{
    probe->waiter.wake = interrupt_probe_wake;
    probe->wake_count = 0;
    probe->self_unregister = self_unregister;
    probe->registered = cat_false;
}

void interrupt_probe_register(interrupt_probe_s *probe)
{
    cat_interrupt_waiter_register(&probe->waiter);
    probe->registered = cat_true;
}

void interrupt_probe_unregister(interrupt_probe_s *probe)
{
    if (probe->registered) {
        cat_interrupt_waiter_unregister(&probe->waiter);
        probe->registered = cat_false;
    }
}

struct interrupt_pipe_s {
    cat_os_socket_t fds[2];

    interrupt_pipe_s()
    {
        fds[0] = CAT_OS_INVALID_SOCKET;
        fds[1] = CAT_OS_INVALID_SOCKET;
    }

    ~interrupt_pipe_s()
    {
        close_fd(&fds[0]);
        close_fd(&fds[1]);
    }

    static bool close_fd(cat_os_socket_t *fd)
    {
        if (*fd == CAT_OS_INVALID_SOCKET) {
            return true;
        }
        cat_os_socket_t target = *fd;
        *fd = CAT_OS_INVALID_SOCKET;
#ifdef CAT_OS_WIN
        return closesocket(target) == 0;
#else
        return close(target) == 0;
#endif
    }

    bool close_writer()
    {
        return close_fd(&fds[1]);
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
        return true;
#else
        return write(fds[1], "!", 1) == 1;
#endif
    }
};

} // namespace

TEST(cat_interrupt, an_invalid_descriptor_is_refused)
{
    ASSERT_EQ(cat_interrupt_source_set(CAT_OS_INVALID_SOCKET), cat_false);
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);
}

TEST(cat_interrupt, a_descriptor_that_cannot_be_polled_is_refused)
{
    std::string path = get_random_path();
    ASSERT_EQ(cat_fs_put_contents(path.c_str(), CAT_STRL("data")), CAT_STRLEN("data"));
    DEFER(cat_fs_unlink(path.c_str()));
    cat_file_t file = cat_fs_open(path.c_str(), CAT_FS_OPEN_FLAG_RDONLY);
    ASSERT_GE(file, 0);
    DEFER(cat_fs_close(file));

    cat_pollfd_events_t revents = POLLNONE;
    if (cat_poll_one((cat_os_socket_t) file, POLLIN, &revents, 0) == CAT_RET_OK) {
        /* some platforms (event ports) report readiness for a regular file, so
         * the descriptor is pollable and the refusal can not be tested */
        GTEST_SKIP();
    }

    /* A regular file has no readiness to poll, so the watcher cannot start */
    ASSERT_EQ(cat_interrupt_source_set((cat_os_socket_t) file), cat_false);
    ASSERT_NE(cat_get_last_error_code(), 0);
    /* The refused descriptor must not be left behind as the source */
    cat_interrupt_source_clear();
}

TEST(cat_interrupt, setting_the_same_descriptor_twice_keeps_one_watcher)
{
    interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));
    /* Setting the descriptor that is already armed changes nothing, so it must
     * neither replace the watcher nor fail */
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));

    interrupt_probe_s probe;
    interrupt_probe_init(&probe);
    interrupt_probe_register(&probe);
    DEFER(interrupt_probe_unregister(&probe));
    DEFER(cat_interrupt_source_clear());

    ASSERT_TRUE(pipe.write_byte());
    ASSERT_EQ(cat_time_delay(10), CAT_RET_OK);

    /* One byte, one callback, one wake: a second watcher would add a wake */
    ASSERT_EQ(probe.wake_count, 1);
}

TEST(cat_interrupt, clearing_without_a_source_changes_nothing)
{
    interrupt_probe_s probe;
    interrupt_probe_init(&probe);
    interrupt_probe_register(&probe);
    DEFER(interrupt_probe_unregister(&probe));
    DEFER(cat_interrupt_source_clear());

    /* There is no source, so no wait can have been ended: a wake here would
     * report an interrupt that never happened */
    cat_interrupt_source_clear();
    cat_interrupt_poll_close();

    ASSERT_EQ(probe.wake_count, 0);
    ASSERT_EQ(cat_interrupt_waiter_is_interrupted(&probe.waiter), cat_false);
}

TEST(cat_interrupt, a_cleared_source_stops_waking_waiters)
{
    interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));

    interrupt_probe_s probe;
    interrupt_probe_init(&probe);
    interrupt_probe_register(&probe);
    DEFER(interrupt_probe_unregister(&probe));
    DEFER(cat_interrupt_source_clear());

    /* The clear reports the interrupt once, because the source the waiter
     * depended on is gone */
    cat_interrupt_source_clear();
    ASSERT_EQ(probe.wake_count, 1);

    /* The handle survives the clear, so a second clear must not report another
     * interrupt that no source produced */
    cat_interrupt_source_clear();
    ASSERT_EQ(probe.wake_count, 1);
}

TEST(cat_interrupt, a_closed_writer_stops_the_source)
{
    interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));

    /* The read end reports end of file and stays readable, so the source has to
     * stop instead of waking the waiters in every loop round */
    ASSERT_TRUE(pipe.close_writer());
    ASSERT_EQ(cat_time_delay(10), CAT_RET_OK);

    interrupt_probe_s probe;
    interrupt_probe_init(&probe);
    interrupt_probe_register(&probe);
    DEFER(interrupt_probe_unregister(&probe));
    DEFER(cat_interrupt_source_clear());

    /* No waiter is left to wake, and the stopped source no longer fires */
    ASSERT_EQ(cat_time_delay(10), CAT_RET_OK);
    ASSERT_EQ(probe.wake_count, 0);

    /* A source can be armed again after the old one closed */
    interrupt_pipe_s next;
    ASSERT_TRUE(next.open());
    ASSERT_TRUE(cat_interrupt_source_set(next.fds[0]));
    DEFER(cat_interrupt_source_clear());
    ASSERT_TRUE(next.write_byte());
    ASSERT_EQ(cat_time_delay(10), CAT_RET_OK);
    ASSERT_EQ(probe.wake_count, 1);
}

TEST(cat_interrupt, closing_a_runtime_without_a_source_is_harmless)
{
    /* Shutdown closes the watcher unconditionally, so it has to be safe on a
     * runtime that never set a source */
    cat_interrupt_poll_close();
    cat_interrupt_poll_close();

    interrupt_probe_s probe;
    interrupt_probe_init(&probe);
    interrupt_probe_register(&probe);
    DEFER(interrupt_probe_unregister(&probe));
    DEFER(cat_interrupt_source_clear());

    /* Closing the watcher is not an interrupt: no source produced one */
    ASSERT_EQ(probe.wake_count, 0);
}

/* The walk must survive a callback that removes another waiter whose owner then
 * frees it: a wake callback resumes a coroutine, and that coroutine can do
 * anything, including a cancel that frees the other waiter */
TEST(cat_interrupt, a_wake_can_remove_another_waiter)
{
    struct row_s {
        cat_interrupt_waiter_t waiter;
        int wake_count;
        row_s *remove;
    };

    interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));

    row_s *first = new row_s();
    row_s *second = new row_s();
    DEFER(delete first);
    first->wake_count = 0;
    second->wake_count = 0;
    first->remove = second;
    first->waiter.wake = [](cat_interrupt_waiter_t *waiter) {
        row_s *row = cat_container_of(waiter, row_s, waiter);
        row->wake_count++;
        if (row->remove != nullptr) {
            cat_interrupt_waiter_unregister(&row->remove->waiter);
        }
    };
    second->waiter.wake = first->waiter.wake;

    cat_interrupt_waiter_register(&first->waiter);
    cat_interrupt_waiter_register(&second->waiter);
    ASSERT_TRUE(pipe.write_byte());
    ASSERT_EQ(cat_time_delay(10), CAT_RET_OK);

    /* the removed waiter is gone, so the walk stopped before it */
    ASSERT_EQ(first->wake_count, 1);
    ASSERT_EQ(second->wake_count, 0);
    delete second;
    cat_interrupt_source_clear();
}

/* A wake callback that installs a fresh source is the natural reaction after the
 * writer closed. The callback that retires the old source must not then stop a
 * handle that the re-arm has already closed */
TEST(cat_interrupt, a_wake_can_set_a_new_source)
{
    struct row_s {
        cat_interrupt_waiter_t waiter;
        cat_os_socket_t new_fd;
        cat_bool_t rearms;
        int wake_count;
    };

    interrupt_pipe_s closed_source;
    ASSERT_TRUE(closed_source.open());
    ASSERT_TRUE(cat_interrupt_source_set(closed_source.fds[0]));
    interrupt_pipe_s fresh;
    ASSERT_TRUE(fresh.open());

    row_s *row = new row_s();
    DEFER(delete row);
    row->new_fd = fresh.fds[0];
    row->rearms = cat_true;
    row->wake_count = 0;
    row->waiter.wake = [](cat_interrupt_waiter_t *waiter) {
        row_s *self = cat_container_of(waiter, row_s, waiter);
        self->wake_count++;
        if (self->rearms) {
            self->rearms = cat_false;
            ASSERT_TRUE(cat_interrupt_source_set(self->new_fd));
        }
    };
    cat_interrupt_waiter_register(&row->waiter);

    /* closing the writer makes the read end report end of file */
    ASSERT_TRUE(closed_source.close_writer());
    ASSERT_EQ(cat_time_delay(10), CAT_RET_OK);
    ASSERT_EQ(row->wake_count, 1);

    /* the new source works; the dispatch removed the waiter, so register again
     * for the next wait */
    cat_interrupt_waiter_register(&row->waiter);
    ASSERT_TRUE(fresh.write_byte());
    ASSERT_EQ(cat_time_delay(10), CAT_RET_OK);
    ASSERT_EQ(row->wake_count, 2);
    cat_interrupt_waiter_unregister(&row->waiter);
    cat_interrupt_source_clear();
}

/* A replacement that cannot start leaves the working source in place */
TEST(cat_interrupt, a_refused_replacement_keeps_the_working_source)
{
    struct row_s {
        cat_interrupt_waiter_t waiter;
        int wake_count;
    };

    interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));

    row_s *row = new row_s();
    DEFER(delete row);
    row->wake_count = 0;
    row->waiter.wake = [](cat_interrupt_waiter_t *waiter) {
        row_s *self = cat_container_of(waiter, row_s, waiter);
        self->wake_count++;
    };
    cat_interrupt_waiter_register(&row->waiter);

    ASSERT_FALSE(cat_interrupt_source_set(0x7fff));
    ASSERT_TRUE(pipe.write_byte());
    ASSERT_EQ(cat_time_delay(10), CAT_RET_OK);
    ASSERT_EQ(row->wake_count, 1);
    cat_interrupt_waiter_unregister(&row->waiter);
    cat_interrupt_source_clear();
}

#ifndef CAT_OS_WIN
namespace {
struct reused_watch_s {
    uv_poll_t watcher;
    int fd;
    int hits;
};
static int hits_of(const reused_watch_s *watch)
{
    return watch->hits;
}
void reused_watch_cb(uv_poll_t *handle, int status, int events)
{
    reused_watch_s *watch = cat_container_of(handle, reused_watch_s, watcher);

    if (status == 0 && (events & UV_READABLE) != 0) {
        char byte;
        (void) read(watch->fd, &byte, 1);
        watch->hits++;
    }
}
}

/* The retired handle keeps the descriptor number it was initialised with, and
 * the close then asks the kernel to forget that number. This test asks whether
 * that close can disturb a handle the embedder made on the same number */
TEST(cat_interrupt, a_retired_source_does_not_disturb_a_reused_descriptor)
{
    interrupt_pipe_s first;
    ASSERT_TRUE(first.open());
    int reused_fd = first.fds[0];
    ASSERT_TRUE(cat_interrupt_source_set(reused_fd));

    reused_watch_s *watch = new reused_watch_s();
    watch->fd = -1;
    watch->hits = 0;

    /* retire the source, then hand the number to a fresh pipe */
    cat_interrupt_source_clear();
    ASSERT_EQ(close(first.fds[0]), 0);
    first.fds[0] = -1;
    interrupt_pipe_s second;
    ASSERT_TRUE(second.open());
    ASSERT_EQ(second.fds[0], reused_fd);

    /* the embedder watches the reused number before the retired handle closes */
    watch->fd = second.fds[0];
    ASSERT_EQ(uv_poll_init_socket(&CAT_EVENT_G(loop), &watch->watcher, second.fds[0]), 0);
    ASSERT_EQ(uv_poll_start(&watch->watcher, UV_READABLE, reused_watch_cb), 0);
    DEFER(uv_close((uv_handle_t *) &watch->watcher, [](uv_handle_t *handle) {
        delete cat_container_of(handle, reused_watch_s, watcher);
    }));

    /* let the new watcher reach the kernel first, so the retired close then has
     * something to remove */
    ASSERT_EQ(cat_time_delay(20), CAT_RET_OK);

    /* a new source closes the retired handle, whose number is now in use */
    interrupt_pipe_s third;
    ASSERT_TRUE(third.open());
    ASSERT_TRUE(cat_interrupt_source_set(third.fds[0]));
    DEFER(cat_interrupt_source_clear());
    ASSERT_EQ(cat_time_delay(20), CAT_RET_OK);

    ASSERT_TRUE(second.write_byte());
    ASSERT_EQ(cat_time_delay(50), CAT_RET_OK);
    ASSERT_EQ(hits_of(watch), 1);
}
#endif

/* A wait that owns no handle would let the loop return before the source fires.
 * The watcher keeps the loop alive while a waiter depends on it */
TEST(cat_interrupt, a_waiter_without_its_own_handle_keeps_the_loop_alive)
{
    struct row_s {
        cat_interrupt_waiter_t waiter;
        int wake_count;
    };

    interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));

    row_s *row = new row_s();
    DEFER(delete row);
    row->wake_count = 0;
    row->waiter.wake = [](cat_interrupt_waiter_t *waiter) {
        row_s *self = cat_container_of(waiter, row_s, waiter);
        self->wake_count++;
    };

    /* the waiter is the only work left, and it owns no timer or poll handle */
    cat_interrupt_waiter_register(&row->waiter);
    ASSERT_TRUE(pipe.write_byte());
    ASSERT_EQ(cat_time_delay(20), CAT_RET_OK);
    ASSERT_EQ(row->wake_count, 1);

    cat_interrupt_source_clear();
}

/* A byte that arrived before the wait began belongs to a handler that already
 * ran. It must not end the next wait, which would report an interrupt for a
 * signal that has nothing left to interrupt */
TEST(cat_interrupt, a_byte_from_an_idle_round_does_not_end_the_next_wait)
{
    struct row_s {
        cat_interrupt_waiter_t waiter;
        int wake_count;
    };

    interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));

    row_s *row = new row_s();
    DEFER(delete row);
    DEFER(cat_interrupt_source_clear());
    row->wake_count = 0;
    row->waiter.wake = [](cat_interrupt_waiter_t *waiter) {
        row_s *self = cat_container_of(waiter, row_s, waiter);
        self->wake_count++;
    };

    /* the byte arrives while no waiter is registered, and the loop does not run
     * between the write and the registration */
    ASSERT_TRUE(pipe.write_byte());

    cat_interrupt_waiter_register(&row->waiter);
    ASSERT_EQ(cat_time_delay(50), CAT_RET_OK);

    /* the wait ran to its end instead of returning at once */
    ASSERT_EQ(row->wake_count, 0);

    /* the watcher stays armed for a byte that arrives after registration */
    ASSERT_TRUE(pipe.write_byte());
    ASSERT_EQ(cat_time_delay(20), CAT_RET_OK);
    ASSERT_EQ(row->wake_count, 1);
    cat_interrupt_waiter_unregister(&row->waiter);
}

/* A byte that arrives while a waiter is registered belongs to that waiter.
 * Registering another waiter must not consume it, or the first waiter loses the
 * signal it was waiting for and sleeps until its timeout */
TEST(cat_interrupt, a_new_waiter_keeps_the_byte_of_a_registered_one)
{
    struct row_s {
        cat_interrupt_waiter_t waiter;
        int wake_count;
    };

    interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));

    row_s *first = new row_s();
    DEFER(delete first);
    row_s *second = new row_s();
    DEFER(delete second);
    /* the clear runs before the deletes, so a failed assertion never leaves a
     * registered waiter behind */
    DEFER(cat_interrupt_source_clear());
    first->wake_count = 0;
    second->wake_count = 0;
    first->waiter.wake = [](cat_interrupt_waiter_t *waiter) {
        row_s *self = cat_container_of(waiter, row_s, waiter);
        self->wake_count++;
    };
    second->waiter.wake = first->waiter.wake;

    /* the first waiter is registered before the byte arrives */
    cat_interrupt_waiter_register(&first->waiter);
    ASSERT_TRUE(pipe.write_byte());

    /* a second waiter registers before the loop reaches the poll phase */
    cat_interrupt_waiter_register(&second->waiter);
    cat_interrupt_waiter_unregister(&second->waiter);

    ASSERT_EQ(cat_time_delay(50), CAT_RET_OK);

    /* the byte belonged to the first waiter */
    ASSERT_EQ(first->wake_count, 1);
    cat_interrupt_waiter_unregister(&first->waiter);
}

TEST(cat_interrupt, a_source_wakes_a_registered_waiter)
{
    interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));
    /* The clear has to run before the pipe is closed, because the watcher still
     * names the descriptor */

    interrupt_probe_s probe;
    interrupt_probe_init(&probe);
    interrupt_probe_register(&probe);
    DEFER(interrupt_probe_unregister(&probe));
    DEFER(cat_interrupt_source_clear());

    ASSERT_TRUE(pipe.write_byte());
    /* The loop polls the descriptor during this wait */
    ASSERT_EQ(cat_time_delay(10), CAT_RET_OK);

    ASSERT_EQ(probe.wake_count, 1);
    ASSERT_TRUE(cat_interrupt_waiter_is_interrupted(&probe.waiter));
}

TEST(cat_interrupt, a_source_wakes_every_registered_waiter)
{
    interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));
    DEFER(cat_interrupt_source_clear());

    interrupt_probe_s probes[3];
    for (int n = 0; n < 3; n++) {
        /* The first waiter leaves the queue from its own wake callback */
        interrupt_probe_init(&probes[n], n == 0 ? cat_true : cat_false);
        interrupt_probe_register(&probes[n]);
    }
    DEFER({
        for (auto &probe : probes) {
            interrupt_probe_unregister(&probe);
        }
    });

    ASSERT_TRUE(pipe.write_byte());
    ASSERT_EQ(cat_time_delay(10), CAT_RET_OK);

    for (auto &probe : probes) {
        ASSERT_EQ(probe.wake_count, 1);
        ASSERT_TRUE(cat_interrupt_waiter_is_interrupted(&probe.waiter));
    }
    ASSERT_FALSE(probes[0].registered);
}

TEST(cat_interrupt, an_unregistered_waiter_is_not_woken)
{
    interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));

    interrupt_probe_s probe;
    interrupt_probe_init(&probe);
    interrupt_probe_register(&probe);
    DEFER(interrupt_probe_unregister(&probe));
    DEFER(cat_interrupt_source_clear());
    interrupt_probe_unregister(&probe);

    ASSERT_TRUE(pipe.write_byte());
    ASSERT_EQ(cat_time_delay(10), CAT_RET_OK);

    ASSERT_EQ(probe.wake_count, 0);
    ASSERT_FALSE(cat_interrupt_waiter_is_interrupted(&probe.waiter));
}

TEST(cat_interrupt, a_waiter_without_a_source_is_not_woken)
{
    /* Nothing is watching, so the registration is accepted and never
     * interrupted */
    cat_interrupt_source_clear();

    interrupt_probe_s probe;
    interrupt_probe_init(&probe);
    interrupt_probe_register(&probe);
    DEFER(interrupt_probe_unregister(&probe));
    DEFER(cat_interrupt_source_clear());

    ASSERT_EQ(cat_time_delay(10), CAT_RET_OK);

    ASSERT_EQ(probe.wake_count, 0);
    ASSERT_FALSE(cat_interrupt_waiter_is_interrupted(&probe.waiter));
}

TEST(cat_interrupt, clearing_the_source_wakes_registered_waiters)
{
    interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));

    interrupt_probe_s probe;
    interrupt_probe_init(&probe);
    interrupt_probe_register(&probe);
    DEFER(interrupt_probe_unregister(&probe));
    DEFER(cat_interrupt_source_clear());

    cat_interrupt_source_clear();

    /* The clear wakes the waiter itself, without waiting for the loop */
    ASSERT_EQ(probe.wake_count, 1);
    ASSERT_TRUE(cat_interrupt_waiter_is_interrupted(&probe.waiter));

    /* The stopped source does not wake it again */
    ASSERT_EQ(cat_time_delay(10), CAT_RET_OK);
    ASSERT_EQ(probe.wake_count, 1);
}

TEST(cat_interrupt, closing_the_watcher_allows_a_new_source)
{
    interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));

    interrupt_probe_s probe;
    interrupt_probe_init(&probe);
    interrupt_probe_register(&probe);
    DEFER(interrupt_probe_unregister(&probe));
    DEFER(cat_interrupt_source_clear());

    /* The runtime shutdown closes the watcher the same way. Closing does not
     * interrupt: the waiter belongs to a runtime that is going away */
    cat_interrupt_poll_close();
    ASSERT_EQ(cat_time_delay(1), CAT_RET_OK);
    ASSERT_EQ(probe.wake_count, 0);
    ASSERT_FALSE(cat_interrupt_waiter_is_interrupted(&probe.waiter));

    /* A closed watcher can be replaced by a new source */
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));
    DEFER(cat_interrupt_source_clear());
    ASSERT_TRUE(pipe.write_byte());
    ASSERT_EQ(cat_time_delay(10), CAT_RET_OK);

    ASSERT_EQ(probe.wake_count, 1);
    ASSERT_TRUE(cat_interrupt_waiter_is_interrupted(&probe.waiter));
}

#ifdef CAT_THREAD_SAFE
/* A runtime of its own, so the shutdown runs with a source set and a waiter
 * still registered. The watcher is allocated, so ASAN reports a leak if the
 * close callback misses it, and a watcher that keeps the loop referenced makes
 * the shutdown hang. */
TEST(cat_interrupt, a_runtime_with_a_source_shuts_down)
{
    struct runtime_worker_s {
        uv_sem_t done;
        cat_bool_t runtime_ok;
        cat_bool_t run_ok;
        cat_bool_t source_ok;
        cat_bool_t waiter_ok;
        cat_bool_t stop_ok;
        cat_bool_t shutdown_ok;
        cat_bool_t close_ok;
    } worker = {};

    ASSERT_EQ(uv_sem_init(&worker.done, 0), 0);
    DEFER(uv_sem_destroy(&worker.done));

    uv_thread_t tid;
    ASSERT_EQ(uv_thread_create(&tid, [](void *data) {
        struct runtime_worker_s *self = (struct runtime_worker_s *) data;
        interrupt_probe_s probe;
        interrupt_pipe_s pipe;

        interrupt_probe_init(&probe);

        self->runtime_ok = cat_runtime_init_all();

        if (self->runtime_ok) {
            self->run_ok = cat_run(CAT_RUN_EASY);
        }

        if (self->run_ok && pipe.open()) {
            self->source_ok = cat_interrupt_source_set(pipe.fds[0]);
            if (self->source_ok) {
                interrupt_probe_register(&probe);
                (void) pipe.write_byte();
                (void) cat_time_delay(10);
                self->waiter_ok = probe.wake_count == 1 &&
                    cat_interrupt_waiter_is_interrupted(&probe.waiter);
                /* The waiter stays registered and the source stays set, so the
                 * shutdown below sees both */
            }
        }

        self->stop_ok = cat_stop();
        self->shutdown_ok = cat_runtime_shutdown_all();
        self->close_ok = cat_runtime_close_all();

        uv_sem_post(&self->done);
    }, &worker), 0);

    uv_sem_wait(&worker.done);
    ASSERT_EQ(uv_thread_join(&tid), 0);

    ASSERT_TRUE(worker.runtime_ok);
    ASSERT_TRUE(worker.run_ok);
    ASSERT_TRUE(worker.source_ok);
    ASSERT_TRUE(worker.waiter_ok);
    ASSERT_TRUE(worker.stop_ok);
    ASSERT_TRUE(worker.shutdown_ok);
    ASSERT_TRUE(worker.close_ok);
}
#endif /* CAT_THREAD_SAFE */


/* A waiter that leaves must not drop the reference that another waiter still
 * depends on, or the loop reports a deadlock while it still waits. */
#if defined(CAT_THREAD_SAFE)
TEST(cat_interrupt, a_leaving_waiter_keeps_the_poll_for_the_others)
{
    interrupt_pipe_s pipe;
    ASSERT_TRUE(pipe.open());
    ASSERT_TRUE(cat_interrupt_source_set(pipe.fds[0]));
    DEFER(cat_interrupt_source_clear());

    cat_bool_t long_woke = cat_true;
    cat_coroutine_run(nullptr, [](cat_data_t *data) -> cat_data_t * {
        cat_bool_t *woke = static_cast<cat_bool_t *>(data);
        /* an interrupted wait reports false */
        *woke = cat_time_wait_ex(CAT_TIMEOUT_FOREVER, CAT_TIME_FLAG_INTERRUPTIBLE);
        return nullptr;
    }, &long_woke);

    cat_bool_t short_woke = cat_true;
    cat_coroutine_run(nullptr, [](cat_data_t *data) -> cat_data_t * {
        cat_bool_t *woke = static_cast<cat_bool_t *>(data);
        /* it times out and unregisters while the other waiter stays */
        *woke = cat_time_wait_ex(5, CAT_TIME_FLAG_INTERRUPTIBLE);
        return nullptr;
    }, &short_woke);

    /* an outside writer, so the loop has nothing of its own to stay alive for */
    cat_thread_t writer = {};
    ASSERT_TRUE(cat_thread_create(&writer, [](cat_data_t *data) {
        cat_sys_usleep(100 * 1000);
        (void) static_cast<interrupt_pipe_s *>(data)->write_byte();
    }, &pipe));
    DEFER(cat_thread_join(&writer, TEST_IO_TIMEOUT));

    ASSERT_TRUE(cat_coroutine_wait_all_ex(TEST_IO_TIMEOUT));
    ASSERT_FALSE(long_woke) << "the remaining waiter never woke on the source";
    ASSERT_FALSE(short_woke) << "the short waiter should have timed out";
}
#endif /* CAT_THREAD_SAFE */


/* A source that is replaced while a waiter depends on it must keep the loop
 * alive, or the waiter never sees the new source. */
#if defined(CAT_THREAD_SAFE)
TEST(cat_interrupt, replacing_the_source_keeps_the_poll_referenced)
{
    interrupt_pipe_s first;
    interrupt_pipe_s second;
    ASSERT_TRUE(first.open());
    ASSERT_TRUE(second.open());
    ASSERT_TRUE(cat_interrupt_source_set(first.fds[0]));
    DEFER(cat_interrupt_source_clear());

    cat_bool_t woke = cat_true;
    cat_coroutine_run(nullptr, [](cat_data_t *data) -> cat_data_t * {
        cat_bool_t *p = static_cast<cat_bool_t *>(data);
        *p = cat_time_wait_ex(CAT_TIMEOUT_FOREVER, CAT_TIME_FLAG_INTERRUPTIBLE);
        return nullptr;
    }, &woke);

    /* replace the watched source while the waiter is parked */
    ASSERT_TRUE(cat_interrupt_source_set(second.fds[0]));

    /* an outside writer, so the loop has no handle of its own to stay alive for */
    cat_thread_t writer = {};
    ASSERT_TRUE(cat_thread_create(&writer, [](void *data) {
        cat_sys_usleep(100 * 1000);
        (void) static_cast<interrupt_pipe_s *>(data)->write_byte();
    }, &second));
    DEFER(cat_thread_join(&writer, TEST_IO_TIMEOUT));

    ASSERT_TRUE(cat_coroutine_wait_all_ex(TEST_IO_TIMEOUT));
    ASSERT_FALSE(woke) << "the waiter never woke on the new source";
}
#endif
