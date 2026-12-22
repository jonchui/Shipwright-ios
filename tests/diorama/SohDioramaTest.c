// Table tests for app/ios/SohDiorama.c. Run them with scripts/test-diorama.sh.
#include "SohDioramaPlayer.h"
#include "SohDioramaHands.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define ROW_COUNT(table) ((int)(sizeof(table) / sizeof((table)[0])))

static int sChecks = 0;
static int sFailures = 0;

static void Expect(int passed, const char* what, int row) {
    sChecks++;
    if (!passed) {
        sFailures++;
        printf("FAIL %s (row %d)\n", what, row);
    }
}

static int Near(float a, float b, float tolerance) {
    return fabsf(a - b) <= tolerance;
}

static int NearPoint(SohVector3 a, SohVector3 b, float tolerance) {
    return Near(a.x, b.x, tolerance) && Near(a.y, b.y, tolerance) && Near(a.z, b.z, tolerance);
}

static SohVector3 Transform(const float matrix[16], SohVector3 point) {
    SohVector3 result = {
        matrix[0] * point.x + matrix[4] * point.y + matrix[8] * point.z + matrix[12],
        matrix[1] * point.x + matrix[5] * point.y + matrix[9] * point.z + matrix[13],
        matrix[2] * point.x + matrix[6] * point.y + matrix[10] * point.z + matrix[14],
    };
    return result;
}

static const float kQuarterTurn = 1.5707963f;

// --- Placing the board -------------------------------------------------------

static void TestRoomFromGame(void) {
    const SohDioramaRegion region = { { 100.0f, 50.0f, -200.0f }, 500.0f, 300.0f, 400.0f };
    const struct {
        float heading, width;
        SohVector3 game, room;
    } rows[] = {
        { 0.0f, 1.0f, { 100.0f, 50.0f, -200.0f }, { 0.0f, 1.0f, -1.0f } },     // the middle
        { 0.0f, 1.0f, { 600.0f, 50.0f, -200.0f }, { 0.5f, 1.0f, -1.0f } },     // the +x edge
        { 0.0f, 1.0f, { 100.0f, 150.0f, -200.0f }, { 0.0f, 1.1f, -1.0f } },    // up
        { kQuarterTurn, 1.0f, { 100.0f, 50.0f, 300.0f }, { 0.5f, 1.0f, -1.0f } }, // +z turns to +x
        { 0.0f, 0.5f, { 600.0f, 50.0f, -200.0f }, { 0.25f, 1.0f, -1.0f } },    // half the size
    };
    for (int row = 0; row < ROW_COUNT(rows); row++) {
        SohDioramaPlacement placement = { { 0.0f, 1.0f, -1.0f }, rows[row].heading, rows[row].width };
        float matrix[16];
        SohDiorama_RoomFromGame(placement, region, matrix);
        Expect(NearPoint(Transform(matrix, rows[row].game), rows[row].room, 1e-4f), "RoomFromGame", row);
        Expect(NearPoint(SohDiorama_GamePointFromRoom(placement, region, rows[row].room), rows[row].game, 0.05f),
               "GamePointFromRoom", row);
    }
}

static void TestInitialPlacement(void) {
    const float headings[][2] = { { 0.0f, 0.0f }, { 1.0f, -2.0f }, { 3.0f, 2.5f } };
    const SohVector3 eyes = { 0.3f, 1.5f, 0.2f };
    for (int row = 0; row < ROW_COUNT(headings); row++) {
        float look = headings[row][0], camera = headings[row][1];
        SohDioramaPlacement placement = SohDiorama_InitialPlacement(eyes, look, camera);
        Expect(placement.center.y < eyes.y - 0.2f, "InitialPlacement is below the eyes", row);
        Expect(Near(atan2f(placement.center.x - eyes.x, placement.center.z - eyes.z), look, 1e-3f),
               "InitialPlacement is ahead", row);
        // What the game camera looks along leads away from the player.
        SohDioramaRegion region = { { 0.0f, 0.0f, 0.0f }, 500.0f, 500.0f, 400.0f };
        float matrix[16];
        SohDiorama_RoomFromGame(placement, region, matrix);
        SohVector3 ahead = { sinf(camera) * 100.0f, 0.0f, cosf(camera) * 100.0f };
        SohVector3 room = Transform(matrix, ahead);
        Expect(Near(cosf(atan2f(room.x - placement.center.x, room.z - placement.center.z) - look), 1.0f, 1e-3f),
               "InitialPlacement keeps the camera's view", row);
    }
}

static void TestFollow(void) {
    const struct {
        float link, low, high, halfSide, expected;
    } axisRows[] = {
        { 0.0f, -100.0f, 300.0f, 500.0f, 100.0f },      // a small room is centred
        { 0.0f, -5000.0f, 5000.0f, 500.0f, 0.0f },      // a large one follows Link
        { 4900.0f, -5000.0f, 5000.0f, 500.0f, 4500.0f }, // but stops at its edge
        { -9000.0f, -5000.0f, 5000.0f, 500.0f, -4500.0f },
    };
    for (int row = 0; row < ROW_COUNT(axisRows); row++) {
        Expect(Near(SohDiorama_FollowAxis(axisRows[row].link, axisRows[row].low, axisRows[row].high,
                                          axisRows[row].halfSide),
                    axisRows[row].expected, 1e-3f),
               "FollowAxis", row);
    }
    const float sizeRows[][4] = {
        // extent, longer extent, reach, expected
        { 1000, 1328, 350, 500 },   // a room is shown whole
        { 100, 900, 350, 120 },     // but never as a sliver
        { 7000, 7000, 350, 350 },   // a large area in part
        { 500, 7000, 350, 250 },    // and no wider than it is
        { 2000, 2000, 600, 1000 },
    };
    for (int row = 0; row < ROW_COUNT(sizeRows); row++) {
        Expect(Near(SohDiorama_HalfExtent(sizeRows[row][0], sizeRows[row][1], sizeRows[row][2]), sizeRows[row][3],
                    1e-3f),
               "HalfExtent", row);
    }
    const float heightRows[][3] = { { 0.0f, -100.0f, -112.0f }, { 0.0f, -4000.0f, -612.0f }, { 0.0f, 50.0f, -12.0f } };
    for (int row = 0; row < ROW_COUNT(heightRows); row++) {
        Expect(Near(SohDiorama_BaseHeight(heightRows[row][0], heightRows[row][1]), heightRows[row][2], 1e-3f),
               "BaseHeight", row);
    }

    SohDioramaArea area;
    memset(&area, 0, sizeof(area));
    area.measured = 1;
    area.link = (SohVector3){ 1000.0f, 0.0f, 0.0f };
    area.roomMin = (SohVector3){ -5000.0f, 0.0f, -5000.0f };
    area.roomMax = (SohVector3){ 5000.0f, 0.0f, 5000.0f };
    SohDioramaRegion region = { { 0.0f, 0.0f, 0.0f }, 350.0f, 350.0f, 280.0f };
    Expect(Near(SohDiorama_FollowRegion(region, &area, 0.01f, 1).center.x, 1000.0f, 1e-3f), "FollowRegion snaps", 0);
    float step = SohDiorama_FollowRegion(region, &area, 0.01f, 0).center.x;
    Expect(step > 0.0f && step < 200.0f, "FollowRegion glides", 0);
    for (int tick = 0; tick < 300; tick++) {
        region = SohDiorama_FollowRegion(region, &area, 0.01f, 0);
    }
    Expect(Near(region.center.x, 1000.0f, 1.0f), "FollowRegion arrives", 0);
}

