/* The menu: screens of items, picked with the mouse (or a tap), or with the
 * keys: up and down to move, fire or Return to pick, left and right to
 * change a setting, Escape to go back (on touch screens, the on-screen
 * buttons are those keys).
 *
 *   main          UN JOUEUR, MULTIJOUEUR, OPTIONS, QUITTER
 *   options       sounds and music on or off, the keys
 *   the keys      each player's (players 1 to 4): pick an action, press its
 *                 new key (saved in controls.json)
 *   one player,   a new game, the difficulty ("NIVEAU"), a password (it sets
 *   local         where the game starts: "DEPART"); local is 2 to 4 players
 *                 on this computer
 *   multiplayer   local, or online (the web version)
 *   online        create a room, or join one by its code
 *   the room      its code, password and difficulty (the host changes them),
 *                 the players and whether they're ready; the other player
 *                 says when they are, and the host starts the game
 *                 (net.c, server/room.js)
 * Each screen is a list of lines (Page), built afresh each frame from the
 * state, which both the drawing and the input go by. They're under a small
 * logo; the big one is on the splash screen when the game starts: its cloud
 * puffs out, the title pops up and the balls fly out of the cloud.
 * Sounds: moving to an item (by the mouse or the keys), picking one, and
 * quitting. */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fb/keys.h"
#include "game.h"

Session g_session = {.num_players = 1, .local_players = 2, .difficulty = 1 /* normal */, .sound_on = 1, .music_on = 1};

static Surface *splash_bg;          /* the splash screen: menu_bg.png, with the logo's parts (g_logo_parts) on it */
static int splash_x, splash_y;      /* where the logo's top left is on it (logo.png's place, in the middle) */
static Surface *menu_bg;            /* the menu's: menu_bg.png, and logo.png half the size at the top */
/* sound_<id>.ogg: SND_MENU_* are their slots */
static const int16_t menu_sounds[] = {4, 9, 10, 0};
enum { SND_MENU_QUIT, SND_MENU_MOVE, SND_MENU_PICK };
static const char *const difficulty_names[4] = {
    "NIVEAU : DEBUTANT", "NIVEAU : NORMAL", "NIVEAU : DIFFICILE", "NIVEAU : EXPERT",
};
#define CHEAT_PASSWORD "BONBON ROSE"
enum { BIG_PLAIN = 1, BIG_HIGHLIGHT = 43, CURSOR_FRAME = 0 };   /* menu font frames: glyph + BIG_* */
enum { CURSOR_DX = 6, CURSOR_DY = 18 };   /* where the cursor's frame is drawn, from the mouse */
enum {
    MAX_LINES = 12,
    LINES_TOP = 132, LINE_SPACING = 28,   /* line n is from LINES_TOP + n * LINE_SPACING (the mouse's over it) */
    LINES_ROW = (LINES_TOP - 16) / 16,    /* the lines (and their bob) are drawn from this row of 16-pixel cells down */
    SMALL_LOGO_TOP = 12,                  /* the small logo's top */
    BASELINE = 20,                        /* a line's text, below its top */
    SPLASH_FRAMES = 150,                  /* the splash screen: 2.5 s (FB_SPLASH=frames changes it, for tests)... */
    SPLASH_FADE_IN = 20, SPLASH_FADE_OUT = 30,   /* ...from black, and to black at the end */
    MENU_FADE_IN = 15,                    /* then the menu, from black */
    QUIT_FRAMES = 24,                     /* quitting waits for its sound (sound_4: 0.36 s) */
    REPEAT_DELAY = 24, REPEAT_EVERY = 6,  /* frames: up or down held moves again after REPEAT_DELAY, then every REPEAT_EVERY */
    CODE_LENGTH = 5, COPIED_FRAMES = 120,
    TEXT_HIGHLIGHT = 2, TEXT_DIM = 4, TEXT_INFO = 8,   /* big_text_draw flags, with TEXT_CENTRE */
};

enum { SCREEN_MAIN, SCREEN_OPTIONS, SCREEN_SOLO, SCREEN_MULTI, SCREEN_LOCAL, SCREEN_ONLINE, SCREEN_JOIN, SCREEN_ROOM,
       SCREEN_MESSAGE, SCREEN_KEYS, SCREEN_PLAYER_KEYS };
/* What picking a line does. */
enum {
    DO_NOTHING, DO_SOLO, DO_MULTI, DO_OPTIONS, DO_QUIT, DO_SOUND, DO_MUSIC, DO_BACK, DO_NEW_GAME, DO_DIFFICULTY,
    DO_PASSWORD, DO_LOCAL, DO_ONLINE, DO_CREATE, DO_JOIN, DO_COPY, DO_START, DO_READY, DO_PLAYERS, DO_KEYS, DO_SIZE,
    DO_PLAYER_KEYS,   /* + player (0 .. MAX_PLAYERS - 1) */
    DO_BIND = DO_PLAYER_KEYS + MAX_PLAYERS,   /* + the line's action (KEY_ACTIONS) */
};
/* SCREEN_PLAYER_KEYS: the actions, in order (lines 1 to 5), and their names. */
static const int key_actions[] = {ACTION_LEFT, ACTION_UP, ACTION_DOWN, ACTION_RIGHT, ACTION_FIRE};
static const char *const key_action_names[] = {"GAUCHE", "HAUT", "BAS", "DROITE", "TIR"};
enum { KEY_ACTIONS = sizeof key_actions / sizeof *key_actions };
enum {
    LINE_EMPTY,
    LINE_INFO,   /* text */
    LINE_ITEM,   /* can be picked */
    LINE_OFF,    /* an item that can't be picked now (greyed) */
};
typedef struct {
    char text[40];
    uint8_t kind, action;   /* LINE_*, DO_* */
} Line;
typedef struct {
    Line lines[MAX_LINES];
    bool typing;            /* the screen takes typed text (a password, a room code) */
} Page;
enum { SEL_NONE = -1, SEL_FIRST = -2 };

