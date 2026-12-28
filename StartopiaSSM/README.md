# Startopia SSM for Blender

A Blender add-on that opens, shows, edits and saves Startopia `.SSM` models.
It also shows the `.tga.ddt` textures when they sit next to the `.ssm` file.

Tested format: SSM version 8 (the version used by Startopia 1.01 / 1.02).

## Install

1. Open Blender (3.0 or newer, including 4.x).
2. Go to **Edit > Preferences > Add-ons**.
3. Click **Install...** (Blender 4.2: the down-arrow menu at the top right, then
   **Install from Disk...**).
4. Pick the `StartopiaSSM.zip` file (or the `StartopiaSSM` folder).
5. Tick **Startopia SSM (models + DDT textures)** to enable it.

## Use

- **Open a model:** File > Import > **Startopia SSM (.ssm)**.
  - Each SSM part becomes one mesh object.
  - Parts are parented the same way as in the SSM (`Pelvis`, `torso`, ...).
  - Materials are named `SSM <texture name>`.
  - Textures look for `<name>.tga.ddt` (or `<name>.ddt`) next to the `.ssm`
    file. They are decoded to PNG in the system temp folder (nothing is
    written into the game folder).
  - The `UVMap` UV layer, custom normals, corner flags (`ssm_flags` attribute)
    and the SSM fields on each material (custom properties starting with
    `ssm_`) are filled in from the file.
  - The 3D view switches to Material Preview, the clip distance is raised and
    the view is fitted to the model. Startopia models are large (1000-2000
    units), so Solid mode can clip them and shows no textures. Use Material
    Preview to see the `.tga.ddt` textures.
- **Edit:** use normal Blender tools (edit mode, sculpt, modifiers, UV editor,
  material editor, adding objects or textures, and so on).
- **Save:** File > Export > **Startopia SSM (.ssm)**.
  - By default all SSM / mesh objects in the scene are written, in their
    original part order. Tick **Selected objects only** to limit it.
  - Quads and n-gons are triangulated automatically (fan).
  - Transforms are not baked: keep objects at the origin, or apply transforms
    before export if you move things.
  - Part names, parent names, material fields, corner flags, face normals,
    vertex normals and (for animated parts) the animation block are kept.
  - If an animated part gets more, fewer or moved vertices (for example after
    a bevel), the add-on rebuilds the per-vertex part of its animation block.
    Vertex Group weights (below) are written into the block: up to 4 bones
    per vertex. A vertex with no Vertex Group weight takes the bone of the
    nearest original vertex. The bone list, the bone frame data and the
    animation clip list are not changed. The console prints `rebuilt
    animation block for <part>: <old> -> <new> vertices`. Triangle changes
    need no animation update.
  - The rebuild needs the rest positions saved at import time. If a scene
    was imported with an older add-on version, import the original SSM again
    before you edit it.
  - If an animated part's block cannot be rebuilt or checked, the export
    stops, writes no file, and names the part in the error message.

**Bone weights (skinning):** the game blends up to several bones per vertex.

- On import, the add-on makes one Vertex Group per bone (named as in the
  SSM, for example `Pelvis`, `torso`, `rwing5`) and fills it with the weights
  from the animation block. Use the **Object Data Properties > Vertex Groups**
  tab to see or edit them. Blender modifiers such as Bevel and Subdivision
  Surface blend these weights at new vertices, so joints stay smooth in the
  game.
- On export, the Vertex Group weights of each vertex are written as the
  main bone plus extra `(bone, weight)` pairs. The add-on keeps at most 4
  bones per vertex, drops weights below 0.1 and scales the rest to sum 1
  (the same rules the game uses on load). Vertex Groups whose name is not a
  bone name are ignored.
- The original siren uses one bone per vertex, weight 1.0. After a bevel,
  vertices at joints can blend two or more bones and the game blends their
  motion.
- Scenes imported with an older add-on have no Vertex Groups. They still
  export: every vertex takes the bone of the nearest original vertex.

An extra **Startopia** tab in the 3D view has quick Import / Export buttons
and a **Bevel SSM** button:

- **Bevel SSM** adds a Bevel modifier named `SSM Bevel` to each selected SSM
  mesh object. A small dialog asks for Amount (default 20), Segments (default
  3), Angle limit in degrees (default 30) and Clamp Overlap (default on).
  Pressing the button again updates the `SSM Bevel` modifier on those objects
  instead of adding a second one. Unselected objects and non-SSM meshes are
  not touched.
- Beveling an animated part is safe with this add-on version: its animation
  block is rebuilt on export (see above).

## Limits

- Version 8 files are fully read and written. Older versions are parsed, but
  only version 8 has been tested.
- Spotlights (object type 2) are not supported and stop the import with a
  message.
- Light records (object type 1) are kept as empty objects and written back
  unchanged.
- The animation block is kept byte-for-byte when the mesh vertices and
  weights do not change. When they change, only the per-vertex section is
  rebuilt. Each vertex can follow up to 4 bones with weights (the game
  supports at least this many; bone numbers above 255 are not possible in
  the file). If the block cannot be rebuilt, the export stops with an error.
- Texture decoding supports DXT1, DXT3, DXT5 and uncompressed RGB/RGBA DDS.
  Other `.ddt` variants stop with a message in the system console.

## Files

- `ssm.py` - SSM reader/writer (no Blender dependency; can be tested with
  plain Python).
- `ddt.py` - `.tga.ddt` (DDS) decoder and PNG writer (uses numpy, which ships
  with Blender).
- `anim.py` - animation block reader and per-vertex rebuild helper (no
  Blender dependency).
- `__init__.py` - Blender import/export operators, materials, UI.
