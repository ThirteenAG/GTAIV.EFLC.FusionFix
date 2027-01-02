#pragma once
#include <stdint.h>

// Resolve "FusionFix_GetApi" from GTAIV.EFLC.FusionFix.asi with GetProcAddress
// and call it as FusionFixGetApi. Unsupported versions return NULL.
// The table and its functions remain valid only while FusionFix is loaded.
#define FUSIONFIX_API_VERSION 1u

// Main deferred scene (_DEFERRED_GBUFFER_3_.r). For a sample z, view-axis distance
// in game units is nearClip * pow(farClip / nearClip, z).
// Check which surface your effect samples. The temporal depth copy uses perspective depth.
#define FUSIONFIX_DEPTH_LOGARITHMIC 1u

// Fixed version 1 layout. A different camera layout requires a new API version.
typedef struct FusionFixCamera
{
    uint32_t sequence; // Changes on publication. Repeated reads can share a sequence. Zero is invalid.
    uint32_t width, height; // Scene viewport in pixels
    float nearClip, farClip; // Game units, along the view axis
    float verticalFov; // Radians
    float jitterX, jitterY; // Projection offset in viewport pixels, positive right and down
    uint32_t depthEncoding; // FUSIONFIX_DEPTH_LOGARITHMIC
} FusionFixCamera;

typedef struct FusionFixApi
{
    uint32_t size, version;
    // Read after the main scene begins. A frame without a scene expires the
    // previous snapshot at end of frame. Device loss clears it immediately.
    // Returns 1 on success, 0 for NULL or unavailable. Skip the effect on failure.
    int (__cdecl *GetCamera)(FusionFixCamera* camera);
} FusionFixApi;

typedef const FusionFixApi* (__cdecl *FusionFixGetApi)(uint32_t version);
