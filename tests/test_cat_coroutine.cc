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

#if defined(CAT_OS_LINUX) && defined(CAT_COROUTINE_USE_USER_STACK) && GTEST_HAS_DEATH_TEST
#include <sys/resource.h>

TEST(cat_coroutine, stack_allocation_failure_and_recovery)
{
#ifdef CAT_COROUTINE_USE_ASAN
    char *original_options = cat_env_get_silent("ASAN_OPTIONS", nullptr);
    DEFER({
        if (original_options == nullptr) {
            EXPECT_EQ(uv_os_unsetenv("ASAN_OPTIONS"), 0);
        } else {
            EXPECT_TRUE(cat_env_set("ASAN_OPTIONS", original_options));
        }
        cat_free(original_options);
    });
    std::string options = original_options == nullptr ? "" : original_options;
    // Re-executed children must let recoverable stack allocation failures reach Libcat.
    options += ":allocator_may_return_null=1";
    ASSERT_TRUE(cat_env_set("ASAN_OPTIONS", options.c_str()));
#endif
    ASSERT_EXIT({
        FILE *statm = fopen("/proc/self/statm", "r");
        if (statm == nullptr) {
            std::exit(1);
        }
        size_t pages = 0;
        int scanned = fscanf(statm, "%zu", &pages);
        fclose(statm);
        if (scanned != 1 || pages == 0) {
            std::exit(2);
        }
        struct rlimit original;
        if (getrlimit(RLIMIT_AS, &original) != 0) {
            std::exit(3);
        }
        struct rlimit restricted = original;
        // Preserve existing mappings and room for diagnostics, but deny a new maximum-size stack.
        rlim_t used = static_cast<rlim_t>(pages) * cat_getpagesize();
        restricted.rlim_cur = std::min(original.rlim_cur, used + CAT_COROUTINE_MAX_STACK_SIZE / 2);
        if (setrlimit(RLIMIT_AS, &restricted) != 0) {
            std::exit(4);
        }
        auto function = [](cat_data_t *) -> cat_data_t * { return nullptr; };
        cat_coroutine_t supplied;
        cat_coroutine_t *allocated = cat_coroutine_create_ex(nullptr, function, CAT_COROUTINE_MAX_STACK_SIZE);
        cat_errno_t allocated_error = cat_get_last_error_code();
        cat_coroutine_t *provided = cat_coroutine_create_ex(&supplied, function, CAT_COROUTINE_MAX_STACK_SIZE);
        cat_errno_t provided_error = cat_get_last_error_code();
        if (setrlimit(RLIMIT_AS, &original) != 0) {
            std::exit(5);
        }
        if (allocated != nullptr || provided != nullptr ||
            allocated_error != CAT_ENOMEM || provided_error != CAT_ENOMEM) {
            std::exit(6);
        }
        cat_coroutine_t *recovered = cat_coroutine_create_ex(nullptr, function, CAT_COROUTINE_MAX_STACK_SIZE);
        if (recovered == nullptr || !cat_coroutine_close(recovered)) {
            std::exit(7);
        }
        std::exit(0);
    }, testing::ExitedWithCode(0), "");
}
#endif

#if 0
TEST(cat_coroutine, stackoverflow)
{
    co([] {
        std::function<void(void)> fn;
        fn = [&fn] {
            char buffer[CAT_BUFFER_COMMON_SIZE];
            memset(buffer, 0, sizeof(buffer));
            fn();
        };
        fn();
    });
}
#endif

TEST(cat_coroutine, set_default_stack_zero_size)
{
    cat_coroutine_stack_size_t original_size = CAT_COROUTINE_G(default_stack_size);
    cat_coroutine_stack_size_t new_size = 0;
    cat_coroutine_stack_size_t size;

    /* do nothing and return origin stack size */
    size = cat_coroutine_set_default_stack_size(new_size);
    ASSERT_EQ(original_size, size);
    ASSERT_EQ(original_size, CAT_COROUTINE_G(default_stack_size));

    /* register origin stack size */
    cat_coroutine_set_default_stack_size(original_size);
}

TEST(cat_coroutine, set_default_stack_lt_min_stack_size)
{
    cat_coroutine_stack_size_t original_size = CAT_COROUTINE_G(default_stack_size);
    cat_coroutine_stack_size_t new_size = CAT_COROUTINE_MIN_STACK_SIZE - 1;
    cat_coroutine_stack_size_t size;

    /* set to coroutine min stack size and return origin stack size */
    size = cat_coroutine_set_default_stack_size(new_size);
    ASSERT_EQ(original_size, size);
    ASSERT_EQ(CAT_COROUTINE_MIN_STACK_SIZE, CAT_COROUTINE_G(default_stack_size));

    /* register origin stack size */
    cat_coroutine_set_default_stack_size(original_size);
}

TEST(cat_coroutine, set_default_stack_gt_max_stack_size)
{
    cat_coroutine_stack_size_t original_size = CAT_COROUTINE_G(default_stack_size);
    cat_coroutine_stack_size_t new_size = CAT_COROUTINE_MAX_STACK_SIZE + 1;
    cat_coroutine_stack_size_t size;

    /* set to coroutine max stack size and return origin stack size */
    size = cat_coroutine_set_default_stack_size(new_size);
    ASSERT_EQ(original_size, size);
    ASSERT_EQ(CAT_COROUTINE_MAX_STACK_SIZE, CAT_COROUTINE_G(default_stack_size));

    /* register origin stack size */
    cat_coroutine_set_default_stack_size(original_size);
}

TEST(cat_coroutine, set_default_stack_size_double)
{
    cat_coroutine_stack_size_t original_size = CAT_COROUTINE_G(default_stack_size);
    cat_coroutine_stack_size_t new_size = original_size * 2;
    cat_coroutine_stack_size_t size;

    /* set new stack size and return origin stack size */
    size = cat_coroutine_set_default_stack_size(new_size);
    ASSERT_EQ(original_size, size);
    ASSERT_EQ(new_size, CAT_COROUTINE_G(default_stack_size));

    /* register origin stack size */
    cat_coroutine_set_default_stack_size(original_size);
}

