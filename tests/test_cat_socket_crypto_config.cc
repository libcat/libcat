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

#ifdef CAT_SSL
/* A CA file that can not be loaded, with no load_ca callback to fall back on, is
 * a configuration error. The socket must report it before any TLS record, not
 * carry on with an empty trust store */
TEST(cat_socket, crypto_rejects_a_missing_ca_file_without_a_fallback)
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
    DEFER(cat_socket_close(&connection));
    ASSERT_TRUE(cat_socket_accept(&server, &connection));

    cat_socket_crypto_options_t options;
    cat_socket_crypto_options_init(&options, cat_true);
    options.verify_peer = cat_true;
    options.verify_peer_name = cat_false;
    options.ca_file = "/nonexistent/libcat_missing_ca.pem";

    ASSERT_FALSE(cat_socket_enable_crypto(&client, &options));

    /* the configuration failed, so the TCP stream is still plain */
    char buffer[CAT_STRLEN("plain")];
    ASSERT_TRUE(cat_socket_send(&client, CAT_STRL("plain")));
    ASSERT_EQ(cat_socket_read(&connection, buffer, sizeof(buffer)), (ssize_t) sizeof(buffer));
    ASSERT_EQ(std::string(buffer, sizeof(buffer)), "plain");
}

TEST(cat_socket, crypto_configuration_errors_preserve_tcp)
{
    enum class failure {
        certificate_callback,
        ca_callback,
        client_ca_list,
        certificate,
        private_key,
#ifdef CAT_SSL_HAVE_TLS_ALPN
        alpn,
#endif
    };
    const auto paths = publicCAPair->exportPEMs();
    for (failure error : {failure::certificate_callback, failure::ca_callback,
        failure::client_ca_list, failure::certificate, failure::private_key,
#ifdef CAT_SSL_HAVE_TLS_ALPN
        failure::alpn,
#endif
    }) {
        SCOPED_TRACE(static_cast<int>(error));
        cat_socket_t server, client, connection;
        ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
        DEFER(cat_socket_close(&server));
        ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
        ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));
        ASSERT_EQ(cat_socket_create(&client, CAT_SOCKET_TYPE_TCP4), &client);
        DEFER(if (cat_socket_is_available(&client)) { cat_socket_close(&client); });
        ASSERT_TRUE(cat_socket_connect_to(&client, CAT_STRL(TEST_LISTEN_IPV4), cat_socket_get_sock_port(&server)));
        ASSERT_EQ(cat_socket_create(&connection, CAT_SOCKET_TYPE_TCP), &connection);
        DEFER(cat_socket_close(&connection));
        ASSERT_TRUE(cat_socket_accept(&server, &connection));

        cat_socket_crypto_options_t options;
        cat_socket_crypto_options_init(&options, error != failure::client_ca_list);
        options.verify_peer = cat_false;
        options.verify_peer_name = cat_false;
        bool callback_called = false, handshake_started = false, handshake_finished = false;
        options.context = &callback_called;
        auto reject = [](cat_ssl_context_t *, cat_socket_crypto_options_t *options) -> cat_bool_t {
            *static_cast<bool *>(options->context) = true;
            cat_update_last_error(CAT_ECANCELED, "Certificate configuration rejected");
            return cat_false;
        };
        cat_errno_t expected_error = CAT_ESSL;
        std::string protocols(65535, 'a');
        switch (error) {
            case failure::certificate_callback:
                options.load_certificate = reject;
                expected_error = CAT_ECANCELED;
                break;
            case failure::ca_callback:
                options.verify_peer = cat_true;
                options.ca_file = paths.key;
                options.load_ca = reject;
                expected_error = CAT_ECANCELED;
                break;
            case failure::client_ca_list:
                options.verify_peer = cat_true;
                options.ca_file = paths.key;
                break;
            case failure::certificate:
                options.certificate = paths.key;
                break;
            case failure::private_key:
                options.certificate = paths.cert;
                options.certificate_key = paths.cert;
                break;
#ifdef CAT_SSL_HAVE_TLS_ALPN
            case failure::alpn:
                options.alpn_protocols = protocols.c_str();
                expected_error = CAT_EINVAL;
                break;
#endif
        }
        options.before_handshake_callback_data = &handshake_started;
        options.before_handshake_callback = [](cat_ssl_t *, void *data) -> cat_bool_t {
            *static_cast<bool *>(data) = true;
            return cat_true;
        };
        options.after_handshake_callback_data = &handshake_finished;
        options.after_handshake_callback = [](cat_ssl_t *, cat_bool_t, void *data) {
            *static_cast<bool *>(data) = true;
        };
        ASSERT_FALSE(cat_socket_enable_crypto(&client, &options));
        ASSERT_EQ(cat_get_last_error_code(), expected_error) << cat_get_last_error_message();
        ASSERT_EQ(callback_called, error == failure::certificate_callback || error == failure::ca_callback);
        ASSERT_FALSE(handshake_started);
        ASSERT_FALSE(handshake_finished);
        ASSERT_TRUE(cat_socket_is_established(&client));
        ASSERT_FALSE(cat_socket_is_encrypted(&client));
        // Configuration fails before sending TLS records; the original TCP stream remains usable.
        char buffer[CAT_STRLEN("plain-after-configuration-error")];
        ASSERT_EQ(cat_socket_try_recv(&connection, buffer, sizeof(buffer)), CAT_EAGAIN);
        ASSERT_TRUE(cat_socket_send(&client, CAT_STRL("plain-after-configuration-error")));
        ASSERT_EQ(cat_socket_read(&connection, buffer, sizeof(buffer)), sizeof(buffer));
        ASSERT_EQ(std::string(buffer, sizeof(buffer)), "plain-after-configuration-error");
    }
}

