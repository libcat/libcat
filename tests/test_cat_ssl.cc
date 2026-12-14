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
#ifdef CAT_SSL

# define checkOpenSSL(failcond) \
    do { \
        if (failcond) { \
            long err = ERR_get_error(); \
            char buf[256]; \
            ERR_error_string_n(err, buf, sizeof(buf)); \
            fprintf(stderr, __FILE__ ":%d OpenSSL error: %s\n", __LINE__, buf); \
            return cat_false; \
        } \
    } while (0)

TEST(cat_ssl, remote_https_server)
{
    SKIP_IF_OFFLINE();
    cat_socket_t *socket;
    char buffer[TEST_BUFFER_SIZE_STD];
    ssize_t nread;

    socket = cat_socket_create(nullptr, CAT_SOCKET_TYPE_TCP);
    ASSERT_NE(socket, nullptr);
    DEFER(cat_socket_close(socket));

    ASSERT_TRUE(cat_socket_connect_to(socket, TEST_REMOTE_HTTPS_SERVER));
    cat_socket_crypto_options_t options;
    cat_socket_crypto_options_init(&options, cat_true);
    // Windows uses its certificate store unless a CA file is supplied explicitly.
    options.ca_file = getenv("LIBCAT_TEST_CERT_FILE");
    options.peer_name = TEST_REMOTE_HTTPS_SERVER_HOST;
    ASSERT_TRUE(cat_socket_enable_crypto(socket, &options))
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
    ASSERT_TRUE(cat_socket_send(socket, request, strlen(request)));
    std::string response;
    do {
        nread = cat_socket_recv(socket, CAT_STRS(buffer));
        ASSERT_GE(nread, 0);
        response.append(buffer, static_cast<size_t>(nread));
        CAT_LOG_DEBUG(TEST_SOCKET, "Data[%zd]: %.*s", nread, (int) nread, buffer);
    } while (nread != 0 && response.find(TEST_REMOTE_HTTPS_SERVER_KEYWORD) == std::string::npos);
    ASSERT_NE(response.find(TEST_REMOTE_HTTPS_SERVER_KEYWORD), std::string::npos);
}

typedef struct test_load_cert_s {
    const char *caCert;
    const char *caKey;
    const char *severCert;
    const char *severKey;
    const char *clientCert;
    const char *clientKey;
} test_load_cert_t;

static cat_bool_t load_cert_test_callback(cat_ssl_context_t *context, cat_socket_crypto_options_t *options)
{
    BIO *bio;
    X509 *x;
    EVP_PKEY *pkey;
    test_load_cert_t *certs = (test_load_cert_t *)options->context;
    if (!certs || !certs->caCert || !certs->caKey || !certs->severCert || !certs->severKey) {
        // never here
        return cat_false;
    }

    bio = BIO_new(BIO_s_mem());
    checkOpenSSL(bio == nullptr);
    DEFER(BIO_free(bio));

    // load private key
    pkey = EVP_PKEY_new();
    (void) BIO_seek(bio, 0);
    checkOpenSSL(BIO_write(bio, certs->severKey, strlen(certs->severKey)) <= 0);
    (void) BIO_seek(bio, 0);
    pkey = PEM_read_bio_PrivateKey(bio, &pkey, nullptr, nullptr);
    checkOpenSSL(pkey == nullptr);
    DEFER(EVP_PKEY_free(pkey));

    x = X509_new();
    DEFER(X509_free(x));

    // load server cert
    (void) BIO_seek(bio, 0);
    checkOpenSSL(BIO_write(bio, certs->severCert, strlen(certs->severCert)) <= 0);
    (void) BIO_seek(bio, 0);
    x = PEM_read_bio_X509(bio, &x, nullptr, nullptr);
    checkOpenSSL(x == nullptr);

    // use server cert
    checkOpenSSL(SSL_CTX_use_certificate(context->ctx, x) != 1);

    X509_free(x);
    x = X509_new();

    // load ca cert
    (void) BIO_seek(bio, 0);
    checkOpenSSL(BIO_write(bio, certs->caCert, strlen(certs->caCert)) <= 0);
    (void) BIO_seek(bio, 0);
    x = PEM_read_bio_X509(bio, &x, nullptr, nullptr);
    checkOpenSSL(x == nullptr);

    // add ca cert (with add1 +1 refcount)
    checkOpenSSL(SSL_CTX_add1_chain_cert(context->ctx, x) != 1);

    // rewind
    (void) BIO_seek(bio, 0);

    checkOpenSSL(SSL_CTX_use_PrivateKey(context->ctx, pkey) != 1);

    checkOpenSSL(SSL_CTX_check_private_key(context->ctx) != 1);

    return cat_true;
}

static cat_bool_t load_ca_test_callback(cat_ssl_context_t *context, cat_socket_crypto_options_t *options)
{
    // printf("load_ca_test_callback\n");
    test_load_cert_t *certs = (test_load_cert_t *)options->context;
    if (!certs || !certs->caCert) {
        // never here
        return cat_false;
    }

    BIO *bio;
    X509 *cert;
    X509_STORE *cert_store;

    cert_store = SSL_CTX_get_cert_store(context->ctx);
    checkOpenSSL(cert_store == nullptr);

    bio = BIO_new(BIO_s_mem());
    checkOpenSSL(bio == nullptr);
    DEFER(BIO_free(bio));

    checkOpenSSL(BIO_write(bio, certs->caCert, strlen(certs->caCert)) <= 0);
    (void) BIO_seek(bio, 0);

    cert = X509_new();
    DEFER(X509_free(cert));
    cert = PEM_read_bio_X509(bio, &cert, nullptr, nullptr);
    checkOpenSSL(cert == nullptr);

    int ret = X509_STORE_add_cert(cert_store, cert);
    checkOpenSSL(ret != 1);

    return cat_true;
}

TEST(cat_ssl, load_certs)
{
    cat_socket_t *clientSocket, *serverSocket;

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

    test_load_cert_t certs = {
        .caCert = strdup(publicCAPair->certPEMString().c_str()),
        .caKey = strdup(publicCAPair->privKeyPEMString().c_str()),
        .severCert = strdup(serverPair->certPEMString().c_str()),
        .severKey = strdup(serverPair->privKeyPEMString().c_str()),
        .clientCert = nullptr,
        .clientKey = nullptr
    };
    DEFER([certs] {
        free((void *)certs.caCert);
        free((void *)certs.caKey);
        free((void *)certs.severCert);
        free((void *)certs.severKey);
    }());

    serverSocket = cat_socket_create(nullptr, CAT_SOCKET_TYPE_TCP);
    ASSERT_NE(serverSocket, nullptr);
    DEFER(cat_socket_close(serverSocket));
    ASSERT_TRUE(cat_socket_bind_to(serverSocket, CAT_STRL(TEST_LISTEN_IPV4), 0));
    ASSERT_TRUE(cat_socket_listen(serverSocket, TEST_SERVER_BACKLOG));

    cat_socket_t *connSocket = cat_socket_create(nullptr, cat_socket_get_simple_type(serverSocket));
    co([serverSocket, connSocket, certs] {
        ASSERT_TRUE(cat_socket_accept(serverSocket, connSocket));
        DEFER(cat_socket_close(connSocket));
        cat_socket_crypto_options_t options;
        cat_socket_crypto_options_init(&options, false);
        options.context = (void *)&certs;
        options.load_certificate = load_cert_test_callback;
        ASSERT_TRUE(cat_socket_enable_crypto(connSocket, &options));
        char buffer[TEST_BUFFER_SIZE_STD];
        ASSERT_EQ(cat_socket_recv(connSocket, CAT_STRS(buffer)), 6);
    });

    // cat_time_sleep(5);

    clientSocket = cat_socket_create(nullptr, CAT_SOCKET_TYPE_TCP);
    ASSERT_NE(clientSocket, nullptr);
    DEFER(cat_socket_close(clientSocket));
    ASSERT_TRUE(
        cat_socket_connect_to(clientSocket, CAT_STRL(TEST_LISTEN_IPV4), cat_socket_get_port(serverSocket, false)));
    // ASSERT_TRUE(cat_socket_connect_to(clientSocket, CAT_STRL(TEST_LISTEN_IPV4), 1443));
    cat_socket_crypto_options_t options;
    cat_socket_crypto_options_init(&options, true);
    options.ca_file = "."; // must fail
    options.context = (void *)&certs;
    options.load_ca = load_ca_test_callback;
    options.peer_name = "localhost";
    ASSERT_TRUE(cat_socket_enable_crypto(clientSocket, &options));
    ASSERT_TRUE(cat_socket_send(clientSocket, "hello!", 6));
}

TEST(cat_ssl, x509utils)
{
    X509KeyCertPairConfig caConfig = {
        {"keyType", "RSA4096"},
        {"C", "CN"},
        {"O", "TestCA"},
        {"CN", "TestCA"},
        {"notBeforeOffsetSeconds", 0},
        {"notAfterOffsetSeconds", 365 * 86400 /* 1 year */},
        {"keyUsage", "critical,digitalSignature,keyEncipherment,keyAgreement"},
        {"extKeyUsage", "critical,serverAuth,clientAuth"},
        {"basicConstraints", "critical,CA:TRUE"},
    };
    auto caPair = X509KeyCertPair::create(caConfig);
    ASSERT_NE(caPair, nullptr);
    ASSERT_GT(caPair->privKeyPEMString().length(), 0);
    ASSERT_GT(caPair->privKeyPEMString("123456").length(), 0);
    ASSERT_GT(caPair->certPEMString().length(), 0);
    auto caPEMsPath = caPair->exportPEMs();
    ASSERT_NE(caPEMsPath.key, nullptr);
    ASSERT_NE(caPEMsPath.cert, nullptr);
    ASSERT_TRUE(file_exists(caPEMsPath.key));
    ASSERT_TRUE(file_exists(caPEMsPath.cert));
    ASSERT_THROW(caPair->exportPEMs("123456"), std::runtime_error);

    X509KeyCertPairConfig serverConfig = {
        {"issuer", std::shared_ptr<X509KeyCertPair>(caPair)},
        {"keyType", "RSA2048"},
        {"C", "CN"},
        {"O", "Test"},
        {"CN", "localhost"},
        {"notBeforeOffsetSeconds", 0},
        {"notAfterOffsetSeconds", 30 * 86400 /* 30 days */},
        {"keyUsage", "critical,digitalSignature,dataEncipherment"},
        {"extKeyUsage", "critical,serverAuth"},
        {"basicConstraints", "critical,CA:FALSE"},
        {"subjectAltName", "DNS:localhost,IP:127.0.0.1"},
    };
    auto serverPair = X509KeyCertPair::create(serverConfig);
    ASSERT_NE(serverPair, nullptr);
    ASSERT_GT(serverPair->privKeyPEMString().length(), 0);
    ASSERT_GT(serverPair->privKeyPEMString("123456").length(), 0);
    ASSERT_GT(serverPair->certPEMString().length(), 0);
    auto serverPEMsPath = serverPair->exportPEMs();
    ASSERT_NE(serverPEMsPath.key, nullptr);
    ASSERT_NE(serverPEMsPath.cert, nullptr);
    ASSERT_TRUE(file_exists(serverPEMsPath.key));
    ASSERT_TRUE(file_exists(serverPEMsPath.cert));

    X509KeyCertPairConfig clientConfig = {
        {"issuer", std::shared_ptr<X509KeyCertPair>(caPair)},
        {"C", "CN"},
        {"O", "Test"},
        {"CN", "client"},
        {"notBeforeOffsetSeconds", 0},
        {"notAfterOffsetSeconds", 30 * 86400 /* 30 days */},
        {"keyUsage", "critical,digitalSignature,dataEncipherment"},
        {"extKeyUsage", "critical,clientAuth"},
        {"basicConstraints", "critical,CA:FALSE"},
        {"subjectAltName", "DNS:localhost,IP:127.0.0.2"},
    };
    auto has_ec_curve = [](const char *name) -> bool {
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
        int nid = OBJ_txt2nid(name);
        if (nid == NID_undef) {
            return false;
        }
        EC_GROUP *group = EC_GROUP_new_by_curve_name(nid);
        if (group == nullptr) {
            ERR_clear_error();
            return false;
        }
        EC_GROUP_free(group);
        return true;
#else
        (void) name;
        return false;
#endif
    };
    if (has_ec_curve("SM2")) {
        clientConfig["keyType"] = "ECSM2";
    } else if (has_ec_curve("secp384r1")) {
        clientConfig["keyType"] = "ECsecp384r1";
    } else {
        clientConfig["keyType"] = "RSA2048";
    }
    auto clientPair = X509KeyCertPair::create(clientConfig);
    ASSERT_NE(clientPair, nullptr);
    ASSERT_GT(clientPair->privKeyPEMString().length(), 0);
    ASSERT_GT(clientPair->privKeyPEMString("123456").length(), 0);
    ASSERT_GT(clientPair->certPEMString().length(), 0);
    auto clientPEMsPath = clientPair->exportPEMs();
    std::string clientKeyPath = clientPEMsPath.key;
    std::string clientCertPath = clientPEMsPath.cert;
    ASSERT_TRUE(file_exists(clientPEMsPath.key));
    ASSERT_TRUE(file_exists(clientPEMsPath.cert));
    clientPair.reset();
    // check if clientKeyPath released
    ASSERT_FALSE(file_exists(clientKeyPath.c_str()));
    ASSERT_FALSE(file_exists(clientCertPath.c_str()));

    auto myPrivKey = EVP_RSA_gen(3072);
    X509KeyCertPairConfig myConfig = {
        {"issuer", std::shared_ptr<X509KeyCertPair>(caPair)},
        {"pkey", myPrivKey},
        {"C", "CN"},
        {"O", "Test"},
        {"CN", "client2"},
        {"notBeforeOffsetSeconds", 0},
        {"notAfterOffsetSeconds", 30 * 86400 /* 30 days */},
        {"keyUsage", "critical,digitalSignature,dataEncipherment"},
        {"extKeyUsage", "critical,clientAuth"},
        {"basicConstraints", "critical,CA:FALSE"},
        {"subjectAltName", "DNS:client2,IP:127.0.0.3"},
    };
    auto myPair = X509KeyCertPair::create(myConfig);
    ASSERT_NE(myPair, nullptr);
    ASSERT_GT(myPair->privKeyPEMString().length(), 0);
    ASSERT_GT(myPair->privKeyPEMString("123456").length(), 0);
    ASSERT_GT(myPair->certPEMString().length(), 0);
    auto myPEMsPath = myPair->exportPEMs();
    ASSERT_NE(myPEMsPath.key, nullptr);
    ASSERT_NE(myPEMsPath.cert, nullptr);
    ASSERT_TRUE(file_exists(myPEMsPath.key));
    ASSERT_TRUE(file_exists(myPEMsPath.cert));
    ASSERT_THROW(myPair->exportPEMs("123456"), std::runtime_error);
}

