# Blender add-on: exports a .glb beside the .blend file every time you save. The
# Dither Engine editor sees the new file and updates the scene.
#
# Install: Edit > Preferences > Add-ons > arrow in the corner > Install from Disk.
# Then turn on "Export on save" in Properties > Scene > Dither Engine, once per .blend file.

bl_info = {
    "name": "Dither Engine export",
    "author": "Dither Engine",
    "version": (1, 1, 0),
    "blender": (4, 2, 0),
    "location": "Properties > Scene > Dither Engine",
    "description": "Exports a .glb for the Dither Engine editor whenever you save",
    "category": "Import-Export",
}

import os

import bpy
from bpy.app.handlers import persistent


def export(context):
    """Writes the visible objects to a .glb file. Returns its path."""
    path = os.path.splitext(bpy.data.filepath)[0] + ".glb"
    active = context.object
    mode = active.mode if active else "OBJECT"
    bpy.ops.export_scene.gltf(
        filepath=path,
        export_format="GLB",
        use_visible=True,
        use_active_scene=True,
        export_apply=True,  # modifiers
        export_vertex_color="ACTIVE",
        export_skins=True,
        export_animations=True,
        export_animation_mode="ACTIONS",  # the active one, and all in NLA tracks
        export_def_bones=True,  # without the helpers of a rig
        export_morph=False,
        export_cameras=False,
        export_lights=False,
    )
    # The exporter leaves Edit Mode. Go back, so that saving does not interrupt.
    if active and active.mode != mode:
        bpy.ops.object.mode_set(mode=mode)
    return path


@persistent
def after_saving(_file):
    context = bpy.context
    if not context.scene.dither_export_on_save:
        return
    try:
        print("Dither Engine: exported", export(context))
    except Exception as error:  # a failed export must not look like a failed save
        print("Dither Engine: could not export:", error)


class DITHER_OT_export(bpy.types.Operator):
    bl_idname = "dither.export"
    bl_label = "Export now"
    bl_description = "Writes a .glb file beside this .blend file"

    @classmethod
    def poll(cls, _context):
        cls.poll_message_set("Save the .blend file first")
        return bool(bpy.data.filepath)

    def execute(self, context):
        self.report({"INFO"}, "Exported " + os.path.basename(export(context)))
        return {"FINISHED"}


class DITHER_PT_scene(bpy.types.Panel):
    bl_label = "Dither Engine"
    bl_space_type = "PROPERTIES"
    bl_region_type = "WINDOW"
    bl_context = "scene"

    def draw(self, context):
        self.layout.prop(context.scene, "dither_export_on_save")
        self.layout.operator(DITHER_OT_export.bl_idname)


CLASSES = (DITHER_OT_export, DITHER_PT_scene)


def register():
    for cls in CLASSES:
        bpy.utils.register_class(cls)
    bpy.types.Scene.dither_export_on_save = bpy.props.BoolProperty(
        name="Export on save",
        description="Write a .glb file beside this .blend file every time you save",
    )
    bpy.app.handlers.save_post.append(after_saving)


def unregister():
    bpy.app.handlers.save_post.remove(after_saving)
    del bpy.types.Scene.dither_export_on_save
    for cls in reversed(CLASSES):
        bpy.utils.unregister_class(cls)


if __name__ == "__main__":
    register()