static struct {
    enum {
        START,
        LOADING,   /* its picture (two black frames) */
        SPLASH,    /* the big logo, once, when the game starts */
        RUN,       /* a frame: act on the input, draw */
        LEAVE,     /* wait until everything is released, then play or quit */
    } phase;
    PictureLoad load;
    int screen;                  /* SCREEN_* (stays from one game to the next) */
    int sel;                     /* the line picked by the keys or under the mouse, SEL_* */
    int16_t wobble[MAX_LINES];   /* each line's bob, in degrees */
    bool typing;                 /* entering a password (over the screen) */
    bool wrong;                  /* the password typed was no good */
    char password[24];
    char code[CODE_LENGTH + 1];  /* SCREEN_JOIN: typed so far */
    bool enter_held;             /* Return is still down from before: its '\r' isn't typed */
    bool clicked;                /* the mouse button was already down */
    int16_t mouse_x, mouse_y;    /* where the mouse was */
    uint8_t last_in;             /* the input the frame before (the menu acts on presses) */
    uint8_t held;                /* up or down held... */
    int16_t held_frames;         /* ...this long */
    bool in_room;                /* SCREEN_ROOM: connected (its items shown) */
    bool drawn;                  /* the whole background has been drawn (else the next frame draws it) */
    bool splashed;               /* the splash screen has been shown */
    int16_t splash_frames;       /* ...for this many frames so far */
    int16_t fade_in;             /* frames left of the menu's fade from black */
    int16_t quit_frames;         /* quitting: frames left for its sound */
    int heard_sel, heard_screen; /* the selection and screen the last frame (moving to an item has a sound) */
    bool heard_typing;
    int keys_player;             /* SCREEN_PLAYER_KEYS: whose */
    int binding;                 /* SCREEN_PLAYER_KEYS: the action (1 + its line's index) waiting for a key, or 0 */
    bool bind_ready;             /* ...once every key that was down has been let go */
    bool done;                   /* start playing */
    int16_t copied;              /* frames "LIEN COPIE" still shows */
    int message;                 /* SCREEN_MESSAGE: NET_END_* */
} menu;

/* ------------------------------------------------------------- drawing */
/* A glyph greyed out: its pixels half grey, half what's under them. */
static void glyph_draw_dim(int frame, int x, int y) {
    const SpriteSheet *sheet = g_big_font;
    const Surface *src = sheet->surface;
    if (!src || frame < 0 || frame >= sheet->frames) return;
    const int16_t *r = sheet->rects[frame], *off = sheet->offsets[frame];
    for (int sy = r[2]; sy < r[3]; sy++) {
        int dy = y + off[1] + sy - r[2];
        if (dy < 0 || dy >= g_back->h) continue;
        for (int sx = r[0]; sx < r[1]; sx++) {
            int dx = x + off[0] + sx - r[0];
            if (dx < 0 || dx >= g_back->w) continue;
            uint32_t p = src->pixels[sy * src->pitch + sx], *d = &g_back->pixels[dy * g_back->pitch + dx];
            int opaque = 255 - (int)(p >> 24);
            if (!opaque) continue;
            int grey = (int)((p >> 16 & 255) * 30 + (p >> 8 & 255) * 59 + (p & 255) * 11) / 100;
            grey = 128 + (grey - 128) / 2;   /* (less contrast) */
            int a = opaque / 2;
            uint32_t out = 0;
            for (int shift = 0; shift <= 16; shift += 8) {
                int c = (int)(*d >> shift & 255);
                out |= (uint32_t)(c + (grey - c) * a / 255) << shift;
            }
            *d = out;
        }
    }
}

enum { INFO_TINT = 0xa8ff8a };   /* green, as the game's own texts */

/* A glyph of text that can't be picked: its light fill green, the outline as it is. */
static void glyph_draw_info(int frame, int x, int y) {
    const SpriteSheet *sheet = g_big_font;
    const Surface *src = sheet->surface;
    if (!src || frame < 0 || frame >= sheet->frames) return;
    const int16_t *r = sheet->rects[frame], *off = sheet->offsets[frame];
    for (int sy = r[2]; sy < r[3]; sy++) {
        int dy = y + off[1] + sy - r[2];
        if (dy < 0 || dy >= g_back->h) continue;
        for (int sx = r[0]; sx < r[1]; sx++) {
            int dx = x + off[0] + sx - r[0];
            if (dx < 0 || dx >= g_back->w) continue;
            uint32_t p = src->pixels[sy * src->pitch + sx], *d = &g_back->pixels[dy * g_back->pitch + dx];
            int opaque = 255 - (int)(p >> 24);
            if (!opaque) continue;
            int lum = (int)((p >> 16 & 255) * 30 + (p >> 8 & 255) * 59 + (p & 255) * 11) / 100;
            int w = lum < 90 ? 0 : lum > 190 ? 255 : (lum - 90) * 255 / 100;   /* the fill, not the outline */
            uint32_t out = 0;
            for (int shift = 0; shift <= 16; shift += 8) {
                int c = (int)(p >> shift & 255), t = (INFO_TINT >> shift & 255) * lum / 255;
                c += (t - c) * w / 255;
                int under = (int)(*d >> shift & 255);
                out |= (uint32_t)(under + (c - under) * opaque / 255) << shift;
            }
            *d = out;
        }
    }
}

/* Text in the big menu font, 18 pixels per character; flags: TEXT_CENTRE,
 * TEXT_HIGHLIGHT (the highlighted glyphs), TEXT_DIM (greyed out: an item that can't be picked now),
 * TEXT_INFO (green: text, not an item). */
static void big_text_draw(const char *s, int x, int y, int flags) {
    int base = flags & TEXT_HIGHLIGHT && !(flags & TEXT_DIM) ? BIG_HIGHLIGHT : BIG_PLAIN;
    if (flags & TEXT_CENTRE) x -= (int)strlen(s) * 18 >> 1;
    x += 9;
    for (; *s; s++, x += 18) {
        signed char ch = (signed char)*s;
        if (ch < '!' || ch > 'Z') continue;
        int frame = g_big_glyphs[(int)ch] + base;
        if (frame == -1) continue;
        if (flags & TEXT_DIM) glyph_draw_dim(frame, x, y);
        else if (flags & TEXT_INFO) glyph_draw_info(frame, x, y);
        else sprite_draw(g_big_font, frame, x, y, 0, SCREEN_W, true);
    }
}

/* Line `index`; the selected one bobs up and down and is highlighted (one
 * that's no longer selected finishes its bob). */
