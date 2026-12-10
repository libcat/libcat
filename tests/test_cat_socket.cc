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

extern "C"
{
#ifdef CAT_IDE_HELPER
# include "uv-common.h"
# ifdef CAT_OS_UNIX_LIKE
#  include "unix/internal.h"
# endif
#else
# include "../deps/libuv/src/uv-common.h"
# ifdef CAT_OS_UNIX_LIKE
#  include "../deps/libuv/src/unix/internal.h"
# endif
#endif

#include "llhttp.h"
}

#include <vector>

void echo_stream_server_connection_handler(cat_socket_t *server)
{
    wait_group wg;
    while (true) {
        cat_socket_t *connection = cat_socket_create(nullptr, cat_socket_get_simple_type(server));
        if (!cat_socket_accept(server, connection)) {
            cat_socket_close(connection);
            ASSERT_EQ(cat_get_last_error_code(), CAT_ECANCELED);
            break;
        }
        co([connection, &wg] {
            wg++;
            DEFER(wg--);
            DEFER(cat_socket_close(connection));
            ASSERT_STREQ(cat_socket_get_role_name(connection), "server-connection");
            while (true) {
                char read_buffer[TEST_BUFFER_SIZE_STD];
                ssize_t read_n = cat_socket_recv(connection, CAT_STRS(read_buffer));
                ASSERT_GE(read_n, 0);
                if (read_n == 0) {
                    break;
                }
#ifdef CAT_SSL
                if (strncmp(read_buffer, "SSL", read_n) == 0) {
                    auto caPEMsPath = publicCAPair->exportPEMs();
                    X509KeyCertPairConfig serverConfig = {
                        {"issuer", publicCAPair},
                        {"keyType", "RSA2048"},
                        {"C", "CN"},
                        {"O", "Test"},
                        {"CN", "localhost"},
                        {"notBeforeOffsetSeconds", 0},
                        {"notAfterOffsetSeconds", 30 * 86400 /* 30 days */},
                        {"keyUsage", "critical,digitalSignature"},
                        {"extKeyUsage", "critical,serverAuth"},
                        {"basicConstraints", "critical,CA:FALSE"},
                        {"subjectAltName", "DNS:localhost,IP:127.0.0.1"},
                    };
                    auto serverPair = X509KeyCertPair::create(serverConfig);
                    auto serverPEMsPath = serverPair->exportPEMs("passphrase");

                    ASSERT_TRUE(cat_socket_send(connection, read_buffer, read_n));
                    cat_socket_crypto_options_t ssl_options;
                    cat_socket_crypto_options_init(&ssl_options, cat_false);
                    ssl_options.verify_peer = cat_true;
                    ssl_options.verify_peer_name = cat_false;
                    ssl_options.ca_file = caPEMsPath.cert;
                    ssl_options.certificate = serverPEMsPath.cert;
                    ssl_options.certificate_key = serverPEMsPath.key;
                    ssl_options.passphrase = "passphrase";
                    ASSERT_TRUE(cat_socket_enable_crypto(connection, &ssl_options));
                    ASSERT_TRUE(cat_socket_has_crypto(connection));
                    ASSERT_TRUE(cat_socket_is_encrypted(connection));
                    continue;
                }
#endif
                if (strncmp(read_buffer, "RESET", read_n) == 0) {
                    break;
                }
                if (strncmp(read_buffer, "TIMEOUT", read_n) == 0) {
                    ASSERT_EQ(cat_socket_recv(connection, CAT_STRS(read_buffer)), 0);
                    break;
                }
                ASSERT_TRUE(cat_socket_send(connection, read_buffer, read_n));
                continue;
            }
        });
    }
}

cat_coroutine_t *echo_tcp_server;
wait_group echo_tcp_server_wg;
char echo_tcp_server_ip[CAT_SOCKET_IPV6_BUFFER_SIZE];
size_t echo_tcp_server_ip_length = sizeof(echo_tcp_server_ip);
int echo_tcp_server_port;

TEST_REQUIREMENT(cat_socket, echo_tcp_server)
{
    co([] {
        echo_tcp_server_wg++;
        DEFER(echo_tcp_server_wg--);

        cat_socket_t server;
        ASSERT_NE(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP), nullptr);
        DEFER(cat_socket_close(&server));
        ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
        ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));
        ASSERT_STREQ(cat_socket_get_role_name(&server), "server");
        ASSERT_TRUE(cat_socket_get_sock_address(&server, echo_tcp_server_ip, &echo_tcp_server_ip_length));
        DEFER(echo_tcp_server_ip[0] = '\0'; echo_tcp_server_ip_length = sizeof(echo_tcp_server_ip));
        ASSERT_GT(echo_tcp_server_port = cat_socket_get_sock_port(&server), 0);
        DEFER(echo_tcp_server_port = 0);
        echo_tcp_server = cat_coroutine_get_current();
        DEFER(echo_tcp_server = nullptr);

        echo_stream_server_connection_handler(&server);
    });
    ASSERT_NE(echo_tcp_server, nullptr);
}

TEST_REQUIREMENT_DTOR(cat_socket, echo_tcp_server)
{
    ASSERT_NE(echo_tcp_server, nullptr);
    cat_coroutine_resume(echo_tcp_server, nullptr, nullptr);
    ASSERT_TRUE(echo_tcp_server_wg());
    ASSERT_EQ(echo_tcp_server, nullptr);
}

cat_coroutine_t *echo_udp_server;
wait_group echo_udp_server_wg;
char echo_udp_server_ip[CAT_SOCKET_IPV6_BUFFER_SIZE];
size_t echo_udp_server_ip_length = CAT_SOCKET_IPV6_BUFFER_SIZE;
int echo_udp_server_port;

TEST_REQUIREMENT(cat_socket, echo_udp_server)
{
    co([] {
        echo_udp_server_wg++;
        DEFER(echo_udp_server_wg--);

        cat_socket_t server;
        ASSERT_NE(cat_socket_create(&server, CAT_SOCKET_TYPE_UDP), nullptr);
        DEFER(cat_socket_close(&server));
        ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
        ASSERT_TRUE(cat_socket_get_sock_address(&server, echo_udp_server_ip, &echo_udp_server_ip_length));
        DEFER(echo_udp_server_ip[0] = '\0'; echo_udp_server_ip_length = sizeof(echo_udp_server_ip));
        ASSERT_GT(echo_udp_server_port = cat_socket_get_sock_port(&server), 0);
        DEFER(echo_udp_server_port = 0);
        echo_udp_server = cat_coroutine_get_current();
        DEFER(echo_udp_server = nullptr;);

        while (true) {
            char read_buffer[TEST_BUFFER_SIZE_STD];
            cat_sockaddr_union_t address;
            cat_socklen_t address_length = sizeof(address);
            ssize_t read_n = cat_socket_recvfrom(
                &server, CAT_STRS(read_buffer),
                &address.common,
                &address_length
            );
            if (read_n <= 0) {
                break;
            }
            ASSERT_TRUE(cat_socket_sendto(
                &server, read_buffer, read_n,
                &address.common, address_length
            ));
            continue;
        }
    });
    ASSERT_NE(echo_udp_server, nullptr);
}

TEST_REQUIREMENT_DTOR(cat_socket, echo_udp_server)
{
    ASSERT_NE(echo_udp_server, nullptr);
    cat_coroutine_resume(echo_udp_server, nullptr, nullptr);
    ASSERT_TRUE(echo_udp_server_wg());
    ASSERT_EQ(echo_udp_server, nullptr);
}

static std::string get_random_pipe_path(void)
{
    std::string random_bytes = get_random_bytes(8);
    return string_format(TEST_PIPE_PATH_FMT, random_bytes.c_str());
}

cat_coroutine_t *echo_pipe_server;
wait_group echo_pipe_server_wg;
std::string echo_pipe_server_path;

TEST_REQUIREMENT(cat_socket, echo_pipe_server)
{
    co([] {
        echo_pipe_server_wg++;
        DEFER(echo_pipe_server_wg--);

        cat_socket_t server;
        ASSERT_NE(cat_socket_create(&server, CAT_SOCKET_TYPE_PIPE), nullptr);
        DEFER(cat_socket_close(&server));
        echo_pipe_server_path = get_random_pipe_path();
        DEFER(echo_pipe_server_path = "");
        ASSERT_TRUE(cat_socket_bind_to(&server, echo_pipe_server_path.c_str(), echo_pipe_server_path.length(), 0));
        ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));
        echo_pipe_server = cat_coroutine_get_current();
        DEFER(echo_pipe_server = nullptr;);

        echo_stream_server_connection_handler(&server);
    });
    ASSERT_NE(echo_pipe_server, nullptr);
}

TEST_REQUIREMENT_DTOR(cat_socket, echo_pipe_server)
{
    ASSERT_NE(echo_pipe_server, nullptr);
    cat_coroutine_resume(echo_pipe_server, nullptr, nullptr);
    ASSERT_TRUE(echo_pipe_server_wg());
    ASSERT_EQ(echo_pipe_server, nullptr);
}

#ifdef CAT_OS_UNIX_LIKE
cat_coroutine_t *echo_udg_server;
wait_group echo_udg_server_wg;
std::string echo_udg_server_path;

TEST_REQUIREMENT(cat_socket, echo_udg_server)
{
    co([] {
        echo_udg_server_wg++;
        DEFER(echo_udg_server_wg--);

        cat_socket_t server;
        ASSERT_NE(cat_socket_create(&server, CAT_SOCKET_TYPE_UDG), nullptr);
        DEFER(cat_socket_close(&server));
        echo_udg_server_path = get_random_pipe_path();
        DEFER(echo_udg_server_path = "");
        ASSERT_TRUE(cat_socket_bind_to(&server, echo_udg_server_path.c_str(), echo_udg_server_path.length(), 0));
        echo_udg_server = cat_coroutine_get_current();
        DEFER(echo_udg_server = nullptr;);

        while (true) {
            char read_buffer[TEST_BUFFER_SIZE_STD];
            cat_sockaddr_union_t address;
            cat_socklen_t address_length = sizeof(address);
            ssize_t read_n = cat_socket_recvfrom(
                &server, CAT_STRS(read_buffer),
                &address.common,
                &address_length
            );
            if (read_n <= 0) {
                break;
            }
            ASSERT_TRUE(cat_socket_sendto(
                &server, read_buffer, read_n,
                &address.common, address_length
            ));
            continue;
        }
    });
    ASSERT_NE(echo_udg_server, nullptr);
}

TEST_REQUIREMENT_DTOR(cat_socket, echo_udg_server)
{
    ASSERT_NE(echo_udg_server, nullptr);
    cat_coroutine_resume(echo_udg_server, nullptr, nullptr);
    ASSERT_TRUE(echo_udg_server_wg());
    ASSERT_EQ(echo_udg_server, nullptr);
}
#endif

TEST(cat_socket, get_local_free_port)
{
    ASSERT_GT(cat_socket_get_local_free_port(), 0);
}

TEST(cat_socket, sockaddr_af_name)
{
    ASSERT_STREQ("UNSPEC", cat_sockaddr_af_get_name(AF_UNSPEC));
    ASSERT_STREQ("INET", cat_sockaddr_af_get_name(AF_INET));
    ASSERT_STREQ("INET6", cat_sockaddr_af_get_name(AF_INET6));
    ASSERT_STREQ("LOCAL", cat_sockaddr_af_get_name(AF_LOCAL));
    ASSERT_STREQ("UNKNOWN", cat_sockaddr_af_get_name(-1));
}

TEST(cat_socket, sockaddr_get_address_ip)
{
    cat_socket_t socket;
    const cat_sockaddr_info_t *info;
    char buffer[CAT_SOCKET_IP_BUFFER_SIZE];
    size_t buffer_size = CAT_SOCKET_IP_BUFFER_SIZE;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV4), 0));
    /* info will be free in cat_socket_close callback */
    info = cat_socket_getname_fast(&socket, cat_false);
    ASSERT_NE(nullptr, info);

    ASSERT_TRUE(cat_sockaddr_get_address(&info->address.common, info->length, buffer, &buffer_size));
    ASSERT_STREQ(TEST_LISTEN_IPV4, buffer);
    ASSERT_EQ(CAT_STRLEN(TEST_LISTEN_IPV4), buffer_size);
}

TEST(cat_socket, sockaddr_get_address_ip4)
{
    cat_socket_t socket;
    const cat_sockaddr_info_t *info;
    char buffer[CAT_SOCKET_IP_BUFFER_SIZE];
    size_t buffer_size = CAT_SOCKET_IP_BUFFER_SIZE;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP4));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV4), 0));
    /* info will be free in cat_socket_close callback */
    info = cat_socket_getname_fast(&socket, cat_false);
    ASSERT_NE(nullptr, info);

    ASSERT_TRUE(cat_sockaddr_get_address(&info->address.common, info->length, buffer, &buffer_size));
    ASSERT_STREQ(TEST_LISTEN_IPV4, buffer);
    ASSERT_EQ(CAT_STRLEN(TEST_LISTEN_IPV4), buffer_size);
}

TEST(cat_socket, sockaddr_get_address_ip6)
{
    cat_socket_t socket;
    const cat_sockaddr_info_t *info;
    char buffer[CAT_SOCKET_IP_BUFFER_SIZE];
    size_t buffer_size = CAT_SOCKET_IP_BUFFER_SIZE;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP6));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV6), 0));
    /* info will be free in cat_socket_close callback */
    info = cat_socket_getname_fast(&socket, cat_false);
    ASSERT_NE(nullptr, info);

    ASSERT_TRUE(cat_sockaddr_get_address(&info->address.common, info->length, buffer, &buffer_size));
    ASSERT_STREQ(TEST_LISTEN_IPV6, buffer);
    ASSERT_EQ(CAT_STRLEN(TEST_LISTEN_IPV6), buffer_size);
}

TEST(cat_socket, sockaddr_get_address_pipe)
{
    cat_socket_t socket;
    const cat_sockaddr_info_t *info;
    char buffer[CAT_SOCKADDR_MAX_PATH];
    size_t buffer_size = CAT_SOCKADDR_MAX_PATH;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_PIPE));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_PIPE_PATH), 0));
    DEFER(unlink(TEST_PIPE_PATH));
    /* info will be free in cat_socket_close callback */
    info = cat_socket_getname_fast(&socket, cat_false);
    ASSERT_NE(nullptr, info);

    ASSERT_TRUE(cat_sockaddr_get_address(&info->address.common, info->length, buffer, &buffer_size));
    ASSERT_STREQ(TEST_PIPE_PATH, buffer);
    ASSERT_EQ(CAT_STRLEN(TEST_PIPE_PATH), buffer_size);
}

TEST(cat_socket, sockaddr_get_address_failed)
{
    cat_sockaddr_info_t info;
    char buffer[1];
    size_t buffer_size;

    info.address.common.sa_family = (cat_sa_family_t) -1;
    buffer_size = sizeof(buffer);
    ASSERT_FALSE(cat_sockaddr_get_address(&info.address.common, sizeof(info.address.common.sa_family), buffer, &buffer_size));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EAFNOSUPPORT);

    info.address.common.sa_family = AF_INET;
    info.length = sizeof(info.address.in);
    ASSERT_TRUE(cat_sockaddr_getbyname(&info.address.common, &info.length, CAT_STRL("127.0.0.1"), 80));
    ASSERT_LE(info.length, CAT_SOCKET_IPV4_BUFFER_SIZE);
    buffer_size = sizeof(buffer);
    ASSERT_FALSE(cat_sockaddr_get_address(&info.address.common, info.length, buffer, &buffer_size));
    ASSERT_EQ(cat_get_last_error_code(), CAT_ENOSPC);
    ASSERT_GE(buffer_size, CAT_STRLEN("127.0.0.1") + 1);

    info.address.common.sa_family = AF_INET6;
    info.length = sizeof(info.address.in6);
    ASSERT_TRUE(cat_sockaddr_getbyname(&info.address.common, &info.length, CAT_STRL("::1"), 80));
    ASSERT_LE(info.length, CAT_SOCKET_IPV6_BUFFER_SIZE);
    buffer_size = sizeof(buffer);
    ASSERT_FALSE(cat_sockaddr_get_address(&info.address.common, info.length, buffer, &buffer_size));
    ASSERT_EQ(cat_get_last_error_code(), CAT_ENOSPC);
    ASSERT_GE(buffer_size, CAT_STRLEN("::1") + 1);

    info.address.common.sa_family = AF_LOCAL;
    info.length = sizeof(info.address.local);
    ASSERT_TRUE(cat_sockaddr_getbyname(&info.address.common, &info.length, CAT_STRL("/path/to/foo/bar"), 0));
    ASSERT_GT(info.length, CAT_STRLEN("/path/to/foo/bar"));
    ASSERT_LE(info.length, CAT_SOCKADDR_MAX_PATH);
    buffer_size = sizeof(buffer);
    ASSERT_FALSE(cat_sockaddr_get_address(&info.address.common, info.length, buffer, &buffer_size));
    ASSERT_EQ(cat_get_last_error_code(), CAT_ENOSPC);
    ASSERT_EQ(buffer_size, CAT_STRLEN("/path/to/foo/bar") + 1);
}

TEST(cat_socket, sockaddr_get_port_ip)
{
    cat_socket_t socket;
    const cat_sockaddr_info_t *info;
    int port;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV4), 0));
    /* info will be free in cat_socket_close callback */
    info = cat_socket_getname_fast(&socket, cat_false);
    ASSERT_NE(nullptr, info);

    port = cat_sockaddr_get_port(&info->address.common);
    ASSERT_GT(port, 0);
}

