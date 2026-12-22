// SohDioramaRenderer.m -- see SohDioramaRenderer.h.
#import "SohDioramaRenderer.h"

// Shader inputs, matching the structs in kShaderSource.
typedef struct AreaUniforms {
    simd_float2 depthTerms;  // the projection's z = terms.y / distance - terms.x
    simd_float2 enginePlanes; // near and far, metres
    float glowDistance;      // for light with nothing behind it, metres
    float decodesColor;
} AreaUniforms;

typedef struct PanelUniforms {
    float decodesColor;
    float isOverlay;
} PanelUniforms;

static const float kBaseMargin = 0.03f;    // around the area, of its half side
static const float kBaseThickness = 0.022f; // metres
static const float kBaseSink = 0.0015f;    // below the area's lowest floor, metres
static const int kBoxVertexCount = 36;

static NSString* const kShaderSource =
    @"#include <metal_stdlib>\n"
     "using namespace metal;\n"
     "struct AreaUniforms { float2 depthTerms; float2 enginePlanes; float glowDistance; float decodesColor; };\n"
     "struct PanelUniforms { float decodesColor; float isOverlay; };\n"
     "struct TexturedVertex { float4 position [[position]]; float2 uv; };\n"
     "struct BaseVertex { float4 position [[position]]; float shade; };\n"
     "struct AreaPixel { float4 color [[color(0)]]; float depth [[depth(any)]]; };\n"
     "static float3 decoded(float3 color, float decodes) {\n"
     "  return decodes > 0.5 ? pow(color, float3(2.2)) : color;\n"
     "}\n"
     "vertex TexturedVertex area_vertex(uint index [[vertex_id]]) {\n"
     "  const float2 corners[3] = { float2(-1, -3), float2(3, 1), float2(-1, 1) };\n"
     "  TexturedVertex out;\n"
     "  out.position = float4(corners[index], 0.5, 1.0);\n"
     "  out.uv = float2((corners[index].x + 1.0) * 0.5, 0.5 - corners[index].y * 0.5);\n"
     "  return out;\n"
     "}\n"
     // The engine clears to black at depth 1, so depth says where the area is.
     // Averaging that over the texels being filtered gives soft edges, and the
     // colour is already faded to black there: premultiplied. Flames and glows
     // leave no depth; over the empty room their brightness is their coverage.
     "fragment AreaPixel area_fragment(TexturedVertex in [[stage_in]], texture2d<float> picture [[texture(0)]],\n"
     "                                 depth2d<float> depths [[texture(1)]],\n"
     "                                 constant AreaUniforms& uniforms [[buffer(0)]]) {\n"
     "  constexpr sampler smooth(filter::linear, address::clamp_to_edge);\n"
     "  float3 color = picture.sample(smooth, in.uv).rgb;\n"
     "  float4 around = depths.gather(smooth, in.uv);\n"
     "  float coverage = dot(1.0 - step(0.999999, around), float4(0.25));\n"
     "  float glow = max(color.r, max(color.g, color.b));\n"
     "  float alpha = max(coverage, glow);\n"
     "  if (alpha < 0.004) discard_fragment();\n"
     "  float nearest = min(min(around.x, around.y), min(around.z, around.w));\n"
     "  float near = uniforms.enginePlanes.x, far = uniforms.enginePlanes.y;\n"
     "  float distance = coverage > 0.0 ? far * near / (far - nearest * (far - near)) : uniforms.glowDistance;\n"
     "  AreaPixel out;\n"
     "  out.color = float4(decoded(color, uniforms.decodesColor), alpha);\n"
     "  out.depth = clamp(uniforms.depthTerms.y / distance - uniforms.depthTerms.x, 0.0, 1.0);\n"
     "  return out;\n"
     "}\n"
     "vertex BaseVertex base_vertex(uint index [[vertex_id]], constant float4x4& clipFromBox [[buffer(0)]]) {\n"
     "  const float2 square[6] = { float2(-1, -1), float2(1, -1), float2(1, 1),\n"
     "                             float2(-1, -1), float2(1, 1), float2(-1, 1) };\n"
     "  uint face = index / 6;\n"
     "  float2 corner = square[index % 6];\n"
     "  float side = (face & 1) ? 1.0 : -1.0;\n"
     "  float3 point = float3(corner.x, side, corner.y);\n"
     "  if (face / 2 == 1) point = float3(side, corner.x, corner.y);\n"
     "  if (face / 2 == 2) point = float3(corner.x, corner.y, side);\n"
     "  const float shades[3] = { 0.42, 0.30, 0.24 };\n"
     "  BaseVertex out;\n"
     "  out.position = clipFromBox * float4(point, 1.0);\n"
     "  out.shade = shades[face / 2];\n"
     "  return out;\n"
     "}\n"
     "fragment float4 base_fragment(BaseVertex in [[stage_in]]) {\n"
     "  return float4(float3(in.shade), 1.0);\n"
     "}\n"
     "vertex TexturedVertex panel_vertex(uint index [[vertex_id]], constant float4x4& clipFromPanel [[buffer(0)]]) {\n"
     "  const float2 corners[4] = { float2(-1, -1), float2(1, -1), float2(-1, 1), float2(1, 1) };\n"
     "  TexturedVertex out;\n"
     "  out.position = clipFromPanel * float4(corners[index], 0.0, 1.0);\n"
     "  out.uv = float2((corners[index].x + 1.0) * 0.5, 0.5 - corners[index].y * 0.5);\n"
     "  return out;\n"
     "}\n"
     // The interface is painted on black without alpha (see sohvr_hud_fs in
     // SohImmersive.m), so an overlay's brightness is its coverage.
     "fragment float4 panel_fragment(TexturedVertex in [[stage_in]], texture2d<float> picture [[texture(0)]],\n"
     "                               constant PanelUniforms& uniforms [[buffer(0)]]) {\n"
     "  constexpr sampler smooth(filter::linear, address::clamp_to_edge);\n"
     "  float4 color = picture.sample(smooth, in.uv);\n"
     "  float alpha = 1.0;\n"
     "  if (uniforms.isOverlay > 0.5) {\n"
     "    alpha = max(color.a, saturate((max(color.r, max(color.g, color.b)) - 0.06) * 20.0));\n"
     "    if (alpha < 0.02) discard_fragment();\n"
     "  }\n"
     "  return float4(decoded(color.rgb, uniforms.decodesColor) * alpha, alpha);\n"
     "}\n";