// --- Eye matrices ------------------------------------------------------------

static void TestEyeMatrix(void) {
    const SohVector3 eye = { 0.2f, 1.4f, 0.9f }, target = { 0.0f, 1.0f, -0.1f };
    float roomFromEye[16], eyeFromRoom[16], identity[16];
    SohDiorama_LookAt(eye, target, roomFromEye);
    SohDiorama_InvertRigid(roomFromEye, eyeFromRoom);
    SohDiorama_Multiply(eyeFromRoom, roomFromEye, identity);
    for (int index = 0; index < 16; index++) {
        Expect(Near(identity[index], index % 5 == 0 ? 1.0f : 0.0f, 1e-5f), "InvertRigid", index);
    }

    SohDioramaPlacement placement = { target, 0.7f, 0.8f };
    SohDioramaRegion region = { { 300.0f, 20.0f, -40.0f }, 400.0f, 400.0f, 320.0f };
    float roomFromGame[16], projection[16], matrix[16];
    SohDiorama_RoomFromGame(placement, region, roomFromGame);
    SohDiorama_Projection(-1.0f, 1.0f, -1.0f, 1.0f, 0.1f, 8.0f, projection);
    SohDiorama_EyeMatrix(projection, roomFromEye, roomFromGame, matrix);
    // The board's middle is what the eye looks at, as far off as in the room.
    SohVector3 clip = Transform(matrix, region.center);
    float w = matrix[3] * region.center.x + matrix[7] * region.center.y + matrix[11] * region.center.z + matrix[15];
    float distance = sqrtf(0.04f + 0.16f + 1.0f);
    Expect(Near(clip.x / w, 0.0f, 1e-3f) && Near(clip.y / w, 0.0f, 1e-3f), "EyeMatrix centres its target", 0);
    Expect(Near(w, distance, 1e-3f), "EyeMatrix keeps metres", 0);

    const float depthRows[][2] = { { 0.1f, -1.0f }, { 8.0f, 1.0f } };
    for (int row = 0; row < ROW_COUNT(depthRows); row++) {
        float z = -depthRows[row][0];
        Expect(Near((projection[10] * z + projection[14]) / (projection[11] * z), depthRows[row][1], 1e-3f),
               "Projection depth", row);
    }
}

// --- Pinches -----------------------------------------------------------------

static void TestGrab(void) {
    const SohDioramaPlacement start = { { 0.0f, 1.0f, -1.0f }, 0.5f, 0.8f };
    const int ids[2] = { 4, 9 };
    const struct {
        int hands;
        SohVector3 from[2], to[2];
        SohDioramaPlacement expected;
    } rows[] = {
        // one hand carries
        { 1, { { 0, 0, 0 } }, { { 0.1f, 0.2f, -0.3f } }, { { 0.1f, 1.2f, -1.3f }, 0.5f, 0.8f } },
        // two hands carry
        { 2, { { -0.1f, 0, 0 }, { 0.1f, 0, 0 } }, { { -0.1f, 0.1f, 0 }, { 0.1f, 0.1f, 0 } },
          { { 0.0f, 1.1f, -1.0f }, 0.5f, 0.8f } },
        // spreading to twice the distance doubles it
        { 2, { { -0.1f, 0, 0 }, { 0.1f, 0, 0 } }, { { -0.2f, 0, 0 }, { 0.2f, 0, 0 } },
          { { 0.0f, 1.0f, -1.0f }, 0.5f, 1.6f } },
        // never past its largest and smallest
        { 2, { { -0.1f, 0, 0 }, { 0.1f, 0, 0 } }, { { -1.0f, 0, 0 }, { 1.0f, 0, 0 } },
          { { 0.0f, 1.0f, -1.0f }, 0.5f, 2.4f } },
        { 2, { { -0.4f, 0, 0 }, { 0.4f, 0, 0 } }, { { -0.03f, 0, 0 }, { 0.03f, 0, 0 } },
          { { 0.0f, 1.0f, -1.0f }, 0.5f, 0.3f } },
        // turning the hands a quarter turns it a quarter: +x comes round to -z
        { 2, { { -0.1f, 0, 0 }, { 0.1f, 0, 0 } }, { { 0, 0, 0.1f }, { 0, 0, -0.1f } },
          { { 0.0f, 1.0f, -1.0f }, 0.5f + 1.5707963f, 0.8f } },
    };
    for (int row = 0; row < ROW_COUNT(rows); row++) {
        SohDioramaGrab grab;
        memset(&grab, 0, sizeof(grab));
        SohDioramaPlacement placement = SohDiorama_UpdateGrab(&grab, start, rows[row].hands, ids, rows[row].from);
        Expect(NearPoint(placement.center, start.center, 1e-6f), "UpdateGrab does not jump on a pinch", row);
        placement = SohDiorama_UpdateGrab(&grab, placement, rows[row].hands, ids, rows[row].to);
        Expect(NearPoint(placement.center, rows[row].expected.center, 1e-5f), "UpdateGrab moves", row);
        Expect(Near(cosf(placement.heading - rows[row].expected.heading), 1.0f, 1e-4f), "UpdateGrab turns", row);
        Expect(Near(placement.width, rows[row].expected.width, 1e-4f), "UpdateGrab scales", row);
        // Letting go, or swapping hands, leaves it where it is.
        SohDioramaPlacement after = SohDiorama_UpdateGrab(&grab, placement, 0, ids, rows[row].to);
        after = SohDiorama_UpdateGrab(&grab, after, 1, &ids[1], rows[row].from);
        Expect(NearPoint(after.center, placement.center, 1e-6f), "UpdateGrab holds when hands change", row);
    }

    SohVector3 still = { 0.0f, 0.0f, 0.0f }, tremor = { 0.001f, 0.0f, 0.0f }, sweep = { 0.05f, 0.0f, 0.0f };
    Expect(SohDiorama_SteadyPoint(still, tremor, 0.011f).x < 0.0005f, "SteadyPoint calms a tremor", 0);
    Expect(SohDiorama_SteadyPoint(still, sweep, 0.011f).x > 0.045f, "SteadyPoint follows a sweep", 0);
}

// --- Cropping and cutting away -----------------------------------------------

// Link at the origin; the player looks from +z and above.
static SohDioramaFrame TestFrame(void) {
    SohDioramaFrame frame = { { -500, -100, -500 }, { 500, 800, 500 }, { 0, 0, 0 }, { 0, 700, 1000 }, 1 };
    return frame;
}

// Corners whose other attributes are linear in the position, so that any
// interpolation error shows.
static void MakeCorners(const SohVector3 points[3], float corners[3][SOH_DIORAMA_ATTRIBUTES]) {
    for (int index = 0; index < 3; index++) {
        const float position[3] = { points[index].x, points[index].y, points[index].z };
        for (int attribute = 0; attribute < SOH_DIORAMA_ATTRIBUTES; attribute++) {
            corners[index][attribute] = attribute < 3 ? position[attribute]
                                                      : position[0] * attribute + position[1] * 2 + position[2] + 7;
        }
    }
}