TEST(cat_socket, sockaddr_get_port_ip4)
{
    cat_socket_t socket;
    const cat_sockaddr_info_t *info;
    int port;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP4));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV4), 0));
    /* info will be free in cat_socket_close callback */
    info = cat_socket_getname_fast(&socket, cat_false);
    ASSERT_NE(nullptr, info);

    port = cat_sockaddr_get_port(&info->address.common);
    ASSERT_GT(port, 0);
}

TEST(cat_socket, sockaddr_get_port_ip6)
{
    cat_socket_t socket;
    const cat_sockaddr_info_t *info;
    int port;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP6));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV6), 0));
    /* info will be free in cat_socket_close callback */
    info = cat_socket_getname_fast(&socket, cat_false);
    ASSERT_NE(nullptr, info);

    port = cat_sockaddr_get_port(&info->address.common);
    ASSERT_GT(port, 0);
}

TEST(cat_socket, sockaddr_get_port_pipe)
{
    cat_socket_t socket;
    const cat_sockaddr_info_t *info;
    int port;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_PIPE));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_PIPE_PATH), 0));
    DEFER(unlink(TEST_PIPE_PATH));
    /* info will be free in cat_socket_close callback */
    info = cat_socket_getname_fast(&socket, cat_false);
    ASSERT_NE(nullptr, info);

    port = cat_sockaddr_get_port(&info->address.common);
    ASSERT_EQ(port, 0);
}

TEST(cat_socket, sockaddr_get_port_failed)
{
    cat_sockaddr_t address = { 0 };
    int port;

    address.sa_family = (cat_sa_family_t) -1;
    port = cat_sockaddr_get_port(&address);
    ASSERT_NE(port, 0);
    ASSERT_EQ(cat_get_last_error_code(), CAT_EAFNOSUPPORT);
}

TEST(cat_socket, sockaddr_set_port_ip4)
{
    cat_socket_t socket;
    const cat_sockaddr_info_t *info;
    int actual_port;
    int expect_port;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP4));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV4), 0));
    /* info will be free in cat_socket_close callback */
    info = cat_socket_getname_fast(&socket, cat_false);
    ASSERT_NE(nullptr, info);
    expect_port = cat_socket_get_local_free_port();
    ASSERT_TRUE(cat_sockaddr_set_port((cat_sockaddr_t *) &info->address.common, expect_port));
    actual_port = cat_sockaddr_get_port(&info->address.common);
    ASSERT_EQ(expect_port, actual_port);
}

TEST(cat_socket, sockaddr_set_port_ip6)
{
    cat_socket_t socket;
    const cat_sockaddr_info_t *info;
    int actual_port;
    int expect_port;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP6));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV6), 0));
    /* info will be free in cat_socket_close callback */
    info = cat_socket_getname_fast(&socket, cat_false);
    ASSERT_NE(nullptr, info);
    expect_port = cat_socket_get_local_free_port();
    ASSERT_TRUE(cat_sockaddr_set_port((cat_sockaddr_t *) &info->address.common, expect_port));
    actual_port = cat_sockaddr_get_port(&info->address.common);
    ASSERT_EQ(expect_port, actual_port);
}

TEST(cat_socket, sockaddr_set_port_error)
{
    cat_sockaddr_t address;
    address.sa_family = AF_UNSPEC;
    ASSERT_FALSE(cat_sockaddr_set_port(&address, 0));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);
}

TEST(cat_socket, sockaddr_getbyname)
{
    cat_sockaddr_info_t info;

    info.length = (cat_socklen_t) -1;
    info.address.common.sa_family = AF_LOCAL;
    ASSERT_FALSE(cat_sockaddr_getbyname(&info.address.common, &info.length, CAT_STRL("/path/to/foo/bar"), 0));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);

    info.length =  0;
    info.address.common.sa_family = AF_LOCAL;
    ASSERT_FALSE(cat_sockaddr_getbyname(&info.address.common, &info.length, CAT_STRL("/path/to/foo/bar"), 0));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);

    info.length = sizeof(info.address.local);
    info.address.common.sa_family = AF_LOCAL;
    std::string long_name = get_random_bytes(CAT_SOCKADDR_MAX_PATH + 1);
    ASSERT_FALSE(cat_sockaddr_getbyname(&info.address.common, &info.length, long_name.c_str(), long_name.length(), 0));
    ASSERT_EQ(cat_get_last_error_code(), CAT_ENAMETOOLONG);

    info.length = sizeof(info.address.local) - sizeof(info.address.local.sl_path);
    info.address.common.sa_family = AF_LOCAL;
    ASSERT_FALSE(cat_sockaddr_getbyname(&info.address.common, &info.length, CAT_STRL("/path/to/foo/bar"), 0));
    ASSERT_EQ(cat_get_last_error_code(), CAT_ENOSPC);
    ASSERT_EQ(info.length, offsetof(cat_sockaddr_local_t, sl_path) + CAT_STRLEN("/path/to/foo/bar") + 1);

    info.length = sizeof(info.address.in) - sizeof(info.address.in.sin_addr);
    info.address.common.sa_family = AF_INET;
    ASSERT_FALSE(cat_sockaddr_getbyname(&info.address.common, &info.length, CAT_STRL("127.0.0.1"), 80));
    ASSERT_EQ(cat_get_last_error_code(), CAT_ENOSPC);
    ASSERT_EQ(info.length, sizeof(info.address.in));

    info.length = sizeof(info.address.in6) - sizeof(info.address.in6.sin6_addr);
    info.address.common.sa_family = AF_INET6;
    ASSERT_FALSE(cat_sockaddr_getbyname(&info.address.common, &info.length, CAT_STRL("::1"), 80));
    ASSERT_EQ(cat_get_last_error_code(), CAT_ENOSPC);
    ASSERT_EQ(info.length, sizeof(info.address.in6));

    info.length = sizeof(info.address.common.sa_family);
    info.address.common.sa_family = (cat_sa_family_t) -1;
    ASSERT_FALSE(cat_sockaddr_getbyname(&info.address.common, &info.length, CAT_STRL("0.0.0.0"), 80));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EAFNOSUPPORT);
    ASSERT_EQ(info.length, 0);
}

TEST(cat_socket, sockaddr_to_name)
{
    cat_socket_t socket;
    const cat_sockaddr_info_t *info;
    char name[CAT_SOCKET_IP_BUFFER_SIZE];
    size_t name_length = CAT_SOCKET_IP_BUFFER_SIZE;
    int port;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP4));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV4), 0));
    /* info will be free in cat_socket_close callback */
    info = cat_socket_getname_fast(&socket, cat_false);
    ASSERT_TRUE(cat_sockaddr_to_name(&info->address.common, info->length, name, &name_length, &port));
    ASSERT_STREQ(TEST_LISTEN_IPV4, name);
    ASSERT_EQ(CAT_STRLEN(TEST_LISTEN_IPV4), name_length);
    ASSERT_GT(port, 0);
}

TEST(cat_socket, sockaddr_to_name_address_length_eq_zero)
{
    cat_socket_t socket;
    const cat_sockaddr_info_t *info;
    char name[CAT_SOCKET_IP_BUFFER_SIZE];
    size_t name_length = CAT_SOCKET_IP_BUFFER_SIZE;
    int port;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP4));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV4), 0));
    /* info will be free in cat_socket_close callback */
    info = cat_socket_getname_fast(&socket, cat_false);
    ASSERT_TRUE(cat_sockaddr_to_name(&info->address.common, 0, name, &name_length, &port));
    ASSERT_STREQ("", name);
    ASSERT_EQ(0, name_length);
    ASSERT_EQ(port, 0);
}

TEST(cat_socket, sockaddr_copy)
{
    cat_socket_t socket;
    const cat_sockaddr_info_t *from;
    cat_sockaddr_info_t to = { };

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP4));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV4), 0));
    /* from will be free in cat_socket_close callback */
    from = cat_socket_getname_fast(&socket, cat_false);
    to.length = from->length;
    ASSERT_EQ(0, cat_sockaddr_copy(&to.address.common, &to.length, &from->address.common, from->length));
}

TEST(cat_socket, sockaddr_copy_to_length_eq_zero)
{
    cat_socket_t socket;
    const cat_sockaddr_info_t *from;
    cat_sockaddr_info_t to = { };

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP4));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV4), 0));
    /* from will be free in cat_socket_close callback */
    from = cat_socket_getname_fast(&socket, cat_false);
    ASSERT_EQ(CAT_ENOSPC, cat_sockaddr_copy(&to.address.common, &to.length, &from->address.common, from->length));
    ASSERT_EQ(to.length, from->length);
    to.length = CAT_SOCKADDR_HEADER_LENGTH;
    ASSERT_EQ(cat_sockaddr_copy(&to.address.common, &to.length, &from->address.common, from->length), CAT_ENOSPC);
    ASSERT_EQ(to.address.common.sa_family, AF_INET);
    ASSERT_EQ(to.length, from->length);
    ASSERT_EQ(cat_sockaddr_copy(&to.address.common, &to.length, &from->address.common, from->length), 0);
    ASSERT_EQ(memcmp(&to.address, &from->address, from->length), 0);
    to.length = static_cast<cat_socklen_t>(-1);
    ASSERT_FALSE(cat_socket_getsockname(&socket, &to.address.common, &to.length));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);
    to.length = sizeof(to.address);
    ASSERT_TRUE(cat_socket_getsockname(&socket, &to.address.common, &to.length));
    ASSERT_EQ(to.length, from->length);
}

TEST(cat_socket, sockaddr_check_ip4)
{
    cat_socket_t socket;
    const cat_sockaddr_info_t *info;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP4));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV4), 0));
    /* info will be free in cat_socket_close callback */
    info = cat_socket_getname_fast(&socket, cat_false);
    ASSERT_FALSE(cat_sockaddr_check(&info->address.common, sizeof(cat_sockaddr_in_t) - 1));
    ASSERT_EQ(CAT_EINVAL, cat_get_last_error_code());
    ASSERT_TRUE(cat_sockaddr_check(&info->address.common, sizeof(cat_sockaddr_in_t)));
}

TEST(cat_socket, sockaddr_check_ip6)
{
    cat_socket_t socket;
    const cat_sockaddr_info_t *info;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP6));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV6), 0));
    /* info will be free in cat_socket_close callback */
    info = cat_socket_getname_fast(&socket, cat_false);
    ASSERT_FALSE(cat_sockaddr_check(&info->address.common, sizeof(cat_sockaddr_in6_t) - 1));
    ASSERT_EQ(CAT_EINVAL, cat_get_last_error_code());
    ASSERT_TRUE(cat_sockaddr_check(&info->address.common, sizeof(cat_sockaddr_in6_t)));
}

TEST(cat_socket, sockaddr_check_unknown)
{
    cat_sockaddr_t address;

    address.sa_family = AF_UNSPEC;
    ASSERT_FALSE(cat_sockaddr_check(&address, sizeof(address.sa_family)));
    ASSERT_EQ(CAT_EAFNOSUPPORT, cat_get_last_error_code());

    address.sa_family = AF_INET6;
    ASSERT_EQ(cat_sockaddr_check_silent(&address, sizeof(address.sa_family)), CAT_EINVAL);
    address.sa_family = AF_UNSPEC;
    ASSERT_EQ(cat_sockaddr_check_silent(&address, sizeof(address.sa_family)), CAT_EAFNOSUPPORT);
}

TEST(cat_socket, sockaddr_check_pipe_error)
{
    cat_socket_t socket;
    const cat_sockaddr_info_t *info;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_PIPE));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_PIPE_PATH), 0));
    DEFER(unlink(TEST_PIPE_PATH));
    /* info will be free in cat_socket_close callback */
    info = cat_socket_getname_fast(&socket, cat_false);
    ASSERT_FALSE(cat_sockaddr_check(&info->address.common, 0));
    ASSERT_EQ(CAT_EINVAL, cat_get_last_error_code());
    ASSERT_TRUE(cat_sockaddr_check(&info->address.common, info->length));
}

TEST(cat_socket, init)
{
    cat_socket_t socket;
    cat_socket_init(&socket);
    ASSERT_EQ(CAT_SOCKET_TYPE_ANY, cat_socket_get_type(&socket));
    ASSERT_EQ(nullptr, socket.internal);
}

TEST(cat_socket, do_something_when_unavailable)
{
    cat_socket_t socket;
    cat_socket_init(&socket);
    ASSERT_FALSE(cat_socket_connect_to(&socket, CAT_STRL("127.0.0.1"), 80));
    ASSERT_EQ(CAT_EMISUSE, cat_get_last_error_code());

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP));
    cat_socket_close(&socket);
    ASSERT_FALSE(cat_socket_connect_to(&socket, CAT_STRL("127.0.0.1"), 80));
    ASSERT_EQ(CAT_EBADF, cat_get_last_error_code());

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP));
    DEFER(cat_socket_close(&socket));
    cat_coroutine_t *coroutine = co([&] {
        ASSERT_FALSE(cat_socket_connect_to(&socket, CAT_STRL("127.0.0.1"), 80));
    });
    cat_coroutine_resume(coroutine, nullptr, nullptr);
    // re-call after unrecoverable error
    ASSERT_FALSE(cat_socket_connect_to(&socket, CAT_STRL("127.0.0.1"), 0));
    ASSERT_EQ(CAT_EBADF, cat_get_last_error_code());
}

TEST(cat_socket, create_tcp)
{
    cat_socket_t socket;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP));
    DEFER(cat_socket_close(&socket));
}

TEST(cat_socket, create_udp)
{
    cat_socket_t socket;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_UDP));
    DEFER(cat_socket_close(&socket));
}

TEST(cat_socket, type_name)
{
    ASSERT_STREQ("TCP", cat_socket_type_get_name(CAT_SOCKET_TYPE_TCP));
    ASSERT_STREQ("TCP4", cat_socket_type_get_name(CAT_SOCKET_TYPE_TCP4));
    ASSERT_STREQ("TCP6", cat_socket_type_get_name(CAT_SOCKET_TYPE_TCP6));

    ASSERT_STREQ("UDP", cat_socket_type_get_name(CAT_SOCKET_TYPE_UDP));
    ASSERT_STREQ("UDP4", cat_socket_type_get_name(CAT_SOCKET_TYPE_UDP4));
    ASSERT_STREQ("UDP6", cat_socket_type_get_name(CAT_SOCKET_TYPE_UDP6));

    ASSERT_STREQ("PIPE", cat_socket_type_get_name(CAT_SOCKET_TYPE_PIPE));
    ASSERT_STREQ("TTY", cat_socket_type_get_name(CAT_SOCKET_TYPE_TTY));
#ifdef CAT_OS_UNIX_LIKE
    ASSERT_STREQ("UDG", cat_socket_type_get_name(CAT_SOCKET_TYPE_UDG));
#endif
}

TEST(cat_socket, get_type_name)
{
    cat_socket_t socket;
    {
        ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP4));
        DEFER(cat_socket_close(&socket));
        ASSERT_STREQ("TCP4", cat_socket_get_type_name(&socket));
        ASSERT_STREQ("TCP", cat_socket_get_simple_type_name(&socket));
    }
    {
        ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_UDP4));
        DEFER(cat_socket_close(&socket));
        ASSERT_STREQ("UDP4", cat_socket_get_type_name(&socket));
        ASSERT_STREQ("UDP", cat_socket_get_simple_type_name(&socket));
    }
}

TEST(cat_socket, get_fd_fast)
{
    cat_socket_t socket;
    const cat_sockaddr_info_t *info;
    cat_socket_fd_t fd;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP4));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV4), 0));
    /* info will be free in cat_socket_close callback */
    info = cat_socket_getname_fast(&socket, cat_false);
    ASSERT_NE(nullptr, info);
    fd = cat_socket_get_fd_fast(&socket);
    ASSERT_GE((cat_os_fd_t) fd, 0);
}

TEST(cat_socket, get_fd)
{
    cat_socket_t socket;
    const cat_sockaddr_info_t *info;
    cat_socket_fd_t fd;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP4));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV4), 0));
    /* info will be free in cat_socket_close callback */
    info = cat_socket_getname_fast(&socket, cat_false);
    ASSERT_NE(nullptr, info);
    fd = cat_socket_get_fd(&socket);
    ASSERT_GE((cat_os_fd_t) fd, 0);
}

TEST(cat_socket, bind)
{
    cat_socket_t socket;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP4));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV4), 0));
}

TEST(cat_socket, bind_ex_ip4)
{
    cat_socket_t socket;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP4));
    DEFER(cat_socket_close(&socket));
    cat_socket_bind_flags_t flags = CAT_SOCKET_BIND_FLAG_REUSEADDR;
#ifndef CAT_OS_WIN
    // windows does not support reuseport
    flags |= CAT_SOCKET_BIND_FLAG_REUSEPORT;
#endif
    ASSERT_TRUE(cat_socket_bind_to_ex(&socket,
        CAT_STRL(TEST_LISTEN_IPV4),
        0,
        flags)
    );
}

TEST(cat_socket, bind_ex_ip6)
{
    cat_socket_t socket;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP6));
    DEFER(cat_socket_close(&socket));
    cat_socket_bind_flags_t flags = CAT_SOCKET_BIND_FLAG_IPV6ONLY | CAT_SOCKET_BIND_FLAG_REUSEADDR;
#ifndef CAT_OS_WIN
    // windows does not support reuseport
    flags |= CAT_SOCKET_BIND_FLAG_REUSEPORT;
#endif
    ASSERT_TRUE(cat_socket_bind_to_ex(&socket,
        CAT_STRL(TEST_LISTEN_IPV6),
        0,
        flags)
    );
}