simd_float4x4 SohDioramaMatrix(const float matrix[16]) {
    simd_float4x4 result;
    memcpy(&result, matrix, sizeof(result));
    return result;
}

// Whether the engine's encoded colours must be decoded for this target.
static float DecodesColor(id<MTLTexture> texture, SohDioramaView view) {
    BOOL isEncoded =
        texture.pixelFormat == MTLPixelFormatBGRA8Unorm || texture.pixelFormat == MTLPixelFormatRGBA8Unorm;
    return isEncoded && view.targetIsLinear ? 1.0f : 0.0f;
}

// The base: a slab a little wider than the area, just under its lowest floor.
static simd_float4x4 RoomFromBase(SohDioramaPlacement placement, SohDioramaRegion region) {
    SohDioramaRegion centered = region;
    centered.center = (SohVector3){ 0.0f, 0.0f, 0.0f };
    float roomFromBoard[16];
    SohDiorama_RoomFromGame(placement, centered, roomFromBoard);
    float longer = fmaxf(region.halfX, region.halfZ);
    float unitsPerMetre = 2.0f * longer / placement.width;
    simd_float4x4 boardFromBox = matrix_identity_float4x4;
    boardFromBox.columns[0].x = region.halfX + longer * kBaseMargin;
    boardFromBox.columns[1].y = 0.5f * kBaseThickness * unitsPerMetre;
    boardFromBox.columns[2].z = region.halfZ + longer * kBaseMargin;
    boardFromBox.columns[3].y = -(0.5f * kBaseThickness + kBaseSink) * unitsPerMetre;
    return simd_mul(SohDioramaMatrix(roomFromBoard), boardFromBox);
}

static float DistanceInFront(simd_float4x4 eyeFromRoom, SohVector3 point) {
    return -simd_mul(eyeFromRoom, simd_make_float4(point.x, point.y, point.z, 1.0f)).z;
}

@implementation SohDioramaRenderer {
    id<MTLRenderPipelineState> _areaPipeline;
    id<MTLRenderPipelineState> _basePipeline;
    id<MTLRenderPipelineState> _panelPipeline;
    id<MTLDepthStencilState> _nearestWins;
}

