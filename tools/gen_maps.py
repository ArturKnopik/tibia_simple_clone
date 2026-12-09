"""Generates the default world map (one map, no sub-maps) in the game2d-map v1 format (same format the
MapEditor saves). The town lies in the west, the forest directly east of it, joined by the dirt road.
Run: python tools/gen_maps.py"""
import json, os

class M:
    def __init__(s, mid, name, spawn):
        s.d = {'format': 'game2d-map', 'version': 1, 'id': mid, 'name': name, 'spawn': dict(zip('xyz', spawn)),
               'tilesets': ['terrain'], 'metadata': {}, 'permanentChunks': [{'x': 0, 'y': 0}]}
        s.t = {}
    def tile(s, x, y, z):
        return s.t.setdefault((x, y, z), {'x': x, 'y': y, 'z': z, 'items': []})
    def put(s, x, y, z, item):
        s.tile(x, y, z)['items'].append(item)
    def ground(s, x, y, z, gid):
        t = s.tile(x, y, z); t['items'] = [gid] + [i for i in t['items'] if not isinstance(i, int) or i > 8]
    def fill(s, x0, y0, x1, y1, z, gid):
        for x in range(x0, x1 + 1):
            for y in range(y0, y1 + 1): s.ground(x, y, z, gid)
    def box(s, x0, y0, x1, y1, z, wall, gaps=()):
        for x in range(x0, x1 + 1):
            for y in (y0, y1):
                if (x, y) not in gaps: s.put(x, y, z, wall)
        for y in range(y0 + 1, y1):
            for x in (x0, x1):
                if (x, y) not in gaps: s.put(x, y, z, wall)
    def flag(s, x0, y0, x1, y1, z, f):
        for x in range(x0, x1 + 1):
            for y in range(y0, y1 + 1):
                t = s.tile(x, y, z); t['flags'] = t.get('flags', 0) | f
    def save(s, path):
        tiles = sorted(s.t.values(), key=lambda t: (t['z'], t['y'], t['x']))
        head = ',\n'.join(' %s: %s' % (json.dumps(k), json.dumps(v)) for k, v in s.d.items())
        body = ',\n'.join('  ' + json.dumps(t) for t in tiles)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        open(path, 'w').write('{\n' + head + ',\n "tiles": [\n' + body + '\n ]\n}\n')

def tr(kind, x, y, z):
    return {'type': kind, 'x': x, 'y': y, 'z': z}

TOWN_W, TOWN_H = 48, 40
FOREST_X, FOREST_W, FOREST_H = TOWN_W, 32, 32  # the forest starts right after the town's east border
ROAD_GAP = range(14, 18)                         # rows where the road passes the town/forest tree line