TEST(cat_socket, getsockname_fast)
{
    cat_socket_t socket;
    const cat_sockaddr_info_t *info;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV4), 0));
    /* info will be free in cat_socket_close callback */
    info = cat_socket_getsockname_fast(&socket);
    ASSERT_NE(nullptr, info);
}

TEST(cat_socket, getpeername)
{
    cat_socket_t socket;
    cat_sockaddr_info_t info;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV4), 0));
    info.length = sizeof(info.address);
    ASSERT_FALSE(cat_socket_getpeername(&socket, &info.address.common, &info.length));
}

TEST(cat_socket, getpeername_fast)
{
    cat_socket_t socket;
    const cat_sockaddr_info_t *info;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV4), 0));
    /* info will be free in cat_socket_close callback */
    info = cat_socket_getpeername_fast(&socket);
    ASSERT_EQ(nullptr, info);
}

TEST(cat_socket, is_available)
{
    cat_socket_t socket;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP));
    DEFER(cat_socket_is_available(&socket) && cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_is_available(&socket));
    ASSERT_TRUE(cat_socket_close(&socket));
    ASSERT_FALSE(cat_socket_is_available(&socket));
}

TEST(cat_socket, is_open)
{
    cat_socket_t socket;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP));
    DEFER(cat_socket_close(&socket));
    ASSERT_FALSE(cat_socket_is_open(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV4), 0));
    ASSERT_TRUE(cat_socket_is_open(&socket));
}

TEST(cat_socket, is_established)
{
    cat_socket_t socket;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP));
    DEFER(cat_socket_close(&socket));
    ASSERT_FALSE(cat_socket_is_established(&socket));
}

TEST(cat_socket, is_server)
{
    cat_socket_t socket;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP));
    DEFER(cat_socket_close(&socket));
    ASSERT_FALSE(cat_socket_is_server(&socket));
}

TEST(cat_socket, is_client)
{
    cat_socket_t socket;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP));
    DEFER(cat_socket_close(&socket));
    ASSERT_FALSE(cat_socket_is_client(&socket));
}

TEST(cat_socket, check_liveness)
{
    TEST_REQUIRE(echo_tcp_server != nullptr, cat_socket, echo_tcp_server);
    cat_socket_t socket;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP));
    DEFER(cat_socket_close(&socket));
    ASSERT_FALSE(cat_socket_check_liveness(&socket));
    ASSERT_NE(cat_socket_get_connection_error(&socket), 0);
    ASSERT_TRUE(cat_socket_connect_to(&socket, echo_tcp_server_ip, echo_tcp_server_ip_length, echo_tcp_server_port));
    ASSERT_TRUE(cat_socket_check_liveness(&socket));
    ASSERT_EQ(cat_socket_get_connection_error(&socket), 0);
    ASSERT_TRUE(cat_socket_send(&socket, CAT_STRL("RESET")));
    ASSERT_EQ(cat_poll_one(cat_socket_get_fd_fast(&socket), POLLIN, nullptr, TEST_IO_TIMEOUT), CAT_RET_OK);
    ASSERT_FALSE(cat_socket_check_liveness(&socket));
    ASSERT_EQ(cat_socket_get_connection_error(&socket), CAT_ECONNRESET);
}

TEST(cat_socket, is_eof_error)
{
    ASSERT_FALSE(cat_socket_is_eof_error(CAT_ETIMEDOUT));
    ASSERT_FALSE(cat_socket_is_eof_error(CAT_ECANCELED));
    ASSERT_TRUE(cat_socket_is_eof_error(CAT_EIO));
}

TEST(cat_socket, io_state_name)
{
    ASSERT_STREQ("read", cat_socket_io_state_name(CAT_SOCKET_IO_FLAG_READ));
    ASSERT_STREQ("connect", cat_socket_io_state_name(CAT_SOCKET_IO_FLAG_CONNECT));
    ASSERT_STREQ("accept", cat_socket_io_state_name(CAT_SOCKET_IO_FLAG_ACCEPT));
    ASSERT_STREQ("write", cat_socket_io_state_name(CAT_SOCKET_IO_FLAG_WRITE));
    ASSERT_STREQ("read or write", cat_socket_io_state_name(CAT_SOCKET_IO_FLAG_RDWR));
    ASSERT_STREQ("bind", cat_socket_io_state_name(CAT_SOCKET_IO_FLAG_BIND));
    ASSERT_STREQ("idle", cat_socket_io_state_name(CAT_SOCKET_IO_FLAG_NONE));
}

TEST(cat_socket, io_state_naming)
{
    ASSERT_STREQ("reading", cat_socket_io_state_naming(CAT_SOCKET_IO_FLAG_READ));
    ASSERT_STREQ("connecting", cat_socket_io_state_naming(CAT_SOCKET_IO_FLAG_CONNECT));
    ASSERT_STREQ("accepting", cat_socket_io_state_naming(CAT_SOCKET_IO_FLAG_ACCEPT));
    ASSERT_STREQ("writing", cat_socket_io_state_naming(CAT_SOCKET_IO_FLAG_WRITE));
    ASSERT_STREQ("reading and writing", cat_socket_io_state_naming(CAT_SOCKET_IO_FLAG_RDWR));
    ASSERT_STREQ("binding", cat_socket_io_state_naming(CAT_SOCKET_IO_FLAG_BIND));
    ASSERT_STREQ("idle", cat_socket_io_state_naming(CAT_SOCKET_IO_FLAG_NONE));
}

TEST(cat_socket, get_io_state)
{
    cat_socket_t socket;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP));
    DEFER(cat_socket_close(&socket));
    ASSERT_EQ(CAT_SOCKET_IO_FLAG_NONE, cat_socket_get_io_state(&socket));
}

TEST(cat_socket, get_io_state_name)
{
    cat_socket_t socket;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP));
    DEFER(cat_socket_close(&socket));
    ASSERT_STREQ("idle", cat_socket_get_io_state_name(&socket));
}

TEST(cat_socket, get_io_state_naming)
{
    cat_socket_t socket;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP));
    DEFER(cat_socket_close(&socket));
    ASSERT_STREQ("idle", cat_socket_get_io_state_naming(&socket));
}

TEST(cat_socket, get_role_name)
{
    TEST_REQUIRE(echo_tcp_server != nullptr, cat_socket, echo_tcp_server);
    cat_socket_t socket;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP));
    DEFER(cat_socket_close(&socket));
    ASSERT_STREQ(cat_socket_get_role_name(&socket), "unknown");
    ASSERT_TRUE(cat_socket_connect_to(&socket, echo_tcp_server_ip, echo_tcp_server_ip_length, echo_tcp_server_port));
    ASSERT_STREQ(cat_socket_get_role_name(&socket), "client");
}

TEST(cat_socket, buffer_size)
{
    cat_socket_t socket;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP));
    DEFER(cat_socket_close(&socket));

    ASSERT_EQ(cat_socket_get_recv_buffer_size(&socket), -1);
    ASSERT_EQ(cat_socket_get_send_buffer_size(&socket), -1);

    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL(TEST_LISTEN_IPV4), 0));

    /* get/set/align-memory/clear-cache/get/get-cache */
    ASSERT_GT(cat_socket_get_recv_buffer_size(&socket), 0);
    ASSERT_TRUE(cat_socket_set_recv_buffer_size(&socket, 0));
    ASSERT_GE(cat_socket_get_recv_buffer_size(&socket), (int) cat_getpagesize());
    ASSERT_LE(cat_socket_get_recv_buffer_size(&socket), (int) (cat_getpagesize() * 2));
    /* send buffer again */
    ASSERT_GT(cat_socket_get_send_buffer_size(&socket), 0);
    ASSERT_TRUE(cat_socket_set_send_buffer_size(&socket, 0));
    ASSERT_GE(cat_socket_get_send_buffer_size(&socket), (int) cat_getpagesize());
    ASSERT_LE(cat_socket_get_send_buffer_size(&socket), (int) (cat_getpagesize() * 2));
}

#ifndef CAT_OS_WIN
#define TEST_EFDCLOSED CAT_EBADF
#else
#define TEST_EFDCLOSED CAT_ENOTSOCK
#endif


#ifdef CAT_OS_UNIX_LIKE

/* uv__cloexec() is the fallback that libuv uses when it cannot create a descriptor with
 * SOCK_CLOEXEC or O_CLOEXEC in one call, and it must both set and clear FD_CLOEXEC */

TEST(cat_socket, cloexec_sets_and_clears_close_on_exec)
{
    cat_os_fd_t fds[2];
    ASSERT_TRUE(cat_pipe(fds, CAT_PIPE_FLAG_NONBLOCK, CAT_PIPE_FLAG_NONBLOCK));
    DEFER(cat_fs_close(fds[0]));
    DEFER(cat_fs_close(fds[1]));

    const int before = fcntl(fds[0], F_GETFD);
    ASSERT_NE(before, -1);

    /* set */
    ASSERT_EQ(uv__cloexec(fds[0], 1), 0);
    ASSERT_NE(fcntl(fds[0], F_GETFD) & FD_CLOEXEC, 0);

    /* clear */
    ASSERT_EQ(uv__cloexec(fds[0], 0), 0);
    ASSERT_EQ(fcntl(fds[0], F_GETFD) & FD_CLOEXEC, 0);

    /* the other end is untouched */
    ASSERT_EQ(fcntl(fds[1], F_GETFD) & FD_CLOEXEC, before & FD_CLOEXEC);

    /* a descriptor that is already closed reports the failure */
    ASSERT_EQ(cat_fs_close(fds[1]), 0);
    ASSERT_EQ(uv__cloexec(fds[1], 1), CAT_EBADF);
}

#endif /* CAT_OS_UNIX_LIKE */

TEST(cat_socket, set_tcp_nodelay)
{
    TEST_REQUIRE(echo_tcp_server != nullptr, cat_socket, echo_tcp_server);
    cat_socket_t socket;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP));
    DEFER(cat_socket_close(&socket));
    ASSERT_TRUE(cat_socket_get_tcp_nodelay(&socket)); // default is true
    ASSERT_TRUE(cat_socket_set_tcp_nodelay(&socket, cat_true));
    ASSERT_TRUE(cat_socket_get_tcp_nodelay(&socket));
    ASSERT_TRUE(cat_socket_connect_to(&socket, echo_tcp_server_ip, echo_tcp_server_ip_length, echo_tcp_server_port));
    ASSERT_TRUE(cat_socket_get_tcp_nodelay(&socket));
    ASSERT_EQ(socket.internal->u.tcp.flags & UV_HANDLE_TCP_NODELAY, UV_HANDLE_TCP_NODELAY);
    ASSERT_TRUE(cat_socket_set_tcp_nodelay(&socket, cat_true));
    ASSERT_TRUE(cat_socket_get_tcp_nodelay(&socket));
    ASSERT_EQ(socket.internal->u.tcp.flags & UV_HANDLE_TCP_NODELAY, UV_HANDLE_TCP_NODELAY);
    ASSERT_TRUE(cat_socket_set_tcp_nodelay(&socket, cat_false));
    ASSERT_FALSE(cat_socket_get_tcp_nodelay(&socket));
    ASSERT_EQ(socket.internal->u.tcp.flags & UV_HANDLE_TCP_NODELAY, 0);
    ASSERT_TRUE(cat_socket_set_tcp_nodelay(&socket, cat_true));
    ASSERT_TRUE(cat_socket_get_tcp_nodelay(&socket));
    ASSERT_EQ(socket.internal->u.tcp.flags & UV_HANDLE_TCP_NODELAY, UV_HANDLE_TCP_NODELAY);
    ASSERT_TRUE(cat_socket_set_tcp_nodelay(&socket, cat_false));
    ASSERT_FALSE(cat_socket_get_tcp_nodelay(&socket));
    ASSERT_EQ(socket.internal->u.tcp.flags & UV_HANDLE_TCP_NODELAY, 0);
#ifndef CAT_OS_WIN
    close(cat_socket_get_fd(&socket));
#else
    closesocket(cat_socket_get_fd(&socket));
#endif
    ASSERT_FALSE(cat_socket_set_tcp_nodelay(&socket, cat_true));
    ASSERT_EQ(cat_get_last_error_code(), TEST_EFDCLOSED);
}

TEST(cat_socket, set_tcp_keepalive)
{
    TEST_REQUIRE(echo_tcp_server != nullptr, cat_socket, echo_tcp_server);
    cat_socket_t socket;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP));
    DEFER(cat_socket_close(&socket));
    ASSERT_FALSE(cat_socket_get_tcp_keepalive(&socket));
    ASSERT_EQ(cat_socket_get_tcp_keepalive_delay(&socket), 0);
    ASSERT_TRUE(cat_socket_set_tcp_keepalive(&socket, cat_true, 1));
    ASSERT_TRUE(cat_socket_get_tcp_keepalive(&socket));
    ASSERT_EQ(cat_socket_get_tcp_keepalive_delay(&socket), 1);
    ASSERT_TRUE(cat_socket_connect_to(&socket, echo_tcp_server_ip, echo_tcp_server_ip_length, echo_tcp_server_port));
    ASSERT_TRUE(cat_socket_get_tcp_keepalive(&socket));
    ASSERT_EQ(cat_socket_get_tcp_keepalive_delay(&socket), 1);
    ASSERT_EQ(socket.internal->u.tcp.flags & UV_HANDLE_TCP_KEEPALIVE, UV_HANDLE_TCP_KEEPALIVE);
    ASSERT_TRUE(cat_socket_set_tcp_keepalive(&socket, cat_true, 0));
    ASSERT_TRUE(cat_socket_get_tcp_keepalive(&socket));
    ASSERT_EQ(cat_socket_get_tcp_keepalive_delay(&socket), CAT_SOCKET_G(options.tcp_keepalive_delay));
    ASSERT_EQ(socket.internal->u.tcp.flags & UV_HANDLE_TCP_KEEPALIVE, UV_HANDLE_TCP_KEEPALIVE);
    ASSERT_TRUE(cat_socket_set_tcp_keepalive(&socket, cat_false, 0));
    ASSERT_FALSE(cat_socket_get_tcp_keepalive(&socket));
    ASSERT_EQ(cat_socket_get_tcp_keepalive_delay(&socket), 0);
    ASSERT_EQ(socket.internal->u.tcp.flags & UV_HANDLE_TCP_KEEPALIVE, 0);
    ASSERT_TRUE(cat_socket_set_tcp_keepalive(&socket, cat_true, 30));
    ASSERT_TRUE(cat_socket_get_tcp_keepalive(&socket));
    ASSERT_EQ(cat_socket_get_tcp_keepalive_delay(&socket), 30);
    ASSERT_EQ(socket.internal->u.tcp.flags & UV_HANDLE_TCP_KEEPALIVE, UV_HANDLE_TCP_KEEPALIVE);
    ASSERT_TRUE(cat_socket_set_tcp_keepalive(&socket, cat_false, 0));
    ASSERT_FALSE(cat_socket_get_tcp_keepalive(&socket));
    ASSERT_EQ(cat_socket_get_tcp_keepalive_delay(&socket), 0);
    ASSERT_EQ(socket.internal->u.tcp.flags & UV_HANDLE_TCP_KEEPALIVE, 0);
#ifndef CAT_OS_WIN
    close(cat_socket_get_fd(&socket));
#else
    closesocket(cat_socket_get_fd(&socket));
#endif
    ASSERT_FALSE(cat_socket_set_tcp_keepalive(&socket, cat_true, 30));
    ASSERT_EQ(cat_get_last_error_code(), TEST_EFDCLOSED);
    // Unable to detect correct state, because we close it in a hacky way
    // ASSERT_FALSE(cat_socket_get_tcp_keepalive(&socket));
    // ASSERT_EQ(cat_socket_get_tcp_keepalive_delay(&socket), 0);
}

TEST(cat_socket, set_udp_broadcast)
{
    cat_socket_t socket;

    ASSERT_NE(nullptr, cat_socket_create(&socket, CAT_SOCKET_TYPE_UDP));
    DEFER(cat_socket_close(&socket));
    ASSERT_FALSE(cat_socket_get_udp_broadcast(&socket));
    ASSERT_TRUE(cat_socket_set_udp_broadcast(&socket, cat_true));
    ASSERT_TRUE(cat_socket_get_udp_broadcast(&socket));
    ASSERT_TRUE(cat_socket_bind_to(&socket, CAT_STRL("127.0.0.1"), 0));
    auto verify_udp_broadcast_state = [](cat_socket_t *socket, cat_bool_t val) {
#ifdef SO_BROADCAST
#ifdef CAT_OS_WIN
        BOOL on = (BOOL) 0;
        char *on_ptr = (char *) &on;
#else
        int on = 0, *on_ptr = &on;
#endif
        cat_socklen_t len = sizeof(on);
        ASSERT_EQ(getsockopt(cat_socket_get_fd(socket), SOL_SOCKET, SO_BROADCAST, on_ptr, &len), 0);
        ASSERT_EQ(!!on, !!val);
#endif
    };
    verify_udp_broadcast_state(&socket, cat_true);
    ASSERT_TRUE(cat_socket_set_udp_broadcast(&socket, cat_false));
    verify_udp_broadcast_state(&socket, cat_false);
    ASSERT_TRUE(cat_socket_set_udp_broadcast(&socket, cat_true));
    verify_udp_broadcast_state(&socket, cat_true);
}

typedef cat_bool_t (*test_cat_socket_connect_function_t)(cat_socket_t *socket, const cat_sockaddr_t *address, cat_socklen_t address_length);
typedef cat_bool_t (*test_cat_socket_connect_to_function_t)(cat_socket_t *socket, const char *name, size_t name_length, int port);

