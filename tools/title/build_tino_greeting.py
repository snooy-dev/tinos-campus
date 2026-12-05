"""Run with Blender --background --factory-startup --python tools/title/build_tino_greeting.py."""

import json
import math
from collections import Counter
from pathlib import Path

import bpy
from mathutils import Matrix, Quaternion, Vector
from mathutils.bvhtree import BVHTree
from mathutils.geometry import barycentric_transform
from mathutils.kdtree import KDTree

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / 'game/content/tino.glb'
BLEND = ROOT / 'art/title/tino_greeting.blend'
EXPORT = ROOT / 'game/content/title/tino_wave.glb'
PREVIEW = ROOT / 'build/title'


def tilt(bone, axis, degrees):
    current = bone.matrix.copy()
    rotation = Quaternion(Vector(axis), math.radians(degrees)) @ current.to_quaternion()
    bone.matrix = Matrix.LocRotScale(current.translation, rotation, Vector((1, 1, 1)))
    bpy.context.view_layer.update()


def repair_arms(rig, body):
    def transition(start, end, value):
        t = min(1.0, max(0.0, (value - start) / (end - start)))
        return t * t * (3.0 - 2.0 * t)

    sides = (('Left', 1), ('Right', -1))
    bpy.context.view_layer.objects.active = rig
    bpy.ops.object.mode_set(mode='EDIT')
    for side, sign in sides:
        shoulder, upper_arm, forearm = (
            rig.data.edit_bones['mixamorig:' + side + suffix]
            for suffix in ('Shoulder', 'Arm', 'ForeArm')
        )
        shoulder.head = (sign * .09, -.07, .55)
        shoulder.tail = upper_arm.head = (sign * .215, -.085, .54)
        upper_arm.tail = forearm.head
    upper_arm = rig.data.edit_bones['mixamorig:RightArm']
    cap = rig.data.edit_bones.new('TinoShoulderCap')
    cap.parent = upper_arm.parent
    cap.head = upper_arm.head + Vector((0, 0, .012))
    cap.tail = cap.head + upper_arm.tail - upper_arm.head
    cap.roll = upper_arm.roll
    bpy.ops.object.mode_set(mode='OBJECT')
    bpy.context.view_layer.update()

    to_rig = rig.matrix_world.inverted() @ body.matrix_world
    positions = [to_rig @ vertex.co for vertex in body.data.vertices]
    neighbors = KDTree(len(positions))
    for index, position in enumerate(positions):
        neighbors.insert(position, index)
    neighbors.balance()

    for side, sign in sides:
        names = ['mixamorig:' + side + suffix for suffix in ('Shoulder', 'Arm', 'ForeArm', 'Hand')]
        group_indices = [body.vertex_groups[name].index for name in names]
        envelope = [sum(group.weight for group in vertex.groups if group.group in group_indices)
                    for vertex in body.data.vertices]

        for vertex, position, arm_influence in zip(body.data.vertices, positions, envelope):
            if sign * position.x <= 0:
                continue

            upper = transition(.109, .30, sign * position.x)
            # Sample rest positions so both copies of a UV seam receive the same transition.
            samples = [(envelope[index], 1.0 - distance / .035)
                       for _, index, distance in neighbors.find_range(position, .035)]
            neighborhood = sum(weight * factor for weight, factor in samples) / sum(
                factor for _, factor in samples
            )
            influence = .35 * arm_influence + .65 * neighborhood
            # Let the upper chest rise into the shoulder cap when the clavicle elevates.
            cap = math.exp(-((sign * position.x - .175) / .095) ** 2
                           - ((position.z - .56) / .085) ** 2
                           - ((position.y + .07) / .16) ** 2)
            influence += (1.0 - influence) * .72 * cap
            other_scale = (1.0 - influence) / max(1.0 - arm_influence, .00001)
            weights = {group.group: group.weight for group in vertex.groups}
            updated = {index: weight * other_scale for index, weight in weights.items()
                       if index not in group_indices}
            # Each rounded limb has one segment. Blend only where it joins the body.
            rigid_tip = transition(.30, .375, sign * position.x)
            for index in updated:
                updated[index] *= 1.0 - rigid_tip
            updated[group_indices[0]] = influence * (1.0 - upper) * (1.0 - rigid_tip)
            updated[group_indices[1]] = influence * upper * (1.0 - rigid_tip) + rigid_tip

            strongest = sorted(updated, key=updated.get, reverse=True)[:4]
            total = sum(updated[index] for index in strongest)
            for index in weights:
                body.vertex_groups[index].remove([vertex.index])
            for index in strongest:
                weight = updated[index] / total
                if weight > .00001:
                    body.vertex_groups[index].add([vertex.index], weight, 'REPLACE')


