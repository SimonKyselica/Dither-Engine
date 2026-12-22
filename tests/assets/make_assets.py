# Makes the models in this folder, with everything the importer must understand:
#   blender --background --factory-startup --python make_assets.py -- <this folder>
import bpy, sys, os, math
out = sys.argv[sys.argv.index("--") + 1]
bpy.ops.wm.read_factory_settings(use_empty=True)

def picture(name, a, b, alpha=False):
    img = bpy.data.images.new(name, 8, 8, alpha=alpha)
    px = []
    for y in range(8):
        for x in range(8):
            c = a if (x < 4) == (y < 4) else b   # rows start at the bottom
            px += c
    img.pixels = px
    img.filepath_raw = os.path.join(out, name + ".png"); img.file_format = 'PNG'; img.save()
    return img

def material(name, color=(1, 1, 1, 1), img=None, alpha=None, emission=None, two=False):
    m = bpy.data.materials.new(name); m.use_nodes = True
    m.use_backface_culling = not two
    n = m.node_tree.nodes["Principled BSDF"]; n.inputs["Base Color"].default_value = color
    if img:
        t = m.node_tree.nodes.new("ShaderNodeTexImage"); t.image = img
        m.node_tree.links.new(t.outputs["Color"], n.inputs["Base Color"])
        if alpha == "cut":
            r = m.node_tree.nodes.new("ShaderNodeMath"); r.operation = 'ROUND'
            m.node_tree.links.new(t.outputs["Alpha"], r.inputs[0]); m.node_tree.links.new(r.outputs[0], n.inputs["Alpha"])
    if isinstance(alpha, float): n.inputs["Alpha"].default_value = alpha
    if emission:
        n.inputs["Emission Color"].default_value = emission; n.inputs["Emission Strength"].default_value = 1.0
    return m

checker = picture("checker", (1, 0, 0, 1), (0, 0, 1, 1))
fence = picture("fence", (0, 1, 0, 1), (0, 0, 0, 0), True)
brick = material("Brick", img=checker)
paint = material("Paint", (0.5, 0.0, 0.0, 1))
glass = material("Glass", (0.2, 0.4, 1, 1), alpha=0.25)
wire = material("Wire", img=fence, alpha="cut", two=True)
bulb = material("Bulb", (0, 0, 0, 1), emission=(1, 0.5, 0, 1))

def cube(name, loc, size=1, mats=(), parent=None):
    bpy.ops.mesh.primitive_cube_add(size=size, location=loc); o = bpy.context.object
    o.name = name; o.data.name = name + " mesh"
    for m in mats: o.data.materials.append(m)
    o.parent = parent
    return o

wall = cube("Wall", (0, 0, 2), 2, [brick, paint]); wall.scale = (3, 1, 1)
wall.data.polygons[0].material_index = 1
door = cube("Door", (4, 0, 1), 2, [paint]); door.rotation_euler = (0, 0, math.radians(30))
handle = cube("Handle", (0.5, 0, 0), 0.2, [glass], door)
twin = bpy.data.objects.new("Twin", handle.data); twin.location = (0, 5, 0); bpy.context.collection.objects.link(twin)
bpy.ops.mesh.primitive_plane_add(size=1, location=(-5, 0, 0)); f = bpy.context.object; f.name = "Fence"; f.data.materials.append(wire)
bulbs = cube("Bulb", (0, 0, 6), 0.5, [bulb])
c = door.data.color_attributes.new("Shade", 'BYTE_COLOR', 'CORNER')
for i, l in enumerate(door.data.loops):
    z = door.data.vertices[l.vertex_index].co.z
    c.data[i].color_srgb = (0.5, 0.5, 0.5, 1) if z < 0 else (1, 1, 1, 1)
mirrored = cube("Mirrored", (0, 8, 1), 1, [paint]); mirrored.scale = (-1, 2, 1)
tiled = material("Tiled", img=checker)
nodes, links = tiled.node_tree.nodes, tiled.node_tree.links
mapping = nodes.new("ShaderNodeMapping"); coordinates = nodes.new("ShaderNodeTexCoord")
mapping.inputs["Scale"].default_value = (4, 2, 1); mapping.inputs["Location"].default_value = (0.25, 0.1, 0)
mapping.inputs["Rotation"].default_value = (0, 0, math.radians(30))
links.new(coordinates.outputs["UV"], mapping.inputs["Vector"])
links.new(mapping.outputs["Vector"], next(n for n in nodes if n.type == 'TEX_IMAGE').inputs["Vector"])
bpy.ops.mesh.primitive_plane_add(size=1, location=(-5, 5, 0)); bpy.context.object.name = "Tiles"
bpy.context.object.data.materials.append(tiled)
bpy.ops.object.empty_add(location=(9, 0, 0)); bpy.context.object.name = "Spawn point"

bpy.ops.export_scene.gltf(filepath=os.path.join(out, "room.glb"), export_format='GLB', export_vertex_color='ACTIVE')
bpy.ops.export_scene.gltf(filepath=os.path.join(out, "default settings.glb"), export_format='GLB')
bpy.ops.export_scene.gltf(filepath=os.path.join(out, "separate.gltf"), export_format='GLTF_SEPARATE', export_vertex_color='ACTIVE')
bpy.ops.wm.obj_export(filepath=os.path.join(out, "room.obj"), export_colors=True, path_mode='RELATIVE')
for o in bpy.data.objects: o.select_set(o.name == "Handle")
bpy.ops.export_scene.gltf(filepath=os.path.join(out, "one.glb"), export_format='GLB', use_selection=True)
bpy.ops.export_scene.gltf(filepath=os.path.join(out, "compressed.glb"), export_format='GLB', use_selection=True,
                          export_draco_mesh_compression_enable=True)
