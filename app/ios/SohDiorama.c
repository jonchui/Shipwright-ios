// SohDiorama.c -- see SohDiorama.h.
#include "SohDiorama.h"

#include <math.h>
#include <string.h>

// --- Tuning ------------------------------------------------------------------

static const float kPi = 3.14159265f;

// The first placement, metres.
static const float kInitialWidth = 0.8f;
static const float kInitialDistance = 0.85f; // eyes to the board's middle, level
static const float kInitialDrop = 0.45f;     // eyes down to the base's top
static const float kMinWidth = 0.3f;
static const float kMaxWidth = 2.4f;

// The zoom steps: how far the board reaches on each side of Link, and its width.
static const struct {
    float reach; // game units
    float width; // metres
} kZooms[SOH_DIORAMA_ZOOM_COUNT] = {
    [SOH_DIORAMA_ZOOM_CLOSE] = { 350.0f, 0.8f },
    [SOH_DIORAMA_ZOOM_WIDE] = { 600.0f, 0.8f },
    [SOH_DIORAMA_ZOOM_FAR] = { 1200.0f, 1.2f },
    [SOH_DIORAMA_ZOOM_WHOLE] = { INFINITY, 1.6f },
};
static const float kUnmeasuredReach = 600.0f; // until the room's size is known
static const float kSmallMapHalf = 1200.0f;   // an area no larger is a room, not a map
static const float kMetresPerUnit = 0.8f / 1200.0f; // the scale larger boards keep, while they may grow
static const float kLowerPerMetre = 0.25f;    // how much lower a board stands for each metre it is wider

// The panel, metres: this far beyond the board's edge and above its base.
static const float kPanelGap = 0.12f;
static const float kPanelRise = 0.03f; // above what the board shows
static const float kLowPanelRise = 0.16f; // above an empty base

// The region, game units (a child Link stands about 44 tall).
static const float kMinHalfExtent = 120.0f;
static const float kWholeRoomReach = 2.0f; // a room this many reaches from its middle is shown whole
static const float kHeightShare = 0.8f;    // shown above the base, of the longer half extent
static const float kReachAboveLink = 150.0f;
static const float kSideSetBack = 2e-6f; // of depth, for each unit a cut side is tall
static const float kReachBelowLink = 600.0f;
static const float kFloorAboveBase = 12.0f; // room for what sags below a floor, such as a web over a hole
static const float kGroundStep = 50.0f;  // the height of one level of ground
static const float kWholeGroundStep = 200.0f; // and when the whole room is shown
static const float kWholeGroundShare = 0.06f;
static const float kSpreadStep = 200.0f;  // one bin along x or z
static const float kSpreadTrim = 0.004f;  // of the ground, left out at each end
static const float kGroundShare = 0.015f; // of all ground, for a level to count
static const float kBoardMargin = 200.0f; // actors this near the edge stay awake

// Following: the time to close about two thirds of a gap, seconds.
static const float kFollowSeconds = 0.18f;

// Cutting away.
static const float kSteepNormal = 0.6f;    // |normal.y| below this is a wall
static const float kWindowMiddle = 35.0f;  // up Link's body
static const float kWindowSide = 85.0f;    // the window's half width at Link
static const float kWindowAbove = 75.0f;
static const float kWindowBelow = 25.0f;
static const float kWindowGap = 15.0f;     // Link may lean on what is this near
static const float kOnSide = 0.05f;         // this near a side of the board is on it
static const float kCutSideShade = 0.6f;    // the sides of cut ground, darker than its top
static const float kCeilingHeight = 60.0f; // a downward surface this far up is a ceiling

// Pinches: the filter's time constant at rest, and the speed that halves it.
static const float kSteadySeconds = 0.06f;
static const float kSteadySpeed = 0.15f; // metres per second

// --- Shared state ------------------------------------------------------------

volatile int gSohDioramaMode = 0;
volatile int gSohDioramaCullingOn = 0;
volatile int gSohDioramaZoom = SOH_DIORAMA_ZOOM_WHOLE;
volatile float gSohDioramaReach = INFINITY;
volatile int gSohDioramaCutawayOn = 1;
volatile int gSohDioramaViewValid = 0;
volatile float gSohDioramaViewHeading = 0.0f;
volatile float gSohDioramaViewPitch = 0.0f;
SohDioramaFrame gSohDioramaFrames[2];
SohDioramaArea gSohDioramaArea;

// --- Small helpers -----------------------------------------------------------

static float Clamp(float value, float low, float high) {
    if (value < low) {
        return low;
    }
    return value > high ? high : value;
}

static SohVector3 Vector(float x, float y, float z) {
    SohVector3 vector = { x, y, z };
    return vector;
}

static SohVector3 Subtract(SohVector3 a, SohVector3 b) {
    return Vector(a.x - b.x, a.y - b.y, a.z - b.z);
}

static SohVector3 Add(SohVector3 a, SohVector3 b) {
    return Vector(a.x + b.x, a.y + b.y, a.z + b.z);
}

static SohVector3 Scale(SohVector3 vector, float factor) {
    return Vector(vector.x * factor, vector.y * factor, vector.z * factor);
}

