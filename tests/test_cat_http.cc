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

static const cat_const_string_t request_get = cat_const_string(
    "GET /get HTTP/1.1\r\n"
    "Host: www.foo.com\r\n"
    "User-Agent: curl/7.64.1\r\n"
    "Accept: */*\r\n"
    "Connection: keep-alive\r\n"
    "\r\n"
);

static const cat_const_string_t request_get_with_connection_close = cat_const_string(
    "GET /get HTTP/1.1\r\n"
    "Host: www.foo.com\r\n"
    "User-Agent: curl/7.64.1\r\n"
    "Accept: */*\r\n"
    "Connection: close\r\n"
    "\r\n"
);

static const cat_const_string_t request_get_http10 = cat_const_string(
    "GET /get HTTP/1.0\r\n"
    "Host: www.foo.com\r\n"
    "User-Agent: curl/7.64.1\r\n"
    "Accept: */*\r\n"
    "\r\n"
);

static const cat_const_string_t request_get_http10_with_keep_alive = cat_const_string(
    "GET /get HTTP/1.0\r\n"
    "Host: www.foo.com\r\n"
    "User-Agent: curl/7.64.1\r\n"
    "Accept: */*\r\n"
    "Connection: keep-alive\r\n"
    "\r\n"
);

static const cat_const_string_t request_post = cat_const_string(
    "POST /api/build/v1/foo HTTP/1.1\r\n"
    "Host: www.foo.com\r\n"
    "User-Agent: curl/7.64.1\r\n"
    "Accept: */*\r\n"
    "Content-Length: 7\r\n"
    "Content-Type: application/x-www-form-urlencoded\r\n"
    "\r\n"
    "foo=bar"
);

TEST(cat_http_parser, method_get_name)
{
#define CAT_HTTP_METHOD_VARS_GEN(id, name, string) char str_##name[] = #string;
      CAT_HTTP_METHOD_MAP(CAT_HTTP_METHOD_VARS_GEN)
#undef CAT_HTTP_METHOD_VARS_GEN
#define CAT_HTTP_METHOD_ASSERTIONS_GEN(id, name, string) ASSERT_STREQ(str_##name, cat_http_method_get_name(CAT_HTTP_METHOD_##name));
      CAT_HTTP_METHOD_MAP(CAT_HTTP_METHOD_ASSERTIONS_GEN)
#undef CAT_HTTP_METHOD_ASSERTIONS_GEN
    ASSERT_STREQ("UNKNOWN", cat_http_method_get_name(~0));
}

TEST(cat_http_parser, status_get_reason)
{
#define CAT_HTTP_STATUS_VARS_GEN(name, code, reason) char name[] = reason;
    CAT_HTTP_STATUS_MAP(CAT_HTTP_STATUS_VARS_GEN)
#undef CAT_HTTP_STATUS_VARS_GEN
#define CAT_HTTP_STATUS_ASSERTIONS_GEN(name, code, reason) ASSERT_STREQ(name, cat_http_status_get_reason(CAT_HTTP_STATUS_##name));
    CAT_HTTP_STATUS_MAP(CAT_HTTP_STATUS_ASSERTIONS_GEN)
#undef CAT_HTTP_STATUS_ASSERTIONS_GEN
    ASSERT_STREQ("UNKNOWN", cat_http_status_get_reason(~0));
}

TEST(cat_http_parser, create_null)
{
    cat_http_parser_t *parser;

    parser = cat_http_parser_create(nullptr);
    ASSERT_NE(nullptr, parser);

    cat_free(parser);
}

TEST(cat_http_parser, reset)
{
    cat_http_parser_t *parser, _parser;

    ASSERT_EQ((parser = cat_http_parser_create(&_parser)), &_parser);
    cat_http_parser_reset(parser);
    ASSERT_EQ(CAT_HTTP_METHOD_UNKNOWN, parser->llhttp.method);
    ASSERT_EQ(nullptr, parser->data);
    ASSERT_EQ(0, parser->data_length);
    ASSERT_EQ(cat_false, cat_http_parser_should_keep_alive(parser));
}

TEST(cat_http_parser, get_type)
{
    cat_http_parser_t *parser, _parser;
    cat_http_parser_type_t type;

    ASSERT_EQ((parser = cat_http_parser_create(&_parser)), &_parser);
    type = cat_http_parser_get_type(parser);
    ASSERT_EQ(parser->llhttp.type, type);
}

TEST(cat_http_parser, set_type)
{
    cat_http_parser_t *parser, _parser;

    ASSERT_EQ((parser = cat_http_parser_create(&_parser)), &_parser);
    ASSERT_TRUE(cat_http_parser_set_type(parser, CAT_HTTP_PARSER_TYPE_REQUEST));
    ASSERT_EQ(CAT_HTTP_PARSER_TYPE_REQUEST, parser->llhttp.type);
}

TEST(cat_http_parser, set_type_not_finish)
{
    cat_http_parser_t *parser, _parser;

    ASSERT_EQ((parser = cat_http_parser_create(&_parser)), &_parser);
    parser->llhttp.finish = HTTP_FINISH_UNSAFE;
    ASSERT_FALSE(cat_http_parser_set_type(parser, CAT_HTTP_PARSER_TYPE_REQUEST));
    ASSERT_EQ(CAT_EMISUSE, cat_get_last_error_code());
    ASSERT_STREQ("Change HTTP-Parser type during execution is not allowed", cat_get_last_error_message());
}

TEST(cat_http_parser, get_events)
{
    cat_http_parser_t *parser, _parser;
    cat_http_parser_events_t events;

    ASSERT_EQ((parser = cat_http_parser_create(&_parser)), &_parser);
    events = cat_http_parser_get_events(parser);
    ASSERT_EQ(parser->events, events);
}

TEST(cat_http_parser, get_event)
{
    cat_http_parser_t *parser, _parser;
    cat_http_parser_event_t event;

    ASSERT_EQ((parser = cat_http_parser_create(&_parser)), &_parser);
    event = cat_http_parser_get_event(parser);
    ASSERT_EQ(parser->event, event);
}

TEST(cat_http_parser, get_event_name)
{
    cat_http_parser_t *parser, _parser;
    const char *event_name;

    char NONE[] = "NONE";

    ASSERT_EQ((parser = cat_http_parser_create(&_parser)), &_parser);
    event_name = cat_http_parser_get_event_name(parser);
    ASSERT_STREQ(NONE, event_name);
}

TEST(cat_http_parser, get_data)
{
    cat_http_parser_t *parser, _parser;
    const char *data;

    ASSERT_EQ((parser = cat_http_parser_create(&_parser)), &_parser);
    data = cat_http_parser_get_data(parser);
    ASSERT_STREQ(parser->data, data);
}

TEST(cat_http_parser, get_data_length)
{
    cat_http_parser_t *parser, _parser;
    size_t data_length;

    ASSERT_EQ((parser = cat_http_parser_create(&_parser)), &_parser);
    data_length = cat_http_parser_get_data_length(parser);
    ASSERT_EQ(parser->data_length, data_length);
}

TEST(cat_http_parser, should_keep_alive)
{
    cat_http_parser_t *parser, _parser;

    ASSERT_EQ((parser = cat_http_parser_create(&_parser)), &_parser);
    ASSERT_FALSE(cat_http_parser_should_keep_alive(parser));

    ASSERT_TRUE(cat_http_parser_execute(parser, request_get.data, request_get.length));
    ASSERT_TRUE(cat_http_parser_is_completed(parser));
    ASSERT_TRUE(cat_http_parser_should_keep_alive(parser));

    ASSERT_TRUE(cat_http_parser_execute(parser, request_get_with_connection_close.data, request_get_with_connection_close.length));
    ASSERT_TRUE(cat_http_parser_is_completed(parser));
    ASSERT_FALSE(cat_http_parser_should_keep_alive(parser));

    // always incomplete because previous request is "Connection: close"
    // llhttp will yield:"Data after `Connection: close`" since nodejs/llhttp@6d04465e8c98c57a17428bf7aa54cc9e0add30ff
    ASSERT_FALSE(cat_http_parser_execute(parser, request_get_http10.data, request_get_http10.length));
    ASSERT_FALSE(cat_http_parser_is_completed(parser));
    cat_http_parser_reset(parser);

    ASSERT_TRUE(cat_http_parser_execute(parser, request_get_http10.data, request_get_http10.length));
    ASSERT_TRUE(cat_http_parser_is_completed(parser));
    ASSERT_FALSE(cat_http_parser_should_keep_alive(parser));

    // always incomplete because previous request is HTTP/1.0 and "Connection: close" by default
    // llhttp will yield:"Data after `Connection: close`" since nodejs/llhttp@6d04465e8c98c57a17428bf7aa54cc9e0add30ff
    ASSERT_FALSE(cat_http_parser_execute(parser, request_get_http10_with_keep_alive.data, request_get_http10_with_keep_alive.length));
    ASSERT_FALSE(cat_http_parser_is_completed(parser));
    cat_http_parser_reset(parser);

    ASSERT_TRUE(cat_http_parser_execute(parser, request_get_http10_with_keep_alive.data, request_get_http10_with_keep_alive.length));
    ASSERT_TRUE(cat_http_parser_is_completed(parser));
    ASSERT_TRUE(cat_http_parser_should_keep_alive(parser));

    // without reset it also works because previous request is keep-alive
    ASSERT_TRUE(cat_http_parser_execute(parser, request_get_http10.data, request_get_http10.length));
    ASSERT_TRUE(cat_http_parser_is_completed(parser));
    ASSERT_FALSE(cat_http_parser_should_keep_alive(parser));
}

TEST(cat_http_parser, finish_safe)
{
    cat_http_parser_t *parser, _parser;

    ASSERT_EQ((parser = cat_http_parser_create(&_parser)), &_parser);
    parser->llhttp.finish = HTTP_FINISH_SAFE;
    ASSERT_TRUE(cat_http_parser_finish(parser));
}

TEST(cat_http_parser, finish_unsafe)
{
    cat_http_parser_t *parser, _parser;

    ASSERT_EQ((parser = cat_http_parser_create(&_parser)), &_parser);
    parser->llhttp.finish = HTTP_FINISH_UNSAFE;
    ASSERT_FALSE(cat_http_parser_finish(parser));
    ASSERT_STREQ("Invalid EOF state", parser->llhttp.reason);
    ASSERT_EQ(CAT_EHP_INVALID_EOF_STATE, cat_get_last_error_code());
    ASSERT_STREQ("HTTP-Parser finish failed: Invalid EOF state", cat_get_last_error_message());
}

TEST(cat_http_parser, get_parsed_length)
{
    cat_http_parser_t *parser, _parser;
    size_t parsed_length = 0;

    ASSERT_EQ((parser = cat_http_parser_create(&_parser)), &_parser);
    cat_http_parser_set_events(parser, CAT_HTTP_PARSER_EVENTS_ALL);

    const char *p = request_get.data;
    const char *pe = request_get.data + request_get.length;

    while (true) {
        ASSERT_TRUE(cat_http_parser_execute(parser, p, pe - p));
        parsed_length += cat_http_parser_get_parsed_length(parser);

        if (cat_http_parser_is_completed(parser)) {
            ASSERT_EQ(request_get.length, parsed_length);
            break;
        }

        p = cat_http_parser_get_current_pos(parser);
    }
}

TEST(cat_http_parser, get_parsed_length2)
{
    cat_http_parser_t *parser, _parser;
    size_t parsed_length;

    ASSERT_EQ((parser = cat_http_parser_create(&_parser)), &_parser);

    const char *p = request_get.data;
    const char *pe = request_get.data + request_get.length;
    ASSERT_TRUE(cat_http_parser_execute(parser, p, pe - p));

    ASSERT_TRUE(cat_http_parser_is_completed(parser));

    parsed_length = cat_http_parser_get_parsed_length(parser);
    ASSERT_EQ(request_get.length, parsed_length);
}

