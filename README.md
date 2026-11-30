# JA Rend2 OBJ Exporter

## What this is
A UE4.27 editor plugin that adds a "Rend2 OBJ" export option (alongside
the Content Browser's existing "Export as OBJ") for `UStaticMesh` assets.
It writes a real `.obj` + `.mtl`, and extracts whichever of these it can
find on each material slot:

- `<Material>_Diffuse.png`
- `<Material>_Normal.png`
- `<Material>_Roughness.png`
- `<Material>_Metallic.png`
- `<Material>_AO.png`
- `<Material>_Emissive.png`
- `<Material>_Opacity.png` (only when a separate opacity/mask texture
  exists — see "Transparency" below)

All files land next to the exported `.obj`.

**This is direct texture extraction, not shader baking, and it's a
two-pass guess rather than graph-precise.** Earlier versions tried
baking materials through UE's `MaterialBaking` module, but that turned
out to be unreliable for real-world materials in this project (confirmed
via testing — even UE's own built-in bake tool gave the same broken
result). A follow-up attempt walked each material's expression graph
directly (precise, but gave up on master-material setups where a channel
routes through a Material Function rather than a raw Texture Sample).

The current approach, per channel:
1. **Parameter name match first** — scans the material's texture
   parameters (e.g. a Material Instance's "Diffuse" parameter) and
   matches by parameter name. More authoritative when available, since
   it reflects the material author's actual intent rather than a
   convention on the underlying asset.
2. **Asset name convention, as fallback** — calls `GetUsedTextures()` to
   find every texture used anywhere in the material (regardless of how
   deeply nested in Material Functions, parameterized or hardcoded) and
   matches by the texture **asset's own name** instead (`T_Wall_Diffuse`,
   `T_Wall_BC`, `T_Wall_N`, etc.). Needed for textures hardcoded inside a
   master material's function with no parameter exposure at all.

See the keyword/suffix lists in `MaterialBakerUtils.cpp` for exactly
what's matched at each stage.

**Limitation, by design:** if a material's parameters and textures don't
follow a recognizable naming convention, or a channel is genuinely built
by blending multiple textures with no single "the" texture for that
channel, this will find nothing (or possibly the wrong texture) for that
channel — check the Output Log warning, and extend the keyword/suffix
lists in `MaterialBakerUtils.cpp` if your naming convention isn't
covered. Shader baking can be revisited later for specific materials
that need true procedural flattening.

**No packing.** Roughness/Metallic/AO come out as three separate PNGs,
not a combined RMO. Combine them (and add Height) in Substance Painter —
same plan you already had for Height.

## Transparency (foliage/leaves etc)
If a material's blend mode is Masked or Translucent, the exporter looks
for an Opacity/OpacityMask texture the same way as the other channels.
Two outcomes:

- **Alpha packed into the diffuse texture's own alpha channel** (common
  for foliage — SpeedTree-style packs usually do this): detected by
  checking whether the Opacity/OpacityMask lookup resolves to the exact
  same texture object as Diffuse. When it does, the `.mtl`'s `map_d`
  points at the **same PNG** as `map_Kd`. Blender's OBJ importer
  recognizes this and reuses the one image node, wiring its Alpha output
  straight into the Principled BSDF's Alpha input automatically — no
  separate file, no manual node hookup needed on import.
  (VERIFY: this specific Blender behavior is based on general knowledge
  of how its OBJ importer handles matching `map_d`/`map_Kd` paths —
  worth confirming on an actual test import.)
- **Separate opacity/mask texture:** exported as its own
  `<Material>_Opacity.png` and referenced by `map_d` instead.

If the material is Masked/Translucent but no opacity texture can be
found by either matching pass, a warning is logged and the `.mtl` is
left without a `map_d` line for that material (i.e. it'll still import
as fully opaque — not silently wrong, just incomplete).