static cat_bool_t test_cat_socket_try_connect(cat_socket_t *socket, const cat_sockaddr_t *address, cat_socklen_t address_length)
{
    cat_bool_t ret = cat_socket_try_connect(socket, address, address_length);
    EXPECT_TRUE(ret);
    if (!ret) {
        return cat_false;
    }
    cat_ret_t writable = cat_poll_one(cat_socket_get_fd_fast(socket), POLLOUT, NULL, cat_socket_get_write_timeout(socket));
    EXPECT_EQ(writable, CAT_RET_OK);
    if (writable != CAT_RET_OK) {
        return cat_false;
    }
    return cat_true;
}

static cat_bool_t test_cat_socket_try_connect_to(cat_socket_t *socket, const char *name, size_t name_length, int port)
{
    cat_bool_t ret = cat_socket_try_connect_to(socket, name, name_length, port);
    EXPECT_TRUE(ret);
    if (!ret) {
        return cat_false;
    }
    cat_ret_t writable = cat_poll_one(cat_socket_get_fd_fast(socket), POLLOUT, NULL, cat_socket_get_write_timeout(socket));
    EXPECT_EQ(writable, CAT_RET_OK);
    if (writable != CAT_RET_OK) {
        return cat_false;
    }
    return cat_true;
}

typedef ssize_t (*test_cat_socket_read_function_t)(cat_socket_t *socket, char *buffer, size_t size);
typedef ssize_t (*test_cat_socket_recv_function_t)(cat_socket_t *socket, char *buffer, size_t size);
typedef ssize_t (*test_cat_socket_recvfrom_function_t)(cat_socket_t *socket, char *buffer, size_t size, cat_sockaddr_t *address, cat_socklen_t *address_length);
typedef ssize_t (*test_cat_socket_recv_from_function_t)(cat_socket_t *socket, char *buffer, size_t size, char *name, size_t *name_length, int *port);

static ssize_t test_cat_socket_try_recv(cat_socket_t *socket, char *buffer, size_t size)
{
    while (true) {
        ssize_t nread = cat_socket_try_recv(socket, buffer, size);
        if (nread == CAT_EAGAIN) {
            cat_ret_t ret = cat_poll_one(cat_socket_get_fd_fast(socket), POLLIN, NULL, cat_socket_get_read_timeout(socket));
            EXPECT_EQ(ret, CAT_RET_OK);
            if (ret != CAT_RET_OK) {
                return -1;
            }
            continue;
        }
        EXPECT_GE(nread, 0);
        return nread;
    }
}

static ssize_t test_cat_socket_try_recv_all(cat_socket_t *socket, char *buffer, size_t length)
{
    size_t offset = 0;

    while (true) {
        ssize_t nread = cat_socket_try_recv(socket, buffer + offset, length - offset);
        if (nread > 0) {
            offset += nread;
        }
        if (nread == CAT_EAGAIN || (nread >= 0 && offset != length)) {
            cat_ret_t ret = cat_poll_one(cat_socket_get_fd_fast(socket), POLLIN, NULL, cat_socket_get_read_timeout(socket));
            EXPECT_EQ(ret, CAT_RET_OK);
            if (ret != CAT_RET_OK) {
                return -1;
            }
            continue;
        }
        break;
    }

    EXPECT_EQ(offset, length);
    return offset;
}

static ssize_t test_cat_socket_try_recvfrom(cat_socket_t *socket, char *buffer, size_t size, cat_sockaddr_t *address, cat_socklen_t *address_length)
{
    while (true) {
        ssize_t nread = cat_socket_try_recvfrom(socket, buffer, size, address, address_length);
        if (nread == CAT_EAGAIN) {
            cat_ret_t ret = cat_poll_one(cat_socket_get_fd_fast(socket), POLLIN, NULL, cat_socket_get_read_timeout(socket));
            EXPECT_EQ(ret, CAT_RET_OK);
            if (ret != CAT_RET_OK) {
                return -1;
            }
            continue;
        }
        EXPECT_GE(nread, 0);
        return nread;
    }
}

static ssize_t test_cat_socket_try_recv_from(cat_socket_t *socket, char *buffer, size_t size, char *name, size_t *name_length, int *port)
{
    while (true) {
        ssize_t nread = cat_socket_try_recv_from(socket, buffer, size, name, name_length, port);
        if (nread == CAT_EAGAIN) {
            cat_ret_t ret = cat_poll_one(cat_socket_get_fd_fast(socket), POLLIN, NULL, cat_socket_get_read_timeout(socket));
            EXPECT_EQ(ret, CAT_RET_OK);
            if (ret != CAT_RET_OK) {
                return -1;
            }
            continue;
        }
        EXPECT_GE(nread, 0);
        return nread;
    }
}

typedef cat_bool_t (*test_cat_socket_send_function_t)(cat_socket_t *socket, const char *buffer, size_t length);
typedef cat_bool_t (*test_cat_socket_sendto_function_t)(cat_socket_t *socket, const char *buffer, size_t length, const cat_sockaddr_t *address, cat_socklen_t address_length);
typedef cat_bool_t (*test_cat_socket_send_to_function_t)(cat_socket_t *socket, const char *buffer, size_t length, const char *name, size_t name_length, int port);

static cat_bool_t test_cat_socket_try_send_all(cat_socket_t *socket, const char *buffer, size_t length)
{
    size_t offset = 0;

    while (true) {
        ssize_t nwrite = cat_socket_try_send(socket, buffer + offset, length - offset);
        if (nwrite > 0) {
            offset += nwrite;
        }
        if (nwrite == CAT_EAGAIN ||  (nwrite >= 0 && offset != length)) {
            cat_ret_t ret = cat_poll_one(cat_socket_get_fd_fast(socket), POLLOUT, NULL, cat_socket_get_write_timeout(socket));
            EXPECT_EQ(ret, CAT_RET_OK);
            if (ret != CAT_RET_OK) {
                return cat_false;
            }
            continue;
        }
        break;
    }

    EXPECT_EQ(offset, length);
    return offset == length;
}

static cat_bool_t test_cat_socket_try_sendto(cat_socket_t *socket, const char *buffer, size_t length, const cat_sockaddr_t *address, cat_socklen_t address_length)
{
    while (true) {
        ssize_t nwrite = cat_socket_try_sendto(socket, buffer, length, address, address_length);
        if (nwrite == CAT_EAGAIN) {
            cat_ret_t ret = cat_poll_one(cat_socket_get_fd_fast(socket), POLLOUT, NULL, cat_socket_get_write_timeout(socket));
            EXPECT_EQ(ret, CAT_RET_OK);
            if (ret != CAT_RET_OK) {
                return cat_false;
            }
            continue;
        }
        EXPECT_EQ(nwrite, length);
        return nwrite == length;
    }
}

static cat_bool_t test_cat_socket_try_send_to(cat_socket_t *socket, const char *buffer, size_t length, const char *name, size_t name_length, int port)
{
    while (true) {
        ssize_t nwrite = cat_socket_try_send_to(socket, buffer, length, name, name_length, port);
        if (nwrite == CAT_EAGAIN) {
            cat_ret_t ret = cat_poll_one(cat_socket_get_fd_fast(socket), POLLOUT, NULL, cat_socket_get_write_timeout(socket));
            EXPECT_EQ(ret, CAT_RET_OK);
            if (ret != CAT_RET_OK) {
                return cat_false;
            }
            continue;
        }
        EXPECT_EQ(nwrite, length);
        return nwrite == length;
    }
}

typedef struct test_cat_socket_io_functions_s {
    test_cat_socket_connect_function_t connect;
    test_cat_socket_connect_to_function_t connect_to;
    test_cat_socket_read_function_t read;
    test_cat_socket_recv_function_t recv;
    test_cat_socket_send_function_t send;
    test_cat_socket_recvfrom_function_t recvfrom;
    test_cat_socket_sendto_function_t sendto;
    test_cat_socket_recv_from_function_t recv_from;
    test_cat_socket_send_to_function_t send_to;
} test_cat_socket_io_functions_t;

static const test_cat_socket_io_functions_t test_cat_socket_blocking_io_functions = {
    cat_socket_connect, cat_socket_connect_to,
    cat_socket_read, cat_socket_recv, cat_socket_send,
    cat_socket_recvfrom, cat_socket_sendto,
    cat_socket_recv_from, cat_socket_send_to
};

static const test_cat_socket_io_functions_t test_cat_socket_non_blocking_io_functions = {
    test_cat_socket_try_connect, test_cat_socket_try_connect_to,
    test_cat_socket_try_recv_all, test_cat_socket_try_recv, test_cat_socket_try_send_all,
    test_cat_socket_try_recvfrom, test_cat_socket_try_sendto,
    test_cat_socket_try_recv_from, test_cat_socket_try_send_to,
};

static const std::vector<test_cat_socket_io_functions_t> test_cat_socket_io_functions_all = {
    test_cat_socket_blocking_io_functions,
    test_cat_socket_non_blocking_io_functions
};

static const std::vector<test_cat_socket_io_functions_t> test_cat_socket_io_functions_normal = {
    test_cat_socket_blocking_io_functions,
};

#define TEST_IO_FUNCTIONS_START(io_functions_list, io_functions) \
    for (auto io_functions : io_functions_list) {

#define TEST_IO_FUNCTIONS_END() \
    }

/* a datagram reply that did not arrive is asked for again instead of failing the case */
#define TEST_DGRAM_RETRANSMIT_ATTEMPTS  8
#define TEST_DGRAM_REPLY_TIMEOUT        50 /* milliseconds, as everywhere in libcat */

typedef void (*echo_stream_client_test_prepare_function_t)(cat_socket_t *socket, test_cat_socket_io_functions_t io_functions);

static void echo_stream_client_tests(cat_socket_t *echo_client, echo_stream_client_test_prepare_function_t prepare_function, const std::vector<test_cat_socket_io_functions_t> io_functions_list)
{
    TEST_IO_FUNCTIONS_START(io_functions_list, io_functions);
    cat_socket_t _echo_client;
    size_t n;
    ssize_t ret;

    ASSERT_FALSE(echo_client == nullptr && prepare_function == nullptr);
    if (echo_client == nullptr) {
        echo_client = &_echo_client;
        cat_socket_init(echo_client);
    }
    if (prepare_function != nullptr) {
        prepare_function(echo_client, io_functions);
    }
    DEFER({
        if (echo_client == &_echo_client && cat_socket_is_available(echo_client)) {
            cat_socket_close(echo_client);
        }
    });
    ASSERT_TRUE(cat_socket_is_established(echo_client));

#ifdef CAT_SSL
    if (echo_client == &_echo_client &&
        (cat_socket_get_type(echo_client) & CAT_SOCKET_TYPE_TCP) == CAT_SOCKET_TYPE_TCP) {
        auto caPEMsPath = publicCAPair->exportPEMs();
        X509KeyCertPairConfig serverConfig = {
            {"issuer", publicCAPair},
            {"keyType", "RSA2048"},
            {"C", "CN"},
            {"O", "Test"},
            {"CN", "client.local"},
            {"notBeforeOffsetSeconds", 0},
            {"notAfterOffsetSeconds", 30 * 86400 /* 30 days */},
            {"keyUsage", "critical,digitalSignature"},
            {"extKeyUsage", "critical,clientAuth"},
            {"basicConstraints", "critical,CA:FALSE"},
            {"subjectAltName", "DNS:client.local,IP:127.0.0.1"},
        };
        auto serverPair = X509KeyCertPair::create(serverConfig);
        auto serverPEMsPath = serverPair->exportPEMs();

        ASSERT_TRUE(io_functions.send(echo_client, CAT_STRL("SSL")));
        char ssl_greeter[CAT_STRLEN("SSL") + 1];
        ASSERT_EQ(io_functions.read(echo_client, CAT_STRL(ssl_greeter)), CAT_STRLEN("SSL"));
        ssl_greeter[sizeof(ssl_greeter) - 1] = '\0';
        ASSERT_STREQ(ssl_greeter, "SSL");
        cat_socket_crypto_options_t ssl_options;
        cat_socket_crypto_options_init(&ssl_options, cat_true);
        // ssl_options.allow_self_signed = cat_true;
        ssl_options.peer_name = "localhost";
        ssl_options.ca_file = caPEMsPath.cert;
        ssl_options.certificate = serverPEMsPath.cert;
        ssl_options.certificate_key = serverPEMsPath.key;
        ASSERT_TRUE(cat_socket_enable_crypto(echo_client, &ssl_options));
        ASSERT_TRUE(cat_socket_has_crypto(echo_client));
        ASSERT_TRUE(cat_socket_is_encrypted(echo_client));
    }
#endif

    /* normal loop */
    for (n = TEST_MAX_REQUESTS; n--;) {
        char read_buffer[TEST_BUFFER_SIZE_STD];
        char write_buffer[TEST_BUFFER_SIZE_STD];
        /* send request */
        cat_snrand(CAT_STRS(write_buffer));
        ASSERT_TRUE(io_functions.send(echo_client, CAT_STRS(write_buffer)));
        /* recv response */
        ret = io_functions.read(echo_client, CAT_STRS(read_buffer));
        ASSERT_EQ(ret, (ssize_t) sizeof(read_buffer));
        read_buffer[sizeof(read_buffer) - 1] = '\0';
        write_buffer[sizeof(write_buffer) - 1] = '\0';
        ASSERT_STREQ(read_buffer, write_buffer);
    }

    /* pipeline */
    /* a datagram socket loses messages, so its replies are read with a timeout and a
     * retransmission request instead of a plain read, and its messages stay below one IP
     * fragment so that loss is a lost datagram and not a partly delivered message */
    const bool is_datagram = (cat_socket_get_type(echo_client)
        & static_cast<cat_socket_type_t>(CAT_SOCKET_TYPE_FLAG_DGRAM)) != 0;
    char **read_buffers = (char **) cat_malloc(TEST_MAX_REQUESTS * sizeof(*read_buffers));
    size_t read_buffer_count = 0;
    ASSERT_NE(read_buffers, nullptr);
    DEFER(cat_free(read_buffers));
    DEFER({
        while (read_buffer_count--) {
            cat_free(read_buffers[read_buffer_count]);
        }
    });
    char **write_buffers = (char **) cat_malloc(TEST_MAX_REQUESTS * sizeof(*write_buffers));
    size_t write_buffer_count = 0;
    ASSERT_NE(write_buffers, nullptr);
    DEFER(cat_free(write_buffers););
    DEFER({
        while (write_buffer_count--) {
            cat_free(write_buffers[write_buffer_count]);
        }
    });
    /* generate write data */
    for (n = 0; n < TEST_MAX_REQUESTS; n++) {
        write_buffers[n] = (char *) cat_malloc(TEST_BUFFER_SIZE_STD);
        ASSERT_NE(write_buffers[n], nullptr);
        write_buffer_count++;
        cat_snrand(write_buffers[n], TEST_BUFFER_SIZE_STD);
    }
    /* requests and responses */
    if (is_datagram) {
        /* a datagram socket loses messages, so a batch of replies cannot be checked the
         * way a stream is. Send one message at a time and ask for another copy of it when
         * its reply has not arrived, the way a TCP stack does with its retransmission
         * timer. Reading and writing from one coroutine keeps the two sides from waiting
         * on each other when a datagram is lost */
        for (n = 0; n < TEST_MAX_REQUESTS; n++) {
            read_buffers[n] = (char *) cat_malloc(TEST_BUFFER_SIZE_STD);
            ASSERT_NE(read_buffers[n], nullptr);
            read_buffer_count++;
            ASSERT_TRUE(io_functions.send(echo_client, write_buffers[n], TEST_BUFFER_SIZE_STD));
            size_t attempts = 0;
            bool matched = false;
            while (attempts < TEST_DGRAM_RETRANSMIT_ATTEMPTS) {
                attempts++;
                ret = cat_socket_read_ex(echo_client, read_buffers[n], TEST_BUFFER_SIZE_STD, TEST_DGRAM_REPLY_TIMEOUT);
                if (ret >= 0 && ret == TEST_BUFFER_SIZE_STD &&
                    memcmp(read_buffers[n], write_buffers[n], TEST_BUFFER_SIZE_STD) == 0) {
                    matched = true;
                    break;
                }
                if (ret < 0) {
                    /* only a read that found nothing is worth another copy of the message */
                    ASSERT_EQ(cat_get_last_error_code(), CAT_ETIMEDOUT) << "message " << n;
                    if (attempts < TEST_DGRAM_RETRANSMIT_ATTEMPTS) {
                        ASSERT_TRUE(io_functions.send(echo_client, write_buffers[n], TEST_BUFFER_SIZE_STD));
                    }
                }
            }
            ASSERT_TRUE(matched) << "message " << n << " never arrived after " << attempts << " attempts";
        }
    } else {
        bool done = false;
        wait_group wg;
        co([&] {
            wg++;
            DEFER(wg--);
            for (size_t n = 0; n < TEST_MAX_REQUESTS; n++) {
                ASSERT_TRUE(io_functions.send(echo_client, write_buffers[n], TEST_BUFFER_SIZE_STD));
            }
            done = true;
        });
        for (n = 0; n < TEST_MAX_REQUESTS; n++) {
            read_buffers[n] = (char *) cat_malloc(TEST_BUFFER_SIZE_STD);
            ASSERT_NE(read_buffers[n], nullptr);
            read_buffer_count++;
            ret = io_functions.read(echo_client, read_buffers[n], TEST_BUFFER_SIZE_STD);
            ASSERT_EQ(ret, TEST_BUFFER_SIZE_STD);
            read_buffers[n][TEST_BUFFER_SIZE_STD - 1] = '\0';
            write_buffers[n][TEST_BUFFER_SIZE_STD - 1] = '\0';
            ASSERT_STREQ(read_buffers[n], write_buffers[n]);
        }
        wg();
        ASSERT_TRUE(done);
    }
    TEST_IO_FUNCTIONS_END();
}