TEST(cat_http_parser, get_protocol_version)
{
    cat_http_parser_t *parser, _parser;
    size_t parsed_length;

    const cat_const_string_t request_101 = cat_const_string(
        "GET /get HTTP/1.0\r\n"
        "\r\n"
    );

    ASSERT_EQ((parser = cat_http_parser_create(&_parser)), &_parser);
    cat_http_parser_set_events(parser, CAT_HTTP_PARSER_EVENTS_ALL);

    const char *p = request_101.data;
    const char *pe = request_101.data + request_101.length;

    while (true) {
        ASSERT_TRUE(cat_http_parser_execute(parser, p, pe - p));

        if (cat_http_parser_is_completed(parser)) {
            parsed_length = cat_http_parser_get_current_offset(parser, request_101.data);
            ASSERT_EQ(request_101.length, parsed_length);
            break;
        }

        p = cat_http_parser_get_current_pos(parser);
    }

    char v100[] = "1.0";
    ASSERT_STREQ(v100, cat_http_parser_get_protocol_version(parser));
}

TEST(cat_http_parser, get_protocol_version_unknown)
{
    cat_http_parser_t *parser, _parser;
    size_t parsed_length;

    ASSERT_EQ((parser = cat_http_parser_create(&_parser)), &_parser);
    cat_http_parser_set_events(parser, CAT_HTTP_PARSER_EVENT_HEADERS_COMPLETE);

    {
        const cat_const_string_t request_bad = cat_const_string(
            "GET /get HTTP/0.0\r\n"
            "\r\n"
        );
        ASSERT_FALSE(cat_http_parser_execute(parser, request_bad.data, request_bad.length));
        ASSERT_EQ(cat_get_last_error_code(), CAT_EHP_INVALID_VERSION);
    }
    {
        const cat_const_string_t request_unknown = cat_const_string(
            // looks like we do not need to support 0.9, use it for fail test
            "GET /get HTTP/0.9\r\n"
            "\r\n"
        );

        const char *p = request_unknown.data;
        const char *pe = request_unknown.data + request_unknown.length;

        cat_http_parser_reset(parser);
        while (true) {
            ASSERT_TRUE(cat_http_parser_execute(parser, p, pe - p));

            if (cat_http_parser_is_completed(parser)) {
                parsed_length = cat_http_parser_get_current_offset(parser, request_unknown.data);
                ASSERT_EQ(request_unknown.length, parsed_length);
                break;
            }

            p = cat_http_parser_get_current_pos(parser);
        }
        char unknown[] = "UNKNOWN";
        ASSERT_STREQ(unknown, cat_http_parser_get_protocol_version(parser));
    }
}

TEST(cat_http_parser, protocol_event)
{
    cat_http_parser_t *parser, _parser;
    size_t parsed;

    ASSERT_EQ((parser = cat_http_parser_create(&_parser)), &_parser);
    cat_http_parser_set_events(parser, CAT_HTTP_PARSER_EVENT_PROTOCOL);

    {
        const cat_const_string_t http_request = cat_const_string(
            "GET /get HTTP/1.1\r\n"
            "Host: www.foo.com\r\n"
            "\r\n"
        );
        ASSERT_TRUE(cat_http_parser_execute(parser, http_request.data, http_request.length));
        ASSERT_EQ(parser->event, CAT_HTTP_PARSER_EVENT_PROTOCOL);
        ASSERT_EQ(std::string(parser->data, parser->data_length), std::string("HTTP"));
    }
    {
        const cat_const_string_t rtsp_request = cat_const_string(
            "OPTIONS * RTSP/1.0\r\n"
            "CSeq: 1\r\n"
            "\r\n"
        );
        cat_http_parser_reset(parser);
        ASSERT_TRUE(cat_http_parser_execute(parser, rtsp_request.data, rtsp_request.length));
        ASSERT_EQ(parser->event, CAT_HTTP_PARSER_EVENT_PROTOCOL);
        ASSERT_EQ(std::string(parser->data, parser->data_length), std::string("RTSP"));
    }
    {
        const cat_const_string_t ice_request = cat_const_string(
            "SOURCE / ICE/1.0\r\n"
            "\r\n"
        );
        cat_http_parser_reset(parser);
        ASSERT_TRUE(cat_http_parser_execute(parser, ice_request.data, ice_request.length));
        ASSERT_EQ(parser->event, CAT_HTTP_PARSER_EVENT_PROTOCOL);
        ASSERT_EQ(std::string(parser->data, parser->data_length), std::string("ICE"));
    }
    {
        /* llhttp reports the protocol of a response only when the type is known */
        const cat_const_string_t rtsp_response = cat_const_string(
            "RTSP/1.0 200 OK\r\n"
            "Content-Length: 0\r\n"
            "\r\n"
        );
        cat_http_parser_reset(parser);
        ASSERT_TRUE(cat_http_parser_set_type(parser, CAT_HTTP_PARSER_TYPE_RESPONSE));
        ASSERT_TRUE(cat_http_parser_execute(parser, rtsp_response.data, rtsp_response.length));
        ASSERT_EQ(parser->event, CAT_HTTP_PARSER_EVENT_PROTOCOL);
        ASSERT_EQ(std::string(parser->data, parser->data_length), std::string("RTSP"));
    }
    {
        /* a response parsed as BOTH is not reported by llhttp */
        const cat_const_string_t http_response = cat_const_string(
            "HTTP/1.1 200 OK\r\n"
            "Content-Length: 0\r\n"
            "\r\n"
        );
        cat_http_parser_reset(parser);
        ASSERT_TRUE(cat_http_parser_set_type(parser, CAT_HTTP_PARSER_TYPE_BOTH));
        ASSERT_TRUE(cat_http_parser_execute(parser, http_response.data, http_response.length));
        ASSERT_TRUE(cat_http_parser_is_completed(parser));
        ASSERT_NE(parser->event, CAT_HTTP_PARSER_EVENT_PROTOCOL);
    }
    {
        /* HTCPCP (RFC 2324): llhttp knows HTTP, RTSP and ICE only, so it reports
         * the matching part of the token and then fails */
        const cat_const_string_t htcpcp_request = cat_const_string(
            "POST /pot HTCPCP/1.0\r\n"
            "Accept-Additions: milk\r\n"
            "\r\n"
        );
        cat_http_parser_reset(parser);
        ASSERT_TRUE(cat_http_parser_set_type(parser, CAT_HTTP_PARSER_TYPE_BOTH));
        ASSERT_TRUE(cat_http_parser_execute(parser, htcpcp_request.data, htcpcp_request.length));
        ASSERT_EQ(parser->event, CAT_HTTP_PARSER_EVENT_PROTOCOL);
        ASSERT_EQ(std::string(parser->data, parser->data_length), std::string("HT"));
        parsed = cat_http_parser_get_parsed_length(parser);
        ASSERT_FALSE(cat_http_parser_execute(parser, htcpcp_request.data + parsed, htcpcp_request.length - parsed));
        ASSERT_EQ(cat_get_last_error_code(), CAT_EHP_INVALID_CONSTANT);
    }
    {
        /* BREW is not an HTTP method, so the method fails before the protocol */
        const cat_const_string_t htcpcp_brew = cat_const_string(
            "BREW /pot HTCPCP/1.0\r\n"
            "Safe: yes\r\n"
            "\r\n"
        );
        cat_http_parser_reset(parser);
        ASSERT_TRUE(cat_http_parser_set_type(parser, CAT_HTTP_PARSER_TYPE_BOTH));
        ASSERT_FALSE(cat_http_parser_execute(parser, htcpcp_brew.data, htcpcp_brew.length));
        ASSERT_EQ(cat_get_last_error_code(), CAT_EHP_INVALID_METHOD);
    }
}

TEST(cat_http_parser, get_status_code)
{
    cat_http_parser_t *parser, _parser;
    cat_http_status_code_t status_code;

    ASSERT_EQ((parser = cat_http_parser_create(&_parser)), &_parser);
    status_code = cat_http_parser_get_status_code(parser);

    ASSERT_EQ(parser->llhttp.status_code, status_code);
}

TEST(cat_http_parser, is_upgrade)
{
    cat_http_parser_t *parser, _parser;
    cat_bool_t is_upgrade;

    ASSERT_EQ((parser = cat_http_parser_create(&_parser)), &_parser);
    is_upgrade = cat_http_parser_is_upgrade(parser);

    ASSERT_FALSE(is_upgrade);
    // TODO: true case
}

TEST(cat_http_parser, get_content_length)
{
    cat_http_parser_t *parser, _parser;
    cat_http_parser_event_t event;

    ASSERT_EQ((parser = cat_http_parser_create(&_parser)), &_parser);
    cat_http_parser_set_events(parser, CAT_HTTP_PARSER_EVENTS_ALL);

    const char *p = request_post.data;
    const char *pe = request_post.data + request_post.length;

    while (true) {
        ASSERT_TRUE(cat_http_parser_execute(parser, p, pe - p));
        event = cat_http_parser_get_event(parser);
        if (event == CAT_HTTP_PARSER_EVENT_HEADERS_COMPLETE) {
            ASSERT_EQ(7, cat_http_parser_get_content_length(parser));
        } else if (event == CAT_HTTP_PARSER_EVENT_MESSAGE_COMPLETE) {
            size_t parsed_length = cat_http_parser_get_current_offset(parser, request_post.data);
            ASSERT_EQ(request_post.length, parsed_length);
            break;
        }
        p = cat_http_parser_get_current_pos(parser);
    }
}

TEST(cat_http_parser, get_method_name)
{
    cat_http_parser_t *parser, _parser;

    ASSERT_EQ((parser = cat_http_parser_create(&_parser)), &_parser);
    cat_http_parser_set_events(parser, CAT_HTTP_PARSER_EVENTS_ALL);

    const char *p = request_get.data;
    const char *pe = request_get.data + request_get.length;

    while (true) {
        ASSERT_TRUE(cat_http_parser_execute(parser, p, pe - p));

        if ((int) parser->event & CAT_HTTP_PARSER_EVENT_FLAG_DATA) {
            if ((int) parser->event & CAT_HTTP_PARSER_EVENT_FLAG_LINE) {
                char GET[] = "GET";
                ASSERT_STREQ(GET, cat_http_parser_get_method_name(parser));
            }
            break;
        }

        if (cat_http_parser_is_completed(parser)) {
            break;
        }

        p = cat_http_parser_get_current_pos(parser);
    }
}

TEST(cat_http_parser, subscript_none)
{
    cat_http_parser_t parser;
    ASSERT_EQ(cat_http_parser_create(&parser), &parser);
    const cat_const_string_t *requests[] = { &request_get, &request_post };
    for (size_t i = 0; i < CAT_ARRAY_SIZE(requests); i++) {
        const cat_const_string_t *request = requests[i];
        for (int n = 2; n--;) {
            ASSERT_TRUE(cat_http_parser_execute(&parser, request->data, request->length));
            ASSERT_TRUE(cat_http_parser_is_completed(&parser));
            ASSERT_TRUE(cat_http_parser_should_keep_alive(&parser));
        }
        const char *p = request->data;
        while (true) {
            ASSERT_TRUE(cat_http_parser_execute(&parser, p++, 1));
            if (cat_http_parser_is_completed(&parser)) {
                break;
            }
        }
        ASSERT_EQ(p, request->data + request->length);
        ASSERT_EQ(p, parser.data + parser.data_length + (cat_http_parser_get_method(&parser) == CAT_HTTP_METHOD_GET ? CAT_STRLEN("\r\n\r\n") : 0));
    }
}

