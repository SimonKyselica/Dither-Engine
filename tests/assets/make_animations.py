# Makes the animated models in this folder:
#   blender --background --factory-startup --python make_animations.py -- <this folder>
import bpy, sys, os, math
out = sys.argv[sys.argv.index("--") + 1]

def new_file(fps=24):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.render.fps = fps

def export(name, **options):
    bpy.ops.export_scene.gltf(filepath=os.path.join(out, name), export_format='GLB', **options)

def box(name, low, high):
    bpy.ops.mesh.primitive_cube_add(size=1); o = bpy.context.object; o.name = name; o.data.name = name
    for v in o.data.vertices:
        v.co = [l if c < 0 else h for c, l, h in zip(v.co, low, high)]
    return o

def action(owner, name):
    owner.animation_data_create()
    a = bpy.data.actions.new(name)
    owner.animation_data.action = a
    return a

def stash(owner, name):  # like the button "Push Down" in Blender
    a = owner.animation_data.action
    track = owner.animation_data.nla_tracks.new(); track.name = name
    track.strips.new(name, int(a.frame_range[0]), a)
    owner.animation_data.action = None

# --- crane.glb: an arm of two bones, 1 unit each, that stands on X = 2. A bent sleeve
# around both bones, a hook that hangs on the second bone, and a stand that never moves.
new_file()
bpy.ops.object.armature_add(location=(2, 0, 0)); rig = bpy.context.object; rig.name = "Rig"
bpy.ops.object.mode_set(mode='EDIT')
bones = rig.data.edit_bones
lower = bones[0]; lower.name = "Lower"; lower.head = (0, 0, 0); lower.tail = (0, 0, 1)
upper = bones.new("Upper"); upper.head = (0, 0, 1); upper.tail = (0, 0, 2); upper.parent = lower
bpy.ops.object.mode_set(mode='OBJECT')
sleeve = box("Sleeve", (-0.2, -0.2, 0), (0.2, 0.2, 2))
sleeve.parent = rig; sleeve.modifiers.new("Armature", 'ARMATURE').object = rig
for name in ("Lower", "Upper"):
    sleeve.vertex_groups.new(name=name)
for v in sleeve.data.vertices:
    sleeve.vertex_groups["Lower" if v.co.z < 1 else "Upper"].add([v.index], 1.0, 'REPLACE')
hook = box("Hook", (-0.1, -0.1, 2), (0.1, 0.1, 2.5))
hook.parent = rig; hook.parent_type = 'BONE'; hook.parent_bone = "Upper"
hook.matrix_world = rig.matrix_world.copy()
stand = box("Stand", (-0.5, -0.5, -0.2), (0.5, 0.5, 0)); stand.location = (2, 0, 0)

# "Bend" turns the second bone by 90 degrees within a second, towards X in Blender.
def pose(bone, frame, angle):
    b = rig.pose.bones[bone]; b.rotation_mode = 'XYZ'; b.rotation_euler = (0, 0, angle)
    b.keyframe_insert("rotation_euler", frame=frame)
for name, bone, frames in (("Bend", "Upper", ((1, 0), (25, -90))),
                           ("Idle", "Lower", ((1, 0), (25, 20), (49, 0)))):
    a = action(rig, name)
    for frame, degrees in frames:
        pose(bone, frame, math.radians(degrees))
    stash(rig, name)
export("crane.glb", export_yup=True)

# --- gate.glb: whole objects that move, without any bones. The keys are written as they
# are, so this also has smooth curves and sudden steps.
new_file()
gate = box("Gate", (0, -0.1, 0), (2, 0.1, 2)); gate.location = (0, 0, 1)
sign = box("Sign", (0.5, -0.2, 0.5), (1.5, -0.1, 1)); sign.parent = gate
frame = box("Frame", (-0.5, -0.2, 0), (0, 0.2, 4))
action(gate, "Open")
for f, z in ((1, 1), (13, 3), (25, 1)):
    gate.location.z = z; gate.keyframe_insert("location", frame=f)
for f, angle in ((1, 0), (13, 90), (25, 0)):
    gate.rotation_euler.z = math.radians(angle); gate.keyframe_insert("rotation_euler", frame=f)
for c in (gate.animation_data.action.fcurves if hasattr(gate.animation_data.action, "fcurves") else []):
    for key in c.keyframe_points:
        key.interpolation = 'BEZIER' if c.data_path == "location" else 'CONSTANT'
export("gate.glb", export_force_sampling=False)
