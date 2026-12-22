# StartopiaGraphics

A 32-bit Startopia plugin that adds a clean asset overlay for models and textures. It lets a graphics pack replace selected files without editing the original `Data` folder.

This first version is a loader foundation. It contains no replacement art and does not change the renderer.

## What It Does

Startopia opens models (`.ssm`) and compressed textures (`.tga.ddt`) through the Windows `CreateFileA` function. The plugin hooks that function and checks for a replacement with the same folder layout under:

```
<Startopia>\plugins\StartopiaGraphics\assets\
```

Example:

| The game opens | The plugin checks |
| --- | --- |
| `<Startopia>\data\lab\bench.ssm` | `plugins\StartopiaGraphics\assets\Data\lab\bench.ssm` |
| `<Startopia>\data\soils\colddry.tga.ddt` | `plugins\StartopiaGraphics\assets\Data\soils\colddry.tga.ddt` |
| `<Startopia>\data\Interface\FrontEnd\32Options.tga.ddt` | `plugins\StartopiaGraphics\assets\Data\Interface\FrontEnd\32Options.tga.ddt` |

If the replacement exists, the game opens it. If it does not exist, the game opens its original file. The plugin uses no game addresses, so it does not depend on the game version.

The plugin handles these extensions:

- Textures: `.tga.ddt`, `.tga`, `.ddt`
- Models: `.ssm`

Replacement files must use the same format as the file the game asks for. In normal play this means packed `.tga.ddt` textures and `.ssm` models. Raw `.tga` files are not accepted in place of `.tga.ddt`.

## Install

1. Install `StartopiaPluginsLoader.dll` and patch the game with `StartopiaPlusPatcher.exe`, as for the other plugins.
2. Copy `StartopiaGraphics.dll` into `<Startopia>\plugins\`.
3. Start the game once. The plugin creates:
   - `plugins\StartopiaGraphics.ini`
   - `plugins\StartopiaGraphics.log`
   - `plugins\StartopiaGraphics\assets\`
4. Copy replacement files into `plugins\StartopiaGraphics\assets\`, keeping the same relative path as the original game file.

A typical install looks like this:

```
Startopia\
  plugins\
    StartopiaGraphics.dll
    StartopiaGraphics.ini
    StartopiaGraphics.log
    StartopiaGraphics\
      assets\
        Data\
          lab\bench.ssm
          soils\colddry.tga.ddt
          Interface\FrontEnd\32Options.tga.ddt
