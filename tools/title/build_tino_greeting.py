"""Run with Blender --background --factory-startup --python tools/title/build_tino_greeting.py."""

import json
import math
from pathlib import Path

import bpy
from mathutils import Matrix, Quaternion, Vector

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / 'game/content/tino.glb'
BLEND = ROOT / 'art/title/tino_greeting.blend'
EXPORT = ROOT / 'game/content/title/tino_wave.glb'
PREVIEW = ROOT / 'build/title'


def direction_pose(bone, direction, roll=0):
    current = bone.matrix.copy()
    rotation = current.to_quaternion()
    aimed = (rotation @ Vector((0, 1, 0))).rotation_difference(Vector(direction).normalized()) @ rotation
    if roll:
        aimed = Quaternion(Vector(direction).normalized(), math.radians(roll)) @ aimed
    bone.matrix = Matrix.LocRotScale(current.translation, aimed, Vector((1, 1, 1)))
    bpy.context.view_layer.update()


def tilt(bone, axis, degrees):
    current = bone.matrix.copy()
    rotation = Quaternion(Vector(axis), math.radians(degrees)) @ current.to_quaternion()
    bone.matrix = Matrix.LocRotScale(current.translation, rotation, Vector((1, 1, 1)))
    bpy.context.view_layer.update()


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
                bone.matrix_basis.identity()
    for action in list(bpy.data.actions):
        bpy.data.actions.remove(action)
    bpy.context.view_layer.update()
    scene = bpy.context.scene
    scene.render.fps = 30
    scene.frame_start = 1
    scene.frame_end = 151
    rig.animation_data_create()
    action = bpy.data.actions.new('Tino_Greeting')
    rig.animation_data.action = action
    bones = rig.pose.bones
    animated = ['Spine', 'Spine1', 'Spine2', 'Neck', 'Head',
                'LeftShoulder', 'LeftArm', 'LeftForeArm', 'LeftHand',
                'RightShoulder', 'RightArm', 'RightForeArm', 'RightHand',
                'TinoTail1', 'TinoTail2']
    beats = [
        (1,   0,    0,    0,  0,   0),
        (10,  0,    0,    0,  0,   0),
        (16,  0,    0,    0, -1.3, 1.5),
        (24, .35,   0,   -4, -0.5, 0),
        (34,  1,    0,   -4,  1.8,-1.5),
        (41,  1,   -7,  -12,  2.0,-2),
        (48,  1,    7,   10,  1.7,-1.6),
        (56,  1,   -7,  -12,  1.4,-1),
        (64,  1,    6,   10,  1.2,-1),
        (73,  1,   -5,   -9,  1.1,-1.2),
        (82,  1,    4,    8,  1.0,-1.4),
        (91,  1,    0,    0,  0.8,-1),
        (99, .85,   0,    2,  0.5, 0),
        (114,.25,   0,    0, -0.5, 0.7),
        (126, 0,    0,    0,  0.3,-0.3),
        (138, 0,    0,    0,  0,   0),
        (151, 0,    0,    0,  0,   0),
    ]
    for frame, lift, sweep, wrist, lean, head_tilt in beats:
        scene.frame_set(frame)
        for bone in bones:
            bone.matrix_basis.identity()
        bpy.context.view_layer.update()
        tilt(bones['mixamorig:Spine'], (0, 1, 0), lean * .55)
        tilt(bones['mixamorig:Spine1'], (0, 1, 0), lean * .30)
        tilt(bones['mixamorig:Spine2'], (0, 1, 0), lean * .15)
        tilt(bones['mixamorig:Neck'], (1, 0, 0), -4)
        tilt(bones['mixamorig:Head'], (1, 0, 0), -7)
        tilt(bones['mixamorig:Head'], (0, 1, 0), head_tilt)
        tilt(bones['mixamorig:RightShoulder'], (0, 1, 0), -lift * 2)
        direction_pose(bones['mixamorig:LeftArm'], (.48, -.16, -.86))
        direction_pose(bones['mixamorig:LeftForeArm'], (.38, -.22, -.90))
        direction_pose(bones['mixamorig:LeftHand'], (.23, -.12, -.97))
        relaxed = Vector((-.48, -.16, -.86))
        raised = Vector((-.96, -.12, .24))
        direction_pose(bones['mixamorig:RightArm'], relaxed.lerp(raised, lift))
        angle = math.radians(sweep)
        forearm = Vector((-.26 + math.sin(angle) * .85, -.25, math.cos(angle)))
        direction_pose(bones['mixamorig:RightForeArm'], Vector((-.38, -.22, -.90)).lerp(forearm, lift))
        hand_angle = math.radians(wrist)
        hand = Vector((-.15 + math.sin(hand_angle), -.12, math.cos(hand_angle)))
        direction_pose(bones['mixamorig:RightHand'], Vector((-.23, -.12, -.97)).lerp(hand, lift), 8 * lift)
        tilt(bones['TinoTail1'], (0, 0, 1), -lean * 1.5)
        tilt(bones['TinoTail2'], (0, 0, 1), -lean)
        for name in animated:
            bone = bones[name if name.startswith('Tino') else 'mixamorig:' + name]
            bone.rotation_mode = 'QUATERNION'
            key_frame = frame + 2 if name == 'RightHand' and 34 <= frame <= 114 else frame
            bone.keyframe_insert(data_path='rotation_quaternion', frame=key_frame, group=bone.name)
    for layer in action.layers:
        for strip in layer.strips:
            for channelbag in strip.channelbags:
                for curve in channelbag.fcurves:
                    for key in curve.keyframe_points:
                        key.interpolation = 'BEZIER'
                        key.handle_left_type = 'AUTO_CLAMPED'
                        key.handle_right_type = 'AUTO_CLAMPED'
    for frame, label in [(1, 'Relax'), (16, 'Notice viewer'), (34, 'Palm beside face'),
                         (48, 'Wave'), (91, 'Settle'), (126, 'Relax')]:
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
        export_morph_animation=False, export_skins=True, export_def_bones=False,
        export_try_sparse_sk=False, export_try_omit_sparse_sk=False,
        export_cameras=False, export_lights=False)

    bpy.ops.object.camera_add(location=(0, -3.8, 3.3))
    camera = bpy.context.object
    camera.name = 'Greeting_Preview'
    camera.rotation_euler = (Vector((0, 0, .50)) - camera.location).to_track_quat('-Z', 'Y').to_euler()
    camera.data.type = 'PERSP'
    camera.data.lens = 65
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
    scene.frame_set(48)
    BLEND.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.wm.save_as_mainfile(filepath=str(BLEND))
    PREVIEW.mkdir(parents=True, exist_ok=True)
    for frame in (1, 34, 48, 73):
        scene.frame_set(frame)
        scene.render.filepath = str(PREVIEW / f'greeting_{frame:03}.png')
        bpy.ops.render.render(write_still=True)
    (PREVIEW / 'build_complete.json').write_text(json.dumps({'blend': str(BLEND), 'glb': str(EXPORT)}))


if __name__ == '__main__':
    build()