static void echo_stream_client_tests(cat_socket_t *echo_client, const std::vector<test_cat_socket_io_functions_t> io_functions_list = test_cat_socket_io_functions_normal)
{
    echo_stream_client_tests(echo_client, nullptr, io_functions_list);
}

static void echo_stream_client_tests(echo_stream_client_test_prepare_function_t prepare_function, const std::vector<test_cat_socket_io_functions_t> io_functions_list = test_cat_socket_io_functions_normal)
{
    echo_stream_client_tests(nullptr, prepare_function, io_functions_list);
}

TEST(cat_socket, echo_tcp_client)
{
    TEST_REQUIRE(echo_tcp_server != nullptr, cat_socket, echo_tcp_server);

    echo_stream_client_tests([](cat_socket_t *echo_client, test_cat_socket_io_functions_t io_functions) {
        ASSERT_NE(cat_socket_create(echo_client, CAT_SOCKET_TYPE_TCP), nullptr);
        ASSERT_TRUE(io_functions.connect_to(echo_client, echo_tcp_server_ip, echo_tcp_server_ip_length, echo_tcp_server_port));
        {
            char ip[CAT_SOCKET_IP_BUFFER_SIZE];
            size_t ip_length = sizeof(ip);
            ASSERT_TRUE(cat_socket_get_peer_address(echo_client, ip, &ip_length));
            ASSERT_EQ(std::string(ip, ip_length), std::string(echo_tcp_server_ip, echo_tcp_server_ip_length));
        }
    }, test_cat_socket_io_functions_all);
}

TEST(cat_socket, echo_tcp_client_localhost)
{
    TEST_REQUIRE(echo_tcp_server != nullptr, cat_socket, echo_tcp_server);
    SKIP_IF(std::string(echo_tcp_server_ip, echo_tcp_server_ip_length) != "127.0.0.1");
    cat_socket_t echo_client_v6, echo_client_localhost;

    ASSERT_NE(cat_socket_create(&echo_client_v6, CAT_SOCKET_TYPE_TCP), nullptr);
    DEFER(cat_socket_close(&echo_client_v6));
    ASSERT_NE(cat_socket_create(&echo_client_localhost, CAT_SOCKET_TYPE_TCP), nullptr);
    DEFER(cat_socket_close(&echo_client_localhost));

    // ::1 is not bound
    ASSERT_FALSE(cat_socket_connect_to(&echo_client_v6, CAT_STRL("::1"), echo_tcp_server_port));
    // localhost should work
    // try ::1 first, then 127.0.0.1
    ASSERT_TRUE(cat_socket_connect_to(&echo_client_localhost, CAT_STRL("localhost"), echo_tcp_server_port));
    {
        char ip[CAT_SOCKET_IP_BUFFER_SIZE];
        size_t ip_length = sizeof(ip);
        ASSERT_TRUE(cat_socket_get_peer_address(&echo_client_localhost, ip, &ip_length));
        ASSERT_EQ(std::string(ip, ip_length), std::string(echo_tcp_server_ip, echo_tcp_server_ip_length));
    }

    echo_stream_client_tests(&echo_client_localhost);
}

TEST(cat_socket, echo_udp_client)
{
    TEST_REQUIRE(echo_udp_server != nullptr, cat_socket, echo_udp_server);
    TEST_IO_FUNCTIONS_START(test_cat_socket_io_functions_all, io_functions);

    cat_socket_t echo_client;
    ASSERT_NE(cat_socket_create(&echo_client, CAT_SOCKET_TYPE_UDP), nullptr);
    DEFER(cat_socket_close(&echo_client));

    for (int type = 0; type < 2; type++) {
        if (type == 1) {
            ASSERT_TRUE(io_functions.connect_to(
                &echo_client,
                echo_udp_server_ip,
                echo_udp_server_ip_length, echo_udp_server_port
            ));
        }
        for (size_t n = TEST_MAX_REQUESTS; n--;) {
            char read_buffer[TEST_BUFFER_SIZE_STD];
            char write_buffer[TEST_BUFFER_SIZE_STD];
            /* send request */
            cat_snrand(CAT_STRS(write_buffer));
            if (type == 0) {
                ASSERT_TRUE(io_functions.send_to(
                    &echo_client, CAT_STRS(write_buffer),
                    echo_udp_server_ip, echo_udp_server_ip_length, echo_udp_server_port
                ));
            } else {
                ASSERT_TRUE(io_functions.send(&echo_client, CAT_STRS(write_buffer)));
            }
            /* recv response */
            cat_sockaddr_union_t address;
            cat_socklen_t address_length = sizeof(address);
            ssize_t ret;
            if (type == 0) {
                ret = io_functions.recvfrom(
                    &echo_client, CAT_STRS(read_buffer),
                    &address.common, &address_length
                );
            } else {
                ret = io_functions.recv(&echo_client, CAT_STRS(read_buffer));
            }
            ASSERT_EQ(ret, (ssize_t) sizeof(read_buffer));
            read_buffer[sizeof(read_buffer) - 1] = '\0';
            write_buffer[sizeof(write_buffer) - 1] = '\0';
            ASSERT_STREQ(read_buffer, write_buffer);
            if (type == 0) {
                char name[CAT_SOCKET_IP_BUFFER_SIZE];
                size_t name_length = sizeof(name);
                int port;
                cat_sockaddr_to_name(&address.common, address_length, name, &name_length, &port);
                ASSERT_EQ(std::string(name, name_length), echo_udp_server_ip);
                ASSERT_EQ(port, echo_udp_server_port);
            }
        }
    }
    TEST_IO_FUNCTIONS_END();
}

TEST(cat_socket, echo_pipe_client)
{
    TEST_REQUIRE(echo_pipe_server != nullptr, cat_socket, echo_pipe_server);

    echo_stream_client_tests([](cat_socket_t *echo_client, test_cat_socket_io_functions_t io_functions) {
        ASSERT_NE(cat_socket_create(echo_client, CAT_SOCKET_TYPE_PIPE), nullptr);
        ASSERT_TRUE(io_functions.connect_to(echo_client, echo_pipe_server_path.c_str(), echo_pipe_server_path.length(), 0));
        {
            char path[CAT_SOCKADDR_MAX_PATH];
            size_t path_length = sizeof(path);
            ASSERT_TRUE(cat_socket_get_peer_address(echo_client, path, &path_length));
            ASSERT_EQ(std::string(path, path_length), echo_pipe_server_path);
        }
    }, cat_os_is_windows() ? test_cat_socket_io_functions_normal : test_cat_socket_io_functions_all);
}

#ifdef CAT_OS_UNIX_LIKE
TEST(cat_socket, echo_udg_client)
{
    TEST_REQUIRE(echo_udg_server != nullptr, cat_socket, echo_udg_server);
    TEST_IO_FUNCTIONS_START(test_cat_socket_io_functions_all, io_functions);
    cat_socket_t echo_client;
    ssize_t ret;

    ASSERT_NE(cat_socket_create(&echo_client, CAT_SOCKET_TYPE_UDG), nullptr);
    DEFER(cat_socket_close(&echo_client));
    std::string path = get_random_pipe_path();
    ASSERT_TRUE(cat_socket_bind_to(&echo_client, path.c_str(), path.length(), 0));

    /* normal loop */
    for (int type = 0; type < 2; type++) {
        if (type == 1) {
            ASSERT_TRUE(io_functions.connect_to(
                &echo_client,
                echo_udg_server_path.c_str(),
                echo_udg_server_path.length(), 0
            ));
        }
        for (size_t n = TEST_MAX_REQUESTS; n--;) {
            /* TEST_BUFFER_SIZE_STD is too long for MacOS */
            char read_buffer[1024];
            char write_buffer[1024];
            /* send request */
            cat_snrand(CAT_STRS(write_buffer));
            if (type == 0) {
                ASSERT_TRUE(io_functions.send_to(
                    &echo_client, CAT_STRS(write_buffer),
                    echo_udg_server_path.c_str(),
                    echo_udg_server_path.length(), 0
                ));
            } else {
                ASSERT_TRUE(io_functions.send(&echo_client, CAT_STRS(write_buffer)));
            }
            /* recv response */
            cat_sockaddr_union_t address;
            cat_socklen_t address_length = sizeof(address);
            if (type == 0) {
                ret = io_functions.recvfrom(
                    &echo_client, CAT_STRS(read_buffer),
                    &address.common, &address_length
                );
            } else {
                ret = io_functions.recv(&echo_client, CAT_STRS(read_buffer));
            }
            ASSERT_EQ(ret, (ssize_t) sizeof(read_buffer));
            read_buffer[sizeof(read_buffer) - 1] = '\0';
            write_buffer[sizeof(write_buffer) - 1] = '\0';
            ASSERT_STREQ(read_buffer, write_buffer);
            if (type == 0) {
                char name[CAT_SOCKET_IP_BUFFER_SIZE];
                size_t name_length = sizeof(name);
                int port;
                cat_sockaddr_to_name(&address.common, address_length, name, &name_length, &port);
                ASSERT_EQ(std::string(name, name_length), echo_udg_server_path);
                ASSERT_EQ(port, 0);
            }
        }
    }
    TEST_IO_FUNCTIONS_END();
}
#endif

TEST(cat_socket, send_yield)
{
    TEST_REQUIRE(echo_tcp_server != nullptr, cat_socket, echo_tcp_server);
    cat_socket_t client;

    ASSERT_NE(cat_socket_create(&client, CAT_SOCKET_TYPE_TCP), nullptr);
    DEFER(cat_socket_close(&client));

    ASSERT_TRUE(cat_socket_connect_to(&client, echo_tcp_server_ip, echo_tcp_server_ip_length, echo_tcp_server_port));

    int send_buffer_size = cat_socket_get_send_buffer_size(&client);
    ASSERT_GT(send_buffer_size, 0);
    size_t buffer_size = send_buffer_size * (!is_valgrind() ? 8 : 2);
    char *write_buffer = (char *) cat_malloc(buffer_size);
    ASSERT_NE(write_buffer, nullptr);
    DEFER(cat_free(write_buffer));
    cat_snrand(write_buffer, buffer_size);
    /* the coroutine parks inside send, so it must outlive the loop body */
    cat_coroutine_t write_coroutine;
    do {
        struct write_context_s {
            cat_socket_t *socket;
            const char *buffer;
            size_t length;
        } write_context = {
            &client,
            write_buffer,
            buffer_size
        };
        cat_coroutine_run(&write_coroutine, [](cat_data_t *data)->cat_data_t* {
            cat_coroutine_switches_t switches = cat_coroutine_get_global_switches();
            struct write_context_s *context = (struct write_context_s *) data;
            EXPECT_TRUE(cat_socket_send(context->socket, context->buffer, context->length));
            EXPECT_GT(cat_coroutine_get_global_switches(), switches);
            return nullptr;
        }, &write_context);
    } while (0);
    char *read_buffer = (char *) cat_malloc(buffer_size);
    ASSERT_NE(read_buffer, nullptr);
    DEFER(cat_free(read_buffer));
    ASSERT_EQ(cat_socket_read(&client, read_buffer, buffer_size), (ssize_t) buffer_size);
    read_buffer[buffer_size - 1] = '\0';
    write_buffer[buffer_size - 1] = '\0';
    ASSERT_STREQ(read_buffer, write_buffer);
}

TEST(cat_socket, send_file)
{
    TEST_REQUIRE(echo_tcp_server != nullptr, cat_socket, echo_tcp_server);
#ifndef CAT_SSL
    const int mode_count = 1;
#else
    const int mode_count = 2;
#endif

    for (int mode = 0; mode < mode_count; mode++) {
        cat_socket_t client;

        ASSERT_NE(cat_socket_create(&client, CAT_SOCKET_TYPE_TCP), nullptr);
        DEFER(cat_socket_close(&client));

        ASSERT_TRUE(cat_socket_connect_to(&client, echo_tcp_server_ip, echo_tcp_server_ip_length, echo_tcp_server_port));

#ifdef CAT_SSL
        if (mode == 1) {
            auto caPEMsPath = publicCAPair->exportPEMs();
            X509KeyCertPairConfig serverConfig = {
                {"issuer", publicCAPair},
                {"keyType", "RSA2048"},
                {"C", "CN"},
                {"O", "Test"},
                {"CN", "client.local"},
                {"notBeforeOffsetSeconds", 0},
                {"notAfterOffsetSeconds", 30 * 86400 /* 30 days */},
                {"keyUsage", "critical,digitalSignature"},
                {"extKeyUsage", "critical,clientAuth"},
                {"basicConstraints", "critical,CA:FALSE"},
                {"subjectAltName", "DNS:client.local,IP:127.0.0.1"},
            };
            auto serverPair = X509KeyCertPair::create(serverConfig);
            auto serverPEMsPath = serverPair->exportPEMs();

            ASSERT_TRUE(cat_socket_send(&client, CAT_STRL("SSL")));
            char ssl_greeter[CAT_STRLEN("SSL") + 1];
            ASSERT_EQ(cat_socket_read(&client, CAT_STRL(ssl_greeter)), CAT_STRLEN("SSL"));
            ssl_greeter[sizeof(ssl_greeter) - 1] = '\0';
            ASSERT_STREQ(ssl_greeter, "SSL");
            cat_socket_crypto_options_t ssl_options;
            cat_socket_crypto_options_init(&ssl_options, cat_true);
            ssl_options.allow_self_signed = cat_true;
            ssl_options.peer_name = "localhost";
            ssl_options.ca_file = caPEMsPath.cert;
            ssl_options.certificate = serverPEMsPath.cert;
            ssl_options.certificate_key = serverPEMsPath.key;
            ASSERT_TRUE(cat_socket_enable_crypto(&client, &ssl_options));
            ASSERT_TRUE(cat_socket_has_crypto(&client));
            ASSERT_TRUE(cat_socket_is_encrypted(&client));
        }
#endif

        std::string random_bytes = get_random_bytes(TEST_BUFFER_SIZE_STD);
        std::string random_filename =  testing::CONFIG_TMP_PATH + "/libcat-test-" + get_random_bytes(32);
        ASSERT_TRUE(file_put_contents(random_filename.c_str(), random_bytes.c_str(), random_bytes.length()));
        DEFER(remove_file(random_filename.c_str()));
        ASSERT_TRUE(cat_socket_send_file(&client, random_filename.c_str(), 0, 0));

        char read_buffer[TEST_BUFFER_SIZE_STD + 1];
        ASSERT_EQ(cat_socket_read(&client, CAT_STRL(read_buffer)), CAT_STRLEN(read_buffer));
        read_buffer[sizeof(read_buffer) - 1] = '\0';
        ASSERT_STREQ(read_buffer, random_bytes.c_str());
    }
}

TEST(cat_socket, send_file_sizes_around_the_libuv_limit)
{
    /* uv_fs_sendfile rejects any length above UV__IO_MAX_BYTES, which is 4095
     * below 2 GiB. These sizes cannot reach that cap, but they pin the chunking
     * that CAT_MIN(remain, max_non_lfs) picks for a whole file and for a last
     * partial chunk. The server is local so that the case does not depend on the
     * shared echo server */
    const size_t sizes[] = { 1, 4095, 4096, 65535, 65536, 65537 };

    for (size_t size : sizes) {
        cat_socket_t server;
        ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
        DEFER(cat_socket_close(&server));
        ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
        ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));

        std::string payload = get_random_bytes(size);
        std::string received(size, '\0');
        std::string filename = testing::CONFIG_TMP_PATH + "/libcat-test-" + get_random_bytes(32);
        ASSERT_TRUE(file_put_contents(filename.c_str(), payload.c_str(), payload.length()));
        DEFER(remove_file(filename.c_str()));

        cat_socket_t server_connection;
        ASSERT_EQ(cat_socket_create(&server_connection, CAT_SOCKET_TYPE_TCP), &server_connection);
        DEFER(cat_socket_close(&server_connection));

        wait_group wg;
        co([&] {
            wg++;
            DEFER(wg--);
            ASSERT_TRUE(cat_socket_accept(&server, &server_connection));
            ASSERT_EQ(cat_socket_read(&server_connection, received.data(), received.size()), (ssize_t) received.size());
        });

        cat_socket_t client;
        ASSERT_EQ(cat_socket_create(&client, CAT_SOCKET_TYPE_TCP), &client);
        DEFER(cat_socket_close(&client));
        ASSERT_TRUE(cat_socket_connect_to(&client, CAT_STRL(TEST_LISTEN_IPV4), cat_socket_get_sock_port(&server)));

        EXPECT_EQ(cat_socket_send_file(&client, filename.c_str(), 0, 0), (ssize_t) size);
        ASSERT_TRUE(wg());
        ASSERT_EQ(received, payload);
    }
}

