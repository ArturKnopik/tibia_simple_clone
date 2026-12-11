"""Generates the game's pixel-art sprite sheets and the asset definitions (pure Python, no dependencies):
Data/assets.json (the manifest), Data/assets/*.json (settings, sheets, outfits, effects, missiles) and
Data/items/*.json (item types). Every sprite is written as the exact pixel rectangles of its sheet.
Item appearance lives in the JSON files; game attributes (equipment slots, attack, armor, healing, ...) are
assigned by the Lua scripts at startup (Lua/items/*.lua).
Original art in a classic top-down 2D MMORPG style: 32x32 tiles, light from the top-left,
dark outlines, dithered ground and tall objects (trees) spanning 2x2 tiles drawn up/left of their tile.
Run: python tools/gen_assets.py  (from the project root)."""
import json, math, os, random, struct, zlib

T = 32

# ------------------------------------------------------------------ png / canvas

def write_png(path, w, h, px):
    raw = b''.join(b'\x00' + bytes(px[y * w * 4:(y + 1) * w * 4]) for y in range(h))
    def chunk(t, d):
        c = struct.pack('>I', len(d)) + t + d
        return c + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    data = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) + \
        chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b'')
    os.makedirs(os.path.dirname(path), exist_ok=True)
    open(path, 'wb').write(data)

def clamp(v): return max(0, min(255, int(v)))
def mul(c, k): return tuple(clamp(v * k) for v in c[:3])
def mix(a, b, k): return tuple(clamp(a[i] * (1 - k) + b[i] * k) for i in range(3))

class Spr:
    """A w x h pixel sprite; pixels are (r,g,b,a) or None."""
    def __init__(s, w=T, h=T):
        s.w, s.h = w, h
        s.p = [[None] * w for _ in range(h)]
    def get(s, x, y):
        return s.p[y][x] if 0 <= x < s.w and 0 <= y < s.h else None
    def put(s, x, y, c, a=255):
        x, y = int(x), int(y)
        if not (0 <= x < s.w and 0 <= y < s.h): return
        if a < 255 and s.p[y][x] is not None:
            o = s.p[y][x]; k = a / 255
            s.p[y][x] = (clamp(o[0] * (1 - k) + c[0] * k), clamp(o[1] * (1 - k) + c[1] * k), clamp(o[2] * (1 - k) + c[2] * k), max(o[3], a))
        else:
            s.p[y][x] = (c[0], c[1], c[2], a)
    def rect(s, x0, y0, x1, y1, c, a=255):
        for y in range(int(y0), int(y1)):
            for x in range(int(x0), int(x1)): s.put(x, y, c, a)
    def ellipse(s, cx, cy, rx, ry, c, a=255):
        for y in range(int(cy - ry - 1), int(cy + ry + 2)):
            for x in range(int(cx - rx - 1), int(cx + rx + 2)):
                if ((x + 0.5 - cx) / max(rx, 0.1)) ** 2 + ((y + 0.5 - cy) / max(ry, 0.1)) ** 2 <= 1: s.put(x, y, c, a)
    def line(s, x0, y0, x1, y1, c, a=255):
        n = int(max(abs(x1 - x0), abs(y1 - y0))) + 1
        for i in range(n + 1):
            t = i / max(n, 1)
            s.put(round(x0 + (x1 - x0) * t), round(y0 + (y1 - y0) * t), c, a)
    def shade(s, light=1.25, dark=0.7):
        """Top-left lighting: highlight edges facing up/left, darken edges facing down/right."""
        src = [row[:] for row in s.p]
        for y in range(s.h):
            for x in range(s.w):
                c = src[y][x]
                if c is None or c[3] < 255: continue
                up = src[y - 1][x] if y > 0 else None
                left = src[y][x - 1] if x > 0 else None
                down = src[y + 1][x] if y + 1 < s.h else None
                right = src[y][x + 1] if x + 1 < s.w else None
                if up is None or left is None: s.p[y][x] = mul(c, light) + (255,)
                elif down is None or right is None: s.p[y][x] = mul(c, dark) + (255,)
    def outline(s, col=None, k=0.35):
        """Dark outline around opaque shapes (color derived from the neighbour unless given)."""
        src = [row[:] for row in s.p]
        for y in range(s.h):
            for x in range(s.w):
                if src[y][x] is not None: continue
                for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                    n = src[y + dy][x + dx] if 0 <= x + dx < s.w and 0 <= y + dy < s.h else None
                    if n is not None and n[3] >= 200:
                        s.p[y][x] = (col or mul(n, k)) + (255,)
                        break
    def blit(s, o, ox=0, oy=0):
        for y in range(o.h):
            for x in range(o.w):
                c = o.p[y][x]
                if c is not None: s.put(ox + x, oy + y, c[:3], c[3])

