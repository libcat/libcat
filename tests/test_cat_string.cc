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
  | Author: codinghuang <2812240764@qq.com>                                  |
  +--------------------------------------------------------------------------+
 */

#include "test.h"

#include <clocale>
#include <cwchar>

TEST(cat_string, formatting_encoding_failure_and_recovery)
{
    const char *locale = std::setlocale(LC_CTYPE, nullptr);
    ASSERT_NE(locale, nullptr);
    const std::string original_locale = locale;
    DEFER(std::setlocale(LC_CTYPE, original_locale.c_str()));
    ASSERT_NE(std::setlocale(LC_CTYPE, "C"), nullptr);
    size_t length = 0;
    char *valid = cat_slprintf("%s", &length, "valid");
    ASSERT_NE(valid, nullptr);
    DEFER(cat_free(valid));
    ASSERT_EQ(length, CAT_STRLEN("valid"));
    const wchar_t text[] = L"\u0100";
    errno = 0;
    ASSERT_EQ(cat_slprintf("%ls", &length, text), nullptr);
    ASSERT_EQ(errno, EILSEQ);
    ASSERT_EQ(length, 0);
    ASSERT_EQ(cat_sprintf("%ls", text), nullptr);
    cat_buffer_t buffer;
    ASSERT_TRUE(cat_buffer_create(&buffer, 16));
    DEFER(cat_buffer_close(&buffer));
    ASSERT_TRUE(cat_buffer_append(&buffer, CAT_STRL("prefix")));
    errno = 0;
    ASSERT_FALSE(cat_buffer_append_printf(&buffer, "%ls", text));
    ASSERT_EQ(errno, EILSEQ);
    ASSERT_EQ(std::string(buffer.value, buffer.length), "prefix");
    ASSERT_TRUE(cat_buffer_append_printf(&buffer, "-%d", 7));
    ASSERT_EQ(std::string(buffer.value, buffer.length), "prefix-7");
}

#define CAT_TEST_DEFAULT_STRING_LENGTH    16

TEST(cat_string, nullable_empty_strings)
{
    ASSERT_TRUE(cat_str_is_empty(nullptr));
    ASSERT_TRUE(cat_str_is_empty(""));
    ASSERT_EQ(cat_str_dempty(nullptr), nullptr);
    ASSERT_EQ(cat_str_dempty(""), nullptr);
    for (const char *value : {"text", " "}) {
        ASSERT_FALSE(cat_str_is_empty(value));
        ASSERT_EQ(cat_str_dempty(value), value);
    }
}

TEST(cat_string, append_binary_data_preserves_boundaries)
{
    char output[8];
    memset(output, '#', sizeof(output));
    const char data[] = {'a', '\0', 'b'};
    char *end = cat_strnappend(output + 1, data, sizeof(data));
    ASSERT_EQ(end, output + 1 + sizeof(data));
    ASSERT_EQ(memcmp(output + 1, data, sizeof(data)), 0);
    ASSERT_EQ(output[0], '#');
    ASSERT_EQ(*end, '#');
    ASSERT_EQ(cat_strnappend(end, data, 0), end);
    end = cat_strnappend(end, "c", 1);
    ASSERT_EQ(end, output + 5);
    ASSERT_EQ(end[-1], 'c');
    ASSERT_EQ(*end, '#');
}

TEST(cat_string, const_string_borrows_exact_range)
{
    cat_const_string_t view;
    cat_const_string_init(&view);
    ASSERT_EQ(view.data, nullptr);
    ASSERT_EQ(view.length, 0);
    char data[] = {'a', '\0', 'b'};
    cat_const_string_create(&view, data, sizeof(data));
    ASSERT_EQ(view.data, data);
    ASSERT_EQ(view.length, sizeof(data));
    ASSERT_EQ(memcmp(view.data, data, view.length), 0);
    data[2] = 'c';
    ASSERT_EQ(view.data[2], 'c');
    cat_const_string_create(&view, nullptr, 0);
    ASSERT_EQ(view.data, nullptr);
    ASSERT_EQ(view.length, 0);
}