static float Dot(SohVector3 a, SohVector3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static SohVector3 Cross(SohVector3 a, SohVector3 b) {
    return Vector(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

// `vector` at length one, or `fallback` when it has no direction.
static SohVector3 Normalize(SohVector3 vector, SohVector3 fallback) {
    float length = sqrtf(Dot(vector, vector));
    if (length < 1e-6f) {
        return fallback;
    }
    return Vector(vector.x / length, vector.y / length, vector.z / length);
}

// Turns `vector` about the vertical: heading h becomes h + angle.
static SohVector3 TurnLevel(SohVector3 vector, float angle) {
    float cosine = cosf(angle), sine = sinf(angle);
    return Vector(cosine * vector.x + sine * vector.z, vector.y, cosine * vector.z - sine * vector.x);
}

// The share of a gap that a smoothing step closes.
static float SmoothingShare(float seconds, float timeConstant) {
    if (seconds <= 0.0f) {
        return 0.0f;
    }
    return 1.0f - expf(-seconds / timeConstant);
}

// --- Placing the board -------------------------------------------------------

static float MetresPerUnit(SohDioramaPlacement placement, SohDioramaRegion region) {
    return placement.width / (2.0f * fmaxf(region.halfX, region.halfZ));
}

void SohDiorama_RoomFromGame(SohDioramaPlacement placement, SohDioramaRegion region, float roomFromGame[16]) {
    float scale = MetresPerUnit(placement, region);
    float cosine = cosf(placement.heading) * scale, sine = sinf(placement.heading) * scale;
    SohVector3 offset = TurnLevel(region.center, placement.heading);
    const float matrix[16] = {
        cosine, 0.0f,  -sine,  0.0f, //
        0.0f,   scale, 0.0f,   0.0f, //
        sine,   0.0f,  cosine, 0.0f, //
        placement.center.x - offset.x * scale, placement.center.y - offset.y * scale,
        placement.center.z - offset.z * scale, 1.0f,
    };
    memcpy(roomFromGame, matrix, sizeof(matrix));
}

SohVector3 SohDiorama_GamePointFromRoom(SohDioramaPlacement placement, SohDioramaRegion region, SohVector3 point) {
    float unitsPerMetre = 1.0f / MetresPerUnit(placement, region);
    SohVector3 offset = TurnLevel(Subtract(point, placement.center), -placement.heading);
    return Vector(region.center.x + offset.x * unitsPerMetre, region.center.y + offset.y * unitsPerMetre,
                  region.center.z + offset.z * unitsPerMetre);
}

SohDioramaPlacement SohDiorama_InitialPlacement(SohVector3 eyes, float lookHeading, float cameraHeading) {
    SohDioramaPlacement placement;
    placement.center = Vector(eyes.x + sinf(lookHeading) * kInitialDistance, eyes.y - kInitialDrop,
                              eyes.z + cosf(lookHeading) * kInitialDistance);
    placement.heading = lookHeading - cameraHeading;
    placement.width = kInitialWidth;
    return placement;
}

SohVector3 SohDiorama_BoardSize(SohDioramaPlacement placement, SohDioramaRegion region) {
    float scale = MetresPerUnit(placement, region);
    return Vector(2.0f * region.halfX * scale, region.height * scale, 2.0f * region.halfZ * scale);
}

void SohDiorama_SetZoom(SohDioramaZoom zoom) {
    gSohDioramaReach = kZooms[zoom].reach;
    gSohDioramaZoom = zoom;
}

float SohDiorama_ViewWidth(SohDioramaZoom zoom, SohDioramaRegion region) {
    float width = 2.0f * fmaxf(region.halfX, region.halfZ) * kMetresPerUnit;
    return Clamp(width, kInitialWidth, kZooms[zoom].width);
}

SohDioramaPlacement SohDiorama_ResizeBoard(SohDioramaPlacement placement, SohVector3 eyes, float width) {
    float newWidth = Clamp(width, kMinWidth, kMaxWidth);
    SohVector3 away = Normalize(Vector(placement.center.x - eyes.x, 0.0f, placement.center.z - eyes.z),
                                Vector(0.0f, 0.0f, 0.0f));
    float growth = newWidth - placement.width;
    placement.center = Add(placement.center, Scale(away, growth * 0.5f));
    placement.center.y -= growth * kLowerPerMetre;
    placement.width = newWidth;
    return placement;
}

float SohDiorama_HalfExtent(float extent, float longerExtent, float reach) {
    int isShownWhole = longerExtent * 0.5f <= reach * kWholeRoomReach;
    float half = isShownWhole ? extent * 0.5f : fminf(extent * 0.5f, reach);
    return fmaxf(half, kMinHalfExtent);
}

float SohDiorama_FollowAxis(float link, float roomMin, float roomMax, float halfSide) {
    if (roomMax - roomMin <= 2.0f * halfSide) {
        return (roomMin + roomMax) * 0.5f;
    }
    return Clamp(link, roomMin + halfSide, roomMax - halfSide);
}

static void AddGroundAtLevel(SohDioramaGround* ground, int level, float height, float area) {
    if (level < 0 || level >= SOH_DIORAMA_GROUND_LEVELS || area <= 0.0f) {
        return;
    }
    if (ground->areas[level] == 0.0f || height < ground->lowest[level]) {
        ground->lowest[level] = height;
    }
    ground->areas[level] += area;
}

void SohDiorama_AddGround(SohDioramaGround* ground, float linkHeight, float height, float area) {
    if (height < linkHeight - kReachBelowLink) {
        return;
    }
    int level = (int)floorf((height - linkHeight) / kGroundStep) + SOH_DIORAMA_GROUND_LEVELS / 2;
    AddGroundAtLevel(ground, level, height, area);
}

// Counts ground wherever Link is, so that the whole room does not rise and sink.
static void AddWholeGround(SohDioramaGround* ground, float height, float area) {
    AddGroundAtLevel(ground, (int)floorf(height / kWholeGroundStep) + SOH_DIORAMA_GROUND_LEVELS / 2, height, area);
}

void SohDiorama_AddSpread(SohDioramaSpread* spread, float low, float high, float area) {
    const int last = SOH_DIORAMA_SPREAD_BINS - 1, middle = SOH_DIORAMA_SPREAD_BINS / 2;
    int from = (int)Clamp(floorf(low / kSpreadStep) + middle, 0.0f, last);
    int to = (int)Clamp(floorf(high / kSpreadStep) + middle, 0.0f, last);
    for (int bin = from; bin <= to; bin++) {
        spread->areas[bin] += area / (float)(to - from + 1);
    }
}

int SohDiorama_SpreadExtent(const SohDioramaSpread* spread, float* low, float* high) {
    float total = 0.0f;
    for (int bin = 0; bin < SOH_DIORAMA_SPREAD_BINS; bin++) {
        total += spread->areas[bin];
    }
    if (total <= 0.0f) {
        return 0;
    }
    int first = 0, last = SOH_DIORAMA_SPREAD_BINS - 1;
    for (float sum = spread->areas[first]; sum <= total * kSpreadTrim; sum += spread->areas[first]) {
        first++;
    }
    for (float sum = spread->areas[last]; sum <= total * kSpreadTrim; sum += spread->areas[last]) {
        last--;
    }
    *low = (float)(first - 1 - SOH_DIORAMA_SPREAD_BINS / 2) * kSpreadStep;
    *high = (float)(last + 2 - SOH_DIORAMA_SPREAD_BINS / 2) * kSpreadStep;
    return 1;
}

// The lowest level holding more than `share` of the ground, or `fallback`.
static float LowestLevel(const SohDioramaGround* ground, float share, float fallback) {
    float total = 0.0f;
    for (int level = 0; level < SOH_DIORAMA_GROUND_LEVELS; level++) {
        total += ground->areas[level];
    }
    for (int level = 0; level < SOH_DIORAMA_GROUND_LEVELS; level++) {
        if (ground->areas[level] > total * share) {
            return ground->lowest[level];
        }
    }
    return fallback;
}

float SohDiorama_GroundHeight(const SohDioramaGround* ground, float linkHeight) {
    return LowestLevel(ground, kGroundShare, linkHeight);
}

float SohDiorama_BaseHeight(float linkHeight, float floorHeight) {
    return Clamp(floorHeight, linkHeight - kReachBelowLink, linkHeight) - kFloorAboveBase;
}

// The base's height when the whole room is shown. A shaft deeper than the room
// is wide is cut off, or it would lift everything far off the table.
static float WholeBaseHeight(const SohDioramaArea* area, float longerHalf) {
    float reachBelow = fmaxf(kReachBelowLink, longerHalf);
    return Clamp(area->wholeFloorHeight, area->link.y - reachBelow, area->link.y) - kFloorAboveBase;
}

SohDioramaRegion SohDiorama_FollowRegion(SohDioramaRegion region, const SohDioramaArea* area, float seconds,
                                         int snap) {
    SohVector3 low = area->roomMin, high = area->roomMax;
    int isMap = fmaxf(high.x - low.x, high.z - low.z) * 0.5f > kSmallMapHalf;
    int showsWhole = area->measured && isMap && isinf(gSohDioramaReach);
    if (showsWhole) { // always with Link on it
        low.x = fminf(area->mapMin.x, area->link.x);
        low.z = fminf(area->mapMin.z, area->link.z);
        high.x = fmaxf(area->mapMax.x, area->link.x);
        high.z = fmaxf(area->mapMax.z, area->link.z);
    }
    SohDioramaRegion wanted;
    if (area->measured) {
        float extentX = high.x - low.x, extentZ = high.z - low.z;
        float longer = fmaxf(extentX, extentZ);
        wanted.halfX = SohDiorama_HalfExtent(extentX, longer, gSohDioramaReach);
        wanted.halfZ = SohDiorama_HalfExtent(extentZ, longer, gSohDioramaReach);
        wanted.center.x = SohDiorama_FollowAxis(area->link.x, low.x, high.x, wanted.halfX);
        wanted.center.y = SohDiorama_BaseHeight(area->link.y, area->floorHeight);
        wanted.center.z = SohDiorama_FollowAxis(area->link.z, low.z, high.z, wanted.halfZ);
    } else {
        wanted.halfX = wanted.halfZ = fminf(gSohDioramaReach, kUnmeasuredReach);
        wanted.center = area->link;
    }
    float longerHalf = fmaxf(wanted.halfX, wanted.halfZ);
    float height = longerHalf * kHeightShare;
    if (showsWhole) {
        wanted.center.y = WholeBaseHeight(area, longerHalf);
        height = fminf(height, area->roomMax.y - wanted.center.y); // keeps the panel low over flat land
    }
    wanted.height = fmaxf(height, area->link.y + kReachAboveLink - wanted.center.y);
    if (snap || region.halfX <= 0.0f) {
        return wanted;
    }
    float share = SmoothingShare(seconds, kFollowSeconds);
    region.center.x += (wanted.center.x - region.center.x) * share;
    region.center.y += (wanted.center.y - region.center.y) * share;
    region.center.z += (wanted.center.z - region.center.z) * share;
    region.halfX += (wanted.halfX - region.halfX) * share;
    region.halfZ += (wanted.halfZ - region.halfZ) * share;
    region.height += (wanted.height - region.height) * share;
    return region;
}

void SohDiorama_UpdateBoard(SohDioramaBoard* board, const SohDioramaArea* area, SohVector3 eyes, float lookHeading,
                            float seconds) {
    if (!area->valid) {
        return;
    }
    int isNewArea = !board->placed || board->scene != area->scene || board->room != area->room;
    int isFirstMeasure = area->measured && !board->measured;
    if (!board->placed) {
        board->placement = SohDiorama_InitialPlacement(eyes, lookHeading, area->cameraHeading);
        board->placed = 1;
    }
    board->region = SohDiorama_FollowRegion(board->region, area, seconds, isNewArea || isFirstMeasure);
    board->scene = area->scene;
    board->room = area->room;
    board->measured = area->measured;
}

void SohDiorama_PanelPose(SohDioramaPlacement placement, SohDioramaRegion region, SohVector3 eyes, float width, float aspect,
                          float roomFromPanel[16]) {
    float halfWidth = width * 0.5f, halfHeight = halfWidth / aspect;
    SohVector3 level = Normalize(Vector(placement.center.x - eyes.x, 0.0f, placement.center.z - eyes.z),
                                 Vector(0.0f, 0.0f, -1.0f));
    float beyond = placement.width * 0.5f + kPanelGap, rise = kLowPanelRise;
    if (region.halfX > 0.0f) {
        SohVector3 size = SohDiorama_BoardSize(placement, region);
        SohVector3 across = TurnLevel(level, -placement.heading);
        beyond = (fabsf(across.x) * size.x + fabsf(across.z) * size.z) * 0.5f + kPanelGap;
        rise = size.y + kPanelRise;
    }
    SohVector3 center = Vector(placement.center.x + level.x * beyond, placement.center.y + rise + halfHeight,
                               placement.center.z + level.z * beyond);
    SohVector3 normal = Normalize(Subtract(eyes, center), Vector(-level.x, 0.0f, -level.z));
    SohVector3 right = Normalize(Cross(Vector(0.0f, 1.0f, 0.0f), normal), Vector(1.0f, 0.0f, 0.0f));
    SohVector3 up = Cross(normal, right);
    const float matrix[16] = {
        right.x * halfWidth, right.y * halfWidth, right.z * halfWidth, 0.0f, //
        up.x * halfHeight,   up.y * halfHeight,   up.z * halfHeight,   0.0f, //
        normal.x,            normal.y,            normal.z,            0.0f, //
        center.x,            center.y,            center.z,            1.0f,
    };
    memcpy(roomFromPanel, matrix, sizeof(matrix));
}

SohDioramaFrame SohDiorama_FrameFor(SohDioramaPlacement placement, SohDioramaRegion region, SohVector3 link,
                                    SohVector3 eyes, int cutawayEnabled) {
    SohDioramaFrame frame;
    frame.boxMin = Vector(region.center.x - region.halfX, region.center.y, region.center.z - region.halfZ);
    frame.boxMax = Vector(region.center.x + region.halfX, region.center.y + region.height,
                          region.center.z + region.halfZ);
    frame.link = link;
    frame.viewer = SohDiorama_GamePointFromRoom(placement, region, eyes);
    frame.cutawayEnabled = cutawayEnabled;
    return frame;
}

void SohDiorama_ViewDirection(const SohDioramaFrame* frame, float* heading, float* pitch) {
    SohVector3 middle = Vector((frame->boxMin.x + frame->boxMax.x) * 0.5f, frame->boxMin.y,
                               (frame->boxMin.z + frame->boxMax.z) * 0.5f);
    SohVector3 view = Subtract(middle, frame->viewer);
    *heading = atan2f(view.x, view.z);
    *pitch = atan2f(-view.y, hypotf(view.x, view.z));
}

void SohDiorama_PublishView(const SohDioramaFrame* frame) {
    float heading, pitch;
    SohDiorama_ViewDirection(frame, &heading, &pitch);
    gSohDioramaViewHeading = heading;
    gSohDioramaViewPitch = pitch;
    gSohDioramaViewValid = 1;
}

// --- Eye matrices ------------------------------------------------------------

void SohDiorama_Multiply(const float left[16], const float right[16], float product[16]) {
    float result[16];
    for (int column = 0; column < 4; column++) {
        for (int row = 0; row < 4; row++) {
            float sum = 0.0f;
            for (int inner = 0; inner < 4; inner++) {
                sum += left[inner * 4 + row] * right[column * 4 + inner];
            }
            result[column * 4 + row] = sum;
        }
    }
    memcpy(product, result, sizeof(result));
}

void SohDiorama_InvertRigid(const float rigid[16], float inverse[16]) {
    float result[16] = { 0.0f };
    for (int column = 0; column < 3; column++) {
        for (int row = 0; row < 3; row++) {
            result[column * 4 + row] = rigid[row * 4 + column];
        }
    }
    for (int row = 0; row < 3; row++) {
        result[12 + row] =
            -(result[row] * rigid[12] + result[4 + row] * rigid[13] + result[8 + row] * rigid[14]);
    }
    result[15] = 1.0f;
    memcpy(inverse, result, sizeof(result));
}

void SohDiorama_Projection(float tanLeft, float tanRight, float tanBottom, float tanTop, float nearPlane,
                           float farPlane, float projection[16]) {
    float width = tanRight - tanLeft, height = tanTop - tanBottom, depth = farPlane - nearPlane;
    const float matrix[16] = {
        2.0f / width, 0.0f, 0.0f, 0.0f, //
        0.0f, 2.0f / height, 0.0f, 0.0f, //
        (tanRight + tanLeft) / width, (tanTop + tanBottom) / height, -(farPlane + nearPlane) / depth, -1.0f, //
        0.0f, 0.0f, -2.0f * farPlane * nearPlane / depth, 0.0f,
    };
    memcpy(projection, matrix, sizeof(matrix));
}

void SohDiorama_LookAt(SohVector3 eye, SohVector3 target, float roomFromEye[16]) {
    SohVector3 back = Normalize(Subtract(eye, target), Vector(0.0f, 0.0f, 1.0f));
    SohVector3 right = Normalize(Cross(Vector(0.0f, 1.0f, 0.0f), back), Vector(1.0f, 0.0f, 0.0f));
    SohVector3 up = Cross(back, right);
    const float matrix[16] = {
        right.x, right.y, right.z, 0.0f, //
        up.x,    up.y,    up.z,    0.0f, //
        back.x,  back.y,  back.z,  0.0f, //
        eye.x,   eye.y,   eye.z,   1.0f,
    };
    memcpy(roomFromEye, matrix, sizeof(matrix));
}

void SohDiorama_EyeMatrix(const float projection[16], const float roomFromEye[16], const float roomFromGame[16],
                          float eyeMatrix[16]) {
    float eyeFromRoom[16], eyeFromGame[16];
    SohDiorama_InvertRigid(roomFromEye, eyeFromRoom);
    SohDiorama_Multiply(eyeFromRoom, roomFromGame, eyeFromGame);
    SohDiorama_Multiply(projection, eyeFromGame, eyeMatrix);
}

// --- Pinches -----------------------------------------------------------------

static int IsSameGrab(const SohDioramaGrab* grab, int handCount, const int handIds[2]) {
    if (grab->handCount != handCount) {
        return 0;
    }
    for (int hand = 0; hand < handCount; hand++) {
        if (grab->handIds[hand] != handIds[hand]) {
            return 0;
        }
    }
    return 1;
}

static SohDioramaPlacement MoveWithTwoHands(const SohDioramaGrab* grab, const SohVector3 points[2]) {
    const SohVector3* start = grab->startPoints;
    SohDioramaPlacement placement = grab->startPlacement;
    SohVector3 startSpan = Subtract(start[1], start[0]), span = Subtract(points[1], points[0]);

    placement.center.x += (points[0].x + points[1].x - start[0].x - start[1].x) * 0.5f;
    placement.center.y += (points[0].y + points[1].y - start[0].y - start[1].y) * 0.5f;
    placement.center.z += (points[0].z + points[1].z - start[0].z - start[1].z) * 0.5f;

    const float smallestSpan = 0.02f; // hands this close have no direction
    float startLevel = hypotf(startSpan.x, startSpan.z), level = hypotf(span.x, span.z);
    if (startLevel > smallestSpan && level > smallestSpan) {
        placement.heading += atan2f(span.x, span.z) - atan2f(startSpan.x, startSpan.z);
    }
    float startLength = sqrtf(Dot(startSpan, startSpan)), length = sqrtf(Dot(span, span));
    if (startLength > smallestSpan) {
        placement.width = Clamp(placement.width * length / startLength, kMinWidth, kMaxWidth);
    }
    return placement;
}

SohDioramaPlacement SohDiorama_UpdateGrab(SohDioramaGrab* grab, SohDioramaPlacement placement, int handCount,
                                          const int handIds[2], const SohVector3 points[2]) {
    if (!IsSameGrab(grab, handCount, handIds)) {
        grab->handCount = handCount;
        grab->startPlacement = placement;
        for (int hand = 0; hand < handCount; hand++) {
            grab->handIds[hand] = handIds[hand];
            grab->startPoints[hand] = points[hand];
        }
        return placement;
    }
    if (handCount == 0) {
        return placement;
    }
    if (handCount == 2) {
        return MoveWithTwoHands(grab, points);
    }
    SohVector3 moved = Subtract(points[0], grab->startPoints[0]);
    placement = grab->startPlacement;
    placement.center = Vector(placement.center.x + moved.x, placement.center.y + moved.y,
                              placement.center.z + moved.z);
    return placement;
}

SohVector3 SohDiorama_SteadyPoint(SohVector3 previous, SohVector3 current, float seconds) {
    if (seconds <= 0.0f) {
        return previous;
    }
    SohVector3 step = Subtract(current, previous);
    float speed = sqrtf(Dot(step, step)) / seconds;
    float share = SmoothingShare(seconds, kSteadySeconds / (1.0f + speed / kSteadySpeed));
    return Vector(previous.x + step.x * share, previous.y + step.y * share, previous.z + step.z * share);
}

// --- Cropping and cutting away -----------------------------------------------

static SohVector3 WorldOf(const float corner[SOH_DIORAMA_ATTRIBUTES]) {
    return Vector(corner[SOH_DIORAMA_WORLD], corner[SOH_DIORAMA_WORLD + 1], corner[SOH_DIORAMA_WORLD + 2]);
}

int SohDiorama_ClipPolygon(const float corners[][SOH_DIORAMA_ATTRIBUTES], int count, SohVector3 normal, float offset,
                           float clipped[][SOH_DIORAMA_ATTRIBUTES]) {
    int clippedCount = 0;
    for (int index = 0; index < count; index++) {
        const float* from = corners[index];
        const float* to = corners[(index + 1) % count];
        float fromDistance = Dot(normal, WorldOf(from)) + offset;
        float toDistance = Dot(normal, WorldOf(to)) + offset;
        if (fromDistance >= 0.0f) {
            memcpy(clipped[clippedCount++], from, sizeof(float) * SOH_DIORAMA_ATTRIBUTES);
        }
        if ((fromDistance >= 0.0f) == (toDistance >= 0.0f)) {
            continue;
        }
        float share = fromDistance / (fromDistance - toDistance);
        for (int attribute = 0; attribute < SOH_DIORAMA_ATTRIBUTES; attribute++) {
            clipped[clippedCount][attribute] = from[attribute] + (to[attribute] - from[attribute]) * share;
        }
        clippedCount++;
    }
    return clippedCount < 3 ? 0 : clippedCount;
}

// The level direction from Link to the player.
static SohVector3 TowardsViewer(const SohDioramaFrame* frame) {
    SohVector3 offset = Subtract(frame->viewer, frame->link);
    offset.y = 0.0f;
    return Normalize(offset, Vector(0.0f, 0.0f, 1.0f));
}

// A downward surface over Link: it is only ever seen from behind.
static int IsCeiling(const SohDioramaFrame* frame, SohVector3 a, SohVector3 b, SohVector3 c) {
    SohVector3 normal = Normalize(Cross(Subtract(b, a), Subtract(c, a)), Vector(0.0f, 1.0f, 0.0f));
    return normal.y < -kSteepNormal && fminf(a.y, fminf(b.y, c.y)) > frame->link.y + kCeilingHeight;
}

// A half space: normal.p + offset >= 0.
typedef struct Plane {
    SohVector3 normal;
    float offset;
} Plane;

static Plane PlaneThrough(SohVector3 point, SohVector3 normal) {
    Plane plane = { normal, -Dot(normal, point) };
    return plane;
}

enum { kWindowPlanes = 5 };

// The window is a four-sided pyramid from the player's eyes around Link, ending
// just in front of Link: on the board it is a hole of a fixed size around Link.
static void WindowPlanes(const SohDioramaFrame* frame, Plane planes[kWindowPlanes]) {
    const SohVector3 eye = frame->viewer;
    SohVector3 middle = frame->link;
    middle.y += kWindowMiddle;
    SohVector3 offset = Subtract(middle, eye);
    float distance = fmaxf(sqrtf(Dot(offset, offset)), 1.0f);
    SohVector3 forward = Normalize(offset, Vector(0.0f, -1.0f, 0.0f));
    SohVector3 right = Normalize(Cross(forward, Vector(0.0f, 1.0f, 0.0f)), Vector(1.0f, 0.0f, 0.0f));
    SohVector3 up = Cross(right, forward);
    planes[0] = PlaneThrough(eye, Subtract(Scale(forward, kWindowSide / distance), right));
    planes[1] = PlaneThrough(eye, Add(Scale(forward, kWindowSide / distance), right));
    planes[2] = PlaneThrough(eye, Subtract(Scale(forward, kWindowAbove / distance), up));
    planes[3] = PlaneThrough(eye, Add(Scale(forward, kWindowBelow / distance), up));
    SohVector3 towards = TowardsViewer(frame);
    planes[4] = PlaneThrough(Add(frame->link, Scale(towards, kWindowGap)), towards);
}

int SohDiorama_IsInWindow(const SohDioramaFrame* frame, SohVector3 point) {
    Plane planes[kWindowPlanes];
    WindowPlanes(frame, planes);
    for (int index = 0; index < kWindowPlanes; index++) {
        if (Dot(planes[index].normal, point) + planes[index].offset < 0.0f) {
            return 0;
        }
    }
    return 1;
}

// Every corner is inside the crop box.
static int IsInsideBox(const SohDioramaFrame* frame, const float corners[3][SOH_DIORAMA_ATTRIBUTES]) {
    for (int index = 0; index < 3; index++) {
        SohVector3 point = WorldOf(corners[index]);
        if (point.x < frame->boxMin.x || point.x > frame->boxMax.x || point.y < frame->boxMin.y ||
            point.y > frame->boxMax.y || point.z < frame->boxMin.z || point.z > frame->boxMax.z) {
            return 0;
        }
    }
    return 1;
}

typedef struct Polygon {
    float corners[SOH_DIORAMA_MAX_CORNERS][SOH_DIORAMA_ATTRIBUTES];
    int count;
} Polygon;

static Polygon ClipBy(const Polygon* polygon, SohVector3 normal, float offset) {
    Polygon clipped;
    clipped.count = SohDiorama_ClipPolygon(polygon->corners, polygon->count, normal, offset, clipped.corners);
    return clipped;
}

// Clips to the board's four upright sides.
static Polygon ClipToSides(const SohDioramaFrame* frame, Polygon polygon) {
    const SohVector3 low = frame->boxMin, high = frame->boxMax;
    polygon = ClipBy(&polygon, Vector(1.0f, 0.0f, 0.0f), -low.x);
    polygon = ClipBy(&polygon, Vector(-1.0f, 0.0f, 0.0f), high.x);
    polygon = ClipBy(&polygon, Vector(0.0f, 0.0f, 1.0f), -low.z);
    return ClipBy(&polygon, Vector(0.0f, 0.0f, -1.0f), high.z);
}

// Clips to the top of the base and the top of the box.
static Polygon ClipToHeights(const SohDioramaFrame* frame, Polygon polygon) {
    polygon = ClipBy(&polygon, Vector(0.0f, 1.0f, 0.0f), -frame->boxMin.y);
    return ClipBy(&polygon, Vector(0.0f, -1.0f, 0.0f), frame->boxMax.y);
}

static Polygon TriangleOf(const float corners[3][SOH_DIORAMA_ATTRIBUTES]) {
    Polygon polygon;
    memcpy(polygon.corners, corners, sizeof(float) * 3 * SOH_DIORAMA_ATTRIBUTES);
    polygon.count = 3;
    return polygon;
}

static int AppendTriangles(const Polygon* polygon, float triangles[][3][SOH_DIORAMA_ATTRIBUTES], int count) {
    const size_t size = sizeof(float) * SOH_DIORAMA_ATTRIBUTES;
    for (int corner = 2; corner < polygon->count; corner++) {
        memcpy(triangles[count][0], polygon->corners[0], size);
        memcpy(triangles[count][1], polygon->corners[corner - 1], size);
        memcpy(triangles[count][2], polygon->corners[corner], size);
        count++;
    }
    return count;
}

// What is left of `polygon` around the window, or -1 when the window misses it.
static int CutWindow(const SohDioramaFrame* frame, const Polygon* polygon,
                     float triangles[][3][SOH_DIORAMA_ATTRIBUTES]) {
    Plane planes[kWindowPlanes];
    WindowPlanes(frame, planes);
    Polygon inside = *polygon;
    int count = 0;
    for (int index = 0; index < kWindowPlanes; index++) {
        Plane plane = planes[index];
        Polygon outside = ClipBy(&inside, Scale(plane.normal, -1.0f), -plane.offset);
        inside = ClipBy(&inside, plane.normal, plane.offset);
        if (inside.count == 0) {
            return -1;
        }
        count = AppendTriangles(&outside, triangles, count);
    }
    return count;
}

SohDioramaClipResult SohDiorama_ClipTriangle(const SohDioramaFrame* frame, int isRoom,
                                             const float corners[3][SOH_DIORAMA_ATTRIBUTES],
                                             float triangles[][3][SOH_DIORAMA_ATTRIBUTES], int* triangleCount) {
    *triangleCount = 0;
    int cutsAway = isRoom && frame->cutawayEnabled;
    if (cutsAway && IsCeiling(frame, WorldOf(corners[0]), WorldOf(corners[1]), WorldOf(corners[2]))) {
        return SOH_DIORAMA_DROPPED;
    }
    int insideBox = IsInsideBox(frame, corners);
    Polygon polygon = TriangleOf(corners);
    if (!insideBox) {
        polygon = ClipToHeights(frame, ClipToSides(frame, polygon));
    }
    if (polygon.count == 0) {
        return SOH_DIORAMA_DROPPED;
    }
    int cutCount = cutsAway ? CutWindow(frame, &polygon, triangles) : -1;
    if (cutCount >= 0) {
        *triangleCount = cutCount;
        return cutCount > 0 ? SOH_DIORAMA_CLIPPED : SOH_DIORAMA_DROPPED;
    }
    if (insideBox) {
        return SOH_DIORAMA_UNCHANGED;
    }
    *triangleCount = AppendTriangles(&polygon, triangles, 0);
    return SOH_DIORAMA_CLIPPED;
}

// Which of the board's four sides a point is on, as bits.
static int SidesTouched(const SohDioramaFrame* frame, SohVector3 point) {
    int sides = 0;
    sides |= fabsf(point.x - frame->boxMin.x) < kOnSide ? 1 : 0;
    sides |= fabsf(point.x - frame->boxMax.x) < kOnSide ? 2 : 0;
    sides |= fabsf(point.z - frame->boxMin.z) < kOnSide ? 4 : 0;
    sides |= fabsf(point.z - frame->boxMax.z) < kOnSide ? 8 : 0;
    return sides;
}

// The corner below `corner` on the base's top.
static void DropToBase(const SohDioramaFrame* frame, const float clipFromGame[16], const float* corner, float* below) {
    memcpy(below, corner, sizeof(float) * SOH_DIORAMA_ATTRIBUTES);
    float drop = frame->boxMin.y - corner[SOH_DIORAMA_WORLD + 1];
    below[SOH_DIORAMA_WORLD + 1] = frame->boxMin.y;
    for (int axis = 0; axis < 4; axis++) {
        below[SOH_DIORAMA_CLIP + axis] += clipFromGame[4 + axis] * drop;
    }
}

static void Shade(float* corner) {
    for (int channel = 0; channel < 3; channel++) {
        corner[SOH_DIORAMA_COLOR + channel] *= kCutSideShade;
    }
}

// Adds what the window to Link leaves of a triangle; nothing when out of space.
static int AppendAroundWindow(const SohDioramaFrame* frame, const float corners[3][SOH_DIORAMA_ATTRIBUTES],
                              float triangles[][3][SOH_DIORAMA_ATTRIBUTES], int count) {
    float pieces[SOH_DIORAMA_MAX_TRIANGLES][3][SOH_DIORAMA_ATTRIBUTES];
    Polygon polygon = TriangleOf(corners);
    int pieceCount = frame->cutawayEnabled ? CutWindow(frame, &polygon, pieces) : -1;
    if (pieceCount < 0) {
        pieceCount = AppendTriangles(&polygon, pieces, 0);
    }
    if (count + pieceCount > SOH_DIORAMA_MAX_TRIANGLES) {
        return count;
    }
    memcpy(triangles[count], pieces, sizeof(pieces[0]) * (size_t)pieceCount);
    return count + pieceCount;
}

int SohDiorama_AddCutSides(const SohDioramaFrame* frame, const float clipFromGame[16],
                           float triangles[][3][SOH_DIORAMA_ATTRIBUTES], int count) {
    const size_t size = sizeof(float) * SOH_DIORAMA_ATTRIBUTES;
    const int groundCount = count;
    for (int triangle = 0; triangle < groundCount; triangle++) {
        for (int edge = 0; edge < 3; edge++) {
            const float* from = triangles[triangle][edge];
            const float* to = triangles[triangle][(edge + 1) % 3];
            int isOnSide = (SidesTouched(frame, WorldOf(from)) & SidesTouched(frame, WorldOf(to))) != 0;
            if (!isOnSide) {
                continue;
            }
            // Sides share a plane: the one below lower ground is drawn in front.
            float setBack = (fmaxf(WorldOf(from).y, WorldOf(to).y) - frame->boxMin.y) * kSideSetBack;
            float corners[4][SOH_DIORAMA_ATTRIBUTES]; // from, to, and the two below
            memcpy(corners[0], from, size);
            memcpy(corners[1], to, size);
            DropToBase(frame, clipFromGame, from, corners[2]);
            DropToBase(frame, clipFromGame, to, corners[3]);
            for (int index = 0; index < 4; index++) {
                Shade(corners[index]);
                corners[index][SOH_DIORAMA_CLIP + 2] += setBack * corners[index][SOH_DIORAMA_CLIP + 3];
            }
            float halves[2][3][SOH_DIORAMA_ATTRIBUTES];
            memcpy(halves[0][0], corners[0], size);
            memcpy(halves[0][1], corners[2], size);
            memcpy(halves[0][2], corners[1], size);
            memcpy(halves[1][0], corners[1], size);
            memcpy(halves[1][1], corners[2], size);
            memcpy(halves[1][2], corners[3], size);
            count = AppendAroundWindow(frame, halves[0], triangles, count);
            count = AppendAroundWindow(frame, halves[1], triangles, count);
        }
    }
    return count;
}

// Ground faces up; anything else has no inside to show where it is cut.
static int IsGround(const float corners[3][SOH_DIORAMA_ATTRIBUTES]) {
    SohVector3 a = WorldOf(corners[0]);
    SohVector3 normal = Cross(Subtract(WorldOf(corners[1]), a), Subtract(WorldOf(corners[2]), a));
    return Normalize(normal, Vector(0.0f, 0.0f, 1.0f)).y >= kSteepNormal;
}

// --- The engine's side -------------------------------------------------------

// The room measured so far in this pass.
static struct {
    int any;
    SohVector3 low, high;
    SohDioramaGround ground;
    SohDioramaGround wholeGround;
    SohDioramaSpread spreadX, spreadZ;
} sMeasure;

// The measured room, less what stands far outside its ground.
static void PublishMap(SohDioramaArea* area) {
    area->wholeFloorHeight = LowestLevel(&sMeasure.wholeGround, kWholeGroundShare, area->link.y);
    SohVector3 low = area->roomMin, high = area->roomMax;
    if (SohDiorama_SpreadExtent(&sMeasure.spreadX, &low.x, &high.x) &&
        SohDiorama_SpreadExtent(&sMeasure.spreadZ, &low.z, &high.z)) {
        low.x = fmaxf(low.x, area->roomMin.x);
        low.z = fmaxf(low.z, area->roomMin.z);
        high.x = fminf(high.x, area->roomMax.x);
        high.z = fminf(high.z, area->roomMax.z);
    }
    area->mapMin = low;
    area->mapMax = high;
}

void SohDiorama_BeginPass(void) {
    if (sMeasure.any) {
        gSohDioramaArea.roomMin = sMeasure.low;
        gSohDioramaArea.roomMax = sMeasure.high;
        gSohDioramaArea.floorHeight = SohDiorama_GroundHeight(&sMeasure.ground, gSohDioramaArea.link.y);
        PublishMap(&gSohDioramaArea);
        gSohDioramaArea.measured = 1;
    }
    memset(&sMeasure, 0, sizeof(sMeasure));
}

// The size of a triangle seen from above, and its lowest corner.
static float LevelArea(SohVector3 a, SohVector3 b, SohVector3 c, float* lowest) {
    *lowest = fminf(a.y, fminf(b.y, c.y));
    return fabsf(Cross(Subtract(b, a), Subtract(c, a)).y) * 0.5f;
}

static void MeasureTriangle(const SohDioramaFrame* frame, const float corners[3][SOH_DIORAMA_ATTRIBUTES]) {
    for (int index = 0; index < 3; index++) {
        SohVector3 point = WorldOf(corners[index]);
        if (!sMeasure.any) {
            sMeasure.any = 1;
            sMeasure.low = sMeasure.high = point;
        }
        sMeasure.low = Vector(fminf(sMeasure.low.x, point.x), fminf(sMeasure.low.y, point.y),
                              fminf(sMeasure.low.z, point.z));
        sMeasure.high = Vector(fmaxf(sMeasure.high.x, point.x), fmaxf(sMeasure.high.y, point.y),
                               fmaxf(sMeasure.high.z, point.z));
    }
    if (!IsGround(corners)) {
        return;
    }
    float lowest;
    float levelArea = LevelArea(WorldOf(corners[0]), WorldOf(corners[1]), WorldOf(corners[2]), &lowest);
    AddWholeGround(&sMeasure.wholeGround, lowest, levelArea);
    const float* a = corners[0];
    const float* b = corners[1];
    const float* c = corners[2];
    SohDiorama_AddSpread(&sMeasure.spreadX, fminf(a[0], fminf(b[0], c[0])), fmaxf(a[0], fmaxf(b[0], c[0])), levelArea);
    SohDiorama_AddSpread(&sMeasure.spreadZ, fminf(a[2], fminf(b[2], c[2])), fmaxf(a[2], fmaxf(b[2], c[2])), levelArea);
    // Only the part over the board counts for the ground near Link.
    Polygon shown = ClipToSides(frame, TriangleOf(corners));
    for (int corner = 2; corner < shown.count; corner++) {
        SohVector3 a = WorldOf(shown.corners[0]), b = WorldOf(shown.corners[corner - 1]);
        SohVector3 c = WorldOf(shown.corners[corner]);
        levelArea = LevelArea(a, b, c, &lowest);
        SohDiorama_AddGround(&sMeasure.ground, frame->link.y, lowest, levelArea);
    }
}

int SohDiorama_DrawTriangle(int slot, int isRoom, const float clipFromGame[16], const float corners[3][SOH_DIORAMA_ATTRIBUTES],
                            float triangles[][3][SOH_DIORAMA_ATTRIBUTES], int* triangleCount) {
    const SohDioramaFrame* frame = &gSohDioramaFrames[slot & 1];
    if (isRoom) {
        MeasureTriangle(frame, corners);
    }
    SohDioramaClipResult result = SohDiorama_ClipTriangle(frame, isRoom, corners, triangles, triangleCount);
    if (isRoom && result == SOH_DIORAMA_CLIPPED && IsGround(corners)) {
        *triangleCount = SohDiorama_AddCutSides(frame, clipFromGame, triangles, *triangleCount);
    }
    return result;
}

void SohDiorama_ReportLink(int scene, int room, float x, float y, float z, float cameraX, float cameraZ) {
    if (gSohDioramaArea.scene != scene || gSohDioramaArea.room != room) {
        gSohDioramaArea.measured = 0; // until the new room has been drawn
        memset(&sMeasure, 0, sizeof(sMeasure));
    }
    gSohDioramaArea.scene = scene;
    gSohDioramaArea.room = room;
    gSohDioramaArea.link = Vector(x, y, z);
    if (hypotf(x - cameraX, z - cameraZ) > 1.0f) {
        gSohDioramaArea.cameraHeading = atan2f(x - cameraX, z - cameraZ);
    }
    gSohDioramaArea.valid = 1;
}

void SohDiorama_ReportNoLink(void) {
    gSohDioramaArea.valid = 0;
}

int SohDiorama_BillboardAxes(float axes[3][3]) {
    if (gSohDioramaViewValid == 0) {
        return 0;
    }
    float heading = gSohDioramaViewHeading, pitch = gSohDioramaViewPitch;
    SohVector3 viewer = Vector(-sinf(heading) * cosf(pitch), sinf(pitch), -cosf(heading) * cosf(pitch));
    float gameFromEye[16];
    SohDiorama_LookAt(viewer, Vector(0.0f, 0.0f, 0.0f), gameFromEye);
    for (int axis = 0; axis < 3; axis++) {
        memcpy(axes[axis], &gameFromEye[axis * 4], sizeof(float) * 3);
    }
    return 1;
}

int SohDiorama_EngineRate(float displayRate) {
    if (displayRate < 20.0f || displayRate > 240.0f) {
        return 0;
    }
    float divisor = ceilf(displayRate / 60.5f); // so that a measured 60.02 counts as 60
    int rate = (int)lroundf(displayRate / divisor);
    return rate < 20 ? 20 : rate; // the game itself ticks 20 times a second
}

short SohDiorama_BinaryAngle(float radians) {
    return (short)(int)lroundf(remainderf(radians, 2.0f * kPi) * 32767.0f / kPi);
}

int SohDiorama_HidesFixture(float x, float y, float z) {
    const SohDioramaFrame* frame = &gSohDioramaFrames[0];
    return frame->cutawayEnabled && SohDiorama_IsInWindow(frame, Vector(x, y, z));
}

int SohDiorama_IsOnBoard(float x, float y, float z) {
    const SohDioramaFrame* frame = &gSohDioramaFrames[0];
    return x > frame->boxMin.x - kBoardMargin && x < frame->boxMax.x + kBoardMargin &&
           y > frame->boxMin.y - kBoardMargin && y < frame->boxMax.y + kBoardMargin &&
           z > frame->boxMin.z - kBoardMargin && z < frame->boxMax.z + kBoardMargin;
}