static void line_draw(const Page *p, int index) {
    const Line *line = &p->lines[index];
    int16_t *phase = &menu.wobble[index];
    int a = *phase;
    int dy = ftol(cos(a * 0.01745329252) * 4.0);
    bool selected = index == menu.sel && line->kind != LINE_INFO;
    if (selected) {
        a += 16;
        *phase = (int16_t)(a > 359 ? a - 360 : a);
    } else if (a != 0) {
        a += 16;
        *phase = (int16_t)(a > 359 ? 0 : a);
    }
    int flags = TEXT_CENTRE | (selected ? TEXT_HIGHLIGHT : 0) | (line->kind == LINE_OFF ? TEXT_DIM : 0) |
                (line->kind == LINE_INFO ? TEXT_INFO : 0);
    big_text_draw(line->text, SCREEN_W / 2 + 8, LINES_TOP + index * LINE_SPACING + BASELINE + dy, flags);
}

/* `s` half the size: each 2 x 2 pixels make one, their colours weighed by
 * how opaque they are. */
static Surface *half_size(const Surface *s) {
    Surface *h = surface_create(s->w / 2, s->h / 2);
    for (int y = 0; y < h->h; y++)
        for (int x = 0; x < h->w; x++) {
            int sum[3] = {0, 0, 0}, opaque = 0;
            for (int k = 0; k < 4; k++) {
                uint32_t p = s->pixels[(2 * y + k / 2) * s->pitch + 2 * x + k % 2];
                int o = 255 - (int)(p >> 24);
                for (int c = 0; c < 3; c++) sum[c] += (int)(p >> c * 8 & 255) * o;
                opaque += o;
            }
            uint32_t out = (uint32_t)(255 - opaque / 4) << 24;
            for (int c = 0; c < 3 && opaque; c++) out |= (uint32_t)(sum[c] / opaque) << c * 8;
            h->pixels[y * h->pitch + x] = out;
        }
    return h;
}

/* A copy of the background `bg` with `logo` on it, at (x, y). */
static Surface *with_logo(const Surface *bg, const Surface *logo, int x, int y) {
    Surface *s = surface_create(SCREEN_W, SCREEN_H);
    surface_blit(s, 0, 0, bg, 0, 0, bg->w, bg->h, false);
    surface_blit(s, x, y, logo, 0, 0, logo->w, logo->h, true);
    return s;
}

/* The back buffer darker: `light` 0 (black) .. 256 (as it is). */
static void fade(int light) {
    if (light >= 256) return;
    uint32_t l = (uint32_t)(light < 0 ? 0 : light);
    for (int y = 0; y < g_back->h; y++) {
        uint32_t *row = &g_back->pixels[y * g_back->pitch];
        for (int x = 0; x < g_back->w; x++) {
            uint32_t p = row[x];
            row[x] = ((p & 0xff00ffu) * l >> 8 & 0xff00ffu) | ((p & 0x00ff00u) * l >> 8 & 0x00ff00u);
        }
    }
}

/* Redraw the dirty cells from the background, counting the dirty counters down. */
static void redraw_dirty(Surface *bg) {
    for (int row = 0; row < DIRTY_H; row++)
        for (int col = 0; col < DIRTY_W; col++) {
            int16_t *d = &g_world.dirty[row * DIRTY_W + col];
            if (!*d) continue;
            (*d)--;
            int x = col * 16, y = row * 16;
            gfx_blit(bg, x, y, 16, 16, x, y, false);
        }
}

/* Tell the platform when the menu starts or stops taking typed text. */
static void text_entry(bool on) {
    static bool shown;
    if (on != shown) device_text_entry(on);
    shown = on;
}

static void page_draw(const Page *p) {
    text_entry(p->typing);
    for (int row = menu.drawn ? LINES_ROW : 0; row < DIRTY_H; row++)
        for (int col = 0; col < DIRTY_W; col++) dirty_mark(col, row, 2);
    menu.drawn = menu.fade_in == 0;   /* (fading: all of it each frame, and the frame after, in both buffers) */
    /* the cursor's whole picture (40 x 30, from above and left of the mouse), for this frame and the next two */
    sprite_mark_dirty(g_big_font, CURSOR_FRAME, g_ui.mouse_x + CURSOR_DX, g_ui.mouse_y + CURSOR_DY, 3);
    redraw_dirty(menu_bg);
    for (int i = 0; i < MAX_LINES; i++)
        if (p->lines[i].kind != LINE_EMPTY) line_draw(p, i);
    sprite_draw(g_big_font, CURSOR_FRAME, g_ui.mouse_x + CURSOR_DX, g_ui.mouse_y + CURSOR_DY, 0, SCREEN_W, true);
    if (menu.fade_in > 0) {
        fade(256 * (MENU_FADE_IN + 1 - menu.fade_in) / (MENU_FADE_IN + 1));
        menu.fade_in--;
    }
    gfx_flip();
}

/* ------------------------------------------------------------- the screens */
#if defined(__GNUC__)
__attribute__((format(printf, 5, 6)))
#endif
static void put(Page *p, int index, int kind, int action, const char *fmt, ...) {
    Line *line = &p->lines[index];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line->text, sizeof line->text, fmt, ap);
    va_end(ap);
    line->kind = (uint8_t)kind;
    line->action = (uint8_t)action;
}
static void info(Page *p, int index, const char *text) { put(p, index, LINE_INFO, DO_NOTHING, "%s", text); }
static void item(Page *p, int index, int action, const char *text) { put(p, index, LINE_ITEM, action, "%s", text); }