def repair_back(body):
    def ramp(low, high, value):
        t = min(1.0, max(0.0, (value - low) / (high - low)))
        return t * t * (3.0 - 2.0 * t)

    groups = body.vertex_groups
    spine, neck, head = (groups['mixamorig:' + name].index for name in ('Spine2', 'Neck', 'Head'))
    for vertex in body.data.vertices:
        x, y, z = vertex.co
        mask = (ramp(.005, .07, y) * (1.0 - ramp(.072, .17, abs(x)))
                * ramp(.30, .39, z) * (1.0 - ramp(.52, .64, z)))
        if mask < .0001:
            continue
        # The rear midline bends with the spine and neck, away from the shoulder girdle.
        blend = ramp(.37, .76, z)
        weights = {entry.group: (1.0 - mask) * entry.weight for entry in vertex.groups}
        for group, fraction in ((spine, (1.0 - blend) ** 2), (neck, 2 * blend * (1 - blend)),
                                (head, blend ** 2)):
            weights[group] = weights.get(group, 0.0) + mask * fraction
        strongest = sorted(weights, key=weights.get, reverse=True)[:4]
        total = sum(weights[i] for i in strongest)
        for group in [entry.group for entry in vertex.groups]:
            groups[group].remove([vertex.index])
        for group in strongest:
            if weights[group] > 0:
                groups[group].add([vertex.index], weights[group] / total, 'REPLACE')


def bind_head(body):
    face_material = next(index for index, slot in enumerate(body.material_slots)
                         if slot.material.name == 'Tino_Face_Replaceable')
    face = {i for polygon in body.data.polygons if polygon.material_index == face_material
            for i in polygon.vertices}
    jaw = min(body.data.vertices[i].co.z for i in face)
    head = body.vertex_groups['mixamorig:Head']
    for vertex in body.data.vertices:
        # Only the neck blends. The painted face and surrounding skull move as one piece.
        t = min(1.0, max(0.0, (vertex.co.z - jaw + .065) / .065))
        if t <= 0:
            continue
        blend = t * t * (3 - 2 * t)
        previous = {g.group: g.weight for g in vertex.groups}
        weights = {i: w * (1 - blend) for i, w in previous.items()}
        weights[head.index] = weights.get(head.index, 0.0) + blend
        keep = sorted(weights, key=weights.get, reverse=True)[:4]
        total = sum(weights[i] for i in keep)
        for i in previous:
            body.vertex_groups[i].remove([vertex.index])
        for i in keep:
            if weights[i] > 0:
                body.vertex_groups[i].add([vertex.index], weights[i] / total, 'REPLACE')
    return jaw


