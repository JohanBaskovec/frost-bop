/* The main menu, and its screens for online play: the players item goes
 * UN JOUEUR, DEUX JOUEURS, EN LIGNE (where there's online play); then a new
 * game, or a password, leads to the online screen (create or join a room)
 * instead of starting. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "game.h"

Session g_session = {.num_players = 1, .difficulty = 1 /* normal */, .sound_on = 1, .music_on = 1};

static int16_t selection;           /* the item under the mouse */

static Surface *menu_bg;            /* menu.png */
static int16_t item_wobble[10];     /* phase in degrees */
static const int16_t menu_sounds[] = {0};
static const char *const difficulty_names[4] = {
    "NIVEAU : DEBUTANT", "NIVEAU : NORMAL", "NIVEAU : DIFFICILE", "NIVEAU : EXPERT",
};
#define CHEAT_PASSWORD "BONBON ROSE"
enum { BIG_PLAIN = 1, BIG_HIGHLIGHT = 43, CURSOR_FRAME = 0 };   /* menu font frames: glyph + BIG_* */
enum {
    ITEMS_X = 328, ITEMS_Y = 304,   /* the middle of the items, the first one's baseline */
    ITEM_SPACING = 24,
    ITEMS_HIT_TOP = ITEMS_Y - 20,   /* the mouse is over item n from ITEMS_HIT_TOP + n * ITEM_SPACING */
    NO_SELECTION = 255,
};

/* Text in the big menu font, 18 pixels per character; flags:
 * TEXT_CENTRE, 2 = highlighted glyphs. */
static void big_text_draw(const char *s, int x, int y, int flags) {
    int base = BIG_PLAIN;
    if (flags & TEXT_CENTRE) x -= (int)strlen(s) * 18 >> 1;
    if (flags & 2) base = BIG_HIGHLIGHT;
    x += 9;
    for (; *s; s++, x += 18) {
        signed char ch = (signed char)*s;
        if (ch < '!' || ch > 'Z') continue;
        int frame = g_big_glyphs[(int)ch] + base;
        if (frame != -1) sprite_draw(g_big_font, frame, x, y, 0, SCREEN_W, true);
    }
}

/* Menu item `index`; the selected one bobs up and down and is highlighted
 * (a deselected one finishes its bob). Item 0 also marks the whole item
 * area dirty. */
static void menu_item_draw(const char *text, int index, int selected) {
    if (index == 0)
        for (int row = 17; row < 30; row++)
            for (int col = 0; col < 40; col++) dirty_mark(col, row, 2);
    int16_t *phase = &item_wobble[index];
    int a = *phase;
    int dy = ftol(cos(a * 0.01745329252) * 4.0);
    int flags;
    if (selected == index) {
        a += 16;
        *phase = a > 359 ? a - 360 : a;
        flags = TEXT_CENTRE | 2;
    } else {
        if (a != 0) {
            a += 16;
            *phase = a > 359 ? 0 : a;
        }
        flags = TEXT_CENTRE;
    }
    big_text_draw(text, ITEMS_X, index * ITEM_SPACING + dy + ITEMS_Y, flags);
}

static void item(const char *text, int index) { menu_item_draw(text, index, selection); }

/* Redraw the dirty cells from the menu's picture, counting the dirty counters down. */
static void redraw_dirty(void) {
    for (int row = 0; row < DIRTY_H; row++)
        for (int col = 0; col < DIRTY_W; col++) {
            int16_t *d = &g_world.dirty[row * DIRTY_W + col];
            if (!*d) continue;
            (*d)--;
            int x = col * 16, y = row * 16;
            gfx_blit(menu_bg, x, y, 16, 16, x, y, false);
        }
}

static bool online;   /* the players item is on EN LIGNE */

/* Online play's screens (the main one is SCREEN_MAIN). */
enum { SCREEN_MAIN, SCREEN_ONLINE, SCREEN_ROOM, SCREEN_JOIN, SCREEN_MESSAGE };
enum { CODE_LENGTH = 5, COPIED_FRAMES = 120 };

