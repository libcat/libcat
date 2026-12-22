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
  |         dixyes <dixyes@gmail.com>                                        |
  |         codinghuang <2812240764@qq.com>                                  |
  +--------------------------------------------------------------------------+
 */

#include "test.h"

#include "cat_thread.h"

#if defined(CAT_OS_WIN) && defined(_DEBUG)
#include <crtdbg.h>
#endif

#ifdef CAT_OS_UNIX_LIKE
#include <sys/types.h>
#endif

#include <list>
#include <fstream>
#include <sstream>

namespace testing
{
    cat_timeout_t CONFIG_IO_TIMEOUT = (!is_valgrind() ? 30 : 60) * 1000;
    uint32_t CONFIG_MAX_REQUESTS = !is_valgrind() ? 128 : 64;
    uint32_t CONFIG_MAX_CONCURRENCY = !is_valgrind() ? 64 : 8;

    /* REMOTE_HTTP_SERVER */
    std::string CONFIG_REMOTE_HTTP_SERVER_HOST = "http.badssl.com";
    int CONFIG_REMOTE_HTTP_SERVER_PORT = 80;
    std::string CONFIG_REMOTE_HTTP_SERVER_KEYWORD = "http.badssl.com";
    /* REMOTE_HTTPS_SERVER */
    std::string CONFIG_REMOTE_HTTPS_SERVER_HOST = "sha256.badssl.com";
    int CONFIG_REMOTE_HTTPS_SERVER_PORT = 443;
    std::string CONFIG_REMOTE_HTTPS_SERVER_KEYWORD = "sha256.badssl.com";
    /* REMOTE_IPV6_HTTP_SERVER */
    std::string CONFIG_REMOTE_IPV6_HTTP_SERVER_HOST = "www.taobao.com";
    /* TMP_PATH */
    std::string CONFIG_TMP_PATH = "/tmp";

    bool has_debugger(void)
    {
#ifdef CAT_OS_WIN
        BOOL debugger_present = FALSE;
        CheckRemoteDebuggerPresent(GetCurrentProcess(), &debugger_present);
        return debugger_present == TRUE;
#else
        return get_debugger_name() != nullptr;
#endif
    }

    const char *get_debugger_name(void)
    {
#ifdef CAT_OS_LINUX
        std::string proc_path = string_format("/proc/%d/status", getppid());
        std::ifstream proc_file(proc_path);
        if (proc_file.good()) {
            std::string line;
            getline(proc_file, line);
            if (line.find("gdb") != std::string::npos) {
                return "gdb";
            } else if (line.find("ltrace") != std::string::npos) {
                return "ltrace";
            } else if (line.find("strace") != std::string::npos) {
                return "strace";
            }
        }
#endif
        return nullptr;
    }

    bool futex_available(void)
    {
        cat_futex_t word;
        cat_atomic_int32_init(&word, 0);
        if (cat_futex_wake(&word, 1)) {
            return true;
        }
        return cat_get_last_error_code() != CAT_ENOTSUP;
    }

    bool file_exists(const char *filename)
    {
        std::ifstream file(filename);
        return file.good();
    }

    std::string file_get_contents(const char *filename)
    {
        std::stringstream ss;
        ss << std::ifstream(filename).rdbuf();
        return ss.str();
    }

    bool file_put_contents(const char *filename, const std::string content)
    {
        return file_put_contents(filename, content.c_str(), content.length());
    }

    bool file_put_contents(const char *filename, const char *content, size_t length)
    {
        FILE *file = fopen(filename, "w"
#ifdef CAT_OS_WIN
            // for no LF -> CRLF auto translation on Windows
            "b"
#endif
        );
        if (file == NULL) {
            return false;
        }
        ssize_t nwrite = fwrite(content, sizeof(char), length, file);
        fclose(file);
        return nwrite == length;
    }

    bool remove_file(const char *filename)
    {
        return remove(filename) == 0;
    }

    std::string get_random_bytes(size_t length)
    {
        CAT_ASSERT(length > 0);
        char *buffer = (char *) cat_malloc(length);
        CAT_ASSERT(buffer != NULL);
        DEFER(cat_free(buffer));
        (void) cat_snrand(buffer, length);
        return std::string(buffer, length);
    }

