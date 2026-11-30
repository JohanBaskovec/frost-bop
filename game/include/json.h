/* A small JSON reader: parses a whole document into a tree. Enough for the
 * game's data files (*.json). */
#pragma once
#include <stdbool.h>
#include <stddef.h>

typedef enum { JSON_NULL, JSON_BOOL, JSON_NUMBER, JSON_STRING, JSON_ARRAY, JSON_OBJECT } JsonType;

typedef struct Json {
    JsonType type;
    double number;          /* JSON_NUMBER; JSON_BOOL: 0 or 1 */
    char *string;           /* JSON_STRING: UTF-8, 0-terminated (may contain no 0 bytes) */
    int count;              /* JSON_ARRAY, JSON_OBJECT: number of items */
    struct Json **items;
    char **keys;            /* JSON_OBJECT: the key of each item */
    int line;               /* where the value starts, for messages */
} Json;

/* Parse `text` (len bytes). NULL on a syntax error, with a message in
 * error ("line 12: expected ','"). */
Json *json_parse(const char *text, size_t len, char *error, size_t error_size);
void json_free(Json *j);

/* Accessors; all accept NULL and return NULL / the default for the wrong type. */
Json *json_get(const Json *object, const char *key);
Json *json_at(const Json *array, int i);
int json_count(const Json *array);   /* 0 unless an array or object */
bool json_is_int(const Json *j);     /* a number with no fraction */
long json_int(const Json *j, long def);
const char *json_string(const Json *j);