/* A key's name on the menu (its font has capitals, figures and some signs). */
static const char *key_label(int key) {
    static char buf[24];
    switch (key) {
    case KEY_NONE: return "AUCUNE";
    case KEY_LEFT: return "FLECHE GAUCHE";
    case KEY_RIGHT: return "FLECHE DROITE";
    case KEY_UP: return "FLECHE HAUT";
    case KEY_DOWN: return "FLECHE BAS";
    case KEY_SPACE: return "ESPACE";
    case KEY_RETURN: return "ENTREE";
    case KEY_KP_ENTER: return "ENTREE PAVE";
    case KEY_BACKSPACE: return "RETOUR ARRIERE";
    case KEY_LSHIFT: return "MAJ GAUCHE";
    case KEY_RSHIFT: return "MAJ DROITE";
    case KEY_LCTRL: return "CTRL GAUCHE";
    case KEY_RCTRL: return "CTRL DROITE";
    case KEY_LALT: return "ALT";
    case KEY_RALT: return "ALT GR";
    case KEY_INSERT: return "INSER";
    case KEY_DELETE: return "SUPPR";
    case KEY_HOME: return "DEBUT";
    case KEY_END: return "FIN";
    case KEY_PAGEUP: return "PAGE PREC";
    case KEY_PAGEDOWN: return "PAGE SUIV";
    }
    if (key >= KEY_KP_1 && key <= KEY_KP_0) {
        snprintf(buf, sizeof buf, "PAVE %d", (key - KEY_KP_1 + 1) % 10);
        return buf;
    }
    const char *name = key_name(key);
    if (!name) {
        snprintf(buf, sizeof buf, "TOUCHE %d", key);
        return buf;
    }
    size_t i = 0;
    for (; name[i] && i < sizeof buf - 1; i++) buf[i] = (char)(name[i] >= 'a' && name[i] <= 'z' ? name[i] - 0x20 : name[i]);
    buf[i] = 0;
    return buf;
}

static const char *difficulty_name(int difficulty) {
    return difficulty >= 0 && difficulty <= 3 ? difficulty_names[difficulty] : "";
}

static const char *net_message(int why) {
    switch (why) {
    case NET_END_UNAVAILABLE: return "PAS DE JEU EN LIGNE ICI";
    case NET_END_NOT_FOUND: return "SALLE INTROUVABLE";
    case NET_END_FULL: return "SALLE PLEINE";
    case NET_END_LEFT: return net_size() > 2 ? "UN JOUEUR EST PARTI" : "L'AUTRE JOUEUR EST PARTI";
    case NET_END_DESYNC: return "PARTIES DESYNCHRONISEES";
    case NET_END_PROTOCOL: return "ERREUR DE CONNEXION";
    case NET_END_VERSION: return "VERSIONS DIFFERENTES : RECHARGEZ";
    default: return "CONNEXION PERDUE";
    }
}

/* The room's lines: the host's items and the guests' "ready" are in the same
 * places (a guest has no password or link to give); room for all the
 * players, whatever the room's size, so that the items below stay put. */
enum {
    ROOM_CODE, ROOM_PASSWORD, ROOM_START, ROOM_DIFFICULTY, ROOM_SIZE, ROOM_PLAYER,   /* (player 1's; the others' after) */
    ROOM_LINK = ROOM_PLAYER + NET_PLAYERS, ROOM_GO, ROOM_BACK,
};
_Static_assert((int)ROOM_BACK < (int)MAX_LINES, "the room's lines fit");

static void room_page(Page *p) {
    item(p, ROOM_BACK, DO_BACK, "RETOUR");
    if (net_state() != NET_WAITING) {
        info(p, ROOM_CODE, "CONNEXION...");
        return;
    }
    bool host = net_role() == 0;
    put(p, ROOM_CODE, LINE_INFO, DO_NOTHING, "SALLE %s", net_code());
    if (host) item(p, ROOM_PASSWORD, DO_PASSWORD, "MOT DE PASSE");
    put(p, ROOM_START, LINE_INFO, DO_NOTHING, "DEPART : NIVEAU %d", net_level() + 1);
    put(p, ROOM_DIFFICULTY, host ? LINE_ITEM : LINE_INFO, DO_DIFFICULTY, "%s", difficulty_name(net_difficulty()));
    put(p, ROOM_SIZE, host ? LINE_ITEM : LINE_INFO, DO_SIZE, "JOUEURS : %d", net_size());
    for (int i = 0; i < net_size(); i++)
        put(p, ROOM_PLAYER + i, LINE_INFO, DO_NOTHING, "JOUEUR %d : %s", i + 1,
            i >= net_players() ? "EN ATTENTE" : net_ready(i) ? "PRET" : "PAS PRET");
    if (host) {
        item(p, ROOM_LINK, DO_COPY, net_platform_link_shares() ? "PARTAGER LE LIEN"   /* (the phone's share menu) */
                                    : menu.copied ? "LIEN COPIE !" : "COPIER LE LIEN");
        put(p, ROOM_GO, net_can_start() ? LINE_ITEM : LINE_OFF, DO_START, "COMMENCER");   /* (once the room's full and ready) */
    } else {
        item(p, ROOM_GO, DO_READY, net_ready(net_role()) ? "PRET : OUI" : "PRET : NON");
    }
}