def town(m):
    W, H = TOWN_W, TOWN_H
    m.fill(0, 0, W - 1, H - 1, 7, 1)
    for x in range(0, W, 5):
        for y in range(0, H, 7): m.ground((x * 3) % W, (y + x) % H, 7, 2)
    # border trees
    for x in range(W):
        for y in (0, H - 1): m.put(x, y, 7, 22)
    for y in range(1, H - 1):
        m.put(0, y, 7, 22)
        if y not in ROAD_GAP: m.put(W - 1, y, 7, 22)
    # lake
    for x in range(30, 40):
        for y in range(26, 34):
            if (x - 35) ** 2 / 25 + (y - 30) ** 2 / 16 <= 1: m.ground(x, y, 7, 7)
    # dirt road
    m.fill(4, 14, 43, 15, 7, 3)
    m.fill(20, 4, 21, 35, 7, 3)
    for x in range(5, 18, 3): m.put(x, 16, 7, 40)
    # house with wooden floor, door at bottom, roof shown on top layer over door
    m.fill(5, 4, 12, 10, 7, 5)
    m.box(5, 4, 12, 10, 7, 21, gaps={(8, 10)})
    m.put(8, 10, 7, 80)
    m.put(7, 6, 7, 34); m.put(7, 6, 7, 63); m.put(10, 6, 7, 61); m.put(10, 8, 7, 43); m.put(6, 8, 7, 62)
    m.put(9, 12, 7, {'id': 33, 'actionId': 1001})
    # stone tower: stairs up to floor 6. Upper floors are drawn one tile up-left (perspective), so the
    # stairs-up (31,6,7) and the stairs-down above it (32,7,6) share the same screen spot and walking
    # onto them continues the step on the other floor.
    m.fill(28, 4, 34, 10, 7, 4)
    m.box(28, 4, 34, 10, 7, 20, gaps={(31, 10)})
    m.put(31, 6, 7, {'id': 26, 'transition': tr('stairs', 32, 6, 6)})
    m.put(29, 9, 7, 60); m.put(33, 9, 7, 60)
    # floor 6 (tower top)
    m.fill(28, 4, 34, 10, 6, 4)
    m.box(28, 4, 34, 10, 6, 31)
    m.put(32, 7, 6, {'id': 25, 'transition': tr('stairs', 31, 7, 7)})
    m.put(33, 8, 6, 62); m.put(29, 6, 6, 63)
    m.put(30, 9, 6, {'id': 61, 'actionId': 2001})
    # hole to the cave (floor 8) and a ladder back up
    m.put(14, 22, 7, 42)
    m.put(14, 21, 7, {'id': 28, 'transition': tr('floorchange', 13, 20, 8)})  # same screen spot one floor down
    m.fill(8, 17, 22, 27, 8, 8)
    m.box(8, 17, 22, 27, 8, 32)
    m.put(15, 21, 8, {'id': 27, 'transition': tr('ladder', 15, 22, 7)})
    for (x, y) in [(10, 19), (12, 25), (19, 20), (17, 24)]: m.put(x, y, 8, 23)
    m.put(11, 22, 8, 44); m.put(18, 22, 8, 44)
    m.put(20, 25, 8, {'id': 29, 'transition': tr('teleport', 12, 12, 7)})
    m.put(9, 18, 8, {'id': 61, 'actionId': 2002})
    # the road continues east into the forest
    m.fill(44, 14, W - 1, 17, 7, 3)
    # teleport pad near the spawn -> lake shore
    m.put(16, 10, 7, {'id': 29, 'transition': tr('teleport', 30, 24, 7)})
    # protection zone around the spawn/temple square and inside the house (no combat, monsters stay out)
    m.flag(9, 11, 15, 13, 7, 1)
    m.flag(6, 5, 11, 9, 7, 1)
    # a few pine trees and flowers around town
    for (x, y) in [(4, 30), (8, 34), (14, 33), (26, 36), (43, 30), (44, 22), (25, 8)]: m.put(x, y, 7, 35)

def forest(m):
    ox, W, H = FOREST_X, FOREST_W, FOREST_H
    m.fill(ox, 0, ox + W - 1, H - 1, 7, 2)
    for x in range(W):
        for y in (0, H - 1): m.put(ox + x, y, 7, 22)
    for y in range(1, H - 1):
        if y not in ROAD_GAP: m.put(ox, y, 7, 22)
        m.put(ox + W - 1, y, 7, 22)
    import random
    rnd = random.Random(7)
    for _ in range(70):
        x, y = rnd.randrange(2, 30), rnd.randrange(2, 30)
        if abs(y - 16) <= 1 or (x < 8 and abs(y - 16) < 4): continue
        m.put(ox + x, y, 7, rnd.choice([22, 35, 22, 24, 23]))
        if rnd.random() < 0.3 and y > 1: pass
    for _ in range(40):
        x, y = rnd.randrange(2, 30), rnd.randrange(2, 30)
        m.put(ox + x, y, 7, rnd.choice([40, 44, 42]))
    m.fill(ox, 15, ox + W - 2, 17, 7, 3)  # the road from town runs on to the east border
    m.put(ox + 25, 16, 7, {'id': 61, 'actionId': 3001})

def world():
    m = M('world', 'Aldwyn', (12, 12, 7))
    town(m)
    forest(m)
    m.save('Maps/world.json')

if __name__ == '__main__':
    world(); print('map generated')
