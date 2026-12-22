// SohDioramaImmersive.m -- see SohDioramaImmersive.h.
//
// Each frame: read the head and the pinches, move the board, publish the two eye
// matrices for the engine (the VR path of overlay 0031), take the newest pair of
// eye pictures and draw them over the room, presented against the head pose they
// were made for.
#import "SohDioramaImmersive.h"

#import <ARKit/ARKit.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#include <unistd.h>

#import "SohDioramaRenderer.h"
#import "SohImmersive.h"

// The engine's side of the VR path; see SohIosShell.m and overlay 0031.
extern volatile int gSohVRMode, gSohVREyeVPValid, gSohVRCamValid, gSohVRPairFlat, gSohVRHudPlane, gSohVRRoomMode;
extern volatile int gSohVRFpActive, gSohVRRefreshHz, gSoh3DEyeW, gSoh3DEyeH;
extern volatile unsigned int gSohVRPoseSeq, gSohVREyeSeqDone;
extern volatile float gSohVREyeVP[2][2][16];
extern void Soh3DEyePairSnapshot(void* textures[2], void* depths[2], unsigned int tags[2]);
extern void Soh3DHudSnapshot(void** texture, unsigned int* tag);
extern void SohIos_RequestMemoryTrim(const char* why);
extern void SohIos_VrNote(const char* what, const char* detail);
extern float SohVR_GetEyeBudget(void);

static const float kOverlayWidth = 0.8f;  // the HUD, metres
static const float kScreenWidth = 1.1f;   // menus and painted rooms, metres
static const double kLongestStep = 0.1;   // seconds
static const double kEngineTimeout = 0.25;  // publish again if the engine never answers, seconds
static const double kPairWait = 0.008;      // at most this long for a fresh pair, seconds
static const int kSizeHoldFrames = 120;     // before a new eye size is adopted

enum { kPublishedCount = 8 };

int SohDiorama_IsActive(void) {
    return gSohDioramaMode;
}

// --- One session's state -----------------------------------------------------

// What a published pose was made with, until its pictures are shown.
typedef struct Published {
    unsigned int sequence; // 0 when empty
    ar_device_anchor_t anchor;
    SohDioramaPlacement placement;
    SohDioramaRegion region;
    BOOL hasBoard; // false until there is an area to show
} Published;

@interface SohDioramaSession : NSObject
@end

@implementation SohDioramaSession {
    cp_layer_renderer_t _layerRenderer;
    ar_session_t _arSession;
    ar_world_tracking_provider_t _worldTracking;
    ar_session_t _handSession; // apart from the head's, which must run without the permission for hands
    ar_hand_tracking_provider_t _handTracking;
    ar_hand_anchor_t _handAnchors[SOH_DIORAMA_HANDS];
    id<MTLCommandQueue> _queue;
    SohDioramaRenderer* _renderer;
    BOOL _targetIsLinear;

    SohDioramaPlayer _player;

    Published _published[kPublishedCount];
    double _publishedTime;
    double _lastFrameTime;

    id<MTLTexture> _eyeTextures[2];
    id<MTLTexture> _eyeDepths[2];
    unsigned int _pairTag;
    id<MTLTexture> _hudTexture;

    int _wantedWidth, _wantedHeight, _wantedFrames;
    double _rateWindowStart;
    int _rateWindowFrames;
}

- (instancetype)initWithLayerRenderer:(cp_layer_renderer_t)layerRenderer {
    self = [super init];
    if (self != nil) {
        _layerRenderer = layerRenderer;
        _worldTracking = ar_world_tracking_provider_create(ar_world_tracking_configuration_create());
        _arSession = ar_session_create();
        ar_session_run(_arSession, ar_data_providers_create_with_data_providers(_worldTracking, NULL));
        [self startHandTracking];
    }
    return self;
}

// Asks for permission the first time. Refused, or unsupported, there are no
// fingertips and pinches stay where the system reports them.
- (void)startHandTracking {
    if (!ar_hand_tracking_provider_is_supported()) {
        return;
    }
    for (int hand = 0; hand < SOH_DIORAMA_HANDS; hand++) {
        _handAnchors[hand] = ar_hand_anchor_create();
    }
    _handTracking = ar_hand_tracking_provider_create(ar_hand_tracking_configuration_create());
    _handSession = ar_session_create();
    ar_session_run(_handSession, ar_data_providers_create_with_data_providers(_handTracking, NULL));
}

