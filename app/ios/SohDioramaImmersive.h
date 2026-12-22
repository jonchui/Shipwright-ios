// SohDioramaImmersive.h -- the diorama's compositor loop and its controls.
#pragma once

#import <CompositorServices/CompositorServices.h>

#include "SohDioramaPlayer.h"

#ifdef __cplusplus
extern "C" {
#endif

// The frame loop, on a dedicated thread like Soh3D_Immersive_Run. It shares VR's
// stop and running flags (gSohVRStop, gSohVRRunning), so every way out of VR
// also leaves the diorama.
void SohDiorama_Immersive_Run(cp_layer_renderer_t layerRenderer);

// Enters or leaves the diorama (SohHostViewController.m).
void Soh_EnterDiorama(bool on);

// Non-zero from entering the diorama until it is dismissed.
int SohDiorama_IsActive(void);

#ifdef __cplusplus
}
#endif
