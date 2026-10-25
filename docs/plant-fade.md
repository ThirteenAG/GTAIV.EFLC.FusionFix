# Xbox-anchored procedural plant fade experiment

The selected default/reflect deferred shader paths keep stippling and change
their alpha remap from `saturate(12*a-9)` to `saturate(2.5*a-1.5)`. For the
ordinary small, unlinked entity path, this gives fade width `0.4*W`, reaching
full distance visibility at effective model distance `D`. At `W=50`, this is
the Xbox-like 20-unit transition. Texture alpha, the existing remap selector,
logarithmic depth and the stipple pattern are retained.

Before ordinary plant updates and forced new-camera updates, the CPU sets:

```
generation = max(20 + 0.5*W, 20*M + 0.4*W + 5)
discovery  = generation + 40
```

`W` is the game's internal Detail Distance parameter. `M` is the current main
scene's effective entity-distance multiplier. The 20-unit maximum authored
model distance comes from the vegetation referenced by vanilla's material
generation rules. Modded definitions or other material/LOD paths need their
own limits. This is nominal geometric headroom, not a guarantee of readiness.

## Main-camera multiplier

Plants update before the viewport manager refreshes composite phase settings.
The implementation therefore finds the game viewport's main G-buffer phase
(phase type31, main-scene flag at1A), calls the game's original composite
settings calculator on its live inputs, and multiplies its result by the
renderer base scale. This preserves viewport/phase overrides and the game's
enabled FOV behavior. It does not read the last render pass's cached multiplier
or force the FOV multiplier on when the game has disabled it.

Executable patterns were checked uniquely against CE,1.0.7.0 and1.0.8.0.
The normal/forced-update hooks only change manager offsets14,1C and20 (hex).
Triangle capacity at18, all other pools and phased scheduling are unchanged.
The range is shared with other surface-generated objects, so extending it may
also generate additional clutter. Fixed capacity exhaustion is still possible.

Preferred addresses below are audit evidence, not runtime hardcoded addresses:

| Entry/global | CE | 1.0.7.0 | 1.0.8.0 |
|---|---|---|---|
| BeginUpdate | C869E0 | 924C40 | C17E40 |
| Forced camera update | C86F70 | 924CF0 | C17EF0 |
| Composite calculator | 8F76C0 | 7B3A60 | 89B350 |
| Viewport manager | 118D7F0 | 10F47E0 | 11F8280 |
| Game viewport pointer | 118D800 | 10F47F0 | 11F8290 |
| Detail parameter | 103F714 | F12F28 | F42920 |
| Renderer base scale | 103F6C4 | F12F78 | F42970 |

The main G-buffer constructor sets its main-scene flag; its type getter returns
31. Composite calculation writes only its12-byte output and accounts for the
viewport manager's FOV-enable flag. The renderer separately multiplies the
composite LOD value by the base-scale global; both steps are retained here.

## Test package

The overlay package contains only the rebuilt ASI and the two rebuilt FXC files.
Use it with the matching Fusion Fix installation based on this branch's master
base. Back up the existing three files, then copy the `plugins` and `update`
folders into the game directory. No installation is performed by the build.
Restore those three backed-up files to roll back the experiment.

For optional diagnostics add this to the existing Fusion Fix INI:

```ini
[DEBUG]
PlantFade=1
```

`plugins/GTAIV.PlantFade.log` reports hook installation and range changes, at most
once per second. `mainM` is recomputed from live main-camera inputs. A temporary
missing main scene retains native ranges and is noted in the log. Disable the
diagnostic option after testing.

Start near View22 / Detail41, then vary the sliders independently. At that
reference, the nominal20-unit models should have approximately5.13 units of
margin. Check low Detail with high View, zoom/FOV changes, camera cuts, fast
movement, dense vegetation and reflections. The log's margin is not a report
of actual entity creation or remaining pool capacity.

## Validation

Run `tests\run-plantfade.cmd` for the Win32 range and engine-layout tests. They
cover all integer slider pairs with additional scale factors, invalid inputs,
preservation of every manager byte outside the three range fields, and choosing
the main scene when reflection/other phases precede it. Shader packaging is
verified separately against original-stage bytecode so only PS3 changes.

Build with `premake5 vs2026` and the Release/Win32 Fusion Fix project. Build the
two shader XML files with the repository's RageShaderEditor tool. Standard
project build outputs are not committed. The shader-source submodule commit
and parent gitlink record the source changes.

No in-game visual or performance result is implied by successful compilation.

## Coverage experiment (second test)

The second test changes only `gta_default` and `gta_reflect` PS3. It retains the
first test's `saturate(2.5*a-1.5)` remap and unchanged CPU module. Where the
existing remap selector (`abs(shadowmap_res.x)==0`) applies, it restores combined
texture/vertex alpha and uses a 4x4 ordered Bayer matrix with sixteen thresholds
`(rank+0.5)/16`. The selector is shared with other draws and is not a plant ID.
Other draws retain FF's texture-alpha boost/cutout and 2x2 thresholds.

This is a whole-pixel software approximation, not an implementation of Xbox
hardware alpha-to-mask or its multisample resolve. The retained FF stipple filter
receives the partial-coverage mask through the new maximum threshold (31/32),
rather than stopping it at the previous 0.8 threshold. Its existing spatial
filter kernel is unchanged. It can soften the pattern but cannot reproduce
subpixel coverage or temporal accumulation. No new texture fetches are added;
the shaders execute additional arithmetic, including on unselected draws.

Install the coverage overlay on the first test; it contains only the two FXC
files. Keep the existing ASI and diagnostic INI. A separate rollback archive
restores the first test's two FXC files. Compare the same plants/camera at fixed
sliders, especially early fade, leaf edges, nearby density, camera movement and
reflections. Restoring vertex alpha may expose differences in PC model vertex
data; Xbox/PC geometry vertex colors have not been compared for every model.

Validation checks compiled-stage isolation (only PS3 differs), reassembly,
execution of the compiled coverage arithmetic over a repeated pixel grid,
sixteen distinct thresholds, all seventeen coverage counts including empty/full,
and preservation of the unselected FF threshold pattern. Compilation does not
establish visual quality or GPU cost in game.