// Runs until asked to stop. YES when the system took the space away.
- (BOOL)run {
    while (gSohVRStop == 0) {
        switch (cp_layer_renderer_get_state(_layerRenderer)) {
            case cp_layer_renderer_state_paused:
                cp_layer_renderer_wait_until_running(_layerRenderer);
                break;
            case cp_layer_renderer_state_invalidated:
                return YES;
            case cp_layer_renderer_state_running:
            default:
                @autoreleasepool {
                    [self drawFrame];
                }
                break;
        }
    }
    return NO;
}

- (void)drawFrame {
    cp_frame_t frame = cp_layer_renderer_query_next_frame(_layerRenderer);
    if (frame == NULL) {
        return;
    }
    cp_frame_timing_t timing = cp_frame_predict_timing(frame);
    cp_frame_start_update(frame);
    cp_frame_end_update(frame);
    cp_time_wait_until(cp_frame_timing_get_optimal_input_time(timing));
    cp_frame_start_submission(frame);
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    cp_drawable_t drawable = cp_frame_query_drawable(frame);
#pragma clang diagnostic pop
    if (drawable == NULL) {
        return; // the frame is no longer valid, so it must not be ended either
    }
    [self prepareForDrawable:drawable];

    ar_device_anchor_t anchor = ar_device_anchor_create();
    CFTimeInterval presentationTime = cp_time_to_cf_time_interval(
        cp_frame_timing_get_presentation_time(cp_drawable_get_frame_timing(drawable)));
    BOOL isTracked = ar_world_tracking_provider_query_device_anchor_at_timestamp(
                         _worldTracking, presentationTime, anchor) == ar_device_anchor_query_status_success;
    if (isTracked) {
        simd_float4x4 roomFromDevice = ar_device_anchor_get_origin_from_anchor_transform(anchor);
        [self reportHandsAt:presentationTime];
        [self moveBoardWithHead:roomFromDevice];
        [self adoptEyeSize:drawable];
        [self publishForDrawable:drawable anchor:anchor roomFromDevice:roomFromDevice];
    }
    double deadline = cp_time_to_cf_time_interval(cp_frame_timing_get_rendering_deadline(timing)) - 0.002;
    [self takePairUntil:fmin(CACurrentMediaTime() + kPairWait, deadline)];
    [self presentDrawable:drawable liveAnchor:anchor];
    cp_frame_end_submission(frame);
    [self measureRate];
}

- (void)prepareForDrawable:(cp_drawable_t)drawable {
    if (_queue != nil) {
        return;
    }
    id<MTLTexture> color = cp_drawable_get_color_texture(drawable, 0);
    MTLPixelFormat format = color.pixelFormat;
    _queue = [color.device newCommandQueue];
    _targetIsLinear = format == MTLPixelFormatBGRA8Unorm_sRGB || format == MTLPixelFormatRGBA8Unorm_sRGB ||
                      format == MTLPixelFormatRGBA16Float;
    _renderer = [[SohDioramaRenderer alloc] initWithDevice:color.device
                                               colorFormat:format
                                               depthFormat:cp_drawable_get_depth_texture(drawable, 0).pixelFormat];
}

// --- The hands ---------------------------------------------------------------

- (void)reportHandsAt:(CFTimeInterval)time {
    if (_handTracking == nil) {
        return;
    }
    BOOL isKnown = ar_data_provider_get_state(_handTracking) == ar_data_provider_state_running &&
                   ar_hand_tracking_provider_query_anchors_at_timestamp(_handTracking, time, _handAnchors[0],
                                                                        _handAnchors[1]) ==
                       ar_hand_anchor_query_status_success;
    for (int hand = 0; hand < SOH_DIORAMA_HANDS; hand++) {
        SohVector3 fingertips[SOH_DIORAMA_FINGERS];
        BOOL isTracked = isKnown && ReadFingertips(_handAnchors[hand], fingertips);
        SohDiorama_SetFingertips(hand, isTracked ? fingertips : NULL);
    }
}