def bind_horns(rig, body, horns):
    horn_coords = [horns.matrix_world @ vertex.co for vertex in horns.data.vertices]
    neighbors = [set() for _ in horn_coords]
    for edge in horns.data.edges:
        a, b = edge.vertices
        neighbors[a].add(b)
        neighbors[b].add(a)

    # The glTF splits coincident vertices at UV and normal seams.
    points = KDTree(len(horn_coords))
    for index, coord in enumerate(horn_coords):
        points.insert(coord, index)
    points.balance()
    for index, coord in enumerate(horn_coords):
        neighbors[index].update(other for _, other, _ in points.find_range(coord, 1e-5))

    islands = []
    unvisited = set(range(len(horn_coords)))
    while unvisited:
        first = min(unvisited)
        island = [first]
        unvisited.remove(first)
        for index in island:
            adjacent = neighbors[index] & unvisited
            island.extend(sorted(adjacent))
            unvisited.difference_update(adjacent)
        islands.append(island)
    lowest = min(islands, key=lambda island: sum(horn_coords[i].z for i in island) / len(island))

    body_coords = [body.matrix_world @ vertex.co for vertex in body.data.vertices]
    body.data.calc_loop_triangles()
    triangles = [triangle.vertices[:] for triangle in body.data.loop_triangles]
    surface = BVHTree.FromPolygons(body_coords, triangles, all_triangles=True)
    weight_basis = [Vector((1, 0, 0)), Vector((0, 1, 0)), Vector((0, 0, 1))]
    deform_groups = {
        group.index: group.name for group in body.vertex_groups
        if group.name in rig.data.bones and rig.data.bones[group.name].use_deform
    }

    cap = []
    weights = Counter()
    for index in lowest:
        coord = horn_coords[index]
        point, normal, face, _ = surface.find_nearest(coord)
        if (coord - point).dot(normal) >= 0:
            continue
        cap.append(coord)
        ids = triangles[face]
        barycentric = barycentric_transform(
            point, *(body_coords[i] for i in ids), *weight_basis
        )
        for fraction, vertex in zip(barycentric, ids):
            for group in body.data.vertices[vertex].groups:
                if group.group in deform_groups:
                    weights[deform_groups[group.group]] += max(0, fraction) * group.weight

    strongest = [(name, weight) for name, weight in weights.most_common(4) if weight > 0]
    total = sum(weight for _, weight in strongest)
    assert total > 0, 'Lowest dorsal horn has no weighted body contact'

    name = 'TinoDorsalHorn4'
    root = 'TinoDorsalHorn4Root'
    center = rig.matrix_world.inverted() @ (sum(cap, Vector()) / len(cap))
    rig.select_set(True)
    bpy.context.view_layer.objects.active = rig
    bpy.ops.object.mode_set(mode='EDIT')
    for bone_name in (name, root):
        bone = rig.data.edit_bones.new(bone_name)
        bone.head = center
        bone.tail = center + Vector((0, 0.06, 0))
    bpy.ops.object.mode_set(mode='OBJECT')

    # The rigid follower preserves the horn's shape. The root follows the skin's linear displacement.
    for bone_name in (name, root):
        constraint = rig.pose.bones[bone_name].constraints.new(type='ARMATURE')
        constraint.use_deform_preserve_volume = bone_name == name
        for bone, weight in strongest:
            target = constraint.targets.new()
            target.target = rig
            target.subtarget = bone
            target.weight = weight / total

    location = rig.pose.bones[name].constraints.new(type='COPY_LOCATION')
    location.target = rig
    location.subtarget = root
    location.target_space = 'POSE'
    location.owner_space = 'POSE'

    horns.vertex_groups.clear()
    horns.vertex_groups.new(name='mixamorig:Head').add(
        [i for island in islands if island is not lowest for i in island], 1, 'REPLACE'
    )
    horns.vertex_groups.new(name=name).add(lowest, 1, 'REPLACE')
    for index in lowest:
        horns.data.vertices[index].co.y -= .004
    horns.data.update()


def bind_shoulder_cap(body, jaw):
    # The cap shares the socket rotation before the upper arm takes full weight.
    # Keep the hand, face, and existing arm hierarchy on their original tracks.
    groups = body.vertex_groups
    upper = groups['mixamorig:RightArm'].index
    cap = groups.new(name='TinoShoulderCap').index
    for vertex in body.data.vertices:
        x, y, z = vertex.co
        if not (-.375 < x < -.11 and -.24 < y < .12 and .30 < z < jaw):
            continue
        weights = {group.group: group.weight for group in vertex.groups}
        arm = weights.get(upper, 0)
        upper_surface = (z - (.485 + .6 * (x + .25))) / .085
        t = min(1.0, max(0.0, upper_surface))
        shared = .65 * t*t*(3 - 2*t) * min(arm, 1 - arm)
        if shared < .0001:
            continue
        for index in weights:
            if index != upper:
                weights[index] *= (1 - arm - shared) / (1 - arm)
        weights[upper] -= shared
        weights[cap] = 2 * shared
        keep = sorted(weights, key=weights.get, reverse=True)[:4]
        total = sum(weights[index] for index in keep)
        for group in tuple(entry.group for entry in vertex.groups):
            groups[group].remove([vertex.index])
        for index in keep:
            if weights[index] > 0:
                groups[index].add([vertex.index], weights[index] / total, 'REPLACE')