## Install
1. Copy the `JAObjExporter` folder into your project's `Plugins/` directory.
2. Restart the editor / rebuild via `RunUAT.bat BuildPlugin` (see below).
3. Right-click a StaticMesh in the Content Browser > Export... > choose
   **"Rend2 OBJ, Rend2 textures"** (a separate entry from the plain "OBJ"
   one — see "Exporter collision" below for why).

No extra plugins need enabling for this version — the `MaterialBaking`
dependency from earlier iterations has been dropped entirely.

## Building
`GenerateProjectFiles.bat` / opening the `.sln` directly can hit
Program-Files permission issues depending on install location. The
reliable path found through testing:

```
cd "C:\Program Files\Epic Games\UE_4.27\Engine\Build\BatchFiles"
RunUAT.bat BuildPlugin -Plugin="<path to>\JAObjExporter.uplugin" -Package="<some output folder>" -Rocket
```

Then copy/symlink the built plugin into your project's `Plugins\`
folder (or point a project's `Plugins\` directly at this source and
rebuild through the same command with the project's `.uplugin`-adjacent
path).

## Settings
Edit > Project Settings > Plugins > **JA Rend2 OBJ Exporter**:

- **LOD Index** — which LOD to export geometry/extract textures against.
  Falls back to the mesh's lowest available LOD with a warning if the
  mesh has fewer LODs than requested, rather than failing outright.
- **Texture Subfolder** — optional, e.g. `textures`, if you don't want
  PNGs sitting next to the `.obj`/`.mtl` directly. The `.mtl`'s texture
  references account for this automatically.

## Known limitations / things worth knowing

- **Exporter collision (fixed):** registering under `.obj` directly
  collided with the built-in `UStaticMeshExporterOBJ` — 4.27 has no
  `ExportPriority` field to arbitrate, so the built-in one silently won.
  Fixed by registering under `.r2obj` instead and writing the real
  `.obj`/`.mtl` straight to disk under normal extensions from inside
  `ExportBinary`, so you never actually see the `.r2obj` extension.
- **Axis conversion** (`ConvertPosition`/`ConvertNormal` in
  `Rend2ObjExporter.cpp`) — set to a common UE→OBJ swap (Y/Z swap).
  Verify against your actual Blender/Substance import expectations; flip
  signs there if geometry comes in mirrored or rotated 90 degrees.
- **Roughness/Metallic/AO/Height have no standard OBJ/MTL texture slot.**
  The `.mtl` gets a `# roughness_map <filename>` style comment so the
  path is visible when you open the file — Rend2 itself won't read this
  from the `.mtl`. You'll wire the actual texture references into your
  `.mtr`/shader file separately, same as you already do for hand-authored
  materials.
- **Texture source format handling** in `ExportTextureToPNG` covers
  `TSF_BGRA8`, `TSF_RGBA8`, `TSF_RGBA16` (truncated to 8-bit), and
  `TSF_G8`. Other source formats (HDR variants, compressed-source
  textures) will log a warning and skip rather than write garbage — add
  a case in `MaterialBakerUtils.cpp` if a specific texture needs one.
- **`GetUsedTextures`** is the API this relies on to enumerate every
  texture used by a material — a long-standing, stable `UMaterialInterface`
  function; should behave consistently on 4.27.
- **Naming convention coverage:** the keyword/suffix lists in
  `MaterialBakerUtils.cpp` cover common patterns (`diffuse`/`albedo`/`bc`,
  `normal`/`n`/`nrm`, `roughness`/`r`, `metallic`/`m`, `occlusion`/`ao`,
  `emissive`/`e`/`glow`). If your asset packs use a different convention,
  extend `GetContainsKeywordsForProperty`/`GetSuffixTokensForProperty`
  rather than expecting it to work universally out of the box.

## Batch export
Multi-selecting several StaticMesh assets in the Content Browser and
using Export... should already work without extra code — Unreal's own
export flow loops over the selection and calls this exporter once per
asset. Not yet confirmed via direct testing, but not something this
plugin needs to implement itself either way.