TEST(cat_socket, large_certificate_handshake_and_transfer)
{
    std::string names = "DNS:localhost";
    for (unsigned int index = 0; names.size() < CAT_SSL_BUFFER_SIZE * 2; index++) {
        names += ",DNS:name" + std::to_string(index) + ".example";
    }
    X509KeyCertPairConfig config = {
        {"keyType", "RSA2048"},
        {"CN", "localhost"},
        {"notBeforeOffsetSeconds", 0},
        {"notAfterOffsetSeconds", 365 * 86400},
        {"subjectAltName", names},
        {"basicConstraints", "CA:FALSE"},
    };
    auto certificate = X509KeyCertPair::create(config);
    ASSERT_NE(certificate, nullptr);
    const auto paths = certificate->exportPEMs();
    cat_socket_t server, client, connection;
    ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
    DEFER(cat_socket_close(&server));
    ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
    ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));
    ASSERT_EQ(cat_socket_create(&client, CAT_SOCKET_TYPE_TCP4), &client);
    DEFER(if (cat_socket_is_available(&client)) { cat_socket_close(&client); });
    ASSERT_TRUE(cat_socket_connect_to(&client, CAT_STRL(TEST_LISTEN_IPV4), cat_socket_get_sock_port(&server)));
    ASSERT_EQ(cat_socket_create(&connection, CAT_SOCKET_TYPE_TCP), &connection);
    DEFER(if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); });
    ASSERT_TRUE(cat_socket_accept(&server, &connection));
    cat_socket_crypto_options_t client_options, server_options;
    cat_socket_crypto_options_init(&server_options, cat_false);
    server_options.certificate = paths.cert;
    server_options.certificate_key = paths.key;
    server_options.protocols = CAT_SSL_PROTOCOL_TLSv1_2;
    int certificate_size = 0;
    server_options.before_handshake_callback_data = &certificate_size;
    server_options.before_handshake_callback = [](cat_ssl_t *ssl, void *data) -> cat_bool_t {
        X509 *certificate = SSL_get_certificate(ssl->connection);
        if (certificate == nullptr) {
            return cat_false;
        }
        *static_cast<int *>(data) = i2d_X509(certificate, nullptr);
        return *static_cast<int *>(data) > 0;
    };
    cat_socket_crypto_options_init(&client_options, cat_true);
    client_options.ca_file = paths.cert;
    client_options.peer_name = "localhost";
    client_options.protocols = CAT_SSL_PROTOCOL_TLSv1_2;
    wait_group wg;
    cat_bool_t server_ready = cat_false;
    co([&] {
        wg++;
        DEFER(wg--);
        server_ready = cat_socket_enable_crypto(&connection, &server_options);
        if (!server_ready && cat_socket_is_available(&connection)) {
            cat_socket_close(&connection);
        }
    });
    DEFER(if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); }
        if (cat_socket_is_available(&client)) { cat_socket_close(&client); } wg(TEST_IO_TIMEOUT));
    ASSERT_TRUE(cat_socket_enable_crypto(&client, &client_options));
    ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
    ASSERT_TRUE(server_ready);
    ASSERT_GT(certificate_size, CAT_SSL_BUFFER_SIZE);
    // A certificate larger than the BIO buffers must complete without losing TLS records.
    ASSERT_TRUE(cat_socket_send(&client, CAT_STRL("large-handshake")));
    char buffer[CAT_STRLEN("large-handshake")];
    ASSERT_EQ(cat_socket_read(&connection, buffer, sizeof(buffer)), sizeof(buffer));
    ASSERT_EQ(std::string(buffer, sizeof(buffer)), "large-handshake");
}

TEST(cat_socket, interrupted_handshake_reports_failure_once)
{
    for (bool close_peer : {false, true}) {
        SCOPED_TRACE(close_peer);
        cat_socket_t server, client, connection;
        ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
        DEFER(cat_socket_close(&server));
        ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
        ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));
        ASSERT_EQ(cat_socket_create(&client, CAT_SOCKET_TYPE_TCP4), &client);
        DEFER(if (cat_socket_is_available(&client)) { cat_socket_close(&client); });
        ASSERT_TRUE(cat_socket_connect_to(&client, CAT_STRL(TEST_LISTEN_IPV4), cat_socket_get_sock_port(&server)));
        ASSERT_EQ(cat_socket_create(&connection, CAT_SOCKET_TYPE_TCP), &connection);
        DEFER(if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); });
        ASSERT_TRUE(cat_socket_accept(&server, &connection));
        cat_socket_crypto_options_t options;
        cat_socket_crypto_options_init(&options, cat_true);
        options.verify_peer = cat_false;
        options.verify_peer_name = cat_false;
        unsigned int callbacks = 0;
        options.after_handshake_callback_data = &callbacks;
        options.after_handshake_callback = [](cat_ssl_t *ssl, cat_bool_t success, void *data) {
            ++*static_cast<unsigned int *>(data);
            EXPECT_FALSE(success);
            EXPECT_FALSE(cat_ssl_is_established(ssl));
        };
        wait_group wg;
        if (close_peer) {
            co([&] {
                wg++;
                DEFER(wg--);
                unsigned char header[5];
                // Drain the ClientHello record so a normal TCP EOF interrupts the handshake.
                if (cat_socket_read(&connection, reinterpret_cast<char *>(header), sizeof(header)) == sizeof(header)) {
                    size_t length = (static_cast<size_t>(header[3]) << 8) | header[4];
                    std::string hello(length, '\0');
                    EXPECT_EQ(cat_socket_read(&connection, hello.data(), hello.size()), hello.size());
                } else {
                    ADD_FAILURE() << cat_get_last_error_message();
                }
                cat_socket_close(&connection);
            });
        }
        DEFER(if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); } wg(TEST_IO_TIMEOUT));
        ASSERT_FALSE(cat_socket_enable_crypto_ex(&client, &options, close_peer ? TEST_IO_TIMEOUT : 1));
        cat_errno_t error = cat_get_last_error_code();
        ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
        ASSERT_EQ(error, close_peer ? CAT_ECONNRESET : CAT_ETIMEDOUT);
        ASSERT_EQ(callbacks, 1);
        ASSERT_FALSE(cat_socket_is_available(&client));
    }
}