TEST(cat_http_parser, all)
{
    cat_http_parser_t parser;
    ASSERT_EQ(cat_http_parser_create(&parser), &parser);
    cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);

    const char *p = request_get.data;
    const char *pe = request_get.data + request_get.length;
    while (true) {
        ASSERT_TRUE(cat_http_parser_execute(&parser, p, pe - p));
        if ((int) parser.event & CAT_HTTP_PARSER_EVENT_FLAG_DATA) {
            if ((int) parser.event & CAT_HTTP_PARSER_EVENT_FLAG_LINE) {
                ASSERT_EQ(cat_http_parser_get_method(&parser), CAT_HTTP_METHOD_GET);
            }
            CAT_LOG_DEBUG(TEST_HTTP, "%s: %.*s", cat_http_parser_get_event_name(&parser), (int ) parser.data_length, parser.data);
        } else {
            CAT_LOG_DEBUG(TEST_HTTP, "%s", cat_http_parser_get_event_name(&parser));
        }
        if (cat_http_parser_is_completed(&parser)) {
            CAT_LOG_DEBUG(TEST_HTTP, "Completed");
            ASSERT_EQ(cat_http_parser_get_major_version(&parser), 1);
            ASSERT_EQ(cat_http_parser_get_minor_version(&parser), 1);
            break;
        }
        p = cat_http_parser_get_current_pos(&parser);
    }
}

TEST(cat_http_parser, byte_by_byte)
{
    cat_http_parser_t parser;
    ASSERT_EQ(cat_http_parser_create(&parser), &parser);
    cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);

    size_t step_length = 1;
    const char *p = request_post.data;
    const char *pe = p + step_length;
    const char *de = request_post.data + request_post.length;
    while (true) {
        ASSERT_TRUE(cat_http_parser_execute(&parser, p, pe - p));
        p += cat_http_parser_get_parsed_length(&parser);
        CAT_LOG_DEBUG(TEST_HTTP, "parsed %zu bytes", cat_http_parser_get_parsed_length(&parser));
        if (p == pe || parser.event == CAT_HTTP_PARSER_EVENT_NONE) {
            pe += step_length; // recv more bytes
            if (pe > de) {
                pe = de;
            }
        }
        if ((int) parser.event & CAT_HTTP_PARSER_EVENT_FLAG_DATA) {
            CAT_LOG_DEBUG(TEST_HTTP, "%s: \"%.*s\"", cat_http_parser_get_event_name(&parser), (int ) parser.data_length, parser.data);
        } else {
            CAT_LOG_DEBUG(TEST_HTTP, "%s", cat_http_parser_get_event_name(&parser));
        }
        if (cat_http_parser_is_completed(&parser)) {
            CAT_LOG_DEBUG(TEST_HTTP, "Completed");
            ASSERT_EQ(cat_http_parser_get_major_version(&parser), 1);
            ASSERT_EQ(cat_http_parser_get_minor_version(&parser), 1);
            ASSERT_EQ(cat_http_parser_get_method(&parser), CAT_HTTP_METHOD_POST);
            break;
        }
    }
}

static const cat_const_string_t multipart_req_heads[] = {
    // normal multipart form
    cat_const_string(
        "POST /upload HTTP/1.1\r\n"
        "Host: www.foo.com\r\n"
        "User-Agent: SomeBadBot/1\r\n"
        "Accept: */*\r\n"
        "Content-Length: %d\r\n"
        "Content-Type: multipart/form; boundary=%s\r\n"
        "\r\n"
    ),
    // strange letter case
    cat_const_string(
        "POST /upload HTTP/1.1\r\n"
        "Host: www.foo.com\r\n"
        "User-Agent: SomeBadBot/2\r\n"
        "Accept: */*\r\n"
        "ConTenT-LengTh: %d\r\n"
        "conTent-tyPe: MultiPart/fORm; boundarY=%s\r\n"
        "\r\n"
    ),
    // with other params
    cat_const_string(
        "POST /upload HTTP/1.1\r\n"
        "Host: www.foo.com\r\n"
        "User-Agent: SomeBadBot/2\r\n"
        "Accept: */*\r\n"
        "ConTenT-LengTh: %d\r\n"
        "conTent-tyPe: MultiPart/fORm; param1=\t; param2= ;param=; boundarY=%s\r\n"
        "\r\n"
    ),
    // with other params
    cat_const_string(
        "POST /upload HTTP/1.1\r\n"
        "Host: www.foo.com\r\n"
        "User-Agent: SomeBadBot/2\r\n"
        "Accept: */*\r\n"
        "ConTenT-LengTh: %d\r\n"
        "conTent-tyPe: MultiPart/fORm; b=1; bo=2 \t;boundar=123; boundaryA=222; boundarY=%s\r\n"
        "\r\n"
    ),
    // with charset and strange ows
    cat_const_string(
        "POST /upload HTTP/1.1\r\n"
        "Host: www.foo.com\r\n"
        "User-Agent: SomeBadBot/3\r\n"
        "Accept: */*\r\n"
        "Content-Length: %d\r\n"
        "Content-Type: MultiPart/fORm;\t charsEt=utF-8      ; boundarY=%s\r\n"
        "\r\n"
    ),
    // normal 206
    cat_const_string(
        "HTTP/1.1 206 Partial Content\r\n"
        "Date: Wed, 15 Nov 1995 06:25:24 GMT\r\n"
        "Last-Modified: Wed, 15 Nov 1995 04:58:08 GMT\r\n"
        "Server: SomeBadServer/4\r\n"
        "Content-Length: %d\r\n"
        "Content-Type: multipart/byteranges;\t charsEt=utF-8      ; boundarY=%s\r\n"
        "\r\n"
    ),
    // normal 206 2 with strange parameter
    cat_const_string(
        "HTTP/1.1 206 Partial Content\r\n"
        "Date: Wed, 15 Nov 1995 06:25:24 GMT\r\n"
        "Last-Modified: Wed, 15 Nov 1995 04:58:08 GMT\r\n"
        "Server: SomeBadServer/5\r\n"
        "Content-Length: %d\r\n"
        "Content-Type: multipart/byteranges;\t foo=bar; boundarY=%s\r\n"
        "\r\n"
    ),
    // normal 206 2 with strange ows
    cat_const_string(
        "HTTP/1.1 206 Partial Content\r\n"
        "Date: Wed, 15 Nov 1995 06:25:24 GMT\r\n"
        "Last-Modified: Wed, 15 Nov 1995 04:58:08 GMT\r\n"
        "Server: SomeBadServer/5\r\n"
        "Content-Length: %d\r\n"
        "Content-Type:   \t  multipart/byteranges;\t foo=bar; boundarY=%s\r\n"
        "\r\n"
    ),
    // NOTE: below two is supported with boundaries with space ending
    // with other params
    cat_const_string(
        "POST /upload HTTP/1.1\r\n"
        "Host: www.foo.com\r\n"
        "User-Agent: SomeBadBot/2\r\n"
        "Accept: */*\r\n"
        "ConTenT-LengTh: %d\r\n"
        "conTent-tyPe: MultiPart/fORm;  boundarY=%s; param=1\r\n"
        "\r\n"
    ),
    // with other params
    cat_const_string(
        "POST /upload HTTP/1.1\r\n"
        "Host: www.foo.com\r\n"
        "User-Agent: SomeBadBot/2\r\n"
        "Accept: */*\r\n"
        "ConTenT-LengTh: %d\r\n"
        "conTent-tyPe: MultiPart/fORm;  boundarY=%s \t; param=1\r\n"
        "\r\n"
    ),
};

const cat_const_string_t common_head = cat_const_string(
    "GET / HTTP/1.1\r\n"
    "Host: www.foo.com\r\n"
    "User-Agent: SomeBadBot/0\r\n"
    "Content-Type: notmultipart/nothing\r\n"
    "Content-Length: %d\r\n"
    "Accept: */*\r\n"
    "\r\n"
);

static const cat_const_string_t multipart_req_heads_bad[] = {
    // no boundary
    cat_const_string(
        "POST /upload HTTP/1.1\r\n"
        "Host: www.foo.com\r\n"
        "User-Agent: SomeBadBot/1\r\n"
        "Accept: */*\r\n"
        "Content-Length: %d\r\n"
        "X-Not-boundary: %s\r\n"
        "Content-Type: MultiPart/fORm\r\n"
        "\r\n"
    ),
    // no boundary
    cat_const_string(
        "POST /upload HTTP/1.1\r\n"
        "Host: www.foo.com\r\n"
        "User-Agent: SomeBadBot/2\r\n"
        "Accept: */*\r\n"
        "Content-Length: %d\r\n"
        "Content-Type: MultiPart/fORm;\t charsEt=utF-8;miao=%s  ;\r\n"
        "\r\n"
    ),
    // duplicate content-type
    cat_const_string(
        "POST /upload HTTP/1.1\r\n"
        "Host: www.foo.com\r\n"
        "User-Agent: SomeBadBot/3\r\n"
        "Accept: */*\r\n"
        "Content-Length: %d\r\n"
        "Content-Type: application/json  ;\r\n"
        "Content-Type: MultiPart/fORm;\t charsEt=utF-8;boundary=%s  ;\r\n"
        "\r\n"
    ),
    // // duplicate content-type
    // cat_const_string(
    //     "HTTP/1.1 206 Partial Content\r\n"
    //     "Date: Wed, 15 Nov 1995 06:25:24 GMT\r\n"
    //     "Last-Modified: Wed, 15 Nov 1995 04:58:08 GMT\r\n"
    //     "Server: SomeBadServer/4\r\n"
    //     "Content-Length: %d\r\n"
    //     "Content-Type: multipart/byteranges;\t boundary=%s\r\n"
    //     "Content-Type: application/json\r\n"
    //     "\r\n"
    // ),
    // duplicate boundary
    cat_const_string(
        "HTTP/1.1 206 Partial Content\r\n"
        "Date: Wed, 15 Nov 1995 06:25:24 GMT\r\n"
        "Last-Modified: Wed, 15 Nov 1995 04:58:08 GMT\r\n"
        "Server: SomeBadServer/5\r\n"
        "Content-Length: %d\r\n"
        "Content-Type: multipart/byteranges;\t boundary=%s; boundary=cafe\r\n"
        "\r\n"
    )
};

static struct {
    const char *literal;
    const char *real;
} boundaries[] = {
    {"cafebabe", "cafebabe"},
    {"\"cafebabe\"", "cafebabe"},
    //{"dix's bound-ary_1:OK", "dix's bound-ary_1:OK"}, // not legal, invalid char
    {"\"dix's bound-ary_1:OK\"", "dix's bound-ary_1:OK"},
    //{"foo bar", "foo bar"}, // not legal, invalid char
    {"\"foo bar\"", "foo bar"},
    {"\"foo\\ bar\"", "foo bar"},
    {"\"foo\\tbar\"", "footbar"},
    {"\" foo bar\"", " foo bar"},
    {
        "1234567890"
        "2234567890"
        "3234567890"
        "4234567890"
        "5234567890"
        "6234567890"
        "7234567890",
        "1234567890"
        "2234567890"
        "3234567890"
        "4234567890"
        "5234567890"
        "6234567890"
        "7234567890",
    },
    {
        "\"1234567890"
        "2234567890"
        "3234567890"
        "4234567890"
        "5234567890"
        "6234567890"
        "7234567890\"",
        "1234567890"
        "2234567890"
        "3234567890"
        "4234567890"
        "5234567890"
        "6234567890"
        "7234567890",
    },
};

static const char *boundaries_bad[] = {
    "e=mc^2", // bad char
    "{}cafebabe", // bad char
    "\"cafebabe", // unmatched quote
    "cafebabe\t", // extra part
    "cafebabe\t ", // extra part
    "cafebabe \t", // extra part
    "\"cafe\\\"babe\"", // bad char
    "\"cafe\\^babe\"", // bad char
    "\"cafebabe\" \t", // extra part
    "\"cafebabe\" ceshi", // extra part
    "foo bar", // bad char
    " foo bar", // extra part
    "\" foo bar\" ", // extra part
    "1234567890"
    "2234567890"
    "3234567890"
    "4234567890"
    "5234567890"
    "6234567890"
    "7234567890"
    "ceshi", // too long
    "\"cafebabe \"", // space end
    "\" \"", // empty
    "\"\"", // empty
    "", // empty
};