def restore_arm_sections(rest, posed, triangles):
    import numpy as np

    # Compare the same material loops in bind space and pose space. Restore
    # their cross-sectional area perpendicular to the limb, keeping the tips fixed.
    stations = np.linspace(-.38, -.28, 9)
    centers = []
    normals = []
    scales = []
    ring = rest[triangles]
    for station in stations:
        keep = ((ring[:, :, 0].min(axis=1) < station) &
                (ring[:, :, 0].max(axis=1) >= station) & (ring[:, :, 2].min(axis=1) > .26))
        faces = triangles[keep]
        cuts = []
        for points in (rest, posed):
            segment = []
            for start, stop in ((0, 1), (1, 2), (2, 0)):
                a, b = faces[:, start], faces[:, stop]
                forward = rest[a, 0] < station
                crossed = forward != (rest[b, 0] < station)
                a, b = a[crossed], b[crossed]
                t = (station - rest[a, 0]) / (rest[b, 0] - rest[a, 0])
                segment.append((np.flatnonzero(crossed), forward[crossed],
                                points[a] + t[:, None] * (points[b] - points[a])))
            ends = np.empty((len(faces), 2, 3))
            for ids, side, positions in segment:
                ends[ids, side.astype(int)] = positions
            cuts.append(ends)
        area_vectors = [np.cross(e[:, 0], e[:, 1]).sum(axis=0) for e in cuts]
        area = np.linalg.norm(area_vectors, axis=1)
        lengths = np.linalg.norm(cuts[0][:, 1] - cuts[0][:, 0], axis=1)
        centers.append(np.average(cuts[1].mean(axis=1), axis=0, weights=lengths))
        normals.append(area_vectors[1] / max(area[1], 1e-9))
        scales.append(np.clip(np.sqrt(.98 * area[0] / max(area[1], 1e-9)), 1, 1.23))
    x = rest[:, 0]
    center = np.column_stack([np.interp(x, stations, v) for v in np.array(centers).T])
    normal = np.column_stack([np.interp(x, stations, v) for v in np.array(normals).T])
    normal /= np.maximum(np.linalg.norm(normal, axis=1), 1e-9)[:, None]
    radius = posed - center
    radius -= np.sum(radius * normal, axis=1)[:, None] * normal
    taper = np.clip((-.235 - x) / .045, 0, 1) * np.clip((x + .38) / .018, 0, 1)
    taper *= np.clip((rest[:, 2] - .26) / .055, 0, 1)
    depth_axis = np.array([0., 1., 0.]) - normal[:, 1, None] * normal
    depth_axis /= np.maximum(np.linalg.norm(depth_axis, axis=1), 1e-9)[:, None]
    signed_depth = np.sum(radius * depth_axis, axis=1)[:, None]

    scale = np.interp(x, stations, scales)
    # Restore most of the volume in depth, so the medial rim remains clear of the chest.
    depth_offset = 1.8 * np.maximum(signed_depth, 0) + .2 * np.minimum(signed_depth, 0)
    expansion = (scale**2 - 1)[:, None] * depth_offset * depth_axis
    return posed + (taper*taper*(3-2*taper))[:, None] * expansion