static struct {
    enum {
        START,
        LOADING,        /* its picture (two black frames) */
        DRAW,           /* draw the menu and flip */
        INPUT,          /* (the next frame) act on the input */
        ESCAPED,        /* Escape: wait until everything is released, then quit */
        TYPED,          /* a password was entered: wait until everything is released */
        LEAVE,          /* wait until everything is released, then unload */
    } phase;
    PictureLoad load;
    bool typing;                 /* entering a password */
    char password[24];
    bool clicked;                /* the mouse button was already down */
    bool done;                   /* start playing */
    int screen;                  /* SCREEN_* */
    int16_t online_level;        /* where an online game starts (0-based) */
    char code[CODE_LENGTH + 1];  /* SCREEN_JOIN: typed so far */
    int16_t copied;              /* frames "LIEN COPIE" still shows */
    int message;                 /* SCREEN_MESSAGE: NET_END_* */
    uint8_t last_in;             /* the input the frame before (online screens act on presses) */
} menu;

static void menu_load(void) {
    g_big_font->surface = picture_load(g_big_font->name);
    music_play("menu");
    for (int row = 0; row < DIRTY_H; row++)
        for (int col = 0; col < DIRTY_W; col++) dirty_mark(col, row, 2);
    memset(item_wobble, 0, sizeof item_wobble);
    menu.typing = false;
    menu.password[0] = 0;
    menu.clicked = false;
    menu.done = false;
    g_session.quit = 0;
    menu.screen = SCREEN_MAIN;
    menu.last_in = 0;
    if (!net_platform_available()) online = false;
    char code[16];
    if (net_end_reason() != NET_END_NONE) {   /* an online game ended early, or a room failed */
        menu.screen = SCREEN_MESSAGE;
        menu.message = net_end_reason();
    } else if (net_platform_take_link(code, sizeof code)) {   /* the page was opened with a room's link */
        online = true;
        net_join(code);
        menu.screen = SCREEN_ROOM;
    }
}

/* ---------------------------------------------------------------- online */
static void info(const char *text, int index) { menu_item_draw(text, index, NO_SELECTION); }

static void level_info(int index, int level) {
    char line[32];
    snprintf(line, sizeof line, "DEPART : NIVEAU %d", level + 1);
    info(line, index);
}

static const char *net_message(int why) {
    switch (why) {
    case NET_END_UNAVAILABLE: return "PAS DE JEU EN LIGNE ICI";
    case NET_END_NOT_FOUND: return "SALLE INTROUVABLE";
    case NET_END_FULL: return "SALLE PLEINE";
    case NET_END_LEFT: return "L'AUTRE JOUEUR EST PARTI";
    case NET_END_DESYNC: return "PARTIES DESYNCHRONISEES";
    case NET_END_PROTOCOL: return "ERREUR DE CONNEXION";
    case NET_END_VERSION: return "VERSIONS DIFFERENTES : RECHARGEZ";
    default: return "CONNEXION PERDUE";
    }
}