static float AreaOf(float corners[3][SOH_DIORAMA_ATTRIBUTES]) {
    float a[3], b[3];
    for (int axis = 0; axis < 3; axis++) {
        a[axis] = corners[1][axis] - corners[0][axis];
        b[axis] = corners[2][axis] - corners[0][axis];
    }
    float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
    return 0.5f * sqrtf(x * x + y * y + z * z);
}

// Non-zero when a triangle covers `point`, which is in its plane.
static int Covers(float corners[3][SOH_DIORAMA_ATTRIBUTES], SohVector3 point) {
    float whole = AreaOf(corners), parts = 0.0f;
    for (int index = 0; index < 3; index++) {
        float part[3][SOH_DIORAMA_ATTRIBUTES];
        memcpy(part, corners, sizeof(part));
        part[index][0] = point.x;
        part[index][1] = point.y;
        part[index][2] = point.z;
        parts += AreaOf(part);
    }
    return whole > 1e-3f && parts < whole * 1.001f;
}

static void TestClipTriangle(void) {
    const SohDioramaFrame frame = TestFrame();
    const struct {
        const char* name;
        int isRoom;
        SohVector3 points[3];
        SohDioramaClipResult result;
        float area; // of what is drawn, when clipped
    } rows[] = {
        { "an actor inside", 0, { { 0, 0, 0 }, { 10, 0, 0 }, { 0, 10, 0 } }, SOH_DIORAMA_UNCHANGED, 0 },
        { "an actor in front of Link", 0, { { 0, 50, 100 }, { 10, 50, 100 }, { 0, 90, 100 } }, SOH_DIORAMA_UNCHANGED,
          0 },
        { "an actor off the board", 0, { { 600, 0, 0 }, { 700, 0, 0 }, { 600, 10, 0 } }, SOH_DIORAMA_DROPPED, 0 },
        { "an actor half off the edge", 0, { { 400, 0, 0 }, { 600, 0, 0 }, { 400, 100, 0 } }, SOH_DIORAMA_CLIPPED,
          7500 },
        { "ground wider than the board", 1, { { -5000, 0, 5000 }, { 5000, 0, 5000 }, { 0, 0, -9000 } },
          SOH_DIORAMA_CLIPPED, 1000000 },
        { "a wall behind Link", 1, { { -100, 0, -300 }, { 100, 0, -300 }, { 0, 400, -300 } }, SOH_DIORAMA_UNCHANGED,
          0 },
        { "a low wall in front of Link", 1, { { -100, 0, 300 }, { 100, 0, 300 }, { 0, 100, 300 } },
          SOH_DIORAMA_UNCHANGED, 0 },
        { "a house beside the line of sight", 1, { { 200, 0, 300 }, { 400, 0, 300 }, { 300, 400, 300 } },
          SOH_DIORAMA_UNCHANGED, 0 },
        { "a lamp right in the line of sight", 1, { { -10, 225, 300 }, { 10, 225, 300 }, { 0, 240, 300 } },
          SOH_DIORAMA_DROPPED, 0 },
        { "a ceiling", 1, { { -100, 300, -300 }, { 100, 300, -300 }, { 0, 300, -100 } }, SOH_DIORAMA_DROPPED, 0 },
        { "a ledge", 1, { { -100, 300, -100 }, { 100, 300, -100 }, { 0, 300, -300 } }, SOH_DIORAMA_UNCHANGED, 0 },
    };
    for (int row = 0; row < ROW_COUNT(rows); row++) {
        float corners[3][SOH_DIORAMA_ATTRIBUTES], triangles[SOH_DIORAMA_MAX_TRIANGLES][3][SOH_DIORAMA_ATTRIBUTES];
        int count = 0;
        MakeCorners(rows[row].points, corners);
        SohDioramaClipResult result = SohDiorama_ClipTriangle(&frame, rows[row].isRoom, corners, triangles, &count);
        Expect(result == rows[row].result, rows[row].name, row);
        if (result != SOH_DIORAMA_CLIPPED) {
            continue;
        }
        float area = 0.0f;
        for (int triangle = 0; triangle < count; triangle++) {
            area += AreaOf(triangles[triangle]);
            for (int index = 0; index < 3; index++) {
                const float* corner = triangles[triangle][index];
                Expect(corner[0] >= -500.1f && corner[0] <= 500.1f && corner[2] >= -500.1f && corner[2] <= 500.1f,
                       "ClipTriangle stays on the board", row);
                Expect(Near(corner[9], corner[0] * 9 + corner[1] * 2 + corner[2] + 7, 0.1f + fabsf(corner[9]) * 1e-3f),
                       "ClipTriangle interpolates", row);
            }
        }
        Expect(Near(area, rows[row].area, rows[row].area * 0.01f + 1.0f), "ClipTriangle's area", row);
    }
}

// A wall between the player and Link has a hole just where Link is seen.
static void TestWindow(void) {
    SohDioramaFrame frame = TestFrame();
    const SohVector3 wall[3] = { { -400, 0, 300 }, { 400, 0, 300 }, { 0, 700, 300 } };
    const struct {
        SohVector3 point;
        int isOpen;
    } rows[] = {
        { { 0, 235, 300 }, 1 },    // towards Link's middle
        { { 40, 235, 300 }, 1 },   // beside Link
        { { 0, 100, 300 }, 0 },    // below
        { { 0, 400, 300 }, 0 },    // above
        { { 150, 235, 300 }, 0 },  // well to the side
        { { -150, 235, 300 }, 0 },
    };
    float corners[3][SOH_DIORAMA_ATTRIBUTES], triangles[SOH_DIORAMA_MAX_TRIANGLES][3][SOH_DIORAMA_ATTRIBUTES];
    int count = 0;
    MakeCorners(wall, corners);
    Expect(SohDiorama_ClipTriangle(&frame, 1, corners, triangles, &count) == SOH_DIORAMA_CLIPPED, "a wall is cut", 0);
    Expect(count <= SOH_DIORAMA_MAX_TRIANGLES, "the cut wall fits its buffer", 0);
    for (int row = 0; row < ROW_COUNT(rows); row++) {
        int covered = 0;
        for (int triangle = 0; triangle < count; triangle++) {
            covered |= Covers(triangles[triangle], rows[row].point);
        }
        Expect(covered == !rows[row].isOpen, "the window in the wall", row);
        Expect(SohDiorama_IsInWindow(&frame, rows[row].point) == rows[row].isOpen, "IsInWindow", row);
    }
    Expect(!SohDiorama_IsInWindow(&frame, (SohVector3){ 0, 20, -50 }), "nothing behind Link is in the window", 0);
    frame.cutawayEnabled = 0;
    Expect(SohDiorama_ClipTriangle(&frame, 1, corners, triangles, &count) == SOH_DIORAMA_UNCHANGED,
           "the cutaway can be turned off", 0);
}

// --- The engine's side -------------------------------------------------------

