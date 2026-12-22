// SohDioramaPreview.m -- the diorama without a headset, for the simulator.
//
// The remote console's `diorama` command turns the mode on and stands in for the
// headset: it publishes the eye matrices of someone looking at the board, and
// `diorama shot <name>` saves what that person's left eye would see, drawn by the
// headset's own renderer over a plain colour in place of the room. Only in
// simulator builds with the remote console.
#include <TargetConditionals.h>

#if TARGET_OS_SIMULATOR && defined(SOH_REMOTE_CONSOLE) && SOH_REMOTE_CONSOLE
#import <UIKit/UIKit.h>

#include "SohDioramaPlayer.h"
#import "SohDioramaRenderer.h"

extern volatile int gSoh3DMode, gSohVRMode, gSohVREyeVPValid, gSohVRHudPlane, gSohVRRoomMode, gSohVRPairFlat;
extern volatile int gSoh3DEyeW, gSoh3DEyeH;
extern volatile unsigned int gSohVRPoseSeq, gSohVREyeSeqDone;
extern volatile float gSohVREyeVP[2][2][16];
extern void Soh3DEyePairSnapshot(void* textures[2], void* depths[2], unsigned int tags[2]);
extern void Soh3DHudSnapshot(void** texture, unsigned int* tag);
extern void SohIos_VRApplyEnhancementCVars(int on);
extern int SohDioramaPreview_Warp(int entrance);
extern void SohDioramaPreview_CountActors(int* drawn, int* total);
extern int SohDioramaPreview_DropRupee(float offset);
extern int SohDioramaPreview_CountRupees(void);
extern int SohDioramaPreview_Health(void);
extern void SohDioramaPreview_SetRupees(int rupees);
extern int SohDioramaPreview_FindItem(float position[3]);

static const int kWidth = 1280, kHeight = 960;
static const float kTanX = 0.96f, kTanY = 0.72f; // about 88 by 72 degrees
static const float kEyeOffset = 0.032f; // half the distance between the eyes, metres
static const SohVector3 kEyes = { 0.0f, 1.2f, 0.0f };
static const float kLookHeading = 3.14159265f; // towards -z

static SohDioramaPlayer sPlayer;
static float sTurn; // of the board from its first placement, radians
static dispatch_source_t sTimer;

static SohDioramaPlacement TurnedPlacement(void) {
    SohDioramaPlacement placement = sPlayer.board.placement;
    placement.heading += sTurn;
    return placement;
}

static void EyePose(int eye, float roomFromEye[16]) {
    float offset = eye == 0 ? -kEyeOffset : kEyeOffset;
    SohVector3 position = { kEyes.x + offset, kEyes.y, kEyes.z };
    SohVector3 target = sPlayer.board.placement.center;
    target.x += offset;
    target.y += 0.22f; // so that the panel shows too
    SohDiorama_LookAt(position, target, roomFromEye);
}

static void PublishFrame(void) {
    SohDiorama_StepPlayer(&sPlayer, &gSohDioramaArea, kEyes, kLookHeading, 1.0f / 60.0f);
    if (!sPlayer.board.placed || (int)(gSohVRPoseSeq - gSohVREyeSeqDone) > 1) {
        return; // the engine has yet to use the last one
    }
    unsigned int sequence = gSohVRPoseSeq + 1;
    int slot = sequence & 1;
    SohDioramaPlacement placement = TurnedPlacement();
    float projection[16], roomFromGame[16], roomFromEye[16], eyeMatrix[16];
    SohDiorama_Projection(-kTanX, kTanX, -kTanY, kTanY, SOH_DIORAMA_NEAR, SOH_DIORAMA_FAR, projection);
    SohDiorama_RoomFromGame(placement, sPlayer.board.region, roomFromGame);
    for (int eye = 0; eye < 2; eye++) {
        EyePose(eye, roomFromEye);
        SohDiorama_EyeMatrix(projection, roomFromEye, roomFromGame, eyeMatrix);
        for (int element = 0; element < 16; element++) {
            gSohVREyeVP[slot][eye][element] = eyeMatrix[element];
        }
    }
    gSohDioramaFrames[slot] =
        SohDiorama_FrameFor(placement, sPlayer.board.region, gSohDioramaArea.link, kEyes, gSohDioramaCutawayOn);
    SohDiorama_PublishView(&gSohDioramaFrames[slot]);
    gSohVREyeVPValid = 1;
    gSohVRPoseSeq = sequence;
}