static Page page_build(void) {
    Page p = {0};
    if (menu.typing) {
        p.typing = true;
        info(&p, 0, "MOT DE PASSE");
        put(&p, 2, LINE_INFO, DO_NOTHING, "%s?", menu.password);
        if (menu.wrong) info(&p, 3, "MOT DE PASSE INCONNU");
        item(&p, 5, DO_BACK, "RETOUR");
        return p;
    }
    switch (menu.screen) {
    case SCREEN_MAIN:
        item(&p, 0, DO_SOLO, "UN JOUEUR");
        item(&p, 1, DO_MULTI, "MULTIJOUEUR");
        item(&p, 2, DO_OPTIONS, "OPTIONS");
        item(&p, 4, DO_QUIT, "QUITTER");
        break;
    case SCREEN_OPTIONS:
        item(&p, 0, DO_SOUND, g_session.sound_on ? "SONS : ACTIFS" : "SONS : NON ACTIFS");
        put(&p, 1, g_session.music_available ? LINE_ITEM : LINE_OFF, DO_MUSIC, "%s",
            g_session.music_on && g_session.music_available ? "MUSIQUE : ACTIVE" : "MUSIQUE : NON ACTIVE");
        item(&p, 2, DO_KEYS, "CONFIGURATION DES TOUCHES");
        item(&p, 4, DO_BACK, "RETOUR");
        break;
    case SCREEN_KEYS:
        for (int i = 0; i < MAX_PLAYERS; i++) put(&p, i, LINE_ITEM, DO_PLAYER_KEYS + i, "JOUEUR %d", i + 1);
        item(&p, MAX_PLAYERS + 1, DO_BACK, "RETOUR");
        break;
    case SCREEN_PLAYER_KEYS:
        put(&p, 0, LINE_INFO, DO_NOTHING, "JOUEUR %d", menu.keys_player + 1);
        for (int i = 0; i < KEY_ACTIONS; i++)
            put(&p, 1 + i, LINE_ITEM, DO_BIND + i, "%s : %s", key_action_names[i],
                menu.binding == 1 + i ? "?" : key_label(input_key(menu.keys_player, key_actions[i])));
        if (menu.binding) info(&p, 6, "APPUYEZ SUR UNE TOUCHE");
        item(&p, 8, DO_BACK, "RETOUR");
        break;
    case SCREEN_SOLO:
        item(&p, 0, DO_NEW_GAME, "NOUVELLE PARTIE");
        item(&p, 1, DO_DIFFICULTY, difficulty_name(g_session.difficulty));
        item(&p, 2, DO_PASSWORD, "MOT DE PASSE");
        put(&p, 3, LINE_INFO, DO_NOTHING, "DEPART : NIVEAU %d", g_session.start_level + 1);
        item(&p, 5, DO_BACK, "RETOUR");
        break;
    case SCREEN_LOCAL:
        item(&p, 0, DO_NEW_GAME, "NOUVELLE PARTIE");
        put(&p, 1, LINE_ITEM, DO_PLAYERS, "JOUEURS : %d", g_session.local_players);
        item(&p, 2, DO_DIFFICULTY, difficulty_name(g_session.difficulty));
        item(&p, 3, DO_PASSWORD, "MOT DE PASSE");
        put(&p, 4, LINE_INFO, DO_NOTHING, "DEPART : NIVEAU %d", g_session.start_level + 1);
        item(&p, 6, DO_BACK, "RETOUR");
        break;
    case SCREEN_MULTI:
        item(&p, 0, DO_LOCAL, "LOCAL");
        put(&p, 1, net_platform_available() ? LINE_ITEM : LINE_OFF, DO_ONLINE, "EN LIGNE");
        item(&p, 3, DO_BACK, "RETOUR");
        break;
    case SCREEN_ONLINE:
        item(&p, 0, DO_CREATE, "CREER UNE SALLE");
        item(&p, 1, DO_JOIN, "REJOINDRE UNE SALLE");
        item(&p, 3, DO_BACK, "RETOUR");
        break;
    case SCREEN_JOIN:
        p.typing = true;
        info(&p, 0, "REJOINDRE UNE SALLE");
        info(&p, 2, "CODE DE LA SALLE :");
        put(&p, 3, LINE_INFO, DO_NOTHING, "%s?", menu.code);
        item(&p, 5, DO_BACK, "RETOUR");
        break;
    case SCREEN_ROOM:
        room_page(&p);
        break;
    case SCREEN_MESSAGE:
        info(&p, 1, net_message(menu.message));
        item(&p, 4, DO_BACK, "OK");
        break;
    }
    return p;
}

static bool selectable(const Page *p, int i) {
    return i >= 0 && i < MAX_LINES && (p->lines[i].kind == LINE_ITEM || p->lines[i].kind == LINE_OFF);
}

/* The next line that can be selected from `from` going `dir` (+1 or -1), else `from`. */
static int next_selectable(const Page *p, int from, int dir) {
    for (int i = from + dir; i >= 0 && i < MAX_LINES; i += dir)
        if (selectable(p, i)) return i;
    return from;
}

static int line_at(int y) {
    if (y < LINES_TOP) return SEL_NONE;
    int i = (y - LINES_TOP) / LINE_SPACING;
    return i < MAX_LINES ? i : SEL_NONE;
}

/* ------------------------------------------------------------- acting */
/* To `screen`, with line `sel` selected (SEL_FIRST: its first item). */
static void go(int screen, int sel) {
    menu.screen = screen;
    menu.sel = sel;
    menu.typing = false;
    menu.binding = 0;
    menu.in_room = false;
    menu.enter_held = (menu.last_in & INPUT_ENTER) != 0;
    memset(menu.wobble, 0, sizeof menu.wobble);
}

/* Quit the game, once its sound has played. */
static void quit(void) {
    g_session.quit = 1;
    if (!g_session.sound_on) return;
    music_stop();
    sound_play(SND_MENU_QUIT, false);
    menu.quit_frames = QUIT_FRAMES;
}

static void back(void) {
    if (menu.screen != SCREEN_MAIN || menu.typing) sound_play(SND_MENU_PICK, false);
    if (menu.typing) {   /* back to the screen, on its password item */
        menu.typing = false;
        menu.sel = menu.screen == SCREEN_ROOM ? 1 : menu.screen == SCREEN_LOCAL ? 3 : 2;
        memset(menu.wobble, 0, sizeof menu.wobble);
        return;
    }
    switch (menu.screen) {
    case SCREEN_MAIN: quit(); break;
    case SCREEN_OPTIONS: go(SCREEN_MAIN, 2); break;
    case SCREEN_KEYS: go(SCREEN_OPTIONS, 2); break;
    case SCREEN_PLAYER_KEYS: go(SCREEN_KEYS, menu.keys_player); break;
    case SCREEN_SOLO: go(SCREEN_MAIN, 0); break;
    case SCREEN_MULTI: go(SCREEN_MAIN, 1); break;
    case SCREEN_LOCAL: go(SCREEN_MULTI, 0); break;
    case SCREEN_ONLINE: go(SCREEN_MULTI, 1); break;
    case SCREEN_JOIN: go(SCREEN_ONLINE, 1); break;
    case SCREEN_ROOM:
        net_leave();
        go(SCREEN_ONLINE, 0);
        break;
    case SCREEN_MESSAGE:
        net_leave();
        go(SCREEN_ONLINE, SEL_FIRST);
        break;
    }
}

static int cycle(int value, int dir, int n) { return (value + dir + n) % n; }