TEST(cat_coroutine, get_default_stack_size_in_main)
{
    cat_coroutine_stack_size_t size;

    size = cat_coroutine_get_default_stack_size();
    ASSERT_EQ(CAT_COROUTINE_G(default_stack_size), size);
}

TEST(cat_coroutine, get_default_stack_size_not_in_main)
{
    cat_coroutine_run(nullptr, [](cat_data_t *data)->cat_data_t* {
        cat_coroutine_stack_size_t size;
        size = cat_coroutine_get_default_stack_size();
        EXPECT_EQ(CAT_COROUTINE_G(default_stack_size), size);
        return nullptr;
    }, nullptr);
}

TEST(cat_coroutine, get_current_in_main)
{
    cat_coroutine_t *coroutine;

    coroutine = cat_coroutine_get_current();
    ASSERT_EQ(CAT_COROUTINE_G(current), coroutine);
}

TEST(cat_coroutine, get_current_not_in_main)
{
    cat_coroutine_t *coroutine = cat_coroutine_create(nullptr, [](cat_data_t *data)->cat_data_t* {
        cat_coroutine_t *coroutine = (cat_coroutine_t *) data;
        EXPECT_EQ(coroutine, cat_coroutine_get_current());
        return nullptr;
    });

    ASSERT_TRUE(cat_coroutine_resume(coroutine, coroutine, nullptr));
}

TEST(cat_coroutine, get_current_id_in_main)
{
    cat_coroutine_id_t cid;

    cid = cat_coroutine_get_current_id();
    ASSERT_EQ(CAT_COROUTINE_MAIN_ID, cid);
}

TEST(cat_coroutine, get_current_id_not_in_main)
{
    cat_coroutine_run(nullptr, [](cat_data_t *data)->cat_data_t* {
        cat_coroutine_id_t cid;
        cid = cat_coroutine_get_current_id();
        EXPECT_GT(cid, CAT_COROUTINE_MAIN_ID);
        return nullptr;
    }, nullptr);
}

TEST(cat_coroutine, get_main_in_main)
{
    cat_coroutine_t *main;

    main = cat_coroutine_get_main();
    ASSERT_EQ(CAT_COROUTINE_G(main), main);
}

TEST(cat_coroutine, get_main_not_in_main)
{
    cat_coroutine_run(nullptr, [](cat_data_t *data)->cat_data_t* {
        cat_coroutine_t *main;
        main = cat_coroutine_get_main();
        EXPECT_EQ(CAT_COROUTINE_G(main), main);
        return nullptr;
    }, nullptr);
}

TEST(cat_coroutine, get_scheduler_in_main)
{
    cat_coroutine_t *scheduler;
    scheduler = cat_coroutine_get_scheduler();
    ASSERT_EQ(CAT_COROUTINE_G(scheduler), scheduler);
}

TEST(cat_coroutine, get_scheduler_not_in_main)
{
    cat_coroutine_run(nullptr, [](cat_data_t *data)->cat_data_t* {
        cat_coroutine_t *scheduler;

        scheduler = cat_coroutine_get_scheduler();
        EXPECT_EQ(CAT_COROUTINE_G(scheduler), scheduler);
        return nullptr;
    }, nullptr);
}

TEST(cat_coroutine, get_last_id_in_main)
{
    cat_coroutine_id_t last_id;

    last_id = cat_coroutine_get_last_id();
    ASSERT_EQ(CAT_COROUTINE_G(last_id), last_id);
}

TEST(cat_coroutine, get_last_id_not_in_main)
{
    cat_coroutine_run(nullptr, [](cat_data_t *data)->cat_data_t* {
        cat_coroutine_id_t last_id;
        last_id = cat_coroutine_get_last_id();
        EXPECT_EQ(CAT_COROUTINE_G(last_id), last_id);
        return nullptr;
    }, nullptr);
}

TEST(cat_coroutine, get_count_in_main)
{
    cat_coroutine_count_t count;
    count = cat_coroutine_get_count();
    ASSERT_EQ(CAT_COROUTINE_G(count), count);
}

TEST(cat_coroutine, get_count_not_in_main)
{
    cat_coroutine_run(nullptr, [](cat_data_t *data)->cat_data_t* {
        cat_coroutine_count_t count;
        count = cat_coroutine_get_count();
        EXPECT_EQ(CAT_COROUTINE_G(count), count);
        return nullptr;
    }, nullptr);
}

TEST(cat_coroutine, get_real_count)
{
    SKIP_IF(cat_coroutine_get_scheduler() == nullptr);
    ASSERT_EQ(cat_coroutine_get_real_count(), cat_coroutine_get_count() + 1);
}

TEST(cat_coroutine, get_peak_count_in_main)
{
    cat_coroutine_count_t peak_count;
    peak_count = cat_coroutine_get_peak_count();
    ASSERT_EQ(CAT_COROUTINE_G(peak_count), peak_count);
}

TEST(cat_coroutine, get_peak_count_not_in_main)
{
    cat_coroutine_run(nullptr, [](cat_data_t *data)->cat_data_t* {
        cat_coroutine_count_t peak_count;
        peak_count = cat_coroutine_get_peak_count();
        EXPECT_EQ(CAT_COROUTINE_G(peak_count), peak_count);
        return nullptr;
    }, nullptr);
}

TEST(cat_coroutine, get_round_in_main)
{
    ASSERT_EQ(CAT_COROUTINE_G(switches), cat_coroutine_get_global_switches());
}

TEST(cat_coroutine, get_round_not_in_main)
{
    co([] {
        EXPECT_EQ(CAT_COROUTINE_G(switches),  cat_coroutine_get_global_switches());
    });
}