TEST(cat_string, allocation_rejects_unrepresentable_capacity)
{
    cat_string_t string;
    cat_string_init(&string);
    DEFER(cat_string_close(&string));
    ASSERT_FALSE(cat_string_alloc(&string, SIZE_MAX));
    ASSERT_EQ(string.value, nullptr);
    ASSERT_EQ(string.length, 0);
    ASSERT_TRUE(cat_string_alloc(&string, 0));
    ASSERT_NE(string.value, nullptr);
    string.value[0] = '\0';
    ASSERT_EQ(string.length, 0);
    cat_string_close(&string);
    ASSERT_TRUE(cat_string_alloc(&string, CAT_TEST_DEFAULT_STRING_LENGTH));
    ASSERT_NE(string.value, nullptr);
    string.value[CAT_TEST_DEFAULT_STRING_LENGTH] = '\0';
    ASSERT_EQ(string.length, 0);
    char *value = string.value;
    ASSERT_FALSE(cat_string_alloc(&string, SIZE_MAX));
    ASSERT_EQ(string.value, value);
    ASSERT_EQ(string.length, 0);
}

TEST(cat_string, hexprint)
{
    char in[] = "hello";
    char *out;

    out = cat_hex_dump(in, CAT_STRLEN(in));
    ASSERT_NE(nullptr, out);
    DEFER(cat_free((void *) out));
    ASSERT_STREQ("0x68 0x65 0x6C 0x6C 0x6F", out);
    ASSERT_EQ(strlen(out), CAT_STRLEN(in) * 5 - 1);
}

TEST(cat_string, hexprint_single_byte_and_empty)
{
    char *single = cat_hex_dump("A", 1);
    ASSERT_NE(nullptr, single);
    DEFER(cat_free((void *) single));
    ASSERT_STREQ("0x41", single);
    ASSERT_EQ(strlen(single), 4U);

    char *empty = cat_hex_dump("", 0);
    ASSERT_NE(nullptr, empty);
    DEFER(cat_free((void *) empty));
    ASSERT_STREQ("", empty);
    ASSERT_EQ(strlen(empty), 0U);
}

TEST(cat_string, hexprint_rejects_a_length_that_overflows_the_size)
{
    /* the guard runs before any read, so the pointer value does not matter */
    char byte = 0;
    ASSERT_EQ(cat_hex_dump(&byte, SIZE_MAX / 5 + 1), nullptr);
}

TEST(cat_string, quote_size_stays_an_upper_bound)
{
    /* a zero terminated style reads one byte past length */
    char input[65];
    memset(input, 'a', sizeof(input));
    input[64] = '\0';

    for (size_t length : {0U, 1U, 2U, 7U, 64U}) {
        for (unsigned int style = 0; style < 32; style++) {
            SCOPED_TRACE(length);
            SCOPED_TRACE(style);

            size_t size = cat_str_quote_size(length, (cat_str_quote_style_flags_t) style);
            ASSERT_NE(size, SIZE_MAX);

            char *buffer = (char *) malloc(size);
            ASSERT_NE(buffer, nullptr);
            DEFER(free(buffer));

            size_t written = 0;
            cat_str_quote_ex2(input, length, buffer, &written,
                (cat_str_quote_style_flags_t) style, nullptr);
            ASSERT_LE(written, size);
        }
    }
}

TEST(cat_string, quote_size_saturates_at_the_true_overhead)
{
    /* the largest fixed part is two quotes, an ellipsis and a comment */
    size_t edge = (SIZE_MAX - 13) / 4;
    const auto style = (cat_str_quote_style_flags_t)
        (CAT_STR_QUOTE_STYLE_FLAG_ELLIPSIS | CAT_STR_QUOTE_STYLE_FLAG_EMIT_COMMENT);

    /* the last length that still fits yields a real size */
    ASSERT_LT(cat_str_quote_size(edge, style), SIZE_MAX);
    ASSERT_EQ(cat_str_quote_size(edge, style), SIZE_MAX - 2);

    /* one step further saturates */
    ASSERT_EQ(cat_str_quote_size(edge + 1, style), SIZE_MAX);
}

TEST(cat_string, srand_zero_termination)
{
    char buffer[8];

    ASSERT_EQ(buffer, cat_srand(CAT_STRS(buffer)));
    ASSERT_EQ(CAT_STRLEN(buffer), strlen(buffer));
}