def round_socket_surface(body, posed, strength):
    import numpy as np
    import openvdb

    body.data.calc_loop_triangles()
    triangles = np.array([tri.vertices[:] for tri in body.data.loop_triangles], dtype=np.int32)
    cell = .006
    radius = .040
    transform = openvdb.createLinearTransform(voxelSize=cell)
    field = openvdb.FloatGrid.createLevelSetFromPolygons(
        posed.astype(np.float32), triangles=triangles, transform=transform)
    active = np.flatnonzero(strength > 0)
    margin = int(4 * radius / cell) + 3
    lo = np.floor(posed[active].min(axis=0) / cell).astype(int) - margin
    hi = np.ceil(posed[active].max(axis=0) / cell).astype(int) + margin
    origin = tuple(map(int, lo))
    samples = np.empty(tuple(hi - lo + 1), np.float32)
    field.copyToArray(samples, ijk=origin)
    density = np.clip(.5 - samples / cell, 0, 1)
    for axis in range(3):
        shape = [1, 1, 1]
        shape[axis] = density.shape[axis]
        frequency = np.fft.fftfreq(shape[axis]).reshape(shape)
        gaussian = np.exp(-2 * (np.pi * radius * frequency / cell)**2)
        density = np.fft.ifft(np.fft.fft(density, axis=axis) * gaussian, axis=axis).real
    target = openvdb.FloatGrid()
    target.transform = transform
    target.copyFromArray(density.astype(np.float32), ijk=origin)
    points, tris, quads = target.convertToPolygons(isovalue=.46)
    surface = BVHTree.FromPolygons(points.tolist(), tris.tolist() + quads.tolist())

    edges = np.array([edge.vertices[:] for edge in body.data.edges])
    a = np.concatenate((edges[:, 0], edges[:, 1]))
    b = np.concatenate((edges[:, 1], edges[:, 0]))
    rest = np.array([v.co[:] for v in body.data.vertices])
    w = 1 / np.maximum(.008, np.linalg.norm(rest[a] - rest[b], axis=1))
    w /= np.bincount(a, w, minlength=len(rest))[a]
    fitted = posed.copy()
    for _ in range(110):
        neighbors = np.zeros_like(fitted)
        np.add.at(neighbors, a, w[:, None] * fitted[b])
        relaxed = .35 * fitted[active] + .65 * neighbors[active]
        nearest = np.array([surface.find_nearest(Vector(p))[0] for p in relaxed])
        fitted[active] = posed[active] + strength[active, None] * (nearest - posed[active])
    # On the compressed rim several rest rings can project onto the same
    # point. Keep their ordering along the shoulder when sampling the cap.
    shoulder = np.array((-.265, -.095, .59))
    center = posed[np.argmin(np.linalg.norm(rest - shoulder, axis=1))]
    upper = rest[:, 2] - (.53 + .65 * (rest[:, 0] + .265))
    def ramp(t):
        t = np.clip(t, 0, 1)
        return t*t*(3 - 2*t)
    band = strength * ramp((upper + .018) / .050)
    band *= ramp((rest[:, 0] + .383) / .042) * ramp((-.162 - rest[:, 0]) / .045)
    stretch = np.array([12., 2., 1.])
    rim = BVHTree.FromPolygons((points * stretch).tolist(), tris.tolist() + quads.tolist())
    for i in np.flatnonzero(band > 0):
        guide = fitted[i].copy()
        guide[0] = center[0] + .43 * (rest[i, 0] + .265)
        guide[1] = .75 * fitted[i, 1] + .25 * (rest[i, 1] + .008)
        hit = rim.find_nearest(Vector(guide * stretch))[0]
        fitted[i] += band[i] * (np.asarray(hit) / stretch - fitted[i])
    for _ in range(12):
        neighbors = np.zeros_like(fitted)
        np.add.at(neighbors, a, w[:, None] * fitted[b])
        fitted += .45 * strength[:, None] * (neighbors - fitted)
    expansion = restore_arm_sections(rest, fitted, triangles) - fitted
    original_expansion = expansion.copy()
    for _ in range(9):
        average = np.zeros_like(fitted)
        np.add.at(average, a, w[:, None] * expansion[b])
        expansion += .55 * (average - expansion)
    return fitted + .65 * original_expansion + .35 * expansion


