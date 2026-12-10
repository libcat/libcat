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
 */

#include "test.h"
#include <atomic>

TEST(cat_socket, close_cancels_localhost_lookup)
{
    enum class action { bind, connect, write };
    cat_socket_t receiver;
    ASSERT_EQ(cat_socket_create(&receiver, CAT_SOCKET_TYPE_UDP4), &receiver);
    DEFER(cat_socket_close(&receiver));
    ASSERT_TRUE(cat_socket_bind_to(&receiver, CAT_STRL(TEST_LISTEN_IPV4), 0));
    int port = cat_socket_get_sock_port(&receiver);
    ASSERT_GT(port, 0);
    for (action operation : {action::bind, action::connect, action::write}) {
        SCOPED_TRACE(static_cast<int>(operation));
        cat_socket_t socket;
        cat_socket_type_t type = operation == action::connect ? CAT_SOCKET_TYPE_TCP4 : CAT_SOCKET_TYPE_UDP4;
        ASSERT_EQ(cat_socket_create(&socket, type), &socket);
        DEFER(if (cat_socket_is_available(&socket)) { cat_socket_close(&socket); });
        wait_group wg;
        bool completed = false;
        cat_bool_t result = cat_true;
        cat_errno_t error = 0;
        co([&] {
            wg++;
            DEFER(wg--);
            switch (operation) {
                case action::bind:
                    result = cat_socket_bind_to(&socket, CAT_STRL("localhost"), 0);
                    break;
                case action::connect:
                    result = cat_socket_connect_to(&socket, CAT_STRL("localhost"), port);
                    break;
                case action::write:
                    result = cat_socket_send_to(&socket, CAT_STRL("data"), CAT_STRL("localhost"), port);
                    break;
            }
            error = cat_get_last_error_code();
            completed = true;
        });
        DEFER(if (cat_socket_is_available(&socket)) { cat_socket_close(&socket); } wg(TEST_IO_TIMEOUT));
        ASSERT_FALSE(completed);
        ASSERT_EQ(cat_socket_get_io_state(&socket), operation == action::bind ? CAT_SOCKET_IO_FLAG_BIND :
            operation == action::connect ? CAT_SOCKET_IO_FLAG_CONNECT : CAT_SOCKET_IO_FLAG_WRITE);
        ASSERT_TRUE(cat_socket_close(&socket));
        ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
        ASSERT_TRUE(completed);
        ASSERT_FALSE(result);
        ASSERT_EQ(error, CAT_ECANCELED);
        ASSERT_FALSE(cat_socket_is_available(&socket));
        ASSERT_TRUE(cat_coroutine_wait_all());
    }
}

TEST(cat_socket, pending_reader_rejects_another_reader)
{
    cat_socket_t server, sender, receiver;
    ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
    DEFER(cat_socket_close(&server));
    ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
    ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));
    ASSERT_EQ(cat_socket_create(&sender, CAT_SOCKET_TYPE_TCP4), &sender);
    DEFER(cat_socket_close(&sender));
    ASSERT_TRUE(cat_socket_connect_to(&sender, CAT_STRL(TEST_LISTEN_IPV4), cat_socket_get_sock_port(&server)));
    ASSERT_EQ(cat_socket_create(&receiver, CAT_SOCKET_TYPE_TCP), &receiver);
    DEFER(if (cat_socket_is_available(&receiver)) { cat_socket_close(&receiver); });
    ASSERT_TRUE(cat_socket_accept(&server, &receiver));
    wait_group wg;
    char received = '\0';
    ssize_t result = -1;
    bool completed = false;
    DEFER(if (cat_socket_is_available(&receiver)) { cat_socket_close(&receiver); } wg(TEST_IO_TIMEOUT));
    co([&] {
        wg++;
        DEFER(wg--);
        result = cat_socket_recv(&receiver, &received, 1);
        completed = true;
    });
    ASSERT_FALSE(completed);
    ASSERT_EQ(cat_socket_get_io_state(&receiver), CAT_SOCKET_IO_FLAG_READ);
    char other = '\0';
    ASSERT_EQ(cat_socket_recv(&receiver, &other, 1), -1);
    ASSERT_EQ(cat_get_last_error_code(), CAT_ELOCKED);
    ASSERT_FALSE(completed);
    ASSERT_EQ(cat_socket_get_io_state(&receiver), CAT_SOCKET_IO_FLAG_READ);
    ASSERT_TRUE(cat_socket_send(&sender, "x", 1));
    ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
    ASSERT_TRUE(completed);
    ASSERT_EQ(result, 1);
    ASSERT_EQ(received, 'x');
    ASSERT_TRUE(cat_socket_send(&sender, "y", 1));
    ASSERT_EQ(cat_socket_recv(&receiver, &received, 1), 1);
    ASSERT_EQ(received, 'y');
}