TEST(cat_coroutine, get_switches)
{
    cat_coroutine_t *current_coroutine = cat_coroutine_get_current();
    cat_coroutine_switches_t global_switches = cat_coroutine_get_global_switches();
    cat_coroutine_switches_t switches = cat_coroutine_get_switches(current_coroutine);

    co([=] {
        ASSERT_EQ(global_switches + 1, cat_coroutine_get_global_switches());
    });

    ASSERT_EQ(global_switches + 2, cat_coroutine_get_global_switches());
    ASSERT_EQ(switches + 1, cat_coroutine_get_switches(current_coroutine));
}

TEST(cat_coroutine, get_and_set_flags)
{
    cat_coroutine_t *coroutine = cat_coroutine_get_current();

    ASSERT_EQ(cat_coroutine_get_flags(coroutine), coroutine->flags);

    /* make lcov happy */
    cat_coroutine_set_flags(coroutine, cat_coroutine_get_flags(coroutine));
}

TEST(cat_coroutine, get_id_main)
{
    cat_coroutine_id_t id;

    id = cat_coroutine_get_id(cat_coroutine_get_main());
    ASSERT_EQ(CAT_COROUTINE_MAIN_ID, id);
}

TEST(cat_coroutine, get_id_not_main)
{
    cat_coroutine_run(nullptr, [](cat_data_t *data)->cat_data_t* {
        cat_coroutine_id_t id;
        id = cat_coroutine_get_id(cat_coroutine_get_current());
        EXPECT_GE(id, 2);
        return nullptr;
    }, nullptr);
}

TEST(cat_coroutine, get_from)
{
    cat_coroutine_t *from;

    from = cat_coroutine_get_from(cat_coroutine_get_main());
    ASSERT_EQ(cat_coroutine_get_main()->from, from);
}

TEST(cat_coroutine, get_previous_and_next)
{
    co([] {
        ASSERT_EQ(
            cat_coroutine_get_current(),
            cat_coroutine_get_next(cat_coroutine_get_previous(cat_coroutine_get_current()))
        );
    });
}

TEST(cat_coroutine, get_stack_size)
{
    cat_coroutine_stack_size_t stack_size;

    stack_size = cat_coroutine_get_stack_size(cat_coroutine_get_main());
    ASSERT_EQ(cat_coroutine_get_main()->stack_size, stack_size);
}

TEST(cat_coroutine, state_name)
{
    ASSERT_STREQ("none", cat_coroutine_state_name(CAT_COROUTINE_STATE_NONE));
    ASSERT_STREQ("running", cat_coroutine_state_name(CAT_COROUTINE_STATE_RUNNING));
    ASSERT_STREQ("waiting", cat_coroutine_state_name(CAT_COROUTINE_STATE_WAITING));
    ASSERT_STREQ("dead", cat_coroutine_state_name(CAT_COROUTINE_STATE_DEAD));
}

TEST(cat_coroutine, get_state_and_state_name)
{
    cat_coroutine_t coroutine;
    coroutine.state = CAT_COROUTINE_STATE_NONE;
    ASSERT_EQ(CAT_COROUTINE_STATE_NONE, cat_coroutine_get_state(&coroutine));
    ASSERT_STREQ("none", cat_coroutine_get_state_name(&coroutine));
    auto func = [](cat_data_t *data)->cat_data_t* {
        EXPECT_EQ(CAT_COROUTINE_STATE_RUNNING, cat_coroutine_get_state(cat_coroutine_get_current()));
        EXPECT_STREQ("running", cat_coroutine_get_state_name(cat_coroutine_get_current()));
        EXPECT_TRUE(cat_coroutine_yield(nullptr, nullptr));
        return nullptr;
    };
    ASSERT_EQ(cat_coroutine_create(&coroutine, func), &coroutine);
    ASSERT_EQ(CAT_COROUTINE_STATE_WAITING, cat_coroutine_get_state(&coroutine));
    ASSERT_STREQ("waiting", cat_coroutine_get_state_name(&coroutine));
    ASSERT_TRUE(cat_coroutine_resume(&coroutine, nullptr, nullptr));
    ASSERT_EQ(CAT_COROUTINE_STATE_WAITING, cat_coroutine_get_state(&coroutine));
    ASSERT_STREQ("waiting", cat_coroutine_get_state_name(&coroutine));
    ASSERT_TRUE(cat_coroutine_resume(&coroutine, nullptr, nullptr));
    ASSERT_EQ(CAT_COROUTINE_STATE_DEAD, cat_coroutine_get_state(&coroutine));
    ASSERT_STREQ("dead", cat_coroutine_get_state_name(&coroutine));
}

TEST(cat_coroutine, get_start_time)
{
    cat_msec_t time = cat_time_msec();

    cat_coroutine_run(nullptr, [](cat_data_t *data)->cat_data_t* {
        cat_msec_t time = *(cat_msec_t *) data;
        EXPECT_GE(cat_coroutine_get_start_time(cat_coroutine_get_current()), time);
        return nullptr;
    }, &time);
}

TEST(cat_coroutine, get_elapsed)
{
    ASSERT_GT(cat_coroutine_get_elapsed(cat_coroutine_get_current()), 0);
}

TEST(cat_coroutine, get_elapsed_as_string)
{
    char *elapsed = cat_coroutine_get_elapsed_str(cat_coroutine_get_current());

    ASSERT_NE(elapsed, nullptr);

    cat_free(elapsed);
}

TEST(cat_coroutine, get_elapsed_zero)
{
    cat_coroutine_t coroutine;
    char *elapsed;

    ASSERT_NE(
        cat_coroutine_create(
            &coroutine, [](cat_data_t *data)->cat_data_t* {
                return nullptr;
            }
        ), nullptr
    );
    DEFER(ASSERT_TRUE(cat_coroutine_close(&coroutine)));

    ASSERT_EQ(cat_coroutine_get_elapsed(&coroutine), 0);
    elapsed = cat_coroutine_get_elapsed_str(&coroutine);
    ASSERT_EQ(std::string(elapsed), std::string("0ms"));
    cat_free(elapsed);
}