TEST(cat_ssl, enable_crypto)
{
    auto publicCAPath = publicCAPair->exportPEMs();

    X509KeyCertPairConfig caConfig = {
        {"keyType", "RSA4096"},
        {"C", "CN"},
        {"O", "TestCA"},
        {"CN", "TestCA"},
        {"notBeforeOffsetSeconds", 0},
        {"notAfterOffsetSeconds", 365 * 86400 /* 1 year */},
        {"keyUsage", "critical,digitalSignature,keyCertSign"},
        {"basicConstraints", "critical,CA:TRUE"},
    };
    auto anotherCAPair = X509KeyCertPair::create(caConfig);
    ASSERT_NE(anotherCAPair, nullptr);
    auto anotherPEMsPath = anotherCAPair->exportPEMs();
    ASSERT_NE(anotherPEMsPath.key, nullptr);
    ASSERT_NE(anotherPEMsPath.cert, nullptr);
    ASSERT_TRUE(file_exists(anotherPEMsPath.key));
    ASSERT_TRUE(file_exists(anotherPEMsPath.cert));

    X509KeyCertPairConfig serverConfig = {
        {"issuer", publicCAPair},
        {"keyType", "RSA2048"},
        {"C", "CN"},
        {"O", "Test"},
        {"CN", "localhost"},
        {"notBeforeOffsetSeconds", 0},
        {"notAfterOffsetSeconds", 30 * 86400 /* 30 days */},
        {"keyUsage", "critical,digitalSignature,dataEncipherment"},
        {"extKeyUsage", "critical,serverAuth"},
        {"basicConstraints", "critical,CA:FALSE"},
        {"subjectAltName", "DNS:localhost,IP:127.0.0.1"},
    };
    auto serverPair = X509KeyCertPair::create(serverConfig);
    ASSERT_NE(serverPair, nullptr);
    auto serverPEMsPath = serverPair->exportPEMs();
    ASSERT_NE(serverPEMsPath.key, nullptr);
    ASSERT_NE(serverPEMsPath.cert, nullptr);
    ASSERT_TRUE(file_exists(serverPEMsPath.key));
    ASSERT_TRUE(file_exists(serverPEMsPath.cert));
    // get cert fingerprints
    unsigned char server_md5_fingerprint[EVP_MAX_MD_SIZE];
    unsigned char server_md5_fingerprint_bad[EVP_MAX_MD_SIZE];
    unsigned char server_sha1_fingerprint[EVP_MAX_MD_SIZE];
    unsigned char server_sha1_fingerprint_bad[EVP_MAX_MD_SIZE];
    unsigned char server_sha256_fingerprint[EVP_MAX_MD_SIZE];
    unsigned char server_sha256_fingerprint_bad[EVP_MAX_MD_SIZE];
    unsigned int len;
    len = 16;
    serverPair->getFingerprint(server_md5_fingerprint, &len, "md5");
    ASSERT_EQ(len, 16);
    len = 20;
    serverPair->getFingerprint(server_sha1_fingerprint, &len, "sha1");
    ASSERT_EQ(len, 20);
    len = 32;
    serverPair->getFingerprint(server_sha256_fingerprint, &len, "sha256");
    ASSERT_EQ(len, 32);
    memcpy(server_md5_fingerprint_bad, server_md5_fingerprint, 16);
    server_md5_fingerprint_bad[0] = ~server_md5_fingerprint_bad[0];
    memcpy(server_sha1_fingerprint_bad, server_sha1_fingerprint, 20);
    server_sha1_fingerprint_bad[0] = ~server_sha1_fingerprint_bad[0];
    memcpy(server_sha256_fingerprint_bad, server_sha256_fingerprint, 32);
    server_sha256_fingerprint_bad[0] = ~server_sha256_fingerprint_bad[0];

    X509KeyCertPairConfig clientConfig = {
        {"issuer", publicCAPair},
        {"keyType", "RSA2048"},
        {"C", "CN"},
        {"O", "Test"},
        {"CN", "client"},
        {"notBeforeOffsetSeconds", 0},
        {"notAfterOffsetSeconds", 30 * 86400 /* 30 days */},
        {"keyUsage", "critical,digitalSignature,dataEncipherment"},
        {"extKeyUsage", "critical,clientAuth"},
        {"basicConstraints", "critical,CA:FALSE"},
        {"subjectAltName", "DNS:client,IP:127.0.0.1"},
    };
    auto clientPair = X509KeyCertPair::create(clientConfig);
    ASSERT_NE(clientPair, nullptr);
    auto clientPEMsPath = clientPair->exportPEMs();
    ASSERT_NE(clientPEMsPath.key, nullptr);
    ASSERT_NE(clientPEMsPath.cert, nullptr);
    ASSERT_TRUE(file_exists(clientPEMsPath.key));
    ASSERT_TRUE(file_exists(clientPEMsPath.cert));
    // get cert fingerprints
    unsigned char client_sha1_fingerprint[EVP_MAX_MD_SIZE];
    unsigned char client_sha1_fingerprint_bad[EVP_MAX_MD_SIZE];
    len = 20;
    clientPair->getFingerprint(client_sha1_fingerprint, &len, "sha1");
    ASSERT_EQ(len, 20);
    memcpy(client_sha1_fingerprint_bad, client_sha1_fingerprint, 20);
    client_sha1_fingerprint_bad[0] = ~client_sha1_fingerprint_bad[0];

    X509KeyCertPairConfig anotherClientConfig = {
        {"issuer", anotherCAPair},
        {"keyType", "RSA2048"},
        {"C", "CN"},
        {"O", "Test"},
        {"CN", "client"},
        {"notBeforeOffsetSeconds", 0},
        {"notAfterOffsetSeconds", 30 * 86400 /* 30 days */},
        {"keyUsage", "critical,digitalSignature,dataEncipherment"},
        {"extKeyUsage", "critical,clientAuth"},
        {"basicConstraints", "critical,CA:FALSE"},
        {"subjectAltName", "DNS:client,IP:127.0.0.1"},
    };
    auto anotherClientPair = X509KeyCertPair::create(anotherClientConfig);
    ASSERT_NE(anotherClientPair, nullptr);
    auto anotherClientPEMsPath = anotherClientPair->exportPEMs();
    ASSERT_NE(anotherClientPEMsPath.key, nullptr);
    ASSERT_NE(anotherClientPEMsPath.cert, nullptr);
    ASSERT_TRUE(file_exists(anotherClientPEMsPath.key));
    ASSERT_TRUE(file_exists(anotherClientPEMsPath.cert));

    X509KeyCertPairConfig selfsignedConfig = {
        {"keyType", "RSA2048"},
        {"C", "CN"},
        {"O", "Test"},
        {"CN", "localhost"},
        {"notBeforeOffsetSeconds", 0},
        {"notAfterOffsetSeconds", 30 * 86400 /* 30 days */},
        {"keyUsage", "critical,digitalSignature,dataEncipherment"},
        {"extKeyUsage", "critical,serverAuth"},
        {"basicConstraints", "critical,CA:FALSE"},
        {"subjectAltName", "DNS:localhost,IP:127.0.0.1"},
    };
    auto selfsignedPair = X509KeyCertPair::create(selfsignedConfig);
    ASSERT_NE(selfsignedPair, nullptr);
    auto selfsignedPEMsPath = selfsignedPair->exportPEMs();
    ASSERT_NE(selfsignedPEMsPath.key, nullptr);
    ASSERT_NE(selfsignedPEMsPath.cert, nullptr);
    ASSERT_TRUE(file_exists(selfsignedPEMsPath.key));
    ASSERT_TRUE(file_exists(selfsignedPEMsPath.cert));

    // default verify depth is 9
    std::vector<std::shared_ptr<X509KeyCertPair>> intermediatePairs;
    std::shared_ptr<X509KeyCertPair> issuerPair = publicCAPair;
    for (int i = 0; i < 12; i++) {
        X509KeyCertPairConfig intermediateConfig = {
            {"issuer", issuerPair},
            {"keyType", "RSA2048"},
            {"C", "CN"},
            {"O", "Test"},
            {"CN", string_format("intermediate %d", i + 1)},
            {"notBeforeOffsetSeconds", 0},
            {"notAfterOffsetSeconds", 90 * 86400 /* 90 days */},
            {"keyUsage", "critical,digitalSignature,keyCertSign"},
            {"basicConstraints", "critical,CA:TRUE"},
        };
        auto intermediatePair = X509KeyCertPair::create(intermediateConfig);
        ASSERT_NE(intermediatePair, nullptr);
        auto intermediatePEMsPath = intermediatePair->exportPEMs();
        ASSERT_NE(intermediatePEMsPath.key, nullptr);
        ASSERT_NE(intermediatePEMsPath.cert, nullptr);
        ASSERT_TRUE(file_exists(intermediatePEMsPath.key));
        ASSERT_TRUE(file_exists(intermediatePEMsPath.cert));
        issuerPair = intermediatePair;
        intermediatePairs.push_back(intermediatePair);
    }

    X509KeyCertPairConfig verydeepConfig = {
        {"issuer", intermediatePairs.back()},
        {"keyType", "RSA2048"},
        {"C", "CN"},
        {"O", "Test"},
        {"CN", "localhost"},
        {"notBeforeOffsetSeconds", 0},
        {"notAfterOffsetSeconds", 30 * 86400 /* 30 days */},
        {"keyUsage", "critical,digitalSignature,dataEncipherment"},
        {"extKeyUsage", "critical,serverAuth"},
        {"basicConstraints", "critical,CA:FALSE"},
        {"subjectAltName", "DNS:localhost,IP:127.0.0.1"},
    };
    auto verydeepPair = X509KeyCertPair::create(verydeepConfig);
    ASSERT_NE(verydeepPair, nullptr);
    auto verydeepPEMsPath = verydeepPair->exportPEMs();
    ASSERT_NE(verydeepPEMsPath.key, nullptr);
    ASSERT_NE(verydeepPEMsPath.cert, nullptr);
    ASSERT_TRUE(file_exists(verydeepPEMsPath.key));
    ASSERT_TRUE(file_exists(verydeepPEMsPath.cert));

    // append intermediates into cert for chained
    FILE *fp = fopen(verydeepPEMsPath.cert, "a"
#ifdef CAT_OS_WINDOWS
        "b"
#endif
    );
    for (auto &intermediatePair : intermediatePairs) {
        std::string intermediateCert = intermediatePair->certPEMString();
        fwrite(intermediateCert.c_str(), intermediateCert.length(), 1, fp);
    }
    fclose(fp);

    typedef std::unordered_map<std::string, std::any> options_map_t;
    std::unordered_map<std::string, std::any> test_cases[] = {
        {
            {"name", "1. server no options, client no options"},
            {"expectSuccess", false},
        },
        {
            {"name", "2a. server use valid certs, client have no ca config"},
            {"expectSuccess", false},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", serverPEMsPath.cert},
                {"certificate_key", serverPEMsPath.key},
                {"verify_peer", false},
                {"verify_peer_name", false},
            }},
            {"clientOptions", options_map_t{
                {"verify_peer_name", false},
            }},
        },
        {
            {"name", "2b. server use valid certs, client do not accept ca"},
            {"expectSuccess", false},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", serverPEMsPath.cert},
                {"certificate_key", serverPEMsPath.key},
                {"verify_peer", false},
                {"verify_peer_name", false},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", anotherPEMsPath.cert},
                {"verify_peer", true},
                {"verify_peer_name", false},
            }},
        },
        {
            {"name", "2c. server use valid certs, client accepts ca"},
            {"expectSuccess", true},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", serverPEMsPath.cert},
                {"certificate_key", serverPEMsPath.key},
                {"verify_peer", false},
                {"verify_peer_name", false},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"verify_peer", true},
                {"verify_peer_name", false},
            }},
        },
        {
            {"name", "3a. server use valid certs, client accepts ca, bad peer name"},
            {"expectSuccess", false},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", serverPEMsPath.cert},
                {"certificate_key", serverPEMsPath.key},
                {"verify_peer", false},
                {"verify_peer_name", false},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"peer_name", "notlocalhost"},
                {"verify_peer", true},
                {"verify_peer_name", true},
            }},
        },
        {
            {"name", "3b. server use valid certs, client accepts ca, bad peer name, no check peer name"},
            {"expectSuccess", true},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", serverPEMsPath.cert},
                {"certificate_key", serverPEMsPath.key},
                {"verify_peer", false},
                {"verify_peer_name", false},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"peer_name", "notlocalhost"},
                {"verify_peer", true},
                {"verify_peer_name", false},
            }},
        },
        {
            {"name", "4a. server checks peer, but client have no cert"},
            {"expectSuccess", false},
            {"clientSuccessQuirk", true},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", serverPEMsPath.cert},
                {"certificate_key", serverPEMsPath.key},
                {"verify_peer", true},
                {"verify_peer_name", false},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"peer_name", "localhost"},
                {"verify_peer", true},
                {"verify_peer_name", true},
            }},
        },
        {
            {"name", "4b. server checks peer, client have cert, but peer name not match"},
            {"expectSuccess", false},
            {"clientSuccessQuirk", true},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", serverPEMsPath.cert},
                {"certificate_key", serverPEMsPath.key},
                {"peer_name", "notclient"},
                {"verify_peer", true},
                {"verify_peer_name", true},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", clientPEMsPath.cert},
                {"certificate_key", clientPEMsPath.key},
                {"peer_name", "localhost"},
                {"verify_peer", true},
                {"verify_peer_name", true},
            }},
        },
        {
            {"name", "4c. server checks peer, client have cert"},
            {"expectSuccess", true},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", serverPEMsPath.cert},
                {"certificate_key", serverPEMsPath.key},
                {"verify_peer", true},
                {"verify_peer_name", false},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", clientPEMsPath.cert},
                {"certificate_key", clientPEMsPath.key},
                {"peer_name", "localhost"},
                {"verify_peer", true},
                {"verify_peer_name", true},
            }},
        },
        {
            {"name", "4d. server checks peer, client have bad cert"},
            {"expectSuccess", false},
            {"clientSuccessQuirk", true},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", serverPEMsPath.cert},
                {"certificate_key", serverPEMsPath.key},
                {"verify_peer", true},
                {"verify_peer_name", false},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", anotherClientPEMsPath.cert},
                {"certificate_key", anotherClientPEMsPath.key},
                {"peer_name", "localhost"},
                {"verify_peer", true},
                {"verify_peer_name", true},
            }},
        },
        {
            {"name", "5a. server use selfsigned cert"},
            {"expectSuccess", false},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", selfsignedPEMsPath.cert},
                {"certificate_key", selfsignedPEMsPath.key},
                {"verify_peer", false},
                {"verify_peer_name", false},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"peer_name", "localhost"},
                {"verify_peer", true},
                {"verify_peer_name", true},
            }},
        },
        {
            {"name", "5b. server use selfsigned cert, but client accept selfsigned"},
            {"expectSuccess", true},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", selfsignedPEMsPath.cert},
                {"certificate_key", selfsignedPEMsPath.key},
                {"verify_peer", false},
                {"verify_peer_name", false},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"peer_name", "localhost"},
                {"verify_peer", true},
                {"verify_peer_name", true},
                {"allow_self_signed", true},
            }},
        },
        {
            {"name", "6a. server use very deep certificate chain"},
            {"expectSuccess", false},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", verydeepPEMsPath.cert},
                {"certificate_key", verydeepPEMsPath.key},
                {"verify_peer", false},
                {"verify_peer_name", false},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"peer_name", "localhost"},
                {"verify_peer", true},
                {"verify_peer_name", true},
            }},
        },
        {
            {"name", "6b. server use very deep certificate chain, but client accept"},
            {"expectSuccess", true},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", verydeepPEMsPath.cert},
                {"certificate_key", verydeepPEMsPath.key},
                {"verify_peer", false},
                {"verify_peer_name", false},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"peer_name", "localhost"},
                {"verify_peer", true},
                {"verify_peer_name", true},
                {"verify_depth", 99},
            }},
        },
        {
            {"name", "7a. client check with md5 fingerprint, matched"},
            {"expectSuccess", true},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", serverPEMsPath.cert},
                {"certificate_key", serverPEMsPath.key},
                {"verify_peer", false},
                {"verify_peer_name", false},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"peer_name", "localhost"},
                {"verify_peer", true},
                {"verify_peer_name", true},
                {"peer_fingerprints", std::vector<cat_ssl_peer_fingerprint_t>{
                    {"md5", (const unsigned char *)server_md5_fingerprint},
                    CAT_SSL_PEER_FINGERPRINT_END,
                }},
            }},
        },
        {
            {"name", "7b. client check with md5 fingerprint, not match"},
            {"expectSuccess", false},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", serverPEMsPath.cert},
                {"certificate_key", serverPEMsPath.key},
                {"verify_peer", false},
                {"verify_peer_name", false},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"peer_name", "localhost"},
                {"verify_peer", true},
                {"verify_peer_name", true},
                {"peer_fingerprints", std::vector<cat_ssl_peer_fingerprint_t>{
                    {"md5", (const unsigned char *)server_md5_fingerprint_bad},
                    CAT_SSL_PEER_FINGERPRINT_END,
                }},
            }},
        },
        {
            {"name", "7c. client check with fingerprint, md5 match sha1 not match"},
            {"expectSuccess", false},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", serverPEMsPath.cert},
                {"certificate_key", serverPEMsPath.key},
                {"verify_peer", false},
                {"verify_peer_name", false},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"peer_name", "localhost"},
                {"verify_peer", true},
                {"verify_peer_name", true},
                {"peer_fingerprints", std::vector<cat_ssl_peer_fingerprint_t>{
                    {"md5", (const unsigned char *)server_md5_fingerprint},
                    {"sha1", (const unsigned char *)server_sha1_fingerprint_bad},
                    CAT_SSL_PEER_FINGERPRINT_END,
                }},
            }},
        },
        {
            {"name", "7d. client check with fingerprint, all set and match"},
            {"expectSuccess", true},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", serverPEMsPath.cert},
                {"certificate_key", serverPEMsPath.key},
                {"verify_peer", false},
                {"verify_peer_name", false},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"peer_name", "localhost"},
                {"verify_peer", true},
                {"verify_peer_name", true},
                {"peer_fingerprints", std::vector<cat_ssl_peer_fingerprint_t>{
                    {"md5", (const unsigned char *)server_md5_fingerprint},
                    {"sha1", (const unsigned char *)server_sha1_fingerprint},
                    {"sha256", (const unsigned char *)server_sha256_fingerprint},
                    CAT_SSL_PEER_FINGERPRINT_END,
                }},
            }},
        },
        {
            {"name", "7e. client check with fingerprint, sha256 not match"},
            {"expectSuccess", false},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", serverPEMsPath.cert},
                {"certificate_key", serverPEMsPath.key},
                {"verify_peer", false},
                {"verify_peer_name", false},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"peer_name", "localhost"},
                {"verify_peer", true},
                {"verify_peer_name", true},
                {"peer_fingerprints", std::vector<cat_ssl_peer_fingerprint_t>{
                    {"sha256", (const unsigned char *)server_sha256_fingerprint_bad},
                    CAT_SSL_PEER_FINGERPRINT_END,
                }},
            }},
        },
        {
            {"name", "7f. server check with fingerprint, client donot provide certificate"},
            {"expectSuccess", false},
            {"clientSuccessQuirk", true},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", serverPEMsPath.cert},
                {"certificate_key", serverPEMsPath.key},
                {"verify_peer", true},
                {"verify_peer_name", false},
                {"peer_fingerprints", std::vector<cat_ssl_peer_fingerprint_t>{
                    {"sha1", (const unsigned char *)client_sha1_fingerprint},
                    CAT_SSL_PEER_FINGERPRINT_END,
                }},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"peer_name", "localhost"},
                {"verify_peer", true},
                {"verify_peer_name", true},
            }},
        },
        {
            {"name", "7g. server check with fingerprint, not match"},
            {"expectSuccess", false},
            {"clientSuccessQuirk", true},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", serverPEMsPath.cert},
                {"certificate_key", serverPEMsPath.key},
                {"verify_peer", true},
                {"verify_peer_name", false},
                    {"peer_fingerprints", std::vector<cat_ssl_peer_fingerprint_t>{
                    {"sha1", (const unsigned char *)client_sha1_fingerprint_bad},
                    CAT_SSL_PEER_FINGERPRINT_END,
                }},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", clientPEMsPath.cert},
                {"certificate_key", clientPEMsPath.key},
                {"peer_name", "localhost"},
                {"verify_peer", true},
                {"verify_peer_name", true},
            }},
        },
        {
            {"name", "7h. server check with fingerprint, matched"},
            {"expectSuccess", true},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", serverPEMsPath.cert},
                {"certificate_key", serverPEMsPath.key},
                {"verify_peer", true},
                {"verify_peer_name", false},
                {"peer_fingerprints", std::vector<cat_ssl_peer_fingerprint_t>{
                    {"sha1", (const unsigned char *)client_sha1_fingerprint},
                    CAT_SSL_PEER_FINGERPRINT_END,
                }},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", clientPEMsPath.cert},
                {"certificate_key", clientPEMsPath.key},
                {"peer_name", "localhost"},
                {"verify_peer", true},
                {"verify_peer_name", true},
            }},
        },
        {
            {"name", "7i. client check with empty fingerprint"},
            {"expectSuccess", true},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", serverPEMsPath.cert},
                {"certificate_key", serverPEMsPath.key},
                {"verify_peer", true},
                {"verify_peer_name", false},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", clientPEMsPath.cert},
                {"certificate_key", clientPEMsPath.key},
                {"peer_name", "localhost"},
                {"verify_peer", true},
                {"verify_peer_name", true},
                {"peer_fingerprints", std::vector<cat_ssl_peer_fingerprint_t>{
                    CAT_SSL_PEER_FINGERPRINT_END,
                }},
            }},
        },
        {
            {"name", "7j. server check with empty fingerprint"},
            {"expectSuccess", true},
            {"serverOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", serverPEMsPath.cert},
                {"certificate_key", serverPEMsPath.key},
                {"verify_peer", true},
                {"verify_peer_name", false},
                {"peer_fingerprints", std::vector<cat_ssl_peer_fingerprint_t>{
                    CAT_SSL_PEER_FINGERPRINT_END,
                }},
            }},
            {"clientOptions", options_map_t{
                {"ca_file", publicCAPath.cert},
                {"certificate", clientPEMsPath.cert},
                {"certificate_key", clientPEMsPath.key},
                {"peer_name", "localhost"},
                {"verify_peer", true},
                {"verify_peer_name", true},
            }},
        },
    };

    auto assign_options = [](cat_socket_crypto_options_t *options, const options_map_t &options_map) {
        for (auto &option : options_map) {
            // std::cout << option.first << ": " << option.second.index() << std::endl;
            if (option.first == "ca_file") {
                options->ca_file = std::any_cast<const char*>(option.second);
            } else if (option.first == "certificate") {
                options->certificate = std::any_cast<const char*>(option.second);
            } else if (option.first == "certificate_key") {
                options->certificate_key = std::any_cast<const char*>(option.second);
            } else if (option.first == "verify_peer") {
                options->verify_peer = (cat_bool_t)std::any_cast<bool>(option.second);
            } else if (option.first == "verify_peer_name") {
                options->verify_peer_name = (cat_bool_t)std::any_cast<bool>(option.second);
            } else if (option.first == "allow_self_signed") {
                options->allow_self_signed = (cat_bool_t)std::any_cast<bool>(option.second);
            } else if (option.first == "peer_name") {
                options->peer_name = std::any_cast<const char*>(option.second);
            } else if (option.first == "peer_fingerprints") {
                const auto& fingerprints = std::any_cast<const std::vector<cat_ssl_peer_fingerprint_t>&>(option.second);
                options->peer_fingerprints = fingerprints.data();
            } else if (option.first == "verify_depth") {
                options->verify_depth = std::any_cast<int>(option.second);
            } else {
                throw std::runtime_error("Invalid option: " + option.first);
            }
        }
    };

    for (auto &test_case : test_cases) {
        for (auto &server_send_first : {false, true}) {
            // fprintf(stderr, "test_case: %s\n", std::any_cast<const char*>(test_case["name"]));
            cat_socket_t *serverSocket;
            serverSocket = cat_socket_create(nullptr, CAT_SOCKET_TYPE_TCP);
            ASSERT_NE(serverSocket, nullptr);
            DEFER(cat_socket_close(serverSocket));
            ASSERT_TRUE(cat_socket_bind_to(serverSocket, CAT_STRL(TEST_LISTEN_IPV4), 0));
            ASSERT_TRUE(cat_socket_listen(serverSocket, TEST_SERVER_BACKLOG));
            unsigned short port = cat_socket_get_port(serverSocket, false);

            auto read_assert = [](cat_socket_t *socket, const char *expected, size_t expected_size) {
                // 16 for protect
                ssize_t nread = 0, n;
                char *buffer = (char *)calloc(expected_size + 16, 1);
                memcpy(buffer + expected_size, "thisisprotected!", 16);
                while (nread < expected_size) {
                    n = cat_socket_recv(socket, buffer + nread, 16 - nread);
                    // assert read encrypted bytes successfully
                    ASSERT_GT(n, 0);
                    // assert the read data is not corrupted (avoid read buffers problem)
                    ASSERT_LE(n + nread, expected_size);
                    nread += n;
                }
                ASSERT_EQ(nread, expected_size);
                ASSERT_EQ(std::string(buffer, nread), expected);
                ASSERT_EQ(std::string(buffer + nread, 16), "thisisprotected!");
                free(buffer);
            };

            cat_socket_t *connSocket = cat_socket_create(nullptr, cat_socket_get_simple_type(serverSocket));
            ASSERT_NE(connSocket, nullptr);
            DEFER(cat_socket_close(connSocket));
            wait_group wg;
            co([&test_case, serverSocket, &connSocket, assign_options, &wg, server_send_first, read_assert]{
                wg++;
                DEFER(wg--);

                ASSERT_TRUE(cat_socket_accept(serverSocket, connSocket));

                cat_socket_crypto_options_t serverOptions, *options = nullptr;
                cat_socket_crypto_options_init(&serverOptions, false);
                if (test_case.find("serverOptions") != test_case.end()) {
                    options = &serverOptions;
                    assign_options(options, std::any_cast<const options_map_t&>(test_case["serverOptions"]));
                }
                cat_bool_t success = cat_socket_enable_crypto(connSocket, options);
                if (std::any_cast<bool>(test_case["expectSuccess"])) {
                    ASSERT_TRUE(success);
                    if (server_send_first) {
                        ASSERT_EQ(cat_socket_send(connSocket, "serverHello", 11), cat_true);
                        read_assert(connSocket, "clientHello", 11);
                    } else {
                        read_assert(connSocket, "clientHello", 11);
                        ASSERT_EQ(cat_socket_send(connSocket, "serverHello", 11), cat_true);
                    }
                } else {
                    ASSERT_FALSE(success);
                }
            });

            // scope for clientSocket
            {
                cat_socket_t *clientSocket = cat_socket_create(nullptr, CAT_SOCKET_TYPE_TCP);
                ASSERT_NE(clientSocket, nullptr);
                DEFER(cat_socket_close(clientSocket));
                ASSERT_TRUE(cat_socket_connect_to(clientSocket, CAT_STRL(TEST_LISTEN_IPV4), port));
            
                cat_socket_crypto_options_t clientOptions, *options = nullptr;
                cat_socket_crypto_options_init(&clientOptions, true);
                if (test_case.find("clientOptions") != test_case.end()) {
                    options = &clientOptions;
                    assign_options(options, std::any_cast<const options_map_t&>(test_case["clientOptions"]));
                }
                cat_bool_t success = cat_socket_enable_crypto(clientSocket, options);
                if (
                    test_case.find("clientSuccessQuirk") != test_case.end() &&
                    std::any_cast<bool>(test_case["clientSuccessQuirk"])
                ) {
                    ASSERT_TRUE(success);
                    // openssl quirk here: cat_socket_send() should fail, but it may return success
                    // ASSERT_FALSE(cat_socket_send(clientSocket, "clientHello", 11));
                    char buffer[16];
                    ASSERT_EQ(cat_socket_recv(clientSocket, CAT_STRS(buffer)), 0);
                } else if (std::any_cast<bool>(test_case["expectSuccess"])) {
                    ASSERT_TRUE(success);
                    if (server_send_first) {
                        read_assert(clientSocket, "serverHello", 11);
                        ASSERT_EQ(cat_socket_send(clientSocket, "clientHello", 11), cat_true);
                    } else {
                        ASSERT_EQ(cat_socket_send(clientSocket, "clientHello", 11), cat_true);
                        read_assert(clientSocket, "serverHello", 11);
                    }
                } else {
                    ASSERT_FALSE(success);
                }
            }
            wg();
        }
    }

}