    cat_coroutine_t *co(std::function<void(void)> function)
    {
        std::function<void(void)> *function_ptr = new std::function<void(void)>(function);
        return cat_coroutine_run(nullptr, [](cat_data_t *data)->cat_data_t* {
            std::function<void(void)> *function = (std::function<void(void)> *) data;
            (*function)();
            delete function;
            return nullptr;
        }, function_ptr);
    }

    bool defer(std::function<void(void)> function)
    {
        std::function<void(void)> *function_ptr = new std::function<void(void)>(function);
        return cat_event_loop_defer_task_create([](cat_event_loop_defer_task_t *task, cat_data_t *data) {
            std::function<void(void)> *function = (std::function<void(void)> *) data;
            (*function)();
            delete function;
            cat_event_loop_defer_task_close(task);
        }, function_ptr);
    }

    struct work_context_s {
        std::function<void(void)> function;
        uv_sem_t sem;
        std::atomic<int> references;
    };

    static void work_context_release(struct work_context_s *context)
    {
        if (context->references.fetch_sub(1) == 1) {
            uv_sem_destroy(&context->sem);
            delete context;
        }
    }

    bool work(cat_work_kind_t kind, std::function<void(void)> function, cat_timeout_t timeout)
    {
        int error;
        bool ret = true, wait = true, done = false;
        /* The worker may start after this function returned, for example when
         * the work times out, so the context can not live on the stack. The
         * caller and the worker release one reference each. */
        struct work_context_s *context = new (std::nothrow) struct work_context_s;
        if (context == nullptr) {
            cat_update_last_error(CAT_ENOMEM, "Alloc for the work context failed");
            return false;
        }
        error = uv_sem_init(&context->sem, 0);
        if (error != 0) {
            delete context;
            cat_update_last_error_with_reason(error, "Sem init failed");
            return false;
        }
        context->function = function;
        context->references = 2;
        cat_coroutine_t *waiter = cat_coroutine_get_current();
        cat_coroutine_t *worker = co([&] {
            ret = cat_work(kind, [](cat_data_t *data) {
                struct work_context_s *context = (struct work_context_s *) data;
                std::function<void(void)> function = context->function; // must copy it
                uv_sem_post(&context->sem); // notify
                work_context_release(context);
                function();
            }, nullptr, context, timeout);
            done = true;
            if (wait) {
                cat_coroutine_resume(waiter, nullptr, nullptr);
            }
        });
        if (ret) {
            uv_sem_wait(&context->sem);
        }
        cat_coroutine_yield(nullptr, nullptr);
        wait = false;
        if (!done) {
            cat_coroutine_resume(worker, nullptr, nullptr);
        }
        work_context_release(context);

        return ret;
    }

    static std::list<std::function<void(void)>> shutdown_functions;

    void register_shutdown_function(std::function<void(void)> function)
    {
        shutdown_functions.push_back(function);
    }

    static void call_shutdown_functions(void)
    {
        for (auto const& f : shutdown_functions) {
            f();
        }
    }

#ifdef CAT_SSL
    std::shared_ptr<X509KeyCertPair> publicCAPair;
#endif
}

class BootstrapEnvironment : public testing::Environment
{
public:
#ifdef CAT_THREAD_SAFE
    /* the storage of the harness main thread, which the thread module keeps a
     * pointer to for the whole run */
    static cat_thread_t main_thread_instance;
#endif