TEST(cat_coroutine, get_elapsed_without_start)
{
    cat_coroutine_t *coroutine = cat_coroutine_create(nullptr, [](cat_data_t *data)->cat_data_t* {
        return nullptr;
    });
    DEFER(ASSERT_TRUE(cat_coroutine_close(coroutine)));

    ASSERT_EQ(0, cat_coroutine_get_elapsed(coroutine));
}

TEST(cat_coroutine, scheduler_run_duplicated)
{
    ASSERT_NE(cat_coroutine_get_scheduler(), nullptr);
    ASSERT_EQ(cat_coroutine_scheduler_run(nullptr, nullptr), nullptr);
    ASSERT_EQ(CAT_EMISUSE, cat_get_last_error_code());
}

TEST(cat_coroutine, scheduler_stop_duplicated)
{
    cat_coroutine_t *origin_scheduler = CAT_COROUTINE_G(scheduler);
    CAT_COROUTINE_G(scheduler) = nullptr;
    DEFER(CAT_COROUTINE_G(scheduler) = origin_scheduler);

    ASSERT_EQ(cat_coroutine_scheduler_close(), nullptr);
    ASSERT_EQ(CAT_EMISUSE, cat_get_last_error_code());
    ASSERT_STREQ("No scheduler is available", cat_get_last_error_message());
}

TEST(cat_coroutine, register_jump)
{
    cat_coroutine_jump_t original_jump = cat_coroutine_jump;
    cat_coroutine_jump_t new_jump = nullptr;
    cat_coroutine_jump_t jump;

    /* register origin resume function */
    DEFER(cat_coroutine_register_jump(original_jump););

    /* set new resume function and return origin resume function */
    jump = cat_coroutine_register_jump(new_jump);
    ASSERT_EQ(original_jump, jump);
    ASSERT_EQ(nullptr, cat_coroutine_jump);
}

TEST(cat_coroutine, register_main)
{
    cat_coroutine_t *original_main = cat_coroutine_get_main();
    cat_coroutine_t new_main = { };
    cat_coroutine_t *ret_coroutine;

    ret_coroutine = cat_coroutine_register_main(&new_main);
    ASSERT_EQ(original_main, ret_coroutine);
    ASSERT_EQ(&new_main, cat_coroutine_get_main());

    /* register origin main coroutine */
    cat_coroutine_register_main(original_main);
}

TEST(cat_coroutine, data)
{
    cat_coroutine_t *coroutine = cat_coroutine_create(nullptr, [](cat_data_t *data)->cat_data_t* {
        int n = 0;
        for (; n < 10; n++) {
            EXPECT_TRUE(cat_coroutine_yield((cat_data_t *) (intptr_t) n, nullptr));
        }
        return (cat_data_t *) (intptr_t) -1;
    });
    int n = 0;
    while (true) {
        cat_data_t *data;
        EXPECT_TRUE(cat_coroutine_resume(coroutine, nullptr, &data));
        if (((int) (intptr_t) data) == -1) {
            break;
        }
        EXPECT_EQ((int) (intptr_t) data, n++);
    }
}

TEST(cat_coroutine, stacked)
{
    cat_coroutine_t coroutine;
    cat_coroutine_create(&coroutine, [](cat_data_t *data)->cat_data_t* {
        return (cat_data_t *) "OK";
    });
    cat_data_t *data;
    ASSERT_TRUE(cat_coroutine_resume(&coroutine, nullptr, &data));
    ASSERT_STREQ("OK", (const char *) data);
    ASSERT_EQ(coroutine.state, CAT_COROUTINE_STATE_DEAD);
}

TEST(cat_coroutine, is_x)
{
    cat_coroutine_t coroutine;
    cat_coroutine_create(&coroutine, [](cat_data_t *data)->cat_data_t* {
        EXPECT_TRUE(cat_coroutine_yield(nullptr, nullptr));
        return nullptr;
    });

    ASSERT_TRUE(cat_coroutine_is_available(&coroutine));
    ASSERT_FALSE(cat_coroutine_is_alive(&coroutine));
    ASSERT_FALSE(cat_coroutine_is_over(&coroutine));

    ASSERT_TRUE(cat_coroutine_resume(&coroutine, nullptr, nullptr));
    ASSERT_TRUE(cat_coroutine_is_available(&coroutine));
    ASSERT_TRUE(cat_coroutine_is_alive(&coroutine));
    ASSERT_FALSE(cat_coroutine_is_over(&coroutine));

    ASSERT_TRUE(cat_coroutine_resume(&coroutine, nullptr, nullptr));
    ASSERT_FALSE(cat_coroutine_is_available(&coroutine));
    ASSERT_TRUE(cat_coroutine_is_over(&coroutine));
}

TEST(cat_coroutine, resume_current)
{
    ASSERT_FALSE(cat_coroutine_resume(cat_coroutine_get_current(), nullptr, nullptr));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EBUSY);
}

TEST(cat_coroutine, resume_dead)
{
    cat_coroutine_t coroutine;
    cat_coroutine_create(&coroutine, [](cat_data_t *data)->cat_data_t* { return nullptr; });
    ASSERT_TRUE(cat_coroutine_resume(&coroutine, nullptr, nullptr));
    ASSERT_EQ(coroutine.state, CAT_COROUTINE_STATE_DEAD);
    ASSERT_FALSE(cat_coroutine_resume(&coroutine, nullptr, nullptr));
}

