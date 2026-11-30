/* The JSON reader (game/src/json.c). */
#include <stdlib.h>

#include "json.h"
#include "test.h"
#include "tests.h"

static char err[160];

static Json *parse(const char *text) {
    err[0] = 0;
    return json_parse(text, strlen(text), err, sizeof err);
}

/* Parsing fails, with an error mentioning `msg`. */
static void check_error(const char *text, const char *msg, const char *file, int line) {
    Json *j = parse(text);
    if (j) {
        t_fail(file, line, "parsing %s should fail", text);
        json_free(j);
        return;
    }
    if (!strstr(err, msg)) t_fail(file, line, "parsing %s: error \"%s\" should contain \"%s\"", text, err, msg);
}
#define CHECK_ERROR(text, msg) check_error(text, msg, __FILE__, __LINE__)

void json_scalars(void) {
    Json *j = parse("42");
    CHECK(j && j->type == JSON_NUMBER);
    CHECK_NEAR(j->number, 42, 0);
    json_free(j);

    j = parse("-1.5e3");
    CHECK_NEAR(j->number, -1500, 0);
    json_free(j);

    j = parse("  true ");
    CHECK(j && j->type == JSON_BOOL && j->number == 1);
    json_free(j);
    j = parse("false");
    CHECK(j && j->type == JSON_BOOL && j->number == 0);
    json_free(j);
    j = parse("null");
    CHECK(j && j->type == JSON_NULL);
    json_free(j);

    j = parse("\"hello\"");
    CHECK(j && j->type == JSON_STRING);
    CHECK_STR(json_string(j), "hello");
    json_free(j);
}

void json_string_escapes(void) {
    Json *j = parse("\"a\\\"b\\\\c\\/d\\n\\t\\r\\b\\f\"");
    CHECK_STR(json_string(j), "a\"b\\c/d\n\t\r\b\f");
    json_free(j);

    j = parse("\"\\u0041\\u00e9\\u20AC\"");   /* A, e acute, euro sign */
    CHECK_STR(json_string(j), "A\xc3\xa9\xe2\x82\xac");
    json_free(j);

    j = parse("\"\\ud83d\\ude00\"");          /* a surrogate pair: U+1F600 */
    CHECK_STR(json_string(j), "\xf0\x9f\x98\x80");
    json_free(j);

    j = parse("\"\"");
    CHECK_STR(json_string(j), "");
    json_free(j);
}

void json_containers(void) {
    Json *j = parse("{\"a\": [1, 2, {\"b\": \"c\"}], \"d\": {}, \"e\": []}");
    CHECK(j && j->type == JSON_OBJECT);
    CHECK_INT(json_count(j), 3);
    CHECK_STR(j->keys[0], "a");   /* keys keep their order */
    CHECK_STR(j->keys[2], "e");
    Json *a = json_get(j, "a");
    CHECK_INT(json_count(a), 3);
    CHECK_INT(json_int(json_at(a, 1), -1), 2);
    CHECK_STR(json_string(json_get(json_at(a, 2), "b")), "c");
    CHECK(json_get(j, "d")->type == JSON_OBJECT && json_count(json_get(j, "d")) == 0);
    CHECK(json_get(j, "e")->type == JSON_ARRAY && json_count(json_get(j, "e")) == 0);
    CHECK(json_get(j, "missing") == NULL);
    CHECK(json_at(a, 3) == NULL);
    CHECK(json_at(a, -1) == NULL);
    json_free(j);
}

void json_large_array(void) {
    /* more items than the parser's first allocation (16), so it grows */
    char text[2000] = "[";
    for (int i = 0; i < 100; i++) snprintf(text + strlen(text), sizeof text - strlen(text), "%s%d", i ? "," : "", i * 3);
    strcat(text, "]");
    Json *j = parse(text);
    CHECK_INT(json_count(j), 100);
    int ok = 1;
    for (int i = 0; i < 100; i++) ok &= json_int(json_at(j, i), -1) == i * 3;
    CHECK(ok);
    json_free(j);

    /* the same for an object's keys */
    strcpy(text, "{");
    for (int i = 0; i < 40; i++) snprintf(text + strlen(text), sizeof text - strlen(text), "%s\"k%d\": %d", i ? "," : "", i, i);
    strcat(text, "}");
    j = parse(text);
    CHECK_INT(json_count(j), 40);
    CHECK_INT(json_int(json_get(j, "k39"), -1), 39);
    CHECK_INT(json_int(json_get(j, "k17"), -1), 17);
    json_free(j);
}