TEST(cat_ssl, truncate_256k)
{
    auto publicCAPath = publicCAPair->exportPEMs();
    X509KeyCertPairConfig serverConfig = {
        {"issuer", publicCAPair},
        {"keyType", "RSA2048"},
        {"C", "CN"},
        {"O", "Test"},
        {"CN", "localhost"},
        {"notBeforeOffsetSeconds", 0},
        {"notAfterOffsetSeconds", 30 * 86400 /* 30 days */},
        {"keyUsage", "critical,digitalSignature,dataEncipherment"},
        {"extKeyUsage", "critical,serverAuth"},
        {"basicConstraints", "critical,CA:FALSE"},
        {"subjectAltName", "DNS:localhost,IP:127.0.0.1"},
    };
    auto serverPair = X509KeyCertPair::create(serverConfig);
    ASSERT_NE(serverPair, nullptr);
    auto serverPEMsPath = serverPair->exportPEMs();
    ASSERT_NE(serverPEMsPath.key, nullptr);
    ASSERT_NE(serverPEMsPath.cert, nullptr);
    ASSERT_TRUE(file_exists(serverPEMsPath.key));
    ASSERT_TRUE(file_exists(serverPEMsPath.cert));

    for (auto tailLength : {1, 2048, 8192, 32768}) {
        for (auto &server_send : {true, false}) {
            cat_socket_t *serverSocket = cat_socket_create(nullptr, CAT_SOCKET_TYPE_TCP);
            ASSERT_NE(serverSocket, nullptr);
            DEFER(cat_socket_close(serverSocket));
            ASSERT_TRUE(cat_socket_bind_to(serverSocket, CAT_STRL(TEST_LISTEN_IPV4), 0));
            ASSERT_TRUE(cat_socket_listen(serverSocket, TEST_SERVER_BACKLOG));
            unsigned short port = cat_socket_get_port(serverSocket, false);
        
            wait_group wg;
            cat_socket_t *connSocket = cat_socket_create(nullptr, cat_socket_get_simple_type(serverSocket));
            ASSERT_NE(connSocket, nullptr);
            DEFER(cat_socket_close(connSocket));
            co([&serverSocket, &connSocket, &serverPEMsPath, &publicCAPath, &wg, server_send, tailLength]{
                wg++;
                DEFER(wg--);
                ASSERT_TRUE(cat_socket_accept(serverSocket, connSocket));
                cat_socket_crypto_options_t options;
                cat_socket_crypto_options_init(&options, false);
                options.ca_file = publicCAPath.cert;
                options.certificate = serverPEMsPath.cert;
                options.certificate_key = serverPEMsPath.key;
                options.verify_peer = false;
                ASSERT_TRUE(cat_socket_enable_crypto(connSocket, &options));

                char *buffer = (char *)calloc(256 * 1024 + tailLength, 1);
                DEFER(free(buffer));
                memset(buffer, 'a', 256 * 1024);
                memset(buffer + (256 * 1024), 'b', tailLength);

                if (server_send) {
                    ASSERT_EQ(cat_socket_send(connSocket, buffer, 256 * 1024 + tailLength), cat_true);
                } else {
                    ASSERT_EQ(cat_socket_read(connSocket, buffer, 256 * 1024 + tailLength), 256 * 1024 + tailLength);
                    for (size_t offset = 0; offset < 256 * 1024; offset++) {
                        ASSERT_EQ(buffer[offset], 'a');
                    }
                    for (size_t offset = 0; offset < tailLength; offset++) {
                        ASSERT_EQ(buffer[256 * 1024 + offset], 'b');
                    }
                }
            });

            cat_socket_t *clientSocket = cat_socket_create(nullptr, CAT_SOCKET_TYPE_TCP);
            ASSERT_NE(clientSocket, nullptr);
            DEFER(cat_socket_close(clientSocket));
            ASSERT_TRUE(cat_socket_connect_to(clientSocket, CAT_STRL(TEST_LISTEN_IPV4), port));

            cat_socket_crypto_options_t options;
            cat_socket_crypto_options_init(&options, true);
            options.ca_file = publicCAPath.cert;
            options.verify_peer = true;
            options.peer_name = "localhost";
            options.verify_peer_name = true;
            ASSERT_TRUE(cat_socket_enable_crypto(clientSocket, &options));
            
            char *buffer = (char *)calloc(256 * 1024 + tailLength, 1);
            DEFER(free(buffer));
            memset(buffer, 'a', 256 * 1024);
            memset(buffer + (256 * 1024), 'b', tailLength);

            if (server_send) {
                ASSERT_EQ(cat_socket_read(clientSocket, buffer, 256 * 1024 + tailLength), 256 * 1024 + tailLength);
                for (size_t offset = 0; offset < 256 * 1024; offset++) {
                    ASSERT_EQ(buffer[offset], 'a');
                }
                for (size_t offset = 0; offset < tailLength; offset++) {
                    ASSERT_EQ(buffer[256 * 1024 + offset], 'b');
                }
            } else {
                ASSERT_EQ(cat_socket_send(clientSocket, buffer, 256 * 1024 + tailLength), cat_true);
            }
            wg();
        }
    }
}