TEST(cat_socket, partial_stream_read_preserves_received_bytes)
{
    for (bool start_read_first : {false, true}) {
        SCOPED_TRACE(start_read_first);
        cat_socket_t server, sender, receiver;
        ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
        DEFER(cat_socket_close(&server));
        ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
        ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));
        ASSERT_EQ(cat_socket_create(&sender, CAT_SOCKET_TYPE_TCP4), &sender);
        DEFER(if (cat_socket_is_available(&sender)) { cat_socket_close(&sender); });
        ASSERT_TRUE(cat_socket_connect_to(&sender, CAT_STRL(TEST_LISTEN_IPV4), cat_socket_get_sock_port(&server)));
        ASSERT_EQ(cat_socket_create(&receiver, CAT_SOCKET_TYPE_TCP), &receiver);
        DEFER(cat_socket_close(&receiver));
        ASSERT_TRUE(cat_socket_accept(&server, &receiver));
        char buffer[8] = {};
        ASSERT_EQ(cat_socket_recv(&receiver, buffer, 0), -1);
        ASSERT_EQ(cat_get_last_error_code(), CAT_ENOBUFS);
        ASSERT_TRUE(cat_socket_is_established(&receiver));
        wait_group wg;
        ssize_t received = -1;
        cat_errno_t error = 0;
        auto read = [&] {
            received = cat_socket_read(&receiver, buffer, sizeof(buffer));
            error = cat_get_last_error_code();
        };
        DEFER(if (cat_socket_is_available(&sender)) { cat_socket_close(&sender); } wg(TEST_IO_TIMEOUT));
        if (start_read_first) {
            co([&] { wg++; DEFER(wg--); read(); });
            ASSERT_EQ(cat_socket_get_io_state(&receiver), CAT_SOCKET_IO_FLAG_READ);
        }
        ASSERT_TRUE(cat_socket_send(&sender, CAT_STRL("abc")));
        ASSERT_TRUE(cat_socket_close(&sender));
        if (!start_read_first) {
            ASSERT_EQ(cat_poll_one(cat_socket_get_fd(&receiver), POLLIN, nullptr, TEST_IO_TIMEOUT), CAT_RET_OK);
            cat_sockaddr_info_t source = {};
            source.length = sizeof(source.address);
            ASSERT_EQ(cat_socket_peekfrom(&receiver, buffer, sizeof(buffer), &source.address.common, &source.length), 3);
            ASSERT_EQ(std::string(buffer, 3), "abc");
            ASSERT_EQ(source.length, 0);
            read();
        }
        ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
        // A failed eight-byte read still returns its three bytes, with the reset recorded separately.
        ASSERT_EQ(received, 3);
        ASSERT_EQ(std::string(buffer, received), "abc");
        ASSERT_EQ(error, CAT_ECONNRESET);
        cat_sockaddr_info_t source = {};
        source.length = sizeof(source.address);
        ASSERT_EQ(cat_socket_recvfrom(&receiver, buffer, sizeof(buffer), &source.address.common, &source.length), 0);
        ASSERT_EQ(source.length, 0);
    }
}