static BOOL ReadFingertips(ar_hand_anchor_t anchor, SohVector3 fingertips[SOH_DIORAMA_FINGERS]) {
    static const ar_hand_skeleton_joint_name_t kTips[SOH_DIORAMA_FINGERS] = {
        ar_hand_skeleton_joint_name_thumb_tip,       ar_hand_skeleton_joint_name_index_finger_tip,
        ar_hand_skeleton_joint_name_middle_finger_tip, ar_hand_skeleton_joint_name_ring_finger_tip,
        ar_hand_skeleton_joint_name_little_finger_tip,
    };
    ar_hand_skeleton_t skeleton =
        ar_trackable_anchor_is_tracked(anchor) ? ar_hand_anchor_get_hand_skeleton(anchor) : nil;
    if (skeleton == nil) {
        return NO;
    }
    simd_float4x4 roomFromHand = ar_anchor_get_origin_from_anchor_transform(anchor);
    for (int finger = 0; finger < SOH_DIORAMA_FINGERS; finger++) {
        ar_skeleton_joint_t joint = ar_hand_skeleton_get_joint_named(skeleton, kTips[finger]);
        simd_float4 tip = simd_mul(roomFromHand, ar_skeleton_joint_get_anchor_from_joint_transform(joint)).columns[3];
        fingertips[finger] = (SohVector3){ tip.x, tip.y, tip.z };
    }
    return YES;
}

// --- The board ---------------------------------------------------------------

- (void)moveBoardWithHead:(simd_float4x4)roomFromDevice {
    double now = CACurrentMediaTime();
    float seconds = (float)fmin(now - _lastFrameTime, kLongestStep);
    _lastFrameTime = now;
    simd_float4 position = roomFromDevice.columns[3], backwards = roomFromDevice.columns[2];
    SohDiorama_StepPlayer(&_player, &gSohDioramaArea, (SohVector3){ position.x, position.y, position.z },
                          atan2f(-backwards.x, -backwards.z), seconds);
}

// --- For the engine ----------------------------------------------------------

static simd_float4x4 CompositorProjection(cp_drawable_t drawable, size_t viewIndex) {
    return cp_drawable_compute_projection(drawable, cp_axis_direction_convention_right_up_back, viewIndex);
}

// The engine draws at the size of an eye's viewport, within VR's budget. A new
// size must last a while: changing it rebuilds the engine's framebuffers.
- (void)adoptEyeSize:(cp_drawable_t)drawable {
    MTLViewport viewport =
        cp_view_texture_map_get_viewport(cp_view_get_view_texture_map(cp_drawable_get_view(drawable, 0)));
    double longest = fmax(viewport.width, viewport.height);
    if (longest < 1.0) {
        return;
    }
    double scale = fmin(1.0, SohVR_GetEyeBudget() / longest);
    int width = (int)(viewport.width * scale) & ~1, height = (int)(viewport.height * scale) & ~1;
    if (width != _wantedWidth || height != _wantedHeight) {
        _wantedWidth = width;
        _wantedHeight = height;
        _wantedFrames = 0;
    }
    _wantedFrames++;
    if (gSoh3DEyeW == 0 || _wantedFrames == kSizeHoldFrames) {
        gSoh3DEyeW = width;
        gSoh3DEyeH = height;
    }
}

- (void)publishForDrawable:(cp_drawable_t)drawable
                    anchor:(ar_device_anchor_t)anchor
            roomFromDevice:(simd_float4x4)roomFromDevice {
    // The other slot is free only once the engine has finished with the last pose.
    double now = CACurrentMediaTime();
    BOOL engineIsBusy = gSohVREyeSeqDone != gSohVRPoseSeq;
    if (engineIsBusy && now - _publishedTime < kEngineTimeout) {
        return;
    }
    unsigned int sequence = gSohVRPoseSeq + 1;
    if (sequence == 0) {
        sequence = 2; // 0 means no pose; keep the slots alternating
    }
    int slot = sequence & 1;
    size_t viewCount = cp_drawable_get_view_count(drawable);

    if (_player.board.placed) {
        float roomFromGame[16];
        SohDiorama_RoomFromGame(_player.board.placement, _player.board.region, roomFromGame);
        simd_float3 eyes = simd_make_float3(0.0f, 0.0f, 0.0f);
        for (size_t eye = 0; eye < 2; eye++) {
            size_t viewIndex = eye < viewCount ? eye : 0;
            simd_float4x4 roomFromEye =
                simd_mul(roomFromDevice, cp_view_get_transform(cp_drawable_get_view(drawable, viewIndex)));
            eyes += roomFromEye.columns[3].xyz * 0.5f;
            simd_float4x4 compositor = CompositorProjection(drawable, viewIndex);
            float scaleX = compositor.columns[0].x, scaleY = compositor.columns[1].y;
            float shiftX = compositor.columns[2].x, shiftY = compositor.columns[2].y;
            float projection[16], eyeMatrix[16];
            SohDiorama_Projection((shiftX - 1.0f) / scaleX, (shiftX + 1.0f) / scaleX, (shiftY - 1.0f) / scaleY,
                                  (shiftY + 1.0f) / scaleY, SOH_DIORAMA_NEAR, SOH_DIORAMA_FAR, projection);
            SohDiorama_EyeMatrix(projection, (const float*)&roomFromEye, roomFromGame, eyeMatrix);
            for (int element = 0; element < 16; element++) {
                gSohVREyeVP[slot][eye][element] = eyeMatrix[element];
            }
        }
        gSohDioramaFrames[slot] = SohDiorama_FrameFor(_player.board.placement, _player.board.region, gSohDioramaArea.link,
                                                      (SohVector3){ eyes.x, eyes.y, eyes.z }, gSohDioramaCutawayOn);
        SohDiorama_PublishView(&gSohDioramaFrames[slot]);
        gSohVREyeVPValid = 1;
    }
    _published[sequence % kPublishedCount] = (Published){ sequence, anchor, _player.board.placement, _player.board.region,
                                                             _player.board.placed };
    _publishedTime = now;
    gSohVRPoseSeq = sequence;
}

