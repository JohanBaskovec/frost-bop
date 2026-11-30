/* A small recursive-descent JSON parser (RFC 8259), building a tree. */
#include "json.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *p, *end;
    int line, depth;
    char *error;
    size_t error_size;
    bool failed;
} Parser;

static void fail(Parser *ps, const char *fmt, ...) {
    if (ps->failed) return;
    ps->failed = true;
    int n = snprintf(ps->error, ps->error_size, "line %d: ", ps->line);
    va_list ap;
    va_start(ap, fmt);
    if (n >= 0 && (size_t)n < ps->error_size) vsnprintf(ps->error + n, ps->error_size - (size_t)n, fmt, ap);
    va_end(ap);
}

static void skip_space(Parser *ps) {
    while (ps->p < ps->end && (*ps->p == ' ' || *ps->p == '\t' || *ps->p == '\r' || *ps->p == '\n')) {
        if (*ps->p == '\n') ps->line++;
        ps->p++;
    }
}

static Json *new_value(Parser *ps, JsonType type) {
    Json *j = calloc(1, sizeof *j);
    if (!j) {
        fail(ps, "out of memory");
        return NULL;
    }
    j->type = type;
    j->line = ps->line;
    return j;
}

static void put_utf8(char **out, unsigned c) {
    char *o = *out;
    if (c < 0x80) {
        *o++ = (char)c;
    } else if (c < 0x800) {
        *o++ = (char)(0xc0 | c >> 6);
        *o++ = (char)(0x80 | (c & 0x3f));
    } else if (c < 0x10000) {
        *o++ = (char)(0xe0 | c >> 12);
        *o++ = (char)(0x80 | (c >> 6 & 0x3f));
        *o++ = (char)(0x80 | (c & 0x3f));
    } else {
        *o++ = (char)(0xf0 | c >> 18);
        *o++ = (char)(0x80 | (c >> 12 & 0x3f));
        *o++ = (char)(0x80 | (c >> 6 & 0x3f));
        *o++ = (char)(0x80 | (c & 0x3f));
    }
    *out = o;
}

static int hex4(Parser *ps) {
    if (ps->end - ps->p < 4) return -1;
    int v = 0;
    for (int i = 0; i < 4; i++) {
        char c = *ps->p++;
        v <<= 4;
        if (c >= '0' && c <= '9') v |= c - '0';
        else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
        else return -1;
    }
    return v;
}

/* A string, after the opening quote. The result is never longer than the source. */
static char *parse_string(Parser *ps) {
    const char *start = ps->p;
    while (ps->p < ps->end && *ps->p != '"') ps->p += *ps->p == '\\' && ps->p + 1 < ps->end ? 2 : 1;
    if (ps->p >= ps->end) {
        fail(ps, "unterminated string");
        return NULL;
    }
    const char *stop = ps->p;
    char *s = malloc((size_t)(stop - start) + 1), *o = s;
    if (!s) {
        fail(ps, "out of memory");
        return NULL;
    }
    ps->p = start;
    while (ps->p < stop) {
        unsigned char c = (unsigned char)*ps->p++;
        if (c < 0x20) {
            fail(ps, "control character in a string");
            break;
        }
        if (c != '\\') {
            *o++ = (char)c;
            continue;
        }
        char e = *ps->p++;
        switch (e) {
        case '"': *o++ = '"'; break;
        case '\\': *o++ = '\\'; break;
        case '/': *o++ = '/'; break;
        case 'b': *o++ = '\b'; break;
        case 'f': *o++ = '\f'; break;
        case 'n': *o++ = '\n'; break;
        case 'r': *o++ = '\r'; break;
        case 't': *o++ = '\t'; break;
        case 'u': {
            int c1 = hex4(ps);
            unsigned cp = (unsigned)c1;
            if (c1 >= 0xd800 && c1 < 0xdc00 && stop - ps->p >= 6 && ps->p[0] == '\\' && ps->p[1] == 'u') {
                ps->p += 2;
                int c2 = hex4(ps);
                cp = c2 >= 0xdc00 && c2 < 0xe000 ? 0x10000 + ((unsigned)(c1 - 0xd800) << 10) + (unsigned)(c2 - 0xdc00) : 0xfffd;
            }
            if (c1 < 0 || cp == 0) {
                fail(ps, "bad \\u escape");
                break;
            }
            put_utf8(&o, cp);   /* (6 source bytes give at most 3, 12 at most 4) */
            break;
        }
        default: fail(ps, "bad escape \\%c", e);
        }
        if (ps->failed) break;
    }
    *o = 0;
    ps->p = stop + 1;
    if (ps->failed) {
        free(s);
        return NULL;
    }
    return s;
}

static Json *parse_value(Parser *ps);

static bool add_item(Parser *ps, Json *j, Json *item, char *key) {
    if (j->count % 16 == 0) {
        Json **items = realloc(j->items, sizeof *items * (size_t)(j->count + 16));
        char **keys = j->type == JSON_OBJECT ? realloc(j->keys, sizeof *keys * (size_t)(j->count + 16)) : NULL;
        if (items) j->items = items;
        if (keys) j->keys = keys;
        if (!items || (j->type == JSON_OBJECT && !keys)) {
            fail(ps, "out of memory");
            json_free(item);
            free(key);
            return false;
        }
    }
    j->items[j->count] = item;
    if (j->type == JSON_OBJECT) j->keys[j->count] = key;
    j->count++;
    return true;
}

