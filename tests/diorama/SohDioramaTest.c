// Table tests for app/ios/SohDiorama.c. Run them with scripts/test-diorama.sh.
#include "SohDiorama.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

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
    const SohDioramaRegion region = { { 100.0f, 50.0f, -200.0f }, 500.0f };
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
    for (int row = 0; row < (int)(sizeof(rows) / sizeof(rows[0])); row++) {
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
    for (int row = 0; row < 3; row++) {
        float look = headings[row][0], camera = headings[row][1];
        SohDioramaPlacement placement = SohDiorama_InitialPlacement(eyes, look, camera);
        Expect(placement.center.y < eyes.y - 0.2f, "InitialPlacement is below the eyes", row);
        Expect(Near(atan2f(placement.center.x - eyes.x, placement.center.z - eyes.z), look, 1e-3f),
               "InitialPlacement is ahead", row);
        // What the game camera looks along leads away from the player.
        SohDioramaRegion region = { { 0.0f, 0.0f, 0.0f }, 500.0f };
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
    for (int row = 0; row < 4; row++) {
        Expect(Near(SohDiorama_FollowAxis(axisRows[row].link, axisRows[row].low, axisRows[row].high,
                                          axisRows[row].halfSide),
                    axisRows[row].expected, 1e-3f),
               "FollowAxis", row);
    }
    const float sizeRows[][3] = {
        { 100.0f, 200.0f, 250.0f }, { 900.0f, 700.0f, 450.0f }, { 20000.0f, 10.0f, 600.0f }
    };
    for (int row = 0; row < 3; row++) {
        Expect(Near(SohDiorama_HalfSideForRoom(sizeRows[row][0], sizeRows[row][1]), sizeRows[row][2], 1e-3f),
               "HalfSideForRoom", row);
    }
    const float heightRows[][3] = { { 0.0f, -100.0f, -100.0f }, { 0.0f, -4000.0f, -260.0f }, { 0.0f, 50.0f, 0.0f } };
    for (int row = 0; row < 3; row++) {
        Expect(Near(SohDiorama_BaseHeight(heightRows[row][0], heightRows[row][1]), heightRows[row][2], 1e-3f),
               "BaseHeight", row);
    }

    SohDioramaArea area;
    memset(&area, 0, sizeof(area));
    area.measured = 1;
    area.link = (SohVector3){ 1000.0f, 0.0f, 0.0f };
    area.roomMin = (SohVector3){ -5000.0f, 0.0f, -5000.0f };
    area.roomMax = (SohVector3){ 5000.0f, 0.0f, 5000.0f };
    SohDioramaRegion region = { { 0.0f, 0.0f, 0.0f }, 600.0f };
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
    SohDioramaRegion region = { { 300.0f, 20.0f, -40.0f }, 400.0f };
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
    for (int row = 0; row < 2; row++) {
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
    for (int row = 0; row < (int)(sizeof(rows) / sizeof(rows[0])); row++) {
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

static void TestClipTriangle(void) {
    const SohDioramaFrame frame = TestFrame();
    const struct {
        const char* name;
        int isRoom;
        SohVector3 points[3];
        SohDioramaClipResult result;
        float area;    // of what is drawn, when clipped
        float highest; // nothing drawn is above this, when clipped
    } rows[] = {
        { "an actor inside", 0, { { 0, 0, 0 }, { 10, 0, 0 }, { 0, 10, 0 } }, SOH_DIORAMA_UNCHANGED, 0, 0 },
        { "an actor in front of Link", 0, { { 0, 50, 100 }, { 10, 50, 100 }, { 0, 90, 100 } },
          SOH_DIORAMA_UNCHANGED, 0, 0 },
        { "an actor off the board", 0, { { 600, 0, 0 }, { 700, 0, 0 }, { 600, 10, 0 } }, SOH_DIORAMA_DROPPED, 0, 0 },
        { "an actor half off the edge", 0, { { 400, 0, 0 }, { 600, 0, 0 }, { 400, 100, 0 } }, SOH_DIORAMA_CLIPPED,
          7500, 100 },
        { "ground wider than the board", 1, { { -5000, 0, 5000 }, { 5000, 0, 5000 }, { 0, 0, -9000 } },
          SOH_DIORAMA_CLIPPED, 1000000, 0 },
        { "a wall behind Link", 1, { { -100, 0, -300 }, { 100, 0, -300 }, { 0, 400, -300 } }, SOH_DIORAMA_CLIPPED,
          40000, 400 },
        { "a wall in front of Link", 1, { { -100, 0, 300 }, { 100, 0, 300 }, { 0, 400, 300 } }, SOH_DIORAMA_CLIPPED,
          3519, 18 },
        { "a lintel in front of Link", 1, { { -100, 200, 300 }, { 100, 200, 300 }, { 0, 400, 300 } },
          SOH_DIORAMA_DROPPED, 0, 0 },
        { "a ceiling", 1, { { -100, 300, -300 }, { 100, 300, -300 }, { 0, 300, -100 } }, SOH_DIORAMA_DROPPED, 0, 0 },
        { "a ledge behind Link", 1, { { -100, 300, -100 }, { 100, 300, -100 }, { 0, 300, -300 } },
          SOH_DIORAMA_CLIPPED, 20000, 300 },
        { "a roof over the line of sight", 1, { { -100, 300, 200 }, { 100, 300, 200 }, { 0, 300, 100 } },
          SOH_DIORAMA_DROPPED, 0, 0 },
        { "a step below the line of sight", 1, { { -100, 100, 400 }, { 100, 100, 400 }, { 0, 100, 300 } },
          SOH_DIORAMA_CLIPPED, 10000, 100 },
    };
    for (int row = 0; row < (int)(sizeof(rows) / sizeof(rows[0])); row++) {
        float corners[3][SOH_DIORAMA_ATTRIBUTES], triangles[SOH_DIORAMA_MAX_TRIANGLES][3][SOH_DIORAMA_ATTRIBUTES];
        int count = 0;
        MakeCorners(rows[row].points, corners);
        SohDioramaClipResult result = SohDiorama_ClipTriangle(&frame, rows[row].isRoom, corners, triangles, &count);
        Expect(result == rows[row].result, rows[row].name, row);
        Expect(count <= SOH_DIORAMA_MAX_TRIANGLES, "ClipTriangle fits its buffer", row);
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
                Expect(corner[1] <= rows[row].highest + 0.1f, "ClipTriangle's height", row);
                Expect(Near(corner[9], corner[0] * 9 + corner[1] * 2 + corner[2] + 7, 0.1f + fabsf(corner[9]) * 1e-3f),
                       "ClipTriangle interpolates", row);
            }
        }
        Expect(Near(area, rows[row].area, rows[row].area * 0.01f + 1.0f), "ClipTriangle's area", row);
    }

    SohDioramaFrame whole = frame;
    whole.cutawayEnabled = 0;
    float corners[3][SOH_DIORAMA_ATTRIBUTES], triangles[SOH_DIORAMA_MAX_TRIANGLES][3][SOH_DIORAMA_ATTRIBUTES];
    int count = 0;
    const SohVector3 wall[3] = { { -100, 0, 300 }, { 100, 0, 300 }, { 0, 400, 300 } };
    MakeCorners(wall, corners);
    Expect(SohDiorama_ClipTriangle(&whole, 1, corners, triangles, &count) == SOH_DIORAMA_UNCHANGED,
           "the cutaway can be turned off", 0);
}

// --- The engine's side -------------------------------------------------------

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
    SohDiorama_DrawTriangle(0, 1, corners, triangles, &count);
    MakeCorners(pit, corners);
    SohDiorama_DrawTriangle(0, 1, corners, triangles, &count);
    SohDiorama_BeginPass();
    Expect(gSohDioramaArea.measured, "the area is measured", 0);
    Expect(Near(gSohDioramaArea.roomMin.x, -5000.0f, 1.0f) && Near(gSohDioramaArea.roomMin.z, -9000.0f, 1.0f),
           "the measured extent", 0);
    Expect(Near(gSohDioramaArea.floorHeight, 0.0f, 0.1f), "only the floor on the board counts", 0);
    Expect(SohDiorama_IsOnBoard(550, 0, 0) && !SohDiorama_IsOnBoard(900, 0, 0), "IsOnBoard", 0);
}

int main(void) {
    TestRoomFromGame();
    TestInitialPlacement();
    TestFollow();
    TestEyeMatrix();
    TestGrab();
    TestClipTriangle();
    TestMeasure();
    printf("diorama: %d checks, %d failures\n", sChecks, sFailures);
    return sFailures == 0 ? 0 : 1;
}