def shape_raised_shoulder(body, rig, frame, name, low, mid, high):
    import numpy as np

    bpy.context.scene.frame_set(frame)
    evaluated = body.evaluated_get(bpy.context.evaluated_depsgraph_get())
    posed = np.array([v.co[:] for v in evaluated.data.vertices])
    vertices = body.data.vertices
    rest = np.array([v.co[:] for v in vertices])
    face = next(i for i, material in enumerate(body.data.materials) if material.name == 'Tino_Face_Replaceable')
    face_ids = sorted({i for p in body.data.polygons if p.material_index == face for i in p.vertices})
    tree = KDTree(len(face_ids))
    for index in face_ids:
        tree.insert(Vector(posed[index]), index)
    tree.balance()
    distance = np.array([tree.find(Vector(p))[2] for p in posed])
    center = posed[np.argmin(np.linalg.norm(rest - (-.265, -.095, .59), axis=1))]

    def smooth(value):
        t = np.clip(value, 0, 1)
        return t*t*(3 - 2*t)

    extent = np.linalg.norm((posed - center) / (.145, .21, .16), axis=1)
    strength = smooth((1.55 - extent) / .70) * smooth(distance / .07)
    strength *= smooth((rest[:, 0] + .375) / .047) * smooth((-rest[:, 0] - .085) / .05)
    corrected = round_socket_surface(body, posed, strength)
    key = body.shape_key_add(name=name, from_mix=False)
    matrices = {g.index: (rig.pose.bones[g.name].matrix @ rig.data.bones[g.name].matrix_local.inverted()).to_3x3()
                for g in body.vertex_groups if g.name in rig.pose.bones}
    for i in np.flatnonzero(strength > 0):
        v = vertices[int(i)]
        skin = Matrix(((0, 0, 0), (0, 0, 0), (0, 0, 0)))
        for g in v.groups:
            skin += matrices[g.group] * g.weight
        key.data[v.index].co += skin.inverted_safe() @ Vector(corrected[i] - posed[i])

    # Measure upper-arm elevation in armature space so edits to the pose also drive the fold.
    driver = key.driver_add('value').driver
    # RNA matrix property paths index the column before the row.
    for name, bone in [('elbow', 'RightForeArm'), ('shoulder', 'RightArm')]:
        variable = driver.variables.new()
        variable.name = name
        variable.type = 'SINGLE_PROP'
        variable.targets[0].id = rig
        variable.targets[0].data_path = f'pose.bones["mixamorig:{bone}"].matrix[3][2]'
    length = rig.data.bones['mixamorig:RightArm'].length
    elevation = f'((elbow - shoulder) / {length:.8f})'
    driver.expression = f'smoothstep({low}, {mid}, {elevation})'
    if high is not None:
        driver.expression += f' * (1-smoothstep({mid}, {high}, {elevation}))'