// Adopts the newest pictures whose two eyes belong together, waiting a little
// for those of the last published pose.
- (void)takePairUntil:(double)deadline {
    for (;;) {
        void* textures[2] = { NULL, NULL };
        void* depths[2] = { NULL, NULL };
        unsigned int tags[2] = { 0, 0 }, hudTag = 0;
        Soh3DEyePairSnapshot(textures, depths, tags);
        if (textures[0] != NULL && textures[1] != NULL && tags[0] != 0 && tags[0] == tags[1]) {
            for (int eye = 0; eye < 2; eye++) {
                _eyeTextures[eye] = (__bridge id<MTLTexture>)textures[eye];
                _eyeDepths[eye] = (__bridge id<MTLTexture>)depths[eye];
            }
            _pairTag = tags[0];
        }
        void* hud = NULL;
        Soh3DHudSnapshot(&hud, &hudTag);
        _hudTexture = (__bridge id<MTLTexture>)hud;
        if (_pairTag == gSohVRPoseSeq || CACurrentMediaTime() >= deadline) {
            return;
        }
        usleep(250);
    }
}

// Tells the engine how often to draw: the display's rate, or a whole fraction of
// it that is within 60 a second.
- (void)measureRate {
    double now = CACurrentMediaTime();
    _rateWindowFrames++;
    if (_rateWindowStart == 0.0) {
        _rateWindowStart = now;
        _rateWindowFrames = 0;
        return;
    }
    double elapsed = now - _rateWindowStart;
    if (elapsed < 1.0) {
        return;
    }
    int rate = SohDiorama_EngineRate((float)(_rateWindowFrames / elapsed));
    if (rate > 0) {
        gSohVRRefreshHz = rate;
    }
    _rateWindowStart = now;
    _rateWindowFrames = 0;
}

// --- For the player ----------------------------------------------------------

- (void)presentDrawable:(cp_drawable_t)drawable liveAnchor:(ar_device_anchor_t)liveAnchor {
    Published* published = &_published[_pairTag % kPublishedCount];
    BOOL isFlat = gSohVRPairFlat != 0;
    BOOL isKnown = _pairTag != 0 && published->sequence == _pairTag;
    BOOL showsBoard =
        isKnown && published->hasBoard && !isFlat && _eyeDepths[0] != nil && _eyeDepths[1] != nil;
    // The board's pictures are right only for the head pose they were made for;
    // the system adjusts them to the newest one. A flat panel can use that.
    ar_device_anchor_t anchor = showsBoard ? published->anchor : liveAnchor;
    SohDioramaPlacement placement = showsBoard ? published->placement : _player.board.placement;
    SohDioramaRegion region = { 0 };
    if (showsBoard) {
        region = published->region;
    }
    cp_drawable_set_device_anchor(drawable, anchor);
    simd_float4x4 roomFromDevice = ar_device_anchor_get_origin_from_anchor_transform(anchor);

    id<MTLCommandBuffer> commands = [_queue commandBuffer];
    size_t viewCount = cp_drawable_get_view_count(drawable);
    for (size_t index = 0; index < viewCount; index++) {
        cp_view_t cpView = cp_drawable_get_view(drawable, index);
        cp_view_texture_map_t map = cp_view_get_view_texture_map(cpView);
        id<MTLRenderCommandEncoder> encoder =
            [commands renderCommandEncoderWithDescriptor:[self passForDrawable:drawable map:map]];
        [encoder setViewport:cp_view_texture_map_get_viewport(map)];
        SohDioramaView view = {
            CompositorProjection(drawable, index),
            simd_inverse(simd_mul(roomFromDevice, cp_view_get_transform(cpView))),
            _targetIsLinear,
        };
        size_t eye = index < 2 ? index : 0;
        if (showsBoard) {
            [_renderer drawBoardWithEncoder:encoder
                                       view:view
                                  placement:placement
                                     region:region
                                 eyeTexture:_eyeTextures[eye]
                               depthTexture:_eyeDepths[eye]];
        }
        if (_player.hasSeat && isKnown) {
            [self drawPanelWithEncoder:encoder view:view placement:placement region:region isFlat:isFlat];
        }
        [encoder endEncoding];
    }
    cp_drawable_encode_present(drawable, commands);
    [commands commit];
}