TEST(cat_socket, close_cancels_pending_accept)
{
    cat_socket_t server, connection;
    ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
    DEFER(if (cat_socket_is_available(&server)) { cat_socket_close(&server); });
    ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
    ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));
    ASSERT_EQ(cat_socket_create(&connection, CAT_SOCKET_TYPE_TCP), &connection);
    DEFER(cat_socket_close(&connection));
    wait_group wg;
    bool accepted = true;
    cat_errno_t error = 0;
    co([&] {
        wg++;
        DEFER(wg--);
        accepted = cat_socket_accept(&server, &connection);
        error = cat_get_last_error_code();
    });
    DEFER(if (cat_socket_is_available(&server)) { cat_socket_close(&server); } wg(TEST_IO_TIMEOUT));
    ASSERT_EQ(cat_socket_get_io_state(&server), CAT_SOCKET_IO_FLAG_ACCEPT);
    ASSERT_TRUE(cat_socket_close(&server));
    ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
    ASSERT_FALSE(accepted);
    ASSERT_EQ(error, CAT_ECANCELED);
    ASSERT_FALSE(cat_socket_is_available(&server));
    ASSERT_TRUE(cat_socket_is_available(&connection));
    ASSERT_FALSE(cat_socket_is_established(&connection));
}

TEST(cat_socket, closing_accept_destination_cancels_wait)
{
    cat_socket_t server, connection;
    ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
    DEFER(if (cat_socket_is_available(&server)) { cat_socket_close(&server); });
    ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
    ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));
    ASSERT_EQ(cat_socket_create(&connection, CAT_SOCKET_TYPE_TCP), &connection);
    DEFER(if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); });
    wait_group wg;
    bool completed = false;
    cat_bool_t accepted = cat_true;
    cat_errno_t error = 0;
    co([&] {
        wg++;
        DEFER(wg--);
        accepted = cat_socket_accept(&server, &connection);
        error = cat_get_last_error_code();
        completed = true;
    });
    DEFER(if (cat_socket_is_available(&server)) { cat_socket_close(&server); } wg(TEST_IO_TIMEOUT));
    ASSERT_FALSE(completed);
    ASSERT_EQ(cat_socket_get_io_state(&server), CAT_SOCKET_IO_FLAG_ACCEPT);
    ASSERT_EQ(cat_socket_get_io_state(&connection), CAT_SOCKET_IO_FLAG_ACCEPT);
    cat_socket_t other_server;
    ASSERT_EQ(cat_socket_create(&other_server, CAT_SOCKET_TYPE_TCP4), &other_server);
    DEFER(cat_socket_close(&other_server));
    ASSERT_TRUE(cat_socket_bind_to(&other_server, CAT_STRL(TEST_LISTEN_IPV4), 0));
    ASSERT_TRUE(cat_socket_listen(&other_server, TEST_SERVER_BACKLOG));
    ASSERT_FALSE(cat_socket_accept_ex(&other_server, &connection, 0));
    ASSERT_EQ(cat_get_last_error_code(), CAT_ELOCKED);
    ASSERT_TRUE(cat_socket_close(&connection));
    ASSERT_TRUE(completed);
    ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
    ASSERT_FALSE(accepted);
    ASSERT_EQ(error, CAT_ECANCELED);
    ASSERT_TRUE(cat_socket_is_available(&server));
    ASSERT_EQ(cat_socket_get_io_state(&server), CAT_SOCKET_IO_FLAG_NONE);
    ASSERT_EQ(cat_socket_create(&connection, CAT_SOCKET_TYPE_TCP), &connection);
    cat_socket_t client;
    ASSERT_EQ(cat_socket_create(&client, CAT_SOCKET_TYPE_TCP4), &client);
    DEFER(cat_socket_close(&client));
    ASSERT_TRUE(cat_socket_connect_to(&client, CAT_STRL(TEST_LISTEN_IPV4), cat_socket_get_sock_port(&server)));
    ASSERT_TRUE(cat_socket_accept(&server, &connection));
    ASSERT_TRUE(cat_socket_is_established(&connection));
}

TEST(cat_socket, failed_second_listener_can_recreate)
{
    cat_socket_t first, second;
    ASSERT_EQ(cat_socket_create(&first, CAT_SOCKET_TYPE_TCP4), &first);
    DEFER(if (cat_socket_is_available(&first)) { cat_socket_close(&first); });
    const cat_sockaddr_info_t *unbound = cat_socket_getsockname_fast(&first);
#ifdef CAT_OS_WIN
    ASSERT_EQ(unbound, nullptr);
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);
#else
    ASSERT_NE(unbound, nullptr);
    ASSERT_EQ(cat_socket_get_sock_port(&first), 0);
