# Procedural plant preparation and capacity

The branch uses upstream Fusion Fix shaders. The CPU reserves preparation
distance for the proposed wider fade, which was tested separately. The proposed
`saturate(2.5*a-1.5)` remap gives a `0.4*W` transition for the ordinary small,
unlinked entity path. At `W=50`, that is a 20-unit transition.

Before `CPlantMgr::BeginUpdate` and `CPlantMgr::PreUpdateOnceForNewCameraPosInternal`,
the CPU sets:

```
generation = max(20 + 0.5*W, 20*M + 0.4*W + 5)
discovery  = generation + 40
```

`W` is the internal Detail Distance fade parameter. `M` is the live main
scene's effective entity-distance multiplier. The 20-unit authored model
distance is the largest among the audited vegetation referenced by vanilla's
surface rules. The resulting five units are nominal preparation distance for
these models. The range is shared with other surface-generated procobjs.

The viewport manager stores the composite phase settings after plants update.
The hook calls `CViewportManager::ComputeCompositeRenderSettings` for the main
G-buffer phase on the game viewport, then applies the renderer's base scale.
This accounts for viewport and phase overrides and the game's FOV setting.

The triangle capacity is set in `CPlantMgr::Initialise` and used by
`CPlantMgr::ReloadConfig` for the main array and both render copies.
`CProcObjectMan::InitSession` keeps its original 512 inline records and links
512 more to its free list via `CList::AddItem`. The pending addition allocation
and its two capacity fields use 1,024 entries. The native collision-bound
cache and generation cadence remain in use.

Enable `[DEBUG] PlantFade=1` in the Fusion Fix INI to record hook installation
and preparation ranges in `plugins/GTAIV.PlantFade.log`. The log reports the
calculated margin, not individual creation times or pool occupancy.

Run `tests\run-plantfade.cmd` for slider, main-phase and manager-field checks.
Use Meadows Park and another dense location for in-game checks while varying
View and Detail Distance independently. Include camera cuts and fast movement.