TEST(cat_string, srand_not_null_buffer)
{
    char buffer[8];

    ASSERT_EQ(buffer, cat_srand(CAT_STRS(buffer)));
}

TEST(cat_string, srand_null_buffer)
{
    char *out;

    out = cat_srand(nullptr, 8);
    ASSERT_NE(nullptr, out);
    cat_free(out);
}

TEST(cat_string, snrand_not_null_buffer)
{
    char buffer[8];

    ASSERT_EQ(buffer, cat_snrand(CAT_STRS(buffer)));
}

TEST(cat_string, snrand_null_buffer)
{
    char *out;

    out = cat_snrand(nullptr, 8);
    ASSERT_NE(nullptr, out);
    cat_free(out);
}

TEST(cat_string, strlchr)
{
    const char p[] = "foobarchar";
    ASSERT_EQ(cat_strlchr(p, p + CAT_STRLEN(p), 'f'), p);
    ASSERT_EQ(cat_strlchr(p, p + CAT_STRLEN(p), 'o'), p + 1);
    ASSERT_EQ(cat_strlchr(p, p + CAT_STRLEN(p), 'b'), p + 3);
    ASSERT_EQ(cat_strlchr(p, p + CAT_STRLEN(p), 'a'), p + 4);
    ASSERT_EQ(cat_strlchr(p, p + CAT_STRLEN(p), 'r'), p + 5);
    ASSERT_EQ(cat_strlchr(p, p + CAT_STRLEN(p), 'c'), p + 6);
    ASSERT_EQ(cat_strlchr(p, p + CAT_STRLEN(p), 'h'), p + 7);
}

TEST(cat_string, create)
{
    cat_string_t string;
    ASSERT_TRUE(cat_string_create(&string, CAT_STRL("Hello libcat")));
    ASSERT_NE(string.value, nullptr);
    ASSERT_GT(string.length, 0);
    cat_string_close(&string);
}

TEST(cat_string, bounded_search_and_copy)
{
    const char input[] = "abc\0def";
    ASSERT_EQ(cat_strnlen(input, sizeof(input)), 3);
    ASSERT_EQ(cat_strnlen(input, 2), 2);
    ASSERT_EQ(cat_strnlen(input, 0), 0);
    ASSERT_EQ(cat_strlchr(input, input + 2, 'c'), nullptr);
    ASSERT_EQ(cat_strlchr(input, input, 'a'), nullptr);
    char output[sizeof(input)] = {};
    ASSERT_EQ(cat_stpcpy(output, input), output + 3);
    ASSERT_STREQ(output, "abc");
    ASSERT_EQ(cat_stpcpy(output, ""), output);
    ASSERT_STREQ(output, "");
    ASSERT_TRUE(cat_str_is_print("", 0));
    ASSERT_TRUE(cat_str_is_print(CAT_STRL("hello 123")));
    ASSERT_FALSE(cat_str_is_print(input, sizeof(input)));
}

TEST(cat_string, formatted_string)
{
    size_t length = 0;
    char *output = cat_slprintf("%s:%d", &length, "item", 42);
    ASSERT_NE(output, nullptr);
    DEFER(cat_free(output));
    ASSERT_STREQ(output, "item:42");
    ASSERT_EQ(length, strlen(output));
    char *empty = cat_sprintf("%s", "");
    ASSERT_NE(empty, nullptr);
    DEFER(cat_free(empty));
    ASSERT_STREQ(empty, "");
}

TEST(cat_string, list_contains_ci)
{
    const struct {
        const char *list;
        const char *value;
        cat_bool_t contains;
    } cases[] = {
        {"one,two three", "TWO", cat_true},
        {"one,two three", "three", cat_true},
        {" , one,, two ,", "one", cat_true},
        {"one,two", "on", cat_false},
        {"one,two", "two more", cat_false},
        {"", "one", cat_false},
        {"one", "", cat_false},
    };
    for (const auto &c : cases) {
        SCOPED_TRACE(c.list);
        ASSERT_EQ(cat_str_list_contains_ci(c.list, c.value, strlen(c.value)), c.contains);
    }
}