#ifdef CAT_SSL_HAVE_TLS_ALPN
TEST(cat_ssl, alpn_client_protocols)
{
    cat_ssl_context_t *context = cat_ssl_context_create(CAT_SSL_METHOD_TLS, CAT_SSL_PROTOCOLS_DEFAULT);
    ASSERT_NE(context, nullptr);
    DEFER(cat_ssl_context_close(context));
    ASSERT_TRUE(cas_ssl_context_set_alpn_protocols(context, cat_true, "h2,http/1.1"));
    const char expected[] = "\x02h2\x08http/1.1";
    ASSERT_EQ(context->alpn.length, sizeof(expected) - 1);
    ASSERT_EQ(memcmp(context->alpn.value, expected, sizeof(expected) - 1), 0);
}
#endif

/* The BIO helpers take size_t but OpenSSL takes int; oversized and empty
 * requests must be handled before BIO_read()/BIO_write() is called. */
TEST(cat_ssl, rejects_oversized_encrypted_buffer_requests)
{
    cat_ssl_context_t *context = cat_ssl_context_create(CAT_SSL_METHOD_TLS, CAT_SSL_PROTOCOLS_DEFAULT);
    ASSERT_NE(context, nullptr);
    DEFER(cat_ssl_context_close(context));

    cat_ssl_t storage;
    cat_ssl_t *ssl = cat_ssl_create(&storage, context);
    ASSERT_NE(ssl, nullptr);
    DEFER(cat_ssl_close(ssl));

    char buffer[16] = {};

    ASSERT_EQ(cat_ssl_read_encrypted_bytes(ssl, buffer, 0), CAT_RET_NONE);
    ASSERT_EQ(cat_ssl_write_encrypted_bytes(ssl, buffer, 0), CAT_RET_NONE);

#if SIZE_MAX > INT_MAX
    size_t too_large = (size_t) INT_MAX + 1;
    ASSERT_EQ(cat_ssl_read_encrypted_bytes(ssl, buffer, too_large), CAT_RET_ERROR);
    ASSERT_NE(strstr(cat_get_last_error_message(), "too large"), nullptr);
    ASSERT_EQ(cat_ssl_write_encrypted_bytes(ssl, buffer, too_large), CAT_RET_ERROR);
    ASSERT_NE(strstr(cat_get_last_error_message(), "too large"), nullptr);
#endif
}