TEST(cat_socket, send_big_file)
{
    TEST_REQUIRE(echo_tcp_server != nullptr, cat_socket, echo_tcp_server);
    const size_t repeat = 8192;
#ifndef CAT_SSL
    const int mode_count = 1;
#else
    const int mode_count = 2;
#endif

    for (int mode = 0; mode < mode_count; mode++) {
        cat_socket_t client;
        ASSERT_NE(cat_socket_create(&client, CAT_SOCKET_TYPE_TCP), nullptr);
        DEFER(cat_socket_close(&client));

        ASSERT_TRUE(cat_socket_connect_to(&client, echo_tcp_server_ip, echo_tcp_server_ip_length, echo_tcp_server_port));

#ifdef CAT_SSL
        if (mode == 1) {
            auto caPEMsPath = publicCAPair->exportPEMs();
            X509KeyCertPairConfig serverConfig = {
                {"issuer", publicCAPair},
                {"keyType", "RSA2048"},
                {"C", "CN"},
                {"O", "Test"},
                {"CN", "client.local"},
                {"notBeforeOffsetSeconds", 0},
                {"notAfterOffsetSeconds", 30 * 86400 /* 30 days */},
                {"keyUsage", "critical,digitalSignature"},
                {"extKeyUsage", "critical,clientAuth"},
                {"basicConstraints", "critical,CA:FALSE"},
                {"subjectAltName", "DNS:client.local,IP:127.0.0.1"},
            };
            auto serverPair = X509KeyCertPair::create(serverConfig);
            auto serverPEMsPath = serverPair->exportPEMs();

            ASSERT_TRUE(cat_socket_send(&client, CAT_STRL("SSL")));
            char ssl_greeter[CAT_STRLEN("SSL") + 1];
            ASSERT_EQ(cat_socket_read(&client, CAT_STRL(ssl_greeter)), CAT_STRLEN("SSL"));
            ssl_greeter[sizeof(ssl_greeter) - 1] = '\0';
            ASSERT_STREQ(ssl_greeter, "SSL");
            cat_socket_crypto_options_t ssl_options;
            cat_socket_crypto_options_init(&ssl_options, cat_true);
            ssl_options.allow_self_signed = cat_true;
            ssl_options.peer_name = "localhost";
            ssl_options.ca_file = caPEMsPath.cert;
            ssl_options.certificate = serverPEMsPath.cert;
            ssl_options.certificate_key = serverPEMsPath.key;
            ASSERT_TRUE(cat_socket_enable_crypto(&client, &ssl_options));
            ASSERT_TRUE(cat_socket_has_crypto(&client));
            ASSERT_TRUE(cat_socket_is_encrypted(&client));
        }
#endif

        std::string random_bytes = get_random_bytes(TEST_BUFFER_SIZE_STD);
        std::string random_filename =  testing::CONFIG_TMP_PATH + "/libcat-test-" + get_random_bytes(32);

        FILE *file = fopen(random_filename.c_str(), "w"
    #ifdef CAT_OS_WIN
            // for no LF -> CRLF auto translation on Windows
            "b"
    #endif
        );
        ASSERT_NE(file, nullptr);
        DEFER(remove_file(random_filename.c_str()));
        DEFER({
            if (file != nullptr) {
                fclose(file);
            }
        });
        for (int n = 0; n < repeat; n++) {
            ssize_t nwrite = fwrite(random_bytes.c_str(), sizeof(char), random_bytes.length(), file);
            ASSERT_EQ(nwrite, random_bytes.length());
        }
        FILE *closed_file = file;
        file = nullptr;
        ASSERT_EQ(fclose(closed_file), 0);

        wait_group wg;
        /** send should be in another coroutine, otherwise,
         * it will block the current coroutine, and recv will not be called,
         * then buffer will be full and server can not recv more data (network deadlock occurred) */
        co([&] {
            wg++;
            DEFER(wg--);
            ASSERT_TRUE(cat_socket_send_file(&client, random_filename.c_str(), 0, 0));
        });

        char read_buffer[TEST_BUFFER_SIZE_STD + 1];
        for (int n = 0; n < repeat; n++) {
            ASSERT_EQ(cat_socket_read(&client, CAT_STRL(read_buffer)), CAT_STRLEN(read_buffer));
            read_buffer[sizeof(read_buffer) - 1] = '\0';
            ASSERT_STREQ(read_buffer, random_bytes.c_str());
        }

        wg();
    }
}

#ifdef CAT_SSL
TEST(cat_socket, send_file_to_remote_ssl_server)
{
    SKIP_IF_OFFLINE();
    cat_socket_t *client;
    char buffer[TEST_BUFFER_SIZE_STD];
    ssize_t nread;

    client = cat_socket_create(nullptr, CAT_SOCKET_TYPE_TCP);
    ASSERT_NE(client, nullptr);
    DEFER(cat_socket_close(client));

    ASSERT_TRUE(cat_socket_connect_to(client, TEST_REMOTE_HTTPS_SERVER));
    cat_socket_crypto_options_t options;
    cat_socket_crypto_options_init(&options, cat_true);
    options.ca_file = getenv("LIBCAT_TEST_CERT_FILE");
    options.peer_name = TEST_REMOTE_HTTPS_SERVER_HOST;
    ASSERT_TRUE(cat_socket_enable_crypto(client, &options))
        << cat_get_last_error_code() << ": " << cat_get_last_error_message();

    char *request = cat_sprintf(
        "GET / HTTP/1.1\r\n"
        "Host: %s\r\n"
        "User-Agent: %s\r\n"
        "Accept: */*\r\n"
        "\r\n",
        TEST_REMOTE_HTTPS_SERVER_HOST,
        TEST_HTTP_CLIENT_FAKE_USERAGENT
    );
    ASSERT_NE(request, nullptr);
    DEFER(cat_free(request));
    std::string random_filename =  testing::CONFIG_TMP_PATH + "/libcat-test-" + get_random_bytes(32);
    ASSERT_TRUE(file_put_contents(random_filename.c_str(), request, strlen(request)));
    DEFER(remove_file(random_filename.c_str()));
    ASSERT_TRUE(cat_socket_send_file(client, random_filename.c_str(), 0, 0));
    std::string response;
    do {
        nread = cat_socket_recv(client, CAT_STRS(buffer));
        ASSERT_GE(nread, 0);
        response.append(buffer, static_cast<size_t>(nread));
        CAT_LOG_DEBUG(TEST_SOCKET, "Data[%zd]: %.*s", nread, (int) nread, buffer);
    } while (nread != 0 && response.find(TEST_REMOTE_HTTPS_SERVER_KEYWORD) == std::string::npos);
    ASSERT_NE(response.find(TEST_REMOTE_HTTPS_SERVER_KEYWORD), std::string::npos);
}
#endif

TEST(cat_socket, cross_close_when_connecting_local)
{
    TEST_REQUIRE(echo_tcp_server != nullptr, cat_socket, echo_tcp_server);
    cat_socket_t _socket, *socket = cat_socket_create(&_socket, CAT_SOCKET_TYPE_TCP);
    bool exited = false;
    DEFER({
        ASSERT_TRUE(cat_socket_close(socket));
        ASSERT_TRUE(exited);
    });
    co([&] {
        ASSERT_FALSE(cat_socket_connect_to(socket, echo_tcp_server_ip, echo_tcp_server_ip_length, echo_tcp_server_port));
        ASSERT_EQ(cat_get_last_error_code(), CAT_ECANCELED);
        exited = true;
    });
    ASSERT_FALSE(exited);
}

TEST(cat_socket, cancel_connect_local)
{
    TEST_REQUIRE(echo_tcp_server != nullptr, cat_socket, echo_tcp_server);
    cat_socket_t _socket, *socket = cat_socket_create(&_socket, CAT_SOCKET_TYPE_TCP);
    DEFER(cat_socket_close(socket));
    bool exited = false;
    cat_coroutine_t *coroutine = co([&] {
        DEFER(exited = true);
        ASSERT_FALSE(cat_socket_connect_to(socket, echo_tcp_server_ip, echo_tcp_server_ip_length, echo_tcp_server_port));
        ASSERT_EQ(cat_get_last_error_code(), CAT_ECANCELED);
    });
    ASSERT_FALSE(exited);
    cat_coroutine_resume(coroutine, nullptr, nullptr);
    ASSERT_TRUE(exited);
}

TEST(cat_socket, query_remote_http_server)
{
    SKIP_IF_OFFLINE();
    cat_socket_t socket;

    ASSERT_NE(cat_socket_create(&socket, CAT_SOCKET_TYPE_TCP), nullptr);
    DEFER(cat_socket_close(&socket));

    // test connect_to
    {
        wait_group wg;
        co ([&] {
            wg++;
            DEFER(wg--);
            ASSERT_TRUE(cat_socket_connect_to(&socket, TEST_REMOTE_HTTP_SERVER));
        });
        {
            /* invalid connect_to */
            ASSERT_FALSE(cat_socket_connect_to(&socket, CAT_STRL("8.8.8.8"), 12345));
            ASSERT_EQ(cat_get_last_error_code(), CAT_ELOCKED);
        }
    }

    char *request = cat_sprintf(
        "GET / HTTP/1.1\r\n"
        "Host: %s\r\n"
        "User-Agent: %s\r\n"
        "\r\n",
        TEST_REMOTE_HTTP_SERVER_HOST,
        TEST_HTTP_CLIENT_FAKE_USERAGENT
    );
    ASSERT_NE(request, nullptr);
    DEFER(cat_free(request));
    ASSERT_TRUE(cat_socket_send(&socket, request, strlen(request)));

    // test recv
    {
        wait_group wg;
        co([&] {
            wg++;
            DEFER(wg--);
            do {
                llhttp_t parser;
                llhttp_settings_t settings;
                size_t total_bytes = 0;

                llhttp_settings_init(&settings);
                settings.on_message_complete = [](llhttp_t *parser) {
                    parser->data = (void *) 1;
                    return 0;
                };
                llhttp_init(&parser, HTTP_RESPONSE, &settings);
                parser.data = nullptr;

                do {
                    char read_buffer[TEST_BUFFER_SIZE_STD];
                    ssize_t n;
                    enum llhttp_errno error;

                    n = cat_socket_recv(&socket, CAT_STRS(read_buffer));
                    ASSERT_GT(n, 0);
                    total_bytes += (size_t) n;

                    error = llhttp_execute(&parser, read_buffer, n);
                    ASSERT_EQ(error, HPE_OK);

                    CAT_LOG_DEBUG(TEST_SOCKET, "Data[%zd]: %.*s", n, (int) n, read_buffer);

                    if (parser.data != nullptr) {
                        break;
                    }
                } while (true);

                EXPECT_TRUE(parser.status_code == TEST_HTTP_STATUS_CODE_OK);

                CAT_LOG_DEBUG(TEST_SOCKET, "total_bytes: %zu", total_bytes);
            } while (0);
        });
        // A complete response can be read inline; only a pending reader locks recv.
        if (cat_socket_get_io_state(&socket) & CAT_SOCKET_IO_FLAG_READ) {
            /* invalid read */
            char read_buffer[1];
            ASSERT_EQ(cat_socket_recv(&socket, CAT_STRS(read_buffer)), -1);
            ASSERT_EQ(cat_get_last_error_code(), CAT_ELOCKED);
        }
    }
}

TEST(cat_socket, cross_close_when_dns_resolve)
{
    SKIP_IF_OFFLINE();
    cat_socket_t _socket, *socket = cat_socket_create(&_socket, CAT_SOCKET_TYPE_TCP);
    ASSERT_EQ(socket, &_socket);
    co([&] {
        ASSERT_FALSE(cat_socket_connect_to(socket, TEST_REMOTE_HTTP_SERVER));
        ASSERT_EQ(cat_get_last_error_code(), CAT_ECANCELED);
    });
    cat_socket_close(socket);
}

static const char *test_remote_http_server_ip;

TEST(cat_socket, get_test_remote_http_server_ip)
{
    SKIP_IF_OFFLINE();
    static char ip[CAT_SOCKET_IP_BUFFER_SIZE];
    ASSERT_TRUE(cat_dns_get_ip(CAT_STRS(ip), TEST_REMOTE_HTTP_SERVER_HOST, AF_UNSPEC));
    test_remote_http_server_ip = ip;
}

TEST(cat_socket, cross_close_when_connecting_remote)
{
    SKIP_IF(test_remote_http_server_ip == nullptr);
    bool exited = false;
    cat_socket_t _socket, *socket = cat_socket_create(&_socket, CAT_SOCKET_TYPE_TCP);
    DEFER(cat_socket_close(socket));
    co([&] {
        DEFER(exited = true);
        ASSERT_FALSE(cat_socket_connect_to(socket, test_remote_http_server_ip, strlen(test_remote_http_server_ip), TEST_REMOTE_HTTP_SERVER_PORT));
        ASSERT_EQ(cat_get_last_error_code(), CAT_ECANCELED);
    });
    ASSERT_FALSE(exited);
    cat_socket_close(socket);
    ASSERT_TRUE(exited);
}

TEST(cat_socket, cancel_connect_remote)
{
    SKIP_IF(test_remote_http_server_ip == nullptr);
    bool exited = false;
    cat_socket_t _socket, *socket = cat_socket_create(&_socket, CAT_SOCKET_TYPE_TCP);
    DEFER(cat_socket_close(socket));
    cat_coroutine_t *coroutine = co([&] {
        DEFER(exited = true);
        ASSERT_FALSE(cat_socket_connect_to(socket, test_remote_http_server_ip, strlen(test_remote_http_server_ip), TEST_REMOTE_HTTP_SERVER_PORT));
        ASSERT_EQ(cat_get_last_error_code(), CAT_ECANCELED);
    });
    ASSERT_FALSE(exited);
    cat_coroutine_resume(coroutine, nullptr, nullptr);
    ASSERT_TRUE(exited);
}

TEST(cat_socket, connreset)
{
    TEST_REQUIRE(echo_tcp_server != nullptr, cat_socket, echo_tcp_server);
    cat_socket_t client;
    char buffer[1];
    ssize_t n;

    ASSERT_NE(cat_socket_create(&client, CAT_SOCKET_TYPE_TCP), nullptr);
    DEFER(cat_socket_close(&client));
    ASSERT_TRUE(cat_socket_connect_to(&client, echo_tcp_server_ip, echo_tcp_server_ip_length, echo_tcp_server_port));
    ASSERT_TRUE(cat_socket_send(&client, CAT_STRL("RESET")));
    n = cat_socket_recv(&client, CAT_STRS(buffer));
    ASSERT_LE(n, 0);
    if (n < 0) {
        ASSERT_EQ(cat_get_last_error_code(), CAT_ECONNRESET);
    }
}

TEST(cat_socket, timeout)
{
    TEST_REQUIRE(echo_tcp_server != nullptr, cat_socket, echo_tcp_server);
    cat_socket_t client;
    char buffer[1];
    ssize_t n;

    ASSERT_NE(cat_socket_create(&client, CAT_SOCKET_TYPE_TCP), nullptr);
    DEFER(cat_socket_close(&client));
    ASSERT_TRUE(cat_socket_connect_to(&client, echo_tcp_server_ip, echo_tcp_server_ip_length, echo_tcp_server_port));
    ASSERT_TRUE(cat_socket_send(&client, CAT_STRL("TIMEOUT")));
    n = cat_socket_recv_ex(&client, CAT_STRS(buffer), 1);
    ASSERT_LT(n, 0);
    ASSERT_EQ(cat_get_last_error_code(), CAT_ETIMEDOUT);
}

TEST(cat_socket, peek)
{
    TEST_REQUIRE(echo_tcp_server != nullptr, cat_socket, echo_tcp_server);
    cat_socket_t client;
    char buffer[CAT_BUFFER_COMMON_SIZE];
    ssize_t n;

    ASSERT_NE(cat_socket_create(&client, CAT_SOCKET_TYPE_TCP), nullptr);
    DEFER(cat_socket_close(&client));
    ASSERT_TRUE(cat_socket_connect_to(&client, echo_tcp_server_ip, echo_tcp_server_ip_length, echo_tcp_server_port));
    for (auto use_timeout : std::array<bool, 2>{ false, true })  {
        ASSERT_TRUE(cat_socket_send(&client, CAT_STRL("Hello libcat")));
        if (!use_timeout) {
            ASSERT_EQ(cat_poll_one(cat_socket_get_fd_fast(&client), POLLIN, nullptr, TEST_IO_TIMEOUT), CAT_RET_OK);
        }
        ASSERT_TRUE(cat_socket_check_liveness(&client));
        if (!use_timeout) {
            n = cat_socket_peek(&client, CAT_STRS(buffer));
        } else {
            n = cat_socket_peek_ex(&client, CAT_STRS(buffer), TEST_IO_TIMEOUT);
        }
        ASSERT_EQ(n, CAT_STRLEN("Hello libcat"));
        ASSERT_EQ(std::string(buffer, n), std::string("Hello libcat"));
        (void) cat_socket_read(&client, buffer, CAT_STRLEN("Hello libcat"));
    }
}