TEST(cat_string, quote_completion)
{
    char output[64];
    size_t length = 0;
    ASSERT_TRUE(cat_str_quote_ex2("abc", 3, output, &length,
        CAT_STR_QUOTE_STYLE_FLAG_ZERO_TERMINATED, nullptr));
    ASSERT_STREQ(output, "\"abc\"");
    ASSERT_EQ(length, strlen(output));
    ASSERT_FALSE(cat_str_quote_ex2("abcd", 3, output, nullptr,
        CAT_STR_QUOTE_STYLE_FLAG_ZERO_TERMINATED | CAT_STR_QUOTE_STYLE_FLAG_ELLIPSIS, nullptr));
    ASSERT_STREQ(output, "\"abc...\"");
    ASSERT_TRUE(cat_str_quote_ex2("a\0b", 3, output, &length,
        CAT_STR_QUOTE_STYLE_FLAG_ZERO_TERMINATED | CAT_STR_QUOTE_STYLE_FLAG_EMIT_COMMENT, nullptr));
    ASSERT_STREQ(output, " /* \"a\" */");
    ASSERT_TRUE(cat_str_quote_ex2("a", 2, output, &length,
        CAT_STR_QUOTE_STYLE_FLAG_OMIT_TRAILING_0, nullptr));
    ASSERT_STREQ(output, "\"a\"");
    ASSERT_TRUE(cat_str_quote_ex2("a", 2, output, &length,
        CAT_STR_QUOTE_STYLE_FLAG_ZERO_TERMINATED | CAT_STR_QUOTE_STYLE_FLAG_PRINT_ALL_STRINGS_IN_HEX, nullptr));
    ASSERT_STREQ(output, "\"\\x61\"");
    ASSERT_TRUE(cat_str_quote_ex2("a", 2, output, &length,
        CAT_STR_QUOTE_STYLE_FLAG_ZERO_TERMINATED | CAT_STR_QUOTE_STYLE_FLAG_PRINT_NON_ASCII_STRINGS_IN_HEX, nullptr));
    ASSERT_STREQ(output, "\"a\"");

    const char control[] = {'\x01', '\0'};
    ASSERT_TRUE(cat_str_quote_ex2(control, sizeof(control), output, &length,
        CAT_STR_QUOTE_STYLE_FLAG_ZERO_TERMINATED | CAT_STR_QUOTE_STYLE_FLAG_PRINT_NON_ASCII_STRINGS_IN_HEX, nullptr));
    ASSERT_STREQ(output, "\"\\x01\"");
    ASSERT_TRUE(cat_str_quote_ex2("a\0b", 3, output, &length,
        CAT_STR_QUOTE_STYLE_FLAG_ZERO_TERMINATED | CAT_STR_QUOTE_STYLE_FLAG_ELLIPSIS |
        CAT_STR_QUOTE_STYLE_FLAG_EMIT_COMMENT, nullptr));
    ASSERT_STREQ(output, " /* \"a...\" */");
    const char octal[] = {'\x01', '2', '\x1f', '\x7f'};
    ASSERT_FALSE(cat_str_quote_ex2(octal, sizeof(octal), output, &length,
        CAT_STR_QUOTE_STYLE_FLAG_NONE, nullptr));
    ASSERT_STREQ(output, "\"\\0012\\37\\177\"");
}

TEST(cat_string, byte_to_hexstr)
{
    char out[3];
    cat_byte_to_hexstr('x', out);
    out[2] = '\0';
    ASSERT_STREQ(out, "78");
}

TEST(cat_string, byte_is_printable)
{
    ASSERT_TRUE(cat_byte_is_printable('x'));
    ASSERT_FALSE(cat_byte_is_printable('\0'));
}