/* Pick `action`; `dir`: -1 for the previous setting (left), else +1. */
static void act(int action, int dir) {
    if (action != DO_QUIT && action != DO_BACK) sound_play(SND_MENU_PICK, false);   /* (back() has its own) */
    switch (action) {
    case DO_SOLO: go(SCREEN_SOLO, SEL_FIRST); break;
    case DO_MULTI: go(SCREEN_MULTI, SEL_FIRST); break;
    case DO_OPTIONS: go(SCREEN_OPTIONS, SEL_FIRST); break;
    case DO_QUIT: quit(); break;
    case DO_SOUND:
        if (g_session.sound_on) sound_stop_all();
        g_session.sound_on = !g_session.sound_on;
        sound_play(SND_MENU_PICK, false);   /* (turned on) */
        break;
    case DO_MUSIC:
        if (g_session.music_on) music_stop();
        g_session.music_on = !g_session.music_on;
        if (g_session.music_on) music_play("menu");
        break;
    case DO_BACK: back(); break;
    case DO_NEW_GAME:
        g_session.num_players = menu.screen == SCREEN_LOCAL ? g_session.local_players : 1;
        menu.done = true;
        break;
    case DO_DIFFICULTY:
        if (menu.screen == SCREEN_ROOM) net_set_settings(net_level(), cycle(net_difficulty(), dir, 4), net_size());
        else g_session.difficulty = (int16_t)cycle(g_session.difficulty, dir, 4);
        break;
    case DO_PASSWORD:
        menu.typing = true;
        menu.wrong = false;
        menu.password[0] = 0;
        menu.enter_held = (menu.last_in & INPUT_ENTER) != 0;
        menu.sel = 5;   /* RETOUR */
        memset(menu.wobble, 0, sizeof menu.wobble);
        break;
    case DO_LOCAL: go(SCREEN_LOCAL, SEL_FIRST); break;
    case DO_ONLINE: go(SCREEN_ONLINE, SEL_FIRST); break;
    case DO_CREATE:
        net_create(0, g_session.difficulty);
        menu.copied = 0;
        go(SCREEN_ROOM, SEL_FIRST);
        break;
    case DO_JOIN:
        menu.code[0] = 0;
        go(SCREEN_JOIN, SEL_FIRST);
        break;
    case DO_COPY:
        net_platform_copy_link(net_code());
        if (!net_platform_link_shares()) menu.copied = COPIED_FRAMES;
        break;
    case DO_START: net_start(); break;
    case DO_READY: net_set_ready(!net_ready(net_role())); break;
    case DO_PLAYERS: g_session.local_players = (int16_t)(2 + cycle(g_session.local_players - 2, dir, MAX_PLAYERS - 1)); break;
    case DO_SIZE: {   /* the room's size: not below the players there */
        int least = net_players() > 2 ? net_players() : 2;
        net_set_settings(net_level(), net_difficulty(), least + cycle(net_size() - least, dir, NET_PLAYERS - least + 1));
        break;
    }
    case DO_KEYS: go(SCREEN_KEYS, SEL_FIRST); break;
    default:
        if (action >= DO_PLAYER_KEYS && action < DO_PLAYER_KEYS + MAX_PLAYERS) {
            menu.keys_player = action - DO_PLAYER_KEYS;
            go(SCREEN_PLAYER_KEYS, SEL_FIRST);
        } else if (action >= DO_BIND && action < DO_BIND + KEY_ACTIONS) {   /* wait for the key */
            menu.binding = 1 + action - DO_BIND;
            menu.bind_ready = false;
        }
        break;
    }
}

/* The first key down, or KEY_NONE. */
static int key_held(void) {
    for (int key = 1; key < KEY_COUNT; key++)
        if (key_down(key)) return key;
    return KEY_NONE;
}

/* Waiting for an action's new key: once everything's let go, the next key
 * pressed (Escape or a click: never mind). */
static void bind_input(void) {
    bool click = g_ui.mouse_left && !menu.clicked;
    menu.clicked = g_ui.mouse_left;
    int key = key_held();
    if (click || (menu.bind_ready && key == KEY_ESCAPE)) {
        menu.binding = 0;
    } else if (!menu.bind_ready) {
        menu.bind_ready = key == KEY_NONE;
    } else if (key != KEY_NONE) {
        input_set_key(menu.keys_player, key_actions[menu.binding - 1], key);
        sound_play(SND_MENU_PICK, false);
        if (!controls_save()) fprintf(stderr, "fb: couldn't save the keys (controls.json)\n");
        menu.binding = 0;
    }
}

/* Return on a password: one of the levels' (where the game starts), the
 * cheat's (not online), or none (back to level 1); else it's no good. */
static void password_enter(void) {
    bool room = menu.screen == SCREEN_ROOM;
    int level = -1;
    if (!*menu.password) level = 0;
    for (int i = 0; level < 0 && *g_passwords[i]; i++)
        if (strcmp(g_passwords[i], menu.password) == 0) level = LEVELS_PER_PASSWORD * (i + 1) - 1;   /* (0-based) */
    if (level < 0 && !room && strcmp(menu.password, CHEAT_PASSWORD) == 0) {
        g_session.cheat = 1;
    } else if (level < 0) {
        menu.wrong = true;
        menu.password[0] = 0;
        return;
    } else if (room) {
        net_set_settings(level, net_difficulty(), net_size());
    } else {
        g_session.start_level = (int16_t)level;
    }
    back();
}

/* A character typed on a screen that takes text: letters, Backspace,
 * Return (done) or Escape (back). */
static void type_char(uint8_t ch) {
    if (ch >= 'a' && ch <= 'z') ch = (uint8_t)(ch - 0x20);
    bool code = menu.screen == SCREEN_JOIN && !menu.typing;
    char *text = code ? menu.code : menu.password;
    size_t len = strlen(text), max = code ? CODE_LENGTH : 16;
    if (ch == 0x1b) {
        back();
    } else if (ch == '\r') {
        if (menu.enter_held) return;
        if (!code) {
            password_enter();
        } else if (len == CODE_LENGTH) {
            sound_play(SND_MENU_PICK, false);
            net_join(menu.code);
            go(SCREEN_ROOM, SEL_FIRST);
        }
    } else if (ch == '\b') {
        if (len) text[len - 1] = 0;
    } else if (((ch >= 'A' && ch <= 'Z') || (ch == ' ' && !code)) && len < max) {
        text[len] = (char)ch;
        text[len + 1] = 0;
        menu.wrong = false;
    }
}