static void online_draw(void) {
    char line[40];
    switch (menu.screen) {
    case SCREEN_ONLINE:
        info("PARTIE EN LIGNE", 0);
        level_info(1, menu.online_level);
        if ((uint16_t)g_session.difficulty <= 3) item(difficulty_names[g_session.difficulty], 2);
        item("CREER UNE SALLE", 3);
        item("REJOINDRE UNE SALLE", 4);
        item("RETOUR", 6);
        break;
    case SCREEN_ROOM:
        if (net_state() == NET_CONNECTING) {
            info("CONNEXION...", 0);
        } else {
            snprintf(line, sizeof line, "SALLE %s", net_code());
            info(line, 0);
            level_info(1, net_level());
            if ((unsigned)net_difficulty() <= 3) info(difficulty_names[net_difficulty()], 2);
            if (net_role() == 0) {
                info(net_state() == NET_WAITING ? "EN ATTENTE D'UN JOUEUR" : "C'EST PARTI !", 3);
                if (net_platform_link_shares()) item("PARTAGER LE LIEN", 5);   /* (the phone's share menu) */
                else item(menu.copied ? "LIEN COPIE !" : "COPIER LE LIEN", 5);
            } else {
                info(net_state() == NET_WAITING ? "CONNEXION..." : "C'EST PARTI !", 3);
            }
        }
        item("RETOUR", 6);
        break;
    case SCREEN_JOIN:
        info("REJOINDRE UNE SALLE", 0);
        info("CODE DE LA SALLE :", 2);
        snprintf(line, sizeof line, "%s?", menu.code);
        info(line, 3);
        item("RETOUR", 6);
        break;
    case SCREEN_MESSAGE:
        info(net_message(menu.message), 1);
        item("OK", 4);
        break;
    }
}

/* To the online screen, for a game from `level`. */
static void online_open(int level) {
    menu.screen = SCREEN_ONLINE;
    menu.online_level = (int16_t)level;
}

static void back_to_main(void) {
    net_leave();
    menu.screen = SCREEN_MAIN;
}

static void online_click(void) {
    switch (menu.screen) {
    case SCREEN_ONLINE:
        if (selection == 2 && ++g_session.difficulty > 3) g_session.difficulty = 0;
        if (selection == 3) {
            net_create(menu.online_level, g_session.difficulty);
            menu.screen = SCREEN_ROOM;
            menu.copied = 0;
        }
        if (selection == 4) {
            menu.screen = SCREEN_JOIN;
            menu.code[0] = 0;
            g_ui.typed_char = 0;
        }
        if (selection == 6) menu.screen = SCREEN_MAIN;
        break;
    case SCREEN_ROOM:
        if (selection == 5 && net_role() == 0 && net_state() >= NET_WAITING && net_state() != NET_ENDED) {
            net_platform_copy_link(net_code());
            if (!net_platform_link_shares()) menu.copied = COPIED_FRAMES;
        }
        if (selection == 6) {
            net_leave();
            menu.screen = SCREEN_ONLINE;
        }
        break;
    case SCREEN_JOIN:
        if (selection == 6) menu.screen = SCREEN_ONLINE;
        break;
    case SCREEN_MESSAGE:
        if (selection == 4) back_to_main();
        break;
    }
}

/* A character typed on SCREEN_JOIN: a code letter, Backspace, Enter (join)
 * or Escape (back). */
static void join_type(void) {
    uint8_t ch = g_ui.typed_char;
    g_ui.typed_char = 0;
    if (ch >= 'a' && ch <= 'z') ch = (uint8_t)(ch - 0x20);
    size_t len = strlen(menu.code);
    if (ch == 27) {
        menu.screen = SCREEN_ONLINE;
    } else if (ch == '\r') {
        if (len == CODE_LENGTH) {
            net_join(menu.code);
            menu.screen = SCREEN_ROOM;
        }
    } else if (ch == '\b') {
        if (len) menu.code[len - 1] = 0;
    } else if (ch >= 'A' && ch <= 'Z' && len < CODE_LENGTH) {
        menu.code[len] = (char)ch;
        menu.code[len + 1] = 0;
    }
}

/* A frame of an online screen: false when the menu should wait until
 * everything is released (after a screen change by key). */