static void TestGroundHeight(void) {
    const struct {
        const char* name;
        float heights[3], areas[3];
        float expected;
    } rows[] = {
        { "no ground: Link's height", { 0, 0, 0 }, { 0, 0, 0 }, 100 },
        { "one floor", { 90, 95, 98 }, { 10, 10, 10 }, 90 },
        { "a pond below the ground", { 100, 20, 100 }, { 80, 10, 10 }, 20 },
        { "a narrow shaft below the ground", { 100, -800, 100 }, { 80, 1, 19 }, 100 },
        { "Link on a balcony", { 100, -300, 100 }, { 20, 70, 10 }, -300 },
        { "a wide basement far below Link", { 100, -840, 80 }, { 20, 70, 10 }, 80 },
        { "a small pit in the ground", { 100, 40, 100 }, { 88, 2, 10 }, 40 },
        { "ground out of reach", { -9000, 100, 9000 }, { 80, 10, 80 }, 100 },
    };
    for (int row = 0; row < ROW_COUNT(rows); row++) {
        SohDioramaGround ground = { 0 };
        for (int index = 0; index < 3; index++) {
            SohDiorama_AddGround(&ground, 100.0f, rows[row].heights[index], rows[row].areas[index]);
        }
        Expect(Near(SohDiorama_GroundHeight(&ground, 100.0f), rows[row].expected, 1e-3f), rows[row].name, row);
    }
}

static const float kIdentity[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };

static void TestAddCutSides(void) {
    const SohDioramaFrame frame = TestFrame(); // 1000 wide, its base at boxMin.y
    const float depth = 40.0f - frame.boxMin.y;
    const struct {
        const char* name;
        SohVector3 points[3];
        int added;
        float area;
    } rows[] = {
        { "ground away from the edge", { { 0, 40, 0 }, { 0, 40, 10 }, { 10, 40, 0 } }, 0, 0 },
        { "ground touching the edge in a point", { { 500, 40, 0 }, { 0, 40, 0 }, { 0, 40, 10 } }, 0, 0 },
        { "ground cut along one side", { { 500, 40, 0 }, { 0, 40, 0 }, { 500, 40, 100 } }, 2, 100 * depth },
        { "ground at a corner", { { 500, 40, 500 }, { 500, 40, 400 }, { 400, 40, 500 } }, 4, 200 * depth },
    };
    for (int row = 0; row < ROW_COUNT(rows); row++) {
        float triangles[SOH_DIORAMA_MAX_TRIANGLES][3][SOH_DIORAMA_ATTRIBUTES];
        MakeCorners(rows[row].points, triangles[0]);
        for (int index = 0; index < 3; index++) { // as the identity matrix would place them
            memcpy(&triangles[0][index][SOH_DIORAMA_CLIP], &triangles[0][index][SOH_DIORAMA_WORLD], 3 * sizeof(float));
        }
        int count = SohDiorama_AddCutSides(&frame, kIdentity, triangles, 1);
        Expect(count == 1 + rows[row].added, rows[row].name, row);
        float area = 0.0f;
        for (int triangle = 1; triangle < count; triangle++) {
            area += AreaOf(triangles[triangle]);
            for (int index = 0; index < 3; index++) {
                const float* corner = triangles[triangle][index];
                Expect(Near(corner[SOH_DIORAMA_CLIP + 1], corner[SOH_DIORAMA_WORLD + 1], 1e-3f),
                       "AddCutSides moves the clip position too", row);
            }
        }
        Expect(Near(area, rows[row].area, 1.0f), "AddCutSides reaches the base", row);
    }
}

// The side below a high roof cut by the board's edge must not hide Link.
static void TestCutSidesLeaveTheWindow(void) {
    const SohDioramaFrame frame = TestFrame();
    const SohVector3 roof[3] = { { -400, 390, 500 }, { 400, 390, 500 }, { 0, 390, 400 } };
    const float share = 500.0f / (frame.viewer.z - frame.link.z);
    const SohVector3 inSight = { 0, 35.0f + (frame.viewer.y - 35.0f) * share, 500 };
    const SohVector3 beside = { 250, inSight.y, 500 };
    float triangles[SOH_DIORAMA_MAX_TRIANGLES][3][SOH_DIORAMA_ATTRIBUTES];
    MakeCorners(roof, triangles[0]);
    int count = SohDiorama_AddCutSides(&frame, kIdentity, triangles, 1);
    int hidesLink = 0, hidesBeside = 0;
    for (int triangle = 1; triangle < count; triangle++) {
        hidesLink |= Covers(triangles[triangle], inSight);
        hidesBeside |= Covers(triangles[triangle], beside);
    }
    Expect(!hidesLink, "AddCutSides leaves the window to Link open", 0);
    Expect(hidesBeside, "AddCutSides still closes the side beside it", 0);
}

// Sides under high and low ground lie in one plane: the low one must win.
static void TestLowerSidesAreInFront(void) {
    const SohDioramaFrame frame = TestFrame();
    float depths[2];
    for (int isHigh = 0; isHigh < 2; isHigh++) {
        const float height = isHigh ? 300.0f : 0.0f;
        const SohVector3 ground[3] = { { 500, height, 0 }, { 0, height, 0 }, { 500, height, -100 } };
        float triangles[SOH_DIORAMA_MAX_TRIANGLES][3][SOH_DIORAMA_ATTRIBUTES];
        MakeCorners(ground, triangles[0]);
        for (int index = 0; index < 3; index++) {
            triangles[0][index][SOH_DIORAMA_CLIP + 2] = 0.5f;
            triangles[0][index][SOH_DIORAMA_CLIP + 3] = 1.0f;
        }
        Expect(SohDiorama_AddCutSides(&frame, kIdentity, triangles, 1) > 1, "both grounds have a side", isHigh);
        depths[isHigh] = triangles[1][0][SOH_DIORAMA_CLIP + 2];
    }
    Expect(depths[0] < depths[1], "AddCutSides puts the lower side in front", 0);
}

static void TestMeasure(void) {
    gSohDioramaFrames[0] = gSohDioramaFrames[1] = TestFrame();
    float corners[3][SOH_DIORAMA_ATTRIBUTES], triangles[SOH_DIORAMA_MAX_TRIANGLES][3][SOH_DIORAMA_ATTRIBUTES];
    int count = 0;
    SohDiorama_BeginPass();
    SohDiorama_ReportLink(85, 0, 0.0f, 0.0f, 0.0f, 0.0f, 300.0f);
    Expect(gSohDioramaArea.valid && !gSohDioramaArea.measured, "a new area is unmeasured", 0);
    Expect(Near(cosf(gSohDioramaArea.cameraHeading), -1.0f, 1e-4f), "the camera looks from +z to Link", 0);
    // Flat ground with every corner off the board, and a pit away from it.
    const SohVector3 ground[3] = { { -5000, 0, 5000 }, { 5000, 0, 5000 }, { 0, 0, -9000 } };
    const SohVector3 pit[3] = { { 2000, -900, 0 }, { 2100, -900, 0 }, { 2000, -900, 100 } };
    MakeCorners(ground, corners);
    SohDiorama_DrawTriangle(0, 1, kIdentity, corners, triangles, &count);
    MakeCorners(pit, corners);
    SohDiorama_DrawTriangle(0, 1, kIdentity, corners, triangles, &count);
    SohDiorama_BeginPass();
    Expect(gSohDioramaArea.measured, "the area is measured", 0);
    Expect(Near(gSohDioramaArea.roomMin.x, -5000.0f, 1.0f) && Near(gSohDioramaArea.roomMin.z, -9000.0f, 1.0f),
           "the measured extent", 0);
    Expect(Near(gSohDioramaArea.floorHeight, 0.0f, 0.1f), "only the floor on the board counts", 0);
    Expect(SohDiorama_IsOnBoard(550, 0, 0) && !SohDiorama_IsOnBoard(900, 0, 0), "IsOnBoard", 0);
}