/* A frame's input: the mouse, the keys, typed text. */
static void menu_input(void) {
    uint8_t in = input_read(0), pressed = in & (uint8_t)~menu.last_in;
    menu.last_in = in;
    uint8_t nav = in & (INPUT_UP | INPUT_DOWN);   /* held: again and again */
    if (nav && nav == menu.held) {
        if (++menu.held_frames >= REPEAT_DELAY && (menu.held_frames - REPEAT_DELAY) % REPEAT_EVERY == 0) pressed |= nav;
    } else {
        menu.held = nav;
        menu.held_frames = 0;
    }
    if (!(in & INPUT_ENTER)) menu.enter_held = false;
    if (menu.copied) menu.copied--;
    uint8_t ch = g_ui.typed_char;
    g_ui.typed_char = 0;
    if (menu.binding) {
        bind_input();
        return;
    }

    Page p = page_build();
    if (menu.sel == SEL_FIRST || (menu.sel != SEL_NONE && !selectable(&p, menu.sel))) menu.sel = next_selectable(&p, -1, 1);
    int screen = menu.screen;
    bool typing = menu.typing;

    if (g_ui.mouse_x != menu.mouse_x || g_ui.mouse_y != menu.mouse_y) {   /* the mouse moved: it selects */
        menu.mouse_x = g_ui.mouse_x;
        menu.mouse_y = g_ui.mouse_y;
        int over = line_at(g_ui.mouse_y);
        menu.sel = selectable(&p, over) ? over : SEL_NONE;
    }
    if (g_ui.mouse_left && !menu.clicked) {
        int over = line_at(g_ui.mouse_y);
        if (selectable(&p, over)) {
            menu.sel = over;
            if (p.lines[over].kind == LINE_ITEM) act(p.lines[over].action, 1);
        }
    }
    menu.clicked = g_ui.mouse_left;
    if (menu.screen != screen || menu.typing != typing) return;

    if (p.typing) {   /* (the keys type: Space, Return and Escape are text here) */
        if (ch) type_char(ch);
        return;
    }
    const Line *line = selectable(&p, menu.sel) ? &p.lines[menu.sel] : NULL;
    if (pressed & INPUT_ESCAPE) {
        back();
    } else if (pressed & (INPUT_FIRE | INPUT_ENTER)) {
        if (line && line->kind == LINE_ITEM) act(line->action, 1);
    } else if (pressed & (INPUT_UP | INPUT_DOWN)) {
        int dir = pressed & INPUT_UP ? -1 : 1;
        menu.sel = next_selectable(&p, menu.sel == SEL_NONE ? (dir < 0 ? MAX_LINES : -1) : menu.sel, dir);
    } else if (pressed & (INPUT_LEFT | INPUT_RIGHT)) {   /* a setting: the previous or next one */
        if (line && line->kind == LINE_ITEM &&
            (line->action == DO_DIFFICULTY || line->action == DO_SOUND || line->action == DO_MUSIC ||
             line->action == DO_PLAYERS || line->action == DO_SIZE))
            act(line->action, pressed & INPUT_LEFT ? -1 : 1);
    }
}

/* The room: connected (its first item selected, not RETOUR, which was
 * the only one while connecting), the game starts, or the room's gone. */
static void room_watch(void) {
    if (menu.screen != SCREEN_ROOM) return;
    if (net_state() == NET_WAITING && !menu.in_room) {
        menu.in_room = true;
        if (!menu.typing) menu.sel = SEL_FIRST;
        menu.heard_screen = -1;   /* (that's not the player moving: no sound) */
    }
    if (net_state() == NET_READY) menu.done = true;
    if (net_state() == NET_ENDED) {
        menu.message = net_end_reason();
        go(SCREEN_MESSAGE, SEL_FIRST);
    }
}

static void menu_load(void) {
    g_big_font->surface = picture_load(g_big_font->name);
    music_play("menu");
    menu.drawn = false;
    menu.quit_frames = 0;
    menu.heard_screen = -1;   /* (no sound for the first selection) */
    menu.clicked = false;
    menu.done = false;
    g_session.quit = 0;
    menu.last_in = input_read(0);   /* (keys still down from the game don't count) */
    menu.mouse_x = g_ui.mouse_x;
    menu.mouse_y = g_ui.mouse_y;
    char code[16];
    if (net_end_reason() != NET_END_NONE) {   /* an online game ended early, or a room failed */
        menu.message = net_end_reason();
        go(SCREEN_MESSAGE, SEL_FIRST);
    } else if (net_platform_take_link(code, sizeof code)) {   /* the page was opened with a room's link */
        net_join(code);
        go(SCREEN_ROOM, SEL_FIRST);
    } else if (menu.screen == SCREEN_ROOM || menu.screen == SCREEN_JOIN || menu.screen == SCREEN_MESSAGE) {
        go(SCREEN_ONLINE, SEL_FIRST);   /* after an online game */
    } else {
        go(menu.screen, SEL_FIRST);     /* the screen the game was started from */
    }
}

/* Moving to another item, on the same screen, has a sound. */
static void move_sound(void) {
    if (menu.sel >= 0 && menu.sel != menu.heard_sel && menu.screen == menu.heard_screen && menu.typing == menu.heard_typing)
        sound_play(SND_MENU_MOVE, false);
    menu.heard_sel = menu.sel;
    menu.heard_screen = menu.screen;
    menu.heard_typing = menu.typing;
}

/* The splash screen's logo, `f` frames in: the puffs of its cloud swell out
 * one after the other, from the middle; the title pops up; then the balls
 * fly out of the cloud, one by one, each with a trail behind it. */
enum {
    PUFF_START = 4, PUFF_EVERY = 2, PUFF_FRAMES = 18,
    TITLE_START = 32, TITLE_FRAMES = 16,
    BALL_START = 40, BALL_EVERY = 4, BALL_FRAMES = 24,
    TRAIL = 24,   /* the trail: copies of the ball where it was, fainter and smaller further back... */
};
#define TRAIL_STEP 0.3   /* ...this many frames apart */

/* 0 before `start`, then up to 1 over `frames` frames. */
static double ramp(double f, int start, int frames) {
    double t = (f - start) / frames;
    return t < 0 ? 0 : t > 1 ? 1 : t;
}

/* 0 to 1, past 1 a little (by `over`) on the way. */
static double overshoot(double t, double over) {
    double u = t - 1;
    return 1 + (over + 1) * u * u * u + over * u * u;
}

/* Where frame `frame` of the logo's parts has its middle, in the logo. */
static void part_middle(int frame, double *x, double *y) {
    *x = g_logo_parts->offsets[frame][0] + g_logo_parts->sizes[frame][0] / 2.0;
    *y = g_logo_parts->offsets[frame][1] + g_logo_parts->sizes[frame][1] / 2.0;
}