#define CONTINUE_PARSE() do {\
    p += cat_http_parser_get_parsed_length(&parser); \
    ASSERT_TRUE(cat_http_parser_execute(&parser, p, pe - p)); \
} while(0)

#define ASSERT_DATA(NAME, expect) do { \
    ASSERT_EQ(parser.event, CAT_HTTP_PARSER_EVENT_##NAME); \
    ASSERT_EQ(parser.data_length, sizeof(expect) - 1); \
    ASSERT_EQ(std::string(parser.data, parser.data_length), std::string(expect)); \
    CONTINUE_PARSE(); \
} while(0)

#define ASSERT_EVENT(NAME) do { \
    ASSERT_EQ(parser.event, CAT_HTTP_PARSER_EVENT_##NAME); \
    CONTINUE_PARSE(); \
} while(0)

#define ASSERT_COMPLETE() do { \
    ASSERT_EQ(parser.event, CAT_HTTP_PARSER_EVENT_MESSAGE_COMPLETE); \
    ASSERT_TRUE(cat_http_parser_is_completed(&parser)); \
} while(0)

static const cat_const_string_t multipart_req_body = cat_const_string(
    "--%s\r\n"
    "Content-Disposition: form-data; name=\"description\"\r\n"
    "\r\n"
    "some text\r\n"
    "--%s\r\n"
    "Content-Disposition: form-data; name=\"myFile\"; filename=\"foo.txt\"\r\n"
    "Content-Type: text/plain\r\n"
    "\r\n"
    "content of the uploaded file foo.txt\r\n"
    "--%s--"
);

#define ASSERT_MULTIPART_FLOW() do { \
    ASSERT_EVENT(MULTIPART_DATA_BEGIN); \
    ASSERT_DATA(MULTIPART_HEADER_FIELD, "Content-Disposition"); \
    ASSERT_DATA(MULTIPART_HEADER_VALUE, "form-data; name=\"description\""); \
    ASSERT_EVENT(MULTIPART_HEADERS_COMPLETE); \
    ASSERT_DATA(MULTIPART_BODY, "some text"); \
    ASSERT_EVENT(MULTIPART_DATA_END); \
    ASSERT_EVENT(MULTIPART_DATA_BEGIN); \
    ASSERT_DATA(MULTIPART_HEADER_FIELD, "Content-Disposition"); \
    ASSERT_DATA(MULTIPART_HEADER_VALUE, "form-data; name=\"myFile\"; filename=\"foo.txt\""); \
    ASSERT_DATA(MULTIPART_HEADER_FIELD, "Content-Type"); \
    ASSERT_DATA(MULTIPART_HEADER_VALUE, "text/plain"); \
    ASSERT_EVENT(MULTIPART_HEADERS_COMPLETE); \
    ASSERT_DATA(MULTIPART_BODY, "content of the uploaded file foo.txt"); \
    ASSERT_EVENT(MULTIPART_DATA_END); \
    ASSERT_COMPLETE(); \
} while(0)

/*
* multipart success tests with heads and boundaries above
*/
TEST(cat_http_parser, multipart)
{
    cat_http_parser_t parser;
    ASSERT_EQ(cat_http_parser_create(&parser), &parser);
    cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);

    char head_buf[8192];
    char body_buf[8192];

    for (int i = 0; i < CAT_ARRAY_SIZE(multipart_req_heads); i++) {
        for (int j = 0; j < CAT_ARRAY_SIZE(boundaries); j++) {
            const char *boundary = boundaries[j].literal;
            const char *boundary_real = boundaries[j].real;
            int body_len = snprintf(CAT_STRS(body_buf), multipart_req_body.data, boundary_real, boundary_real, boundary_real);
            int head_len = snprintf(CAT_STRS(head_buf), multipart_req_heads[i].data, body_len, boundary);
            memcpy(&head_buf[head_len], body_buf, body_len);
            head_buf[head_len + body_len] = '\0';

            // common success test
            const char *p = head_buf;
            const char *pe = &head_buf[head_len + body_len];
            CAT_LOG_DEBUG_V3(TEST_HTTP, "Parsing data:\n%.*s\n\n", head_len + body_len, head_buf);
            ASSERT_TRUE(cat_http_parser_execute(&parser, p, pe - p));
            while (pe > p && parser.event != CAT_HTTP_PARSER_EVENT_HEADERS_COMPLETE) {
                CONTINUE_PARSE();
            }
            // test only, this should be private!
            ASSERT_EQ(std::string(boundaries[j].real), std::string(parser.multipart.multipart_boundary + 2, parser.multipart.boundary_length - 2));
            CONTINUE_PARSE();
            ASSERT_TRUE((int) parser.event & CAT_HTTP_PARSER_EVENT_FLAG_MULTIPART);
            ASSERT_MULTIPART_FLOW();
            ASSERT_TRUE(cat_http_parser_is_completed(&parser));

            // headers only
            head_len = snprintf(CAT_STRS(head_buf), multipart_req_heads[i].data, 0, boundary);
            p = head_buf;
            pe = &head_buf[head_len];
            ASSERT_TRUE(cat_http_parser_execute(&parser, p, pe - p));
            while (pe > p && parser.event != CAT_HTTP_PARSER_EVENT_HEADERS_COMPLETE) {
                CONTINUE_PARSE();
            }
            // test only, this should be private!
            ASSERT_EQ(std::string(boundaries[j].real), std::string(parser.multipart.multipart_boundary + 2, parser.multipart.boundary_length - 2));
            CONTINUE_PARSE();
            ASSERT_TRUE(cat_http_parser_is_completed(&parser));
        }
        // use create to avoid res/req change
        cat_http_parser_create(&parser);
        cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);
    }
}

/*
* multipart and common http request at same parser
*/
TEST(cat_http_parser, multipart_after_common)
{
    cat_http_parser_t parser;
    ASSERT_EQ(cat_http_parser_create(&parser), &parser);
    cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);

    char mp_head_buf[8192];
    char plain_head_buf[8192];
    char body_buf[8192];
    const char *boundary = "cafebabe";
    int body_len = snprintf(CAT_STRS(body_buf), multipart_req_body.data, boundary, boundary, boundary);
    int mp_head_len = snprintf(CAT_STRS(mp_head_buf), multipart_req_heads[0].data, body_len, boundary);
    memcpy(&mp_head_buf[mp_head_len], body_buf, body_len);

    int plain_head_len = snprintf(CAT_STRS(plain_head_buf), common_head.data, body_len);
    memcpy(&plain_head_buf[plain_head_len], body_buf, body_len);

    const char *p, *pe;

    p = plain_head_buf;
    pe = &plain_head_buf[plain_head_len + body_len];
    CAT_LOG_DEBUG_V3(TEST_HTTP, "Parsing data:\n%.*s\n\n", (int)(plain_head_len + body_len), plain_head_buf);
    ASSERT_TRUE(cat_http_parser_execute(&parser, p, pe - p));
    while (pe > p && parser.event != CAT_HTTP_PARSER_EVENT_MESSAGE_COMPLETE) {
        CONTINUE_PARSE();
    }

    p = mp_head_buf;
    pe = &mp_head_buf[mp_head_len + body_len];
    CAT_LOG_DEBUG_V3(TEST_HTTP, "Parsing data:\n%.*s\n\n", (int)(mp_head_len + body_len), mp_head_buf);
    ASSERT_TRUE(cat_http_parser_execute(&parser, p, pe - p));
    while (pe > p && parser.event != CAT_HTTP_PARSER_EVENT_MESSAGE_COMPLETE) {
        CONTINUE_PARSE();
    }

    p = plain_head_buf;
    pe = &plain_head_buf[plain_head_len + body_len];
    CAT_LOG_DEBUG_V3(TEST_HTTP, "Parsing data:\n%.*s\n\n", (int)(plain_head_len + body_len), plain_head_buf);
    ASSERT_TRUE(cat_http_parser_execute(&parser, p, pe - p));
    while (pe > p && parser.event != CAT_HTTP_PARSER_EVENT_MESSAGE_COMPLETE) {
        CONTINUE_PARSE();
    }

    p = mp_head_buf;
    pe = &mp_head_buf[mp_head_len + body_len];
    CAT_LOG_DEBUG_V3(TEST_HTTP, "Parsing data:\n%.*s\n\n", (int)(mp_head_len + body_len), mp_head_buf);
    ASSERT_TRUE(cat_http_parser_execute(&parser, p, pe - p));
    while (pe > p && parser.event != CAT_HTTP_PARSER_EVENT_MESSAGE_COMPLETE) {
        CONTINUE_PARSE();
    }

}

TEST(cat_http_parser, multipart_content_length_preserves_the_next_message)
{
    const std::string body = "--boundary\r\nContent-Disposition: form-data; name=\"field\"\r\n\r\nvalue\r\n--boundary--\r\nepilogue";
    const std::string first = "POST /upload HTTP/1.1\r\nContent-Type: multipart/form-data; boundary=boundary\r\nContent-Length: " +
        std::to_string(body.size()) + "\r\n\r\n" + body;
    const std::string wire = first + "GET /next HTTP/1.1\r\nHost: example.test\r\n\r\n";

    for (size_t split = 1; split <= first.size(); split++) {
        cat_http_parser_t parser;
        cat_http_parser_create(&parser);
        cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);
        size_t offset = 0;
        size_t available = split;
        std::string value;
        size_t steps = 0;
        while (!cat_http_parser_is_completed(&parser)) {
            ASSERT_LT(steps++, wire.size() * 4);
            ASSERT_TRUE(cat_http_parser_execute(&parser, wire.data() + offset, available - offset));
            offset += cat_http_parser_get_parsed_length(&parser);
            ASSERT_LE(offset, first.size());
            if (cat_http_parser_get_event(&parser) == CAT_HTTP_PARSER_EVENT_MULTIPART_BODY) {
                value.append(cat_http_parser_get_data(&parser), cat_http_parser_get_data_length(&parser));
            }
            if (cat_http_parser_get_event(&parser) == CAT_HTTP_PARSER_EVENT_NONE) {
                ASSERT_LT(available, wire.size());
                available = wire.size();
            }
        }
        ASSERT_EQ(offset, first.size());
        ASSERT_EQ(value, "value");
        cat_http_parser_reset(&parser);
        cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);
        std::string uri;
        while (!cat_http_parser_is_completed(&parser)) {
            ASSERT_LT(steps++, wire.size() * 4);
            ASSERT_TRUE(cat_http_parser_execute(&parser, wire.data() + offset, wire.size() - offset));
            offset += cat_http_parser_get_parsed_length(&parser);
            if (cat_http_parser_get_event(&parser) == CAT_HTTP_PARSER_EVENT_URL) {
                uri.append(cat_http_parser_get_data(&parser), cat_http_parser_get_data_length(&parser));
            }
        }
        ASSERT_EQ(uri, "/next");
        ASSERT_EQ(offset, wire.size());
    }
}