    virtual void SetUp()
    {
        ASSERT_TRUE(cat_module_init_all());
        ASSERT_TRUE(cat_http_module_init());
#ifdef CAT_CURL
        ASSERT_TRUE(cat_curl_module_init());
#endif
        ASSERT_TRUE(cat_runtime_init_all());
#ifdef CAT_THREAD_SAFE
        /* the harness is the host, so it tells the library which thread is the
         * main thread; without this no main thread exists */
        ASSERT_TRUE(cat_thread_register_main(&main_thread_instance));
#endif
#ifdef CAT_CURL
        ASSERT_TRUE(cat_curl_runtime_init());
#endif
#ifdef CAT_PQ
        ASSERT_TRUE(cat_pq_runtime_init());
#endif
        cat_set_error_output(stderr);

        ASSERT_TRUE(cat_run(CAT_RUN_EASY));
        ASSERT_NE(cat_coroutine_get_current(), nullptr);

        /* IO_TIMEOUT */
        if (cat_env_exists("TEST_IO_TIMEOUT")) {
            char *timeout = cat_env_get("TEST_IO_TIMEOUT");
            testing::CONFIG_IO_TIMEOUT = atoi(timeout);
            cat_free(timeout);
        }
        cat_socket_set_global_timeout(TEST_IO_TIMEOUT);
        cat_socket_set_global_accept_timeout(TEST_IO_TIMEOUT);
        /* MAX_REQUEST */
        if (cat_env_exists("TEST_MAX_REQUESTS")) {
            char *n = cat_env_get("TEST_MAX_REQUESTS");
            testing::CONFIG_MAX_REQUESTS = atoi(n);
            cat_free(n);
        }
        /* MAX_CONCURRENCY */
        if (cat_env_exists("TEST_MAX_CONCURRENCY")) {
            char *c = cat_env_get("TEST_MAX_CONCURRENCY");
            testing::CONFIG_MAX_CONCURRENCY = atoi(c);
            cat_free(c);
        }

        /* REMOTE_HTTP_SERVER */
        if (cat_env_exists("TEST_REMOTE_HTTP_SERVER_HOST")) {
            char *host = cat_env_get("TEST_REMOTE_HTTP_SERVER_HOST");
            testing::CONFIG_REMOTE_HTTP_SERVER_HOST = host;
            cat_free(host);
        }
        if (cat_env_exists("TEST_REMOTE_HTTP_SERVER_PORT")) {
            char *port = cat_env_get("TEST_REMOTE_HTTP_SERVER_PORT");
            testing::CONFIG_REMOTE_HTTP_SERVER_PORT = atoi(port);
            cat_free(port);
        }
        if (cat_env_exists("TEST_REMOTE_HTTP_SERVER_KEYWORD")) {
            char *keyword = cat_env_get("TEST_REMOTE_HTTP_SERVER_KEYWORD");
            testing::CONFIG_REMOTE_HTTP_SERVER_KEYWORD = keyword;
            cat_free(keyword);
        }
        /* REMOTE_HTTPS_SERVER */
        if (cat_env_exists("TEST_REMOTE_HTTPS_SERVER_HOST")) {
            char *host = cat_env_get("TEST_REMOTE_HTTPS_SERVER_HOST");
            testing::CONFIG_REMOTE_HTTPS_SERVER_HOST = host;
            cat_free(host);
        }
        if (cat_env_exists("TEST_REMOTE_HTTPS_SERVER_PORT")) {
            char *port = cat_env_get("TEST_REMOTE_HTTPS_SERVER_PORT");
            testing::CONFIG_REMOTE_HTTPS_SERVER_PORT = atoi(port);
            cat_free(port);
        }
        if (cat_env_exists("TEST_REMOTE_HTTPS_SERVER_KEYWORD")) {
            char *keyword = cat_env_get("TEST_REMOTE_HTTPS_SERVER_KEYWORD");
            testing::CONFIG_REMOTE_HTTPS_SERVER_KEYWORD = keyword;
            cat_free(keyword);
        }
        /* REMOTE_IPV6_HTTP_SERVER */
        if (cat_env_exists("TEST_REMOTE_IPV6_HTTP_SERVER_HOST")) {
            char *host = cat_env_get("TEST_REMOTE_IPV6_HTTP_SERVER_HOST");
            testing::CONFIG_REMOTE_IPV6_HTTP_SERVER_HOST = host;
            cat_free(host);
        }

        /* TMP_PATH */
        char *host = nullptr;
        if (!cat_env_is_empty("TEST_TMP_PATH")) {
            host = cat_env_get("TEST_TMP_PATH");
        }
#ifdef CAT_OS_WIN
        else if (!cat_env_is_empty("TEMP")) {
            host = cat_env_get("TEMP");
        } else if (!cat_env_is_empty("TMP")) {
            host = cat_env_get("TMP");
        }
#endif
        if (host != nullptr) {
            testing::CONFIG_TMP_PATH = host;
            cat_free(host);
        }

#ifdef CAT_SSL
        X509KeyCertPairConfig caConfig = {
            {"keyType", "RSA4096"},
            {"C", "CN"},
            {"O", "TestCA"},
            {"CN", "TestCA"},
            /* Some tests use this certificate as a server certificate and check
             * the peer name against it, and a common name alone names no host */
            {"subjectAltName", "DNS:TestCA"},
            {"notBeforeOffsetSeconds", 0},
            {"notAfterOffsetSeconds", 365 * 86400 /* 1 year */},
            {"keyUsage", "critical,digitalSignature,keyCertSign"},
            {"basicConstraints", "critical,CA:TRUE"},
        };
        publicCAPair = X509KeyCertPair::create(caConfig);
        if (publicCAPair == nullptr) {
            // ???
            abort();
        }
        publicCAPair->exportPEMs();
#endif
    }

