// SohDioramaRenderer.h -- draws the diorama into a view of the player's room.
//
// Used by the compositor loop on the headset (SohImmersive.m) and by the
// simulator's preview (SohDioramaPreview.m), so both show the same thing. Depth
// is the compositor's: reversed, 0 far away.
#pragma once

#import <Metal/Metal.h>
#import <simd/simd.h>

#include "SohDiorama.h"

typedef struct SohDioramaView {
    simd_float4x4 clipFromEye;  // the compositor's projection
    simd_float4x4 eyeFromRoom;
    BOOL targetIsLinear;        // the target wants linear colour
} SohDioramaView;

typedef NS_ENUM(NSInteger, SohDioramaPanelStyle) {
    SohDioramaPanelStyleOverlay, // the HUD: black is see-through
    SohDioramaPanelStyleScreen,  // a whole game picture
};

@interface SohDioramaRenderer : NSObject

- (nullable instancetype)initWithDevice:(nonnull id<MTLDevice>)device
                            colorFormat:(MTLPixelFormat)colorFormat
                            depthFormat:(MTLPixelFormat)depthFormat;

// The plain base, then the area as the engine drew it for this eye.
- (void)drawBoardWithEncoder:(nonnull id<MTLRenderCommandEncoder>)encoder
                        view:(SohDioramaView)view
                   placement:(SohDioramaPlacement)placement
                      region:(SohDioramaRegion)region
                  eyeTexture:(nonnull id<MTLTexture>)eyeTexture
                depthTexture:(nonnull id<MTLTexture>)depthTexture;

- (void)drawPanelWithEncoder:(nonnull id<MTLRenderCommandEncoder>)encoder
                        view:(SohDioramaView)view
               roomFromPanel:(simd_float4x4)roomFromPanel
                     texture:(nonnull id<MTLTexture>)texture
                       style:(SohDioramaPanelStyle)style;

@end

// A column-major float[16] as a simd matrix.
simd_float4x4 SohDioramaMatrix(const float matrix[_Nonnull 16]);