TEST(cat_coroutine, resume_running)
{
    // now we are 1-2-3
    cat_coroutine_t *coroutine2 = co([&] {
        cat_coroutine_t *coroutine3;
        co([&] {
            coroutine3 = cat_coroutine_get_current();
            // cross resume (2-3-1)
            ASSERT_TRUE(cat_coroutine_resume(
                cat_coroutine_get_previous(
                    cat_coroutine_get_previous(coroutine3)
                ), nullptr, nullptr
            ));
        });
        // recover2 (1-2-3)
        ASSERT_TRUE(cat_coroutine_resume(coroutine3, nullptr, nullptr));
    });
    // recover1 (3-1-2)
    ASSERT_TRUE(cat_coroutine_resume(coroutine2, nullptr, nullptr));
}

TEST(cat_coroutine, resume_scheduler)
{
    cat_log_type_t original_deadlock_log_type = cat_coroutine_get_deadlock_log_type();
    cat_coroutine_set_deadlock_log_type(CAT_LOG_TYPE_ERROR);
    DEFER(cat_coroutine_set_deadlock_log_type(original_deadlock_log_type));

    ASSERT_DEATH_IF_SUPPORTED(cat_coroutine_resume(cat_coroutine_get_scheduler(), nullptr, nullptr), "Deadlock");
}

TEST(cat_coroutine, deadlock)
{
    cat_log_type_t original_deadlock_log_type = cat_coroutine_get_deadlock_log_type();
    cat_coroutine_set_deadlock_log_type(CAT_LOG_TYPE_ERROR);
    DEFER(cat_coroutine_set_deadlock_log_type(original_deadlock_log_type));

    ASSERT_DEATH_IF_SUPPORTED(cat_coroutine_yield(nullptr, nullptr), "Deadlock");
}

TEST(cat_coroutine, deadlock_callback)
{
    cat_log_type_t original_deadlock_log_type = cat_coroutine_get_deadlock_log_type();
    cat_coroutine_set_deadlock_log_type(CAT_LOG_TYPE_ERROR);
    DEFER(cat_coroutine_set_deadlock_log_type(original_deadlock_log_type));

    cat_coroutine_set_deadlock_callback([]() {
        CAT_ERROR(COROUTINE, "User deadlock callback");
    });
    DEFER(cat_coroutine_set_deadlock_callback(nullptr));

    ASSERT_DEATH_IF_SUPPORTED(cat_coroutine_yield(nullptr, nullptr), "User deadlock callback");
}

TEST(cat_coroutine, set_mesc_time_function)
{
    cat_coroutine_msec_time_function_t original_function =
        cat_coroutine_set_msec_time_function(cat_time_msec2);
    cat_msec_t before = cat_time_msec2();
    cat_coroutine_t *coroutine = cat_coroutine_run(nullptr, [](cat_data_t *data) -> cat_data_t * {
        cat_coroutine_yield(nullptr, nullptr);
        return nullptr;
    }, nullptr);
    cat_msec_t after = cat_time_msec2();
    /* The start time is read from the clock installed above while the coroutine
     * first runs, so it must fall in the window the call spanned. On Windows the
     * wall clock only advances on the system timer tick (15.625 ms by default),
     * so a start time one tick outside the window is still correct. The default
     * clock is hrtime based, a different time base orders of magnitude away, so
     * an unreplaced clock still fails the bounds */
#ifdef CAT_OS_WIN
    cat_msec_t tolerance = 16;
#else
    cat_msec_t tolerance = 1;
#endif
    ASSERT_GE(coroutine->start_time + tolerance, before);
    ASSERT_LE(coroutine->start_time, after + tolerance);
    ASSERT_EQ((void *) cat_coroutine_set_msec_time_function(original_function), (void *) cat_time_msec2);
    ASSERT_TRUE(cat_coroutine_resume(coroutine, nullptr, nullptr));
}

TEST(cat_coroutine, get_role_name)
{
    defer([] {
        ASSERT_STREQ(cat_coroutine_get_current_role_name(), "scheduler");
    });
    ASSERT_TRUE(cat_coroutine_wait_all());

    ASSERT_STREQ(cat_coroutine_get_current_role_name(), "main");

    cat_coroutine_t *current_coroutine = cat_coroutine_get_current();
    CAT_COROUTINE_G(current) = nullptr;
    ASSERT_STREQ(cat_coroutine_get_current_role_name(), "main");
    CAT_COROUTINE_G(current) = current_coroutine;
}

TEST(cat_coroutine, run_places_the_coroutine_in_the_caller_storage)
{
    cat_coroutine_t storage = {};

    cat_coroutine_t *coroutine = cat_coroutine_run(&storage, [](cat_data_t *) -> cat_data_t * {
        return nullptr;
    }, nullptr);

    /* a finished coroutine is released by the scheduler, so the storage must not
     * be freed here */
    ASSERT_EQ(coroutine, &storage);
}

namespace {

cat_coroutine_t *notify_all_sibling = nullptr;

} // namespace

TEST(cat_coroutine, notify_all_stops_when_a_woken_waiter_takes_another_one)
{
    notify_all_sibling = nullptr;

    /* a woken waiter resumes another waiter, so the queue drains faster than the
     * recorded count */
    cat_coroutine_run(nullptr, [](cat_data_t *) -> cat_data_t * {
        if (cat_coroutine_wait_all() && notify_all_sibling != nullptr &&
            cat_coroutine_is_available(notify_all_sibling)) {
            (void) cat_coroutine_resume(notify_all_sibling, nullptr, nullptr);
        }
        return nullptr;
    }, nullptr);

    notify_all_sibling = cat_coroutine_run(nullptr, [](cat_data_t *) -> cat_data_t * {
        (void) cat_coroutine_wait_all();
        return nullptr;
    }, nullptr);

    ASSERT_TRUE(cat_coroutine_wait_all());

    /* yield again so the scheduler resumes its walk over the drained queue */
    (void) cat_time_msleep(5);
}

/* The wait timer must not keep the loop alive: the scheduler wakes the waiter
 * as soon as every other coroutine finished, not when the timeout expires.
 * The timeout is only the safety net, so a slow host still passes. */