#if SIZE_MAX > INT_MAX
/* One vector larger than INT_MAX exercises the SSL_write() chunk clamp. */
TEST(cat_ssl, encrypts_a_vector_larger_than_int_max)
{
    auto publicCAPath = publicCAPair->exportPEMs();
    X509KeyCertPairConfig serverConfig = {
        {"issuer", publicCAPair},
        {"keyType", "RSA2048"},
        {"C", "CN"},
        {"O", "Test"},
        {"CN", "localhost"},
        {"notBeforeOffsetSeconds", 0},
        {"notAfterOffsetSeconds", 30 * 86400 /* 30 days */},
        {"keyUsage", "critical,digitalSignature,dataEncipherment"},
        {"extKeyUsage", "critical,serverAuth"},
        {"basicConstraints", "critical,CA:FALSE"},
        {"subjectAltName", "DNS:localhost,IP:127.0.0.1"},
    };
    auto serverPair = X509KeyCertPair::create(serverConfig);
    ASSERT_NE(serverPair, nullptr);
    auto serverPEMsPath = serverPair->exportPEMs();
    ASSERT_NE(serverPEMsPath.key, nullptr);
    ASSERT_NE(serverPEMsPath.cert, nullptr);

    cat_socket_t *serverSocket = cat_socket_create(nullptr, CAT_SOCKET_TYPE_TCP);
    ASSERT_NE(serverSocket, nullptr);
    DEFER(cat_socket_close(serverSocket));
    ASSERT_TRUE(cat_socket_bind_to(serverSocket, CAT_STRL(TEST_LISTEN_IPV4), 0));
    ASSERT_TRUE(cat_socket_listen(serverSocket, TEST_SERVER_BACKLOG));
    unsigned short port = cat_socket_get_port(serverSocket, false);

    wait_group wg;
    cat_socket_t *connSocket = cat_socket_create(nullptr, cat_socket_get_simple_type(serverSocket));
    ASSERT_NE(connSocket, nullptr);
    DEFER(cat_socket_close(connSocket));
    co([&serverSocket, &connSocket, &serverPEMsPath, &publicCAPath, &wg] {
        wg++;
        DEFER(wg--);
        ASSERT_TRUE(cat_socket_accept(serverSocket, connSocket));
        cat_socket_crypto_options_t options;
        cat_socket_crypto_options_init(&options, false);
        options.ca_file = publicCAPath.cert;
        options.certificate = serverPEMsPath.cert;
        options.certificate_key = serverPEMsPath.key;
        options.verify_peer = false;
        ASSERT_TRUE(cat_socket_enable_crypto(connSocket, &options));
    });

    cat_socket_t *clientSocket = cat_socket_create(nullptr, CAT_SOCKET_TYPE_TCP);
    ASSERT_NE(clientSocket, nullptr);
    DEFER(cat_socket_close(clientSocket));
    ASSERT_TRUE(cat_socket_connect_to(clientSocket, CAT_STRL(TEST_LISTEN_IPV4), port));
    cat_socket_crypto_options_t options;
    cat_socket_crypto_options_init(&options, true);
    options.ca_file = publicCAPath.cert;
    options.verify_peer = true;
    options.peer_name = "localhost";
    options.verify_peer_name = true;
    ASSERT_TRUE(cat_socket_enable_crypto(clientSocket, &options));
    wg();

    cat_ssl_t *ssl = clientSocket->internal->ssl;
    ASSERT_NE(ssl, nullptr);
    ASSERT_TRUE(cat_ssl_is_established(ssl));

    const size_t size = (size_t) INT_MAX + 1;
    char *input = (char *) cat_malloc(size);
    ASSERT_NE(input, nullptr);
    DEFER(cat_free(input));

    cat_io_vector_t vector = {};
#ifndef CAT_OS_WIN
    vector.base = input;
    vector.length = size;
#else
    vector.base = input;
    vector.length = (ULONG) size;
#endif

    char *encrypted = nullptr;
    size_t encrypted_length = 0;
    ASSERT_TRUE(cat_ssl_encrypt(ssl, &vector, 1, &encrypted, &encrypted_length))
        << cat_get_last_error_message();
    DEFER(cat_free(encrypted));
    ASSERT_GT(encrypted_length, size);
}
/* A record boundary can land exactly on the page aligned buffer size, and the
 * read after the fill then finds an empty BIO. Which plaintext length lands on
 * the boundary depends on the negotiated cipher, so this walks every length
 * that could. */
TEST(cat_ssl, encrypt_survives_the_buffer_filling_exactly)
{
    const auto paths = publicCAPair->exportPEMs();
    const size_t capacity = CAT_MEMORY_ALIGNED_SIZE_EX(CAT_SSL_BUFFER_SIZE, cat_getpagesize());
    ASSERT_GT(capacity, 128);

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

    cat_socket_crypto_options_t server_options, client_options;
    cat_socket_crypto_options_init(&server_options, cat_false);
    server_options.certificate = paths.cert;
    server_options.certificate_key = paths.key;
    cat_socket_crypto_options_init(&client_options, cat_true);
    client_options.verify_peer = cat_false;
    client_options.verify_peer_name = cat_false;

    wait_group wg;
    cat_bool_t server_ready = cat_false;
    co([&] {
        wg++;
        DEFER(wg--);
        server_ready = cat_socket_enable_crypto(&connection, &server_options);
    });
    DEFER(if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); }
        if (cat_socket_is_available(&client)) { cat_socket_close(&client); } wg(TEST_IO_TIMEOUT));

    cat_bool_t client_ready = cat_socket_enable_crypto(&client, &client_options);
    ASSERT_EQ(wg(TEST_IO_TIMEOUT), cat_true);
    ASSERT_TRUE(client_ready && server_ready);

    cat_ssl_t *ssl = client.internal->ssl;
    ASSERT_NE(ssl, nullptr);
    ASSERT_TRUE(cat_ssl_is_established(ssl));

    std::string input(capacity, 'x');
    for (size_t length = capacity - 128; length <= capacity; length++) {
        SCOPED_TRACE(length);
        cat_io_vector_t vector = {};
        vector.base = (char *) input.data();
        vector.length = (cat_socket_vector_length_t) length;

        char *encrypted = nullptr;
        size_t encrypted_length = 0;
        ASSERT_TRUE(cat_ssl_encrypt(ssl, &vector, 1, &encrypted, &encrypted_length))
            << cat_get_last_error_message();
        DEFER(cat_free(encrypted));
        ASSERT_GT(encrypted_length, length);
    }
}

/* A self-signed peer is allowed by option, but that must not skip the peer name
 * check. The Windows chain policy path used to skip the whole identity check. */
TEST(cat_ssl, a_self_signed_peer_still_has_its_name_checked)
{
    X509KeyCertPairConfig config = {
        {"keyType", "RSA2048"},
        {"C", "CN"},
        {"O", "Test"},
        {"CN", "localhost"},
        {"notBeforeOffsetSeconds", 0},
        {"notAfterOffsetSeconds", 30 * 86400 /* 30 days */},
        {"keyUsage", "critical,digitalSignature,keyEncipherment"},
        {"extKeyUsage", "critical,serverAuth"},
        {"basicConstraints", "critical,CA:FALSE"},
        {"subjectAltName", "DNS:localhost,IP:127.0.0.1"},
    };
    auto pair = X509KeyCertPair::create(config);
    ASSERT_NE(pair, nullptr);
    auto paths = pair->exportPEMs();

    auto perform = [&paths](const char *peer_name) -> cat_bool_t {
        cat_socket_t server, client, connection;
        cat_socket_init(&server);
        cat_socket_init(&client);
        cat_socket_init(&connection);
        DEFER(if (cat_socket_is_available(&server)) { cat_socket_close(&server); });
        DEFER(if (cat_socket_is_available(&client)) { cat_socket_close(&client); });
        DEFER(if (cat_socket_is_available(&connection)) { cat_socket_close(&connection); });
        if (cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4) != &server ||
            !cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0) ||
            !cat_socket_listen(&server, TEST_SERVER_BACKLOG) ||
            cat_socket_create(&client, CAT_SOCKET_TYPE_TCP4) != &client ||
            !cat_socket_connect_to(&client, CAT_STRL(TEST_LISTEN_IPV4),
                cat_socket_get_sock_port(&server)) ||
            cat_socket_create(&connection, CAT_SOCKET_TYPE_TCP) != &connection ||
            !cat_socket_accept(&server, &connection)) {
            return cat_false;
        }

        cat_socket_crypto_options_t server_options, client_options;
        cat_socket_crypto_options_init(&server_options, cat_false);
        server_options.certificate = paths.cert;
        server_options.certificate_key = paths.key;
        cat_socket_crypto_options_init(&client_options, cat_true);
        /* no ca_file and no ca_path keeps the client on the default trust path,
         * which the Windows build implements with its own chain policy */
        client_options.allow_self_signed = cat_true;
        client_options.peer_name = peer_name;

        wait_group wg;
        cat_bool_t server_ready = cat_false;
        co([&] {
            wg++;
            DEFER(wg--);
            server_ready = cat_socket_enable_crypto(&connection, &server_options);
        });
        DEFER(wg(TEST_IO_TIMEOUT));

        cat_bool_t client_ready = cat_socket_enable_crypto(&client, &client_options);
        return wg(TEST_IO_TIMEOUT) == cat_true && client_ready && server_ready;
    };

    ASSERT_TRUE(perform("localhost")) << "a matching name must be accepted";
    ASSERT_FALSE(perform("wrong.invalid")) << "a mismatched name must be refused";
}