/*
* multipart tests with only data callbacks
*/
TEST(cat_http_parser, multipart_only_data_cb)
{
    cat_http_parser_t parser;
    ASSERT_EQ(cat_http_parser_create(&parser), &parser);
    cat_http_parser_set_events(&parser,
        CAT_HTTP_PARSER_EVENT_MULTIPART_BODY |
        CAT_HTTP_PARSER_EVENT_MULTIPART_HEADER_FIELD |
        CAT_HTTP_PARSER_EVENT_MULTIPART_HEADER_VALUE
    );

    char head_buf[8192];
    char body_buf[8192];

    const char *boundary = boundaries[0].literal;
    int body_len = snprintf(CAT_STRS(body_buf), multipart_req_body.data, boundary, boundary, boundary);
    int head_len = snprintf(CAT_STRS(head_buf), multipart_req_heads[0].data, body_len, boundary);
    memcpy(&head_buf[head_len], body_buf, body_len);
    head_buf[head_len + body_len] = '\0';

    // common success test
    const char *p = head_buf;
    const char *pe = &head_buf[head_len + body_len];
    CAT_LOG_DEBUG_V3(TEST_HTTP, "Parsing data:\n%.*s\n\n", head_len + body_len, head_buf);
    ASSERT_TRUE(cat_http_parser_execute(&parser, p, pe - p));
    ASSERT_DATA(MULTIPART_HEADER_FIELD, "Content-Disposition");
    ASSERT_DATA(MULTIPART_HEADER_VALUE, "form-data; name=\"description\"");
    ASSERT_DATA(MULTIPART_BODY, "some text");
    ASSERT_DATA(MULTIPART_HEADER_FIELD, "Content-Disposition");
    ASSERT_DATA(MULTIPART_HEADER_VALUE, "form-data; name=\"myFile\"; filename=\"foo.txt\"");
    ASSERT_DATA(MULTIPART_HEADER_FIELD, "Content-Type");
    ASSERT_DATA(MULTIPART_HEADER_VALUE, "text/plain");
    ASSERT_DATA(MULTIPART_BODY, "content of the uploaded file foo.txt");
    ASSERT_COMPLETE();

}

// from firefox
static const cat_const_string_t multipart_req_body_multiline = cat_const_string(
    "-----------------------------6169044094038990135731635364\r\n"
    "Content-Disposition: form-data; name=\"Text\"\r\n"
    "\r\n"
    "foo bar\r\n"
    "-----------------------------6169044094038990135731635364\r\n"
    "Content-Disposition: form-data; name=\"Ceshi\"; filename=\"\"\r\n"
    "Content-Type: application/octet-stream\r\n"
    "\r\n"
    "cesh\ni2\r\n"
    "ceshi\r1\r\n"
    "ces\r\n"
    "--hi3\r\n"
    "-----------------------------6169044094038990135731635364\r\n"
    "Content-Disposition: form-data; name=\"Empty\"; filename=\"\"\r\n"
    "Content-Type: application/octet-stream\r\n"
    "\r\n"
    "\r\n"
    "-----------------------------6169044094038990135731635364--"
);

/*
* multipart tests with body above, it have empty body and multi-line body
*/
TEST(cat_http_parser, multipart_multiline_empty)
{
    cat_http_parser_t parser;
    ASSERT_EQ(cat_http_parser_create(&parser), &parser);
    cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);

    char head_buf[8192];

    const char *boundary = "---------------------------6169044094038990135731635364";
    int head_len = snprintf(CAT_STRS(head_buf), multipart_req_heads[0].data, multipart_req_body_multiline.length, boundary);
    memcpy(&head_buf[head_len], multipart_req_body_multiline.data, multipart_req_body_multiline.length);
    head_buf[head_len + multipart_req_body_multiline.length] = '\0';

    // multi line multipart contents
    const char *p = head_buf;
    const char *pe = &head_buf[head_len + multipart_req_body_multiline.length];
    CAT_LOG_DEBUG_V3(TEST_HTTP, "Parsing data:\n%.*s\n\n", (int)(head_len + multipart_req_body_multiline.length), head_buf);
    ASSERT_TRUE(cat_http_parser_execute(&parser, p, pe - p));
    while (pe > p && parser.event != CAT_HTTP_PARSER_EVENT_HEADERS_COMPLETE) {
        CONTINUE_PARSE();
    }
    // test only, this should be private!
    ASSERT_EQ(std::string(boundary), std::string(parser.multipart.multipart_boundary + 2, parser.multipart.boundary_length - 2));
    CONTINUE_PARSE();
    ASSERT_TRUE((int) parser.event & CAT_HTTP_PARSER_EVENT_FLAG_MULTIPART);
    ASSERT_EVENT(MULTIPART_DATA_BEGIN);
    ASSERT_DATA(MULTIPART_HEADER_FIELD, "Content-Disposition");
    ASSERT_DATA(MULTIPART_HEADER_VALUE, "form-data; name=\"Text\"");
    ASSERT_EVENT(MULTIPART_HEADERS_COMPLETE);
    ASSERT_DATA(MULTIPART_BODY, "foo bar");
    ASSERT_EVENT(MULTIPART_DATA_END);
    ASSERT_EVENT(MULTIPART_DATA_BEGIN);
    ASSERT_DATA(MULTIPART_HEADER_FIELD, "Content-Disposition");
    ASSERT_DATA(MULTIPART_HEADER_VALUE, "form-data; name=\"Ceshi\"; filename=\"\"");
    ASSERT_DATA(MULTIPART_HEADER_FIELD, "Content-Type");
    ASSERT_DATA(MULTIPART_HEADER_VALUE, "application/octet-stream");
    ASSERT_EVENT(MULTIPART_HEADERS_COMPLETE);
    ASSERT_DATA(MULTIPART_BODY, "cesh\ni2\r\n" "ceshi\r1\r\n" "ces\r\n--hi3");
    ASSERT_EVENT(MULTIPART_DATA_END);
    ASSERT_EVENT(MULTIPART_DATA_BEGIN);
    ASSERT_DATA(MULTIPART_HEADER_FIELD, "Content-Disposition");
    ASSERT_DATA(MULTIPART_HEADER_VALUE, "form-data; name=\"Empty\"; filename=\"\"");
    ASSERT_DATA(MULTIPART_HEADER_FIELD, "Content-Type");
    ASSERT_DATA(MULTIPART_HEADER_VALUE, "application/octet-stream");
    ASSERT_EVENT(MULTIPART_HEADERS_COMPLETE);
    ASSERT_DATA(MULTIPART_BODY, "");
    ASSERT_EVENT(MULTIPART_DATA_END);
    ASSERT_COMPLETE();
    return;
}

#define ITEM_EVENT(NAME) { CAT_HTTP_PARSER_EVENT_##NAME, { nullptr, 0 } },
#define ITEM_DATA(NAME, data) { CAT_HTTP_PARSER_EVENT_##NAME, cat_const_string(data) },

const struct {
    cat_http_parser_event_t event;
    cat_const_string_t data;
} multipart_stream_events[] = {
    ITEM_EVENT(MESSAGE_BEGIN)
    ITEM_DATA(URL, "/upload")
    ITEM_DATA(PROTOCOL, "HTTP")
    ITEM_DATA(HEADER_FIELD, "Host")
    ITEM_DATA(HEADER_VALUE, "www.foo.com")
    ITEM_DATA(HEADER_FIELD, "User-Agent")
    ITEM_DATA(HEADER_VALUE, "SomeBadBot/1")
    ITEM_DATA(HEADER_FIELD, "Accept")
    ITEM_DATA(HEADER_VALUE, "*/*")
    ITEM_DATA(HEADER_FIELD, "Content-Length")
    ITEM_DATA(HEADER_VALUE, "526")
    ITEM_DATA(HEADER_FIELD, "Content-Type")
    ITEM_DATA(HEADER_VALUE, "multipart/form; boundary=---------------------------6169044094038990135731635364")
    ITEM_EVENT(HEADERS_COMPLETE)
    ITEM_EVENT(MULTIPART_DATA_BEGIN)
    ITEM_DATA(MULTIPART_HEADER_FIELD, "Content-Disposition")
    ITEM_DATA(MULTIPART_HEADER_VALUE, "form-data; name=\"Text\"")
    ITEM_EVENT(MULTIPART_HEADERS_COMPLETE)
    ITEM_DATA(MULTIPART_BODY, "foo bar")
    ITEM_EVENT(MULTIPART_DATA_END)
    ITEM_EVENT(MULTIPART_DATA_BEGIN)
    ITEM_DATA(MULTIPART_HEADER_FIELD, "Content-Disposition")
    ITEM_DATA(MULTIPART_HEADER_VALUE, "form-data; name=\"Ceshi\"; filename=\"\"")
    ITEM_DATA(MULTIPART_HEADER_FIELD, "Content-Type")
    ITEM_DATA(MULTIPART_HEADER_VALUE, "application/octet-stream")
    ITEM_EVENT(MULTIPART_HEADERS_COMPLETE)
    ITEM_DATA(MULTIPART_BODY, "cesh\ni2\r\n" "ceshi\r1\r\n" "ces\r\n--hi3")
    ITEM_EVENT(MULTIPART_DATA_END)
    ITEM_EVENT(MULTIPART_DATA_BEGIN)
    ITEM_DATA(MULTIPART_HEADER_FIELD, "Content-Disposition")
    ITEM_DATA(MULTIPART_HEADER_VALUE, "form-data; name=\"Empty\"; filename=\"\"")
    ITEM_DATA(MULTIPART_HEADER_FIELD, "Content-Type")
    ITEM_DATA(MULTIPART_HEADER_VALUE, "application/octet-stream")
    ITEM_EVENT(MULTIPART_HEADERS_COMPLETE)
    ITEM_DATA(MULTIPART_BODY, "")
    ITEM_EVENT(MULTIPART_DATA_END)
    ITEM_EVENT(MESSAGE_COMPLETE)
};

/*
* subscript only one type of callback
*/
TEST(cat_http_parser, multipart_subscript_one)
{
    cat_http_parser_t parser;
    char head_buf[8192];

    for (int i = 0; i < CAT_ARRAY_SIZE(multipart_stream_events) - 1 /* ignore MESSAGE_COMPLETE */; i++) {
        cat_http_parser_event_t events = multipart_stream_events[i].event;
        ASSERT_EQ(cat_http_parser_create(&parser), &parser);
        cat_http_parser_set_events(&parser, (cat_http_parser_events_t)events);
        const char *boundary = "---------------------------6169044094038990135731635364";
        int head_len = snprintf(CAT_STRS(head_buf), multipart_req_heads[0].data, multipart_req_body_multiline.length, boundary);
        memcpy(head_buf + head_len, multipart_req_body_multiline.data, multipart_req_body_multiline.length);
        head_buf[head_len + multipart_req_body_multiline.length] = '\0';
        CAT_LOG_DEBUG_V3(TEST_HTTP, "Parsing data:\n%.*s\n\n", (int)(head_len + multipart_req_body_multiline.length), head_buf);
        const char *p = head_buf;
        const char *pe = &head_buf[head_len + multipart_req_body_multiline.length];
        for (int j = 0; j < CAT_ARRAY_SIZE(multipart_stream_events); j++) {
            if (multipart_stream_events[j].event != events) {
                continue;
            }
            CONTINUE_PARSE();
            ASSERT_EQ(std::string(cat_http_parser_get_event_name(&parser)), std::string(cat_http_parser_event_get_name(events)));
            //printf("ev %s\n",cat_http_parser_get_event_name(&parser));
            if ((int) events & CAT_HTTP_PARSER_EVENT_FLAG_DATA) {
                //printf("da %.*s\n",(int)parser.data_length,parser.data);
                ASSERT_EQ(std::string(parser.data, parser.data_length), std::string(multipart_stream_events[j].data.data));
            }
        }
        CONTINUE_PARSE();
        ASSERT_TRUE(cat_http_parser_is_completed(&parser));
    }
}

#ifdef CAT_HAVE_ASAN
extern "C" {
    void __asan_poison_memory_region(void const volatile *addr, size_t size);
    void __asan_unpoison_memory_region(void const volatile *addr, size_t size);
}
#endif