#endif
    ASSERT_TRUE(cat_socket_bind_to(&first, CAT_STRL(TEST_LISTEN_IPV4), 0));
    int port = cat_socket_get_sock_port(&first);
    ASSERT_GT(port, 0);
    ASSERT_TRUE(cat_socket_listen(&first, TEST_SERVER_BACKLOG));
    ASSERT_EQ(cat_socket_create(&second, CAT_SOCKET_TYPE_TCP4), &second);
    DEFER(cat_socket_close(&second));
    ASSERT_TRUE(cat_socket_bind_to(&second, CAT_STRL(TEST_LISTEN_IPV4), port));
    ASSERT_FALSE(cat_socket_listen(&second, TEST_SERVER_BACKLOG));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EADDRINUSE);
    ASSERT_TRUE(cat_socket_is_available(&second));
    // libuv defers the bind error until listen; recreation discards that failed handle.
    ASSERT_EQ(cat_socket_get_sock_port(&second), -1);
    ASSERT_EQ(cat_get_last_error_code(), CAT_EADDRINUSE);
    ASSERT_TRUE(cat_socket_close(&first));
    ASSERT_EQ(cat_socket_recreate(&second, CAT_SOCKET_TYPE_TCP4), &second);
    ASSERT_TRUE(cat_coroutine_wait_all());
    ASSERT_TRUE(cat_socket_bind_to(&second, CAT_STRL(TEST_LISTEN_IPV4), port));
    ASSERT_TRUE(cat_socket_listen(&second, TEST_SERVER_BACKLOG));
}

#ifdef CAT_OS_UNIX_LIKE
TEST(cat_socket, close_during_sendfile_open_cancels_transfer)
{
    cat_socket_t server, sender, receiver;
    ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
    DEFER(cat_socket_close(&server));
    ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
    ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));
    ASSERT_EQ(cat_socket_create(&sender, CAT_SOCKET_TYPE_TCP4), &sender);
    DEFER(if (cat_socket_is_available(&sender)) { cat_socket_close(&sender); });
    ASSERT_TRUE(cat_socket_connect_to(&sender, CAT_STRL(TEST_LISTEN_IPV4), cat_socket_get_sock_port(&server)));
    ASSERT_EQ(cat_socket_create(&receiver, CAT_SOCKET_TYPE_TCP), &receiver);
    DEFER(cat_socket_close(&receiver));
    ASSERT_TRUE(cat_socket_accept(&server, &receiver));
    const std::string path = get_random_path();
    ASSERT_EQ(mkfifo(path.c_str(), S_IRUSR | S_IWUSR), 0);
    DEFER(unlink(path.c_str()));
    wait_group wg;
    ssize_t sent = 0;
    cat_errno_t error = 0;
    bool done = false;
    int peer = -1;
    DEFER(if (peer < 0) { peer = open(path.c_str(), O_RDWR | O_NONBLOCK); }
        wg(TEST_IO_TIMEOUT); cat_coroutine_wait_all(); if (peer >= 0) { close(peer); });
    co([&] {
        wg++;
        DEFER(wg--);
        sent = cat_socket_send_file_ex(&sender, path.c_str(), 0, 1, TEST_IO_TIMEOUT);
        error = cat_get_last_error_code();
        done = true;
    });
    ASSERT_FALSE(done);
    ASSERT_TRUE(cat_socket_close(&sender));
    // Let the previous round's close callbacks release the handle before the open completes.
    cat_event_round_t closed_at = cat_event_get_round();
    while (cat_event_get_round() <= closed_at + 1) {
        ASSERT_TRUE(cat_time_delay(0));
    }
    peer = open(path.c_str(), O_RDWR | O_NONBLOCK);
    ASSERT_GE(peer, 0);
    ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
    ASSERT_TRUE(done);
    ASSERT_EQ(sent, -1);
    ASSERT_EQ(error, CAT_ECANCELED);
    ASSERT_TRUE(cat_coroutine_wait_all());
}