TEST(cat_socket, invalid_tls_record_closes_established_connection)
{
    const auto paths = publicCAPair->exportPEMs();
    for (bool blocking : {false, true}) {
        SCOPED_TRACE(blocking);
        cat_socket_t server, client, connection;
        ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
        DEFER(cat_socket_close(&server));
        ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
        ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));
        ASSERT_EQ(cat_socket_create(&client, CAT_SOCKET_TYPE_TCP4), &client);
        DEFER(if (cat_socket_is_available(&client)) { cat_socket_close(&client); });
        ASSERT_TRUE(cat_socket_connect_to(&client, CAT_STRL(TEST_LISTEN_IPV4), cat_socket_get_sock_port(&server)));
        ASSERT_EQ(cat_socket_create(&connection, CAT_SOCKET_TYPE_TCP), &connection);
        DEFER(if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); });
        ASSERT_TRUE(cat_socket_accept(&server, &connection));
        cat_socket_crypto_options_t server_options, client_options;
        cat_socket_crypto_options_init(&server_options, cat_false);
        server_options.certificate = paths.cert;
        server_options.certificate_key = paths.key;
        cat_socket_crypto_options_init(&client_options, cat_true);
        client_options.ca_file = paths.cert;
        client_options.peer_name = "TestCA";
        wait_group wg;
        cat_bool_t server_ready = cat_false;
        co([&] {
            wg++;
            DEFER(wg--);
            server_ready = cat_socket_enable_crypto(&connection, &server_options);
            if (!server_ready && cat_socket_is_available(&connection)) {
                cat_socket_close(&connection);
            }
        });
        DEFER(if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); }
            if (cat_socket_is_available(&client)) { cat_socket_close(&client); } wg(TEST_IO_TIMEOUT));
        ASSERT_TRUE(cat_socket_enable_crypto(&client, &client_options));
        ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
        ASSERT_TRUE(server_ready);
        ASSERT_TRUE(cat_socket_send(&client, CAT_STRL("verified")));
        char buffer[CAT_STRLEN("verified")];
        ASSERT_EQ(cat_socket_read(&connection, buffer, sizeof(buffer)), sizeof(buffer));
        ASSERT_EQ(std::string(buffer, sizeof(buffer)), "verified");
        // The peer sends plaintext on the established TLS transport; it must not become application data.
        ASSERT_EQ(send(cat_socket_get_fd(&client), CAT_STRL("not a TLS record"), 0), CAT_STRLEN("not a TLS record"));
        if (blocking) {
            ASSERT_EQ(cat_socket_recv(&connection, buffer, sizeof(buffer)), -1);
            ASSERT_EQ(cat_get_last_error_code(), CAT_ESSL);
        } else {
            ASSERT_EQ(cat_poll_one(cat_socket_get_fd(&connection), POLLIN, nullptr, TEST_IO_TIMEOUT), CAT_RET_OK);
            cat_update_last_error(CAT_ECANCELED, "Previous unrelated operation failed");
            ASSERT_EQ(cat_socket_try_recv(&connection, buffer, sizeof(buffer)), CAT_ESSL);
            ASSERT_EQ(cat_get_last_error_code(), CAT_ECANCELED);
        }
        ASSERT_FALSE(cat_socket_is_available(&connection));
    }
}

static cat_bool_t drive_tls_peer_handshake(cat_ssl_t *ssl, cat_socket_t *transport)
{
    // Drive the peer's initial and subsequent handshakes over a real TCP stream.
    char buffer[CAT_SSL_BUFFER_SIZE];
    for (size_t attempt = 0; attempt < 32; attempt++) {
        int result = SSL_do_handshake(ssl->connection);
        int error = result == 1 ? SSL_ERROR_NONE : SSL_get_error(ssl->connection, result);
        if (error != SSL_ERROR_NONE && error != SSL_ERROR_WANT_READ && error != SSL_ERROR_WANT_WRITE) {
            return cat_false;
        }
        int length;
        while ((length = cat_ssl_read_encrypted_bytes(ssl, buffer, sizeof(buffer))) > 0) {
            if (!cat_socket_send(transport, buffer, static_cast<size_t>(length))) {
                return cat_false;
            }
        }
        if (length < 0) {
            return cat_false;
        }
        if (result == 1 && !SSL_renegotiate_pending(ssl->connection)) {
            return cat_true;
        }
        if (error == SSL_ERROR_WANT_READ) {
            ssize_t received = cat_socket_recv(transport, buffer, sizeof(buffer));
            if (received <= 0 || cat_ssl_write_encrypted_bytes(ssl, buffer, static_cast<size_t>(received)) != received) {
                return cat_false;
            }
        }
    }
    return cat_false;
}