/*
* mock stream situation: whole request is splited at any place
*/
TEST(cat_http_parser, multipart_stream)
{
    cat_http_parser_t parser;
    DEFER({
        CAT_LOG_DEBUG(TEST_HTTP, "parser event is %s", cat_http_parser_event_get_name(parser.event));
    });
    ASSERT_EQ(cat_http_parser_create(&parser), &parser);
    cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);

#ifdef CAT_HAVE_ASAN
    char canary1[8192];
#endif
    char http_buf[8192];
#ifdef CAT_HAVE_ASAN
    char canary2[8192];
#endif
    char http_buf_2[8192+8192];

#ifdef CAT_HAVE_ASAN
    __asan_poison_memory_region(canary1, sizeof(canary1));
    __asan_poison_memory_region(canary2, sizeof(canary2));
    DEFER({
        __asan_unpoison_memory_region(canary1, sizeof(canary1));
        __asan_unpoison_memory_region(canary2, sizeof(canary2));
    });
#endif

    char assert_buf[8192];
    size_t assert_i = 0;
    size_t leftover = 0;

    const char *boundary = "---------------------------6169044094038990135731635364";
    int head_len = snprintf(CAT_STRS(http_buf), multipart_req_heads[0].data, multipart_req_body_multiline.length, boundary);
    memcpy(&http_buf[head_len], multipart_req_body_multiline.data, multipart_req_body_multiline.length);
    http_buf[head_len + multipart_req_body_multiline.length] = '\0';

#ifdef CAT_HAVE_ASAN
    __asan_poison_memory_region(&http_buf[head_len + multipart_req_body_multiline.length], sizeof(http_buf) - head_len - multipart_req_body_multiline.length);
    DEFER({
        __asan_unpoison_memory_region(&http_buf[head_len + multipart_req_body_multiline.length], sizeof(http_buf) - head_len - multipart_req_body_multiline.length);
    });
#endif

    // multi line multipart contents
    const char *p;
    const char *pe;

    for (
        size_t slice_a_len = 1;
        slice_a_len < head_len + multipart_req_body_multiline.length;
        slice_a_len++
    ) {
        DEFER({
            CAT_LOG_DEBUG_V2(TEST_HTTP, "slice size %zu", slice_a_len);
        });
        int state = 0;
        p = http_buf;
        pe = http_buf + slice_a_len;

        for (int slice = 0; slice < 2; slice++) {
            CAT_LOG_DEBUG_V3(TEST_HTTP, "Parsing data slice %d:\n%.*s\n", slice, (int)(pe - p), p);

            while (state < CAT_ARRAY_SIZE(multipart_stream_events)) {
                cat_bool_t data_done = cat_false;
                size_t size_to_parse = pe - p;
                ASSERT_TRUE(cat_http_parser_execute(&parser, p, size_to_parse));
                //printf("parsed %zu, requested %zu\n", cat_http_parser_get_parsed_length(&parser), size_to_parse);
                ASSERT_LE(cat_http_parser_get_parsed_length(&parser), size_to_parse);
                p += cat_http_parser_get_parsed_length(&parser);
                if (parser.event == CAT_HTTP_PARSER_EVENT_NONE) {
                    // if no events happened
                    // this slice is end, break current routine
                    leftover = size_to_parse - cat_http_parser_get_parsed_length(&parser);
                    ASSERT_EQ(slice, 0);
                    break;
                }
                cat_http_parser_event_t expected_event = multipart_stream_events[state].event;
                const char *expected_data = multipart_stream_events[state].data.data;
                size_t expected_size = multipart_stream_events[state].data.length;
                DEFER({
                    CAT_LOG_DEBUG_V3(TEST_HTTP, "Expected %s: \"%.*s\"", cat_http_parser_event_get_name(expected_event), (int)expected_size, expected_data);
                });
                if (parser.event != expected_event) {
                    // maybe last data callback with zero size
                    ASSERT_GT(state, 0);
                    ASSERT_EQ(parser.event, multipart_stream_events[state-1].event);
                    ASSERT_EQ(parser.data_length, 0);
                    continue;
                }
                if ((int) expected_event & CAT_HTTP_PARSER_EVENT_FLAG_DATA) {
                    ASSERT_NE(expected_data, nullptr);
                    memcpy(&assert_buf[assert_i], parser.data, parser.data_length);
                    assert_i += parser.data_length;
                    ASSERT_LE(assert_i, expected_size);
                    //printf("ca %zu, ex %zu\n", assert_i, expected_size);
                    if (assert_i == expected_size) {
                        ASSERT_EQ(std::string(expected_data, expected_size), std::string(assert_buf, assert_i));
                        assert_i = 0;
                        data_done = cat_true;
                    }
                } else {
                    ASSERT_EQ(expected_data, nullptr);
                    data_done = cat_true;
                }
                if (parser.event == CAT_HTTP_PARSER_EVENT_HEADERS_COMPLETE) {
                    // test only, this should be private!
                    ASSERT_EQ(std::string(boundary), std::string(parser.multipart.multipart_boundary + 2, parser.multipart.boundary_length - 2));
                }
                if (data_done) {
                    //printf("NEXT STATE1\n");
                    state++;
                }
                if (p == pe) {
                    // if all requested is parsed
                    // this slice is end, break current routine
                    leftover = 0;
                    ASSERT_TRUE(slice == 0 || parser.event == CAT_HTTP_PARSER_EVENT_MESSAGE_COMPLETE);

                    break;
                }
            }

            if (slice == 1) {
                // all slices done
                break;
            }

            // swap slice
            memcpy(http_buf_2, http_buf + slice_a_len - leftover, head_len + multipart_req_body_multiline.length - slice_a_len + leftover);
            p = http_buf_2;
            pe = http_buf_2 + head_len + multipart_req_body_multiline.length - slice_a_len + leftover;
        }
        ASSERT_TRUE(cat_http_parser_is_completed(&parser));
    }
}

/*
* mock stream situation: whole request is splited at any place, only subscript one event
*/
TEST(cat_http_parser, multipart_stream_subscript_one)
{
    cat_http_parser_t parser;
    DEFER({
        CAT_LOG_DEBUG(TEST_HTTP, "parser event is %s", cat_http_parser_event_get_name(parser.event));
    });
    ASSERT_EQ(cat_http_parser_create(&parser), &parser);

#ifdef CAT_HAVE_ASAN
    char canary1[8192];
#endif
    char http_buf[8192];
#ifdef CAT_HAVE_ASAN
    char canary2[8192];
#endif
    char http_buf_2[8192 + 8192];

#ifdef CAT_HAVE_ASAN
    __asan_poison_memory_region(canary1, sizeof(canary1));
    __asan_poison_memory_region(canary2, sizeof(canary2));
    DEFER({
        __asan_unpoison_memory_region(canary1, sizeof(canary1));
        __asan_unpoison_memory_region(canary2, sizeof(canary2));
    });
#endif

    char assert_buf[8192];
    size_t assert_i = 0;
    size_t leftover = 0;

    const char *boundary = "---------------------------6169044094038990135731635364";
    int head_len = snprintf(CAT_STRS(http_buf), multipart_req_heads[0].data, multipart_req_body_multiline.length, boundary);
    memcpy(&http_buf[head_len], multipart_req_body_multiline.data, multipart_req_body_multiline.length);
    http_buf[head_len + multipart_req_body_multiline.length] = '\0';

#ifdef CAT_HAVE_ASAN
    __asan_poison_memory_region(&http_buf[head_len + multipart_req_body_multiline.length], sizeof(http_buf) - head_len - multipart_req_body_multiline.length);
    DEFER({
        __asan_unpoison_memory_region(&http_buf[head_len + multipart_req_body_multiline.length], sizeof(http_buf) - head_len - multipart_req_body_multiline.length);
    });
#endif

    // multi line multipart contents
    const char *p;
    const char *pe;

    for (int i = 0; i < CAT_ARRAY_SIZE(multipart_stream_events) - 1 /* ignore MESSAGE_COMPLETE */; i++) {
        cat_http_parser_events_t events = (cat_http_parser_events_t) multipart_stream_events[i].event;
        cat_http_parser_set_events(&parser, events);

        for (
            size_t slice_a_len = 1;
            slice_a_len < head_len + multipart_req_body_multiline.length;
            slice_a_len++
        ) {
            DEFER({
                CAT_LOG_DEBUG_V2(TEST_HTTP, "slice size %zu", slice_a_len);
            });
            int state = 0;
            p = http_buf;
            pe = http_buf + slice_a_len;

            for (int slice = 0; slice < 2; slice++) {
                CAT_LOG_DEBUG_WITH_LEVEL(TEST_HTTP, 10, "Parsing data slice %d:\n%.*s\n", slice, (int)(pe - p), p);
                while (state < (int) CAT_ARRAY_SIZE(multipart_stream_events)) {
                    cat_bool_t data_done = cat_false;
                    size_t size_to_parse = pe - p;
                    ASSERT_TRUE(cat_http_parser_execute(&parser, p, size_to_parse));
                    ASSERT_LE(cat_http_parser_get_parsed_length(&parser), size_to_parse);
                    p += cat_http_parser_get_parsed_length(&parser);
                    if (parser.event == CAT_HTTP_PARSER_EVENT_NONE || pe == p) {
                        // if no events happened
                        // this slice is end, break current routine
                        leftover = size_to_parse - cat_http_parser_get_parsed_length(&parser);
                        break;
                    }
                    cat_http_parser_event_t expected_event = multipart_stream_events[state].event;
                    const char *expected_data = multipart_stream_events[state].data.data;
                    size_t expected_size = multipart_stream_events[state].data.length;
                    CAT_LOG_DEBUG_V3(TEST_HTTP, "Expected %s: \"%.*s\"", cat_http_parser_event_get_name(expected_event), (int) expected_size, expected_data);
                    if (parser.event != expected_event) {
                        // maybe last data callback with zero size
                        // or requested done without this event
                        continue;
                    }
                    if ((int) expected_event & CAT_HTTP_PARSER_EVENT_FLAG_DATA) {
                        ASSERT_NE(expected_data, nullptr);
                        memcpy(&assert_buf[assert_i], parser.data, parser.data_length);
                        assert_i += parser.data_length;
                        ASSERT_LE(assert_i, expected_size);
                        if (assert_i == expected_size) {
                            ASSERT_EQ(std::string(expected_data, expected_size), std::string(assert_buf, assert_i));
                            assert_i = 0;
                            data_done = cat_true;
                        }
                    } else {
                        ASSERT_EQ(expected_data, nullptr);
                        data_done = cat_true;
                    }
                    if (parser.event == CAT_HTTP_PARSER_EVENT_HEADERS_COMPLETE) {
                        // test only, this should be private!
                        ASSERT_EQ(std::string(boundary), std::string(parser.multipart.multipart_boundary + 2, parser.multipart.boundary_length - 2));
                    }
                    if (data_done) {
                        int _state = state;
                        while ((++state) < CAT_ARRAY_SIZE(multipart_stream_events) && (cat_http_parser_events_t)multipart_stream_events[state].event != events);
                        if (state == CAT_ARRAY_SIZE(multipart_stream_events) && slice == 0) {
                            state = _state;
                        }
                    }
                    if (p == pe) {
                        // if all requested is parsed
                        // this slice is end, break current routine
                        leftover = 0;
                        ASSERT_TRUE(slice == 0 || parser.event == CAT_HTTP_PARSER_EVENT_MESSAGE_COMPLETE);
                        break;
                    }
                }

                if (slice == 1) {
                    // all slices done
                    break;
                }

                // swap slice
                memcpy(http_buf_2, http_buf + slice_a_len - leftover, head_len + multipart_req_body_multiline.length - slice_a_len + leftover);
                p = http_buf_2;
                pe = http_buf_2 + head_len + multipart_req_body_multiline.length - slice_a_len + leftover;
            }
            ASSERT_TRUE(cat_http_parser_is_completed(&parser));
        }
    }
}