TEST(cat_coroutine, wait_all_with_a_timeout_returns_when_the_others_finish)
{
    bool finished = false;
    cat_coroutine_run(nullptr, [](cat_data_t *data) -> cat_data_t * {
        cat_time_msleep(10);
        *static_cast<bool *>(data) = true;
        return nullptr;
    }, &finished);

    ASSERT_TRUE(cat_coroutine_wait_all_ex(TEST_IO_TIMEOUT));
    ASSERT_TRUE(finished) << "the timeout ended the wait before the coroutine did";
}

#if defined(CAT_THREAD_SAFE)
#include "cat_thread.h"

namespace {

struct wake_pair_s {
    cat_coroutine_t *first;
    cat_coroutine_t *second;
};

} // namespace

/* Both coroutines sit in one wakeup batch. The first one resumes the second, so
 * the second finishes and is released while its node is still queued. */
TEST(cat_coroutine, a_wakeup_batch_survives_a_member_that_is_released)
{
    cat_coroutine_t *second = cat_coroutine_run(nullptr, [](cat_data_t *) -> cat_data_t * {
        cat_coroutine_yield(nullptr, nullptr);
        return nullptr;
    }, nullptr);
    ASSERT_NE(second, nullptr);

    cat_coroutine_t *first = cat_coroutine_run(nullptr, [](cat_data_t *data) -> cat_data_t * {
        auto *target = static_cast<cat_coroutine_t *>(data);
        cat_coroutine_yield(nullptr, nullptr);
        if (cat_coroutine_is_available(target)) {
            cat_coroutine_resume(target, nullptr, nullptr);
        }
        return nullptr;
    }, second);
    ASSERT_NE(first, nullptr);

    struct wake_pair_s pair = {first, second};
    uv_thread_t waker;
    ASSERT_EQ(uv_thread_create(&waker, [](void *data) {
        auto *p = static_cast<wake_pair_s *>(data);
        cat_coroutine_wake(p->first);
        cat_coroutine_wake(p->second);
    }, &pair), 0);
    ASSERT_EQ(uv_thread_join(&waker), 0);

    ASSERT_TRUE(cat_coroutine_wait_all_ex(TEST_IO_TIMEOUT));
}
#endif

#if defined(CAT_THREAD_SAFE)
/* A coroutine that is woken several times before the loop drains the queue is
 * queued once, because a second node in the list would corrupt it. */
TEST(cat_coroutine, a_repeated_wake_is_queued_once)
{
    cat_bool_t woke = cat_false;
    cat_coroutine_t *coroutine = cat_coroutine_run(nullptr, [](cat_data_t *data) -> cat_data_t * {
        cat_coroutine_yield(nullptr, nullptr);
        *static_cast<cat_bool_t *>(data) = cat_true;
        return nullptr;
    }, &woke);
    ASSERT_NE(coroutine, nullptr);

    uv_thread_t waker;
    ASSERT_EQ(uv_thread_create(&waker, [](void *data) {
        cat_coroutine_t *target = static_cast<cat_coroutine_t *>(data);
        cat_coroutine_wake(target);
        cat_coroutine_wake(target);
        cat_coroutine_wake(target);
    }, coroutine), 0);
    ASSERT_EQ(uv_thread_join(&waker), 0);

    ASSERT_TRUE(cat_coroutine_wait_all_ex(TEST_IO_TIMEOUT));
    ASSERT_TRUE(woke);
}

/* Once a coroutine closes, a late cross-thread wake on caller-owned storage
 * must not link the closed node into wakeup_queue before the caller frees it */
TEST(cat_coroutine, late_cross_thread_wake_after_close_is_ignored)
{
    cat_coroutine_t *storage = static_cast<cat_coroutine_t *>(cat_malloc(sizeof(*storage)));
    ASSERT_NE(storage, nullptr);

    ASSERT_EQ(cat_coroutine_run(storage, [](cat_data_t *) -> cat_data_t * {
        return nullptr;
    }, nullptr), storage);

    uv_thread_t waker;
    ASSERT_EQ(uv_thread_create(&waker, [](void *data) {
        cat_coroutine_wake(static_cast<cat_coroutine_t *>(data));
    }, storage), 0);
    ASSERT_EQ(uv_thread_join(&waker), 0);

    cat_free(storage);
    ASSERT_EQ(cat_time_delay(0), CAT_RET_OK);
}
#endif

/* The jump wrapper of an embedder, which reads the finished resumer before the
 * jump returns. This is what swow does to release its own part of the coroutine. */
namespace {

cat_coroutine_jump_t original_jump = nullptr;
cat_coroutine_t *observed_finished = nullptr;

void observing_jump(cat_coroutine_t *coroutine, cat_data_t *data, cat_data_t **retval)
{
    original_jump(coroutine, data, retval);

    cat_coroutine_t *from = cat_coroutine_get_from(cat_coroutine_get_current());
    if (from != nullptr && from->state == CAT_COROUTINE_STATE_DEAD) {
        observed_finished = from;
    }
}

} // namespace

/* A coroutine whose storage the embedder owns stays readable inside the jump,
 * and the field is cleared once the jump returned. */
TEST(cat_coroutine, an_embedded_resumer_is_visible_inside_the_jump)
{
    static cat_coroutine_t storage;
    original_jump = cat_coroutine_register_jump(observing_jump);
    DEFER(cat_coroutine_register_jump(original_jump));
    observed_finished = nullptr;

    cat_coroutine_t *coroutine = cat_coroutine_create_ex(&storage, [](cat_data_t *) -> cat_data_t * {
        return nullptr;
    }, 0);
    ASSERT_NE(coroutine, nullptr);
    ASSERT_EQ(coroutine, &storage);

    ASSERT_TRUE(cat_coroutine_resume(coroutine, nullptr, nullptr));

    ASSERT_EQ(observed_finished, coroutine);
    ASSERT_EQ(cat_coroutine_get_from(cat_coroutine_get_current()), nullptr);
}

/* A coroutine that libcat allocated has no storage left to report, so the field
 * is cleared inside the jump. */
