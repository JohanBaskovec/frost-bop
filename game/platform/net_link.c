/* The connection to an online room (platform.h). Only the web version
 * plays online: the page (web/shell.html, Module.fbNet) holds the
 * WebSocket, answers the room's pings, and calls the fb_net_* functions
 * below between frames, passing text and data through fb_net_buffer().
 * Elsewhere there's no connection to make. */
#include <string.h>

#include "game.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>

/* The page passes NET_END_* as numbers: they must stay these. */
_Static_assert(NET_END_UNAVAILABLE == 1 && NET_END_NOT_FOUND == 2 && NET_END_FULL == 3 && NET_END_LEFT == 4 &&
                   NET_END_LOST == 5 && NET_END_VERSION == 8,
               "web/shell.html's NET_END values");

static uint8_t buffer[2048];

EMSCRIPTEN_KEEPALIVE uint8_t *fb_net_buffer(void) { return buffer; }
EMSCRIPTEN_KEEPALIVE int fb_net_buffer_size(void) { return (int)sizeof buffer; }

/* {"t":"room"}: the code is in the buffer (code_len bytes). */
EMSCRIPTEN_KEEPALIVE void fb_net_room(int role, int code_len, int level, int difficulty, int size, int settings_n) {
    char code[16] = {0};
    if (code_len < 0 || code_len >= (int)sizeof code) code_len = 0;
    memcpy(code, buffer, (size_t)code_len);
    net_on_room(role, code, level, difficulty, size, settings_n);
}
EMSCRIPTEN_KEEPALIVE void fb_net_settings(int level, int difficulty, int size, int settings_n) {
    net_on_settings(level, difficulty, size, settings_n);
}
EMSCRIPTEN_KEEPALIVE void fb_net_players(int players, int ready, int you) { net_on_players(players, (unsigned)ready, you); }
EMSCRIPTEN_KEEPALIVE void fb_net_start(uint32_t seed, int delay, int players, int you) { net_on_start(seed, delay, players, you); }
EMSCRIPTEN_KEEPALIVE void fb_net_data(int n) {
    if (n > 0 && n <= (int)sizeof buffer) net_on_data(buffer, n);
}
EMSCRIPTEN_KEEPALIVE void fb_net_closed(int why) { net_on_closed(why); }
EMSCRIPTEN_KEEPALIVE void fb_net_left(int player) { net_on_left(player); }
EMSCRIPTEN_KEEPALIVE void fb_net_away(int player, int away) { net_on_away(player, away != 0); }

EM_JS(int, js_net_available, (void), { return Module.fbNet ? Module.fbNet.available() : 0; });
EM_JS(void, js_net_connect, (const char *path), {
    let s = "";
    for (let p = path; HEAPU8[p]; p++) s += String.fromCharCode(HEAPU8[p]);
    Module.fbNet.connect(s);
});
EM_JS(void, js_net_send, (const uint8_t *data, int n), { Module.fbNet.send(HEAPU8.slice(data, data + n)); });
EM_JS(void, js_net_send_text, (const char *text), {
    let s = "";
    for (let p = text; HEAPU8[p]; p++) s += String.fromCharCode(HEAPU8[p]);
    Module.fbNet.send(s);
});
EM_JS(void, js_net_close, (void), { Module.fbNet.close(); });
EM_JS(int, js_net_take_link, (char *out, int size), {
    const code = Module.fbNet ? Module.fbNet.takeLink() : "";
    if (!code || code.length >= size) return 0;
    for (let i = 0; i < code.length; i++) HEAPU8[out + i] = code.charCodeAt(i);
    HEAPU8[out + code.length] = 0;
    return 1;
});
EM_JS(void, js_net_copy_link, (const char *code), {
    let s = "";
    for (let p = code; HEAPU8[p]; p++) s += String.fromCharCode(HEAPU8[p]);
    Module.fbNet.copyLink(s);
});
EM_JS(void, js_net_waiting, (int waiting), { Module.fbNet.waiting(!!waiting); });
EM_JS(int, js_net_link_shares, (void), { return Module.fbNet && Module.fbNet.shares() ? 1 : 0; });

bool net_platform_available(void) { return js_net_available() != 0; }
void net_platform_connect(const char *path) { js_net_connect(path); }
void net_platform_send(const uint8_t *data, int n) { js_net_send(data, n); }
void net_platform_send_text(const char *text) { js_net_send_text(text); }
void net_platform_close(void) { js_net_close(); }
bool net_platform_take_link(char *code, int size) { return js_net_take_link(code, size) != 0; }
void net_platform_copy_link(const char *code) { js_net_copy_link(code); }
void net_platform_waiting(bool waiting) { js_net_waiting(waiting); }
bool net_platform_link_shares(void) { return js_net_link_shares() != 0; }

#else

bool net_platform_available(void) { return false; }
void net_platform_connect(const char *path) { (void)path; }
void net_platform_send(const uint8_t *data, int n) { (void)data, (void)n; }
void net_platform_send_text(const char *text) { (void)text; }
void net_platform_close(void) {}
bool net_platform_take_link(char *code, int size) { (void)code, (void)size; return false; }
void net_platform_copy_link(const char *code) { (void)code; }
void net_platform_waiting(bool waiting) { (void)waiting; }
bool net_platform_link_shares(void) { return false; }

#endif