TEST(cat_ssl, default_trust_rejection_sets_cert_error)
{
    X509KeyCertPairConfig config = {
        {"keyType", "RSA2048"},
        {"C", "CN"},
        {"O", "Test"},
        {"CN", "localhost"},
        {"notBeforeOffsetSeconds", 0},
        {"notAfterOffsetSeconds", 30 * 86400},
        {"keyUsage", "critical,digitalSignature,keyEncipherment"},
        {"extKeyUsage", "critical,serverAuth"},
        {"basicConstraints", "critical,CA:FALSE"},
        {"subjectAltName", "DNS:localhost,IP:127.0.0.1"},
    };
    auto pair = X509KeyCertPair::create(config);
    ASSERT_NE(pair, nullptr);
    auto paths = pair->exportPEMs();

    cat_ssl_context_t *server_ctx = cat_ssl_context_create(CAT_SSL_METHOD_TLS, CAT_SSL_PROTOCOLS_DEFAULT);
    ASSERT_NE(server_ctx, nullptr);
    DEFER(cat_ssl_context_close(server_ctx));
    ASSERT_TRUE(cat_ssl_context_set_certificate(server_ctx, paths.cert, paths.key));

    cat_ssl_context_t *client_ctx = cat_ssl_context_create(CAT_SSL_METHOD_TLS, CAT_SSL_PROTOCOLS_DEFAULT);
    ASSERT_NE(client_ctx, nullptr);
    DEFER(cat_ssl_context_close(client_ctx));
    cat_ssl_context_enable_verify_peer(client_ctx);
#ifdef CAT_OS_WIN
    cat_ssl_context_configure_cert_verify_callback(client_ctx);
#endif

    cat_ssl_t server = {};
    ASSERT_EQ(cat_ssl_create(&server, server_ctx), &server);
    DEFER(cat_ssl_close(&server));
    cat_ssl_set_accept_state(&server);

    cat_ssl_t client = {};
    ASSERT_EQ(cat_ssl_create(&client, client_ctx), &client);
    DEFER(cat_ssl_close(&client));
    client.verify_peer = cat_true;
    client.allow_self_signed = cat_true;
    client.expected_peer_name = cat_strdup("wrong.invalid");
    cat_ssl_set_connect_state(&client);

    cat_clear_last_error();
    char buf[CAT_SSL_BUFFER_SIZE];
    bool failed = false;
    for (int step = 0; step < 16; step++) {
        int rc = SSL_do_handshake(client.connection);
        if (rc <= 0 && SSL_get_error(client.connection, rc) == SSL_ERROR_SSL) {
            failed = true;
            break;
        }
        int n = cat_ssl_read_encrypted_bytes(&client, buf, sizeof(buf));
        if (n > 0) {
            ASSERT_EQ(cat_ssl_write_encrypted_bytes(&server, buf, (size_t) n), n);
        }
        (void) SSL_do_handshake(server.connection);
        n = cat_ssl_read_encrypted_bytes(&server, buf, sizeof(buf));
        if (n > 0) {
            ASSERT_EQ(cat_ssl_write_encrypted_bytes(&client, buf, (size_t) n), n);
        }
    }
    ASSERT_TRUE(failed);
    EXPECT_EQ(cat_get_last_error_code(), CAT_ECERT);
    EXPECT_NE(client.failed_peer_certificate, nullptr);
}

/* A failed encrypted write must not leave its queued bytes in the write buffer,
 * or every later try_write waits for a write that never completes. */
TEST(cat_ssl, a_failed_try_write_does_not_livelock_eagain)
{
    cat_socket_t *clientSocket, *serverSocket;
    cat_socket_t connSocket;
#ifdef SIGPIPE
    /* a write to a closed peer raises SIGPIPE, and its default action ends the
     * process before the write error is returned */
    void (*old_sigpipe)(int) = signal(SIGPIPE, SIG_IGN);
    DEFER(signal(SIGPIPE, old_sigpipe));
#endif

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

    test_load_cert_t certs = {
        .caCert = strdup(publicCAPair->certPEMString().c_str()),
        .caKey = strdup(publicCAPair->privKeyPEMString().c_str()),
        .severCert = strdup(serverPair->certPEMString().c_str()),
        .severKey = strdup(serverPair->privKeyPEMString().c_str()),
        .clientCert = nullptr,
        .clientKey = nullptr
    };
    DEFER([certs] {
        free((void *)certs.caCert);
        free((void *)certs.caKey);
        free((void *)certs.severCert);
        free((void *)certs.severKey);
    }());

#ifdef CAT_OS_WIN
    /* Windows loopback TCP accepts arbitrary writes immediately, whereas named
     * pipes always return UV_EAGAIN from uv_try_write() and queue via uv_write(). */
    std::string pipe_path = string_format(TEST_PIPE_PATH_FMT, get_random_bytes(8).c_str());
    serverSocket = cat_socket_create(nullptr, CAT_SOCKET_TYPE_PIPE);
    ASSERT_NE(serverSocket, nullptr);
    DEFER(cat_socket_close(serverSocket));
    ASSERT_TRUE(cat_socket_bind_to(serverSocket, pipe_path.data(), pipe_path.size(), 0));
#else
    serverSocket = cat_socket_create(nullptr, CAT_SOCKET_TYPE_TCP);
    ASSERT_NE(serverSocket, nullptr);
    DEFER(cat_socket_close(serverSocket));
    ASSERT_TRUE(cat_socket_bind_to(serverSocket, CAT_STRL(TEST_LISTEN_IPV4), 0));
#endif
    ASSERT_TRUE(cat_socket_listen(serverSocket, TEST_SERVER_BACKLOG));

    ASSERT_EQ(cat_socket_create(&connSocket, cat_socket_get_simple_type(serverSocket)), &connSocket);
    DEFER(cat_socket_close(&connSocket));

    wait_group server_wg;
    bool server_ready = false;
    cat_bool_t client_queued = cat_false;
    bool server_closed = false;
    co([&] {
        server_wg++;
        DEFER(server_wg--);
        ASSERT_TRUE(cat_socket_accept(serverSocket, &connSocket));
#ifndef CAT_OS_WIN
        /* a small window keeps the client's write from draining at once */
        ASSERT_GT(cat_socket_set_recv_buffer_size(&connSocket, 4 << 10), 0);
#endif
        cat_socket_crypto_options_t options;
        cat_socket_crypto_options_init(&options, false);
        options.context = (void *) &certs;
        options.load_certificate = load_cert_test_callback;
        ASSERT_TRUE(cat_socket_enable_crypto(&connSocket, &options));
        server_ready = true;
        for (int round = 0; round < 1000 && !client_queued; round++) {
            ASSERT_TRUE(cat_time_delay(1));
        }
        ASSERT_TRUE(client_queued);
        ASSERT_TRUE(cat_socket_close(&connSocket));
        server_closed = true;
    });
    DEFER(client_queued = cat_true; server_wg(TEST_IO_TIMEOUT));

#ifdef CAT_OS_WIN
    clientSocket = cat_socket_create(nullptr, CAT_SOCKET_TYPE_PIPE);
    ASSERT_NE(clientSocket, nullptr);
    DEFER(cat_socket_close(clientSocket));
    ASSERT_TRUE(cat_socket_connect_to(clientSocket, pipe_path.data(), pipe_path.size(), 0));
#else
    clientSocket = cat_socket_create(nullptr, CAT_SOCKET_TYPE_TCP);
    ASSERT_NE(clientSocket, nullptr);
    DEFER(cat_socket_close(clientSocket));
    ASSERT_TRUE(cat_socket_connect_to(clientSocket, CAT_STRL(TEST_LISTEN_IPV4),
        cat_socket_get_port(serverSocket, false)));
#endif
    cat_socket_crypto_options_t options;
    cat_socket_crypto_options_init(&options, true);
    options.ca_file = ".";
    options.context = (void *) &certs;
    options.load_ca = load_ca_test_callback;
    options.peer_name = "localhost";
    ASSERT_TRUE(cat_socket_enable_crypto(clientSocket, &options));

    for (int round = 0; round < 1000 && !server_ready; round++) {
        ASSERT_TRUE(cat_time_delay(1));
    }
    ASSERT_TRUE(server_ready);

#ifndef CAT_OS_WIN
    /* a small transport buffer keeps most of the write queued */
    ASSERT_GT(cat_socket_set_send_buffer_size(clientSocket, 8 << 10), 0);
#endif
    std::string payload(4 << 20, 'x');
    cat_socket_write_vector_t vec = cat_socket_write_vector_init(payload.data(), payload.size());
    ASSERT_EQ(cat_socket_try_write(clientSocket, &vec, 1), (ssize_t) payload.size());
    /* try_write reports a queued write with EAGAIN itself */
    ASSERT_EQ(cat_socket_try_write(clientSocket, &vec, 1), (ssize_t) CAT_EAGAIN);
    client_queued = cat_true;

    for (int round = 0; round < 1000 && !server_closed; round++) {
        ASSERT_TRUE(cat_time_delay(1));
    }
    ASSERT_TRUE(server_closed);

    bool reported = false;
    for (int round = 0; round < 2000; round++) {
        ssize_t ret = cat_socket_try_write(clientSocket, &vec, 1);
        if (ret < 0 && ret != (ssize_t) CAT_EAGAIN) {
            reported = true;
            break;
        }
        ASSERT_TRUE(cat_time_delay(1));
    }
    ASSERT_TRUE(reported) << "try_write kept reporting CAT_EAGAIN";
}

/* When libuv has queued stream bytes (for example from a non-blocking TLS
 * control write) and the handle loses UV_HANDLE_WRITABLE before that queue
 * drains, uv_try_write() reports EAGAIN while uv_write() fails synchronously
 * with EPIPE. That synchronous failure must clear ssl->write_buffer so later
 * try_write calls do not get stuck on EAGAIN. */