TEST(cat_socket, renegotiation_decisions_preserve_connection_lifetime)
{
    enum class decision { reject, pause_reject, pause_accept };
    const auto paths = publicCAPair->exportPEMs();
    for (decision action : {decision::reject, decision::pause_reject, decision::pause_accept}) {
        SCOPED_TRACE(static_cast<int>(action));
        struct notification {
            cat_socket_t *socket = nullptr;
            decision action;
            unsigned int calls = 0;
            cat_bool_t paused = cat_false;
            cat_bool_t close_denied = cat_false;
            cat_bool_t switch_denied = cat_false;
        } state;
        state.action = action;
        cat_ssl_context_t *peer_context = cat_ssl_context_create(CAT_SSL_METHOD_TLS, CAT_SSL_PROTOCOL_TLSv1_2);
        ASSERT_NE(peer_context, nullptr);
        DEFER(cat_ssl_context_close(peer_context));
        cat_ssl_context_disable_verify_peer(peer_context);
        cat_ssl_t peer = {};
        ASSERT_EQ(cat_ssl_create(&peer, peer_context), &peer);
        DEFER(cat_ssl_close(&peer));
        cat_ssl_set_connect_state(&peer);
        cat_ssl_configure_renegotiation(&peer, cat_true, nullptr, nullptr);
        cat_socket_t server, client, connection;
        ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
        DEFER(cat_socket_close(&server));
        ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
        ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));
        ASSERT_EQ(cat_socket_create(&client, CAT_SOCKET_TYPE_TCP4), &client);
        DEFER(if (cat_socket_is_available(&client)) { cat_socket_close(&client); });
        ASSERT_TRUE(cat_socket_connect_to(&client, CAT_STRL(TEST_LISTEN_IPV4), cat_socket_get_sock_port(&server)));
        ASSERT_EQ(cat_socket_create(&connection, CAT_SOCKET_TYPE_TCP), &connection);
        DEFER(if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); });
        ASSERT_TRUE(cat_socket_accept(&server, &connection));
        ASSERT_FALSE(cat_socket_resume_renegotiation(&connection, cat_true));
        ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);
        state.socket = &connection;
        cat_socket_crypto_options_t options;
        cat_socket_crypto_options_init(&options, cat_false);
        options.protocols = CAT_SSL_PROTOCOL_TLSv1_2;
        options.certificate = paths.cert;
        options.certificate_key = paths.key;
        options.allow_renegotiation = cat_true;
        options.renegotiation_callback_data = &state;
        options.renegotiation_callback = [](cat_ssl_t *ssl, void *data) -> cat_bool_t {
            notification *state = static_cast<notification *>(data);
            state->calls++;
            state->switch_denied = cat_coroutine_switch_denied();
            state->close_denied = !cat_socket_close(state->socket) && cat_get_last_error_code() == CAT_ELOCKED;
            if (state->action == decision::reject) {
                return cat_false;
            }
            state->paused = cat_ssl_pause_renegotiation(ssl);
            return state->paused;
        };
        wait_group wg;
        cat_bool_t peer_ready = cat_false, peer_completed = cat_false;
        co([&] {
            wg++;
            DEFER(wg--);
            peer_ready = drive_tls_peer_handshake(&peer, &client);
            if (!peer_ready && cat_socket_is_available(&client)) {
                cat_socket_close(&client);
            }
        });
        DEFER(if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); }
            if (cat_socket_is_available(&client)) { cat_socket_close(&client); } wg(TEST_IO_TIMEOUT));
        ASSERT_TRUE(cat_socket_enable_crypto(&connection, &options)) << cat_get_last_error_message();
        ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
        ASSERT_TRUE(peer_ready);
        ASSERT_EQ(SSL_renegotiate(peer.connection), 1);
        co([&] {
            wg++;
            DEFER(wg--);
            peer_completed = drive_tls_peer_handshake(&peer, &client);
            if (peer_completed) {
                char plaintext[] = "ok";
                cat_io_vector_t vector;
                vector.base = plaintext;
                vector.length = sizeof(plaintext) - 1;
                char *encrypted = nullptr;
                size_t length = 0;
                DEFER(cat_free(encrypted));
                peer_completed = cat_ssl_encrypt(&peer, &vector, 1, &encrypted, &length) &&
                    cat_socket_send(&client, encrypted, length);
            }
        });
        const cat_bool_t switch_denied = cat_coroutine_switch_denied();
        char buffer[16];
        ssize_t received = cat_socket_recv(&connection, buffer, sizeof(buffer));
        ASSERT_EQ(state.calls, 1);
        ASSERT_TRUE(state.close_denied);
        ASSERT_TRUE(state.switch_denied);
        ASSERT_EQ(cat_coroutine_switch_denied(), switch_denied);
        if (action == decision::reject) {
            ASSERT_EQ(received, 0);
        } else {
            ASSERT_EQ(received, -1);
            ASSERT_EQ(cat_get_last_error_code(), CAT_EAGAIN);
            ASSERT_TRUE(state.paused);
            ASSERT_TRUE(cat_socket_is_available(&connection));
            ASSERT_FALSE(cat_socket_send(&connection, CAT_STRL("pending")));
            ASSERT_EQ(cat_get_last_error_code(), CAT_ELOCKED);
            ASSERT_TRUE(cat_socket_resume_renegotiation(&connection, action == decision::pause_accept));
            if (action == decision::pause_accept) {
                ASSERT_EQ(cat_socket_read(&connection, buffer, 2), 2);
                ASSERT_EQ(std::string(buffer, 2), "ok");
            }
        }
        if (cat_socket_is_available(&connection)) {
            ASSERT_TRUE(cat_socket_close(&connection));
        }
        ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
        ASSERT_EQ(peer_completed, action == decision::pause_accept);
    }
}

TEST(cat_socket, resume_renegotiation_flushes_pending_server_hello_after_plaintext)
{
    const auto paths = publicCAPair->exportPEMs();
    struct notification {
        unsigned int calls = 0;
        cat_bool_t paused = cat_false;
    } state;

    cat_ssl_context_t *peer_context = cat_ssl_context_create(CAT_SSL_METHOD_TLS, CAT_SSL_PROTOCOL_TLSv1_2);
    ASSERT_NE(peer_context, nullptr);
    DEFER(cat_ssl_context_close(peer_context));
    cat_ssl_context_disable_verify_peer(peer_context);

    cat_ssl_t peer = {};
    ASSERT_EQ(cat_ssl_create(&peer, peer_context), &peer);
    DEFER(cat_ssl_close(&peer));
    cat_ssl_set_connect_state(&peer);
    cat_ssl_configure_renegotiation(&peer, cat_true, nullptr, nullptr);

    cat_socket_t server, client, connection;
    ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
    DEFER(cat_socket_close(&server));
    ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
    ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));

    ASSERT_EQ(cat_socket_create(&client, CAT_SOCKET_TYPE_TCP4), &client);
    DEFER(if (cat_socket_is_available(&client)) { cat_socket_close(&client); });
    ASSERT_TRUE(cat_socket_connect_to(&client, CAT_STRL(TEST_LISTEN_IPV4), cat_socket_get_sock_port(&server)));

    ASSERT_EQ(cat_socket_create(&connection, CAT_SOCKET_TYPE_TCP), &connection);
    DEFER(if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); });
    ASSERT_TRUE(cat_socket_accept(&server, &connection));

    cat_socket_crypto_options_t options;
    cat_socket_crypto_options_init(&options, cat_false);
    options.protocols = CAT_SSL_PROTOCOL_TLSv1_2;
    options.certificate = paths.cert;
    options.certificate_key = paths.key;
    options.allow_renegotiation = cat_true;
    options.renegotiation_callback_data = &state;
    options.renegotiation_callback = [](cat_ssl_t *ssl, void *data) -> cat_bool_t {
        notification *info = static_cast<notification *>(data);
        info->calls++;
        info->paused = cat_ssl_pause_renegotiation(ssl);
        return info->paused;
    };

    wait_group wg;
    cat_bool_t peer_ready = cat_false;
    co([&] {
        wg++;
        DEFER(wg--);
        peer_ready = drive_tls_peer_handshake(&peer, &client);
    });
    DEFER(
        if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); }
        if (cat_socket_is_available(&client)) { cat_socket_close(&client); }
        wg(TEST_IO_TIMEOUT);
    );
    ASSERT_TRUE(cat_socket_enable_crypto(&connection, &options)) << cat_get_last_error_message();
    ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
    ASSERT_TRUE(peer_ready);

    // Coalesce an application record and a TLS 1.2 renegotiation ClientHello into one write.
    std::string coalesced;
    {
        char hello_plain[] = "hello";
        cat_io_vector_t vector;
        vector.base = hello_plain;
        vector.length = sizeof(hello_plain) - 1;
        char *encrypted = nullptr;
        size_t encrypted_length = 0;
        ASSERT_TRUE(cat_ssl_encrypt(&peer, &vector, 1, &encrypted, &encrypted_length));
        DEFER(cat_free(encrypted));
        coalesced.append(encrypted, encrypted_length);
    }
    ASSERT_EQ(SSL_renegotiate(peer.connection), 1);
    int hs_ret = SSL_do_handshake(peer.connection);
    ASSERT_EQ(SSL_get_error(peer.connection, hs_ret), SSL_ERROR_WANT_READ);
    {
        char hs_buf[CAT_SSL_BUFFER_SIZE];
        int hs_len;
        while ((hs_len = cat_ssl_read_encrypted_bytes(&peer, hs_buf, sizeof(hs_buf))) > 0) {
            coalesced.append(hs_buf, static_cast<size_t>(hs_len));
        }
        ASSERT_EQ(hs_len, CAT_RET_NONE);
    }
    ASSERT_TRUE(cat_socket_send(&client, coalesced.data(), coalesced.size()));

    cat_bool_t peer_completed = cat_false;
    co([&] {
        wg++;
        DEFER(wg--);
        peer_completed = drive_tls_peer_handshake(&peer, &client);
        if (peer_completed) {
            char after_plain[] = "after";
            cat_io_vector_t vector;
            vector.base = after_plain;
            vector.length = sizeof(after_plain) - 1;
            char *encrypted = nullptr;
            size_t encrypted_length = 0;
            DEFER(cat_free(encrypted));
            peer_completed = cat_ssl_encrypt(&peer, &vector, 1, &encrypted, &encrypted_length) &&
                cat_socket_send(&client, encrypted, encrypted_length);
        }
    });

    char buffer[16];
    ssize_t received = cat_socket_recv(&connection, buffer, sizeof(buffer));
    ASSERT_EQ(received, 5);
    ASSERT_EQ(std::string(buffer, 5), "hello");
    ASSERT_EQ(state.calls, 1U);
    ASSERT_TRUE(state.paused);

    // Resume renegotiation and wait for readability without issuing an immediate recv first.
    ASSERT_TRUE(cat_socket_resume_renegotiation(&connection, cat_true));
    ASSERT_EQ(cat_poll_one(cat_socket_get_fd(&connection), POLLIN, nullptr, 300), CAT_RET_OK);
    ASSERT_EQ(cat_socket_read(&connection, buffer, 5), 5);
    ASSERT_EQ(std::string(buffer, 5), "after");
    ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
    ASSERT_TRUE(peer_completed);
}