static Json *parse_container(Parser *ps, bool object) {
    Json *j = new_value(ps, object ? JSON_OBJECT : JSON_ARRAY);
    if (!j) return NULL;
    char close = object ? '}' : ']';
    if (++ps->depth > 64) fail(ps, "nested too deeply");
    skip_space(ps);
    if (ps->p < ps->end && *ps->p == close) {
        ps->p++;
    } else {
        while (!ps->failed) {
            char *key = NULL;
            if (object) {
                skip_space(ps);
                if (ps->p >= ps->end || *ps->p != '"') {
                    fail(ps, "expected a key");
                    break;
                }
                ps->p++;
                if (!(key = parse_string(ps))) break;
                skip_space(ps);
                if (ps->p >= ps->end || *ps->p != ':') {
                    fail(ps, "expected ':'");
                    free(key);
                    break;
                }
                ps->p++;
            }
            Json *item = parse_value(ps);
            if (!item) {
                free(key);
                break;
            }
            if (!add_item(ps, j, item, key)) break;
            skip_space(ps);
            if (ps->p < ps->end && *ps->p == ',') {
                ps->p++;
                continue;
            }
            if (ps->p < ps->end && *ps->p == close) {
                ps->p++;
                break;
            }
            fail(ps, "expected ',' or '%c'", close);
        }
    }
    ps->depth--;
    if (ps->failed) {
        json_free(j);
        return NULL;
    }
    return j;
}

static Json *parse_value(Parser *ps) {
    skip_space(ps);
    if (ps->p >= ps->end) {
        fail(ps, "unexpected end of file");
        return NULL;
    }
    char c = *ps->p;
    if (c == '{' || c == '[') {
        ps->p++;
        return parse_container(ps, c == '{');
    }
    if (c == '"') {
        Json *j = new_value(ps, JSON_STRING);
        ps->p++;
        if (j && !(j->string = parse_string(ps))) {
            free(j);
            return NULL;
        }
        return j;
    }
    static const struct { const char *word; JsonType type; double value; } words[] = {
        {"true", JSON_BOOL, 1}, {"false", JSON_BOOL, 0}, {"null", JSON_NULL, 0},
    };
    for (size_t i = 0; i < sizeof words / sizeof *words; i++) {
        size_t n = strlen(words[i].word);
        if ((size_t)(ps->end - ps->p) >= n && !memcmp(ps->p, words[i].word, n)) {
            ps->p += n;
            Json *j = new_value(ps, words[i].type);
            if (j) j->number = words[i].value;
            return j;
        }
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        char buf[64];
        size_t n = 0;
        while (ps->p < ps->end && n < sizeof buf - 1 && strchr("+-0123456789.eE", *ps->p)) buf[n++] = *ps->p++;
        buf[n] = 0;
        char *stop;
        double v = strtod(buf, &stop);
        if (*stop || !isfinite(v)) {
            fail(ps, "bad number '%s'", buf);
            return NULL;
        }
        Json *j = new_value(ps, JSON_NUMBER);
        if (j) j->number = v;
        return j;
    }
    fail(ps, "unexpected '%c'", c);
    return NULL;
}

Json *json_parse(const char *text, size_t len, char *error, size_t error_size) {
    Parser ps = {text, text + len, 1, 0, error, error_size, false};
    if (len >= 3 && !memcmp(text, "\xef\xbb\xbf", 3)) ps.p += 3;   /* a UTF-8 byte order mark */
    Json *j = parse_value(&ps);
    skip_space(&ps);
    if (j && ps.p < ps.end) {
        fail(&ps, "unexpected text after the end");
        json_free(j);
        return NULL;
    }
    return j;
}

void json_free(Json *j) {
    if (!j) return;
    for (int i = 0; i < j->count; i++) {
        json_free(j->items[i]);
        if (j->keys) free(j->keys[i]);
    }
    free(j->items);
    free(j->keys);
    free(j->string);
    free(j);
}

Json *json_get(const Json *object, const char *key) {
    if (!object || object->type != JSON_OBJECT) return NULL;
    for (int i = 0; i < object->count; i++)
        if (!strcmp(object->keys[i], key)) return object->items[i];
    return NULL;
}

Json *json_at(const Json *array, int i) {
    if (!array || array->type != JSON_ARRAY || i < 0 || i >= array->count) return NULL;
    return array->items[i];
}

int json_count(const Json *j) { return j && (j->type == JSON_ARRAY || j->type == JSON_OBJECT) ? j->count : 0; }

bool json_is_int(const Json *j) {
    return j && j->type == JSON_NUMBER && j->number == floor(j->number) && fabs(j->number) < 2147483648.0;
}

long json_int(const Json *j, long def) { return json_is_int(j) ? (long)j->number : def; }

const char *json_string(const Json *j) { return j && j->type == JSON_STRING ? j->string : NULL; }