static void splash_logo(int f) {
    const SpriteSheet *s = g_logo_parts;
    if (!s->surface || s->frames != LOGO_FRAMES) return;
    for (int pass = 0; pass < 2; pass++)   /* all the outlines, then all the puffs: one outline round the cloud */
        for (int i = 0; i < LOGO_PUFFS; i++) {
            double t = ramp(f, PUFF_START + i * PUFF_EVERY, PUFF_FRAMES);
            if (t > 0) sprite_draw_scaled(s, pass * LOGO_PUFFS + i, splash_x, splash_y, 0, 0, overshoot(t, 1.7), 255);
        }
    double cx, cy;   /* the cloud's middle: the balls come out from near it */
    part_middle(LOGO_PUFFS, &cx, &cy);
    for (int j = 0; j < LOGO_BALLS; j++) {
        int frame = 2 * LOGO_PUFFS + j, start = BALL_START + j * BALL_EVERY;
        double x, y;
        part_middle(frame, &x, &y);
        for (int k = TRAIL; k >= 0; k--) {   /* the trail, from its end; then the ball (k = 0) */
            double t = ramp(f - k * TRAIL_STEP, start, BALL_FRAMES);
            if (t <= 0 || (k && t >= 1)) continue;
            double e = 1 - (1 - t) * (1 - t) * (1 - t);   /* fast, then slower */
            double dx = (cx - x) * 0.75 * (1 - e), dy = (cy - y) * 0.75 * (1 - e) - sin(M_PI * e) * 12;
            double scale = (0.15 + 0.85 * overshoot(t, 1.2)) * (1 - 0.5 * k / TRAIL), fade = 1 - (double)k / (TRAIL + 1);
            sprite_draw_scaled(s, frame, splash_x, splash_y, dx, dy, scale, k ? (int)(150 * fade * fade) : 255);
        }
    }
    double t = ramp(f, TITLE_START, TITLE_FRAMES);
    if (t > 0) sprite_draw_scaled(s, LOGO_FRAMES - 1, splash_x, splash_y, 0, 0, 0.5 + 0.5 * overshoot(t, 1.7), (int)(255 * (t < 0.3 ? t / 0.3 : 1)));
}

/* The splash screen: the big logo, from black and back to black; then the
 * menu comes from black. Typed text and clicks meanwhile don't count. */
static Step splash(void) {
    static int length = -1;
    if (length < 0) {
        const char *s = getenv("FB_SPLASH");
        length = s ? atoi(s) : SPLASH_FRAMES;
    }
    pump_messages();
    g_ui.typed_char = 0;
    if (menu.splash_frames >= length) {
        menu.splashed = true;
        menu.last_in = input_read(0);
        menu.clicked = g_ui.mouse_left;
        menu.mouse_x = g_ui.mouse_x;
        menu.mouse_y = g_ui.mouse_y;
        menu.drawn = false;
        menu.fade_in = MENU_FADE_IN;
        splash_bg = surface_release(splash_bg);
        g_logo_parts->surface = surface_release(g_logo_parts->surface);
        return STEP_DONE;
    }
    int f = menu.splash_frames++, left = length - f;   /* (this frame and those after) */
    int light = f < SPLASH_FADE_IN ? 256 * (f + 1) / (SPLASH_FADE_IN + 1) : 256;
    if (left <= SPLASH_FADE_OUT) light = light * (left - 1) / SPLASH_FADE_OUT;
    gfx_blit(splash_bg, 0, 0, SCREEN_W, SCREEN_H, 0, 0, false);
    splash_logo(f);
    fade(light);
    gfx_flip();
    return STEP_WAIT;
}

/* The menu, one frame at a time; done when g_session.quit is 0 (play) or 1 (quit).
 * Waiting for keys to be released takes whole frames, without flipping. */
Step menu_step(void) {
    for (;;) {
        switch (menu.phase) {
        case START:
            sound_load(menu_sounds);
            menu.phase = LOADING;
            break;
        case LOADING: {
            Surface *bg;
            if (screen_picture_load(&menu.load, "menu_bg.png", &bg) == STEP_WAIT) return STEP_WAIT;
            Surface *logo = picture_load("logo.png"), *small = half_size(logo);
            if (!menu.splashed) {
                splash_x = (SCREEN_W - logo->w) / 2;
                splash_y = (SCREEN_H - logo->h) / 2;
                splash_bg = surface_create(SCREEN_W, SCREEN_H);
                surface_blit(splash_bg, 0, 0, bg, 0, 0, bg->w, bg->h, false);
                g_logo_parts->surface = picture_load(g_logo_parts->name);
            }
            menu_bg = with_logo(bg, small, (SCREEN_W - small->w) / 2, SMALL_LOGO_TOP);
            surface_free(small);
            surface_free(logo);
            surface_free(bg);
            menu_load();
            menu.phase = menu.splashed ? RUN : SPLASH;
            break;
        }
        case SPLASH:
            if (splash() == STEP_WAIT) return STEP_WAIT;
            menu.phase = RUN;
            break;
        case RUN: {
            pump_messages();
            menu_input();
            room_watch();
            if (menu.done || g_session.quit) {
                menu.phase = LEAVE;
                break;
            }
            Page p = page_build();
            if (menu.sel == SEL_FIRST) menu.sel = next_selectable(&p, -1, 1);
            move_sound();
            page_draw(&p);
            return STEP_WAIT;
        }
        case LEAVE:
            pump_messages();
            if (menu.quit_frames > 0) menu.quit_frames--;
            if (input_read(0) | g_ui.mouse_left || menu.quit_frames) return STEP_WAIT;
            g_ui.typed_char = 0;
            if (menu.done && menu.screen == SCREEN_ROOM && net_state() != NET_READY) {   /* the room failed meanwhile */
                menu.done = false;
                menu.message = net_end_reason() ? net_end_reason() : NET_END_LOST;
                go(SCREEN_MESSAGE, SEL_FIRST);
                menu.phase = RUN;
                break;
            }
            text_entry(false);
            music_stop();
            g_big_font->surface = surface_release(g_big_font->surface);
            splash_bg = surface_release(splash_bg);
            g_logo_parts->surface = surface_release(g_logo_parts->surface);
            menu_bg = surface_release(menu_bg);
            sound_free_all();
            menu.phase = START;
            return STEP_DONE;
        }
    }
}
