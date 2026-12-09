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

#include <limits>

TEST(cat_sync_wait_group, base)
{
    cat_sync_wait_group_t *wg, _wg;
    size_t done = 0;

    wg = cat_sync_wait_group_create(&_wg);
    ASSERT_NE(wg, nullptr);

    ASSERT_TRUE(cat_sync_wait_group_add(wg, 1));
    co([wg, &done] {
        ASSERT_TRUE(cat_time_delay(0));
        done++;
        ASSERT_TRUE(cat_sync_wait_group_done(wg));
    });

    co([wg, &done] {
        ASSERT_TRUE(cat_sync_wait_group_add(wg, 1));
        ASSERT_TRUE(cat_time_delay(0));
        done++;
        ASSERT_TRUE(cat_sync_wait_group_done(wg));
    });

    ASSERT_TRUE(cat_sync_wait_group_add(wg, 8));
    for (size_t n = 8; n--;) {
        co([wg, &done] {
            ASSERT_TRUE(cat_time_delay(0));
            done++;
            ASSERT_TRUE(cat_sync_wait_group_done(wg));
        });
    }

    ASSERT_TRUE(cat_sync_wait_group_wait(wg, TEST_IO_TIMEOUT));

    ASSERT_EQ(done, 10);
}

TEST(cat_sync_wait_group, error)
{
    cat_sync_wait_group_t *wg, _wg;

    wg = cat_sync_wait_group_create(&_wg);
    ASSERT_NE(wg, nullptr);

    // negative
    ASSERT_FALSE(cat_sync_wait_group_add(wg, -1));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EMISUSE);
    ASSERT_FALSE(cat_sync_wait_group_done(wg));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EMISUSE);

    co([wg] {
        ASSERT_TRUE(cat_time_delay(0));
        // add during waiting
        ASSERT_FALSE(cat_sync_wait_group_add(wg, 1));
        ASSERT_EQ(cat_get_last_error_code(), CAT_EMISUSE);
        // multi wait
        ASSERT_FALSE(cat_sync_wait_group_wait(wg, 0));
        ASSERT_EQ(cat_get_last_error_code(), CAT_EMISUSE);
    });

    // wait timeout
    ASSERT_TRUE(cat_sync_wait_group_add(wg, 1));
    ASSERT_FALSE(cat_sync_wait_group_wait(wg, 1));
    ASSERT_EQ(cat_get_last_error_code(), CAT_ETIMEDOUT);
    ASSERT_TRUE(cat_sync_wait_group_add(wg, -1));

    // wait with count 0
    ASSERT_TRUE(cat_sync_wait_group_wait(wg, TEST_IO_TIMEOUT));

    // wait has been canceled
    cat_coroutine_t *coroutine = cat_coroutine_get_current();
    co([coroutine] {
        ASSERT_TRUE(cat_time_delay(0));
        ASSERT_TRUE(cat_coroutine_resume(coroutine, nullptr, nullptr));
    });
    ASSERT_TRUE(cat_sync_wait_group_add(wg, 1));
    ASSERT_FALSE(cat_sync_wait_group_wait(wg, TEST_IO_TIMEOUT));
    ASSERT_EQ(cat_get_last_error_code(), CAT_ECANCELED);
}

TEST(cat_sync_wait_group, add_rejects_overflow_and_underflow_bounds)
{
    cat_sync_wait_group_t wg;
    ASSERT_EQ(cat_sync_wait_group_create(&wg), &wg);

    const ssize_t max_delta = (std::numeric_limits<ssize_t>::max)();
    const ssize_t min_delta = (std::numeric_limits<ssize_t>::min)();

    ASSERT_TRUE(cat_sync_wait_group_add(&wg, max_delta));
    ASSERT_EQ(wg.count, (size_t) max_delta);

    ASSERT_FALSE(cat_sync_wait_group_add(&wg, 1));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EMISUSE);
    ASSERT_STREQ(cat_get_last_error_message(), "WaitGroup counter overflow");
    ASSERT_EQ(wg.count, (size_t) max_delta);

    ASSERT_FALSE(cat_sync_wait_group_add(&wg, min_delta));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EMISUSE);
    ASSERT_EQ(wg.count, (size_t) max_delta);

    ASSERT_TRUE(cat_sync_wait_group_add(&wg, -max_delta));
    ASSERT_EQ(wg.count, 0);
    ASSERT_FALSE(cat_sync_wait_group_add(&wg, min_delta));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EMISUSE);
    ASSERT_EQ(wg.count, 0);
}
