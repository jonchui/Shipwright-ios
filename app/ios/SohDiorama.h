// SohDiorama.h -- the tabletop "Diorama" mode's mathematics and shared state.
//
// The current area is drawn as a small board standing in the player's room.
// Everything here is plain C with no platform or engine dependency, so that
// tests/diorama/SohDioramaTest.c runs on the Mac. Three callers use it:
//   * the compositor loop (SohImmersive.m) places the board and publishes a
//     frame (eye matrices plus a SohDioramaFrame) for the engine to draw;
//   * the Fast3D interpreter (overlay 0070) crops and cuts away triangles;
//   * the game (overlays 0071-0074) reports Link's position and reads how the
//     board is seen.
//
// Conventions: matrices are column-major float[16] for column vectors, which is
// the same memory as Fast3D's row-vector [4][4]. Rooms are metres, y up, and an
// eye looks down its -z. Game space is right-handed with y up too. A heading is
// the direction (sin h, 0, cos h).
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef struct SohVector3 {
    float x, y, z;
} SohVector3;

// Where the board stands in the room.
typedef struct SohDioramaPlacement {
    SohVector3 center; // the middle of the base's top, metres
    float heading;     // turn of game space about the vertical, radians
    float width;       // the board's longer side, metres
} SohDioramaPlacement;

// The part of the game world on the board: an upright box.
typedef struct SohDioramaRegion {
    SohVector3 center; // game units; y is the height resting on the base's top
    float halfX, halfZ; // game units; the longer one spans the board's width
    float height;       // game units shown above the base
} SohDioramaRegion;

// What the interpreter needs to crop and cut one published frame.
typedef struct SohDioramaFrame {
    SohVector3 boxMin, boxMax; // game units
    SohVector3 link;           // Link's feet
    SohVector3 viewer;         // the midpoint of the player's eyes, game units
    int cutawayEnabled;
} SohDioramaFrame;

// What the engine reports back about the area being drawn.
typedef struct SohDioramaArea {
    int valid;            // Link exists and the area is being drawn
    int scene, room;      // a change of scene snaps the board instead of gliding it
    SohVector3 link;      // Link's feet
    float cameraHeading;  // the game camera's, radians
    int measured;         // roomMin/roomMax hold a measurement
    SohVector3 roomMin, roomMax; // of the room geometry
    float floorHeight;    // the lowest ground of any size on the board
    float wholeFloorHeight; // the lowest with a good share of the whole room's ground
    SohVector3 mapMin, mapMax; // x and z only: the room without what stands far outside its ground
} SohDioramaArea;

// How much of an area is shown at once.
typedef enum SohDioramaZoom {
    SOH_DIORAMA_ZOOM_CLOSE,
    SOH_DIORAMA_ZOOM_WIDE,
    SOH_DIORAMA_ZOOM_FAR,
    SOH_DIORAMA_ZOOM_WHOLE, // all of it: the board's edges stay put as Link walks
    SOH_DIORAMA_ZOOM_COUNT,
} SohDioramaZoom;

// --- Shared state (defined in SohDiorama.c) ----------------------------------

extern volatile int gSohDioramaMode;       // non-zero while the diorama is shown
extern volatile int gSohDioramaCullingOn;  // testing only: keep the camera's culling
extern volatile int gSohDioramaCutawayOn;  // non-zero: open a window to Link
extern volatile int gSohDioramaZoom;       // a SohDioramaZoom; change it with SohDiorama_SetZoom
extern volatile float gSohDioramaReach;    // game units shown on each side of Link in a large area; infinite for all
extern volatile int gSohDioramaViewValid;  // the two below hold a view
extern volatile float gSohDioramaViewHeading; // viewer -> board in game space, radians
extern volatile float gSohDioramaViewPitch;   // how far down the viewer looks, radians
extern SohDioramaFrame gSohDioramaFrames[2];  // by pose slot, like gSohVREyeVP
extern SohDioramaArea gSohDioramaArea;

// --- Placing the board -------------------------------------------------------

void SohDiorama_SetZoom(SohDioramaZoom zoom);

// How wide the board stands at first, metres: larger for a larger part of the
// game, up to the zoom's width.
float SohDiorama_ViewWidth(SohDioramaZoom zoom, SohDioramaRegion region);

// The board at another width, within what is allowed. Its near edge stays as
// far from the eyes, and a larger one stands lower, to be looked down on.
SohDioramaPlacement SohDiorama_ResizeBoard(SohDioramaPlacement placement, SohVector3 eyes, float width);

// The game-to-room matrix that stands `region` on a board at `placement`.
void SohDiorama_RoomFromGame(SohDioramaPlacement placement, SohDioramaRegion region, float roomFromGame[16]);

