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

// The panel, metres: this far beyond the board's edge and above its base.
static const float kPanelGap = 0.12f;
static const float kPanelRise = 0.16f;

// The region, game units (a child Link stands about 44 tall).
static const float kMinHalfSide = 250.0f;
static const float kMaxHalfSide = 600.0f;
static const float kReachBelowLink = 260.0f;
static const float kReachAboveBase = 900.0f;
static const float kBoardMargin = 200.0f; // actors this near the edge stay awake

// Following: the time to close about two thirds of a gap, seconds.
static const float kFollowSeconds = 0.18f;

// Cutting away.
static const float kSteepNormal = 0.6f;    // |normal.y| below this is a wall
static const float kSidewaysFacing = 0.3f; // a wall this edge-on hides nothing
static const float kWallHeight = 18.0f;    // left standing in front of Link
static const float kSightHeight = 12.0f;   // the line of sight ends this far up Link
static const float kCeilingHeight = 60.0f; // a downward surface this far up is a ceiling

// Pinches: the filter's time constant at rest, and the speed that halves it.
static const float kSteadySeconds = 0.06f;
static const float kSteadySpeed = 0.15f; // metres per second

// --- Shared state ------------------------------------------------------------

volatile int gSohDioramaMode = 0;
volatile int gSohDioramaCullingOn = 0;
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
    return placement.width / (2.0f * region.halfSide);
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

float SohDiorama_HalfSideForRoom(float extentX, float extentZ) {
    float extent = extentX > extentZ ? extentX : extentZ;
    return Clamp(extent * 0.5f, kMinHalfSide, kMaxHalfSide);
}

float SohDiorama_FollowAxis(float link, float roomMin, float roomMax, float halfSide) {
    if (roomMax - roomMin <= 2.0f * halfSide) {
        return (roomMin + roomMax) * 0.5f;
    }
    return Clamp(link, roomMin + halfSide, roomMax - halfSide);
}

float SohDiorama_BaseHeight(float linkHeight, float floorHeight) {
    return Clamp(floorHeight, linkHeight - kReachBelowLink, linkHeight);
}

