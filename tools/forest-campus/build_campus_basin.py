"""Build the campus basin and seed its mixed woodland perimeter from the existing level trees."""
import json
import math
import random
import struct
import zlib
from pathlib import Path

CONTENT = Path(__file__).resolve().parents[2] / 'game/content'
# The outer skirt is scenery beyond the playable clearing and hardwood belt.
HALF_X, HALF_Z = 70, 62


def foothill_distance(x, z):
    return max(abs(x) - 49, abs(z) - 41)


def height(x, z):
    distance = foothill_distance(x, z)
    if distance <= 0:
        return -.015
    angle = math.atan2(z / HALF_Z, x / HALF_X)
    ridge = 10.8 + 2.0 * math.sin(7 * angle) + .9 * math.cos(13 * angle)
    peak = 14 + 4.7 * math.cos(8 * angle + .4) + 3.2 * math.sin(15 * angle)
    t = distance / ridge if distance < ridge else (21 - distance) / (21 - ridge)
    t = max(0, min(1, t))
    return -.015 + peak * t * t * (3 - 2 * t)


def grass_png():
    # Wrap the paper-cut triangles at the edges so adjacent tiles share a seam.
    size = 192
    rng = random.Random(731)
    base = (145, 193, 103)
    pixels = bytearray(base * (size * size))
    colors = [(155, 201, 109), (132, 183, 96), (165, 204, 117)]
    for row in range(5):
        for col in range(5):
            cx = (col + rng.random()) * size / 5
            cy = (row + rng.random()) * size / 5
            width = rng.uniform(5, 11)
            length = rng.uniform(5, 10)
            lean = rng.uniform(-4, 4)
            sign = rng.choice([-1, 1])
            color = bytes(rng.choice(colors))
            for dy in range(math.ceil(length)):
                t = (dy + .5) / length
                center = cx + lean * t
                span = width * (1 - t) / 2
                y = (round(cy) + sign * dy) % size
                for x in range(math.ceil(center - span), math.ceil(center + span)):
                    index = 3 * (y * size + x % size)
                    pixels[index:index + 3] = color
    return rgb_png(size, size, pixels)


def rgb_png(width, height, pixels):
    def chunk(tag, data):
        return struct.pack('>I', len(data)) + tag + data + struct.pack('>I', zlib.crc32(tag + data))
    stride = width * 3
    rows = b''.join(b'\0' + pixels[i:i + stride] for i in range(0, len(pixels), stride))
    header = struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0)
    return b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', header) + chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b'')



def build_ground():
    binary = bytearray()
    views, accessors = [], []

    def view(data):
        binary.extend(bytes(-len(binary) % 4))
        views.append({'buffer': 0, 'byteOffset': len(binary), 'byteLength': len(data)})
        binary.extend(data)
        return len(views) - 1

    def accessor(rows, fmt, kind, component):
        pack = struct.Struct('<' + fmt).pack
        accessors.append({'bufferView': view(b''.join(pack(*row) for row in rows)),
                          'componentType': component, 'count': len(rows), 'type': kind})
        return len(accessors) - 1

    positions, normals, uvs, indices = [], [], [], []
    ridge_uvs, ridge_indices = [], []
    stride = 2 * HALF_X + 1
    for z in range(-HALF_Z, HALF_Z + 1):
        for x in range(-HALF_X, HALF_X + 1):
            positions.append((x, height(x, z), z))
            nx = height(x - .5, z) - height(x + .5, z)
            nz = height(x, z - .5) - height(x, z + .5)
            norm = math.hypot(nx, 1, nz)
            normals.append((nx / norm, 1 / norm, nz / norm))
            uvs.append((x / 3.6, z / 3.6))
            # Sample the elevation palette from grassy foothills to exposed stone.
            elevation = max(0, min(1, positions[-1][1] / 21))
            ridge_uvs.append(((.5 + 4 * elevation) / 5, .5))
            if x < HALF_X and z < HALF_Z:
                i = len(positions) - 1
                faces = ridge_indices if foothill_distance(x + .5, z + .5) > 0 else indices
                faces.extend((i, i + stride, i + 1, i + 1, i + stride, i + stride + 1))
    pos = accessor(positions, '3f', 'VEC3', 5126)
    accessors[pos].update(min=list(map(min, zip(*positions))), max=list(map(max, zip(*positions))))
    attrs = {'POSITION': pos, 'NORMAL': accessor(normals, '3f', 'VEC3', 5126),
             'TEXCOORD_0': accessor(uvs, '2f', 'VEC2', 5126)}
    faces = accessor([(i,) for i in indices], 'H', 'SCALAR', 5123)
    ridge_attrs = dict(attrs, TEXCOORD_0=accessor(ridge_uvs, '2f', 'VEC2', 5126))
    ridge_faces = accessor([(i,) for i in ridge_indices], 'H', 'SCALAR', 5123)
    image = view(grass_png())
    palette = bytes([145,193,103, 103,147,108, 93,127,123, 115,139,145, 156,169,169])
    ridge_image = view(rgb_png(5, 1, palette))
    doc = {'asset': {'version': '2.0'}, 'scene': 0, 'scenes': [{'nodes': [0]}],
           'nodes': [{'mesh': 0, 'name': 'Campus basin'}],
           'meshes': [{'primitives': [{'attributes': attrs, 'indices': faces, 'material': 0},
               {'attributes': ridge_attrs, 'indices': ridge_faces, 'material': 1}]}],
           'materials': [{'name': 'Triangle meadow', 'pbrMetallicRoughness': {
               'baseColorTexture': {'index': 0}, 'metallicFactor': 0, 'roughnessFactor': 1}},
               {'name': 'Mountain ridge', 'pbrMetallicRoughness': {
                   'baseColorTexture': {'index': 1}, 'metallicFactor': 0, 'roughnessFactor': 1}}],
           'textures': [{'sampler': 0, 'source': 0}, {'sampler': 1, 'source': 1}], 'samplers': [{'wrapS': 10497, 'wrapT': 10497},
               {'magFilter': 9729, 'minFilter': 9729, 'wrapS': 33071, 'wrapT': 33071}],
           'images': [{'name': 'Meadow triangles', 'mimeType': 'image/png', 'bufferView': image},
               {'name': 'Foothills to stone', 'mimeType': 'image/png', 'bufferView': ridge_image}],
           'accessors': accessors, 'bufferViews': views, 'buffers': [{'byteLength': len(binary)}]}
    header = json.dumps(doc, separators=(',', ':')).encode()
    header += b' ' * (-len(header) % 4)
    binary.extend(bytes(-len(binary) % 4))
    blob = struct.pack('<4sII', b'glTF', 2, 28 + len(header) + len(binary))
    blob += struct.pack('<I4s', len(header), b'JSON') + header
    blob += struct.pack('<I4s', len(binary), b'BIN\0') + binary
    (CONTENT / 'campus/campus_basin.glb').write_bytes(blob)