TEST(cat_socket, writes_survive_and_complete_during_tls12_renegotiation)
{
    const auto paths = publicCAPair->exportPEMs();
    unsigned int reneg_calls = 0;

    cat_ssl_context_t *peer_context = cat_ssl_context_create(CAT_SSL_METHOD_TLS, CAT_SSL_PROTOCOL_TLSv1_2);
    ASSERT_NE(peer_context, nullptr);
    DEFER(cat_ssl_context_close(peer_context));
    cat_ssl_context_disable_verify_peer(peer_context);

    cat_ssl_t peer = {};
    ASSERT_EQ(cat_ssl_create(&peer, peer_context), &peer);
    DEFER(cat_ssl_close(&peer));
    cat_ssl_set_connect_state(&peer);
    cat_ssl_configure_renegotiation(&peer, cat_true, nullptr, nullptr);

    cat_socket_t server, client, connection;
    ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
    DEFER(cat_socket_close(&server));
    ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
    ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));

    ASSERT_EQ(cat_socket_create(&client, CAT_SOCKET_TYPE_TCP4), &client);
    DEFER(if (cat_socket_is_available(&client)) { cat_socket_close(&client); });
    ASSERT_TRUE(cat_socket_connect_to(&client, CAT_STRL(TEST_LISTEN_IPV4), cat_socket_get_sock_port(&server)));

    ASSERT_EQ(cat_socket_create(&connection, CAT_SOCKET_TYPE_TCP), &connection);
    DEFER(if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); });
    ASSERT_TRUE(cat_socket_accept(&server, &connection));

    cat_socket_crypto_options_t options;
    cat_socket_crypto_options_init(&options, cat_false);
    options.protocols = CAT_SSL_PROTOCOL_TLSv1_2;
    options.certificate = paths.cert;
    options.certificate_key = paths.key;
    options.allow_renegotiation = cat_true;
    options.renegotiation_callback_data = &reneg_calls;
    options.renegotiation_callback = [](cat_ssl_t *ssl, void *data) -> cat_bool_t {
        (void) ssl;
        (*static_cast<unsigned int *>(data))++;
        return cat_true;
    };

    wait_group wg;
    cat_bool_t peer_ready = cat_false;
    co([&] {
        wg++;
        DEFER(wg--);
        peer_ready = drive_tls_peer_handshake(&peer, &client);
    });
    DEFER(
        if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); }
        if (cat_socket_is_available(&client)) { cat_socket_close(&client); }
        wg(TEST_IO_TIMEOUT);
    );
    ASSERT_TRUE(cat_socket_enable_crypto(&connection, &options)) << cat_get_last_error_message();
    ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
    ASSERT_TRUE(peer_ready);

    // Send only ClientHello so the server enters TLS 1.2 renegotiation and waits for ClientKeyExchange.
    ASSERT_EQ(SSL_renegotiate(peer.connection), 1);
    int hs_ret = SSL_do_handshake(peer.connection);
    ASSERT_EQ(SSL_get_error(peer.connection, hs_ret), SSL_ERROR_WANT_READ);
    {
        char hs_buf[CAT_SSL_BUFFER_SIZE];
        int hs_len;
        while ((hs_len = cat_ssl_read_encrypted_bytes(&peer, hs_buf, sizeof(hs_buf))) > 0) {
            ASSERT_TRUE(cat_socket_send(&client, hs_buf, static_cast<size_t>(hs_len)));
        }
        ASSERT_EQ(hs_len, CAT_RET_NONE);
    }

    ASSERT_EQ(cat_poll_one(cat_socket_get_fd(&connection), POLLIN, nullptr, TEST_IO_TIMEOUT), CAT_RET_OK);
    char buffer[16];
    ASSERT_EQ(cat_socket_try_recv(&connection, buffer, sizeof(buffer)), CAT_EAGAIN);
    ASSERT_EQ(reneg_calls, 1U);

    // Non-blocking write during in-flight renegotiation must report EAGAIN without breaking the socket.
    ASSERT_EQ(cat_socket_try_send(&connection, CAT_STRL("nb")), CAT_EAGAIN);
    ASSERT_TRUE(cat_socket_is_available(&connection));

    // Blocking write and concurrent blocking read must both complete once the peer finishes renegotiating.
    cat_bool_t peer_completed = cat_false;
    std::string peer_received;
    co([&] {
        wg++;
        DEFER(wg--);
        cat_time_msleep(20);
        if (!drive_tls_peer_handshake(&peer, &client)) {
            return;
        }
        char ping_plain[] = "ping";
        cat_io_vector_t vector;
        vector.base = ping_plain;
        vector.length = sizeof(ping_plain) - 1;
        char *encrypted = nullptr;
        size_t encrypted_length = 0;
        DEFER(cat_free(encrypted));
        if (!cat_ssl_encrypt(&peer, &vector, 1, &encrypted, &encrypted_length) ||
            !cat_socket_send(&client, encrypted, encrypted_length)) {
            return;
        }
        char raw_buf[CAT_SSL_BUFFER_SIZE];
        char plain_buf[16];
        while (peer_received.size() < 4) {
            size_t out_len = sizeof(plain_buf);
            cat_bool_t eof = cat_false;
            if (!cat_ssl_decrypt(&peer, plain_buf, &out_len, &eof) || eof) {
                return;
            }
            if (out_len > 0) {
                peer_received.append(plain_buf, out_len);
                continue;
            }
            ssize_t n = cat_socket_recv_ex(&client, raw_buf, sizeof(raw_buf), 1000);
            if (n <= 0) {
                return;
            }
            ASSERT_TRUE(cat_buffer_append(&peer.read_buffer, raw_buf, static_cast<size_t>(n)));
        }
        peer_completed = cat_true;
    });

    ssize_t server_read_ret = -1;
    std::string server_received;
    co([&] {
        wg++;
        DEFER(wg--);
        cat_time_msleep(5);
        char read_buf[16];
        server_read_ret = cat_socket_read_ex(&connection, read_buf, 4, 1000);
        if (server_read_ret > 0) {
            server_received.assign(read_buf, static_cast<size_t>(server_read_ret));
        }
    });

    ASSERT_TRUE(cat_socket_send_ex(&connection, CAT_STRL("pong"), 1000)) << cat_get_last_error_message();
    ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
    ASSERT_TRUE(peer_completed);
    ASSERT_EQ(peer_received, "pong");
    ASSERT_EQ(server_read_ret, 4);
    ASSERT_EQ(server_received, "ping");
}