TEST(cat_ssl, a_synchronously_failed_try_write_does_not_livelock_eagain)
{
    cat_socket_t *clientSocket, *serverSocket;
    cat_socket_t connSocket;
#ifdef SIGPIPE
    void (*old_sigpipe)(int) = signal(SIGPIPE, SIG_IGN);
    DEFER(signal(SIGPIPE, old_sigpipe));
#endif

    X509KeyCertPairConfig serverConfig = {
        {"issuer", publicCAPair},
        {"keyType", "RSA2048"},
        {"C", "CN"},
        {"O", "Test"},
        {"CN", "localhost"},
        {"notBeforeOffsetSeconds", 0},
        {"notAfterOffsetSeconds", 30 * 86400},
        {"keyUsage", "critical,digitalSignature"},
        {"extKeyUsage", "critical,serverAuth"},
        {"basicConstraints", "critical,CA:FALSE"},
        {"subjectAltName", "DNS:localhost,IP:127.0.0.1"},
    };
    auto serverPair = X509KeyCertPair::create(serverConfig);

    test_load_cert_t certs = {
        .caCert = strdup(publicCAPair->certPEMString().c_str()),
        .caKey = strdup(publicCAPair->privKeyPEMString().c_str()),
        .severCert = strdup(serverPair->certPEMString().c_str()),
        .severKey = strdup(serverPair->privKeyPEMString().c_str()),
        .clientCert = nullptr,
        .clientKey = nullptr
    };
    DEFER([certs] {
        free((void *) certs.caCert);
        free((void *) certs.caKey);
        free((void *) certs.severCert);
        free((void *) certs.severKey);
    }());

#ifdef CAT_OS_WIN
    std::string pipe_path = string_format(TEST_PIPE_PATH_FMT, get_random_bytes(8).c_str());
    serverSocket = cat_socket_create(nullptr, CAT_SOCKET_TYPE_PIPE);
    ASSERT_NE(serverSocket, nullptr);
    DEFER(cat_socket_close(serverSocket));
    ASSERT_TRUE(cat_socket_bind_to(serverSocket, pipe_path.data(), pipe_path.size(), 0));
#else
    serverSocket = cat_socket_create(nullptr, CAT_SOCKET_TYPE_TCP);
    ASSERT_NE(serverSocket, nullptr);
    DEFER(cat_socket_close(serverSocket));
    ASSERT_TRUE(cat_socket_bind_to(serverSocket, CAT_STRL(TEST_LISTEN_IPV4), 0));
#endif
    ASSERT_TRUE(cat_socket_listen(serverSocket, TEST_SERVER_BACKLOG));

    ASSERT_EQ(cat_socket_create(&connSocket, cat_socket_get_simple_type(serverSocket)), &connSocket);
    DEFER(cat_socket_close(&connSocket));

    wait_group server_wg;
    cat_bool_t server_ready = cat_false;
    cat_bool_t test_done = cat_false;
#ifdef CAT_OS_WIN
    cat_bool_t close_peer = cat_false;
    cat_bool_t peer_closed = cat_false;
#endif
    co([&] {
        server_wg++;
        DEFER(server_wg--);
        ASSERT_TRUE(cat_socket_accept(serverSocket, &connSocket));
#ifndef CAT_OS_WIN
        ASSERT_GT(cat_socket_set_recv_buffer_size(&connSocket, 4 << 10), 0);
#endif
        cat_socket_crypto_options_t options;
        cat_socket_crypto_options_init(&options, false);
        options.context = (void *) &certs;
        options.load_certificate = load_cert_test_callback;
        ASSERT_TRUE(cat_socket_enable_crypto(&connSocket, &options));
        server_ready = cat_true;
#ifdef CAT_OS_WIN
        for (int round = 0; round < 1000 && !close_peer && !test_done; round++) {
            ASSERT_TRUE(cat_time_delay(1));
        }
        if (close_peer) {
            ASSERT_TRUE(cat_socket_close(&connSocket));
            peer_closed = cat_true;
        }
#else
        for (int round = 0; round < 1000 && !test_done; round++) {
            ASSERT_TRUE(cat_time_delay(1));
        }
#endif
    });
    DEFER(test_done = cat_true; server_wg(TEST_IO_TIMEOUT));

#ifndef CAT_OS_WIN
    std::string bg_payload(4 << 20, 'x');
    uv_write_t bg_write = {};
    uv_shutdown_t shutdown_req = {};
    wait_group req_wg;
    DEFER(req_wg(TEST_IO_TIMEOUT));
#endif

#ifdef CAT_OS_WIN
    clientSocket = cat_socket_create(nullptr, CAT_SOCKET_TYPE_PIPE);
    ASSERT_NE(clientSocket, nullptr);
    DEFER(cat_socket_close(clientSocket));
    ASSERT_TRUE(cat_socket_connect_to(clientSocket, pipe_path.data(), pipe_path.size(), 0));
#else
    clientSocket = cat_socket_create(nullptr, CAT_SOCKET_TYPE_TCP);
    ASSERT_NE(clientSocket, nullptr);
    DEFER(cat_socket_close(clientSocket));
    ASSERT_TRUE(cat_socket_connect_to(clientSocket, CAT_STRL(TEST_LISTEN_IPV4),
        cat_socket_get_port(serverSocket, false)));
#endif
    cat_socket_crypto_options_t options;
    cat_socket_crypto_options_init(&options, true);
    options.ca_file = ".";
    options.context = (void *) &certs;
    options.load_ca = load_ca_test_callback;
    options.peer_name = "localhost";
    ASSERT_TRUE(cat_socket_enable_crypto(clientSocket, &options));

    for (int round = 0; round < 1000 && !server_ready; round++) {
        ASSERT_TRUE(cat_time_delay(1));
    }
    ASSERT_TRUE(server_ready);

#ifdef CAT_OS_WIN
    /* On Windows UV_NAMED_PIPE, uv_try_write() unconditionally returns
     * UV_EAGAIN while uv_write() calls WriteFile() and fails synchronously
     * once the peer handle is closed. */
    close_peer = cat_true;
    for (int round = 0; round < 1000 && !peer_closed; round++) {
        ASSERT_TRUE(cat_time_delay(1));
    }
    ASSERT_TRUE(peer_closed);
#else
    ASSERT_GT(cat_socket_set_send_buffer_size(clientSocket, 8 << 10), 0);
    uv_stream_t *stream = &clientSocket->internal->u.stream;
    uv_buf_t bg_buf = uv_buf_init(bg_payload.data(), (unsigned int) bg_payload.size());
    bg_write.data = &req_wg;
    req_wg++;
    ASSERT_EQ(uv_write(&bg_write, stream, &bg_buf, 1, [](uv_write_t *req, int) {
        (*static_cast<wait_group *>(req->data))--;
    }), 0);
    ASSERT_GT(stream->write_queue_size, (size_t) 0);

    shutdown_req.data = &req_wg;
    req_wg++;
    ASSERT_EQ(uv_shutdown(&shutdown_req, stream, [](uv_shutdown_t *req, int) {
        (*static_cast<wait_group *>(req->data))--;
    }), 0);
#endif

    const char msg[] = "ping";
    cat_socket_write_vector_t small_vec = cat_socket_write_vector_init(msg, sizeof(msg) - 1);
    ssize_t first_try = cat_socket_try_write(clientSocket, &small_vec, 1);
    ssize_t second_try = cat_socket_try_write(clientSocket, &small_vec, 1);
    ASSERT_LT(first_try, 0);
    ASSERT_NE(first_try, (ssize_t) CAT_EAGAIN);
    ASSERT_EQ(second_try, first_try);
}

#endif

TEST(cat_ssl, multi_record_data_remains_visible_to_has_buffered_data)
{
    X509KeyCertPairConfig config = {
        {"keyType", "RSA2048"},
        {"C", "CN"},
        {"O", "Test"},
        {"CN", "localhost"},
        {"notBeforeOffsetSeconds", 0},
        {"notAfterOffsetSeconds", 30 * 86400},
        {"keyUsage", "critical,digitalSignature,keyEncipherment"},
        {"extKeyUsage", "critical,serverAuth"},
        {"basicConstraints", "critical,CA:FALSE"},
        {"subjectAltName", "DNS:localhost,IP:127.0.0.1"},
    };
    auto pair = X509KeyCertPair::create(config);
    ASSERT_NE(pair, nullptr);
    auto paths = pair->exportPEMs();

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

    cat_socket_crypto_options_t server_options, client_options;
    cat_socket_crypto_options_init(&server_options, cat_false);
    server_options.certificate = paths.cert;
    server_options.certificate_key = paths.key;
    cat_socket_crypto_options_init(&client_options, cat_true);
    client_options.allow_self_signed = cat_true;
    client_options.peer_name = "localhost";

    wait_group wg;
    cat_bool_t server_ready = cat_false;
    co([&] {
        wg++;
        DEFER(wg--);
        server_ready = cat_socket_enable_crypto(&connection, &server_options);
    });
    ASSERT_TRUE(cat_socket_enable_crypto(&client, &client_options));
    ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
    ASSERT_TRUE(server_ready);

    std::string first_record(8192, 'a');
    std::string second_record(100, 'b');
    ASSERT_TRUE(cat_socket_send(&connection, first_record.data(), first_record.size()));
    ASSERT_TRUE(cat_socket_send(&connection, second_record.data(), second_record.size()));
    ASSERT_EQ(cat_time_delay(20), CAT_RET_OK);

    std::string out_first(first_record.size(), '\0');
    ASSERT_EQ(cat_socket_read(&client, out_first.data(), out_first.size()),
        (ssize_t) out_first.size());
    ASSERT_EQ(out_first, first_record);
    ASSERT_TRUE(cat_socket_has_buffered_data(&client));

    std::string out_second(second_record.size(), '\0');
    ASSERT_EQ(cat_socket_read(&client, out_second.data(), out_second.size()),
        (ssize_t) out_second.size());
    ASSERT_EQ(out_second, second_record);
    ASSERT_FALSE(cat_socket_has_buffered_data(&client));
}

TEST(cat_ssl, handshake_with_large_certificate_chain_does_not_deadlock)
{
    X509KeyCertPairConfig config = {
        {"keyType", "RSA2048"},
        {"C", "CN"},
        {"O", "Test"},
        {"CN", "localhost"},
        {"notBeforeOffsetSeconds", 0},
        {"notAfterOffsetSeconds", 30 * 86400},
        {"keyUsage", "critical,digitalSignature,keyEncipherment"},
        {"extKeyUsage", "critical,serverAuth"},
        {"basicConstraints", "critical,CA:FALSE"},
        {"subjectAltName", "DNS:localhost,IP:127.0.0.1"},
    };
    auto pair = X509KeyCertPair::create(config);
    ASSERT_NE(pair, nullptr);
    auto paths = pair->exportPEMs();
    std::string single_cert = pair->certPEMString();

    /* Sweep chain lengths spanning the 16709-byte write_buffer and 17408-byte
     * default BIO pair capacities so flights between 16710 and 17408 bytes are
     * covered alongside multi-BIO-fill flights above 17408 bytes. */
    for (int cert_count = 18; cert_count <= 25; cert_count++) {
        std::string chain_pem;
        for (int idx = 0; idx < cert_count; idx++) {
            chain_pem += single_cert;
        }
        std::string chain_path = get_random_path() + ".pem";
        FILE *fp = fopen(chain_path.c_str(), "wb");
        ASSERT_NE(fp, nullptr);
        ASSERT_EQ(fwrite(chain_pem.data(), 1, chain_pem.size(), fp), chain_pem.size());
        ASSERT_EQ(fclose(fp), 0);
        DEFER(cat_fs_unlink(chain_path.c_str()));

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

        cat_socket_crypto_options_t server_options, client_options;
        cat_socket_crypto_options_init(&server_options, cat_false);
        server_options.certificate = chain_path.c_str();
        server_options.certificate_key = paths.key;
        server_options.no_ticket = cat_true;
        cat_socket_crypto_options_init(&client_options, cat_true);
        client_options.verify_peer = cat_false;
        client_options.verify_peer_name = cat_false;

        wait_group wg;
        cat_bool_t server_ready = cat_false;
        co([&] {
            wg++;
            DEFER(wg--);
            server_ready = cat_socket_enable_crypto_ex(&connection, &server_options, TEST_IO_TIMEOUT);
            if (server_ready) {
                char req[2] = {};
                EXPECT_EQ(cat_socket_read_ex(&connection, req, sizeof(req), TEST_IO_TIMEOUT), 2);
                EXPECT_EQ(std::string(req, 2), "hi");
                EXPECT_TRUE(cat_socket_send_ex(&connection, CAT_STRL("ok"), TEST_IO_TIMEOUT));
            }
        });

        cat_bool_t client_ready = cat_socket_enable_crypto_ex(&client, &client_options, TEST_IO_TIMEOUT);
        ASSERT_TRUE(client_ready) << "cert_count=" << cert_count;
        ASSERT_TRUE(cat_socket_send_ex(&client, CAT_STRL("hi"), TEST_IO_TIMEOUT));
        char buf[2] = {};
        ASSERT_EQ(cat_socket_read_ex(&client, buf, sizeof(buf), TEST_IO_TIMEOUT), 2);
        ASSERT_EQ(std::string(buf, 2), "ok");
        ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
        ASSERT_TRUE(server_ready);
    }
}

namespace {

struct custom_ext_cert_ctx_s {
    EVP_PKEY *pkey;
    X509 *cert;
};

cat_bool_t load_custom_ext_cert_callback(cat_ssl_context_t *context, cat_socket_crypto_options_t *options)
{
    const custom_ext_cert_ctx_s *cert_ctx = (const custom_ext_cert_ctx_s *) options->context;

    if (SSL_CTX_use_certificate(context->ctx, cert_ctx->cert) != 1 ||
        SSL_CTX_use_PrivateKey(context->ctx, cert_ctx->pkey) != 1 ||
        SSL_CTX_check_private_key(context->ctx) != 1) {
        return cat_false;
    }
    return cat_true;
}

cat_bool_t extend_handshake_read_buffer_callback(cat_ssl_t *ssl, void *data)
{
    size_t target_size = *(const size_t *) data;
    return cat_buffer_extend(&ssl->read_buffer, target_size);
}

X509 *create_x509_with_custom_extension(EVP_PKEY *pkey, size_t ext_len)
{
    X509 *x509 = X509_new();
    if (x509 == nullptr) {
        return nullptr;
    }
    if (X509_set_version(x509, 2) != 1 ||
        ASN1_INTEGER_set(X509_get_serialNumber(x509), 1) != 1 ||
        X509_gmtime_adj(X509_getm_notBefore(x509), 0) == nullptr ||
        X509_gmtime_adj(X509_getm_notAfter(x509), 86400) == nullptr ||
        X509_set_pubkey(x509, pkey) != 1) {
        X509_free(x509);
        return nullptr;
    }

    X509_NAME *name = (X509_NAME *) X509_get_subject_name(x509);
    if (X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC,
            (const unsigned char *) "localhost", -1, -1, 0) != 1 ||
        X509_set_issuer_name(x509, name) != 1) {
        X509_free(x509);
        return nullptr;
    }