static void TestViewDirection(void) {
    const struct {
        SohVector3 viewer;
        float heading, pitch;
        int angle;
    } rows[] = {
        { { 0, 1000, 1000 }, 3.1415927f, 0.7853982f, 32767 }, // from +z: looking towards -z
        { { 0, 0, -1000 }, 0.0f, 0.0f, 0 },
        { { -1000, 0, 0 }, 1.5707963f, 0.0f, 16384 },
        { { 1000, 0, 0 }, -1.5707963f, 0.0f, -16384 },
    };
    for (int row = 0; row < ROW_COUNT(rows); row++) {
        SohDioramaFrame frame = { { -100, 0, -100 }, { 100, 50, 100 }, { 0, 0, 0 }, rows[row].viewer, 1 };
        float heading, pitch, axes[3][3];
        SohDiorama_ViewDirection(&frame, &heading, &pitch);
        Expect(Near(cosf(heading - rows[row].heading), 1.0f, 1e-4f), "ViewDirection's heading", row);
        Expect(Near(pitch, rows[row].pitch, 1e-3f), "ViewDirection's pitch", row);
        int angle = SohDiorama_BinaryAngle(heading);
        Expect(Near(cosf((angle - rows[row].angle) * 3.1415927f / 32768.0f), 1.0f, 1e-4f), "BinaryAngle", row);

        gSohDioramaViewValid = 1;
        gSohDioramaViewHeading = heading;
        gSohDioramaViewPitch = pitch;
        Expect(SohDiorama_BillboardAxes(axes), "BillboardAxes", row);
        float length = sqrtf(rows[row].viewer.x * rows[row].viewer.x + rows[row].viewer.y * rows[row].viewer.y +
                             rows[row].viewer.z * rows[row].viewer.z);
        SohVector3 facing = { axes[2][0] * length, axes[2][1] * length, axes[2][2] * length };
        Expect(NearPoint(facing, rows[row].viewer, 1.0f), "a billboard faces the viewer", row);
        Expect(axes[1][1] > 0.0f, "a billboard stands upright", row);
    }
    gSohDioramaViewValid = 0;
}

static void TestUpdateBoard(void) {
    SohDioramaBoard board = { 0 };
    SohVector3 eyes = { 0, 1.2f, 0 };
    SohDioramaArea area = { .valid = 0, .scene = 1, .room = 0, .link = { 100, 0, 100 }, .cameraHeading = 0.5f };
    SohDiorama_UpdateBoard(&board, &area, eyes, 3.0f, 0.01f);
    Expect(!board.placed, "UpdateBoard waits for an area", 0);
    area.valid = 1;
    SohDiorama_UpdateBoard(&board, &area, eyes, 3.0f, 0.01f);
    Expect(board.placed && Near(board.placement.heading, 2.5f, 1e-5f), "UpdateBoard places the board", 0);

    const struct {
        int scene, room, measured;
        float linkX, expectedX;
        const char* name;
    } rows[] = {
        { 1, 0, 1, 2000, 2000, "UpdateBoard jumps when the room is first measured" },
        { 1, 0, 1, 2100, 2005.4f, "UpdateBoard glides within a room" },
        { 1, 1, 0, -900, -900, "UpdateBoard jumps to a new room" },
        { 2, 1, 0, 700, 700, "UpdateBoard jumps to a new scene" },
    };
    for (int row = 0; row < ROW_COUNT(rows); row++) {
        area.scene = rows[row].scene;
        area.room = rows[row].room;
        area.measured = rows[row].measured;
        area.link.x = rows[row].linkX;
        area.roomMin = (SohVector3){ -9000, 0, -9000 };
        area.roomMax = (SohVector3){ 9000, 500, 9000 };
        SohDiorama_UpdateBoard(&board, &area, eyes, 0.0f, 0.01f);
        Expect(Near(board.region.center.x, rows[row].expectedX, 0.5f), rows[row].name, row);
        Expect(Near(board.placement.heading, 2.5f, 1e-5f), "UpdateBoard leaves the placement alone", row);
    }
}

static void TestPanelPose(void) {
    const struct {
        SohVector3 center, eyes;
    } rows[] = {
        { { 0, 0.75f, -0.85f }, { 0, 1.2f, 0 } },
        { { 0.85f, 0.75f, 0 }, { 0, 1.2f, 0 } },
        { { 0, 0.75f, 0 }, { 0, 1.6f, 0 } }, // straight above the board
    };
    for (int row = 0; row < ROW_COUNT(rows); row++) {
        SohDioramaPlacement placement = { rows[row].center, 1.0f, 0.8f };
        float pose[16];
        const SohDioramaRegion region = { { 0, 0, 0 }, 400, 400, 320 }; // 0.32 m tall
        SohDiorama_PanelPose(placement, region, rows[row].eyes, 0.9f, 1.5f, pose);
        Expect(pose[13] - pose[5] > rows[row].center.y + 0.32f, "PanelPose stands above the level", row);
        SohVector3 middle = { pose[12], pose[13], pose[14] }, normal = { pose[8], pose[9], pose[10] };
        SohVector3 toEyes = { rows[row].eyes.x - middle.x, rows[row].eyes.y - middle.y, rows[row].eyes.z - middle.z };
        float length = sqrtf(toEyes.x * toEyes.x + toEyes.y * toEyes.y + toEyes.z * toEyes.z);
        float facing = (toEyes.x * normal.x + toEyes.y * normal.y + toEyes.z * normal.z) / length;
        Expect(Near(facing, 1.0f, 1e-4f), "PanelPose faces the eyes", row);
        Expect(Near(sqrtf(pose[0] * pose[0] + pose[1] * pose[1] + pose[2] * pose[2]), 0.45f, 1e-4f),
               "PanelPose's half width", row);
        Expect(Near(sqrtf(pose[4] * pose[4] + pose[5] * pose[5] + pose[6] * pose[6]), 0.3f, 1e-4f),
               "PanelPose's half height", row);
        Expect(Near(pose[1], 0.0f, 1e-5f) && pose[5] > 0.0f, "PanelPose is level", row);
        float past = hypotf(middle.x - rows[row].eyes.x, middle.z - rows[row].eyes.z) -
                     hypotf(rows[row].center.x - rows[row].eyes.x, rows[row].center.z - rows[row].eyes.z);
        Expect(past > 0.4f, "PanelPose stands beyond the board", row);
    }
}