// A room point in game space, for the same board.
SohVector3 SohDiorama_GamePointFromRoom(SohDioramaPlacement placement, SohDioramaRegion region, SohVector3 point);

// The first placement: in front of and below the eyes, turned so that the game
// camera's view direction leads away from the player.
SohDioramaPlacement SohDiorama_InitialPlacement(SohVector3 eyes, float lookHeading, float cameraHeading);

// Half the board's extent along an axis of a room: all of a room up to twice
// `reach` across its longer side, else at most `reach` on each side of Link.
float SohDiorama_HalfExtent(float extent, float longerExtent, float reach);

// The size of what is on the board, metres.
SohVector3 SohDiorama_BoardSize(SohDioramaPlacement placement, SohDioramaRegion region);

// The region's centre along one axis: on Link, but never past the room's edge,
// and the middle of a room smaller than the region.
float SohDiorama_FollowAxis(float link, float roomMin, float roomMax, float halfSide);

// How much ground there is at each height near Link.
enum { SOH_DIORAMA_GROUND_LEVELS = 64 };
typedef struct SohDioramaGround {
    float areas[SOH_DIORAMA_GROUND_LEVELS];
    float lowest[SOH_DIORAMA_GROUND_LEVELS];
} SohDioramaGround;

// Counts a piece of ground, unless it is a basement far below Link.
void SohDiorama_AddGround(SohDioramaGround* ground, float linkHeight, float height, float area);

// How much ground there is along the x or z axis.
enum { SOH_DIORAMA_SPREAD_BINS = 256 };
typedef struct SohDioramaSpread {
    float areas[SOH_DIORAMA_SPREAD_BINS];
} SohDioramaSpread;

// Counts a piece of ground reaching from `low` to `high`.
void SohDiorama_AddSpread(SohDioramaSpread* spread, float low, float high, float area);

// Where nearly all of the ground is, with a margin. Zero when there is none.
int SohDiorama_SpreadExtent(const SohDioramaSpread* spread, float* low, float* high);

// The lowest level with a fair share of the ground, so that a shaft does not
// lift the whole room off the base. Link's height when there is no ground.
float SohDiorama_GroundHeight(const SohDioramaGround* ground, float linkHeight);

// The height resting on the base: just under the lowest floor shown, within
// reach of Link.
float SohDiorama_BaseHeight(float linkHeight, float floorHeight);

// Moves `region` towards what `area` asks for; `snap` jumps there.
SohDioramaRegion SohDiorama_FollowRegion(SohDioramaRegion region, const SohDioramaArea* area, float seconds, int snap);

// The board through a session: placed once, then following Link.
typedef struct SohDioramaBoard {
    int placed;
    SohDioramaPlacement placement;
    SohDioramaRegion region;
    int scene, room, measured; // of the area the region was last fitted to
} SohDioramaBoard;

// Places the board when there is first an area to show, then keeps its region
// on Link: jumping to a new area, gliding within one.
void SohDiorama_UpdateBoard(SohDioramaBoard* board, const SohDioramaArea* area, SohVector3 eyes, float lookHeading,
                            float seconds);

// The pose of the flat panel (HUD, dialogue, menus): beyond the board and above
// it, facing the eyes. Its x and y axes are scaled to half its width and height.
// It starts above whatever `region` shows; an empty region has it stand low.
void SohDiorama_PanelPose(SohDioramaPlacement placement, SohDioramaRegion region, SohVector3 eyes, float width, float aspect,
                          float roomFromPanel[16]);

// The crop box and cutaway inputs for one frame.
SohDioramaFrame SohDiorama_FrameFor(SohDioramaPlacement placement, SohDioramaRegion region, SohVector3 link,
                                    SohVector3 eyes, int cutawayEnabled);

// Publishes how the viewer sees the board, for the game's billboards and stick.
void SohDiorama_PublishView(const SohDioramaFrame* frame);

// --- Eye matrices ------------------------------------------------------------

// The engine's near and far planes, metres from the eye.
#define SOH_DIORAMA_NEAR 0.05f
#define SOH_DIORAMA_FAR 12.0f

void SohDiorama_Multiply(const float left[16], const float right[16], float product[16]);

// The inverse of a rotation and translation.
void SohDiorama_InvertRigid(const float rigid[16], float inverse[16]);

// Depth runs -w..w as Fast3D expects (its Metal backend maps it to 0..1).
void SohDiorama_Projection(float tanLeft, float tanRight, float tanBottom, float tanTop, float nearPlane,
                           float farPlane, float projection[16]);

// The pose of an eye at `eye` looking at `target`.
void SohDiorama_LookAt(SohVector3 eye, SohVector3 target, float roomFromEye[16]);

// projection * inverse(roomFromEye) * roomFromGame.
void SohDiorama_EyeMatrix(const float projection[16], const float roomFromEye[16], const float roomFromGame[16],
                          float eyeMatrix[16]);