TEST(cat_ssl, peer_certificate_identity_rules)
{
    const struct {
        /* null when the certificate carries no subject alternative name */
        const char *alternative_names;
        const char *common_name;
        const char *peer_name;
        cat_bool_t matches;
    } cases[] = {
        {"DNS:localhost.", "localhost", "localhost", cat_true},
        {"DNS:localhost.", "localhost", "other.example", cat_false},
        {"URI:https://service.example", "localhost", "localhost", cat_false},
        {"otherName:1.3.6.1.5.5.7.8.7;IA5:_http.localhost", "localhost", "localhost", cat_false},
        /* an unrelated otherName is not an identity, and the common name is
         * not consulted by default */
        {"otherName:1.2.3.4;UTF8:unrelated", "localhost", "localhost", cat_false},
        {"DNS:127.0.0.1", "localhost", "127.0.0.1", cat_false},
        {"IP:127.0.0.1", "localhost", "127.0.0.1", cat_true},
        {"DNS:*.example.com", "localhost", "www.example.com", cat_true},
        {"DNS:*.example.com", "localhost", "deep.www.example.com", cat_false},
        /* a wildcard covers exactly one label, so it never covers the bare name */
        {"DNS:*.example.com", "localhost", "example.com", cat_false},
        /* RFC 6125 6.4.3: only the complete left-most label may be a wildcard */
        {"DNS:foo.*.example.com", "localhost", "foo.bar.example.com", cat_false},
        /* RFC 9525 6.3 ignores a partial-label wildcard, OpenSSL accepts it */
        {"DNS:w*.example.com", "localhost", "www.example.com", cat_true},
        /* a wildcard alone, and a wildcard in a top-level label, name no host */
        {"DNS:*", "localhost", "localhost", cat_false},
        {"DNS:*.com", "localhost", "foo.com", cat_false},
        /* RFC 6125 6.4.3 rejects a wildcard in a public suffix, OpenSSL accepts it */
        {"DNS:*.co.uk", "localhost", "foo.co.uk", cat_true},
        /* a name is compared without regard to case */
        {"DNS:Example.COM", "localhost", "example.com", cat_true},
        {"DNS:example.com", "localhost", "EXAMPLE.COM", cat_true},
        /* a terminal root dot is stripped from the certificate name only */
        {"DNS:example.com", "localhost", "example.com.", cat_false},
        // Preserve OpenSSL's rejection of wildcard patterns with a final empty label.
        {"DNS:*.example.com.", "localhost", "www.example.com", cat_false},
        {"DNS:*.example.com.", "localhost", "deep.www.example.com", cat_false},
        {"DNS:other.example", "localhost", "localhost", cat_false},
        /* without a SAN only the explicit opt-in makes the common name an identity */
        {nullptr, "localhost", "localhost", cat_false},
        {nullptr, "localhost", "other.example", cat_false},
        /*
         * A numeric name is an IP identity: only an IP SAN may name it, never the
         * subject common name, whether or not the certificate carries a SAN
         */
        {nullptr, "127.0.0.1", "127.0.0.1", cat_false},
        {"IP:10.0.0.1", "127.0.0.1", "127.0.0.1", cat_false},
        {"IP:::1", "::1", "::1", cat_true},
    };
    for (const auto &test_case : cases) {
        SCOPED_TRACE(test_case.alternative_names != nullptr ? test_case.alternative_names : "(no SAN)");
        SCOPED_TRACE(test_case.common_name);
        SCOPED_TRACE(test_case.peer_name);
        X509KeyCertPairConfig config = {
            {"keyType", "RSA2048"},
            {"CN", test_case.common_name},
            {"notBeforeOffsetSeconds", 0},
            {"notAfterOffsetSeconds", 86400},
        };
        if (test_case.alternative_names != nullptr) {
            config["subjectAltName"] = std::string(test_case.alternative_names);
        }
        auto certificate = X509KeyCertPair::create(config);
        ASSERT_NE(certificate, nullptr);
        const auto paths = certificate->exportPEMs();
        cat_ssl_context_t *peer_context = cat_ssl_context_create(CAT_SSL_METHOD_TLS, CAT_SSL_PROTOCOL_TLSv1_2);
        ASSERT_NE(peer_context, nullptr);
        DEFER(cat_ssl_context_close(peer_context));
        // Obtain the real peer certificate, then test identities independently of chain trust.
        cat_ssl_context_disable_verify_peer(peer_context);
        cat_ssl_t peer = {};
        ASSERT_EQ(cat_ssl_create(&peer, peer_context), &peer);
        DEFER(cat_ssl_close(&peer));
        cat_ssl_set_connect_state(&peer);
        cat_socket_t server, client, connection;
        ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
        DEFER(cat_socket_close(&server));
        ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
        ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));
        ASSERT_EQ(cat_socket_create(&client, CAT_SOCKET_TYPE_TCP4), &client);
        DEFER(if (cat_socket_is_available(&client)) { cat_socket_close(&client); });
        ASSERT_TRUE(cat_socket_connect_to(&client, CAT_STRL(TEST_LISTEN_IPV4), cat_socket_get_sock_port(&server)));
        ASSERT_EQ(cat_socket_create(&connection, CAT_SOCKET_TYPE_TCP), &connection);
        DEFER(if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); });
        ASSERT_TRUE(cat_socket_accept(&server, &connection));
        cat_socket_crypto_options_t options;
        cat_socket_crypto_options_init(&options, cat_false);
        options.protocols = CAT_SSL_PROTOCOL_TLSv1_2;
        options.certificate = paths.cert;
        options.certificate_key = paths.key;
        wait_group wg;
        cat_bool_t peer_ready = cat_false;
        co([&] {
            wg++;
            DEFER(wg--);
            peer_ready = drive_tls_peer_handshake(&peer, &client);
            if (!peer_ready && cat_socket_is_available(&client)) {
                cat_socket_close(&client);
            }
        });
        DEFER(if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); }
            if (cat_socket_is_available(&client)) { cat_socket_close(&client); } wg(TEST_IO_TIMEOUT));
        ASSERT_TRUE(cat_socket_enable_crypto(&connection, &options));
        ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
        ASSERT_TRUE(peer_ready);
        ASSERT_EQ(cat_ssl_check_host(&peer, test_case.peer_name, strlen(test_case.peer_name)), test_case.matches);
        if (test_case.alternative_names == nullptr
            && strcmp(test_case.peer_name, test_case.common_name) == 0
            && cat_ssl_check_host(&peer, CAT_STRL("127.0.0.1")) == cat_false
            && strcmp(test_case.peer_name, "127.0.0.1") != 0) {
            /* the same certificate names the host once the common name is
             * allowed as an identity */
            ASSERT_TRUE(cat_ssl_check_host_ex(&peer, test_case.peer_name,
                strlen(test_case.peer_name), CAT_SSL_CHECK_HOST_FLAG_ALLOW_COMMON_NAME));
        }
    }
}