    X509V3_CTX v3ctx = {};
    X509V3_set_ctx(&v3ctx, x509, x509, nullptr, nullptr, 0);
    X509_EXTENSION *san = X509V3_EXT_conf_nid(nullptr, &v3ctx,
        NID_subject_alt_name, "DNS:localhost,IP:127.0.0.1");
    if (san == nullptr || X509_add_ext(x509, san, -1) != 1) {
        X509_EXTENSION_free(san);
        X509_free(x509);
        return nullptr;
    }
    X509_EXTENSION_free(san);

    if (ext_len > 0) {
        ASN1_OBJECT *obj = OBJ_txt2obj("1.2.3.4.5.6.7.8.1", 1);
        ASN1_OCTET_STRING *oct = ASN1_OCTET_STRING_new();
        std::string payload(ext_len, 'E');
        if (obj == nullptr || oct == nullptr ||
            ASN1_OCTET_STRING_set(oct, (const unsigned char *) payload.data(),
                (int) payload.size()) != 1) {
            ASN1_OCTET_STRING_free(oct);
            ASN1_OBJECT_free(obj);
            X509_free(x509);
            return nullptr;
        }
        X509_EXTENSION *custom = X509_EXTENSION_create_by_OBJ(nullptr, obj, 0, oct);
        ASN1_OCTET_STRING_free(oct);
        ASN1_OBJECT_free(obj);
        if (custom == nullptr || X509_add_ext(x509, custom, -1) != 1) {
            X509_EXTENSION_free(custom);
            X509_free(x509);
            return nullptr;
        }
        X509_EXTENSION_free(custom);
    }

    if (X509_sign(x509, pkey, EVP_sha256()) == 0) {
        X509_free(x509);
        return nullptr;
    }
    return x509;
}

} // namespace

TEST(cat_ssl, handshake_with_arbitrary_certificate_extension_sizes)
{
    EVP_PKEY *pkey = EVP_RSA_gen(2048);
    ASSERT_NE(pkey, nullptr);
    DEFER(EVP_PKEY_free(pkey));

    X509 *base_cert = create_x509_with_custom_extension(pkey, 0);
    ASSERT_NE(base_cert, nullptr);
    int base_der_len = i2d_X509(base_cert, nullptr);
    X509_free(base_cert);
    ASSERT_GT(base_der_len, 0);

    std::vector<size_t> ext_sizes = {
        0, 1, 127, 128, 255, 256, 4096,
        20000, 32767, 32768, 32769, 34816, 50000, 65535, 75000,
    };
    /* Sweep across the 16384-byte TLS record limit, 16709-byte CAT_SSL_BUFFER_SIZE,
     * and 17408-byte default OpenSSL BIO pair capacity with fine steps. */
    size_t sweep_start = (size_t) base_der_len + 600 < 16384 ? 16384 - (size_t) base_der_len - 600 : 14000;
    size_t sweep_end = 17408 - (size_t) base_der_len + 400;
    for (size_t sz = sweep_start; sz <= sweep_end; sz += 64) {
        ext_sizes.push_back(sz);
    }
    /* Also probe +/-1 byte around the CAT_SSL_BUFFER_SIZE and 17408 BIO boundaries. */
    for (size_t target : {(size_t) 16384, (size_t) CAT_SSL_BUFFER_SIZE, (size_t) 17408}) {
        if (target > (size_t) base_der_len + 420) {
            size_t center = target - (size_t) base_der_len - 420;
            for (size_t delta = 0; delta <= 60; delta += 15) {
                ext_sizes.push_back(center + delta - 1);
                ext_sizes.push_back(center + delta);
                ext_sizes.push_back(center + delta + 1);
            }
        }
    }

    const cat_ssl_protocols_t protocol_list[] = {
        CAT_SSL_PROTOCOL_TLSv1_2,
#ifdef TLS1_3_VERSION
        CAT_SSL_PROTOCOL_TLSv1_3,
#endif
    };

    for (cat_ssl_protocols_t proto : protocol_list) {
        for (size_t ext_len : ext_sizes) {
            X509 *cert = create_x509_with_custom_extension(pkey, ext_len);
            ASSERT_NE(cert, nullptr) << "ext_len=" << ext_len;
            DEFER(X509_free(cert));
            custom_ext_cert_ctx_s cert_ctx = {pkey, cert};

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

            cat_socket_crypto_options_t server_options, client_options;
            cat_socket_crypto_options_init(&server_options, cat_false);
            server_options.protocols = proto;
            server_options.no_ticket = cat_true;
            server_options.context = &cert_ctx;
            server_options.load_certificate = load_custom_ext_cert_callback;

            cat_socket_crypto_options_init(&client_options, cat_true);
            client_options.protocols = proto;
            client_options.allow_self_signed = cat_true;
            client_options.peer_name = "localhost";

            wait_group wg;
            cat_bool_t server_ready = cat_false;
            co([&] {
                wg++;
                DEFER(wg--);
                server_ready = cat_socket_enable_crypto_ex(&connection, &server_options, TEST_IO_TIMEOUT);
                if (server_ready) {
                    char req[2] = {};
                    EXPECT_EQ(cat_socket_read_ex(&connection, req, sizeof(req), TEST_IO_TIMEOUT), 2);
                    EXPECT_EQ(std::string(req, 2), "hi");
                    EXPECT_TRUE(cat_socket_send_ex(&connection, CAT_STRL("ok"), TEST_IO_TIMEOUT));
                }
            });

            cat_bool_t client_ready = cat_socket_enable_crypto_ex(&client, &client_options, TEST_IO_TIMEOUT);
            ASSERT_TRUE(client_ready) << "proto=" << proto << " ext_len=" << ext_len;
            ASSERT_TRUE(cat_socket_send_ex(&client, CAT_STRL("hi"), TEST_IO_TIMEOUT));
            char buf[2] = {};
            ASSERT_EQ(cat_socket_read_ex(&client, buf, sizeof(buf), TEST_IO_TIMEOUT), 2);
            ASSERT_EQ(std::string(buf, 2), "ok");
            ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
            ASSERT_TRUE(server_ready);
        }
    }

    /* Also exercise the read-buffer -> BIO drain path: coalesce a ~25 KiB flight
     * into one TCP write arriving into a 64 KiB handshake read_buffer (> 17 KiB BIO). */
    X509 *big_cert = create_x509_with_custom_extension(pkey, 24000);
    ASSERT_NE(big_cert, nullptr);
    DEFER(X509_free(big_cert));
    custom_ext_cert_ctx_s big_ctx = {pkey, big_cert};

    cat_socket_t server, relay_listener, client;
    ASSERT_EQ(cat_socket_create(&server, CAT_SOCKET_TYPE_TCP4), &server);
    DEFER(cat_socket_close(&server));
    ASSERT_TRUE(cat_socket_bind_to(&server, CAT_STRL(TEST_LISTEN_IPV4), 0));
    ASSERT_TRUE(cat_socket_listen(&server, TEST_SERVER_BACKLOG));

    ASSERT_EQ(cat_socket_create(&relay_listener, CAT_SOCKET_TYPE_TCP4), &relay_listener);
    DEFER(cat_socket_close(&relay_listener));
    ASSERT_TRUE(cat_socket_bind_to(&relay_listener, CAT_STRL(TEST_LISTEN_IPV4), 0));
    ASSERT_TRUE(cat_socket_listen(&relay_listener, TEST_SERVER_BACKLOG));

    wait_group wg;
    cat_bool_t server_ready = cat_false;
    co([&] {
        wg++;
        DEFER(wg--);
        cat_socket_t connection;
        ASSERT_EQ(cat_socket_create(&connection, CAT_SOCKET_TYPE_TCP), &connection);
        DEFER(cat_socket_close(&connection));
        ASSERT_TRUE(cat_socket_accept_ex(&server, &connection, TEST_IO_TIMEOUT));

        cat_socket_crypto_options_t server_options;
        cat_socket_crypto_options_init(&server_options, cat_false);
        server_options.protocols = CAT_SSL_PROTOCOL_TLSv1_2;
        server_options.no_ticket = cat_true;
        server_options.context = &big_ctx;
        server_options.load_certificate = load_custom_ext_cert_callback;
        server_ready = cat_socket_enable_crypto_ex(&connection, &server_options, TEST_IO_TIMEOUT);
        if (server_ready) {
            char req[2] = {};
            EXPECT_EQ(cat_socket_read_ex(&connection, req, sizeof(req), TEST_IO_TIMEOUT), 2);
            EXPECT_EQ(std::string(req, 2), "hi");
            EXPECT_TRUE(cat_socket_send_ex(&connection, CAT_STRL("ok"), TEST_IO_TIMEOUT));
        }
    });

    co([&] {
        wg++;
        DEFER(wg--);
        cat_socket_t down, up;
        ASSERT_EQ(cat_socket_create(&down, CAT_SOCKET_TYPE_TCP), &down);
        DEFER(cat_socket_close(&down));
        ASSERT_TRUE(cat_socket_accept_ex(&relay_listener, &down, TEST_IO_TIMEOUT));
        ASSERT_EQ(cat_socket_create(&up, CAT_SOCKET_TYPE_TCP4), &up);
        DEFER(cat_socket_close(&up));
        ASSERT_TRUE(cat_socket_connect_to(&up, CAT_STRL(TEST_LISTEN_IPV4),
            cat_socket_get_sock_port(&server)));

        wait_group pump_wg;
        co([&] {
            pump_wg++;
            DEFER(pump_wg--);
            char buf[8192];
            while (true) {
                ssize_t n = cat_socket_recv_ex(&down, buf, sizeof(buf), TEST_IO_TIMEOUT);
                if (n <= 0 || !cat_socket_send_ex(&up, buf, (size_t) n, TEST_IO_TIMEOUT)) {
                    break;
                }
            }
        });
        std::string coalesced;
        char buf[8192];
        while (true) {
            ssize_t n = cat_socket_recv_ex(&up, buf, sizeof(buf), 30);
            if (n > 0) {
                coalesced.append(buf, (size_t) n);
                continue;
            }
            if (!coalesced.empty()) {
                if (!cat_socket_send_ex(&down, coalesced.data(), coalesced.size(), TEST_IO_TIMEOUT)) {
                    break;
                }
                coalesced.clear();
            }
            if (n == 0 || cat_get_last_error_code() != CAT_ETIMEDOUT) {
                break;
            }
        }
        pump_wg(TEST_IO_TIMEOUT);
    });

    ASSERT_EQ(cat_socket_create(&client, CAT_SOCKET_TYPE_TCP4), &client);
    DEFER(cat_socket_close(&client));
    ASSERT_TRUE(cat_socket_connect_to(&client, CAT_STRL(TEST_LISTEN_IPV4),
        cat_socket_get_sock_port(&relay_listener)));

    size_t large_rbuf = 65536;
    cat_socket_crypto_options_t client_options;
    cat_socket_crypto_options_init(&client_options, cat_true);
    client_options.protocols = CAT_SSL_PROTOCOL_TLSv1_2;
    client_options.allow_self_signed = cat_true;
    client_options.peer_name = "localhost";
    client_options.before_handshake_callback = extend_handshake_read_buffer_callback;
    client_options.before_handshake_callback_data = &large_rbuf;

    cat_bool_t client_ready = cat_socket_enable_crypto_ex(&client, &client_options, TEST_IO_TIMEOUT);
    if (client_ready) {
        EXPECT_TRUE(cat_socket_send_ex(&client, CAT_STRL("hi"), TEST_IO_TIMEOUT));
        char buf[2] = {};
        EXPECT_EQ(cat_socket_read_ex(&client, buf, sizeof(buf), TEST_IO_TIMEOUT), 2);
        EXPECT_EQ(std::string(buf, 2), "ok");
    }
    cat_socket_close(&client);
    ASSERT_TRUE(wg(TEST_IO_TIMEOUT));
    ASSERT_TRUE(client_ready);
    ASSERT_TRUE(server_ready);
}

#endif