static bool online_input(void) {
    uint8_t in = input_read(0), pressed = in & (uint8_t)~menu.last_in;
    menu.last_in = in;
    if (menu.copied) menu.copied--;
    int screen = menu.screen;
    if (g_ui.mouse_left && !menu.clicked) online_click();
    menu.clicked = g_ui.mouse_left;
    if (menu.screen == SCREEN_JOIN && screen == SCREEN_JOIN) {
        if (g_ui.typed_char) join_type();
    } else {
        g_ui.typed_char = 0;
        if (pressed & INPUT_ESCAPE) {   /* back */
            if (menu.screen == SCREEN_ROOM) {
                net_leave();
                menu.screen = SCREEN_ONLINE;
            } else {
                back_to_main();
            }
        } else if ((pressed & (INPUT_FIRE | INPUT_ENTER)) && menu.screen == SCREEN_MESSAGE) {
            back_to_main();
        }
    }
    if (menu.screen == SCREEN_ROOM) {
        if (net_state() == NET_READY) menu.done = true;   /* both players are here: play */
        if (net_state() == NET_ENDED) {
            menu.screen = SCREEN_MESSAGE;
            menu.message = net_end_reason();
        }
    }
    return menu.screen == screen || !(pressed | (in & INPUT_ESCAPE));
}

/* Tell the platform when the menu starts or stops taking typed text. */
static void text_entry(bool on) {
    static bool shown;
    if (on != shown) device_text_entry(on);
    shown = on;
}

static void menu_draw(void) {
    pump_messages();
    text_entry(menu.typing || menu.screen == SCREEN_JOIN);
    int cx = g_ui.mouse_x / 16, cy = g_ui.mouse_y / 16;
    for (int dx = 0; dx < 3; dx++)
        for (int dy = 0; dy < 3; dy++) dirty_mark(cx + dx, cy + dy, 3);
    selection = (g_ui.mouse_y - ITEMS_HIT_TOP) / ITEM_SPACING;
    redraw_dirty();

    if (menu.screen != SCREEN_MAIN) {
        online_draw();
    } else if (!menu.typing) {
        item("NOUVELLE PARTIE", 0);
        if (online) item("EN LIGNE", 1);
        else if (g_session.num_players == 1) item("UN JOUEUR", 1);
        else if (g_session.num_players == 2) item("DEUX JOUEURS", 1);
        if ((uint16_t)g_session.difficulty <= 3) item(difficulty_names[g_session.difficulty], 2);
        item("MOT DE PASSE", 3);
        item(g_session.sound_on ? "SONS : ACTIFS" : "SONS : NON ACTIFS", 4);
        item(g_session.music_on && g_session.music_available ? "MUSIQUES : ACTIVES" : "MUSIQUES : NON ACTIVES", 5);
        item("QUITTER", 6);   /* (Frost Bop: no help screen, "MODE D'EMPLOI" was here) */
    } else {
        char line[sizeof menu.password + 1];
        menu_item_draw("MOT DE PASSE", 0, NO_SELECTION);
        snprintf(line, sizeof line, "%s?", menu.password);
        menu_item_draw(line, 2, NO_SELECTION);
    }
    sprite_draw(g_big_font, CURSOR_FRAME, g_ui.mouse_x + 6, g_ui.mouse_y + 18, 0, SCREEN_W, true);
    gfx_flip();
}

/* A click on menu item `selection`. */
static void menu_click(void) {
    switch (selection) {
    case 0:
        if (online) {
            online_open(0);
            break;
        }
        menu.done = true;
        g_session.start_level = 0;
        break;
    case 1:   /* 1 player, 2 players, online (where there is online play) */
        if (online) {
            online = false;
            g_session.num_players = 1;
        } else if (g_session.num_players == 2 && net_platform_available()) {
            online = true;
        } else {
            g_session.num_players = g_session.num_players == 1 ? 2 : 1;
        }
        break;
    case 2: if (++g_session.difficulty > 3) g_session.difficulty = 0; break;
    case 3: menu.typing = true; g_ui.typed_char = 0; menu.password[0] = 0; break;
    case 4:
        if (g_session.sound_on) {
            sound_stop_all();
            g_session.sound_on = 0;
        } else {
            g_session.sound_on = 1;
        }
        break;
    case 5:
        if (!g_session.music_available) break;
        if (g_session.music_on) {
            music_stop();
            g_session.music_on = 0;
        } else {
            g_session.music_on = 1;
            music_play("menu");
        }
        break;
    case 6: g_session.quit = 1; break;
    }
}