```

## Configuration

The first launch writes `StartopiaGraphics.ini`:

```ini
[Graphics]
Enabled=true
ReplaceTextures=true
ReplaceModels=true
EnableLog=true
; Optional. Empty = <plugin folder>\StartopiaGraphics\assets\
; A relative path is resolved from the plugin folder.
AssetRoot=
```

- `Enabled=false` turns the overlay off.
- `ReplaceTextures=false` ignores texture replacements.
- `ReplaceModels=false` ignores model replacements.
- `EnableLog=false` stops the mapping log.
- `AssetRoot=` points to a different overlay folder. Put a trailing backslash in a custom value.

The log shows each redirected file:

```
[OK] Texture and model overlay hook active.
[LOAD] texture C:\Games\Startopia\data\soils\colddry.tga.ddt -> C:\Games\Startopia\plugins\StartopiaGraphics\assets\Data\soils\colddry.tga.ddt
```

If a replacement does not appear in the log, the plugin did not see a matching file. Check the path and the file extension.

## Texture Workflow

The game uses packed `.tga.ddt` textures. The community tool `DDSConv` / `DDSConvGUI` unpacks and repacks them. It is in the Startopia Archive 2.2, under `Modding\Texture Decompression`.

1. Copy the original `.tga.ddt` file to a work folder.
2. Unpack it with DDSConv or DDSConvGUI. This gives a `.tga` file.
3. Edit the TGA in an image editor.
   - Save an uncompressed TGA (type 2). The game rejects compressed TGA data; its loader message says: `Image type for Texture ... is not correct. Must use uncompressed.`
   - Keep dimensions as powers of two (256, 512, 1024, and so on).
   - Start at 2x the original size. Larger sizes need an in-game test, because the usable maximum depends on the Direct3D device and on the engine.
4. Repack the edited TGA with DDSConv using the original DDT as the base file. The packer needs the original DDT and overwrites it.
5. Copy the new `.tga.ddt` to the matching path in `plugins\StartopiaGraphics\assets\Data\`.

DDSConv takes format data from the original DDT. It is not confirmed that it can repack a TGA with different dimensions. Test one texture at 2x before making a full pack.

The plugin also accepts the original loose `.tga` name if the game itself asks for that loose file. This is rare in normal play.

## Model Workflow

`SSM` is Startopia's own mesh format. The community exporter for 3D Studio Max is in Startopia Archive 2.2, under `Modding\Startopia 3D Mesh Exporter`.

- It works with 3D Studio Max 2/2.5 (Jan Svarovsky) and Max 3 (Ed Mack).
- It exports only. No public importer exists, so an existing SSM cannot be opened in Max.
- Use standard materials. The exporter reads only the diffuse and reflection map channels.
- Scale guide from the exporter readme: one map square is 256 Max units. A segment is 16 x 32 map squares.
- Animated models need Bones Pro skeletal data and a note track on a bone. Animation authoring is much harder than static model authoring.

To replace a static prop or building part:

1. Build the mesh in Max to match the size and origin of the original.
2. Use the same material and texture names as the original where possible.
3. Export the `.ssm`.
4. Copy it to the matching path in `plugins\StartopiaGraphics\assets\Data\`.

A safe first target is a static station element or a building part. Peep bodies use skeletal animation, so peep skin changes are the easier first step for peeps.

## First Art Targets

The overlay covers all three graphics goals:

1. **Buildings and textures:** Replace one building SSM and its DDT textures. Keep the footprint, origin, and texture tiling unchanged.
2. **Station elements:** Replace ceiling, floor, wall, bulkhead, lift, or segment textures first. These give a large visible gain with no mesh or animation work.
3. **Peeps:** Replace peep skin textures first. Change peep models only after the static pipeline works.

Change one asset at a time and keep a backup. If a new asset looks wrong, the cause is the asset; set `ReplaceModels=false` or `ReplaceTextures=false` to confirm the overlay is not the cause.

## Build

Open `StartopiaGraphics.vcxproj` in Visual Studio 2022 and build `Release|Win32`. The project links `libMinHook.x86.lib` and uses the static CRT (`/MT`).

The file list is:

- `StartopiaGraphicsDLLMain.cpp` - overlay hook, configuration, and logging
- `StartopiaGraphics.vcxproj` - Win32 DLL project
- `MinHook.h`, `libMinHook.x86.lib` - hook library

## Status and Limits

- **Build:** Verified that the source compiles and links as a 32-bit Windows DLL with a MinGW-w64 cross-compiler. The Visual Studio project was not built here.
- **In game:** Not tested in this workspace. The Startopia game data needed for a live test is not included.
- **Renderer:** This version does not change lighting, filtering, mipmaps, or model geometry. It only mounts replacement assets.
- **Raw TGA shortcuts:** Not supported in this version. Repack edited textures to `.tga.ddt`. The 1.01.1-b3 texture loader has a loose-TGA path behind a hidden developer switch; this plugin does not change engine flags.
- **File API:** The hook covers explicit `CreateFileA` opens. A file found only through a directory scan is not redirected.
- **Next tests:** Run one DDT texture replacement in game, then test a 2x texture to find the usable size limit. After that, add optional loose-TGA support and a model replacement.

## Sources Used

- Startopia 1.01.1-b3 and 1.02 decompiled code for the texture loader and `CreateFileA` file wrapper.
- Startopia Archive 2.2: 3D Mesh Exporter readme, DDSConv readme, and DDSConvGUI source.
- Startopia 1.01.1-b3 binary strings for model and texture paths and loader messages.