static void TestEngineRate(void) {
    const struct {
        float displayRate;
        int expected;
    } rows[] = { { 120, 60 }, { 90, 45 }, { 60.02f, 60 }, { 100, 50 }, { 45, 45 }, { 5, 0 }, { 900, 0 } };
    for (int row = 0; row < ROW_COUNT(rows); row++) {
        Expect(SohDiorama_EngineRate(rows[row].displayRate) == rows[row].expected, "EngineRate", row);
    }
}

// A whole session: sit down, carry, turn and scale with pinches, reset.
static void TestStepPlayer(void) {
    SohDioramaPlayer player = { 0 };
    SohDioramaArea area = { .valid = 1, .scene = 3, .link = { 0, 0, 0 } };
    SohVector3 eyes = { 0, 1.2f, 0 };
    const float ahead = 3.1415927f;
    SohDiorama_ForgetPinches();
    SohDiorama_StepPlayer(&player, &area, eyes, ahead, 0.01f);
    const SohDioramaPlacement first = player.board.placement;
    Expect(Near(first.center.z, -0.85f, 1e-3f) && Near(first.width, 0.8f, 1e-5f), "StepPlayer sits down", 0);

    SohDiorama_PinchMoved(1, 0.1f, 1.0f, -0.4f);
    SohDiorama_StepPlayer(&player, &area, eyes, ahead, 0.01f);
    SohDiorama_PinchMoved(1, 0.3f, 1.0f, -0.4f);
    for (int frame = 0; frame < 200; frame++) {
        SohDiorama_StepPlayer(&player, &area, eyes, ahead, 0.01f);
    }
    Expect(Near(player.board.placement.center.x - first.center.x, 0.2f, 0.01f), "StepPlayer carries", 0);

    SohDiorama_PinchMoved(2, 0.5f, 1.0f, -0.4f);
    SohDiorama_StepPlayer(&player, &area, eyes, ahead, 0.01f);
    SohDiorama_PinchMoved(2, 0.3f, 1.0f, -0.8f); // twice as far, a quarter turn
    SohDiorama_PinchMoved(3, 9.0f, 9.0f, 9.0f);  // a third hand changes nothing
    for (int frame = 0; frame < 200; frame++) {
        SohDiorama_StepPlayer(&player, &area, eyes, ahead, 0.01f);
    }
    Expect(Near(player.board.placement.width, 1.6f, 0.02f), "StepPlayer scales", 0);
    Expect(Near(fabsf(sinf(player.board.placement.heading - first.heading)), 1.0f, 0.01f), "StepPlayer turns", 0);

    SohDiorama_PinchEnded(1);
    SohDiorama_PinchEnded(2);
    SohDiorama_Reset();
    SohDiorama_StepPlayer(&player, &area, eyes, ahead, 0.01f);
    Expect(Near(player.board.placement.center.x, first.center.x, 1e-4f) &&
               Near(player.board.placement.heading, first.heading, 1e-4f) &&
               Near(player.board.placement.width, first.width, 1e-4f),
           "StepPlayer resets", 0);
}

// The zoom steps, and the whole map in particular.
static void TestZoom(void) {
    SohDioramaArea area = { .valid = 1, .measured = 1, .scene = 3, .link = { 1000, 900, 0 }, .floorHeight = 850 };
    area.roomMin = (SohVector3){ -4000, -200, -3000 };
    area.roomMax = (SohVector3){ 2000, 1500, 3000 };
    area.mapMin = (SohVector3){ -3000, 0, -2500 }; // the ground: scenery stands outside it
    area.mapMax = (SohVector3){ 2000, 0, 2500 };
    area.wholeFloorHeight = -100;
    const struct {
        SohDioramaZoom zoom;
        float halfX, centerX, baseHeight, width;
    } rows[] = {
        { SOH_DIORAMA_ZOOM_CLOSE, 350, 1000, 838, 0.8f },
        { SOH_DIORAMA_ZOOM_WIDE, 600, 1000, 838, 0.8f },
        { SOH_DIORAMA_ZOOM_FAR, 1200, 800, 838, 1.2f },
        { SOH_DIORAMA_ZOOM_WHOLE, 2500, -500, -112, 1.6f },
    };
    const SohDioramaRegion empty = { 0 };
    for (int row = 0; row < ROW_COUNT(rows); row++) {
        SohDiorama_SetZoom(rows[row].zoom);
        SohDioramaRegion region = SohDiorama_FollowRegion(empty, &area, 0.01f, 1);
        Expect(Near(region.halfX, rows[row].halfX, 0.1f) && Near(region.center.x, rows[row].centerX, 0.1f),
               "a zoom's part of the area", row);
        Expect(Near(region.center.y, rows[row].baseHeight, 0.1f), "a zoom's base", row);
        Expect(region.center.y + region.height >= area.link.y + 100, "a zoom shows Link's height", row);
        Expect(Near(SohDiorama_ViewWidth(rows[row].zoom, region), rows[row].width, 1e-5f), "a zoom's width", row);
    }

    // The whole map holds still wherever Link goes.
    SohDioramaRegion before = SohDiorama_FollowRegion(empty, &area, 0.01f, 1);
    area.link = (SohVector3){ -2900, 0, 2400 };
    SohDioramaRegion after = SohDiorama_FollowRegion(empty, &area, 0.01f, 1);
    Expect(memcmp(&before, &after, sizeof(before)) == 0, "the whole map stays put", 0);

    // A small room is shown whole too, but neither blown up nor stood on its shaft.
    SohDioramaArea room = { .valid = 1, .measured = 1, .floorHeight = 0, .wholeFloorHeight = -900 };
    room.roomMin = room.mapMin = (SohVector3){ -520, -900, -660 };
    room.roomMax = room.mapMax = (SohVector3){ 520, 1500, 660 };
    SohDioramaRegion small = SohDiorama_FollowRegion(empty, &room, 0.01f, 1);
    Expect(Near(small.halfZ, 660, 0.1f) && Near(small.center.y, -12, 0.1f), "a small room's whole", 0);
    Expect(Near(SohDiorama_ViewWidth(SOH_DIORAMA_ZOOM_WHOLE, small), 0.88f, 1e-3f), "a small room's width", 0);

    // The ground's extent leaves out a little that lies far away.
    SohDioramaSpread spread = { 0 };
    float low, high;
    Expect(!SohDiorama_SpreadExtent(&spread, &low, &high), "no ground has no extent", 0);
    SohDiorama_AddSpread(&spread, -1990, 1990, 1000);
    SohDiorama_AddSpread(&spread, 7000, 7100, 1);
    Expect(SohDiorama_SpreadExtent(&spread, &low, &high) && Near(low, -2200, 0.1f) && Near(high, 2200, 0.1f),
           "the ground's extent", 0);
    SohDiorama_AddSpread(&spread, -1e6f, 1e6f, 1); // past the last bin
    Expect(SohDiorama_SpreadExtent(&spread, &low, &high), "an endless ground", 0);

    // Before the first measurement there is no whole to show.
    area.measured = 0;
    Expect(Near(SohDiorama_FollowRegion(empty, &area, 0.01f, 1).halfX, 600, 0.1f), "an unmeasured area", 0);

    // A session: the board opens at the zoom's width with its near edge where
    // the small one has it, and glides to the next zoom's.
    area.measured = 1;
    SohVector3 eyes = { 0, 1.2f, 0 };
    const float ahead = 3.1415927f;
    SohDioramaPlayer player = { 0 };
    SohDiorama_ForgetPinches();
    SohDiorama_StepPlayer(&player, &area, eyes, ahead, 0.01f);
    Expect(Near(player.board.placement.width, 1.6f, 1e-4f) && Near(player.board.placement.center.z, -1.25f, 1e-3f),
           "the whole map is a larger board", 0);
    SohDiorama_StepZoom();
    Expect(gSohDioramaZoom == SOH_DIORAMA_ZOOM_CLOSE, "StepZoom goes round", 0);
    SohDiorama_StepPlayer(&player, &area, eyes, ahead, 0.01f);
    Expect(player.board.placement.width > 1.3f && player.board.placement.width < 1.6f, "a zoom glides", 0);
    for (int frame = 0; frame < 300; frame++) {
        SohDiorama_StepPlayer(&player, &area, eyes, ahead, 0.01f);
    }
    Expect(Near(player.board.placement.width, 0.8f, 0.01f) && Near(player.board.placement.center.z, -0.85f, 0.01f),
           "a zoom arrives", 0);
    Expect(player.widthTarget == 0.0f, "a zoom ends", 0);
    // Past the largest board it stops, instead of gliding for ever.
    player.board.placement.width = 2.0f;
    player.widthTarget = 0.0f;
    SohDiorama_SetZoom(SOH_DIORAMA_ZOOM_WHOLE);
    for (int frame = 0; frame < 300; frame++) {
        SohDiorama_StepPlayer(&player, &area, eyes, ahead, 0.01f);
    }
    Expect(Near(player.board.placement.width, 2.4f, 0.01f) && player.widthTarget == 0.0f, "a zoom at the limit", 0);
}

