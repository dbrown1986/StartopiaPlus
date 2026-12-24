# Startopia SSM for Blender

A Blender add-on that opens, shows, edits and saves Startopia `.SSM` models.
It also shows the `.tga.ddt` textures when they sit next to the `.ssm` file.

Tested format: SSM version 8 (the version used by Startopia 1.01 / 1.02).

## Install

1. Open Blender (3.6 or newer, including 4.x).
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
    vertex normals and (for animated parts) the original animation block are
    kept.

An extra **Startopia** tab in the 3D view has quick Import / Export buttons.

## Limits

- Version 8 files are fully read and written. Older versions are parsed, but
  only version 8 has been tested.
- Spotlights (object type 2) are not supported and stop the import with a
  message.
- Light records (object type 1) are kept as empty objects and written back
  unchanged.
- The animation block is kept byte-for-byte. It is not decoded or edited.
- Texture decoding supports DXT1, DXT3, DXT5 and uncompressed RGB/RGBA DDS.
  Other `.ddt` variants stop with a message in the system console.

## Files

- `ssm.py` - SSM reader/writer (no Blender dependency; can be tested with
  plain Python).
- `ddt.py` - `.tga.ddt` (DDS) decoder and PNG writer (uses numpy, which ships
  with Blender).
- `__init__.py` - Blender import/export operators, materials, UI.