TEST(cat_coroutine, an_allocated_resumer_is_not_reported)
{
    original_jump = cat_coroutine_register_jump(observing_jump);
    DEFER(cat_coroutine_register_jump(original_jump));
    observed_finished = nullptr;

    cat_coroutine_t *coroutine = cat_coroutine_create(NULL, [](cat_data_t *) -> cat_data_t * {
        return nullptr;
    });
    ASSERT_NE(coroutine, nullptr);

    ASSERT_TRUE(cat_coroutine_resume(coroutine, nullptr, nullptr));

    ASSERT_EQ(observed_finished, nullptr);
    ASSERT_EQ(cat_coroutine_get_from(cat_coroutine_get_current()), nullptr);
}

/* A zero timeout asks whether the others are done, without waiting. */
TEST(cat_coroutine, wait_all_with_a_zero_timeout_reports_the_state)
{
    ASSERT_TRUE(cat_coroutine_wait_all_ex(0));

    bool finished = false;
    cat_coroutine_run(nullptr, [](cat_data_t *data) -> cat_data_t * {
        cat_time_msleep(10);
        *static_cast<bool *>(data) = true;
        return nullptr;
    }, &finished);

    ASSERT_FALSE(cat_coroutine_wait_all_ex(0));
    ASSERT_EQ(cat_get_last_error_code(), CAT_ETIMEDOUT);

    ASSERT_TRUE(cat_coroutine_wait_all_ex(TEST_IO_TIMEOUT));
    ASSERT_TRUE(finished);
    ASSERT_TRUE(cat_coroutine_wait_all_ex(0));
}

/* A timed wait_all asks whether the others finished. Once they did, it must not
 * time out because another waiter woke first and got busy again. */
TEST(cat_coroutine, timed_wait_all_ignores_the_work_another_waiter_starts)
{
    bool woken = false;

    /* it queues before the main coroutine, so it is woken first */
    cat_coroutine_t *waiter = co([&] {
        woken = cat_coroutine_wait_all();
        /* stay busy until the main coroutine is back */
        (void) cat_coroutine_yield(nullptr, nullptr);
    });
    ASSERT_NE(waiter, nullptr);
    DEFER(cat_coroutine_resume(waiter, nullptr, nullptr));
    co([] {
        cat_time_msleep(10);
    });

    ASSERT_TRUE(cat_coroutine_wait_all_ex(TEST_IO_TIMEOUT));
    ASSERT_TRUE(woken);
}

/* A wake resumes the waiter, but it does not mean the work is done. */
TEST(cat_coroutine, wait_all_is_not_satisfied_by_a_wake)
{
    cat_bool_t result = cat_true;
    cat_bool_t finished = cat_false;

    cat_coroutine_t *waiter = co([&] {
        result = cat_coroutine_wait_all();
        finished = cat_true;
    });
    ASSERT_NE(waiter, nullptr);

    cat_coroutine_wake(waiter);
    ASSERT_TRUE(finished);
    ASSERT_FALSE(result);
}

#if GTEST_HAS_DEATH_TEST
namespace {
void start_coroutine_death_watchdog(unsigned int seconds = 10)
{
#ifdef CAT_OS_WIN
    uv_thread_t watchdog;
    if (uv_thread_create(&watchdog, [](void *arg) {
        cat_sys_sleep(static_cast<unsigned int>(reinterpret_cast<uintptr_t>(arg)));
        std::_Exit(99);
    }, reinterpret_cast<void *>(static_cast<uintptr_t>(seconds))) == 0) {
        CloseHandle(watchdog);
    }
#else
    alarm(seconds);
#endif
}
} // namespace

/* A child that waits for all while the main coroutine stops the runtime must
 * not deadlock the scheduler. */
TEST(cat_coroutine, stopping_with_a_child_that_waits_all)
{
    ASSERT_EXIT({
        start_coroutine_death_watchdog();
        cat_coroutine_run(nullptr, [](cat_data_t *) -> cat_data_t * {
            cat_time_msleep(10);
            (void) cat_coroutine_wait_all();
            return nullptr;
        }, nullptr);
        if (!cat_stop()) {
            std::exit(2);
        }
        std::exit(0);
    }, testing::ExitedWithCode(0), "");
}

/* Stopping the scheduler and shutting down the runtime must drain every child
 * that also called wait_all. */
TEST(cat_coroutine, stop_then_shutdown_with_a_child_that_waits_all)
{
    ASSERT_EXIT({
        start_coroutine_death_watchdog();
        cat_coroutine_run(nullptr, [](cat_data_t *) -> cat_data_t * {
            cat_time_msleep(10);
            (void) cat_coroutine_wait_all();
            return nullptr;
        }, nullptr);
        if (!cat_stop()) {
            std::exit(2);
        }
        if (!cat_runtime_shutdown_all()) {
            std::exit(3);
        }
        std::exit(0);
    }, testing::ExitedWithCode(0), "");
}

/* The scheduler must stay open until a child that wait_all woke together with
 * the closing coroutine has done its remaining work. */
TEST(cat_coroutine, stopping_with_a_child_that_works_after_waiting_all)
{
    ASSERT_EXIT({
        start_coroutine_death_watchdog();
        bool finished = false;
        cat_coroutine_run(nullptr, [](cat_data_t *data) -> cat_data_t * {
            if (cat_coroutine_wait_all() && cat_time_msleep(10) == 0) {
                *static_cast<bool *>(data) = true;
            }
            return nullptr;
        }, &finished);
        if (!cat_stop()) {
            std::exit(2);
        }
        if (!finished) {
            std::exit(3);
        }
        std::exit(0);
    }, testing::ExitedWithCode(0), "");
}

/* Children that keep waiting for each other in turns must all be drained before
 * the runtime shuts down. */