static void Start(void) {
    if (sTimer != nil) {
        return;
    }
    sPlayer = (SohDioramaPlayer){ 0 };
    SohDiorama_ForgetPinches();
    gSoh3DEyeW = kWidth;
    gSoh3DEyeH = kHeight;
    gSohVRHudPlane = 1;
    gSohVRRoomMode = 0;
    SohIos_VRApplyEnhancementCVars(1);
    gSohDioramaMode = 1;
    gSohVRMode = 1;
    gSoh3DMode = 1;
    sTimer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0,
                                    dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0));
    dispatch_source_set_timer(sTimer, DISPATCH_TIME_NOW, NSEC_PER_SEC / 60, NSEC_PER_MSEC);
    dispatch_source_set_event_handler(sTimer, ^{ PublishFrame(); });
    dispatch_resume(sTimer);
}

static void Stop(void) {
    if (sTimer == nil) {
        return;
    }
    dispatch_source_cancel(sTimer);
    sTimer = nil;
    gSohVREyeVPValid = 0;
    gSohDioramaViewValid = 0;
    gSoh3DMode = 0;
    gSohVRMode = 0;
    gSohDioramaMode = 0;
    gSoh3DEyeW = gSoh3DEyeH = 0;
    gSohVRPairFlat = 0;
    SohIos_VRApplyEnhancementCVars(0);
}

static id<MTLTexture> NewTarget(id<MTLDevice> device, MTLPixelFormat format, MTLStorageMode storage) {
    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                          width:kWidth
                                                                                         height:kHeight
                                                                                      mipmapped:NO];
    descriptor.usage = MTLTextureUsageRenderTarget;
    descriptor.storageMode = storage;
    return [device newTextureWithDescriptor:descriptor];
}

// The compositor's kind of projection: reversed depth, no far plane.
static simd_float4x4 CompositorProjection(void) {
    simd_float4x4 projection = { 0 };
    projection.columns[0].x = 1.0f / kTanX;
    projection.columns[1].y = 1.0f / kTanY;
    projection.columns[2].w = -1.0f;
    projection.columns[3].z = 0.1f;
    return projection;
}

static BOOL SavePicture(id<MTLTexture> texture, NSString* name) {
    size_t rowBytes = (size_t)kWidth * 4;
    NSMutableData* pixels = [NSMutableData dataWithLength:rowBytes * kHeight];
    [texture getBytes:pixels.mutableBytes
          bytesPerRow:rowBytes
           fromRegion:MTLRegionMake2D(0, 0, kWidth, kHeight)
          mipmapLevel:0];
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGContextRef context = CGBitmapContextCreate(pixels.mutableBytes, kWidth, kHeight, 8, rowBytes, space,
                                                 kCGImageAlphaNoneSkipLast | kCGBitmapByteOrder32Big);
    CGImageRef image = CGBitmapContextCreateImage(context);
    NSString* documents = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject;
    NSString* path = [documents stringByAppendingPathComponent:[name stringByAppendingString:@".png"]];
    BOOL saved = [UIImagePNGRepresentation([UIImage imageWithCGImage:image]) writeToFile:path atomically:YES];
    CGImageRelease(image);
    CGContextRelease(context);
    CGColorSpaceRelease(space);
    return saved;
}