// --- Hands -------------------------------------------------------------------

// A large area with Link in the middle of what is shown.
static const SohVector3 kHandEyes = { 0.0f, 1.5f, 0.0f };

static SohDioramaArea HandArea(void) {
    SohDioramaArea area = { 0 };
    area.valid = area.measured = 1;
    area.link = (SohVector3){ 0.0f, 0.0f, 0.0f };
    area.roomMin = area.mapMin = (SohVector3){ -5000.0f, 0.0f, -5000.0f };
    area.roomMax = area.mapMax = (SohVector3){ 5000.0f, 400.0f, 5000.0f };
    return area;
}

static void StepHands(SohDioramaPlayer* player, const SohDioramaArea* area, int frames) {
    for (int frame = 0; frame < frames; frame++) {
        SohDiorama_StepPlayer(player, area, kHandEyes, 0.0f, 0.01f);
    }
}

static SohVector3 RoomPoint(const SohDioramaPlayer* player, SohVector3 game) {
    float matrix[16];
    SohDiorama_RoomFromGame(player->board.placement, player->board.region, matrix);
    return Transform(matrix, game);
}

static void Pinch(int pinchId, SohVector3 point) {
    SohDiorama_PinchMoved(pinchId, point.x, point.y, point.z);
}

static SohDioramaPlayer StartHands(const SohDioramaArea* area, int canBeHeld) {
    SohDioramaPlayer player = { 0 };
    SohDiorama_ForgetPinches();
    SohDiorama_ReportLinkCanBeHeld(canBeHeld, 50.0f);
    StepHands(&player, area, 300);
    return player;
}

static void TestTouch(void) {
    const SohDioramaArea area = HandArea();
    gSohDioramaMode = 1;
    SohDioramaPlayer player = StartHands(&area, 1);
    SohVector3 far = RoomPoint(&player, (SohVector3){ 400.0f, 300.0f, 400.0f });
    SohVector3 at = RoomPoint(&player, (SohVector3){ 100.0f, 15.0f, 50.0f });
    SohVector3 fingertips[SOH_DIORAMA_FINGERS] = { far, at, far, far, far };
    Expect(!SohDiorama_IsTouched(100.0f, 0.0f, 50.0f), "no hand touches nothing", 0);
    SohDiorama_SetFingertips(1, fingertips);
    StepHands(&player, &area, 1);
    const struct {
        SohVector3 item;
        int touched;
    } rows[] = {
        { { 100.0f, 0.0f, 50.0f }, 1 },   // in its middle
        { { 100.0f, 10.0f, 50.0f }, 1 },  // in the air
        { { 110.0f, 0.0f, 50.0f }, 1 },   // beside it
        { { 160.0f, 0.0f, 50.0f }, 0 },   // the next one
        { { 100.0f, 80.0f, 50.0f }, 0 },  // above the finger
        { { 100.0f, -80.0f, 50.0f }, 0 }, // on the floor below
    };
    for (int row = 0; row < ROW_COUNT(rows); row++) {
        Expect(SohDiorama_IsTouched(rows[row].item.x, rows[row].item.y, rows[row].item.z) == rows[row].touched, "touch",
               row);
    }
    gSohDioramaMode = 0;
    Expect(!SohDiorama_IsTouched(100.0f, 0.0f, 50.0f), "only in the diorama", 0);
    gSohDioramaMode = 1;
    SohDiorama_SetFingertips(1, NULL);
    StepHands(&player, &area, 1);
    Expect(!SohDiorama_IsTouched(100.0f, 0.0f, 50.0f), "a lost hand lets go", 0);
}

static void TestCarry(void) {
    SohDioramaArea area = HandArea();
    SohVector3 feet;
    SohDioramaPlayer player = StartHands(&area, 1);
    const SohDioramaBoard before = player.board;
    Expect(!SohDiorama_HeldLink(&feet), "nobody holds him at first", 0);

    // Taken by the head and moved: he hangs under the pinch and the board stays.
    Pinch(1, RoomPoint(&player, (SohVector3){ 0.0f, 50.0f, 0.0f }));
    StepHands(&player, &area, 1);
    Expect(SohDiorama_HeldLink(&feet), "a pinch at Link holds him", 0);
    Pinch(1, RoomPoint(&player, (SohVector3){ 200.0f, 150.0f, -100.0f }));
    for (int frame = 0; frame < 200; frame++) {
        StepHands(&player, &area, 1);
        SohDiorama_HeldLink(&area.link); // the game follows
    }
    Expect(SohDiorama_HeldLink(&feet) && NearPoint(feet, (SohVector3){ 200.0f, 100.0f, -100.0f }, 2.0f),
           "he hangs under the pinch", 0);
    Expect(memcmp(&before.placement, &player.board.placement, sizeof(before.placement)) == 0, "the board stays put", 0);
    Expect(NearPoint(before.region.center, player.board.region.center, 0.5f), "the board does not follow him", 0);

    // Never past the board's edges, nor into its base.
    Pinch(1, RoomPoint(&player, (SohVector3){ 9000.0f, -900.0f, 0.0f }));
    StepHands(&player, &area, 300);
    SohDiorama_HeldLink(&feet);
    Expect(feet.x < before.region.center.x + before.region.halfX && feet.x > 100.0f, "he stays on the board", 0);
    Expect(feet.y >= before.region.center.y, "he stays above the base", 0);
    Pinch(1, RoomPoint(&player, (SohVector3){ 0.0f, 9000.0f, 0.0f }));
    StepHands(&player, &area, 300);
    SohDiorama_HeldLink(&feet);
    Expect(feet.y + 50.0f <= before.region.center.y + before.region.height, "he stays below the top", 0);

    // Another hand moves the board meanwhile.
    Pinch(2, (SohVector3){ 0.5f, 0.5f, 0.5f });
    StepHands(&player, &area, 1);
    Pinch(2, (SohVector3){ 0.6f, 0.5f, 0.5f });
    StepHands(&player, &area, 200);
    Expect(Near(player.board.placement.center.x, before.placement.center.x + 0.1f, 0.005f), "the other hand moves the board",
           0);
    Expect(SohDiorama_HeldLink(&feet), "still held", 0);
    SohDiorama_PinchEnded(2);

    SohDiorama_PinchEnded(1);
    StepHands(&player, &area, 1);
    Expect(!SohDiorama_HeldLink(&feet), "let go", 0);
}