TEST(cat_socket, blocked_stream_write_timeout_and_close)
{
    for (bool close_while_writing : {false, true}) {
        SCOPED_TRACE(close_while_writing);
        cat_socket_t server, sender, receiver;
        ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
        DEFER(cat_socket_close(&server));
        ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
        ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));
        ASSERT_EQ(cat_socket_create(&sender, CAT_SOCKET_TYPE_TCP4), &sender);
        DEFER(if (cat_socket_is_available(&sender)) { cat_socket_close(&sender); });
        ASSERT_TRUE(cat_socket_connect_to(&sender, CAT_STRL(TEST_LISTEN_IPV4), cat_socket_get_sock_port(&server)));
        ASSERT_EQ(cat_socket_create(&receiver, CAT_SOCKET_TYPE_TCP), &receiver);
        DEFER(cat_socket_close(&receiver));
        ASSERT_TRUE(cat_socket_accept(&server, &receiver));
        ASSERT_GT(cat_socket_set_send_buffer_size(&sender, 4096), 0);
        ASSERT_GT(cat_socket_set_recv_buffer_size(&receiver, 4096), 0);
        size_t capacity = static_cast<size_t>(cat_socket_get_send_buffer_size(&sender)) +
            static_cast<size_t>(cat_socket_get_recv_buffer_size(&receiver));
        const std::string data(capacity * 64, 'w');
        wait_group wg;
        bool sent = true;
        cat_errno_t error = 0;
        co([&] {
            wg++;
            DEFER(wg--);
            sent = cat_socket_send_ex(&sender, data.data(), data.size(), close_while_writing ? TEST_IO_TIMEOUT : 10);
            error = cat_get_last_error_code();
        });
        // Unblock and join before releasing the buffer captured by the writer.
        DEFER(if (cat_socket_is_available(&sender)) { cat_socket_close(&sender); } wg(TEST_IO_TIMEOUT));
        ASSERT_EQ(cat_socket_get_io_state(&sender), CAT_SOCKET_IO_FLAG_WRITE);
        if (close_while_writing) {
            ASSERT_TRUE(cat_socket_close(&sender));
        }
        ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
        ASSERT_FALSE(sent);
        ASSERT_EQ(error, close_while_writing ? CAT_ECANCELED : CAT_ETIMEDOUT);
        ASSERT_FALSE(cat_socket_is_available(&sender));
        std::string received;
        char buffer[4096];
        while (true) {
            ssize_t length = cat_socket_recv_ex(&receiver, buffer, sizeof(buffer), TEST_IO_TIMEOUT);
            ASSERT_GE(length, 0);
            if (length == 0) {
                break;
            }
            received.append(buffer, length);
        }
        ASSERT_FALSE(received.empty());
        ASSERT_LT(received.size(), data.size());
        ASSERT_EQ(received, data.substr(0, received.size()));
    }
}

TEST(cat_socket, close_during_sendfile_transfer_releases_allocated_socket)
{
    cat_socket_t server, receiver;
    ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
    DEFER(cat_socket_close(&server));
    ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
    ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));
    cat_socket_t *sender = cat_socket_create(nullptr, CAT_SOCKET_TYPE_TCP4);
    ASSERT_NE(sender, nullptr);
    bool available = true;
    DEFER(if (available) { cat_socket_close(sender); });
    ASSERT_TRUE(cat_socket_connect_to(sender, CAT_STRL(TEST_LISTEN_IPV4), cat_socket_get_sock_port(&server)));
    ASSERT_EQ(cat_socket_create(&receiver, CAT_SOCKET_TYPE_TCP), &receiver);
    DEFER(cat_socket_close(&receiver));
    ASSERT_TRUE(cat_socket_accept(&server, &receiver));
    ASSERT_GT(cat_socket_set_send_buffer_size(sender, 4096), 0);
    ASSERT_GT(cat_socket_set_recv_buffer_size(&receiver, 4096), 0);
    size_t capacity = static_cast<size_t>(cat_socket_get_send_buffer_size(sender)) +
        static_cast<size_t>(cat_socket_get_recv_buffer_size(&receiver));
    const std::string data(capacity * 64, 'f');
    const std::string path = get_random_path();
    ASSERT_EQ(cat_fs_put_contents(path.c_str(), data.data(), data.size()), static_cast<ssize_t>(data.size()));
    DEFER(cat_fs_unlink(path.c_str()));
    wait_group wg;
    bool done = false;
    ssize_t sent = 0;
    cat_errno_t error = 0;
    DEFER(if (available) { available = false; cat_socket_close(sender); } wg(TEST_IO_TIMEOUT));
    co([&] {
        wg++;
        DEFER(wg--);
        sent = cat_socket_send_file_ex(sender, path.c_str(), 0, data.size(), TEST_IO_TIMEOUT);
        error = cat_get_last_error_code();
        done = true;
    });
    char byte;
    // Real transfer progress distinguishes this close from cancellation while opening the file.
    ASSERT_EQ(cat_socket_peek_ex(&receiver, &byte, sizeof(byte), TEST_IO_TIMEOUT), sizeof(byte));
    ASSERT_EQ(byte, 'f');
    ASSERT_FALSE(done);
    ASSERT_EQ(cat_socket_get_io_state(sender), CAT_SOCKET_IO_FLAG_WRITE);
    available = false;
    ASSERT_TRUE(cat_socket_close(sender));
    ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
    ASSERT_TRUE(done);
    ASSERT_EQ(sent, -1);
    ASSERT_EQ(error, CAT_ECANCELED);
}
#endif