static NSString* Shoot(NSString* name) {
    void* textures[2] = { NULL, NULL };
    void* depths[2] = { NULL, NULL };
    unsigned int tags[2] = { 0, 0 }, hudTag = 0;
    void* hud = NULL;
    Soh3DEyePairSnapshot(textures, depths, tags);
    Soh3DHudSnapshot(&hud, &hudTag);
    id<MTLTexture> eyeTexture = (__bridge id<MTLTexture>)textures[0];
    id<MTLTexture> depthTexture = (__bridge id<MTLTexture>)depths[0];
    id<MTLTexture> hudTexture = (__bridge id<MTLTexture>)hud;
    if (eyeTexture == nil || depthTexture == nil) {
        return @"err no eye pictures yet";
    }
    id<MTLDevice> device = eyeTexture.device;
    static SohDioramaRenderer* renderer;
    static id<MTLCommandQueue> queue;
    if (renderer == nil) {
        renderer = [[SohDioramaRenderer alloc] initWithDevice:device
                                                  colorFormat:MTLPixelFormatRGBA8Unorm
                                                  depthFormat:MTLPixelFormatDepth32Float];
        queue = [device newCommandQueue];
    }
    id<MTLTexture> color = NewTarget(device, MTLPixelFormatRGBA8Unorm, MTLStorageModeShared);
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = color;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0.72, 0.68, 0.62, 1.0); // the room
    pass.depthAttachment.texture = NewTarget(device, MTLPixelFormatDepth32Float, MTLStorageModePrivate);
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    pass.depthAttachment.storeAction = MTLStoreActionDontCare;
    pass.depthAttachment.clearDepth = 0.0;

    float roomFromEye[16], eyeFromRoom[16], roomFromPanel[16];
    EyePose(0, roomFromEye);
    SohDiorama_InvertRigid(roomFromEye, eyeFromRoom);
    SohDioramaView view = { CompositorProjection(), SohDioramaMatrix(eyeFromRoom), NO };
    SohDioramaPlacement placement = TurnedPlacement();
    BOOL isFlat = gSohVRPairFlat != 0;
    id<MTLTexture> panel = isFlat ? eyeTexture : hudTexture;

    id<MTLCommandBuffer> commands = [queue commandBuffer];
    id<MTLRenderCommandEncoder> encoder = [commands renderCommandEncoderWithDescriptor:pass];
    if (!isFlat) {
        [renderer drawBoardWithEncoder:encoder
                                  view:view
                             placement:placement
                                region:sPlayer.board.region
                            eyeTexture:eyeTexture
                          depthTexture:depthTexture];
    }
    if (panel != nil) {
        SohDioramaRegion region = sPlayer.board.region;
        if (isFlat) {
            region.halfX = 0.0f; // nothing on the base
        }
        SohDiorama_PanelPose(placement, region, kEyes, isFlat ? 1.1f : 0.8f,
                             (float)panel.width / (float)panel.height, roomFromPanel);
        [renderer drawPanelWithEncoder:encoder
                                  view:view
                         roomFromPanel:SohDioramaMatrix(roomFromPanel)
                               texture:panel
                                 style:isFlat ? SohDioramaPanelStyleScreen : SohDioramaPanelStyleOverlay];
    }
    [encoder endEncoding];
    [commands commit];
    [commands waitUntilCompleted];
    if (commands.error != nil) {
        return [@"err " stringByAppendingString:commands.error.localizedDescription];
    }
    return SavePicture(color, name) ? [NSString stringWithFormat:@"ok saved flat=%d", isFlat] : @"err not saved";
}

// The room point of a place given in the game, from arguments[first] on.
static SohVector3 RoomPointFromArguments(NSArray<NSString*>* arguments, int first) {
    float matrix[16];
    SohDiorama_RoomFromGame(sPlayer.board.placement, sPlayer.board.region, matrix);
    simd_float4 point = simd_mul(SohDioramaMatrix(matrix),
                                 simd_make_float4(arguments[first].floatValue, arguments[first + 1].floatValue,
                                                  arguments[first + 2].floatValue, 1.0f));
    return (SohVector3){ point.x, point.y, point.z };
}

static NSString* DescribeHands(void) {
    SohVector3 feet = { 0 };
    int isHeld = SohDiorama_HeldLink(&feet);
    SohDioramaArea area = gSohDioramaArea;
    return [NSString stringWithFormat:@"ok held=%d link=%.0f,%.0f,%.0f rupees=%d health=%d room=%d", isHeld, area.link.x,
                                      area.link.y, area.link.z, SohDioramaPreview_CountRupees(),
                                      SohDioramaPreview_Health(), area.room];
}

static NSString* Describe(void) {
    int drawn, total;
    SohDioramaPreview_CountActors(&drawn, &total);
    SohDioramaArea area = gSohDioramaArea;
    return [NSString
        stringWithFormat:@"ok on=%d flat=%d valid=%d scene=%d room=%d link=%.0f,%.0f,%.0f measured=%d "
                         @"size=%.0fx%.0f floor=%.0f region=%.0f,%.0f,%.0f half=%.0fx%.0f height=%.0f board=%.2f,%.2f,%.2f heading=%.2f width=%.2f actors=%d/%d view=%.2f,%.2f",
                         gSohDioramaMode, gSohVRPairFlat, area.valid, area.scene, area.room, area.link.x, area.link.y,
                         area.link.z, area.measured, area.roomMax.x - area.roomMin.x, area.roomMax.z - area.roomMin.z,
                         area.floorHeight, sPlayer.board.region.center.x, sPlayer.board.region.center.y, sPlayer.board.region.center.z,
                         sPlayer.board.region.halfX,
                         sPlayer.board.region.halfZ, sPlayer.board.region.height, sPlayer.board.placement.center.x,
                         sPlayer.board.placement.center.y, sPlayer.board.placement.center.z,
                         sPlayer.board.placement.heading, sPlayer.board.placement.width, drawn, total, gSohDioramaViewHeading, gSohDioramaViewPitch];
}

