# SPDX-License-Identifier: BSD-3-Clause
# Reconstruction copyright (c) 2026 Todd Short.  Based on Hack by Jay Fenlason, with Kenny Woodland,
# Mike Thome and Jon Payne.  See LICENSE (Fenlason's 1982 BSD notice is at
# https://homepages.cwi.nl/~aeb/games/hack/hack.html) and README.md.
"""A simple stair-diving bot that plays HACK.EXE through the emulated screen.
policy(rows, state) -> key code.  It prefers '>' when visible, otherwise explores toward unknown
territory, attacks whatever blocks the way (moving into a monster fights it) and sprinkles in some
random commands so more of the game is exercised.  Keys it presses are recorded by dosrun."""
import random, re
from collections import deque

FLOOR = set('░▒╬<>☺')            # room floor, corridor, door, stairs, you
BLOCK = set('┌┐└┘─│ ')           # walls and unknown
DIRS = {'h': (-1, 0), 'l': (1, 0), 'k': (0, -1), 'j': (0, 1), 'y': (-1, -1), 'u': (1, -1), 'b': (-1, 1), 'n': (1, 1)}
ORTHO = 'hjkl'

class Bot:
    def __init__(self, seed, wild=0.03):
        self.r = random.Random(seed); self.wild = wild; self.last = None; self.stuck = 0; self.lastpos = None
        self.n = 0; self.queue = []; self.visited = set(); self.level = None; self.searched = {}

    def find(self, rows, ch):
        for y in range(1, 23):
            x = rows[y].find(ch)
            if x >= 0: return x, y
        return None

    def key(self, rows):
        self.n += 1
        top = rows[0]
        if '--More--' in top or any('Type space to continue' in r for r in rows) or any('--Type' in r for r in rows): return ord(' ')
        if any('Really quit' in r or 'Really' in r for r in rows[:3]): return ord('n')
        if 'eat what' in top.lower(): return ord('d')
        if '?' in top and ('what' in top.lower() or 'which' in top.lower() or 'how many' in top.lower() or 'direction' in top.lower()):
            return self.r.choice(b'\x1b\x1b\x1bhjkl.')            # answer prompts with ESC or a direction
        if self.queue: return self.queue.pop(0)
        if any(w in rows[24] for w in ('Hungry', 'Weak', 'Faint')) and self.n % 5 == 0:
            return ord('e')
        m = re.search(r'Level\s+(\d+)', rows[24])
        lvl = int(m.group(1)) if m else self.level
        if lvl != self.level: self.level = lvl; self.visited = set(); self.searched = {}; self.queue = []
        me = self.find(rows, '☺')
        if me is None: return ord('.')
        self.visited.add(me)
        if self.r.random() < self.wild:
            k = self.r.choice('ssssi.,dwWtqrePT')                  # random command (prompts get answered above)
            return ord(k)
        if self.lastpos == me: self.stuck += 1
        else: self.stuck = 0
        self.lastpos = me
        if self.stuck > 6:
            self.stuck = 0; return ord(self.r.choice('hjklyubn'))
        goal = self.find(rows, '>')
        if goal and (goal == me): return ord('>')
        path = self.bfs(rows, me, goal) if goal else None
        if not path: path = self.explore(rows, me)
        if not path:
            return self.search_step(rows, me)
        return ord(path)

    def search_step(self, rows, me):
        """nothing left to explore: walk to a random wall/dead-end spot and search there"""
        x, y = me
        near_wall = any(self.cell(rows, x + dx, y + dy) in '┌┐└┘─│' for dx, dy in DIRS.values())
        dead_end = self.cell(rows, x, y) == '▒' and sum(1 for k, nx, ny in self.neighbours(rows, x, y)) <= 1
        if (near_wall or dead_end) and self.searched.get(me, 0) < 12:
            self.searched[me] = self.searched.get(me, 0) + 6
            self.queue = [ord('s')] * 5
            return ord('s')
        spots = []
        q = deque([me]); seen = {me}
        while q:
            c = q.popleft()
            cx, cy = c
            if c != me and self.searched.get(c, 0) < 12 and (any(self.cell(rows, cx + dx, cy + dy) in '┌┐└┘─│' for dx, dy in DIRS.values())
                    or (self.cell(rows, cx, cy) == '▒' and sum(1 for _ in self.neighbours(rows, cx, cy)) <= 1)):
                spots.append(c)
            for k, nx, ny in self.neighbours(rows, cx, cy):
                if (nx, ny) not in seen: seen.add((nx, ny)); q.append((nx, ny))
        if not spots: return ord(self.r.choice('hjklyubn'))
        goal = self.r.choice(spots)
        k = self.bfs(rows, me, goal)
        return ord(k) if k else ord(self.r.choice('hjklyubn'))

    def passable(self, rows, x, y):
        if not (0 <= x < 80 and 1 <= y <= 22): return False
        ch = rows[y][x] if x < len(rows[y]) else ' '
        if ch in BLOCK: return False
        return True

    def neighbours(self, rows, x, y):
        here = rows[y][x] if x < len(rows[y]) else ' '
        for k, (dx, dy) in DIRS.items():
            if dx and dy and (here == '╬' or self.cell(rows, x + dx, y + dy) == '╬'): continue   # no diagonal through doors
            nx, ny = x + dx, y + dy
            if self.passable(rows, nx, ny): yield k, nx, ny

    def cell(self, rows, x, y):
        return rows[y][x] if 1 <= y <= 22 and 0 <= x < len(rows[y]) else ' '

    def bfs(self, rows, start, goal):
        q = deque([start]); prev = {start: None}
        while q:
            c = q.popleft()
            if c == goal:
                k = None
                while prev[c] is not None: c, k = prev[c][0], prev[c][1]
                return k
            for k, nx, ny in self.neighbours(rows, *c):
                if (nx, ny) not in prev: prev[(nx, ny)] = (c, k); q.append((nx, ny))
        return None

    def explore(self, rows, start):
        q = deque([start]); prev = {start: None}
        while q:
            c = q.popleft()
            if c != start and c not in self.visited and self.cell(rows, *c) in '▒╬':
                k = None
                while prev[c] is not None: c, k = prev[c][0], prev[c][1]
                return k
            for k, nx, ny in self.neighbours(rows, *c):
                if (nx, ny) not in prev: prev[(nx, ny)] = (c, k); q.append((nx, ny))
        return None