def build():
    bpy.ops.object.select_all(action='SELECT')
    bpy.ops.object.delete(use_global=False)
    bpy.ops.import_scene.gltf(filepath=str(SOURCE))
    model = list(bpy.context.scene.objects)
    rig = next(obj for obj in model if obj.type == 'ARMATURE' and 'mixamorig:RightArm' in obj.pose.bones)
    for obj in model:
        obj.animation_data_clear()
        if obj.type == 'MESH' and obj.data.shape_keys:
            obj.data.shape_keys.animation_data_clear()
        if obj.type == 'ARMATURE':
            for bone in obj.pose.bones:
                bone.matrix_basis = Matrix.Identity(4)
    for action in list(bpy.data.actions):
        bpy.data.actions.remove(action)
    bpy.context.view_layer.update()
    # Walking leaves its first-frame corrective morph weights on the imported mesh.
    body = next(obj for obj in model if obj.type == 'MESH' and obj.data.shape_keys)
    for key in list(body.data.shape_keys.key_blocks)[1:]:
        key.value = 0.0
    horns = next(obj for obj in model if obj.name.startswith('Dorsal_Horns'))
    # Join UV splits at the waving shoulder so the skin deforms with continuous normals.
    bpy.ops.object.select_all(action='DESELECT')
    body.select_set(True)
    bpy.context.view_layer.objects.active = body
    for vertex in body.data.vertices:
        x, y, z = vertex.co
        vertex.select = x < -.075 and -.27 < y < .14 and .25 < z < .72
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_mode(type='VERT')
    bpy.ops.mesh.remove_doubles(threshold=1e-5)
    bpy.ops.object.mode_set(mode='OBJECT')
    for attr in list(body.data.attributes):
        if attr.name == 'custom_normal':
            body.data.attributes.remove(attr)
    for poly in body.data.polygons:
        poly.use_smooth = True
    repair_arms(rig, body)
    repair_back(body)
    jaw = bind_head(body)
    bind_shoulder_cap(body, jaw)
    bind_horns(rig, body, horns)
    scene = bpy.context.scene
    scene.render.fps = 30
    scene.frame_start = 1
    scene.frame_end = 151
    rig.animation_data_create()
    action = bpy.data.actions.new('Tino_Greeting')
    rig.animation_data.action = action
    bones = rig.pose.bones
    animated = ['Hips', 'LeftUpLeg', 'RightUpLeg', 'Spine', 'Spine1', 'Spine2', 'Neck', 'Head',
                'RightArm', 'TinoShoulderCap',
                'TinoTail1', 'TinoTail2']
    level = json.loads((ROOT / 'game/content/title.json').read_text(encoding='utf-8'))
    objects = {obj['id']: obj for obj in level['objects']}
    actor = objects['title-tino']['transform']
    view = objects['view']['transform']['position']
    camera_local = Quaternion(actor['rotation']).inverted() @ (Vector(view) - Vector(actor['position']))
    x, y, z = (component / scale for component, scale in zip(camera_local, actor['scale']))
    camera_position = Vector((x, -z, y))
    face_to_camera = camera_position - Vector((0, -.26, .82))
    # The painted eyes and mouth already face about 20 degrees above horizontal at rest.
    elevation = math.atan2(face_to_camera.z, math.hypot(face_to_camera.x, face_to_camera.y))
    camera_pitch = math.degrees(elevation) - 20.0

    # Frame, upper-arm angle, weight shift, foot lift.
    beats = [
        (1, 0, 0, 0),
        (12, 0, .18, 0),
        (20, 12, .65, .08),
        (25, 45, .86, .38),
        (34, 83, 1, 1),
        (42, 74, 1, 1),
        (50, 100, 1, 1),
        (61, 76, 1, 1),
        (71, 97, 1, 1),
        (83, 79, 1, 1),
        (94, 49, .92, .47),
        (103, 20, .72, 0),
        (119, 0, 0, 0),
        (135, 0, 0, 0),
        (151, 0, 0, 0),
    ]
    wave_axis = Vector((-.08, 1, .02)).normalized()
    for frame, arm_angle, balance, lift in beats:
        scene.frame_set(frame)
        for bone in bones:
            bone.matrix_basis = Matrix.Identity(4)
        bpy.context.view_layer.update()
        hips = bones['mixamorig:Hips']
        support = bones['mixamorig:LeftUpLeg']
        planted = support.matrix.copy()
        # Roll the pelvis about the planted hip. Its leg keeps its rest transform.
        pivot = Matrix.Translation(planted.translation)
        roll = Matrix.Rotation(math.radians(10 * lift), 4, 'Y')
        hips.matrix = pivot @ roll @ pivot.inverted() @ hips.matrix
        bpy.context.view_layer.update()
        support.matrix = planted
        bpy.context.view_layer.update()
        tilt(bones['mixamorig:Spine'], (0, 1, 0), 6 * balance)
        tilt(bones['mixamorig:RightUpLeg'], (1, 0, 0), 10 * lift)
        for joint, fraction in [('Spine2', .09), ('Neck', .34), ('Head', .57)]:
            tilt(bones['mixamorig:' + joint], (1, 0, 0), -camera_pitch * fraction)
        # Tino waves its whole rounded arm from the shoulder.
        tilt(bones['mixamorig:RightArm'], wave_axis, arm_angle)
        tilt(bones['TinoShoulderCap'], wave_axis, .5 * arm_angle)
        tilt(bones['TinoTail1'], (0, 0, 1), -2 * balance)
        tilt(bones['TinoTail2'], (0, 0, 1), -balance)
        for name in animated:
            bone = bones[name if name.startswith('Tino') else 'mixamorig:' + name]
            bone.rotation_mode = 'QUATERNION'
            if name in ('Hips', 'LeftUpLeg'):
                bone.keyframe_insert(data_path='location', frame=frame, group=bone.name)
            if name == 'RightArm':
                bone.keyframe_insert(data_path='scale', frame=frame, group=bone.name)
            bone.keyframe_insert(data_path='rotation_quaternion', frame=frame, group=bone.name)
    for layer in action.layers:
        for strip in layer.strips:
            for channelbag in strip.channelbags:
                for curve in channelbag.fcurves:
                    for key in curve.keyframe_points:
                        key.interpolation = 'BEZIER'
                        key.handle_left_type = 'AUTO_CLAMPED'
                        key.handle_right_type = 'AUTO_CLAMPED'
    def elevation(frame):
        scene.frame_set(frame)
        arm = bones['mixamorig:RightArm']
        return (arm.tail.z - arm.head.z) / arm.length

    low, mid, high = (elevation(frame) for frame in (1, 42, 50))
    shape_raised_shoulder(body, rig, 50, 'Greeting_Shoulder_Raised', mid, high, None)
    shape_raised_shoulder(body, rig, 42, 'Greeting_Shoulder_Lift', low, mid, high)
    for frame, label in [(1, 'Hold gaze'), (34, 'Arm raised'),
                         (50, 'Wave'), (83, 'Lower arm'), (103, 'Foot lands'), (119, 'Settle')]:
        scene.timeline_markers.new(label, frame=frame)

    bpy.ops.object.select_all(action='DESELECT')
    for obj in model:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = rig
    EXPORT.parent.mkdir(parents=True, exist_ok=True)
    scene.frame_set(1)
    bpy.ops.export_scene.gltf(
        filepath=str(EXPORT), export_format='GLB', use_selection=True,
        export_animations=True, export_animation_mode='ACTIVE_ACTIONS',
        export_force_sampling=True, export_frame_range=True, export_frame_step=1,
        export_sampling_interpolation_fallback='LINEAR', export_optimize_animation_size=False,
        export_morph_animation=True, export_skins=True, export_def_bones=False,
        export_try_sparse_sk=False, export_try_omit_sparse_sk=False,
        export_cameras=False, export_lights=False)

    bpy.ops.object.camera_add(location=camera_position)
    camera = bpy.context.object
    camera.name = 'Greeting_Preview'
    camera.rotation_euler = (Vector((0, 0, .50)) - camera.location).to_track_quat('-Z', 'Y').to_euler()
    camera.data.type = 'PERSP'
    camera.data.lens = 138
    scene.camera = camera
    for name, location, energy, size in [
        ('Key', (2, -3, 4), 180, 4), ('Fill', (-3, -2, 2), 110, 3), ('Rim', (0, 3, 3), 170, 3)]:
        bpy.ops.object.light_add(type='AREA', location=location)
        light = bpy.context.object
        light.name = name
        light.data.energy = energy
        light.data.shape = 'DISK'
        light.data.size = size
        light.rotation_euler = (Vector((0, 0, .5)) - light.location).to_track_quat('-Z', 'Y').to_euler()
    scene.world.color = (.2, .2, .2)
    scene.render.engine = 'BLENDER_EEVEE'
    scene.render.resolution_x = 512
    scene.render.resolution_y = 512
    scene.render.resolution_percentage = 100
    scene.render.film_transparent = True
    scene.view_settings.view_transform = 'Standard'
    for obj in scene.objects:
        obj.select_set(False)
    rig.select_set(True)
    bpy.context.view_layer.objects.active = rig
    scene.frame_set(50)
    for area in bpy.context.screen.areas:
        if area.type == 'VIEW_3D':
            space = area.spaces.active
            space.region_3d.view_perspective = 'CAMERA'
            space.shading.color_type = 'TEXTURE'
            space.overlay.show_overlays = False
    BLEND.parent.mkdir(parents=True, exist_ok=True)
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(BLEND))
    PREVIEW.mkdir(parents=True, exist_ok=True)
    for frame in (1, 34, 42, 50):
        scene.frame_set(frame)
        scene.render.filepath = str(PREVIEW / f'greeting_{frame:03}.png')
        bpy.ops.render.render(write_still=True)
    (PREVIEW / 'build_complete.json').write_text(json.dumps({'blend': str(BLEND), 'glb': str(EXPORT)}))


if __name__ == '__main__':
    build()