/* A character typed into the password; true when Enter finished it. */
static bool menu_type(void) {
    uint8_t ch = g_ui.typed_char;
    if ((int8_t)ch >= 'a' && (int8_t)ch <= 'z') ch = g_ui.typed_char = (uint8_t)(ch - 0x20);
    if (ch == '\r') {
        if (strcmp(menu.password, CHEAT_PASSWORD) == 0) {
            g_session.cheat = 1;
        } else {
            for (int i = 0; *g_passwords[i]; i++)
                if (strcmp(g_passwords[i], menu.password) == 0) {
                    int level = LEVELS_PER_PASSWORD * (i + 1) - 1;   /* (0-based) */
                    if (online) {
                        online_open(level);
                    } else {
                        menu.done = true;
                        g_session.start_level = (int16_t)level;
                    }
                }
        }
        menu.typing = false;
        return true;
    }
    size_t len = strlen(menu.password);
    if (ch == '\b') {
        if (len) menu.password[len - 1] = 0;
    } else if ((((int8_t)ch >= 'A' && (int8_t)ch <= 'Z') || ch == ' ') && len < 16) {
        menu.password[len] = (char)ch;
        menu.password[len + 1] = 0;
    }
    g_ui.typed_char = 0;
    return false;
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
        case LOADING:
            if (screen_picture_load(&menu.load, "menu.png", &menu_bg) == STEP_WAIT) return STEP_WAIT;
            menu_load();
            menu.phase = DRAW;
            break;
        case DRAW:
            menu_draw();
            menu.phase = INPUT;
            return STEP_WAIT;
        case INPUT:
            menu.phase = DRAW;
            if (menu.screen != SCREEN_MAIN) {
                if (!online_input()) menu.phase = TYPED;   /* wait until the key's released */
            } else if (!menu.typing) {
                uint8_t in = input_read(0);
                menu.last_in = in;
                if (in & INPUT_ESCAPE) {
                    menu.phase = ESCAPED;
                    break;
                }
                if (in & (INPUT_FIRE | INPUT_ENTER)) {
                    if (online) {
                        online_open(g_session.start_level);
                        menu.phase = TYPED;
                        break;
                    }
                    menu.done = true;
                }
                if (!g_ui.mouse_left) {
                    menu.clicked = false;
                } else if (!menu.clicked) {
                    menu.clicked = true;
                    menu_click();
                }
            } else if (g_ui.typed_char && menu_type()) {
                menu.phase = TYPED;
                break;
            }
            if (menu.done || g_session.quit) menu.phase = LEAVE;
            break;
        case ESCAPED:
            pump_messages();
            if (input_read(0) | g_ui.mouse_left) return STEP_WAIT;
            g_session.quit = 1;
            menu.clicked = false;
            menu.phase = LEAVE;
            break;
        case TYPED:
            if (input_read(0) | g_ui.mouse_left) {
                pump_messages();
                return STEP_WAIT;
            }
            g_ui.typed_char = 0;
            menu.phase = menu.done ? LEAVE : DRAW;
            break;
        case LEAVE:
            pump_messages();
            if (input_read(0) | g_ui.mouse_left) return STEP_WAIT;
            if (menu.done && online && net_state() != NET_READY) {   /* the room failed meanwhile */
                menu.done = false;
                menu.screen = SCREEN_MESSAGE;
                menu.message = net_end_reason() ? net_end_reason() : NET_END_LOST;
                menu.phase = DRAW;
                break;
            }
            text_entry(false);
            music_stop();
            g_big_font->surface = surface_release(g_big_font->surface);
            menu_bg = surface_release(menu_bg);
            sound_free_all();
            menu.phase = START;
            return STEP_DONE;
        }
    }
}
