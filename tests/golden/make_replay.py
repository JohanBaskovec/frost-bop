"""Make the input replays for the replay tests (tests/golden/*.rep).

    python3 tests/golden/make_replay.py            # all of them
    python3 tests/golden/make_replay.py all_levels # one

Each scenario is a fixed script plus seeded random play, so running this
again gives the same files. After changing a replay, re-record what the game
is expected to show and play (cmake --build build --target golden).

A replay can also be recorded by playing: FB_RECORD=tests/golden/name.rep.
The format is in host/src/frame.c.
"""
import os
import random
import struct
import sys

EV_KEY, EV_CHAR, EV_MOUSE_MOVE, EV_MOUSE_BUTTON = 1, 2, 3, 4
KEYS = dict(LEFT=80, RIGHT=79, UP=82, DOWN=81, SPACE=44, RETURN=40, ESCAPE=41,
            S=22, F=9, E=8, D=7, LSHIFT=225, O=18, P=19)
PLAYER_KEYS = (['LEFT', 'RIGHT', 'UP', 'DOWN', 'SPACE'], ['S', 'F', 'E', 'D', 'LSHIFT'])
FIRE_KEYS = ('SPACE', 'LSHIFT')
# menu lines (game/src/menu.c): line n is under the mouse from y = 284 + 24n
SOLO, MULTI, OPTIONS, _, QUIT = range(5)          # the main screen
SOUND, MUSIC, _, OPTIONS_BACK = range(4)          # options
NEW_GAME, DIFFICULTY, PASSWORD, _, _, BACK = range(6)   # one player, local
LOCAL = 0                                         # multiplayer


class Replay:
    def __init__(self, seed):
        self.rnd = random.Random(seed)
        self.events = {}   # frame -> [(type, a, b, c)]
        self.f = 120       # the menu is up by then

    def at(self, f, *evs):
        self.events.setdefault(f, []).extend(evs)

    def key(self, k, down, f=None):
        self.at(self.f if f is None else f, (EV_KEY, KEYS[k], 1 if down else 0, 0))

    def tap(self, k, hold=3, then=30):
        self.key(k, True)
        self.key(k, False, self.f + hold)
        self.f += then

    def click(self, item, then=30):
        c = 320 | (284 + 24 * item + 10) << 16
        self.at(self.f, (EV_MOUSE_MOVE, 0, 0, c))
        self.at(self.f + 2, (EV_MOUSE_BUTTON, 1, 1, c))
        self.at(self.f + 5, (EV_MOUSE_BUTTON, 1, 0, c))
        self.f += then

    def sweep(self):
        """The mouse zigzagging over the logo (it must leave no trail)."""
        for i in range(120):
            x, y = 60 + i * 4, 40 + (i % 40) * 5
            self.at(self.f, (EV_MOUSE_MOVE, 0, 0, x | y << 16))
            self.f += 1

    def mouse_away(self):
        self.at(self.f, (EV_MOUSE_MOVE, 0, 0, 5 | 5 << 16))
        self.f += 10

    def type_password(self, text):
        self.click(PASSWORD)
        for ch in text:
            self.at(self.f, (EV_CHAR, ord(ch), 0, 0))
            self.f += 4
        self.tap('RETURN')

    def play(self, frames, players, lives_every=0, skip_every=0):
        """Random play: each frame, each key may change (fire more often).
        With the cheat on, O refills the lives and P skips the level."""
        keys = PLAYER_KEYS[0] + (PLAYER_KEYS[1] if players == 2 else [])
        held = set()
        end = self.f + frames
        while self.f < end:
            for k in keys:
                if self.rnd.random() < (0.25 if k in FIRE_KEYS else 0.06):
                    self.key(k, k not in held)
                    held ^= {k}
            if lives_every and self.f % lives_every == 0:
                self.key('O', True)
                self.key('O', False, self.f + 2)
            if skip_every and self.f % skip_every == 0:
                self.key('P', True)
                self.key('P', False, self.f + 2)
            self.f += 1
        for k in held:
            self.key(k, False)
        self.f += 10

    def write(self, path):
        with open(path, 'wb') as out:
            out.write(b'FBREPLAY' + struct.pack('<II', 2, 60000))
            for i in range(self.f + 1):
                evs = self.events.get(i, [])
                out.write(struct.pack('<H', len(evs)))
                for t, a, b, c in evs:
                    out.write(struct.pack('<BBHI', t, a, b, c))


def two_players():
    """Two players on normal (multiplayer, local), no cheat, until both are
    out (around frame 9300); back in the menu, fire starts a new game."""
    r = Replay(1)
    r.click(MULTI)
    r.click(LOCAL)
    r.mouse_away()
    r.tap('RETURN', then=60)   # (NOUVELLE PARTIE is selected)
    r.play(11000, players=2)
    return r


def expert_one_player():
    """One player on expert (UFOs come early), kept alive by the cheat; the
    menu by keys: right twice on the difficulty, up to start."""
    r = Replay(2)
    r.tap('RETURN')            # UN JOUEUR (selected at first)
    r.tap('DOWN')
    r.tap('RIGHT')
    r.tap('RIGHT')
    r.type_password('BONBON ROSE')
    r.mouse_away()             # (nothing selected)
    r.tap('DOWN')              # the first item: NOUVELLE PARTIE
    r.tap('SPACE', then=60)
    r.play(8000, players=1, lives_every=900)
    return r


def all_levels():
    """Two players skipping through every level with the cheat, past the
    last one (the game starts again, harder)."""
    r = Replay(3)
    r.click(MULTI)
    r.click(LOCAL)
    r.type_password('BONBON ROSE')
    r.click(NEW_GAME, then=60)
    r.mouse_away()
    r.play(SKIP_FRAMES * 53, players=2, lives_every=900, skip_every=SKIP_FRAMES)
    return r


def menu_and_passwords():
    """The menu: the mouse over the logo; sound and music off and on, back;
    one player: a wrong password, then a right one (level 15); play, Escape
    to the menu, Escape back to the main screen, Escape to quit."""
    r = Replay(4)
    r.sweep()
    r.click(OPTIONS)
    for item in (SOUND, SOUND, MUSIC, MUSIC):
        r.click(item)
    r.click(OPTIONS_BACK)
    r.click(SOLO)
    r.type_password('PAS BON')
    r.tap('ESCAPE')            # (no good: still typing)
    r.type_password('CRITIQUE')
    r.click(NEW_GAME)
    r.mouse_away()
    r.f += 60
    r.play(3000, players=1)
    r.tap('ESCAPE', then=120)
    r.tap('ESCAPE', then=60)
    r.tap('ESCAPE', then=120)
    return r


SKIP_FRAMES = 150
SCENARIOS = dict(two_players=two_players, expert_one_player=expert_one_player, all_levels=all_levels,
                 menu_and_passwords=menu_and_passwords)

if __name__ == '__main__':
    here = os.path.dirname(os.path.abspath(__file__))
    for name in sys.argv[1:] or SCENARIOS:
        r = SCENARIOS[name]()
        r.write(os.path.join(here, name + '.rep'))
        print(f'{name}.rep: {r.f + 1} frames')