    virtual void TearDown()
    {
        call_shutdown_functions();

        ASSERT_TRUE(cat_stop());
        ASSERT_EQ(cat_coroutine_get_count() , 1);

#ifdef CAT_CURL
        ASSERT_TRUE(cat_curl_runtime_shutdown());
#endif
        ASSERT_TRUE(cat_runtime_shutdown_all());
#ifdef CAT_PQ
        ASSERT_TRUE(cat_pq_runtime_close());
#endif
#ifdef CAT_CURL
        ASSERT_TRUE(cat_curl_runtime_close());
#endif
        ASSERT_TRUE(cat_runtime_close_all());
#ifdef CAT_CURL
        ASSERT_TRUE(cat_curl_module_shutdown());
#endif
        ASSERT_TRUE(cat_module_shutdown_all());
    }
};

#ifdef CAT_THREAD_SAFE
cat_thread_t BootstrapEnvironment::main_thread_instance;
#endif

int main(int argc, char *argv[])
{
#if defined(CAT_OS_WIN) && defined(_DEBUG)
    // CRT diagnostics must remain visible without waiting for an interactive dialog in CI.
    for (int report_type : {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT}) {
        _CrtSetReportMode(report_type, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(report_type, _CRTDBG_FILE_STDERR);
    }
#endif
    /* it may take ownership of the memory that argv points to */
    argv = cat_setup_args(argc, argv);

    ::testing::InitGoogleTest(&argc, argv);
#if GTEST_HAS_DEATH_TEST
    ::testing::GTEST_FLAG(death_test_style) = "threadsafe";
#endif
    ::testing::AddGlobalTestEnvironment(new BootstrapEnvironment);

    return RUN_ALL_TESTS();
}

TEST(test, defer)
{
    bool foo = false;
    DEFER(ASSERT_TRUE(foo));
    foo = true;
}

TEST(test, wait_group)
{
    bool done[10] = { false };
    {
        wait_group wg;
        for (int n = 0; n < 10; n++) {
            co([&, n] {
                wg++;
                DEFER(wg--);
                ASSERT_TRUE(cat_time_delay(n));
                done[n] = true;
            });
        }
    }
    for (int n = 0; n < 10; n++) {
        ASSERT_TRUE(done[n]);
    }
}

extern "C"
{
    void __ubsan_on_report()
    {
        FAIL() << "Encountered an undefined behavior sanitizer error";
    }
    void __asan_on_error(void)
    {
#ifndef CAT_OS_WIN
        FAIL() << "Encountered an address sanitizer error";
#else
        /* ASan holds the lock of its thread registry here, and GoogleTest starts a
         * thread on Windows the first time another thread reports a failure. That
         * CreateThread() waits for the same lock, so the report never comes out.
         * ASan ends the process after the report, which fails the run as well */
#endif
    }
    void __tsan_on_report()
    {
        FAIL() << "Encountered a thread sanitizer error";
    }
}