SohDioramaRegion SohDiorama_FollowRegion(SohDioramaRegion region, const SohDioramaArea* area, float seconds,
                                         int snap) {
    SohDioramaRegion wanted;
    if (area->measured) {
        wanted.halfSide =
            SohDiorama_HalfSideForRoom(area->roomMax.x - area->roomMin.x, area->roomMax.z - area->roomMin.z);
        wanted.center.x = SohDiorama_FollowAxis(area->link.x, area->roomMin.x, area->roomMax.x, wanted.halfSide);
        wanted.center.y = SohDiorama_BaseHeight(area->link.y, area->floorHeight);
        wanted.center.z = SohDiorama_FollowAxis(area->link.z, area->roomMin.z, area->roomMax.z, wanted.halfSide);
    } else {
        wanted.halfSide = kMaxHalfSide;
        wanted.center = area->link;
    }
    if (snap || region.halfSide <= 0.0f) {
        return wanted;
    }
    float share = SmoothingShare(seconds, kFollowSeconds);
    region.center.x += (wanted.center.x - region.center.x) * share;
    region.center.y += (wanted.center.y - region.center.y) * share;
    region.center.z += (wanted.center.z - region.center.z) * share;
    region.halfSide += (wanted.halfSide - region.halfSide) * share;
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

void SohDiorama_PanelPose(SohDioramaPlacement placement, SohVector3 eyes, float width, float aspect,
                          float roomFromPanel[16]) {
    float halfWidth = width * 0.5f, halfHeight = halfWidth / aspect;
    SohVector3 level = Normalize(Vector(placement.center.x - eyes.x, 0.0f, placement.center.z - eyes.z),
                                 Vector(0.0f, 0.0f, -1.0f));
    float beyond = placement.width * 0.5f + kPanelGap;
    SohVector3 center = Vector(placement.center.x + level.x * beyond, placement.center.y + kPanelRise + halfHeight,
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
    frame.boxMin = Vector(region.center.x - region.halfSide, region.center.y, region.center.z - region.halfSide);
    frame.boxMax = Vector(region.center.x + region.halfSide, region.center.y + kReachAboveBase,
                          region.center.z + region.halfSide);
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

SohDioramaSurface SohDiorama_SurfaceOf(const SohDioramaFrame* frame, SohVector3 a, SohVector3 b, SohVector3 c) {
    SohVector3 normal = Normalize(Cross(Subtract(b, a), Subtract(c, a)), Vector(0.0f, 1.0f, 0.0f));
    if (fabsf(normal.y) < kSteepNormal) {
        SohVector3 towards = TowardsViewer(frame);
        return fabsf(normal.x * towards.x + normal.z * towards.z) > kSidewaysFacing ? SOH_DIORAMA_WALL
                                                                                    : SOH_DIORAMA_FLOOR;
    }
    float lowest = fminf(a.y, fminf(b.y, c.y));
    if (normal.y < 0.0f && lowest > frame->link.y + kCeilingHeight) {
        return SOH_DIORAMA_CEILING;
    }
    return SOH_DIORAMA_FLOOR;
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

// The part in front of Link that may stay: below a low height for a wall, else
// below the line of sight from the player's eyes to Link's feet.
static Polygon KeepBelowView(const SohDioramaFrame* frame, SohDioramaSurface surface, const Polygon* front,
                             SohVector3 towards) {
    if (surface == SOH_DIORAMA_WALL) {
        return ClipBy(front, Vector(0.0f, -1.0f, 0.0f), frame->link.y + kWallHeight);
    }
    SohVector3 offset = Subtract(frame->viewer, frame->link);
    float level = fmaxf(offset.x * towards.x + offset.z * towards.z, 1.0f);
    float slope = fmaxf((offset.y - kSightHeight) / level, 0.1f);
    SohVector3 normal = Vector(towards.x * slope, -1.0f, towards.z * slope);
    return ClipBy(front, normal, frame->link.y + kSightHeight - normal.x * frame->link.x - normal.z * frame->link.z);
}

SohDioramaClipResult SohDiorama_ClipTriangle(const SohDioramaFrame* frame, int isRoom,
                                             const float corners[3][SOH_DIORAMA_ATTRIBUTES],
                                             float triangles[][3][SOH_DIORAMA_ATTRIBUTES], int* triangleCount) {
    *triangleCount = 0;
    int cutsAway = isRoom && frame->cutawayEnabled;
    int insideBox = IsInsideBox(frame, corners);
    if (insideBox && !cutsAway) {
        return SOH_DIORAMA_UNCHANGED;
    }

    Polygon polygon = TriangleOf(corners);
    if (!insideBox) {
        polygon = ClipToHeights(frame, ClipToSides(frame, polygon));
    }
    if (polygon.count == 0) {
        return SOH_DIORAMA_DROPPED;
    }
    if (!cutsAway) {
        *triangleCount = AppendTriangles(&polygon, triangles, 0);
        return SOH_DIORAMA_CLIPPED;
    }

    SohDioramaSurface surface =
        SohDiorama_SurfaceOf(frame, WorldOf(corners[0]), WorldOf(corners[1]), WorldOf(corners[2]));
    if (surface == SOH_DIORAMA_CEILING) {
        return SOH_DIORAMA_DROPPED;
    }
    // Split where Link stands: all of the far part stays.
    SohVector3 towards = TowardsViewer(frame);
    float linkDistance = towards.x * frame->link.x + towards.z * frame->link.z;
    Polygon back = ClipBy(&polygon, Vector(-towards.x, 0.0f, -towards.z), linkDistance);
    Polygon front = ClipBy(&polygon, towards, -linkDistance);
    Polygon kept = { .count = 0 };
    if (front.count > 0) {
        kept = KeepBelowView(frame, surface, &front, towards);
    }
    *triangleCount = AppendTriangles(&back, triangles, 0);
    *triangleCount = AppendTriangles(&kept, triangles, *triangleCount);
    return *triangleCount > 0 ? SOH_DIORAMA_CLIPPED : SOH_DIORAMA_DROPPED;
}

// --- The engine's side -------------------------------------------------------

// The room measured so far in this pass.
static struct {
    int any;
    SohVector3 low, high;
    int anyFloor;
    float floorHeight;
} sMeasure;

void SohDiorama_BeginPass(void) {
    if (sMeasure.any) {
        gSohDioramaArea.roomMin = sMeasure.low;
        gSohDioramaArea.roomMax = sMeasure.high;
        gSohDioramaArea.floorHeight = sMeasure.anyFloor ? sMeasure.floorHeight : sMeasure.low.y;
        gSohDioramaArea.measured = 1;
    }
    memset(&sMeasure, 0, sizeof(sMeasure));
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
    // Only the part over the board counts for the floor.
    Polygon shown = ClipToSides(frame, TriangleOf(corners));
    for (int index = 0; index < shown.count; index++) {
        float height = shown.corners[index][SOH_DIORAMA_WORLD + 1];
        if (!sMeasure.anyFloor || height < sMeasure.floorHeight) {
            sMeasure.anyFloor = 1;
            sMeasure.floorHeight = height;
        }
    }
}

int SohDiorama_DrawTriangle(int slot, int isRoom, const float corners[3][SOH_DIORAMA_ATTRIBUTES],
                            float triangles[][3][SOH_DIORAMA_ATTRIBUTES], int* triangleCount) {
    const SohDioramaFrame* frame = &gSohDioramaFrames[slot & 1];
    if (isRoom) {
        MeasureTriangle(frame, corners);
    }
    return SohDiorama_ClipTriangle(frame, isRoom, corners, triangles, triangleCount);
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

int SohDiorama_IsOnBoard(float x, float y, float z) {
    const SohDioramaFrame* frame = &gSohDioramaFrames[0];
    return x > frame->boxMin.x - kBoardMargin && x < frame->boxMax.x + kBoardMargin &&
           y > frame->boxMin.y - kBoardMargin && y < frame->boxMax.y + kBoardMargin &&
           z > frame->boxMin.z - kBoardMargin && z < frame->boxMax.z + kBoardMargin;
}