TEST(cat_socket, a_failed_submit_does_not_leak_its_write_request)
{
    cat_socket_t server, client, connection;
    ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
    DEFER(cat_socket_close(&server));
    ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
    ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));
    ASSERT_EQ(cat_socket_create(&client, CAT_SOCKET_TYPE_TCP4), &client);
    DEFER(cat_socket_close(&client));
    ASSERT_TRUE(cat_socket_connect_to(&client, CAT_STRL(TEST_LISTEN_IPV4),
        cat_socket_get_sock_port(&server)));
    ASSERT_EQ(cat_socket_create(&connection, CAT_SOCKET_TYPE_TCP), &connection);
    DEFER(cat_socket_close(&connection));
    ASSERT_TRUE(cat_socket_accept(&server, &connection));

    /* one write parks because the peer does not read */
    std::string big(8 << 20, 'x');
    cat_socket_write_vector_t parked = cat_socket_write_vector_init(big.data(), big.size());
    wait_group wg;
    co([&] {
        wg++;
        DEFER(wg--);
        (void) cat_socket_write_ex(&client, &parked, 1, 200);
    });
    ASSERT_EQ(cat_time_delay(20), CAT_RET_OK);

    /* libuv rejects an empty vector at once, so this reaches the failure path
     * while the first write still owns the flag */
    cat_socket_write_vector_t empty = cat_socket_write_vector_init("", 0);
    ASSERT_FALSE(cat_socket_write(&client, &empty, 0));

    wg();
}

/* A request that the submit handed to the stream belongs to it from then on.
 * The wait reports the failure of the write, and releasing the request here
 * would hand it to the callback a second time. */
TEST(cat_socket, a_failed_async_write_keeps_the_request_with_the_stream)
{
    cat_socket_t server, client, connection;
    ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
    DEFER(cat_socket_close(&server));
    ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
    ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));
    ASSERT_EQ(cat_socket_create(&client, CAT_SOCKET_TYPE_TCP4), &client);
    DEFER(if (cat_socket_is_available(&client)) { cat_socket_close(&client); });
    ASSERT_TRUE(cat_socket_connect_to(&client, CAT_STRL(TEST_LISTEN_IPV4),
        cat_socket_get_sock_port(&server)));
    ASSERT_EQ(cat_socket_create(&connection, CAT_SOCKET_TYPE_TCP), &connection);
    DEFER(if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); });
    ASSERT_TRUE(cat_socket_accept(&server, &connection));

    /* the second writer takes a request of its own, because the first one holds
     * the cached one */
    std::string big(8 << 20, 'A');
    cat_socket_write_vector_t vec = cat_socket_write_vector_init(big.data(), big.size());
    wait_group wg;
    co([&] {
        wg++;
        DEFER(wg--);
        (void) cat_socket_write_ex(&client, &vec, 1, 2000);
    });
    co([&] {
        wg++;
        DEFER(wg--);
        (void) cat_socket_write_ex(&client, &vec, 1, 2000);
    });
    ASSERT_EQ(cat_time_delay(20), CAT_RET_OK);

    /* closing both ends fails the writes that are still queued */
    ASSERT_TRUE(cat_socket_close(&connection));
    ASSERT_TRUE(cat_socket_close(&client));
    ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
}