- (void)drawPanelWithEncoder:(id<MTLRenderCommandEncoder>)encoder
                        view:(SohDioramaView)view
                   placement:(SohDioramaPlacement)placement
                      region:(SohDioramaRegion)region
                      isFlat:(BOOL)isFlat {
    id<MTLTexture> texture = isFlat ? _eyeTextures[0] : _hudTexture;
    if (texture == nil) {
        return;
    }
    float roomFromPanel[16];
    SohDiorama_PanelPose(placement, region, _player.seatEyes, isFlat ? kScreenWidth : kOverlayWidth,
                         (float)texture.width / (float)texture.height, roomFromPanel);
    [_renderer drawPanelWithEncoder:encoder
                               view:view
                      roomFromPanel:SohDioramaMatrix(roomFromPanel)
                            texture:texture
                              style:isFlat ? SohDioramaPanelStyleScreen : SohDioramaPanelStyleOverlay];
}

- (MTLRenderPassDescriptor*)passForDrawable:(cp_drawable_t)drawable map:(cp_view_texture_map_t)map {
    size_t textureIndex = cp_view_texture_map_get_texture_index(map);
    size_t slice = cp_view_texture_map_get_slice_index(map);
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = cp_drawable_get_color_texture(drawable, textureIndex);
    pass.colorAttachments[0].slice = slice;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0.0, 0.0, 0.0, 0.0); // the room
    pass.depthAttachment.texture = cp_drawable_get_depth_texture(drawable, textureIndex);
    pass.depthAttachment.slice = slice;
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    pass.depthAttachment.storeAction = MTLStoreActionStore;
    pass.depthAttachment.clearDepth = 0.0; // far away
    size_t rateMapCount = cp_drawable_get_rasterization_rate_map_count(drawable);
    if (rateMapCount > 0) {
        size_t rateMapIndex = textureIndex < rateMapCount ? textureIndex : 0;
        pass.rasterizationRateMap = cp_drawable_get_rasterization_rate_map(drawable, rateMapIndex);
    }
    return pass;
}

@end

// --- The loop ----------------------------------------------------------------

void SohDiorama_Immersive_Run(cp_layer_renderer_t layerRenderer) {
    gSohVRStop = 0;
    gSohVRRunning = 1;
    gSohVRCamValid = 0;
    gSohVRHudPlane = 1;
    gSohVRRoomMode = 0; // painted rooms go to the flat panel
    SohDiorama_ForgetPinches();
    SohIos_VrNote("diorama loop started", "");

    BOOL endedBySystem;
    @autoreleasepool {
        SohDioramaSession* session = [[SohDioramaSession alloc] initWithLayerRenderer:layerRenderer];
        endedBySystem = [session run];
    }

    // As at the end of SohVR_Immersive_Run: the engine gets its own camera and
    // sizes back. What the game thread writes (gSohVROverlayDL) is left to it.
    gSohVREyeVPValid = 0;
    gSohDioramaViewValid = 0;
    gSohVRPairFlat = 0;
    gSohVRFpActive = 0;
    gSohVRRefreshHz = 0;
    gSoh3DEyeW = 0;
    gSoh3DEyeH = 0;
    SohDiorama_ForgetPinches();
    SohIos_RequestMemoryTrim("diorama-exit");
    SohIos_VrNote("diorama loop ended", endedBySystem ? "by the system" : "as asked");
    if (endedBySystem) {
        Soh3D_Immersive_Ended();
    }
    gSohVRRunning = 0; // last: the shell waits for it
}