TEST(cat_socket, peekfrom)
{
    TEST_REQUIRE(echo_udp_server != nullptr, cat_socket, echo_udp_server);
    cat_socket_t client;
    char buffer[CAT_BUFFER_COMMON_SIZE];
    ssize_t n;
    char ip[CAT_SOCKET_IP_BUFFER_SIZE];
    size_t ip_length;
    int port;

    ASSERT_NE(cat_socket_create(&client, CAT_SOCKET_TYPE_UDP), nullptr);
    DEFER(cat_socket_close(&client));

    for (auto use_timeout : std::array<bool, 2>{ false, true }) {
        cat_sockaddr_union_t address;
        cat_socklen_t address_length = sizeof(address);
        ASSERT_TRUE(cat_socket_send_to(&client, CAT_STRL("Hello libcat"), echo_udp_server_ip, echo_udp_server_ip_length, echo_udp_server_port));
        if (!use_timeout) {
            ASSERT_EQ(cat_poll_one(cat_socket_get_fd_fast(&client), POLLIN, nullptr, TEST_IO_TIMEOUT), CAT_RET_OK);
            n = cat_socket_peekfrom(&client, CAT_STRS(buffer), &address.common, &address_length);
        } else {
            n = cat_socket_peekfrom_ex(&client, CAT_STRS(buffer), &address.common, &address_length, TEST_IO_TIMEOUT);
        }
        ASSERT_EQ(n, CAT_STRLEN("Hello libcat"));
        ASSERT_EQ(std::string(buffer, n), std::string("Hello libcat"));
        ip_length = sizeof(ip);
        ASSERT_TRUE(cat_sockaddr_to_name(&address.common, address_length, ip, &ip_length, &port));
        ASSERT_EQ(std::string(ip, ip_length), std::string(echo_udp_server_ip, echo_udp_server_ip_length));
        ASSERT_EQ(port, echo_udp_server_port);
        (void) cat_socket_recv_from(&client, CAT_STRS(buffer), nullptr, 0, nullptr);
    }

    for (auto use_timeout : std::array<bool, 2>{ false, true }) {
        ASSERT_TRUE(cat_socket_send_to(&client, CAT_STRL("Hello libcat"), echo_udp_server_ip, echo_udp_server_ip_length, echo_udp_server_port));
        ip_length = sizeof(ip);
        if (!use_timeout) {
            ASSERT_EQ(cat_poll_one(cat_socket_get_fd_fast(&client), POLLIN, nullptr, TEST_IO_TIMEOUT), CAT_RET_OK);
            n = cat_socket_peek_from(&client, CAT_STRS(buffer), ip, &ip_length, &port);
        } else {
            n = cat_socket_peek_from_ex(&client, CAT_STRS(buffer), ip, &ip_length, &port, TEST_IO_TIMEOUT);
        }
        ASSERT_EQ(n, CAT_STRLEN("Hello libcat"));
        ASSERT_EQ(std::string(buffer, n), std::string("Hello libcat"));
        ASSERT_EQ(std::string(ip, ip_length), std::string(echo_udp_server_ip, echo_udp_server_ip_length));
        ASSERT_EQ(port, echo_udp_server_port);
        (void) cat_socket_recv_from(&client, CAT_STRS(buffer), nullptr, 0, nullptr);
    }
}

static inline void test_tty(int fd)
{
    const char* msg;
    cat_socket_type_t type;
    switch(fd){
        case 0:
            msg = "stdin is not a tty";
            type = CAT_SOCKET_TYPE_STDIN;
            break;
        case 1:
            msg = "stdout is not a tty";
            type = CAT_SOCKET_TYPE_STDOUT;
            break;
        case 2:
            msg = "stderr is not a tty";
            type = CAT_SOCKET_TYPE_STDERR;
            break;
        default:
            GTEST_FATAL_FAILURE_("bad file descriptor");
    }
    cat_socket_t client;
    char buffer[TEST_BUFFER_SIZE_STD];
    cat_snrand(CAT_STRS(buffer) - 1);
    buffer[TEST_BUFFER_SIZE_STD - 1] = '\0';

    cat_socket_t *ptr = cat_socket_create(&client, type);
    if (ptr == nullptr) {
        SKIP_IF_(true, msg);
    }
    ASSERT_EQ(ptr, &client);
    DEFER(cat_socket_close(&client));
    ASSERT_TRUE(cat_socket_is_available(&client));
    ASSERT_GE(cat_socket_get_fd(&client), 0);
    testing::internal::CaptureStdout();
    cat_socket_dump_all();
    const std::string output = testing::internal::GetCapturedStdout();
    ASSERT_NE(output.find(cat_socket_get_type_name(&client)), std::string::npos);
    ASSERT_TRUE(cat_socket_is_available(&client));
}

TEST(cat_socket, tty_stdin)
{
    ASSERT_NO_FATAL_FAILURE(test_tty(0));
}

TEST(cat_socket, tty_stdout)
{
    ASSERT_NO_FATAL_FAILURE(test_tty(1));
}

TEST(cat_socket, tty_stderr)
{
    ASSERT_NO_FATAL_FAILURE(test_tty(2));
}

#ifdef CAT_OS_WIN
#define TEST_SEND_HANDLE_ROUND 1 /* Windows can only send tcp handle */
#else
#define TEST_SEND_HANDLE_ROUND 3
#endif

TEST(cat_socket, send_handle)
{
    TEST_REQUIRE(echo_tcp_server != nullptr, cat_socket, echo_tcp_server);
#ifndef CAT_OS_WIN
    TEST_REQUIRE(echo_pipe_server != nullptr, cat_socket, echo_pipe_server);
    TEST_REQUIRE(echo_udp_server != nullptr, cat_socket, echo_udp_server);
#endif

    std::string pipe_path = get_random_pipe_path();

    cat_socket_t main_socket;
    ASSERT_EQ(cat_socket_create(&main_socket, CAT_SOCKET_TYPE_IPCC), &main_socket);
    DEFER(cat_socket_close(&main_socket));

    cat_socket_t worker_socket;
    ASSERT_EQ(cat_socket_create(&worker_socket, CAT_SOCKET_TYPE_PIPE), &worker_socket);
    DEFER(cat_socket_close(&worker_socket));
    ASSERT_TRUE(cat_socket_bind_to(&worker_socket, pipe_path.c_str(), pipe_path.length(), 0));
    ASSERT_TRUE(cat_socket_listen(&worker_socket, TEST_SERVER_BACKLOG));

    cat_socket_t worker_channel;
    wait_group wg;
    co([&] {
        wg++;
        DEFER(wg--);
        ASSERT_TRUE(cat_socket_connect_to(&main_socket, pipe_path.c_str(), pipe_path.length(), 0));
    });
    ASSERT_EQ(cat_socket_create(&worker_channel, CAT_SOCKET_TYPE_IPCC), &worker_channel);
    DEFER(cat_socket_close(&worker_channel));
    ASSERT_TRUE(cat_socket_accept(&worker_socket, &worker_channel));
    wg();

    for (int round = 0; round < TEST_SEND_HANDLE_ROUND; round++) {
        cat_socket_type_t type = std::array<cat_socket_type_t, 3>{ CAT_SOCKET_TYPE_TCP, CAT_SOCKET_TYPE_PIPE, CAT_SOCKET_TYPE_UDP }[round];
        const char *server_ip = std::array<const char *, 3>{ echo_tcp_server_ip, echo_pipe_server_path.c_str(), echo_udp_server_ip }[round];
        size_t server_ip_length = std::array<size_t, 3>{ echo_tcp_server_ip_length, echo_pipe_server_path.length(), echo_udp_server_ip_length }[round];
        int server_port = std::array<int, 3>{ echo_tcp_server_port, 0, echo_udp_server_port }[round];

        cat_socket_t main_client;
        ASSERT_NE(cat_socket_create(&main_client, type), nullptr);
        DEFER(cat_socket_close(&main_client));
        ASSERT_TRUE(cat_socket_connect_to(&main_client, server_ip, server_ip_length, server_port));

        // invalid operations on main IPPC
        for (auto socket : std::array<cat_socket_t *, 2>{ &main_socket, &worker_channel })  {
            ASSERT_FALSE(cat_socket_send(socket, CAT_STRL("foo")));
            ASSERT_EQ(cat_get_last_error_code(), CAT_EMISUSE);
            char buffer[1];
            ASSERT_LT(cat_socket_read(socket, CAT_STRS(buffer)), 0);
            ASSERT_EQ(cat_get_last_error_code(), CAT_EMISUSE);
            buffer[0] = 'x';
            cat_set_last_error_code(CAT_EBUSY);
            ASSERT_EQ(cat_socket_try_recv(socket, CAT_STRS(buffer)), CAT_EMISUSE);
            ASSERT_EQ(cat_get_last_error_code(), CAT_EBUSY);
            ASSERT_EQ(buffer[0], 'x');
        }

        ASSERT_TRUE(cat_socket_send_handle(&main_socket, &main_client));

        cat_socket_t worker_client;
        {
            std::array<cat_socket_type_t, 4> bad_types = { CAT_SOCKET_TYPE_TCP4, CAT_SOCKET_TYPE_PIPE, CAT_SOCKET_TYPE_UDP, CAT_SOCKET_TYPE_UDP4 };
            for (int bad_type_index = 0; bad_type_index < bad_types.size(); bad_type_index++) {
                cat_socket_type_t bad_type = bad_types[bad_type_index];
                if (bad_type == type) {
                    // this is misuse test scope
                    // skip for the same type
                    continue;
                }
                ASSERT_EQ(cat_socket_create(&worker_client, bad_type), &worker_client);
                DEFER(cat_socket_close(&worker_client));
                ASSERT_FALSE(cat_socket_accept(&worker_channel, &worker_client));
                /* IPV* will lead to EMISUSE error because sys socket would be bound to sys socket early,
                 * and wrong type just lead to EINVAL */
                ASSERT_EQ(cat_get_last_error_code(), cat_socket_is_open(&worker_client) ? CAT_EMISUSE : CAT_EINVAL);
            }
        }
        ASSERT_EQ(cat_socket_create(&worker_client, cat_socket_type_simplify(type)), &worker_client);
        ASSERT_TRUE(cat_socket_accept(&worker_channel, &worker_client));
        DEFER(cat_socket_close(&worker_client));
        ASSERT_EQ((cat_socket_get_type(&worker_client) & type), type);

        // invalid handle
        for (auto unavailable_type : std::array<cat_socket_type_t, 2>{ CAT_SOCKET_TYPE_PIPE, CAT_SOCKET_TYPE_UDP })  {
            cat_socket_t unavailable_socket;
            ASSERT_EQ(cat_socket_create(&unavailable_socket, unavailable_type), &unavailable_socket);
            DEFER(if (cat_socket_is_available(&unavailable_socket)) { cat_socket_close(&unavailable_socket); } );
#ifdef CAT_OS_WIN
            ASSERT_FALSE(cat_socket_send_handle(&main_socket, &unavailable_socket));
            ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);
#endif
            ASSERT_TRUE(cat_socket_close(&unavailable_socket));
            ASSERT_FALSE(cat_socket_send_handle(&main_socket, &unavailable_socket));
            ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);
#ifndef CAT_OS_WIN
            break; // all handle types are available on Linux
#endif
        }

        echo_stream_client_tests(&worker_client);

        // send handle after shutdown
#ifdef CAT_OS_UNIX_LIKE
        if (round != TEST_SEND_HANDLE_ROUND - 1) {
            continue;
        }
        // TODO: cat_socket_shutdown()
        if (shutdown(cat_socket_get_fd(&main_socket), SHUT_WR) == 0) {
            wait_group wg;
            co([&] {
                wg++;
                (void) cat_signal_wait(CAT_SIGPIPE, 1);
                wg--;
            });
            ASSERT_FALSE(cat_socket_send_handle(&main_socket, &main_client));
            // ASSERT_EQ(cat_get_last_error_code(), CAT_EPIPE);
        }
#endif
    }
}

/* A datagram socket loses messages, so a batch of replies cannot be checked the way a
 * stream is. The reader asks for another copy of a message when its reply has not
 * arrived, which is what a TCP stack does with its retransmission timer. Messages stay
 * below one IP fragment, and the echo server drops chosen arrivals so that loss is
 * forced instead of depending on buffer pressure */

#define TEST_UDP_RETRANSMIT_REQUESTS    16
#define TEST_UDP_RETRANSMIT_MESSAGE_MAX 512
#define TEST_UDP_RETRANSMIT_ATTEMPTS    8
/* milliseconds, as everywhere in libcat */
#define TEST_UDP_RETRANSMIT_TIMEOUT     50

typedef struct test_udp_echo_server_s {
    cat_socket_t socket;
    wait_group wg;
    bool stop;
    size_t *drop_at;
    size_t drop_count;
} test_udp_echo_server_t;

static int test_udp_echo_server_start(test_udp_echo_server_t *server, size_t *drop_at, size_t drop_count)
{
    *server = test_udp_echo_server_t{ };
    server->drop_at = drop_at;
    server->drop_count = drop_count;
    if (cat_socket_create(&server->socket, CAT_SOCKET_TYPE_UDP4) != &server->socket) {
        return -1;
    }
    if (!cat_socket_bind_to(&server->socket, CAT_STRL(TEST_LISTEN_IPV4), 0)) {
        cat_socket_close(&server->socket);
        return -1;
    }
    const int port = cat_socket_get_sock_port(&server->socket);
    if (port <= 0) {
        cat_socket_close(&server->socket);
        return -1;
    }
    co([server] {
        server->wg++;
        DEFER(server->wg--);
        size_t arrived = 0;
        while (!server->stop) {
            char buffer[TEST_UDP_RETRANSMIT_MESSAGE_MAX];
            cat_sockaddr_union_t address;
            cat_socklen_t address_length = sizeof(address);
            ssize_t read_n = cat_socket_recvfrom(&server->socket, buffer, sizeof(buffer), &address.common, &address_length);
            if (read_n <= 0) {
                break;
            }
            arrived++;
            bool drop = false;
            for (size_t n = 0; n < server->drop_count; n++) {
                if (server->drop_at[n] == arrived) {
                    drop = true;
                    /* drop it once, so that the retransmission gets through */
                    server->drop_at[n] = 0;
                    break;
                }
            }
            if (drop) {
                continue;
            }
            if (!cat_socket_sendto(&server->socket, buffer, read_n, &address.common, address_length)) {
                break;
            }
        }
    });
    return port;
}

static void test_udp_echo_server_stop(test_udp_echo_server_t *server)
{
    server->stop = true;
    ASSERT_TRUE(cat_socket_close(&server->socket));
    ASSERT_TRUE(server->wg());
}

/* Sends one message, then reads its reply, and asks for another copy of it whenever the
 * reply does not arrive in time. Returns the number of retransmissions */
static size_t test_udp_send_and_retransmit(cat_socket_t *client)
{
    size_t retransmitted = 0;
    for (size_t n = 0; n < TEST_UDP_RETRANSMIT_REQUESTS; n++) {
        std::string message = get_random_bytes(1 + n % TEST_UDP_RETRANSMIT_MESSAGE_MAX);
        EXPECT_TRUE(cat_socket_send(client, message.data(), message.size()));
        size_t attempts = 0;
        bool matched = false;
        while (attempts < TEST_UDP_RETRANSMIT_ATTEMPTS) {
            std::string received(message.size(), '\0');
            ssize_t read_n = cat_socket_read_ex(client, received.data(), received.size(), TEST_UDP_RETRANSMIT_TIMEOUT);
            if (read_n >= 0 && received == message) {
                matched = true;
                break;
            }
            if (read_n < 0) {
                EXPECT_EQ(cat_get_last_error_code(), CAT_ETIMEDOUT) << "message " << n;
                attempts++;
                if (attempts >= TEST_UDP_RETRANSMIT_ATTEMPTS) {
                    break;
                }
                EXPECT_TRUE(cat_socket_send(client, message.data(), message.size()));
                retransmitted++;
            }
        }
        if (!matched) {
            ADD_FAILURE() << "message " << n << " never arrived after " << attempts << " attempts";
            break;
        }
    }
    return retransmitted;
}

TEST(cat_socket, udp_retransmits_when_a_reply_is_lost)
{
    /* the echo server drops these arrivals once each, so exactly these messages have to
     * be sent again before the reader can finish */
    size_t drop_at[] = { 2, 5, 9 };
    test_udp_echo_server_t server;
    const int port = test_udp_echo_server_start(&server, drop_at, CAT_ARRAY_SIZE(drop_at));
    ASSERT_GT(port, 0);

    cat_socket_t client;
    ASSERT_EQ(cat_socket_create(&client, CAT_SOCKET_TYPE_UDP), &client);
    DEFER(cat_socket_close(&client));
    ASSERT_TRUE(cat_socket_connect_to(&client, CAT_STRL(TEST_LISTEN_IPV4), port));

    EXPECT_GE(test_udp_send_and_retransmit(&client), CAT_ARRAY_SIZE(drop_at));
    test_udp_echo_server_stop(&server);
}

/* A read that gives up because its timeout elapsed must not come back before that time.
 * Coming back later is allowed, since a busy scheduler pushes the wakeup out. The timer
 * has a millisecond clock granularity, so the check allows that much of jitter, which is
 * far below the early return this is meant to catch */
#define TEST_TIMEOUT_GRANULARITY_US 1000