- (nullable instancetype)initWithDevice:(id<MTLDevice>)device
                            colorFormat:(MTLPixelFormat)colorFormat
                            depthFormat:(MTLPixelFormat)depthFormat {
    self = [super init];
    if (self == nil) {
        return nil;
    }
    NSError* error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:kShaderSource options:nil error:&error];
    if (library == nil) {
        NSLog(@"[SohDiorama] shaders failed to compile: %@", error.localizedDescription);
        return nil;
    }
    id<MTLRenderPipelineState> (^pipeline)(NSString*) = ^id<MTLRenderPipelineState>(NSString* name) {
        MTLRenderPipelineDescriptor* descriptor = [MTLRenderPipelineDescriptor new];
        descriptor.label = name;
        descriptor.vertexFunction = [library newFunctionWithName:[name stringByAppendingString:@"_vertex"]];
        descriptor.fragmentFunction = [library newFunctionWithName:[name stringByAppendingString:@"_fragment"]];
        descriptor.depthAttachmentPixelFormat = depthFormat;
        MTLRenderPipelineColorAttachmentDescriptor* color = descriptor.colorAttachments[0];
        color.pixelFormat = colorFormat;
        color.blendingEnabled = YES; // premultiplied
        color.sourceRGBBlendFactor = MTLBlendFactorOne;
        color.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        color.sourceAlphaBlendFactor = MTLBlendFactorOne;
        color.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        NSError* pipelineError = nil;
        id<MTLRenderPipelineState> state = [device newRenderPipelineStateWithDescriptor:descriptor
                                                                                  error:&pipelineError];
        if (state == nil) {
            NSLog(@"[SohDiorama] pipeline %@ failed: %@", name, pipelineError.localizedDescription);
        }
        return state;
    };
    _areaPipeline = pipeline(@"area");
    _basePipeline = pipeline(@"base");
    _panelPipeline = pipeline(@"panel");
    MTLDepthStencilDescriptor* depth = [MTLDepthStencilDescriptor new];
    depth.depthCompareFunction = MTLCompareFunctionGreaterEqual;
    depth.depthWriteEnabled = YES;
    _nearestWins = [device newDepthStencilStateWithDescriptor:depth];
    if (_areaPipeline == nil || _basePipeline == nil || _panelPipeline == nil) {
        return nil;
    }
    return self;
}

- (void)drawBoardWithEncoder:(id<MTLRenderCommandEncoder>)encoder
                        view:(SohDioramaView)view
                   placement:(SohDioramaPlacement)placement
                      region:(SohDioramaRegion)region
                  eyeTexture:(id<MTLTexture>)eyeTexture
                depthTexture:(id<MTLTexture>)depthTexture {
    [encoder setDepthStencilState:_nearestWins];

    simd_float4x4 clipFromBox = simd_mul(view.clipFromEye, simd_mul(view.eyeFromRoom, RoomFromBase(placement, region)));
    [encoder setRenderPipelineState:_basePipeline];
    [encoder setVertexBytes:&clipFromBox length:sizeof(clipFromBox) atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:kBoxVertexCount];

    AreaUniforms uniforms = {
        .depthTerms = simd_make_float2(view.clipFromEye.columns[2].z, view.clipFromEye.columns[3].z),
        .enginePlanes = simd_make_float2(SOH_DIORAMA_NEAR, SOH_DIORAMA_FAR),
        .glowDistance = fmaxf(DistanceInFront(view.eyeFromRoom, placement.center), SOH_DIORAMA_NEAR),
        .decodesColor = DecodesColor(eyeTexture, view),
    };
    [encoder setRenderPipelineState:_areaPipeline];
    [encoder setFragmentBytes:&uniforms length:sizeof(uniforms) atIndex:0];
    [encoder setFragmentTexture:eyeTexture atIndex:0];
    [encoder setFragmentTexture:depthTexture atIndex:1];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
}

- (void)drawPanelWithEncoder:(id<MTLRenderCommandEncoder>)encoder
                        view:(SohDioramaView)view
               roomFromPanel:(simd_float4x4)roomFromPanel
                     texture:(id<MTLTexture>)texture
                       style:(SohDioramaPanelStyle)style {
    simd_float4x4 clipFromPanel = simd_mul(view.clipFromEye, simd_mul(view.eyeFromRoom, roomFromPanel));
    PanelUniforms uniforms = {
        .decodesColor = DecodesColor(texture, view),
        .isOverlay = style == SohDioramaPanelStyleOverlay ? 1.0f : 0.0f,
    };
    [encoder setRenderPipelineState:_panelPipeline];
    [encoder setDepthStencilState:_nearestWins];
    [encoder setVertexBytes:&clipFromPanel length:sizeof(clipFromPanel) atIndex:0];
    [encoder setFragmentBytes:&uniforms length:sizeof(uniforms) atIndex:0];
    [encoder setFragmentTexture:texture atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
}

@end