NSString* SohDioramaPreview_HandleCommand(NSArray<NSString*>* arguments) {
    NSString* command = arguments.firstObject ?: @"";
    NSString* value = arguments.count > 1 ? arguments[1] : @"";
    if ([command isEqualToString:@"on"]) {
        dispatch_async(dispatch_get_main_queue(), ^{ Start(); });
        return @"ok";
    }
    if ([command isEqualToString:@"off"]) {
        dispatch_async(dispatch_get_main_queue(), ^{ Stop(); });
        return @"ok";
    }
    if ([command isEqualToString:@"cull"]) {
        gSohDioramaCullingOn = value.intValue;
        return @"ok";
    }
    if ([command isEqualToString:@"cut"]) {
        gSohDioramaCutawayOn = value.intValue;
        return @"ok";
    }
    if ([command isEqualToString:@"reach"]) {
        gSohDioramaReach = value.floatValue;
        return @"ok";
    }
    if ([command isEqualToString:@"zoom"]) {
        if (value.length == 0) {
            SohDiorama_StepZoom();
        } else {
            SohDiorama_SetZoom((SohDioramaZoom)(value.intValue % SOH_DIORAMA_ZOOM_COUNT));
        }
        return @"ok";
    }
    if ([command isEqualToString:@"turn"]) {
        sTurn = value.floatValue * 3.14159265f / 180.0f;
        return @"ok";
    }
    if ([command isEqualToString:@"pinch"] && arguments.count == 5) {
        SohDiorama_PinchMoved(value.intValue, arguments[2].floatValue, arguments[3].floatValue,
                              arguments[4].floatValue);
        return @"ok";
    }
    // The same, with the pinch at a place in the game.
    if ([command isEqualToString:@"pinchat"] && arguments.count == 5) {
        SohVector3 point = RoomPointFromArguments(arguments, 2);
        SohDiorama_PinchMoved(value.intValue, point.x, point.y, point.z);
        return @"ok";
    }
    if ([command isEqualToString:@"touchat"] && arguments.count == 4) {
        SohVector3 point = RoomPointFromArguments(arguments, 1);
        SohVector3 fingertips[SOH_DIORAMA_FINGERS] = { point, point, point, point, point };
        SohDiorama_SetFingertips(0, fingertips);
        return @"ok";
    }
    if ([command isEqualToString:@"nohand"]) {
        SohDiorama_SetFingertips(0, NULL);
        return @"ok";
    }
    if ([command isEqualToString:@"rupee"]) {
        return SohDioramaPreview_DropRupee(value.floatValue) ? @"ok" : @"err no rupee";
    }
    if ([command isEqualToString:@"purse"]) {
        SohDioramaPreview_SetRupees(value.intValue);
        return @"ok";
    }
    if ([command isEqualToString:@"item"]) {
        float position[3];
        return SohDioramaPreview_FindItem(position)
                   ? [NSString stringWithFormat:@"ok item=%.0f,%.0f,%.0f", position[0], position[1], position[2]]
                   : @"ok none";
    }
    if ([command isEqualToString:@"hands"]) {
        return DescribeHands();
    }
    if ([command isEqualToString:@"release"]) {
        SohDiorama_PinchEnded(value.intValue);
        return @"ok";
    }
    if ([command isEqualToString:@"reset"]) {
        SohDiorama_Reset();
        return @"ok";
    }
    if ([command isEqualToString:@"warp"]) {
        return SohDioramaPreview_Warp((int)strtol(value.UTF8String, NULL, 16)) ? @"ok" : @"err not in an area";
    }
    if ([command isEqualToString:@"shot"] && value.length > 0) {
        return Shoot(value.lastPathComponent);
    }
    return Describe();
}
#endif