TEST(cat_socket, read_timeout_does_not_return_early)
{
    for (cat_timeout_t timeout : { (cat_timeout_t) 50, (cat_timeout_t) 200 }) {
        SCOPED_TRACE(timeout);

        /* a connected datagram socket whose peer never answers */
        cat_socket_t datagram;
        ASSERT_EQ(cat_socket_create(&datagram, CAT_SOCKET_TYPE_UDP4), &datagram);
        DEFER(cat_socket_close(&datagram));
        ASSERT_TRUE(cat_socket_connect_to(&datagram, CAT_STRL(TEST_LISTEN_IPV4), 9 /* discard */));
        char datagram_buffer[16];
        cat_msec_t begin = cat_time_nsec();
        ssize_t read_n = cat_socket_read_ex(&datagram, datagram_buffer, sizeof(datagram_buffer), timeout);
        cat_msec_t elapsed_us = (cat_time_nsec() - begin) / 1000;
        ASSERT_LT(read_n, 0);
        ASSERT_EQ(cat_get_last_error_code(), CAT_ETIMEDOUT);
        EXPECT_GE(elapsed_us + TEST_TIMEOUT_GRANULARITY_US, (cat_msec_t) timeout * 1000)
            << "returned after " << elapsed_us << "us, before the " << timeout << "ms it was given";

        /* a stream socket whose peer stays silent */
        cat_socket_t listener;
        ASSERT_EQ(cat_socket_create(&listener, CAT_SOCKET_TYPE_TCP4), &listener);
        DEFER(cat_socket_close(&listener));
        ASSERT_TRUE(cat_socket_bind_to(&listener, CAT_STRL(TEST_LISTEN_IPV4), 0));
        ASSERT_TRUE(cat_socket_listen(&listener, TEST_SERVER_BACKLOG));
        cat_socket_t stream;
        ASSERT_EQ(cat_socket_create(&stream, CAT_SOCKET_TYPE_TCP), &stream);
        DEFER(cat_socket_close(&stream));
        ASSERT_TRUE(cat_socket_connect_to(&stream, CAT_STRL(TEST_LISTEN_IPV4), cat_socket_get_sock_port(&listener)));
        cat_socket_t accepted;
        ASSERT_EQ(cat_socket_create(&accepted, CAT_SOCKET_TYPE_TCP), &accepted);
        DEFER(cat_socket_close(&accepted));
        ASSERT_TRUE(cat_socket_accept(&listener, &accepted));
        char stream_buffer[16];
        begin = cat_time_nsec();
        read_n = cat_socket_read_ex(&stream, stream_buffer, sizeof(stream_buffer), timeout);
        elapsed_us = (cat_time_nsec() - begin) / 1000;
        ASSERT_LT(read_n, 0);
        ASSERT_EQ(cat_get_last_error_code(), CAT_ETIMEDOUT);
        EXPECT_GE(elapsed_us + TEST_TIMEOUT_GRANULARITY_US, (cat_msec_t) timeout * 1000)
            << "returned after " << elapsed_us << "us, before the " << timeout << "ms it was given";
    }
}

TEST(cat_socket, open_os_socket)
{
    TEST_REQUIRE(echo_tcp_server != nullptr, cat_socket, echo_tcp_server);

    for (auto n = 0; n < 2; n++) {
        cat_socket_t echo_client2;
        cat_os_socket_t os_socket;

        // create an os socket SOCKET / fd int
        os_socket = socket(AF_INET, SOCK_STREAM, 0);
        ASSERT_NE(os_socket, CAT_OS_INVALID_SOCKET);
#ifdef CAT_OS_WIN
        DEFER(closesocket(os_socket));
#else
        DEFER(close(os_socket));
#endif
        if (n == 0) {
            sockaddr_in addr;
            addr.sin_family = AF_INET;
            addr.sin_port = htons(echo_tcp_server_port);
            addr.sin_addr.s_addr = inet_addr(echo_tcp_server_ip);

            ASSERT_EQ(connect(os_socket, (struct sockaddr *)&addr, sizeof(addr)), 0);
        }

        ASSERT_EQ(cat_socket_create(&echo_client2, CAT_SOCKET_TYPE_TCP), &echo_client2);
        ASSERT_TRUE(cat_socket_open_os_socket(&echo_client2, os_socket));
        DEFER(cat_socket_close(&echo_client2));
        if (n == 1) {
            char buffer[1];
            ASSERT_EQ(cat_socket_recv(&echo_client2, buffer, sizeof(buffer)), -1);
            ASSERT_EQ(cat_get_last_error_code(), CAT_ENOTCONN);
            ASSERT_TRUE(cat_socket_connect_to(&echo_client2, echo_tcp_server_ip, echo_tcp_server_ip_length, echo_tcp_server_port));
        }

        echo_stream_client_tests(&echo_client2);
    }
}

// TODO: use cat_socket_copy() + cat_socket_close()
// TEST(cat_socket, move)
// {
//     TEST_REQUIRE(echo_tcp_server != nullptr, cat_socket, echo_tcp_server);
//     cat_socket_t echo_client;
//     cat_socket_t echo_client2;

//     ASSERT_EQ(cat_socket_create(&echo_client, CAT_SOCKET_TYPE_TCP), &echo_client);
//     DEFER(if (cat_socket_is_available(&echo_client)) { cat_socket_close(&echo_client); });
//     ASSERT_TRUE(cat_socket_connect_to(&echo_client, echo_tcp_server_ip, echo_tcp_server_ip_length, echo_tcp_server_port));
//     ASSERT_TRUE(cat_socket_move(&echo_client, &echo_client2));
//     DEFER(cat_socket_close(&echo_client2));
//     ASSERT_FALSE(cat_socket_is_available(&echo_client));
//     ASSERT_TRUE(cat_socket_is_available(&echo_client2));
//     {
//         wait_group wg;
//         co([&] {
//             wg++;
//             DEFER(wg--);
//             echo_stream_client_tests(&echo_client2);
//         });
//         ASSERT_FALSE(cat_socket_move(&echo_client2, &echo_client));
//         ASSERT_TRUE(cat_socket_move(&echo_client2, &echo_client2));
//     }
// }

TEST(cat_socket, pipe)
{
    cat_socket_t read_pipe, write_pipe;
    cat_os_fd_t fds[2];
    std::string random = get_random_bytes(TEST_BUFFER_SIZE_STD - 1);
    char buffer[TEST_BUFFER_SIZE_STD];
    ASSERT_TRUE(cat_pipe(fds, CAT_PIPE_FLAG_NONBLOCK, CAT_PIPE_FLAG_NONBLOCK));
    ASSERT_EQ(cat_socket_create(&read_pipe, CAT_SOCKET_TYPE_PIPE), &read_pipe);
    ASSERT_TRUE(cat_socket_open_os_fd(&read_pipe, fds[0]));
    DEFER(cat_socket_close(&read_pipe));
    ASSERT_EQ(cat_socket_create(&write_pipe, CAT_SOCKET_TYPE_PIPE), &write_pipe);
    ASSERT_TRUE(cat_socket_open_os_fd(&write_pipe, fds[1]));
    DEFER(cat_socket_close(&write_pipe));
    ASSERT_TRUE(cat_socket_send(&write_pipe, random.c_str(), random.length() + 1));
    ASSERT_EQ(cat_socket_read(&read_pipe, CAT_STRS(buffer)), random.length() + 1);
    ASSERT_STREQ(buffer, random.c_str());
}

TEST(cat_socket, dump_all_and_close_all)
{
    // TODO: now all sockets are unavailable
    cat_socket_t *tcp_socket = cat_socket_create(nullptr, CAT_SOCKET_TYPE_TCP);
    ASSERT_NE(nullptr, tcp_socket);
    DEFER(cat_socket_close(tcp_socket));

    cat_socket_t *udp_socket = cat_socket_create(nullptr, CAT_SOCKET_TYPE_UDP);
    ASSERT_NE(nullptr, udp_socket);
    DEFER(cat_socket_close(udp_socket));

    cat_socket_t *pipe_socket = cat_socket_create(nullptr, CAT_SOCKET_TYPE_PIPE);
    ASSERT_NE(nullptr, pipe_socket);
    DEFER(cat_socket_close(pipe_socket));

    cat_socket_t *tty_socket = nullptr;
    if (uv_guess_handle(CAT_STDOUT_FILENO) == UV_TTY) {
        tty_socket = cat_socket_create(nullptr, CAT_SOCKET_TYPE_STDOUT);
        ASSERT_NE(nullptr, tty_socket);
    }
    DEFER(if (tty_socket != nullptr) { cat_socket_close(tty_socket); });

    /* test dump all */
    {
        testing::internal::CaptureStdout();
        cat_socket_dump_all();
        std::string output = testing::internal::GetCapturedStdout();
        ASSERT_NE(output.find("TCP"), std::string::npos);
        ASSERT_NE(output.find("UDP"), std::string::npos);
        ASSERT_TRUE(output.find("PIPE") != std::string::npos);
        if (uv_guess_handle(CAT_STDOUT_FILENO) == UV_TTY) {
            ASSERT_TRUE(output.find("TTY") != std::string::npos || output.find("STDOUT") != std::string::npos);
        }
    }

    /* test close all */
    {
        cat_socket_close_all();
        ASSERT_TRUE(cat_coroutine_wait_all());
        testing::internal::CaptureStdout();
        cat_socket_dump_all();
        std::string output = testing::internal::GetCapturedStdout();
        ASSERT_EQ(output.find("TCP"), std::string::npos);
        ASSERT_EQ(output.find("UDP"), std::string::npos);
        ASSERT_TRUE(output.find("PIPE") == std::string::npos);
        if (uv_guess_handle(CAT_STDOUT_FILENO) == UV_TTY) {
            ASSERT_TRUE(output.find("TTY") == std::string::npos && output.find("STDOUT") == std::string::npos);
        }
    }
}

TEST(cat_socket, open_socket_preserves_connection)
{
    cat_socket_t server, client, connection, alias;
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
    ASSERT_EQ(cat_socket_create(&alias, CAT_SOCKET_TYPE_TCP4), &alias);
    DEFER(cat_socket_close(&alias));
    cat_socket_id_t id = cat_socket_get_id(&alias);
    ASSERT_TRUE(cat_socket_open_socket(&alias, &client));
    ASSERT_EQ(cat_socket_get_id(&alias), id);
    ASSERT_EQ(cat_socket_get_fd(&alias), cat_socket_get_fd(&client));
    ASSERT_TRUE(cat_socket_open_socket(&alias, &client));
    ASSERT_TRUE(cat_socket_close(&client));

    // Closing one reference preserves the shared connection for the remaining reference.
    ASSERT_TRUE(cat_socket_is_established(&alias));
    ASSERT_TRUE(cat_socket_send(&alias, CAT_STRL("shared")));
    char buffer[CAT_STRLEN("shared")];
    ASSERT_EQ(cat_socket_read(&connection, buffer, sizeof(buffer)), sizeof(buffer));
    ASSERT_EQ(std::string(buffer, sizeof(buffer)), "shared");
    ASSERT_TRUE(cat_socket_send(&connection, buffer, sizeof(buffer)));
    ASSERT_EQ(cat_socket_read(&alias, buffer, sizeof(buffer)), sizeof(buffer));
    ASSERT_EQ(std::string(buffer, sizeof(buffer)), "shared");
}

/* Park a read on a handle that shares its internal socket with another handle.
 * Returns the connecting peer so the caller keeps the connection alive. */
TEST(cat_socket, close_cancels_pending_read_of_shared_internal)
{
    cat_socket_t server, client, connection, alias;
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

    /* share the connection with a second handle; the internal socket is refcounted */
    ASSERT_EQ(cat_socket_create(&alias, CAT_SOCKET_TYPE_TCP4), &alias);
    DEFER(if (cat_socket_is_available(&alias)) { cat_socket_close(&alias); });
    ASSERT_TRUE(cat_socket_open_socket(&alias, &connection));

    /* the client sends nothing, so this read parks on the shared internal socket */
    bool read_done = false;
    ssize_t read_result = 0;
    cat_errno_t read_error = 0;
    testing::wait_group read_group;
    co([&] {
        read_group++;
        DEFER(read_group--);
        char buffer[16];
        read_result = cat_socket_recv(&alias, buffer, sizeof(buffer));
        read_error = cat_get_last_error_code();
        read_done = true;
    });
    ASSERT_FALSE(read_done);
    ASSERT_EQ(cat_socket_get_io_state(&alias), CAT_SOCKET_IO_FLAG_READ);

    /* Closing the handle that started the read must cancel it, even though the
     * sibling reference keeps the internal socket open and the transport alive.
     * Without the cancel the reader stays parked until its own timeout, so a
     * short wait is enough to tell the two apart. */
    ASSERT_TRUE(cat_socket_close(&alias));
    bool cancelled = read_group(1000);
    /* Close the remaining reference first: that is what unblocks the reader when
     * the cancel is missing, so a failed assertion cannot leave it parked. */
    ASSERT_TRUE(cat_socket_close(&connection));
    ASSERT_TRUE(read_group(TEST_IO_TIMEOUT));
    ASSERT_TRUE(read_done);
    ASSERT_LE(read_result, 0);
    ASSERT_EQ(read_error, CAT_ECANCELED);
    ASSERT_TRUE(cancelled) << "a close must cancel the reads its own handle started";
}

TEST(cat_socket, close_keeps_pending_read_of_other_handle)
{
    cat_socket_t server, client, connection, alias;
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

    ASSERT_EQ(cat_socket_create(&alias, CAT_SOCKET_TYPE_TCP4), &alias);
    DEFER(if (cat_socket_is_available(&alias)) { cat_socket_close(&alias); });
    ASSERT_TRUE(cat_socket_open_socket(&alias, &connection));

    bool read_done = false;
    testing::wait_group read_group;
    co([&] {
        read_group++;
        DEFER(read_group--);
        char buffer[16];
        (void) cat_socket_recv(&alias, buffer, sizeof(buffer));
        read_done = true;
    });
    ASSERT_FALSE(read_done);
    ASSERT_EQ(cat_socket_get_io_state(&alias), CAT_SOCKET_IO_FLAG_READ);

    /* Closing the sibling reference must leave this handle's read alone: the
     * handle that started it is still open and the read is a normal wait. */
    ASSERT_TRUE(cat_socket_close(&connection));
    ASSERT_FALSE(read_group(1000)) << "closing another reference must not cancel this handle's pending read";
    ASSERT_FALSE(read_done);
    ASSERT_EQ(cat_socket_get_io_state(&alias), CAT_SOCKET_IO_FLAG_READ);

    /* the read is still parked, so closing its own handle cancels it normally */
    ASSERT_TRUE(cat_socket_close(&alias));
    ASSERT_TRUE(read_group(TEST_IO_TIMEOUT));
    ASSERT_TRUE(read_done);
}

TEST(cat_socket, close_cancels_pending_accept_of_shared_internal)
{
    cat_socket_t server, alias;
    ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
    DEFER(if (cat_socket_is_available(&server)) { cat_socket_close(&server); });
    ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
    ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));

    /* a second handle can accept on the same listening transport */
    ASSERT_EQ(cat_socket_create(&alias, CAT_SOCKET_TYPE_TCP4), &alias);
    DEFER(if (cat_socket_is_available(&alias)) { cat_socket_close(&alias); });
    ASSERT_TRUE(cat_socket_open_socket(&alias, &server));

    /* nothing ever connects, so the accept stays parked */
    bool accept_done = false;
    cat_errno_t accept_error = 0;
    testing::wait_group accept_group;
    co([&] {
        accept_group++;
        DEFER(accept_group--);
        cat_socket_t connection;
        if (!cat_socket_create(&connection, CAT_SOCKET_TYPE_TCP)) {
            accept_done = true;
            return;
        }
        (void) cat_socket_accept(&alias, &connection);
        accept_error = cat_get_last_error_code();
        if (cat_socket_is_available(&connection)) {
            cat_socket_close(&connection);
        }
        accept_done = true;
    });
    ASSERT_FALSE(accept_done);
    ASSERT_EQ(cat_socket_get_io_state(&alias), CAT_SOCKET_IO_FLAG_ACCEPT);

    /* Closing the handle that started the accept must cancel it, even though the
     * sibling keeps the listening transport open. */
    ASSERT_TRUE(cat_socket_close(&alias));
    bool cancelled = accept_group(1000);
    ASSERT_TRUE(cat_socket_close(&server));

    ASSERT_TRUE(accept_group(TEST_IO_TIMEOUT));
    ASSERT_TRUE(accept_done);
    ASSERT_EQ(accept_error, CAT_ECANCELED);
    ASSERT_TRUE(cancelled) << "a close must cancel the accept its own handle started";
}

TEST(cat_socket, close_keeps_pending_accept_of_other_handle)
{
    cat_socket_t server, alias;
    ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
    DEFER(if (cat_socket_is_available(&server)) { cat_socket_close(&server); });
    ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
    ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));

    ASSERT_EQ(cat_socket_create(&alias, CAT_SOCKET_TYPE_TCP4), &alias);
    DEFER(if (cat_socket_is_available(&alias)) { cat_socket_close(&alias); });
    ASSERT_TRUE(cat_socket_open_socket(&alias, &server));

    bool accept_done = false;
    testing::wait_group accept_group;
    co([&] {
        accept_group++;
        DEFER(accept_group--);
        cat_socket_t connection;
        if (!cat_socket_create(&connection, CAT_SOCKET_TYPE_TCP)) {
            accept_done = true;
            return;
        }
        (void) cat_socket_accept(&alias, &connection);
        if (cat_socket_is_available(&connection)) {
            cat_socket_close(&connection);
        }
        accept_done = true;
    });
    ASSERT_FALSE(accept_done);
    ASSERT_EQ(cat_socket_get_io_state(&alias), CAT_SOCKET_IO_FLAG_ACCEPT);

    /* the accept was started by alias, so closing the sibling leaves it parked */
    ASSERT_TRUE(cat_socket_close(&server));
    ASSERT_FALSE(accept_group(1000)) << "closing another reference must not cancel this handle's pending accept";
    ASSERT_FALSE(accept_done);

    ASSERT_TRUE(cat_socket_close(&alias));
    ASSERT_TRUE(accept_group(TEST_IO_TIMEOUT));
    ASSERT_TRUE(accept_done);
}

TEST(cat_socket, sockaddr_get_address_rejects_a_local_address_shorter_than_the_header)
{
    cat_sockaddr_union_t address;
    /* no terminator anywhere, so a length underflow would run past the structure */
    memset(&address, 'A', sizeof(address));
    address.common.sa_family = AF_LOCAL;
    char buffer[64];
    size_t buffer_size = sizeof(buffer);

    ASSERT_FALSE(cat_sockaddr_get_address(&address.common, 1, buffer, &buffer_size));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);
}