TEST(cat_coroutine, stop_then_shutdown_with_children_that_wait_all_repeatedly)
{
    ASSERT_EXIT({
        start_coroutine_death_watchdog();
        int rounds = 0;
        for (int n = 0; n < 2; n++) {
            cat_coroutine_run(nullptr, [](cat_data_t *data) -> cat_data_t * {
                for (int round = 0; round < 3; round++) {
                    if (cat_coroutine_wait_all() && cat_time_msleep(5) == 0) {
                        (*static_cast<int *>(data))++;
                    }
                }
                return nullptr;
            }, &rounds);
        }
        if (!cat_stop()) {
            std::exit(2);
        }
        if (rounds != 6) {
            std::exit(3);
        }
        if (!cat_runtime_shutdown_all()) {
            std::exit(4);
        }
        std::exit(0);
    }, testing::ExitedWithCode(0), "");
}

/* All waiters are woken in one round: the first one can depend on what a later
 * one does next, so holding the later one back would deadlock both. */
TEST(cat_coroutine, woken_waiters_can_depend_on_each_other)
{
    ASSERT_EXIT({
        start_coroutine_death_watchdog();
        cat_channel_t channel;
        int received = 0;
        if (cat_channel_create(&channel, 0, sizeof(int), nullptr) == nullptr) {
            std::exit(2);
        }
        co([&] {
            if (!cat_coroutine_wait_all() || !cat_channel_pop(&channel, &received, CAT_TIMEOUT_FOREVER)) {
                std::exit(3);
            }
        });
        co([&] {
            int data = 42;
            if (!cat_coroutine_wait_all() || !cat_channel_push(&channel, &data, CAT_TIMEOUT_FOREVER)) {
                std::exit(4);
            }
        });
        if (!cat_coroutine_wait_all()) {
            std::exit(5);
        }
        if (received != 42) {
            std::exit(6);
        }
        std::exit(0);
    }, testing::ExitedWithCode(0), "");
}

/* A timed wait_all must report CAT_ETIMEDOUT instead of deadlocking when a
 * child blocks without an active event loop handle. */
TEST(cat_coroutine, timed_wait_all_still_times_out_when_a_child_is_blocked)
{
    ASSERT_EXIT({
        start_coroutine_death_watchdog();
        cat_coroutine_t *child = cat_coroutine_run(nullptr, [](cat_data_t *) -> cat_data_t * {
            (void) cat_coroutine_yield(nullptr, nullptr);
            return nullptr;
        }, nullptr);
        if (child == nullptr) {
            std::exit(3);
        }
        cat_bool_t ret = cat_coroutine_wait_all_ex(100);
        if (ret) {
            std::exit(4);
        }
        if (cat_get_last_error_code() != CAT_ETIMEDOUT) {
            std::exit(5);
        }
        if (!cat_coroutine_resume(child, nullptr, nullptr) || !cat_coroutine_wait_all()) {
            std::exit(6);
        }
        std::exit(0);
    }, testing::ExitedWithCode(0), "");
}
#endif

#ifndef CAT_OS_WIN
#include <pthread.h>
#include <signal.h>

/* Signals delivered while coroutines are created, switched, or destroyed must
 * not be dropped or stranded on inactive sanitizer fibers */
TEST(cat_coroutine, signal_delivered_during_coroutine_churn)
{
    int delivered = 0;
    uv_signal_t sig = {};
    ASSERT_EQ(uv_signal_init(&CAT_EVENT_G(loop), &sig), 0);
    sig.data = &delivered;
    ASSERT_EQ(uv_signal_start(&sig, [](uv_signal_t *handle, int signum) {
        EXPECT_EQ(signum, SIGCHLD);
        (*static_cast<int *>(handle->data))++;
    }, SIGCHLD), 0);
    DEFER({
        uv_signal_stop(&sig);
        uv_close(reinterpret_cast<uv_handle_t *>(&sig), nullptr);
        cat_time_delay(0);
    });

    constexpr int rounds = 128;
    struct sender_ctx_s {
        pthread_t target;
        int ready;
        int sent;
        int stop;
    } sender = { pthread_self(), 0, 0, 0 };

    uv_thread_t thread;
    ASSERT_EQ(uv_thread_create(&thread, [](void *arg) {
        auto *s = static_cast<sender_ctx_s *>(arg);
        for (int round = 1; round <= rounds; round++) {
            while (__atomic_load_n(&s->ready, __ATOMIC_ACQUIRE) < round) {
                if (__atomic_load_n(&s->stop, __ATOMIC_ACQUIRE) != 0) {
                    return;
                }
            }
            volatile int sink = 0;
            for (int spin = 0; spin < (round % 16) * 200; spin++) {
                sink = spin;
            }
            (void) sink;
            EXPECT_EQ(pthread_kill(s->target, SIGCHLD), 0);
            __atomic_store_n(&s->sent, round, __ATOMIC_RELEASE);
        }
    }, &sender), 0);
    DEFER({
        __atomic_store_n(&sender.stop, 1, __ATOMIC_RELEASE);
        EXPECT_EQ(uv_thread_join(&thread), 0);
    });

    for (int round = 1; round <= rounds; round++) {
        delivered = 0;
        struct round_arg_s {
            sender_ctx_s *sender;
            int round;
        } rarg = { &sender, round };
        cat_coroutine_t *c = cat_coroutine_run(nullptr, [](cat_data_t *data) -> cat_data_t * {
            auto *arg = static_cast<round_arg_s *>(data);
            volatile char touch[256] = {};
            (void) touch;
            __atomic_store_n(&arg->sender->ready, arg->round, __ATOMIC_RELEASE);
            return nullptr;
        }, &rarg);
        ASSERT_NE(c, nullptr);
        while (__atomic_load_n(&sender.sent, __ATOMIC_ACQUIRE) < round) {
        }
        for (int i = 0; i < 40 && delivered == 0; i++) {
            ASSERT_EQ(cat_time_delay(1), CAT_RET_OK);
        }
        ASSERT_EQ(delivered, 1) << "round " << round;
    }
}
#endif