def place_perimeter():
    path = CONTENT / 'start.json'
    level = json.loads(path.read_text(encoding='utf-8'))
    rng = random.Random(854)
    planting = random.Random(1759)
    trees = [obj for obj in level['objects'] if obj['id'].startswith('forest-tree-')]
    # Stratify the four sides in three belts. Keep each tree editable in the level.
    for index, tree in enumerate(trees):
        belt = index % 3
        count = len(trees[belt::3])
        hx, hz = 42 + 2.6 * belt, 34 + 2.6 * belt
        along = (index // 3 + rng.uniform(.05, .95)) / count * 4 * (hx + hz)
        if along < 2 * hx:
            x, z = along - hx, -hz
        elif along < 2 * (hx + hz):
            x, z = hx, along - 2 * hx - hz
        elif along < 4 * hx + 2 * hz:
            x, z = 3 * hx + 2 * hz - along, hz
        else:
            x, z = -hx, 4 * hx + 3 * hz - along
        x += rng.uniform(-.8, .8)
        z += rng.uniform(-.8, .8)
        assert foothill_distance(x, z) < 0
        tree['transform']['position'] = [round(x, 4), height(x, z), round(z, 4)]
        # Groves span adjacent belts, with more cedars toward the foothills.
        angle = math.atan2(z / hz, x / hx)
        grove = .19 * math.cos(5 * angle + .4) + .09 * math.sin(9 * angle)
        if planting.random() < .21 + .20 * belt + grove:
            young_share = .32 if belt == 0 else .12
            growth = planting.random() / young_share
            if growth < .18:
                stage = 'seedling'
            elif growth < .45:
                stage = 'sapling'
            elif growth < 1:
                stage = 'young'
            else:
                stage = 'mature'
            asset = f'flora/cedar_{stage}.glb'
            scale = planting.uniform(1.04, 1.22) if growth < 1 else planting.uniform(1.24, 1.60)
        else:
            asset = 'campus/trees/hardwood_distant.glb' if belt else 'campus/trees/hardwood.glb'
            scale = planting.uniform(.87, 1.09)
        tree['properties']['asset'] = asset
        tree['transform']['scale'] = [round(scale, 4)] * 3
    ground = next(obj for obj in level['objects'] if obj['id'] == 'forest-mesh')
    ground['properties']['asset'] = 'campus/campus_basin.glb'
    path.write_text(json.dumps(level, indent=2) + '\n', encoding='utf-8', newline='\r\n')


if __name__ == '__main__':
    build_ground()
    place_perimeter()