/* The handshake check reads the same policy that cat_ssl_check_host_ex() takes
 * as an argument, so a caller that allows the common name completes a handshake
 * with a certificate that names the host only there */
TEST(cat_socket, crypto_peer_name_check_flags_reach_the_handshake)
{
    const auto paths = publicCAPair->exportPEMs();

    struct case_s {
        cat_ssl_check_host_flags_t client_flags;
        cat_bool_t expect_handshake;
    } cases[] = {
        /* the default only accepts a subjectAltName */
        {CAT_SSL_CHECK_HOST_FLAG_NONE, cat_false},
        /* the common name names the host once the caller asks for it */
        {CAT_SSL_CHECK_HOST_FLAG_ALLOW_COMMON_NAME, cat_true},
    };

    for (const case_s &test_case : cases) {
        SCOPED_TRACE(test_case.client_flags);
        /* the DEFER calls below belong to this round only */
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

        /* a certificate that names the host only in its common name */
        X509KeyCertPairConfig cert_config = {
            /* the client trusts the CA, so the certificate must be issued by it */
            {"issuer", publicCAPair},
            {"keyType", "RSA2048"},
            {"C", "CN"},
            {"O", "TestCA"},
            {"CN", "cn-only.test"},
            {"notBeforeOffsetSeconds", 0},
            {"notAfterOffsetSeconds", 86400},
            {"keyUsage", "critical,digitalSignature,keyEncipherment"},
            {"extKeyUsage", "serverAuth"},
            {"basicConstraints", "CA:FALSE"},
            /* the certificate carries no subjectAltName, so the common name is
             * the only identity that can name the host */
        };
        std::shared_ptr<X509KeyCertPair> pair = X509KeyCertPair::create(cert_config);
        ASSERT_NE(pair, nullptr);
        const auto pair_paths = pair->exportPEMs();

        cat_socket_crypto_options_t server_options, client_options;
        cat_socket_crypto_options_init(&server_options, cat_false);
        server_options.certificate = pair_paths.cert;
        server_options.certificate_key = pair_paths.key;
        cat_socket_crypto_options_init(&client_options, cat_true);
        client_options.ca_file = paths.cert;
        /* the chain is not under test, so only the name check may fail */
        client_options.verify_peer = cat_false;
        client_options.peer_name = "cn-only.test";
        client_options.peer_name_check_flags = test_case.client_flags;
        client_options.protocols = CAT_SSL_PROTOCOL_TLSv1_2;

        wait_group wg;
        cat_bool_t server_ready = cat_false;
        co([&] {
            wg++;
            DEFER(wg--);
            server_ready = cat_socket_enable_crypto(&connection, &server_options);
            if (!server_ready && cat_socket_is_available(&connection)) {
                cat_socket_close(&connection);
            }
        });
        /* the cleanup belongs before the wait, so a timeout still joins it */
        DEFER(if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); }
            if (cat_socket_is_available(&client)) { cat_socket_close(&client); } wg(TEST_IO_TIMEOUT));
        cat_clear_last_error();
        cat_bool_t client_ready = cat_socket_enable_crypto(&client, &client_options);
        ASSERT_EQ(wg(TEST_IO_TIMEOUT), cat_true);
        ASSERT_EQ(client_ready, test_case.expect_handshake);
        if (!test_case.expect_handshake) {
            /* the chain is not verified here, so the failing reason is the name */
            ASSERT_NE(cat_get_last_error_code(), 0);
            ASSERT_NE(cat_get_last_error_message(), nullptr);
        }

        }
    }
}