// --- Pinches -----------------------------------------------------------------

typedef struct SohDioramaGrab {
    int handCount;             // hands holding the board since `startPlacement`
    int handIds[2];
    SohVector3 startPoints[2]; // where those hands were then
    SohDioramaPlacement startPlacement;
} SohDioramaGrab;

// The heading and downward pitch in which the viewer sees the board.
void SohDiorama_ViewDirection(const SohDioramaFrame* frame, float* heading, float* pitch);

// Moves the board with the hands pinching now. One hand carries it; two also
// turn it (level) and scale it by the change in the distance between them.
SohDioramaPlacement SohDiorama_UpdateGrab(SohDioramaGrab* grab, SohDioramaPlacement placement, int handCount,
                                          const int handIds[2], const SohVector3 points[2]);

// One step of a low-pass filter that lets fast hands through at once and
// steadies slow ones.
SohVector3 SohDiorama_SteadyPoint(SohVector3 previous, SohVector3 current, float seconds);

// --- Cropping and cutting away -----------------------------------------------

// A corner's attributes: world x y z, clip x y z w, texture u v, colour r g b a.
enum {
    SOH_DIORAMA_WORLD = 0,
    SOH_DIORAMA_CLIP = 3,
    SOH_DIORAMA_TEXTURE = 7,
    SOH_DIORAMA_COLOR = 9,
    SOH_DIORAMA_ATTRIBUTES = 13,
    SOH_DIORAMA_MAX_CORNERS = 14,
    SOH_DIORAMA_MAX_TRIANGLES = 96,
};

typedef enum SohDioramaClipResult {
    SOH_DIORAMA_UNCHANGED, // draw the triangle as it is
    SOH_DIORAMA_DROPPED,   // draw nothing
    SOH_DIORAMA_CLIPPED,   // draw the triangles returned instead
} SohDioramaClipResult;

// The part of a convex polygon where normal.p + offset >= 0.
int SohDiorama_ClipPolygon(const float corners[][SOH_DIORAMA_ATTRIBUTES], int count, SohVector3 normal, float offset,
                           float clipped[][SOH_DIORAMA_ATTRIBUTES]);

// Non-zero for a point between the player and Link, in the window kept clear.
int SohDiorama_IsInWindow(const SohDioramaFrame* frame, SohVector3 point);

// Crops a triangle to the board. Room geometry also loses its ceilings and what
// stands in the window between the player and Link; the rest stays whole. (The
// walls around a room need no cutting: the game draws only their inner faces.)
SohDioramaClipResult SohDiorama_ClipTriangle(const SohDioramaFrame* frame, int isRoom,
                                             const float corners[3][SOH_DIORAMA_ATTRIBUTES],
                                             float triangles[][3][SOH_DIORAMA_ATTRIBUTES], int* triangleCount);

// Where the board's edge cuts through ground, adds the side of the cut, from the
// ground down to the base, to the `count` triangles that are left of the ground.
// `clipFromGame` is the matrix their clip positions were made with. The new count.
int SohDiorama_AddCutSides(const SohDioramaFrame* frame, const float clipFromGame[16],
                           float triangles[][3][SOH_DIORAMA_ATTRIBUTES], int count);

// --- The engine's side -------------------------------------------------------

// Starts measuring the room anew, publishing what the last pass measured.
void SohDiorama_BeginPass(void);

// ClipTriangle for the frame in pose slot `slot`, measuring room geometry and
// adding the sides of cut ground.
int SohDiorama_DrawTriangle(int slot, int isRoom, const float clipFromGame[16], const float corners[3][SOH_DIORAMA_ATTRIBUTES],
                            float triangles[][3][SOH_DIORAMA_ATTRIBUTES], int* triangleCount);

// Link's position and the game camera, once per game tick.
void SohDiorama_ReportLink(int scene, int room, float x, float y, float z, float cameraX, float cameraZ);
void SohDiorama_ReportNoLink(void);

// The x, y and z axes, in game space, of a billboard that faces the viewer.
// Zero until there is a viewer.
int SohDiorama_BillboardAxes(float axes[3][3]);

// How often the engine should draw for a display presenting `displayRate` times a
// second: a whole fraction of it, at most 60. Zero for an implausible rate.
int SohDiorama_EngineRate(float displayRate);

// Radians as the game's 16-bit angle.
short SohDiorama_BinaryAngle(float radians);

// Non-zero for scenery at a point where the window to Link has been cut.
int SohDiorama_HidesFixture(float x, float y, float z);

// Non-zero for an actor on the board or near its edge.
int SohDiorama_IsOnBoard(float x, float y, float z);

#ifdef __cplusplus
}
#endif