def dither(spr, palette, seed, blob=2, x0=0, y0=0, x1=None, y1=None):
    """Clustered random texture using a list of (color, weight)."""
    rnd = random.Random(seed)
    x1 = spr.w if x1 is None else x1; y1 = spr.h if y1 is None else y1
    cols = [c for c, w in palette for _ in range(w)]
    grid = {}
    for y in range(y0, y1):
        for x in range(x0, x1):
            key = (x // blob, y // blob)
            if key not in grid or rnd.random() < 0.35: grid[key] = rnd.choice(cols)
            spr.put(x, y, grid[key] if rnd.random() < 0.8 else rnd.choice(cols))

class Sheet:
    def __init__(s, cols, rows):
        s.cols, s.rows = cols, rows
        s.w, s.h = cols * T, rows * T
        s.px = [0] * (s.w * s.h * 4)
        s.used = set()
    def place(s, index, spr):
        ox, oy = (index % s.cols) * T, (index // s.cols) * T
        assert ox + spr.w <= s.w and oy + spr.h <= s.h, index
        for y in range(spr.h):
            for x in range(spr.w):
                c = spr.p[y][x]
                if c is None: continue
                i = ((oy + y) * s.w + ox + x) * 4
                s.px[i:i + 4] = list(c)
    def save(s, path): write_png(path, s.w, s.h, s.px)

class Allocator:
    """Assigns sheet cells to sprites of w x h tiles (animation frames placed side by side)."""
    def __init__(s, sheet): s.sheet, s.taken = sheet, set()
    def alloc(s, w, h, frames=1):
        cols = s.sheet.cols
        tw = w * frames
        for idx in range(cols * s.sheet.rows):
            cx, cy = idx % cols, idx // cols
            if cx + tw > cols or cy + h > s.sheet.rows: continue
            cells = {(cy + j) * cols + cx + i for j in range(h) for i in range(tw)}
            if cells & s.taken: continue
            s.taken |= cells
            return idx
        raise RuntimeError('sheet full')

# ------------------------------------------------------------------ palettes

GRASS = [((76, 132, 52), 5), ((66, 118, 46), 4), ((92, 150, 62), 3), ((58, 104, 42), 2)]
LUSH = [((74, 134, 52), 5), ((68, 122, 48), 4), ((88, 150, 62), 3), ((60, 108, 44), 2), ((104, 166, 72), 1)]
DIRT = [((130, 98, 64), 5), ((116, 86, 56), 4), ((144, 112, 74), 3), ((100, 74, 48), 1)]
SAND = [((218, 196, 140), 5), ((204, 182, 126), 4), ((230, 210, 158), 3)]
CAVE = [((84, 74, 64), 5), ((72, 64, 56), 4), ((96, 86, 74), 3), ((60, 54, 48), 2)]

# ------------------------------------------------------------------ terrain sprites

def grass(seed, pal, blades=(46, 92, 40)):
    s = Spr(); dither(s, pal, seed)
    rnd = random.Random(seed + 100)
    for _ in range(18):
        x, y = rnd.randrange(T), rnd.randrange(2, T)
        s.put(x, y, blades); s.put(x, y - 1, mix(blades, (120, 180, 90), 0.5))
    return s

def dirt(seed):
    s = Spr(); dither(s, DIRT, seed)
    rnd = random.Random(seed)
    for _ in range(6):
        x, y = rnd.randrange(1, 31), rnd.randrange(1, 31)
        s.put(x, y, (156, 140, 120)); s.put(x + 1, y, (110, 100, 90))
    return s

def stone_floor():
    s = Spr()
    rnd = random.Random(5)
    for by in range(0, T, 16):
        off = 8 if (by // 16) % 2 else 0
        for bx in range(-off, T, 16):
            base = rnd.choice([(132, 130, 128), (124, 122, 122), (140, 138, 134)])
            for y in range(by, by + 16):
                for x in range(bx, bx + 16):
                    if 0 <= x < T:
                        v = rnd.randint(-6, 6)
                        c = tuple(clamp(b + v) for b in base)
                        if y == by or x == bx: c = mul(base, 1.18)
                        if y == by + 15 or x == bx + 15: c = mul(base, 0.62)
                        s.put(x, y, c)
    return s

def wood_floor():
    s = Spr()
    rnd = random.Random(6)
    for row in range(4):
        y0 = row * 8
        base = rnd.choice([(150, 102, 58), (140, 94, 52), (158, 108, 62)])
        seam = rnd.randrange(4, 28)
        for y in range(y0, y0 + 8):
            for x in range(T):
                c = mul(base, 1 + 0.06 * math.sin((x + row * 7) * 0.9) + rnd.uniform(-0.04, 0.04))
                if y == y0: c = mul(base, 1.2)
                if y == y0 + 7 or x == seam: c = mul(base, 0.55)
                s.put(x, y, c)
    return s

def water(frame):
    s = Spr()
    rnd = random.Random(8)
    for y in range(T):
        for x in range(T):
            v = math.sin((x + frame * 4) * 0.45 + y * 0.25) + math.sin((y - frame * 3) * 0.5 + x * 0.12)
            s.put(x, y, mix((34, 78, 150), (58, 112, 186), (v + 2) / 4 + rnd.uniform(-0.05, 0.05)))
    for k in range(5):
        x = (k * 13 + frame * 5) % T; y = (k * 7 + frame * 3) % T
        for i in range(4): s.put((x + i) % T, y, (150, 196, 236))
    return s

def cave_floor():
    s = Spr(); dither(s, CAVE, 10)
    rnd = random.Random(11)
    for _ in range(5):
        x, y = rnd.randrange(2, 30), rnd.randrange(2, 30)
        s.put(x, y, (120, 110, 98)); s.put(x + 1, y + 1, (48, 42, 38))
    return s

def hole():
    s = Spr()
    s.ellipse(16, 17, 13, 11, (58, 48, 38)); s.ellipse(16, 18, 10, 8, (22, 18, 14)); s.ellipse(17, 19, 7, 5, (6, 5, 4))
    s.outline()
    return s

def teleport(frame):
    s = Spr()
    for r in range(12, 1, -2):
        k = (r + frame * 3) % 12 / 12
        s.ellipse(16, 16, r, r * 0.8, mix((60, 40, 160), (180, 140, 255), k), 220)
    a = frame * math.pi / 2
    for i in range(3):
        b = a + i * 2.1
        s.put(16 + 9 * math.cos(b), 16 + 7 * math.sin(b), (255, 255, 255))
    return s

def portal(frame):
    s = Spr()
    s.ellipse(16, 16, 14, 14, (40, 36, 60))
    for r in range(12, 2, -2):
        s.ellipse(16, 16, r, r, mix((40, 150, 110), (190, 255, 210), ((r + frame * 2) % 10) / 10), 230)
    s.outline()
    return s

def flowers():
    s = Spr()
    rnd = random.Random(22)
    for _ in range(8):
        x, y = rnd.randrange(4, 28), rnd.randrange(5, 28)
        col = rnd.choice([(230, 70, 70), (250, 220, 70), (240, 240, 250), (170, 110, 230)])
        s.put(x, y + 1, (40, 100, 40)); s.put(x, y + 2, (40, 100, 40))
        for dx, dy in ((0, -1), (-1, 0), (1, 0), (0, 0)): s.put(x + dx, y + dy, col)
        s.put(x, y, (250, 230, 120))
    return s

def grass_edge():
    s = Spr()
    rnd = random.Random(23)
    for x in range(T):
        h = 2 + int(2 * math.sin(x * 0.8)) + rnd.randrange(2)
        for y in range(h): s.put(x, y, (56, 110, 44) if y < h - 1 else (40, 84, 34))
    return s

def pebbles():
    s = Spr()
    rnd = random.Random(24)
    for _ in range(9):
        x, y = rnd.randrange(3, 28), rnd.randrange(3, 28)
        s.ellipse(x, y, 1.6, 1.2, rnd.choice([(150, 146, 140), (128, 122, 116), (170, 164, 156)]))
    s.outline((60, 56, 50))
    return s

def carpet():
    s = Spr()
    s.rect(2, 2, 30, 30, (140, 30, 40)); s.rect(4, 4, 28, 28, (172, 48, 56))
    for i in range(6, 26, 4): s.rect(i, 6, i + 2, 26, (190, 150, 70), 120)
    s.rect(4, 4, 28, 5, (220, 180, 90)); s.rect(4, 27, 28, 28, (220, 180, 90))
    return s

def mushrooms():
    s = Spr()
    for (x, y, r) in [(10, 18, 4), (21, 22, 3), (16, 12, 2.5)]:
        s.rect(x - 1, y, x + 1, y + 5, (230, 220, 200))
        s.ellipse(x, y, r, r * 0.7, (196, 46, 40))
        s.put(x - 1, y - 1, (255, 255, 255))
    s.outline()
    return s

def roof():
    s = Spr()
    tile = (164, 62, 46)
    for y in range(T):
        for x in range(T):
            row = y // 5
            c = mul(tile, 0.85 + 0.15 * ((x + row * 4) // 8 % 2))
            if y % 5 == 4: c = mul(tile, 0.55)
            s.put(x, y, c, 240)
    return s

# ------------------------------------------------------------------ oblique (cavalier) projection
# Ground is drawn top-down; height goes 45 degrees up-left: a point at height h is drawn (-h, -h)
# from its ground position. One floor = 32 px, the same offset the engine uses between floors.
# Objects are drawn on a 64x64 canvas whose bottom-right 32x32 quarter is the object's own tile.

O = T  # canvas offset of the anchor tile
D = 8  # upright objects and creatures stand displaced up-left by D pixels

def canvas(): return Spr(2 * T, 2 * T)

def box(s, gx0, gy0, gx1, gy1, h0, h1, top, south, east, tex=None):
    """Axis-aligned box: footprint [gx0,gx1)x[gy0,gy1) in tile pixels, from height h0 to h1.
    tex(face, u, v, color) may vary the color; u runs along the face, v is the height."""
    X0, Y0, X1, Y1 = gx0 + O, gy0 + O, gx1 + O, gy1 + O
    def paint(x, y, face, u, v, c):
        s.put(x, y, tex(face, u, v, c) if tex else c)
    for y in range(s.h):
        for x in range(s.w):
            # east face: points of the right edge (X1-1) lifted by t in [h0, h1]
            t = X1 - 1 - x
            if h0 <= t <= h1 and Y0 <= y + t < Y1: paint(x, y, 'east', y + t - Y0, t, east)
    for y in range(s.h):
        for x in range(s.w):
            t = Y1 - 1 - y
            if h0 <= t <= h1 and X0 <= x + t < X1: paint(x, y, 'south', x + t - X0, t, south)
    for y in range(Y0 - h1, Y1 - h1):
        for x in range(X0 - h1, X1 - h1):
            paint(x, y, 'top', x - (X0 - h1), y - (Y0 - h1), top)

def layered(s, cx, cy, radius_at, h, color_at):
    """Stack of ellipses (domes, cylinders, crowns) from height 0 to h, centered on (cx, cy) in tile pixels."""
    for k in range(int(h) + 1):
        r = radius_at(k)
        if r <= 0: continue
        s.ellipse(cx + O - k, cy + O - k, r, r * 0.92, color_at(k))

def shadow(s, cx, cy, rx, ry):
    s.ellipse(cx + O, cy + O, rx, ry, (0, 0, 0), 70)

def finish(s, light=1.2, dark=0.75, outline=True):
    s.shade(light, dark)
    if outline: s.outline()
    return s

def block_wall(face, top, seed, bricks=False, rough=False):
    rnd = random.Random(seed)
    s = canvas()
    def tex(face_, u, v, c):
        k = {'top': 1.0, 'south': 0.78, 'east': 0.6}[face_] * (1 + rnd.uniform(-0.06, 0.06))
        if face_ == 'top':
            c = top
            if rough and rnd.random() < 0.12: k *= rnd.choice([0.8, 1.15])
        elif bricks:
            row = v // 6
            if v % 6 == 0 or (u + (0 if row % 2 else 6)) % 12 == 0: k *= 0.6
            elif v % 6 == 5: k *= 1.12
        elif rough:
            if rnd.random() < 0.10: k *= rnd.choice([0.7, 1.2])
        return mul(c, k)
    box(s, 0, 0, 32, 32, 0, 32, top, face, face, tex)
    s.outline((28, 24, 22))
    return s

def stairs(up):
    stone = (150, 140, 124)
    if up:
        # four steps rising to the north, the last one reaches the floor above (height 32)
        s = canvas()
        for i in range(3, -1, -1):
            box(s, 2, 24 - 8 * i, 30, 32 - 8 * i, 0, 8 * (i + 1), mul(stone, 1.1), mul(stone, 0.8), mul(stone, 0.62))
        return finish(s, 1.1, 0.8)
    s = Spr()
    s.rect(0, 0, T, T, (60, 54, 48))
    for i in range(4):  # steps going down to the north, darker the deeper they are
        y0 = 4 + i * 7
        k = 0.35 + i * 0.2
        s.rect(4, y0, 28, y0 + 7, mul(stone, k))
        s.rect(4, y0 + 6, 28, y0 + 7, mul(stone, k * 1.3))
    s.rect(0, 0, 4, T, mul(stone, 0.9)); s.rect(28, 0, T, T, mul(stone, 0.7)); s.rect(0, 0, T, 4, mul(stone, 0.75))
    return s

def ladder():
    s = canvas()
    wood = (138, 92, 48)
    # rails lean against the floor above: from the ground up 32 px of height (up-left)
    for rx in (9, 22):
        for t in range(0, 34):
            s.rect(rx + O - t, 24 + O - t, rx + O - t + 3, 24 + O - t + 2, mul(wood, 0.85))
    for t in range(3, 34, 5):
        s.rect(9 + O - t, 24 + O - t, 25 + O - t, 24 + O - t + 2, mul(wood, 1.15))
    return finish(s)

def fence():
    s = canvas()
    wood = (140, 100, 60)
    for x in (3, 15, 27):
        box(s, x, 14, x + 3, 17, 0, 11, mul(wood, 1.15), wood, mul(wood, 0.75))
    box(s, 0, 15, 32, 16, 7, 9, mul(wood, 1.1), mul(wood, 0.9), mul(wood, 0.7))
    return finish(s, 1.1, 0.85)

def table():
    s = canvas()
    wood = (136, 88, 48)
    for (x, y) in ((4, 7), (26, 7), (4, 26), (26, 26)):
        box(s, x, y, x + 3, y + 3, 0, 9, mul(wood, 0.9), mul(wood, 0.7), mul(wood, 0.55))
    box(s, 2, 5, 30, 30, 9, 12, mul(wood, 1.15), mul(wood, 0.85), mul(wood, 0.65))
    return finish(s, 1.1, 0.85)

def chest():
    s = canvas()
    wood = (150, 96, 40)
    shadow(s, 17, 22, 12, 5)
    def tex(face, u, v, c):
        if face == 'south' and 11 <= u <= 15 and 6 <= v <= 10: return (232, 196, 70)
        if face != 'top' and v in (7, 8): return (90, 70, 40)
        if face == 'south' and u in (0, 1, 22, 23): return (120, 110, 100)
        return c
    box(s, 5, 12, 29, 28, 0, 14, mul(wood, 1.15), wood, mul(wood, 0.7), tex)
    return finish(s, 1.1, 0.85)

def archway():
    # brick lintel over a doorway (22..32 px high), flush with the neighbouring brick walls
    s = canvas()
    face, top = (150, 72, 52), (168, 150, 130)
    def tex(face_, u, v, c):
        if face_ == 'top': return top
        k = 0.78 if face_ == 'south' else 0.6
        if v % 6 == 0 or (u + (0 if (v // 6) % 2 else 6)) % 12 == 0: k *= 0.6
        return mul(face, k)
    box(s, 0, 0, 32, 32, 22, 32, top, face, face, tex)
    s.outline((28, 24, 22))
    return s

def tree(seed, leaf=(52, 120, 48), pine=False):
    s = canvas()
    rnd = random.Random(seed)
    bx, by = 16 + O - D, 26 + O - D  # base of the trunk on the canvas
    s.ellipse(bx + 4, by + 1, 13, 5, (0, 0, 0), 70)
    trunk = (104, 70, 40)
    s.rect(bx - 3, by - 22, bx + 3, by + 1, trunk)
    s.rect(bx - 5, by - 1, bx + 5, by + 1, mul(trunk, 0.9))
    if pine:
        for i, (w, y) in enumerate([(7, by - 48), (10, by - 40), (13, by - 32), (16, by - 24), (18, by - 16)]):
            for yy in range(y, y + 11):
                half = (yy - y + 2) * w / 12
                for xx in range(int(bx - half), int(bx + half) + 1):
                    s.put(xx, yy, mul(leaf, 0.8 + 0.3 * ((xx - bx + half) / (2 * half + 1)) * 0 + rnd.uniform(0, 0.25)))
    else:
        for (dx, dy, r) in [(0, -30, 16), (-9, -24, 10), (9, -22, 11), (-4, -38, 10), (6, -36, 10)]:
            s.ellipse(bx + dx, by + dy, r, r * 0.9, leaf)
        for _ in range(260):
            x, y = rnd.randrange(64), rnd.randrange(64)
            c = s.get(x, y)
            if c and c[1] > 90: s.put(x, y, mul(c, rnd.choice([0.75, 0.85, 1.2, 1.3])))
    return finish(s, 1.2, 0.72)

def rock():
    s = canvas()
    bx, by = 16 + O - D // 2, 24 + O - D // 2
    s.ellipse(bx + 3, by, 13, 5, (0, 0, 0), 70)
    s.ellipse(bx, by - 7, 13, 9, (128, 124, 118)); s.ellipse(bx - 3, by - 11, 8, 6, (146, 142, 136))
    s.ellipse(bx + 6, by - 4, 6, 5, (116, 112, 106))
    rnd = random.Random(12)
    for _ in range(40):
        x, y = rnd.randrange(64), rnd.randrange(64)
        c = s.get(x, y)
        if c and c[3] == 255: s.put(x, y, mul(c, rnd.choice([0.85, 1.15])))
    return finish(s, 1.25, 0.65)

def bush():
    s = canvas()
    bx, by = 16 + O - D // 2, 26 + O - D // 2
    s.ellipse(bx + 3, by, 13, 5, (0, 0, 0), 70)
    for (dx, dy, r) in [(-6, -8, 8), (6, -8, 9), (0, -15, 8), (1, -5, 8)]: s.ellipse(bx + dx, by + dy, r, r * 0.85, (50, 116, 48))
    rnd = random.Random(13)
    for _ in range(90):
        x, y = rnd.randrange(64), rnd.randrange(64)
        c = s.get(x, y)
        if c and c[1] > 90: s.put(x, y, rnd.choice([(70, 146, 62), (40, 96, 40)]))
    for (x, y) in [(bx - 7, by - 12), (bx + 4, by - 15), (bx + 8, by - 6)]: s.put(x, y, (200, 40, 50)); s.put(x + 1, y, (240, 90, 90))
    return finish(s, 1.25, 0.65)

def barrel():
    s = canvas()
    wood = (142, 92, 46)
    bx, by = 16 + O - D, 26 + O - D
    s.ellipse(bx + 3, by + 1, 11, 4, (0, 0, 0), 70)
    s.rect(bx - 9, by - 18, bx + 10, by, wood)
    s.ellipse(bx + 0.5, by, 9.5, 3, wood)
    for y in (by - 15, by - 4): s.rect(bx - 9, y, bx + 10, y + 2, (80, 80, 84))
    s.ellipse(bx + 0.5, by - 18, 9.5, 3.5, mul(wood, 1.25)); s.ellipse(bx + 0.5, by - 18, 6, 2, mul(wood, 0.95))
    return finish(s, 1.2, 0.7)

def torch(frame):
    s = canvas()
    bx, by = 16 + O - D, 26 + O - D
    s.rect(bx - 1, by - 16, bx + 2, by + 1, (100, 68, 36))
    flick = [0, 1, -1][frame % 3]
    s.ellipse(bx + 0.5 + flick * 0.5, by - 20, 3.5, 5, (255, 150, 40)); s.ellipse(bx + 0.5, by - 19, 2, 3, (255, 230, 140))
    s.outline()
    return s

def mug():
    s = canvas()
    bx, by = 16 + O - D // 2, 24 + O - D // 2
    s.rect(bx - 4, by - 9, bx + 4, by + 1, (200, 200, 210)); s.rect(bx + 4, by - 7, bx + 7, by - 2, (190, 190, 200))
    s.ellipse(bx, by - 9, 4, 1.5, (240, 220, 120))
    return finish(s)

# ------------------------------------------------------------------ inventory items (1x1, lying on the ground)

def coins():
    s = Spr()
    for (cx, cy) in ((12, 20), (19, 21), (15, 16), (21, 15), (10, 14)):
        s.ellipse(cx, cy + 1, 4.5, 2.2, (150, 110, 20)); s.ellipse(cx, cy, 4.5, 2.2, (240, 196, 60))
        s.rect(cx - 1, cy - 1, cx + 2, cy, (255, 236, 150))
    return finish(s)

def apple():
    s = Spr()
    s.ellipse(16, 20, 6.5, 6, (196, 40, 36)); s.ellipse(13, 17, 2, 2, (240, 120, 110))
    s.line(16, 14, 17, 10, (90, 60, 30)); s.ellipse(20, 11, 3, 1.5, (70, 140, 50))
    return finish(s)

def potion():
    s = Spr()
    s.rect(14, 8, 19, 13, (200, 200, 220)); s.rect(13, 7, 20, 9, (130, 90, 50))
    s.ellipse(16.5, 20, 7, 7, (190, 30, 60)); s.ellipse(14, 17, 2, 2, (255, 170, 190))
    return finish(s)

def short_sword():
    s = Spr()
    s.line(9, 24, 23, 10, (210, 214, 224)); s.line(10, 24, 24, 10, (160, 164, 176)); s.line(9, 23, 23, 9, (240, 244, 250))
    s.line(6, 22, 12, 28, (120, 84, 40)); s.line(7, 22, 13, 28, (150, 110, 50))
    s.rect(4, 26, 8, 30, (90, 60, 30))
    return finish(s)

def round_shield():
    s = Spr()
    s.ellipse(16, 17, 10, 10, (120, 80, 44)); s.ellipse(16, 17, 8, 8, (150, 104, 58))
    s.ellipse(16, 17, 3, 3, (200, 200, 210))
    for a in range(0, 360, 45):
        s.put(16 + 8.5 * math.cos(math.radians(a)), 17 + 8.5 * math.sin(math.radians(a)), (210, 210, 220))
    return finish(s)

# ------------------------------------------------------------------ equipment (1x1, lying on the ground)

LEATHER = (150, 100, 56)

def leather_helmet():
    s = Spr()
    s.ellipse(16, 17, 9, 8, LEATHER); s.rect(7, 17, 26, 24, LEATHER)
    s.rect(7, 21, 26, 24, (120, 78, 42)); s.rect(15, 9, 18, 24, (176, 124, 72))
    return finish(s)

def leather_armor():
    s = Spr()
    s.rect(9, 8, 24, 27, LEATHER); s.rect(5, 8, 10, 17, (136, 90, 50)); s.rect(23, 8, 28, 17, (136, 90, 50))
    s.rect(13, 8, 20, 11, (90, 60, 34)); s.rect(9, 19, 24, 21, (110, 72, 40)); s.rect(15, 20, 18, 21, (210, 190, 90))
    return finish(s)

def leather_legs():
    s = Spr()
    s.rect(9, 6, 24, 12, (120, 80, 44)); s.rect(9, 11, 15, 28, LEATHER); s.rect(18, 11, 24, 28, LEATHER)
    s.rect(9, 9, 24, 10, (90, 60, 34))
    return finish(s)

def leather_boots():
    s = Spr()
    for ox in (7, 18):
        s.rect(ox, 10, ox + 6, 23, LEATHER); s.rect(ox, 21, ox + 9, 26, (120, 78, 42)); s.rect(ox, 10, ox + 6, 12, (176, 124, 72))
    return finish(s)

def ring():
    s = Spr()
    s.ellipse(16, 19, 6, 5, (230, 190, 70))
    for y in range(32):
        for x in range(32):
            if ((x + 0.5 - 16) / 3.5) ** 2 + ((y + 0.5 - 19) / 2.8) ** 2 <= 1: s.p[y][x] = None
    s.ellipse(16, 13, 2.5, 2.5, (60, 200, 120)); s.put(15, 12, (200, 255, 220))
    return finish(s)

def sign():
    s = canvas()
    wood = (150, 108, 62)
    bx, by = 16 + O - D, 26 + O - D
    s.ellipse(bx + 3, by + 1, 8, 3, (0, 0, 0), 70)
    s.rect(bx - 1, by - 14, bx + 2, by + 1, mul(wood, 0.8))
    s.rect(bx - 12, by - 26, bx + 13, by - 13, wood)
    for y in (by - 23, by - 20, by - 17): s.rect(bx - 9, y, bx + 7 + (y % 3), y + 1, (70, 46, 24))
    return finish(s, 1.2, 0.7)

def canopy():
    s = canvas()
    leaf = (44, 112, 46)
    bx, by = 16 + O - D, 16 + O - D
    for (dx, dy, r) in [(0, -14, 15), (-9, -8, 9), (9, -6, 10)]: s.ellipse(bx + dx, by + dy, r, r * 0.9, leaf, 235)
    rnd = random.Random(33)
    for _ in range(80):
        x, y = rnd.randrange(64), rnd.randrange(64)
        c = s.get(x, y)
        if c and c[1] > 90: s.put(x, y, mul(c, rnd.choice([0.8, 1.25])), 235)
    return finish(s, 1.2, 0.75)

def corpse(kind):
    s = Spr()
    blood = (130, 18, 18)
    s.ellipse(17, 21, 11, 5, blood, 200)
    if kind == 'rat':
        s.ellipse(15, 19, 6, 3, (110, 96, 84)); s.line(21, 19, 27, 22, (170, 120, 120)); s.put(10, 18, (20, 20, 20))
    elif kind == 'wolf':
        s.ellipse(16, 19, 10, 4, (112, 110, 108)); s.ellipse(7, 17, 4, 3, (100, 98, 96)); s.line(26, 19, 30, 16, (90, 88, 86))
    elif kind == 'goblin':
        s.ellipse(16, 20, 9, 4, (80, 120, 50)); s.ellipse(8, 18, 4, 3, (96, 150, 60)); s.rect(18, 17, 28, 19, (110, 76, 40))
    elif kind == 'bones':
        for (x0, y0, x1, y1) in [(8, 22, 20, 18), (14, 24, 26, 22), (18, 16, 24, 26)]: s.line(x0, y0, x1, y1, (230, 226, 210))
        s.ellipse(10, 16, 4, 3.5, (236, 232, 218)); s.put(9, 16, (40, 40, 40)); s.put(11, 16, (40, 40, 40))
    elif kind == 'spider':
        s.ellipse(16, 20, 7, 5, (50, 40, 36))
        for i in range(4):
            s.line(10, 18 + i * 2, 4, 14 + i * 4, (40, 32, 28)); s.line(22, 18 + i * 2, 28, 14 + i * 4, (40, 32, 28))
    elif kind == 'blood':
        s.ellipse(14, 18, 7, 4, blood, 220); s.ellipse(22, 22, 3, 2, blood, 220)
    s.outline()
    return s

# ------------------------------------------------------------------ creatures

def humanoid(d, f, body, skin, hair, legs=(60, 46, 34), weapon=None, cape=None, bones=False):
    """One 32x32 frame of a walking humanoid; d: 0 N, 1 E, 2 S, 3 W; f: 0 idle, 1/2 stride."""
    s = Spr()
    sw = [0, 2, -2][f]
    side = d in (1, 3)
    flip = d == 3
    def X(x): return 31 - x if flip else x
    # legs
    if side:
        s.rect(min(X(13 + sw), X(16 + sw)), 22, max(X(13 + sw), X(16 + sw)) + 1, 30, mul(legs, 0.8))
        s.rect(min(X(16 - sw), X(19 - sw)), 22, max(X(16 - sw), X(19 - sw)) + 1, 30, legs)
        s.rect(min(X(13 + sw), X(17 + sw)), 29, max(X(13 + sw), X(17 + sw)) + 1, 31, (40, 30, 24))
        s.rect(min(X(16 - sw), X(20 - sw)), 29, max(X(16 - sw), X(20 - sw)) + 1, 31, (40, 30, 24))
    else:
        s.rect(11, 22, 15, 30 + (sw if f else 0) // 2, legs); s.rect(17, 22, 21, 30 - (sw if f else 0) // 2, legs)
        s.rect(11, 29 + (sw if f else 0) // 2, 15, 31 + (sw if f else 0) // 2, (40, 30, 24))
        s.rect(17, 29 - (sw if f else 0) // 2, 21, 31 - (sw if f else 0) // 2, (40, 30, 24))
    if cape and d != 2: s.rect(9, 13, 23, 26, cape)
    # torso
    if side: s.rect(min(X(11), X(21)), 13, max(X(11), X(21)) + 1, 23, body)
    else: s.rect(9, 13, 23, 23, body)
    s.rect(9 if not side else min(X(11), X(21)), 21, 23 if not side else max(X(11), X(21)) + 1, 23, mul(body, 0.6))  # belt
    # arms
    if side:
        ax = X(15)
        s.rect(min(ax, X(18)), 14 - sw // 2, max(ax, X(18)) + 1, 22 - sw // 2, mul(body, 0.85))
        s.rect(min(ax, X(18)), 21 - sw // 2, max(ax, X(18)) + 1, 23 - sw // 2, skin)
    else:
        s.rect(6, 14 + sw // 2, 9, 22 + sw // 2, mul(body, 0.9)); s.rect(23, 14 - sw // 2, 26, 22 - sw // 2, mul(body, 0.9))
        s.rect(6, 21 + sw // 2, 9, 23 + sw // 2, skin); s.rect(23, 21 - sw // 2, 26, 23 - sw // 2, skin)
    if cape and d == 2: s.rect(9, 13, 11, 22, cape); s.rect(21, 13, 23, 22, cape)
    if bones:  # ribs and spine
        x0, x1 = (min(X(11), X(21)), max(X(11), X(21)) + 1) if side else (9, 23)
        for y in (15, 17, 19): s.rect(x0 + 1, y, x1 - 1, y + 1, (120, 116, 104))
        if not side: s.rect(15, 13, 17, 22, (176, 172, 158))
        s.rect(x0, 21, x1, 23, (90, 86, 78))
    # head
    s.ellipse(16, 8.5, 5.5, 5.5, skin)
    if d == 0:
        s.ellipse(16, 7.5, 5.8, 5.5, hair)
    else:
        s.rect(10, 2, 22, 5, hair)
        if d == 2:
            s.rect(10, 3, 12, 8, hair); s.rect(20, 3, 22, 8, hair)
            eye = (240, 60, 40) if bones else (30, 24, 20)
            s.put(14, 9, eye); s.put(18, 9, eye)
            if bones: s.rect(14, 11, 19, 12, (60, 56, 50))
        else:
            s.rect(min(X(10), X(14)), 2, max(X(10), X(14)) + 1, 10, hair)
            s.put(X(19), 9, (240, 60, 40) if bones else (30, 24, 20))
    if weapon and d != 0:
        wx = X(24) if side else 25
        s.rect(wx, 10 - sw // 2, wx + 2, 22 - sw // 2, weapon)
        s.rect(wx - 1, 9 - sw // 2, wx + 3, 12 - sw // 2, mul(weapon, 1.3))
    s.shade(1.2, 0.75)
    s.outline((24, 20, 18))
    return s

def quadruped(d, f, fur, size=1.0, tail=None, eye=(20, 20, 20), ears=True):
    s = Spr()
    sw = [0, 2, -2][f]
    k = size
    if d in (1, 3):
        flip = d == 3
        def X(x): return 31 - x if flip else x
        cx = 15
        for lx, ph in ((cx - 7 * k, sw), (cx - 4 * k, -sw), (cx + 5 * k, -sw), (cx + 8 * k, sw)):
            x = X(int(lx + ph * 0.5))
            s.rect(x, 22, x + 2, 29, mul(fur, 0.75))
        s.ellipse(X(cx), 19, 10 * k, 5.5 * k, fur)
        hx = X(int(cx + 11 * k))
        s.ellipse(hx, 15 if k > 0.7 else 18, 4.5 * k + 1, 4 * k + 1, fur)
        s.ellipse(X(int(cx + 15 * k)), 16 if k > 0.7 else 19, 2.5 * k + 0.5, 2 * k + 0.5, mul(fur, 1.1))
        if ears: s.rect(min(hx, X(int(cx + 9 * k))), 10 if k > 0.7 else 14, max(hx, X(int(cx + 9 * k))) + 1, 13 if k > 0.7 else 16, mul(fur, 0.8))
        s.put(X(int(cx + 12 * k)), 14 if k > 0.7 else 17, eye)
        if tail: s.line(X(int(cx - 10 * k)), 18, X(int(cx - 15 * k)), 14 + sw // 2, tail)
    else:
        front = d == 2
        for lx, ph in ((11, sw), (19, -sw)):
            s.rect(lx, 22 + (ph // 2 if front else 0), lx + 3, 30 + ph // 2, mul(fur, 0.75))
        s.ellipse(16, 18, 7.5 * k + 1, 8 * k, fur)
        if front:
            s.ellipse(16, 13 if k > 0.7 else 16, 5 * k + 1, 4.5 * k + 1, fur)
            s.ellipse(16, 16 if k > 0.7 else 18, 2.5 * k + 0.5, 2 * k + 0.5, mul(fur, 1.15))
            s.put(14, 12 if k > 0.7 else 15, eye); s.put(18, 12 if k > 0.7 else 15, eye)
            if ears: s.rect(10, 7 if k > 0.7 else 11, 13, 11 if k > 0.7 else 14, mul(fur, 0.8)); s.rect(19, 7 if k > 0.7 else 11, 22, 11 if k > 0.7 else 14, mul(fur, 0.8))
        else:
            if tail: s.line(16, 24, 16 + sw, 30, tail)
            if ears: s.rect(10, 9 if k > 0.7 else 12, 13, 13 if k > 0.7 else 15, mul(fur, 0.8)); s.rect(19, 9 if k > 0.7 else 12, 22, 13 if k > 0.7 else 15, mul(fur, 0.8))
    s.shade(1.25, 0.7)
    s.outline((22, 18, 16))
    return s

def spider(d, f):
    s = Spr()
    body = (58, 46, 40)
    sw = [0, 2, -2][f]
    for i in range(4):
        y = 14 + i * 3
        s.line(12, y, 3, y - 4 + i * 2 + (sw if i % 2 else -sw), mul(body, 0.8))
        s.line(20, y, 29, y - 4 + i * 2 + (-sw if i % 2 else sw), mul(body, 0.8))
    hx, hy = {0: (16, 11), 1: (22, 18), 2: (16, 23), 3: (10, 18)}[d]
    s.ellipse(16, 18, 7, 6, body)
    s.ellipse(16 - (hx - 16) * 0.4, 18 - (hy - 18) * 0.5, 5, 4, (90, 60, 40))
    s.ellipse(hx, hy, 3.5, 3, mul(body, 1.2))
    if d != 0:
        s.put(hx - 1, hy, (230, 40, 30)); s.put(hx + 1, hy, (230, 40, 30))
    s.shade(1.3, 0.7)
    s.outline((16, 12, 10))
    return s

def golem(d, f):
    """One 64x64 (2x2 tiles) frame of a stone golem. It stands on the bottom-right tile of the sprite and
    towers up/left over the other three (the client draws big outfits that way)."""
    s = Spr(2 * T, 2 * T)
    stone, moss, glow = (132, 126, 114), (82, 122, 58), (120, 220, 255)
    sw = [0, 3, -3][f]
    cx = 40  # body centre, over the creature's own tile (x 32..63) and the one to its left
    side = d in (1, 3)
    def X(x): return 2 * cx - x if d == 3 else x  # west mirrors east around the body centre
    s.ellipse(cx, 61, 15, 3, (0, 0, 0), 70)
    # legs
    if side:
        for lx, ph, k in ((cx - 7, sw, 0.8), (cx + 1, -sw, 1.0)):
            x = X(lx + ph)
            s.rect(min(x, X(lx + ph + 8)), 45, max(x, X(lx + ph + 8)) + 1, 62, mul(stone, k))
    else:
        s.rect(cx - 12, 45, cx - 3, 62 + (sw if f else 0) // 3, mul(stone, 0.9))
        s.rect(cx + 3, 45, cx + 12, 62 - (sw if f else 0) // 3, mul(stone, 0.9))
    # back arm (side view) behind the body
    if side: s.ellipse(X(cx - 6), 38 - sw // 2, 5, 11, mul(stone, 0.75))
    # torso
    s.ellipse(cx, 35, 17 if not side else 13, 14, stone)
    s.rect(cx - (14 if not side else 11), 34, cx + (14 if not side else 11) + 1, 47, stone)
    # arms and fists
    if side:
        s.ellipse(X(cx + 5), 38 + sw // 2, 5, 11, mul(stone, 0.95))
        s.ellipse(X(cx + 6), 50 + sw // 2, 6, 5, mul(stone, 1.05))
    else:
        for ax, ph in ((cx - 19, sw), (cx + 19, -sw)):
            s.ellipse(ax, 37 + ph // 2, 5, 11, mul(stone, 0.9))
            s.ellipse(ax, 49 + ph // 2, 6, 5, mul(stone, 1.05))
    # head: a smaller boulder sunk between the shoulders
    s.ellipse(X(cx + (3 if side else 0)), 19, 8, 7, mul(stone, 1.05))
    if d == 2:
        s.rect(cx - 5, 19, cx - 2, 21, glow); s.rect(cx + 2, 19, cx + 5, 21, glow)
    elif side:
        x = X(cx + 7)
        s.rect(min(x, X(cx + 9)), 19, max(x, X(cx + 9)) + 1, 21, glow)
    # cracks and moss (same pattern in every frame, so the golem does not flicker)
    rnd = random.Random(7 + d)
    for _ in range(6):
        x, y = cx + rnd.randrange(-11, 12), rnd.randrange(28, 46)
        s.line(X(x), y, X(x + rnd.randrange(-3, 4)), y + rnd.randrange(2, 6), mul(stone, 0.6))
    for mx, my in ((cx - 10, 26), (cx + 9, 27), (cx - 2, 23)):
        if s.get(X(mx), my): s.ellipse(X(mx), my, 3, 2, moss)
    s.shade(1.2, 0.72)
    s.outline((24, 22, 20))
    return s

# Outfits bigger than one tile: (name, painter, width, height) in tiles. Their sprites follow each other left to
# right and wrap to the sheet's left edge, `height` rows lower (OutfitType::topLeftCell in shared/Assets/Assets.h).
BIG_OUTFITS = [('golem', golem, 2, 2)]

# (name, painter) - the name is how scripts and accounts refer to an outfit
OUTFITS = [
    # players / npcs
    lambda d, f: humanoid(d, f, (52, 86, 176), (226, 184, 148), (92, 62, 36), weapon=(190, 190, 200), cape=(140, 30, 36)),
    lambda d, f: humanoid(d, f, (112, 52, 150), (222, 186, 152), (226, 226, 230), legs=(80, 40, 110), weapon=(120, 84, 40)),
    lambda d, f: humanoid(d, f, (58, 120, 56), (214, 172, 130), (126, 82, 40), legs=(84, 70, 44)),
    lambda d, f: humanoid(d, f, (170, 44, 40), (226, 184, 148), (50, 46, 44), legs=(70, 60, 50)),
    # monsters: rat, wolf, goblin, skeleton, spider
    lambda d, f: quadruped(d, f, (124, 110, 98), size=0.55, tail=(190, 140, 140), eye=(200, 30, 30)),
    lambda d, f: quadruped(d, f, (126, 124, 122), size=1.0, tail=(110, 108, 106), eye=(240, 200, 60)),
    lambda d, f: humanoid(d, f, (120, 90, 50), (100, 160, 60), (70, 110, 40), legs=(90, 70, 40), weapon=(110, 76, 40)),
    lambda d, f: humanoid(d, f, (220, 216, 200), (232, 228, 214), (232, 228, 214), legs=(210, 206, 190), weapon=(160, 160, 170), bones=True),
    spider,
]

OUTFIT_NAMES = ['knight', 'mage', 'ranger', 'guard', 'rat', 'wolf', 'goblin', 'skeleton', 'spider']
OUTFIT_FRAMES = 3  # walk frames per direction; directions north, east, south, west follow each other

OUTFIT_COLUMNS = 12  # one row per 1x1 outfit: 4 directions x OUTFIT_FRAMES

def top_left_cell(index, sprite_number, width, height, columns=OUTFIT_COLUMNS):
    """Sheet cell of the top-left corner of sprite `sprite_number` of an outfit starting at `index`."""
    start_column, start_row = index % columns, index // columns
    in_first_row = max(1, (columns - start_column) // width)
    if sprite_number < in_first_row:
        return start_row * columns + start_column + sprite_number * width
    remaining = sprite_number - in_first_row
    per_row = max(1, columns // width)
    return (start_row + (1 + remaining // per_row) * height) * columns + (remaining % per_row) * width

def outfit_layout():
    """(name, painter, index, width, height) of every outfit; big outfits start on a fresh row after the others."""
    layout = [(n, fn, i * OUTFIT_COLUMNS, 1, 1) for i, (n, fn) in enumerate(zip(OUTFIT_NAMES, OUTFITS))]
    row = len(OUTFITS)
    for name, fn, w, h in BIG_OUTFITS:
        layout.append((name, fn, row * OUTFIT_COLUMNS, w, h))
        last = top_left_cell(row * OUTFIT_COLUMNS, 4 * OUTFIT_FRAMES - 1, w, h)
        row = last // OUTFIT_COLUMNS + h
    return layout, row

def gen_outfits():
    assert len(OUTFIT_NAMES) == len(OUTFITS)
    layout, rows = outfit_layout()
    sh = Sheet(OUTFIT_COLUMNS, rows)
    for name, fn, index, w, h in layout:
        for d in range(4):
            for f in range(OUTFIT_FRAMES):
                sh.place(top_left_cell(index, d * OUTFIT_FRAMES + f, w, h), fn(d, f))
    sh.save('Assets/Sprites/outfits.png')

EFFECT_NAMES = ['teleport', 'puff', 'hearts', 'blood', 'block']
EFFECT_FRAMES = 4

def gen_effects():
    sh = Sheet(EFFECT_FRAMES, len(EFFECT_NAMES))
    for f in range(4):
        rnd = random.Random(f)
        s = Spr()  # 0 teleport sparkles
        for _ in range(10 + f * 4):
            a = rnd.random() * 6.28; r = 3 + f * 3 + rnd.random() * 4
            s.rect(16 + r * math.cos(a), 16 + r * math.sin(a), 18 + r * math.cos(a), 18 + r * math.sin(a), (180, 220, 255), 230 - f * 40)
        sh.place(f, s)
        s = Spr()  # 1 puff
        for (dx, dy) in ((-5, 2), (5, 1), (0, -4), (0, 3)):
            s.ellipse(16 + dx * (1 + f * 0.3), 18 + dy - f, 4 + f * 1.5, 4 + f * 1.2, (210, 210, 210), 210 - f * 45)
        sh.place(4 + f, s)
        s = Spr()  # 2 hearts
        a = 250 - f * 50
        for (hx, hy) in ((10, 16 - f * 2), (21, 13 - f * 2)):
            s.ellipse(hx - 2, hy, 2.5, 2.5, (240, 60, 90), a); s.ellipse(hx + 2, hy, 2.5, 2.5, (240, 60, 90), a)
            s.rect(hx - 4, hy + 1, hx + 5, hy + 3, (240, 60, 90), a); s.rect(hx - 2, hy + 3, hx + 3, hy + 5, (240, 60, 90), a)
        sh.place(8 + f, s)
        s = Spr()  # 3 blood hit
        for _ in range(8 + f * 3):
            a = rnd.random() * 6.28; r = 2 + f * 2.5 + rnd.random() * 3
            s.rect(16 + r * math.cos(a), 16 + r * math.sin(a), 18 + r * math.cos(a), 18 + r * math.sin(a), (200, 20, 20), 255 - f * 50)
        if f < 2: s.ellipse(16, 16, 4 - f, 4 - f, (230, 40, 40))
        sh.place(12 + f, s)
        s = Spr()  # 4 block / miss
        for i in range(6):
            a = i * 1.047 + f * 0.3; r = 3 + f * 3
            s.line(16 + r * math.cos(a) * 0.4, 16 + r * math.sin(a) * 0.4, 16 + r * math.cos(a), 16 + r * math.sin(a), (230, 230, 200), 255 - f * 55)
        sh.place(16 + f, s)
    sh.save('Assets/Sprites/effects.png')

# Distance effects (missiles): one row per missile, MISSILE_FRAMES frames, drawn flying to the right (east).
# The client rotates them towards the target at runtime, so no per-direction sprites exist.
MISSILE_FRAMES = 4
MISSILE_NAMES = ['arrow', 'fireball', 'energy-bolt']

def gen_missiles():
    sh = Sheet(MISSILE_FRAMES, len(MISSILE_NAMES))
    for f in range(MISSILE_FRAMES):
        s = Spr()  # 0 arrow (fletching flutters)
        s.line(6, 16, 26, 16, (150, 110, 60)); s.line(6, 17, 26, 17, (110, 80, 44))
        s.rect(24, 14, 27, 20, (190, 190, 200)); s.put(28, 16, (220, 220, 230)); s.put(28, 17, (220, 220, 230))
        flap = 1 if f % 2 else 0
        s.line(3, 13 - flap, 8, 16, (230, 230, 230)); s.line(3, 20 + flap, 8, 17, (230, 230, 230))
        sh.place(f, s)
        s = Spr()  # 1 fireball with a flickering tail
        for i in range(5):
            r = 2 + i * 0.8
            s.ellipse(9 + i * 3 + (f % 2), 16 + ((i + f) % 3 - 1), r, r, (255, 90 + i * 30, 20), 120 + i * 25)
        s.ellipse(24, 16, 5, 5, (255, 200, 60)); s.ellipse(25, 16, 2.5, 2.5, (255, 250, 210))
        sh.place(MISSILE_FRAMES + f, s)
        s = Spr()  # 2 energy bolt (pulsing)
        pulse = 1 + 0.5 * math.sin(f * math.pi / 2)
        s.ellipse(20, 16, 4 * pulse, 4 * pulse, (90, 160, 255), 200); s.ellipse(20, 16, 2, 2, (230, 245, 255))
        for i in range(4):
            s.ellipse(14 - i * 3, 16 + (1 if (i + f) % 2 else -1), 1.5, 1.5, (120, 180, 255), 180 - i * 40)
        sh.place(2 * MISSILE_FRAMES + f, s)
    sh.save('Assets/Sprites/missiles.png')

# ------------------------------------------------------------------ terrain sheet + item types

def gen_terrain_and_items():
    sh = Sheet(16, 10)
    al = Allocator(sh)
    def add(spr_or_frames, w=1, h=1):
        frames = spr_or_frames if isinstance(spr_or_frames, list) else [spr_or_frames]
        idx = al.alloc(w, h, len(frames))
        for i, spr in enumerate(frames): sh.place(idx + i * w, spr)
        return idx
    items = []
    def needs_big(spr):
        return spr.w > T and any(spr.p[y][x] for y in range(spr.h) for x in range(spr.w) if x < T or y < T)
    def crop(spr):
        if spr.w == T: return spr
        out = Spr()
        for y in range(T):
            for x in range(T): out.p[y][x] = spr.p[y + T][x + T]
        return out
    def item(iid, name, kind, sprites, frameMs=None, file=None, **kw):
        frames = sprites if isinstance(sprites, list) else [sprites]
        big = any(needs_big(f) for f in frames)  # 64x64 canvas only when the object leaves its tile
        frames = frames if big else [crop(f) for f in frames]
        w = h = 2 if big else 1
        d = {'id': iid, 'name': name, 'kind': kind, 'sheet': 'terrain', 'sprite': add(frames, w, h)}
        if len(frames) > 1: d['frames'] = len(frames); d['frameMs'] = frameMs or 250
        if w > 1: d['width'] = w
        if h > 1: d['height'] = h
        d.update(kw)
        if file == 'corpses' and kind == 'common':
            d['decayTime'] = CORPSE_DECAY_MS; d['decayTo'] = CORPSE_DECAY_TO.get(iid, 0)
        items.append((file or KIND_FILES[kind], d))
    # big sprites first so they get aligned room in the sheet
    item(22, 'tree', 'bottom', tree(1), blocking=True)
    item(35, 'pine tree', 'bottom', tree(2, (40, 100, 52), pine=True), blocking=True)
    item(1, 'grass', 'ground', grass(1, GRASS))
    item(2, 'lush grass', 'ground', grass(2, LUSH, (56, 120, 44)))
    item(3, 'dirt', 'ground', dirt(4))
    item(4, 'stone floor', 'ground', stone_floor())
    item(5, 'wooden floor', 'ground', wood_floor())
    s = Spr(); dither(s, SAND, 7)
    item(6, 'sand', 'ground', s)
    item(7, 'water', 'ground', [water(0), water(1), water(2), water(3)], frameMs=350, blocking=True)
    item(8, 'cave floor', 'ground', cave_floor())
    item(20, 'stone wall', 'bottom', block_wall((112, 110, 108), (150, 148, 144), 20, rough=True), blocking=True)
    item(21, 'brick wall', 'bottom', block_wall((150, 72, 52), (168, 150, 130), 21, bricks=True), blocking=True)
    item(23, 'rock', 'bottom', rock(), blocking=True)
    item(24, 'bush', 'bottom', bush(), blocking=True)
    item(25, 'stairs down', 'bottom', stairs(False))
    item(26, 'stairs up', 'bottom', stairs(True))
    item(27, 'ladder', 'bottom', ladder())
    item(28, 'hole', 'bottom', hole())
    item(29, 'teleport', 'bottom', [teleport(i) for i in range(4)], frameMs=150)
    item(30, 'map portal', 'bottom', [portal(i) for i in range(2)], frameMs=300)
    item(31, 'fence', 'bottom', fence(), blocking=True)
    item(32, 'cave wall', 'bottom', block_wall((74, 64, 56), (98, 88, 78), 32, rough=True), blocking=True)
    item(33, 'sign', 'bottom', sign(), blocking=True)
    item(34, 'table', 'bottom', table(), blocking=True, elevation=8)
    item(40, 'flowers', 'border', flowers())
    item(41, 'grass edge', 'border', grass_edge())
    item(42, 'pebbles', 'border', pebbles())
    item(43, 'carpet', 'border', carpet())
    item(44, 'mushrooms', 'border', mushrooms())
    item(60, 'barrel', 'common', barrel(), blocking=True, movable=True)
    item(61, 'chest', 'common', chest(), blocking=True)
    item(62, 'torch', 'common', [torch(i) for i in range(3)], frameMs=160, movable=True)
    item(63, 'mug', 'common', mug(), movable=True, stackable=True)
    item(64, 'gold coin', 'common', coins(), movable=True, stackable=True, description='Shiny gold.')
    item(65, 'apple', 'common', apple(), movable=True, stackable=True, maxStack=20, description='A juicy apple.')
    item(66, 'health potion', 'common', potion(), movable=True, stackable=True, maxStack=25, description='Restores some health.')
    item(67, 'short sword', 'common', short_sword(), movable=True)
    item(68, 'wooden shield', 'common', round_shield(), movable=True)
    item(69, 'leather helmet', 'common', leather_helmet(), movable=True)
    item(70, 'leather armor', 'common', leather_armor(), movable=True)
    item(71, 'leather legs', 'common', leather_legs(), movable=True)
    item(72, 'leather boots', 'common', leather_boots(), movable=True)
    item(73, 'ring of vitality', 'common', ring(), movable=True, description='It pulses with life.')
    item(80, 'archway', 'top', archway())
    item(81, 'roof', 'top', roof())
    item(82, 'tree canopy', 'top', canopy())
    item(90, 'dead rat', 'common', corpse('rat'), file='corpses')
    item(91, 'dead wolf', 'common', corpse('wolf'), file='corpses')
    item(92, 'dead goblin', 'common', corpse('goblin'), file='corpses')
    item(93, 'pile of bones', 'common', corpse('bones'), file='corpses')
    item(94, 'dead spider', 'common', corpse('spider'), file='corpses')
    item(95, 'pool of blood', 'border', corpse('blood'), file='corpses')
    sh.save('Assets/Tilesets/terrain.png')
    write_items(items)

# Asset layout (format version 3): Data/assets.json only lists the files; every file holds any combination of
# sections. Written like Assets::saveItems in the map editor (one element per line), so saving there produces no
# spurious diffs.
KIND_FILES = {'ground': 'ground', 'border': 'borders', 'bottom': 'objects', 'common': 'common', 'top': 'top'}
ITEM_FILES = ['ground', 'borders', 'objects', 'common', 'corpses', 'top']
ASSET_FILES = ['assets/settings.json'] + [f'items/{n}.json' for n in ITEM_FILES] + ['assets/outfits.json',
                                                                                  'assets/animations.json']
SHEETS = {'terrain': ('Assets/Tilesets/terrain.png', 16), 'outfits': ('Assets/Sprites/outfits.png', OUTFIT_COLUMNS),
          'effects': ('Assets/Sprites/effects.png', EFFECT_FRAMES),
          'missiles': ('Assets/Sprites/missiles.png', MISSILE_FRAMES)}  # name: (image, columns of T pixels)
UNSYNCHRONISED = {'torch'}  # each instance starts at a random frame
CORPSE_DECAY_MS = 30000     # corpses decay after this time...
CORPSE_DECAY_TO = {91: 93, 92: 93}  # ...into another item (dead wolf / dead goblin -> pile of bones), else they vanish

def compact(v):
    return json.dumps(v, separators=(',', ':'), ensure_ascii=False)

def write_asset_file(path, content):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    lines = []
    for key, value in content.items():
        if isinstance(value, list) and value and isinstance(value[0], dict):
            body = '[\n' + ',\n'.join('  ' + compact(e) for e in value) + '\n ]'
        else:
            body = compact(value)
        lines.append(' ' + json.dumps(key) + ': ' + body)
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('{\n' + ',\n'.join(lines) + '\n}\n')

def cell_rect(sheet, index):
    columns = SHEETS[sheet][1]
    return {'x': index % columns * T, 'y': index // columns * T}

def sprite_json(sheet, cells, w, h, frame_ms=None, synchronised=True):
    """The sprite of an element: sheet, size in pixels and the top-left pixel of every frame."""
    sprite = {'sheet': sheet, 'size': w * T if w == h else [w * T, h * T]}
    if len(cells) == 1:
        sprite.update(cell_rect(sheet, cells[0]))
        return sprite
    sprite['frames'] = [cell_rect(sheet, c) for c in cells]
    sprite['frameMs'] = frame_ms
    if not synchronised: sprite['isSynchronised'] = False
    return sprite

def write_items(items):
    for name in ITEM_FILES:
        group = []
        for f, d in sorted(((f, d) for f, d in items if f == name), key=lambda e: e[1]['id']):
            w, h, frames = d.pop('width', 1), d.pop('height', 1), d.pop('frames', 1)
            first = d.pop('sprite')
            cells = [first + i * w for i in range(frames)]
            sheet, frame_ms = d.pop('sheet'), d.pop('frameMs', None)
            out = {'id': d.pop('id'), 'name': d.pop('name'), 'kind': d.pop('kind')}
            out['sprite'] = sprite_json(sheet, cells, w, h, frame_ms, out['name'] not in UNSYNCHRONISED)
            out.update(d)  # flags, description, decay
            group.append(out)
        write_asset_file(f'Data/items/{name}.json', {'items': group})

def write_assets():
    """Settings, sheets, outfits, effects and missiles, and the manifest listing every asset file."""
    outfits = []
    for i, (name, fn, index, w, h) in enumerate(outfit_layout()[0]):
        directions = {}
        for direction, direction_name in enumerate(['north', 'east', 'south', 'west']):
            cells = [top_left_cell(index, direction * OUTFIT_FRAMES + f, w, h) for f in range(OUTFIT_FRAMES)]
            directions[direction_name] = {'frames': [cell_rect('outfits', c) for c in cells]}
        outfits.append({'id': i, 'name': name, 'sheet': 'outfits', 'size': w * T if w == h else [w * T, h * T],
                        'directions': directions})
    def anim(i, name, sheet, frames, frame_ms):
        return {'id': i, 'name': name,
                'sprite': sprite_json(sheet, [i * frames + f for f in range(frames)], 1, 1, frame_ms)}
    effects = [anim(i, n, 'effects', EFFECT_FRAMES, 120) for i, n in enumerate(EFFECT_NAMES)]
    missiles = [anim(i, n, 'missiles', MISSILE_FRAMES, 80) for i, n in enumerate(MISSILE_NAMES)]
    write_asset_file('Data/assets/settings.json', {
        'settings': {'tileSize': T, 'defaultMaxStack': 100, 'missileMsPerTile': 60},
        'sheets': {name: image for name, (image, columns) in SHEETS.items()}})
    write_asset_file('Data/assets/outfits.json', {'outfits': outfits})
    write_asset_file('Data/assets/animations.json', {'effects': effects, 'missiles': missiles})
    write_asset_file('Data/assets.json', {'version': 3, 'files': ASSET_FILES})

if __name__ == '__main__':
    import sys
    if '--outfits' in sys.argv:  # only the outfit sheet and the asset index (keeps edited item files)
        gen_outfits(); write_assets()
    else:
        gen_terrain_and_items(); gen_outfits(); gen_effects(); gen_missiles(); write_assets()
    print('assets generated')