TEST(cat_socket_crypto_config, reader_and_writer_both_read_during_renegotiation)
{
    const auto paths = publicCAPair->exportPEMs();
    unsigned int reneg_calls = 0;

    cat_ssl_context_t *peer_context = cat_ssl_context_create(CAT_SSL_METHOD_TLS, CAT_SSL_PROTOCOL_TLSv1_2);
    ASSERT_NE(peer_context, nullptr);
    DEFER(cat_ssl_context_close(peer_context));
    cat_ssl_context_disable_verify_peer(peer_context);

    cat_ssl_t peer = {};
    ASSERT_EQ(cat_ssl_create(&peer, peer_context), &peer);
    DEFER(cat_ssl_close(&peer));
    cat_ssl_set_connect_state(&peer);
    cat_ssl_configure_renegotiation(&peer, cat_true, nullptr, nullptr);

    cat_socket_t server, client, connection, side_client, side_connection;
    ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
    DEFER(cat_socket_close(&server));
    ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
    ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));

    ASSERT_EQ(cat_socket_create(&client, CAT_SOCKET_TYPE_TCP4), &client);
    DEFER(if (cat_socket_is_available(&client)) { cat_socket_close(&client); });
    ASSERT_TRUE(cat_socket_connect_to(&client, CAT_STRL(TEST_LISTEN_IPV4), cat_socket_get_sock_port(&server)));
    ASSERT_EQ(cat_socket_create(&connection, CAT_SOCKET_TYPE_TCP), &connection);
    DEFER(if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); });
    ASSERT_TRUE(cat_socket_accept(&server, &connection));

    /* A second plain connection whose readiness wakes the writer in the same poll batch */
    ASSERT_EQ(cat_socket_create(&side_client, CAT_SOCKET_TYPE_TCP4), &side_client);
    DEFER(if (cat_socket_is_available(&side_client)) { cat_socket_close(&side_client); });
    ASSERT_TRUE(cat_socket_connect_to(&side_client, CAT_STRL(TEST_LISTEN_IPV4), cat_socket_get_sock_port(&server)));
    ASSERT_EQ(cat_socket_create(&side_connection, CAT_SOCKET_TYPE_TCP), &side_connection);
    DEFER(if (cat_socket_is_available(&side_connection)) { cat_socket_close(&side_connection); });
    ASSERT_TRUE(cat_socket_accept(&server, &side_connection));

    cat_socket_crypto_options_t options;
    cat_socket_crypto_options_init(&options, cat_false);
    options.protocols = CAT_SSL_PROTOCOL_TLSv1_2;
    options.certificate = paths.cert;
    options.certificate_key = paths.key;
    options.allow_renegotiation = cat_true;
    options.renegotiation_callback_data = &reneg_calls;
    options.renegotiation_callback = [](cat_ssl_t *ssl, void *data) -> cat_bool_t {
        (void) ssl;
        (*static_cast<unsigned int *>(data))++;
        return cat_true;
    };

    wait_group wg;
    cat_bool_t peer_ready = cat_false;
    co([&] {
        wg++;
        DEFER(wg--);
        peer_ready = drive_tls_peer_handshake(&peer, &client);
    });
    DEFER(
        if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); }
        if (cat_socket_is_available(&client)) { cat_socket_close(&client); }
        if (cat_socket_is_available(&side_connection)) { cat_socket_close(&side_connection); }
        if (cat_socket_is_available(&side_client)) { cat_socket_close(&side_client); }
        wg(TEST_IO_TIMEOUT);
    );
    ASSERT_TRUE(cat_socket_enable_crypto(&connection, &options)) << cat_get_last_error_message();
    ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
    ASSERT_TRUE(peer_ready);

    ssize_t server_read_ret = -1;
    std::string server_received;
    cat_bool_t write_ok = cat_false;

    co([&] {
        wg++;
        DEFER(wg--);
        char read_buf[16];
        server_read_ret = cat_socket_read_ex(&connection, read_buf, 4, 3000);
        if (server_read_ret > 0) {
            server_received.assign(read_buf, static_cast<size_t>(server_read_ret));
        }
    });
    co([&] {
        wg++;
        DEFER(wg--);
        char side[1];
        if (cat_socket_recv_ex(&side_connection, side, sizeof(side), 3000) <= 0) {
            return;
        }
        write_ok = cat_socket_send_ex(&connection, CAT_STRL("pong"), 3000);
    });
    cat_bool_t peer_completed = cat_false;
    co([&] {
        wg++;
        DEFER(wg--);
        cat_time_msleep(50);
        if (!drive_tls_peer_handshake(&peer, &client)) {
            return;
        }
        char ping_plain[] = "ping";
        cat_io_vector_t vector;
        vector.base = ping_plain;
        vector.length = sizeof(ping_plain) - 1;
        char *encrypted = nullptr;
        size_t encrypted_length = 0;
        DEFER(cat_free(encrypted));
        if (!cat_ssl_encrypt(&peer, &vector, 1, &encrypted, &encrypted_length) ||
            !cat_socket_send(&client, encrypted, encrypted_length)) {
            return;
        }
        char raw_buf[CAT_SSL_BUFFER_SIZE];
        char plain_buf[16];
        std::string received;
        while (received.size() < 4) {
            size_t out_len = sizeof(plain_buf);
            cat_bool_t eof = cat_false;
            if (!cat_ssl_decrypt(&peer, plain_buf, &out_len, &eof) || eof) {
                return;
            }
            if (out_len > 0) {
                received.append(plain_buf, out_len);
                continue;
            }
            ssize_t n = cat_socket_recv_ex(&client, raw_buf, sizeof(raw_buf), 2000);
            if (n <= 0) {
                return;
            }
            if (!cat_buffer_append(&peer.read_buffer, raw_buf, static_cast<size_t>(n))) {
                return;
            }
        }
        peer_completed = (received == "pong");
    });

    ASSERT_GE(cat_time_msleep(10), 0);
    ASSERT_EQ(SSL_renegotiate(peer.connection), 1);
    int hs_ret = SSL_do_handshake(peer.connection);
    ASSERT_EQ(SSL_get_error(peer.connection, hs_ret), SSL_ERROR_WANT_READ);
    {
        char hs_buf[CAT_SSL_BUFFER_SIZE];
        int hs_len;
        while ((hs_len = cat_ssl_read_encrypted_bytes(&peer, hs_buf, sizeof(hs_buf))) > 0) {
            ASSERT_EQ(cat_socket_try_send(&client, hs_buf, static_cast<size_t>(hs_len)), hs_len);
        }
    }
    ASSERT_EQ(cat_socket_try_send(&side_client, CAT_STRL("x")), 1);

    ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
    EXPECT_TRUE(write_ok) << cat_get_last_error_message();
    EXPECT_EQ(server_read_ret, 4);
    EXPECT_EQ(server_received, "ping");
    EXPECT_TRUE(peer_completed);
    EXPECT_EQ(reneg_calls, 1U);
}
#endif