TEST(cat_socket, continuous_inline_recv_does_not_starve_timers)
{
    cat_socket_t server, connection;
    ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
    DEFER(cat_socket_close(&server));
    ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
    ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));

    struct flood_writer_context {
        int port;
        std::atomic<bool> prefilled{false};
    } writer_ctx;
    writer_ctx.port = cat_socket_get_sock_port(&server);
    ASSERT_GT(writer_ctx.port, 0);

    uv_thread_cb writer_entry = [](void *arg) {
        flood_writer_context *ctx = static_cast<flood_writer_context *>(arg);
        cat_os_socket_t raw_fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (raw_fd == CAT_OS_INVALID_SOCKET) {
            ctx->prefilled.store(true, std::memory_order_release);
            return;
        }
        sockaddr_in addr = {};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(static_cast<uint16_t>(ctx->port));
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (connect(raw_fd, reinterpret_cast<const sockaddr *>(&addr), sizeof(addr)) != 0) {
#ifdef CAT_OS_WIN
            closesocket(raw_fd);
#else
            close(raw_fd);
#endif
            ctx->prefilled.store(true, std::memory_order_release);
            return;
        }
        char chunk[32768];
        memset(chunk, 'A', sizeof(chunk));
        int send_flags = 0;
#ifdef MSG_NOSIGNAL
        send_flags = MSG_NOSIGNAL;
#endif
        // Pre-fill two 32 KiB chunks before releasing the consumer.
        for (int i = 0; i < 2; i++) {
#ifdef CAT_OS_WIN
            (void) send(raw_fd, chunk, static_cast<int>(sizeof(chunk)), send_flags);
#else
            (void) send(raw_fd, chunk, sizeof(chunk), send_flags);
#endif
        }
        ctx->prefilled.store(true, std::memory_order_release);

        const uint64_t deadline_ns = uv_hrtime() + UINT64_C(220) * 1000 * 1000;
        while (uv_hrtime() < deadline_ns) {
#ifdef CAT_OS_WIN
            int n = send(raw_fd, chunk, static_cast<int>(sizeof(chunk)), send_flags);
#else
            ssize_t n = send(raw_fd, chunk, sizeof(chunk), send_flags);
#endif
            if (n <= 0) {
                break;
            }
        }
#ifdef CAT_OS_WIN
        closesocket(raw_fd);
#else
        close(raw_fd);
#endif
    };

    uv_thread_t writer_thread;
    ASSERT_EQ(uv_thread_create(&writer_thread, writer_entry, &writer_ctx), 0);
    bool thread_joined = false;
    DEFER(if (!thread_joined) { uv_thread_join(&writer_thread); });

    ASSERT_EQ(cat_socket_create(&connection, CAT_SOCKET_TYPE_TCP), &connection);
    DEFER(if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); });
    ASSERT_TRUE(cat_socket_accept_ex(&server, &connection, TEST_IO_TIMEOUT));

    while (!writer_ctx.prefilled.load(std::memory_order_acquire)) {
        cat_time_msleep(1);
    }
    ASSERT_EQ(cat_poll_one(cat_socket_get_fd(&connection), POLLIN, nullptr, TEST_IO_TIMEOUT), CAT_RET_OK);

    const uint64_t start_ns = uv_hrtime();
    uint64_t timer_elapsed_ms = UINT64_MAX;
    wait_group wg;
    co([&] {
        wg++;
        DEFER(wg--);
        cat_time_msleep(20);
        timer_elapsed_ms = (uv_hrtime() - start_ns) / (1000 * 1000);
    });

    char buffer[256];
    size_t total_read = 0;
    while (true) {
        ssize_t n = cat_socket_recv_ex(&connection, buffer, sizeof(buffer), TEST_IO_TIMEOUT);
        if (n <= 0) {
            ASSERT_EQ(n, 0);
            break;
        }
        total_read += static_cast<size_t>(n);
    }

    uv_thread_join(&writer_thread);
    thread_joined = true;
    ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
    ASSERT_GT(total_read, 65536U);
    ASSERT_LT(timer_elapsed_ms, 140U);
}