static void TestCarryGrip(void) {
    // Wherever he is taken by, he does not jump; past his head or feet he comes to the hand.
    const struct {
        float pinchHeight, feetHeight;
    } rows[] = { { 50.0f, 0.0f }, { 25.0f, 0.0f }, { 0.0f, 0.0f }, { 70.0f, 20.0f } };
    for (int row = 0; row < ROW_COUNT(rows); row++) {
        const SohDioramaArea area = HandArea();
        SohVector3 feet;
        SohDioramaPlayer player = StartHands(&area, 1);
        Pinch(1, RoomPoint(&player, (SohVector3){ 0.0f, rows[row].pinchHeight, 0.0f }));
        StepHands(&player, &area, 1);
        Expect(SohDiorama_HeldLink(&feet) && Near(feet.y, rows[row].feetHeight, 1.0f), "grip", row);
        SohDiorama_PinchEnded(1);
    }
    // Not into the next room, though the board shows it.
    SohDioramaArea area = HandArea();
    area.roomMax.x = 150.0f;
    SohVector3 feet;
    SohDiorama_SetZoom((SohDioramaZoom)(SOH_DIORAMA_ZOOM_COUNT - 1)); // the whole map
    SohDioramaPlayer player = StartHands(&area, 1);
    Pinch(1, RoomPoint(&player, (SohVector3){ 0.0f, 50.0f, 0.0f }));
    StepHands(&player, &area, 1);
    Pinch(1, RoomPoint(&player, (SohVector3){ 2000.0f, 150.0f, 0.0f }));
    StepHands(&player, &area, 300);
    Expect(SohDiorama_HeldLink(&feet) && feet.x <= 150.0f && feet.x > 100.0f, "he stays in his room", 0);
    SohDiorama_SetZoom((SohDioramaZoom)0);
}

static void TestCarryRefused(void) {
    SohDioramaArea area = HandArea();
    SohVector3 feet;
    // During a cutscene the pinch moves the board, as anywhere else.
    SohDioramaPlayer player = StartHands(&area, 0);
    Pinch(1, RoomPoint(&player, (SohVector3){ 0.0f, 50.0f, 0.0f }));
    StepHands(&player, &area, 1);
    Expect(!SohDiorama_HeldLink(&feet) && player.grab.handCount == 1, "not in a cutscene", 0);
    // Nor does a pinch that began elsewhere take him when it passes.
    player = StartHands(&area, 1);
    Pinch(1, RoomPoint(&player, (SohVector3){ 300.0f, 50.0f, 0.0f }));
    StepHands(&player, &area, 1);
    Expect(!SohDiorama_HeldLink(&feet) && player.grab.handCount == 1, "a pinch away from him moves the board", 0);
    Pinch(1, RoomPoint(&player, (SohVector3){ 0.0f, 50.0f, 0.0f }));
    StepHands(&player, &area, 1);
    Expect(!SohDiorama_HeldLink(&feet), "a passing pinch does not take him", 0);
    // Taken back by the game, he needs a new pinch, and the old one does nothing.
    player = StartHands(&area, 1);
    Pinch(1, RoomPoint(&player, (SohVector3){ 0.0f, 50.0f, 0.0f }));
    StepHands(&player, &area, 1);
    SohDiorama_TakeLinkBack();
    StepHands(&player, &area, 5);
    Expect(!SohDiorama_HeldLink(&feet) && player.grab.handCount == 0, "taken back", 0);
    SohDiorama_PinchEnded(1);
    StepHands(&player, &area, 1);
    Pinch(2, RoomPoint(&player, (SohVector3){ 0.0f, 50.0f, 0.0f }));
    StepHands(&player, &area, 1);
    Expect(SohDiorama_HeldLink(&feet), "a new pinch takes him again", 0);
    // Putting the board back, or leaving, lets go of him.
    SohDiorama_Reset();
    SohDiorama_PinchEnded(2);
    StepHands(&player, &area, 1);
    Expect(!SohDiorama_HeldLink(&feet), "a reset lets go", 0);
    player = StartHands(&area, 1);
    Pinch(3, RoomPoint(&player, (SohVector3){ 0.0f, 50.0f, 0.0f }));
    StepHands(&player, &area, 1);
    SohDiorama_ForgetPinches();
    Expect(!SohDiorama_HeldLink(&feet), "leaving lets go", 0);
}

static void TestPinchPoint(void) {
    const SohVector3 thumb = { 0.10f, 1.0f, -0.5f }, index = { 0.12f, 1.0f, -0.5f };
    const SohVector3 fingertips[SOH_DIORAMA_FINGERS] = { thumb, index, index, index, index };
    const struct {
        SohVector3 reported, expected;
    } rows[] = {
        { { 0.15f, 1.05f, -0.45f }, { 0.11f, 1.0f, -0.5f } }, // the system's idea of the same hand
        { { -0.3f, 1.0f, -0.5f }, { -0.3f, 1.0f, -0.5f } },   // the other, untracked hand
    };
    SohDiorama_ForgetPinches();
    SohDiorama_SetFingertips(0, fingertips);
    for (int row = 0; row < ROW_COUNT(rows); row++) {
        Expect(NearPoint(SohDiorama_PinchPoint(rows[row].reported), rows[row].expected, 1e-4f), "PinchPoint", row);
    }
    SohDiorama_SetFingertips(0, NULL);
    Expect(NearPoint(SohDiorama_PinchPoint(rows[0].reported), rows[0].reported, 1e-4f), "PinchPoint without a hand", 0);
}

int main(void) {
    TestZoom();
    SohDiorama_SetZoom(SOH_DIORAMA_ZOOM_WIDE); // what the tests below were written for
    TestGroundHeight();
    TestAddCutSides();
    TestCutSidesLeaveTheWindow();
    TestLowerSidesAreInFront();
    TestStepPlayer();
    TestEngineRate();
    TestUpdateBoard();
    TestPanelPose();
    TestViewDirection();
    TestRoomFromGame();
    TestInitialPlacement();
    TestFollow();
    TestEyeMatrix();
    TestGrab();
    TestClipTriangle();
    TestWindow();
    TestMeasure();
    TestTouch();
    TestCarry();
    TestCarryGrip();
    TestCarryRefused();
    TestPinchPoint();
    printf("diorama: %d checks, %d failures\n", sChecks, sFailures);
    return sFailures == 0 ? 0 : 1;
}