/*
* bad boundaries tests
*/
TEST(cat_http_parser, multipart_bad_boundaries)
{
    cat_http_parser_t parser;
    ASSERT_EQ(cat_http_parser_create(&parser), &parser);
    cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);

    char head_buf[8192];
    char body_buf[8192];
    // bad boundaries
    for (int i = 0; i < CAT_ARRAY_SIZE(multipart_req_heads); i++) {
        for (int j = 0; j < CAT_ARRAY_SIZE(boundaries_bad); j++) {
            const char *boundary = boundaries_bad[j];
            // the special two heads make boundaries ends with space being legal
            if (i >= CAT_ARRAY_SIZE(multipart_req_heads) - 2) {
                // if boundary is end with space
                if (
                    strlen(boundary) > 0 && (
                        boundary[strlen(boundary) - 1] == ' ' ||
                        boundary[strlen(boundary) - 1] == '\t'
                    )
                ) {
                    // this is legal
                    continue;
                }
            }
            int body_len = snprintf(CAT_STRS(body_buf), multipart_req_body.data, boundary, boundary, boundary);
            int head_len = snprintf(CAT_STRS(head_buf), multipart_req_heads[i].data, body_len, boundary);
            memcpy(&head_buf[head_len], body_buf, body_len);
            head_buf[head_len + body_len] = '\0';
            CAT_LOG_DEBUG_V3(TEST_HTTP, "Parsing data:\n%.*s\n\n", head_len + body_len, head_buf);
            const char *p = head_buf;
            const char *pe = &head_buf[head_len + body_len];
            while (!cat_http_parser_is_completed(&parser)) {
                if (!cat_http_parser_execute(&parser, p, pe - p)) {
                    CAT_LOG_DEBUG(TEST_HTTP, "Parsing failed with: %d: %s", cat_get_last_error_code(), cat_get_last_error_message());
                    FAIL();
                    break;
                }
                p = cat_http_parser_get_current_pos(&parser);
                ASSERT_EQ(parser.event & (cat_http_parser_event_t)CAT_HTTP_PARSER_EVENT_FLAG_MULTIPART, 0);
            }
            ASSERT_TRUE(cat_http_parser_is_completed(&parser));
            // use create to avoid res/req change
            cat_http_parser_create(&parser);
            cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);
        }
    }
}

/*
* bad heads tests
*/
TEST(cat_http_parser, multipart_bad_heads)
{
    cat_http_parser_t parser;
    ASSERT_EQ(cat_http_parser_create(&parser), &parser);
    cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);

    char head_buf[8192];
    char body_buf[8192];
    // bad heads
    for (int i = 0; i < CAT_ARRAY_SIZE(multipart_req_heads_bad); i++) {
        for (int j = 0; j < CAT_ARRAY_SIZE(boundaries); j++) {
            const char *boundary = boundaries[j].literal;
            const char *boundary_real = boundaries[j].real;
            int body_len = snprintf(CAT_STRS(body_buf), multipart_req_body.data, boundary_real, boundary_real, boundary_real);
            int head_len = snprintf(CAT_STRS(head_buf), multipart_req_heads_bad[i].data, body_len, boundary);
            memcpy(&head_buf[head_len], body_buf, body_len);
            head_buf[head_len + body_len] = '\0';
            CAT_LOG_DEBUG_V3(TEST_HTTP, "Parsing data:\n%.*s\n\n", head_len + body_len, head_buf);
            const char *p = head_buf;
            const char *pe = &head_buf[head_len + body_len];
            while (!cat_http_parser_is_completed(&parser)) {
                if (!cat_http_parser_execute(&parser, p, pe - p)) {
                    CAT_LOG_DEBUG(TEST_HTTP, "Parsing failed with: %d: %s", cat_get_last_error_code(), cat_get_last_error_message());
                    FAIL();
                    break;
                }
                p = cat_http_parser_get_current_pos(&parser);
                ASSERT_EQ(parser.event & (cat_http_parser_event_t)CAT_HTTP_PARSER_EVENT_FLAG_MULTIPART, 0);
            }
            // use create to avoid res/req change
            cat_http_parser_create(&parser);
            cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);
        }
    }
}

/*
* A multipart body over Transfer-Encoding: chunked cannot be handled by the
* Content-Length based multipart path, and must be rejected on headers complete
*/
TEST(cat_http_parser, chunked_multipart_request_is_rejected)
{
    const std::string headers =
        "POST /upload HTTP/1.1\r\n"
        "Host: x\r\n"
        "Content-Type: multipart/form-data; boundary=form\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n";
    const std::string wire = headers + "5\r\nhello\r\n0\r\n\r\n";

    // no feed boundary may reach the multipart body solve path
    for (size_t input_size : {size_t(1), size_t(7), wire.size()}) {
        SCOPED_TRACE(input_size);
        cat_http_parser_t parser;
        ASSERT_EQ(cat_http_parser_create(&parser), &parser);
        cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);
        size_t offset = 0, iterations = 0;
        size_t available = (std::min)(input_size, wire.size());
        bool rejected = false;
        while (offset < wire.size()) {
            ASSERT_LT(iterations++, wire.size() * 4);
            const size_t length = available - offset;
            const std::string input = wire.substr(offset, length);
            if (!cat_http_parser_execute(&parser, input.data(), input.size())) {
                rejected = true;
                break;
            }
            const cat_http_parser_event_t event = cat_http_parser_get_event(&parser);
            ASSERT_EQ(event & (cat_http_parser_event_t) CAT_HTTP_PARSER_EVENT_FLAG_MULTIPART, 0);
            ASSERT_NE(event, CAT_HTTP_PARSER_EVENT_BODY);
            const size_t parsed = cat_http_parser_get_parsed_length(&parser);
            ASSERT_LE(parsed, length);
            offset += parsed;
            available = (std::min)(wire.size(), (std::max)(available, offset) + input_size);
        }
        ASSERT_TRUE(rejected);
        ASSERT_EQ(cat_get_last_error_code(), CAT_EHP_MULTIPART);
        ASSERT_NE(std::string(cat_get_last_error_message()).find("chunked"), std::string::npos);
        ASSERT_FALSE(cat_http_parser_is_completed(&parser));
    }

    // the combination is known on headers complete, so reject it before any
    // chunk or body event is reported
    {
        cat_http_parser_t parser;
        ASSERT_EQ(cat_http_parser_create(&parser), &parser);
        cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);
        size_t offset = 0, iterations = 0;
        bool rejected = false;
        while (offset < headers.size()) {
            ASSERT_LT(iterations++, 16);
            if (!cat_http_parser_execute(&parser, headers.data() + offset, headers.size() - offset)) {
                rejected = true;
                break;
            }
            const cat_http_parser_event_t event = cat_http_parser_get_event(&parser);
            ASSERT_EQ(event & (cat_http_parser_event_t) CAT_HTTP_PARSER_EVENT_FLAG_MULTIPART, 0);
            ASSERT_NE(event, CAT_HTTP_PARSER_EVENT_BODY);
            offset += cat_http_parser_get_parsed_length(&parser);
            ASSERT_LE(offset, headers.size());
        }
        ASSERT_TRUE(rejected);
        ASSERT_EQ(cat_get_last_error_code(), CAT_EHP_MULTIPART);
        ASSERT_NE(std::string(cat_get_last_error_message()).find("chunked"), std::string::npos);
        // the parser must not expose a multipart boundary for the rejected message
        ASSERT_FALSE(cat_http_parser_is_multipart(&parser));
        ASSERT_FALSE(cat_http_parser_is_completed(&parser));
    }
}

/*
* multipart event subscription must not depend on the media type parser state
* left by a previous message
*/
TEST(cat_http_parser, multipart_events_without_content_type)
{
    const char request[] = "GET / HTTP/1.1\r\nHost: x\r\n\r\n";

    cat_http_parser_t parser;
    // poison the storage to expose reads of uninitialised parser fields
    memset(&parser, 0xee, sizeof(parser));
    ASSERT_EQ(cat_http_parser_create(&parser), &parser);
    // 1 is mt_start, the entry state of the content-type value parser
    ASSERT_EQ(parser.header_value_parser_state, 1);
    cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);

    size_t offset = 0, iterations = 0;
    while (!cat_http_parser_is_completed(&parser)) {
        ASSERT_LT(iterations++, 16);
        ASSERT_TRUE(cat_http_parser_execute(&parser, request + offset, CAT_STRLEN(request) - offset));
        ASSERT_EQ(cat_http_parser_get_event(&parser) & (cat_http_parser_event_t) CAT_HTTP_PARSER_EVENT_FLAG_MULTIPART, 0);
        ASSERT_FALSE(cat_http_parser_is_multipart(&parser));
        offset += cat_http_parser_get_parsed_length(&parser);
        ASSERT_LE(offset, CAT_STRLEN(request));
    }
    ASSERT_EQ(offset, CAT_STRLEN(request));
    ASSERT_EQ(cat_http_parser_get_method(&parser), CAT_HTTP_METHOD_GET);

    // reset must re-initialise the state like a fresh parser
    cat_http_parser_reset(&parser);
    ASSERT_EQ(parser.header_value_parser_state, 1);
    cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);
    offset = 0;
    iterations = 0;
    while (!cat_http_parser_is_completed(&parser)) {
        ASSERT_LT(iterations++, 16);
        ASSERT_TRUE(cat_http_parser_execute(&parser, request + offset, CAT_STRLEN(request) - offset));
        ASSERT_EQ(cat_http_parser_get_event(&parser) & (cat_http_parser_event_t) CAT_HTTP_PARSER_EVENT_FLAG_MULTIPART, 0);
        ASSERT_FALSE(cat_http_parser_is_multipart(&parser));
        offset += cat_http_parser_get_parsed_length(&parser);
        ASSERT_LE(offset, CAT_STRLEN(request));
    }
    ASSERT_EQ(offset, CAT_STRLEN(request));
    ASSERT_FALSE(cat_http_parser_is_multipart(&parser));
}

/*
* a normal Content-Length multipart request is still parsed as multipart
*/
/* Drive the parser to the first headers-complete pause. */
static cat_bool_t cat_test_http_run_to_headers_complete(cat_http_parser_t *parser, const char *data, size_t length)
{
    size_t offset = 0;

    for (int i = 0; i < 1000 && offset <= length; i++) {
        if (!cat_http_parser_execute(parser, data + offset, length - offset)) {
            return cat_false;
        }
        offset += cat_http_parser_get_parsed_length(parser);
        if (cat_http_parser_get_event(parser) == CAT_HTTP_PARSER_EVENT_HEADERS_COMPLETE ||
            cat_http_parser_is_completed(parser)) {
            return cat_true;
        }
    }
    return cat_false;
}

/* Drive the parser until it completes, fails, or stops making progress. */
static cat_bool_t cat_test_http_run_until_done(cat_http_parser_t *parser, const char *data, size_t length)
{
    size_t offset = 0;

    for (int i = 0; i < 10000 && offset <= length; i++) {
        if (!cat_http_parser_execute(parser, data + offset, length - offset)) {
            return cat_false;
        }
        size_t parsed = cat_http_parser_get_parsed_length(parser);
        offset += parsed;
        if (cat_http_parser_is_completed(parser)) {
            return cat_true;
        }
        if (parsed == 0) {
            break;
        }
    }
    return cat_true;
}

/* RFC 2046 limits a quoted boundary to bchars. A parser that drops the bytes it
 * does not know turns "abc@def" into "abcdef" and then matches a body the sender
 * framed for a different boundary. */