void json_line_numbers(void) {
    Json *j = parse("{\n  \"a\": 1,\n\n  \"b\": [\n    true\n  ]\n}");
    CHECK_INT(j->line, 1);
    CHECK_INT(json_get(j, "a")->line, 2);
    CHECK_INT(json_get(j, "b")->line, 4);
    CHECK_INT(json_at(json_get(j, "b"), 0)->line, 5);
    json_free(j);
}

void json_byte_order_mark(void) {
    Json *j = parse("\xef\xbb\xbf{\"x\": 1}");
    CHECK(j && json_int(json_get(j, "x"), 0) == 1);
    json_free(j);
}

void json_syntax_errors(void) {
    CHECK_ERROR("", "unexpected end of file");
    CHECK_ERROR("   ", "unexpected end of file");
    CHECK_ERROR("[1, 2", "expected ',' or ']'");
    CHECK_ERROR("[1,]", "unexpected ']'");
    CHECK_ERROR("{\"a\" 1}", "expected ':'");
    CHECK_ERROR("{\"a\": 1,}", "expected a key");
    CHECK_ERROR("{a: 1}", "expected a key");
    CHECK_ERROR("\"abc", "unterminated string");
    CHECK_ERROR("\"a\nb\"", "control character");
    CHECK_ERROR("\"\\x\"", "bad escape");
    CHECK_ERROR("\"\\u12\"", "bad \\u escape");
    CHECK_ERROR("\"\\u0000\"", "bad \\u escape");   /* strings are 0-terminated */
    CHECK_ERROR("1 2", "unexpected text after the end");
    CHECK_ERROR("1.2.3", "bad number");
    CHECK_ERROR("-", "bad number");
    CHECK_ERROR("1e999", "bad number");             /* infinite */
    CHECK_ERROR("tru", "unexpected 't'");
    CHECK_ERROR("{\"a\": nope}", "unexpected 'n'");
}

void json_error_has_line(void) {
    CHECK_ERROR("{\n\"a\": 1\n\"b\": 2}", "line 3: expected ',' or '}'");
    CHECK_ERROR("[\n\n\n  ]]", "line 4: unexpected text after the end");
}

void json_nesting_limit(void) {
    char deep[200];
    memset(deep, '[', 64);
    memset(deep + 64, ']', 64);
    deep[128] = 0;
    Json *j = parse(deep);   /* 64 levels: fine */
    CHECK(j != NULL);
    json_free(j);

    memset(deep, '[', 65);
    memset(deep + 65, ']', 65);
    deep[130] = 0;
    CHECK_ERROR(deep, "nested too deeply");
}

void json_tiny_error_buffer(void) {
    char small[8];
    memset(small, 'x', sizeof small);
    Json *j = json_parse("[", 1, small, sizeof small);
    CHECK(j == NULL);
    CHECK_INT(strlen(small), sizeof small - 1);   /* truncated, still terminated */
}

void json_not_null_terminated(void) {
    /* the length decides, not a 0 byte */
    const char text[] = "[1, 2]garbage";
    Json *j = json_parse(text, 6, err, sizeof err);
    CHECK_INT(json_count(j), 2);
    json_free(j);
}

void json_accessors(void) {
    Json *j = parse("{\"i\": 7, \"f\": 7.5, \"big\": 2147483648, \"neg\": -2147483647, \"s\": \"x\", \"b\": true}");
    CHECK(json_is_int(json_get(j, "i")));
    CHECK(!json_is_int(json_get(j, "f")));
    CHECK(!json_is_int(json_get(j, "big")));   /* doesn't fit an int32 */
    CHECK(json_is_int(json_get(j, "neg")));
    CHECK(!json_is_int(json_get(j, "s")));
    CHECK(!json_is_int(json_get(j, "b")));
    CHECK_INT(json_int(json_get(j, "i"), -1), 7);
    CHECK_INT(json_int(json_get(j, "f"), -1), -1);
    CHECK_INT(json_int(json_get(j, "s"), -1), -1);
    CHECK(json_string(json_get(j, "i")) == NULL);
    CHECK_INT(json_count(json_get(j, "s")), 0);
    CHECK(json_get(json_get(j, "i"), "x") == NULL);   /* not an object */
    CHECK(json_at(j, 0) == NULL);                     /* not an array */
    json_free(j);

    /* everything accepts NULL */
    CHECK(json_get(NULL, "a") == NULL);
    CHECK(json_at(NULL, 0) == NULL);
    CHECK_INT(json_count(NULL), 0);
    CHECK(!json_is_int(NULL));
    CHECK_INT(json_int(NULL, 5), 5);
    CHECK(json_string(NULL) == NULL);
    json_free(NULL);
}