TEST(cat_string, str_quote)
{
    char *new_str;
    size_t new_length;
    {
        ASSERT_TRUE(cat_str_quote(CAT_STRL("foo"), &new_str, &new_length));
        DEFER(cat_free(new_str));
        ASSERT_STREQ(new_str, "\"foo\"");
    }
    {
        ASSERT_TRUE(cat_str_quote(CAT_STRL("bar\0"), &new_str, &new_length));
        DEFER(cat_free(new_str));
        ASSERT_STREQ(new_str, "\"bar\\0\"");
    }
    {
        cat_bool_t is_complete;
        ASSERT_TRUE(cat_str_quote_ex(
            CAT_STRL("baz\"\\\f\n\r\t\v"),
            &new_str, &new_length,
            CAT_STR_QUOTE_STYLE_FLAG_OMIT_LEADING_TRAILING_QUOTES | CAT_STR_QUOTE_STYLE_FLAG_EMIT_COMMENT,
            "z", &is_complete
        ));
        DEFER(cat_free(new_str));
        ASSERT_STREQ(new_str, " /* ba\\172\\\"\\\\\\f\\n\\r\\t\\v */");
    }
    {
        cat_bool_t is_complete;
        ASSERT_TRUE(cat_str_quote_ex(
            CAT_STRL("char"),
            &new_str, &new_length,
            CAT_STR_QUOTE_STYLE_FLAG_OMIT_LEADING_TRAILING_QUOTES | CAT_STR_QUOTE_STYLE_FLAG_PRINT_ALL_STRINGS_IN_HEX,
            NULL, &is_complete
        ));
        DEFER(cat_free(new_str));
        ASSERT_STREQ(new_str, "\\x63\\x68\\x61\\x72");
    }
    {
        char buffer[4] = "dua";
        cat_bool_t is_complete;
        buffer[3] = 0x7f;
        ASSERT_TRUE(cat_str_quote_ex(
            CAT_STRS(buffer),
            &new_str, &new_length,
            CAT_STR_QUOTE_STYLE_FLAG_OMIT_LEADING_TRAILING_QUOTES | CAT_STR_QUOTE_STYLE_FLAG_PRINT_NON_ASCII_STRINGS_IN_HEX,
            NULL, &is_complete
        ));
        DEFER(cat_free(new_str));
        ASSERT_STREQ(new_str, "\\x64\\x75\\x61\\x7f");
    }
}

/* The recorded length must describe the copied bytes: a NUL inside the source
 * ends the copy, and the length must not point past it. */
TEST(cat_string, create_clamps_the_length_to_the_copied_bytes)
{
    cat_string_t string;
    cat_string_init(&string);

    static const char value[] = { 'a', 'b', '\0', 'c', 'd' };
    ASSERT_TRUE(cat_string_create(&string, value, sizeof(value)));
    DEFER(cat_string_close(&string));

    ASSERT_EQ(string.length, 2);
    ASSERT_EQ(memcmp(string.value, "ab", 2), 0);
    ASSERT_EQ(string.value[2], '\0');
}

/* The EMIT_COMMENT suffix and prefix are part of the quoted line. */
TEST(cat_string, quote_size_counts_the_comment_flag)
{
    static const char input[] = "abc";
    const cat_str_quote_style_flags_t style = CAT_STR_QUOTE_STYLE_FLAG_EMIT_COMMENT;

    size_t size = cat_str_quote_size(CAT_STRLEN(input), style);
    ASSERT_GE(size, CAT_STRLEN(input) * 4 + 1 + CAT_STRLEN(" /* ") + CAT_STRLEN(" */"));

    char *quoted = nullptr;
    size_t quoted_length = 0;
    cat_bool_t is_complete = cat_false;
    ASSERT_TRUE(cat_str_quote_ex(CAT_STRL(input), &quoted, &quoted_length, style, NULL, &is_complete));
    DEFER(cat_free(quoted));

    ASSERT_GE(size, quoted_length + 1);
    ASSERT_NE(std::string(quoted, quoted_length).find(" /* "), std::string::npos);
    ASSERT_NE(std::string(quoted, quoted_length).find(" */"), std::string::npos);
}

/* The escaped form of this length does not fit, so no allocation is attempted. */
TEST(cat_string, quote_ex_rejects_an_overflowing_length)
{
    char *quoted = nullptr;
    size_t quoted_length = 0;

    ASSERT_FALSE(cat_str_quote_ex("x", SIZE_MAX / 2, &quoted, &quoted_length,
        CAT_STR_QUOTE_STYLE_FLAG_NONE, NULL, NULL));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EINVAL);
    ASSERT_EQ(quoted, nullptr);
}

/* A zero count has no byte to terminate. */
TEST(cat_string, srand_with_a_zero_count_writes_nothing)
{
    char buffer[4] = { 'k', 'e', 'p', 't' };
    cat_srand(buffer, 0);
    ASSERT_EQ(std::string(buffer, sizeof(buffer)), "kept");
}