TEST(cat_http_parser, a_non_bchar_in_a_quoted_boundary_is_refused)
{
    static const char quoted[] =
        "POST / HTTP/1.1\r\n"
        "Content-Type: multipart/form-data; boundary=\"abc@def\"\r\n"
        "\r\n";
    static const char valid[] =
        "POST / HTTP/1.1\r\n"
        "Content-Type: multipart/form-data; boundary=\"abc:def\"\r\n"
        "\r\n";

    {
        cat_http_parser_t parser;
        ASSERT_EQ(cat_http_parser_create(&parser), &parser);
        cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);
        ASSERT_TRUE(cat_test_http_run_to_headers_complete(&parser, quoted, sizeof(quoted) - 1));
        ASSERT_FALSE(cat_http_parser_is_multipart(&parser)) <<
            "a quoted boundary with a byte outside bchars must be refused";
    }
    {
        cat_http_parser_t parser;
        ASSERT_EQ(cat_http_parser_create(&parser), &parser);
        cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);
        ASSERT_TRUE(cat_test_http_run_to_headers_complete(&parser, valid, sizeof(valid) - 1));
        ASSERT_TRUE(cat_http_parser_is_multipart(&parser)) <<
            "a quoted boundary of bchars must still be accepted";
    }
}

/* A header with an empty value has no value callback, so the next field must
 * start its own name accumulator. Splitting "content-type" across two field
 * names used to enable the multipart path without a content-type header. */
TEST(cat_http_parser, an_empty_header_value_does_not_spoof_content_type)
{
    static const char spoof[] =
        "POST / HTTP/1.1\r\n"
        "c:\r\n"
        "ontent-type: multipart/form-data; boundary=x\r\n"
        "\r\n";
    static const char normal[] =
        "POST / HTTP/1.1\r\n"
        "X-Empty:\r\n"
        "Content-Type: multipart/form-data; boundary=x\r\n"
        "\r\n";

    {
        cat_http_parser_t parser;
        ASSERT_EQ(cat_http_parser_create(&parser), &parser);
        cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);
        ASSERT_TRUE(cat_test_http_run_to_headers_complete(&parser, spoof, sizeof(spoof) - 1));
        ASSERT_EQ(cat_http_parser_get_event(&parser), CAT_HTTP_PARSER_EVENT_HEADERS_COMPLETE);
        ASSERT_FALSE(cat_http_parser_is_multipart(&parser)) <<
            "a split field name must not become a content-type header";
    }
    {
        cat_http_parser_t parser;
        ASSERT_EQ(cat_http_parser_create(&parser), &parser);
        cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);
        ASSERT_TRUE(cat_test_http_run_to_headers_complete(&parser, normal, sizeof(normal) - 1));
        ASSERT_EQ(cat_http_parser_get_event(&parser), CAT_HTTP_PARSER_EVENT_HEADERS_COMPLETE);
        ASSERT_TRUE(cat_http_parser_is_multipart(&parser)) <<
            "a real content-type after an empty-valued header must still be found";
    }
}

/* The declared body ends without the closing boundary. The parser must report an
 * error instead of returning success and consuming nothing forever. */
TEST(cat_http_parser, a_truncated_multipart_body_reports_an_error)
{
    static const char request[] =
        "POST / HTTP/1.1\r\n"
        "Content-Type: multipart/form-data; boundary=x\r\n"
        "Content-Length: 18\r\n"
        "\r\n"
        "--x\r\nA: b\r\n\r\nvalue";
    cat_http_parser_t parser;
    ASSERT_EQ(cat_http_parser_create(&parser), &parser);
    cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENT_MULTIPART_BODY);
    ASSERT_FALSE(cat_test_http_run_until_done(&parser, request, sizeof(request) - 1));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EHP_MULTIPART);
}

/* Values that a caller may read before the first execute. */
TEST(cat_http_parser, getters_are_initialized_for_a_new_parser)
{
    cat_http_parser_t parser;
    ASSERT_EQ(cat_http_parser_create(&parser), &parser);
    ASSERT_EQ(cat_http_parser_get_previous_event(&parser), CAT_HTTP_PARSER_EVENT_NONE);
    ASSERT_STREQ(cat_http_parser_get_previous_event_name(&parser), "NONE");
    ASSERT_STREQ(cat_http_parser_event_get_name((cat_http_parser_event_t) CAT_HTTP_PARSER_EVENTS_ALL),
        "UNKNOWN");
}

/* The multipart body path is Content-Length framed for responses as well. */
TEST(cat_http_parser, a_chunked_multipart_response_is_rejected)
{
    static const char response[] =
        "HTTP/1.1 200 OK\r\n"
        "Transfer-Encoding: chunked\r\n"
        "Content-Type: multipart/form-data; boundary=x\r\n"
        "\r\n"
        "5\r\nhello\r\n0\r\n\r\n";
    cat_http_parser_t parser;
    ASSERT_EQ(cat_http_parser_create(&parser), &parser);
    cat_http_parser_set_type(&parser, CAT_HTTP_PARSER_TYPE_RESPONSE);
    cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENT_MULTIPART_BODY);
    ASSERT_FALSE(cat_http_parser_execute(&parser, response, sizeof(response) - 1));
    ASSERT_EQ(cat_get_last_error_code(), CAT_EHP_MULTIPART);
}

TEST(cat_http_parser, multipart_content_length_request_is_supported)
{
    const std::string body =
        "--form\r\n"
        "Content-Disposition: form-data; name=\"field\"\r\n"
        "\r\n"
        "value\r\n"
        "--form--";
    const std::string request =
        "POST /upload HTTP/1.1\r\n"
        "Host: x\r\n"
        "Content-Type: multipart/form-data; boundary=form\r\n"
        "Content-Length: " + std::to_string(body.size()) + "\r\n"
        "\r\n" + body;

    for (size_t input_size : {size_t(1), size_t(7), request.size()}) {
        SCOPED_TRACE(input_size);
        cat_http_parser_t parser;
        ASSERT_EQ(cat_http_parser_create(&parser), &parser);
        cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENTS_ALL);
        size_t offset = 0, iterations = 0;
        size_t available = (std::min)(input_size, request.size());
        std::string value;
        bool multipart = false;
        while (!cat_http_parser_is_completed(&parser)) {
            ASSERT_LT(iterations++, request.size() * 10);
            const size_t length = available - offset;
            const std::string input = request.substr(offset, length);
            ASSERT_TRUE(cat_http_parser_execute(&parser, input.data(), input.size()));
            const cat_http_parser_event_t event = cat_http_parser_get_event(&parser);
            if (event == CAT_HTTP_PARSER_EVENT_HEADERS_COMPLETE) {
                multipart = cat_http_parser_is_multipart(&parser);
            } else if (event == CAT_HTTP_PARSER_EVENT_MULTIPART_BODY) {
                value.append(cat_http_parser_get_data(&parser), cat_http_parser_get_data_length(&parser));
            }
            const size_t parsed = cat_http_parser_get_parsed_length(&parser);
            ASSERT_LE(parsed, length);
            offset += parsed;
            ASSERT_LE(offset, request.size());
            available = (std::min)(request.size(), (std::max)(available, offset) + input_size);
        }
        ASSERT_TRUE(multipart);
        ASSERT_TRUE(cat_http_parser_is_completed(&parser));
        ASSERT_EQ(value, "value");
    }
}

TEST(cat_http_parser, clears_stale_data_on_non_data_event_error_and_finish)
{
    cat_http_parser_t parser;

    // 1. Non-data event after a data event clears data and data_length
    const std::string req = "GET /ok HTTP/1.1\r\nHost: x\r\n\r\n";
    ASSERT_EQ(cat_http_parser_create(&parser), &parser);
    cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENT_URL | CAT_HTTP_PARSER_EVENT_HEADERS_COMPLETE);
    size_t offset = 0;
    ASSERT_TRUE(cat_http_parser_execute(&parser, req.data(), req.size()));
    ASSERT_EQ(cat_http_parser_get_event(&parser), CAT_HTTP_PARSER_EVENT_URL);
    ASSERT_NE(cat_http_parser_get_data(&parser), nullptr);
    ASSERT_GT(cat_http_parser_get_data_length(&parser), 0U);
    offset += cat_http_parser_get_parsed_length(&parser);
    ASSERT_TRUE(cat_http_parser_execute(&parser, req.data() + offset, req.size() - offset));
    ASSERT_EQ(cat_http_parser_get_event(&parser), CAT_HTTP_PARSER_EVENT_HEADERS_COMPLETE);
    ASSERT_EQ(cat_http_parser_get_data(&parser), nullptr);
    ASSERT_EQ(cat_http_parser_get_data_length(&parser), 0U);

    // 2a. Failed execute without firing any callback clears stale URL event and data
    const std::string partial = "GET /ok HTTP/1.1\r\n";
    ASSERT_EQ(cat_http_parser_create(&parser), &parser);
    cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENT_URL);
    ASSERT_TRUE(cat_http_parser_execute(&parser, partial.data(), partial.size()));
    ASSERT_EQ(cat_http_parser_get_event(&parser), CAT_HTTP_PARSER_EVENT_URL);
    ASSERT_NE(cat_http_parser_get_data(&parser), nullptr);
    const std::string bad_immediate = "BAD/1.1\r\n";
    ASSERT_FALSE(cat_http_parser_execute(&parser, bad_immediate.data(), bad_immediate.size()));
    ASSERT_EQ(cat_http_parser_get_event(&parser), CAT_HTTP_PARSER_EVENT_NONE);
    ASSERT_EQ(cat_http_parser_get_data(&parser), nullptr);
    ASSERT_EQ(cat_http_parser_get_data_length(&parser), 0U);

    // 2b. Failed execute after an unsubscribed intermediate callback (on_protocol) clears event and data
    ASSERT_EQ(cat_http_parser_create(&parser), &parser);
    cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENT_URL);
    ASSERT_TRUE(cat_http_parser_execute(&parser, partial.data(), partial.size()));
    ASSERT_EQ(cat_http_parser_get_event(&parser), CAT_HTTP_PARSER_EVENT_URL);
    const std::string bad_proto = "Invalid Header Without Colon\r\n\r\n";
    ASSERT_FALSE(cat_http_parser_execute(&parser, bad_proto.data(), bad_proto.size()));
    ASSERT_EQ(cat_http_parser_get_event(&parser), CAT_HTTP_PARSER_EVENT_NONE);
    ASSERT_EQ(cat_http_parser_get_data(&parser), nullptr);
    ASSERT_EQ(cat_http_parser_get_data_length(&parser), 0U);

    // 3. finish() clears event, data, data_length, and parsed_length and saves previous_event
    const std::string resp = "HTTP/1.1 200 OK\r\n\r\nhi";
    ASSERT_EQ(cat_http_parser_create(&parser), &parser);
    cat_http_parser_set_type(&parser, CAT_HTTP_PARSER_TYPE_RESPONSE);
    cat_http_parser_set_events(&parser, CAT_HTTP_PARSER_EVENT_BODY | CAT_HTTP_PARSER_EVENT_MESSAGE_COMPLETE);
    ASSERT_TRUE(cat_http_parser_execute(&parser, resp.data(), resp.size()));
    ASSERT_EQ(cat_http_parser_get_event(&parser), CAT_HTTP_PARSER_EVENT_BODY);
    ASSERT_EQ(cat_http_parser_get_data_length(&parser), 2U);
    ASSERT_GT(cat_http_parser_get_parsed_length(&parser), 0U);
    ASSERT_TRUE(cat_http_parser_finish(&parser));
    ASSERT_EQ(cat_http_parser_get_previous_event(&parser), CAT_HTTP_PARSER_EVENT_BODY);
    ASSERT_EQ(cat_http_parser_get_event(&parser), CAT_HTTP_PARSER_EVENT_MESSAGE_COMPLETE);
    ASSERT_EQ(cat_http_parser_get_data(&parser), nullptr);
    ASSERT_EQ(cat_http_parser_get_data_length(&parser), 0U);
    ASSERT_EQ(cat_http_parser_get_parsed_length(&parser), 0U);
}
