/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/tests/TestRunner.h>
#include <tsre/tests/TerrainFileTestSuite.h>
#include <tsre/tests/QuadTreeRecoveryTestSuite.h>
#include <tsre/tests/ElevationUiTestSuite.h>
#include <tsre/tests/ActivityUiTestSuite.h>
#include <tsre/tests/ActivityRoundTripTestSuite.h>
#include <tsre/tests/ActivityEditTestSuite.h>
#include <tsre/tests/ActivityCheckTestSuite.h>
#include <tsre/tests/ActivityExportTestSuite.h>
#include <tsre/tests/SimulationTestSuite.h>
#include <tsre/tests/NewRouteTestSuite.h>
#include <tsre/tests/TrackCantTestSuite.h>
#include <tsre/tests/TrackShapeAnalysisTestSuite.h>
#include <tsre/tests/ServerTestSuite.h>
#include <tsre/tests/RouteSwitchTestSuite.h>
#include <tsre/tests/ExploreWindowTestSuite.h>
#include <tsre/tests/ExploreListsTestSuite.h>
#include <tsre/tests/ExploreStartTestSuite.h>
#include <tsre/tests/ExploreWaitTestSuite.h>
#include <tsre/tests/TrackMonitorTestSuite.h>
#include <tsre/tests/ContentPathTestSuite.h>
#include <tsre/tests/SFileComplexTestSuite.h>
#include <routeEditor/TerrainProfileSelector.h>
#include <QLabel>

#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QTextStream>
#include <QTemporaryDir>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <set>

#include <tsre/Game.h>
#include <QScopedValueRollback>
#include <tsre/fileFunctions/FileBuffer.h>
#include <tsre/math3d/Flex.h>
#include <tsre/math3d/GLMatrix.h>
#include <tsre/math3d/Vector2f.h>
#include <tsre/math3d/Vector3f.h>
#include <tsre/procedural/ComplexLine.h>
#include <tsre/procedural/ProceduralPath.h>
#include <tsre/procedural/ProceduralTrackPolicy.h>
#include <tsre/procedural/OrtsTrackProfile.h>
#include <tsre/procedural/OrtsTrackProfileRenderer.h>
#include <tsre/renderer/RenderItem.h>
#include <tsre/renderer/RenderQueue.h>
#include <tsre/ogl/OglObj.h>
#include <tsre/shape/MstsMaterials.h>
#include <tsre/shape/ObjFile.h>
#include <tsre/tdb/TDB.h>
#include <tsre/tdb/TRnode.h>
#include <tsre/tdb/TrackShape.h>
#include <tsre/tdb/TSection.h>
#include <tsre/tdb/TSectionDAT.h>
#include <tsre/tests/RouteLoadTestSuite.h>
#include <tsre/tests/WorldTileLoadingTestSuite.h>
#include <tsre/tests/WorldCellsTestSuite.h>
#include <tsre/tests/SelectionIdTestSuite.h>
#include <tsre/tests/ShapeMaterialsTestSuite.h>
#include <tsre/tests/ShapeLightsTestSuite.h>
#include <tsre/tests/ShapeEmittersTestSuite.h>
#include <tsre/tests/ShapeAxesTestSuite.h>
#include <tsre/tests/CarGangwaysTestSuite.h>
#include <tsre/tests/MeshStoreTestSuite.h>
#include <tsre/tests/EditorToolsTestSuite.h>
#include <tsre/tests/MapViewTestSuite.h>
#include <tsre/tests/EnvironmentMapTestSuite.h>
#include <tsre/tests/WaterTestSuite.h>
#include <tsre/tests/LocalLightsTestSuite.h>
#include <tsre/tests/TimeOfDayTestSuite.h>
#include <tsre/tests/SoundTestSuite.h>
#include <tsre/tests/WeatherTestSuite.h>
#include <tsre/tests/SkyTestSuite.h>
#include <tsre/tests/DxtCodecTestSuite.h>
#include <tsre/tests/Ktx2TestSuite.h>
#include <tsre/tests/TextureLoadBenchmark.h>
#include <tsre/tests/TextureResidencyTestSuite.h>
#include <tsre/tests/RhiShaderTestSuite.h>
#include <tsre/tests/GltfPbrTestSuite.h>
#include <tsre/tests/ConsistPreviewTestSuite.h>
#include <tsre/tests/RendererParityTestSuite.h>
#include <tsre/tests/PaintTexTestSuite.h>
#include <tsre/tests/SignalSelectionTestSuite.h>
#include <tsre/tests/SigCfgTestSuite.h>
#include <tsre/tests/VehicleFileTestSuite.h>
#include <tsre/tests/DrivingTestSuite.h>
#include <tsre/tests/TrainCompareSuite.h>
#include <tsre/tests/MaszynaBrakesTestSuite.h>
#include <tsre/tests/SteamTestSuite.h>
#include <tsre/tests/SteamHeatingTestSuite.h>
#include <tsre/tests/ExhaustParticlesTestSuite.h>
#include <tsre/tests/KeysTestSuite.h>
#include <tsre/tests/CabViewTestSuite.h>
#include <tsre/tests/VehicleLoadBench.h>
#include <tsre/tests/UnitsTestSuite.h>
#include <tsre/tests/UnitsContentTestSuite.h>
#include <tsre/tests/EngLightsTestSuite.h>
#include <tsre/tests/ShapeAnimationTestSuite.h>
#include <tsre/tests/CarAnimationTestSuite.h>
#include <tsre/tests/ScriptTestSuite.h>
#include <tsre/tests/RmlUiTestSuite.h>
#include <tsre/tests/DisplaysTestSuite.h>
#include <tsre/tests/DisplayRenderTestSuite.h>
#include <tsre/tests/Cab3DTestSuite.h>
#include <tsre/tests/NightTexturesTestSuite.h>
#include <tsre/tests/GltfLodTestSuite.h>
#include <tsre/tests/GltfQuantizationTestSuite.h>
#include <tsre/tests/GltfLoadBenchSuite.h>
#include <tsre/tests/ShapeCopiesTestSuite.h>
#include <tsre/tests/GltfSkinTestSuite.h>
#include <tsre/tests/HumansCrowdTestSuite.h>
#include <tsre/tests/CharacterBodyTestSuite.h>
#include <tsre/tests/WalkAreaTestSuite.h>
#include <tsre/tests/StationPeopleTestSuite.h>
#include <tsre/tests/SimulationBoardingTestSuite.h>
#include <tsre/tests/E3dFileTestSuite.h>
#include <tsre/tests/MaszynaFizTestSuite.h>
#include <tsre/tests/MaszynaCabTestSuite.h>
#include <tsre/tests/MaszynaSoundTestSuite.h>
#include <tsre/tests/ForestObjectsTestSuite.h>
#include <tsre/tests/EnvironmentWindowTestSuite.h>
#include <tsre/tests/ProceduralProfileBenchmark.h>
#include <tsre/tests/PeopleSteeringBenchmark.h>
#include <tsre/tests/TokenIdTestSuite.h>
#include <tsre/tests/SettingsTestSuite.h>
#include <tsre/tests/OsmDataTestSuite.h>
#include <tsre/tests/TdbLoadTestSuite.h>
#include <tsre/tests/TdbRoundTripTestSuite.h>
#include <tsre/tests/PathTestSuite.h>
#include <tsre/tests/TextureReadbackTestSuite.h>
#include <tsre/tests/ParserExponentTestSuite.h>
#include <tsre/tests/TdbOrderingTestSuite.h>
#include <tsre/tests/TdbEditingTestSuite.h>
#include <tsre/tests/TrackNodeDataTestSuite.h>
#include <tsre/tests/TerrainRawBenchmark.h>
#include <tsre/tests/TerrainBrushBenchmark.h>
#include <tsre/tests/TerrainBrushTestSuite.h>
#include <tsre/tests/TerrainNormalTestSuite.h>
#include <tsre/tests/TerrainMaterialTestSuite.h>
#include <tsre/tests/TransferMeshTestSuite.h>
#include <tsre/texture/Brush.h>
#include <tsre/world/TerrainActionRaster.h>
#include <tsre/world/Terrain.h>
#include <tsre/world/TFile.h>
#include <tsre/world/TerrainGridLayout.h>
#include <tsre/world/TerrainMeshBackend.h>
#include <tsre/tests/TerrainEdgeTestSuite.h>
#include <tsre/world/TerrainInfo.h>
#include <tsre/world/Trk.h>
#include <tsre/world/Ref.h>
#include <tsre/world/objects/DynTrackObj.h>

namespace {

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

static Vec2 add(Vec2 a, Vec2 b) {
    return {a.x + b.x, a.y + b.y};
}

static Vec2 sub(Vec2 a, Vec2 b) {
    return {a.x - b.x, a.y - b.y};
}

static Vec2 scale(Vec2 a, float s) {
    return {a.x * s, a.y * s};
}

static float dot(Vec2 a, Vec2 b) {
    return a.x * b.x + a.y * b.y;
}

static float length(Vec2 a) {
    return std::sqrt(dot(a, a));
}

static float wrapPi(float a) {
    a = std::fmod(a + (float)M_PI, 2.0f * (float)M_PI);
    if (a < 0.0f)
        a += 2.0f * (float)M_PI;
    return a - (float)M_PI;
}

// Local solver frame: +Y forward, +X right; heading is CCW from +Y (so +heading = left).
static Vec2 forwardLeft(float heading) {
    return {-std::sin(heading), std::cos(heading)};
}

static Vec2 rightLeft(float heading) {
    return {std::cos(heading), std::sin(heading)};
}

static Vec2 curveDispLeft(float angle, float radius) {
    float a = std::fabs(angle);
    if (a < 1e-6f || radius <= 0.0f)
        return {0.0f, 0.0f};
    int s = (angle >= 0.0f) ? 1 : -1;
    float dx = -((float)s) * radius * (1.0f - std::cos(a));
    float dy = radius * std::sin(a);
    return {dx, dy};
}

struct Pose2 {
    Vec2 pos;
    float heading = 0.0f; // + = left (CCW from +Y)
};

static void applyStraight(Pose2 &pose, float len) {
    if (len <= 0.0f)
        return;
    pose.pos = add(pose.pos, scale(forwardLeft(pose.heading), len));
}

static void applyCurve(Pose2 &pose, float angle, float radius) {
    if (std::fabs(angle) < 1e-6f || radius <= 0.0f)
        return;
    Vec2 local = curveDispLeft(angle, radius);
    pose.pos = add(pose.pos, add(scale(rightLeft(pose.heading), local.x), scale(forwardLeft(pose.heading), local.y)));
    pose.heading = wrapPi(pose.heading + angle);
}

static Pose2 simulateLocalLeft(const float *sections10Left) {
    Pose2 pose;
    pose.pos = {0.0f, 0.0f};
    pose.heading = 0.0f;
    applyStraight(pose, sections10Left[0]);
    applyCurve(pose, sections10Left[2], sections10Left[3]);
    applyStraight(pose, sections10Left[4]);
    applyCurve(pose, sections10Left[6], sections10Left[7]);
    applyStraight(pose, sections10Left[8]);
    return pose;
}

static float centerlineLength(const float *sections10Dyntrack) {
    float sum = 0.0f;
    // 0,4,8 are straights; 2,6 are curves (angle,radius).
    sum += std::max(0.0f, sections10Dyntrack[0]);
    sum += (sections10Dyntrack[3] > 0.0f) ? (std::fabs(sections10Dyntrack[2]) * sections10Dyntrack[3]) : 0.0f;
    sum += std::max(0.0f, sections10Dyntrack[4]);
    sum += (sections10Dyntrack[7] > 0.0f) ? (std::fabs(sections10Dyntrack[6]) * sections10Dyntrack[7]) : 0.0f;
    sum += std::max(0.0f, sections10Dyntrack[8]);
    return sum;
}

struct FlexCase {
    int id = -1;
    int x1 = 0;
    int z1 = 0;
    float p1[3] = {0};
    float q1[4] = {0};
    int x2 = 0;
    int z2 = 0;
    float p2[3] = {0};
    float q2[4] = {0};
    float preferredMinCurveRadius = 0.0f;
    bool preferNiceRadii = true;
    float minimumCurveRadius = 5.0f;
    bool expectedSuccess = false;
    bool hasExpectedSections = false;
    float expectedSections[10] = {0};
};

static QString suiteNameNormalized(QString s) {
    return s.trimmed().toLower();
}

static bool parseFloatArrayFixed(const QJsonValue &v, int count, float *out, QString &err) {
    if (!v.isArray()) {
        err = "expected array";
        return false;
    }
    const QJsonArray arr = v.toArray();
    if (arr.size() != count) {
        err = QString("expected array of size %1").arg(count);
        return false;
    }
    for (int i = 0; i < count; i++) {
        if (!arr[i].isDouble() && !arr[i].isNull()) {
            err = QString("expected number (or null) at index %1").arg(i);
            return false;
        }
        out[i] = (float)arr[i].toDouble(0.0);
    }
    return true;
}

static bool parseFlexCase(const QJsonObject &obj, FlexCase &out, QString &err) {
    if (obj.value("type").toString() != "flex_case") {
        err = "not a flex_case";
        return false;
    }

    out.id = obj.value("id").toInt(-1);
    out.x1 = obj.value("x1").toInt();
    out.z1 = obj.value("z1").toInt();
    out.x2 = obj.value("x2").toInt();
    out.z2 = obj.value("z2").toInt();

    if (!parseFloatArrayFixed(obj.value("p1"), 3, out.p1, err))
        return false;
    if (!parseFloatArrayFixed(obj.value("q1"), 4, out.q1, err))
        return false;
    if (!parseFloatArrayFixed(obj.value("p2"), 3, out.p2, err))
        return false;
    if (!parseFloatArrayFixed(obj.value("q2"), 4, out.q2, err))
        return false;

    out.preferredMinCurveRadius = (float)obj.value("preferredMinCurveRadius").toDouble(0.0);
    out.preferNiceRadii = obj.value("preferNiceRadii").toBool(true);
    out.minimumCurveRadius = (float)obj.value("minimumCurveRadius").toDouble(5.0);
    out.expectedSuccess = obj.value("success").toBool(false);

    const QJsonValue sectionsV = obj.value("sections");
    if (out.expectedSuccess) {
        if (!sectionsV.isArray()) {
            err = "expected sections array for success=true";
            return false;
        }
        if (!parseFloatArrayFixed(sectionsV, 10, out.expectedSections, err))
            return false;
        out.hasExpectedSections = true;
    }

    return true;
}

static bool nearlyEqual(float a, float b, float absTol = 1e-3f, float relTol = 1e-5f) {
    if (a == b)
        return true;
    if (!std::isfinite(a) || !std::isfinite(b))
        return false;
    float diff = std::fabs(a - b);
    if (diff <= absTol)
        return true;
    float scale = std::max(std::fabs(a), std::fabs(b));
    return diff <= relTol * scale;
}

struct FlexEndCheck {
    Vec2 expectedWorldEnd;
    Vec2 gotWorldEnd;
    float expectedYaw = 0.0f;
    float gotYaw = 0.0f;
    float posErr = 0.0f;
    float yawErr = 0.0f;
    float centerLen = 0.0f;
    float gotP2LocalX = 0.0f;
    float gotP2LocalZ = 0.0f;
};

static FlexEndCheck checkFlexEndPose(const FlexCase &c, const float *sectionsDyntrack10) {
    // Match `Flex::NewFlex(...)` 2D world mapping (XZ -> XY with Z flipped, plus tile offsets).
    Vec2 P0 = {c.p1[0], -c.p1[2]};
    Vec2 P1 = {
        c.p2[0] + 2048.0f * (float)(c.x2 - c.x1),
        -c.p2[2] - 2048.0f * (float)(c.z2 - c.z1),
    };

    float yaw0 = c.q1[1];
    float yaw1 = c.q2[1];

    // World basis vectors for yaw (+ = right, as in Flex.cpp visualization).
    Vec2 f0 = {std::sin(yaw0), std::cos(yaw0)};
    Vec2 r0 = {std::cos(yaw0), -std::sin(yaw0)};

    // Convert returned dyntrack sections (+curve = right) into our left-positive simulator.
    float simLeft[10];
    for (int i = 0; i < 10; i++)
        simLeft[i] = sectionsDyntrack10[i];
    simLeft[2] = -simLeft[2];
    simLeft[6] = -simLeft[6];

    Pose2 endLocal = simulateLocalLeft(simLeft);

    Vec2 endWorld = add(P0, add(scale(r0, endLocal.pos.x), scale(f0, endLocal.pos.y)));
    float yawEnd = wrapPi(yaw0 - endLocal.heading);

    FlexEndCheck out;
    out.expectedWorldEnd = P1;
    out.gotWorldEnd = endWorld;
    out.expectedYaw = yaw1;
    out.gotYaw = yawEnd;
    out.posErr = length(sub(endWorld, P1));
    out.yawErr = std::fabs(wrapPi(yawEnd - yaw1));
    out.centerLen = centerlineLength(sectionsDyntrack10);

    // Convert back into target tile-local coordinates (for more readable debug output).
    out.gotP2LocalX = endWorld.x - 2048.0f * (float)(c.x2 - c.x1);
    out.gotP2LocalZ = -(endWorld.y + 2048.0f * (float)(c.z2 - c.z1));
    return out;
}

static int runFlexSuite(QString casesFile, bool verbose) {
    const bool explicitCasesFile = !casesFile.trimmed().isEmpty();
    if (!explicitCasesFile)
        casesFile = "features/tests/cases/flex.jsonl";

    if (!explicitCasesFile && !QFile::exists(casesFile)) {
        qInfo() << "[tests:flex] SKIP: no captured baseline:" << casesFile;
        return 0;
    }

    QFile f(casesFile);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        qWarning() << "[tests:flex] cannot open cases file:" << casesFile;
        return 2;
    }

    QTextStream in(&f);
    int lineNo = 0;
    int casesFound = 0;
    int passed = 0;
    int failed = 0;
    float maxPosErr = 0.0f;
    float maxYawErr = 0.0f;

    while (!in.atEnd()) {
        const QString rawLine = in.readLine();
        lineNo++;

        const QString line = rawLine.trimmed();
        if (line.isEmpty())
            continue;
        if (line.startsWith("#"))
            continue;

        QJsonParseError jerr;
        const QJsonDocument doc = QJsonDocument::fromJson(line.toUtf8(), &jerr);
        if (jerr.error != QJsonParseError::NoError || !doc.isObject()) {
            if (verbose)
                qWarning() << "[tests:flex] invalid JSON at" << casesFile << ":" << lineNo << "-" << jerr.errorString();
            continue;
        }

        const QJsonObject obj = doc.object();
        if (obj.value("type").toString() != "flex_case")
            continue; // ignore flex_candidate, session markers, etc.

        FlexCase c;
        QString perr;
        if (!parseFlexCase(obj, c, perr)) {
            qWarning() << "[tests:flex] bad flex_case at" << casesFile << ":" << lineNo << "-" << perr;
            failed++;
            continue;
        }
        casesFound++;

        float got[10] = {0};
        const bool ok = Flex::NewFlex(
                c.x1, c.z1, c.p1, c.q1,
                c.x2, c.z2, c.p2, c.q2,
                got,
                c.preferredMinCurveRadius,
                c.preferNiceRadii,
                c.minimumCurveRadius);
        bool caseOk = (ok == c.expectedSuccess);

        // If we succeeded, verify that the produced section path actually ends at p2 (and matches q2 heading).
        FlexEndCheck endCheck;
        if (caseOk && ok) {
            endCheck = checkFlexEndPose(c, got);
            maxPosErr = std::max(maxPosErr, endCheck.posErr);
            maxYawErr = std::max(maxYawErr, endCheck.yawErr);

            const float posTol = 0.2f;   // meters
            const float yawTol = 0.02f;  // radians (~1.15 deg)
            if (!(endCheck.posErr < posTol && endCheck.yawErr < yawTol))
                caseOk = false;
        }

        if (caseOk) {
            passed++;
            if (verbose && ok) {
                qInfo() << "[tests:flex] PASS id=" << c.id << "line=" << lineNo
                        << "posErr=" << endCheck.posErr
                        << "yawErrDeg=" << (endCheck.yawErr * 180.0f / (float)M_PI)
                        << "len=" << endCheck.centerLen;
            } else if (verbose) {
                qInfo() << "[tests:flex] PASS id=" << c.id << "line=" << lineNo;
            }
        } else {
            failed++;
            qWarning() << "[tests:flex] FAIL id=" << c.id << "line=" << lineNo << "expectedSuccess=" << c.expectedSuccess << "gotSuccess=" << ok;
            if (ok) {
                endCheck = checkFlexEndPose(c, got);
                qWarning() << "[tests:flex] end posErr=" << endCheck.posErr
                           << "yawErrDeg=" << (endCheck.yawErr * 180.0f / (float)M_PI)
                           << "len=" << endCheck.centerLen;
                if (verbose) {
                    qInfo() << "[tests:flex] expected p2:" << c.p2[0] << c.p2[1] << c.p2[2]
                            << "tile:" << c.x2 << c.z2;
                    qInfo() << "[tests:flex] got p2:" << endCheck.gotP2LocalX << c.p2[1] << endCheck.gotP2LocalZ
                            << "tile:" << c.x2 << c.z2;
                }
            }

            // Keep the old "sections diff" as a debugging aid, but do not use it as the primary pass/fail.
            if (verbose && ok && c.expectedSuccess && c.hasExpectedSections) {
                QString diffs;
                for (int i = 0; i < 10; i++) {
                    if (!nearlyEqual(got[i], c.expectedSections[i])) {
                        diffs += QString(" [%1 exp=%2 got=%3]").arg(i).arg(c.expectedSections[i], 0, 'g', 8).arg(got[i], 0, 'g', 8);
                    }
                }
                if (!diffs.isEmpty())
                    qInfo().noquote() << "[tests:flex] sections diffs:" << diffs;
            }
        }
    }

    qInfo() << "[tests:flex] cases=" << casesFound << "passed=" << passed << "failed=" << failed
            << "maxPosErr=" << maxPosErr
            << "maxYawErrDeg=" << (maxYawErr * 180.0f / (float)M_PI);
    if (casesFound == 0) {
        qWarning() << "[tests:flex] no flex_case records found in:" << casesFile;
        return 2;
    }
    return (failed == 0) ? 0 : 1;
}

static int runFlexPointSuite(bool verbose) {
    struct PointCase {
        const char *name;
        int x1;
        int z1;
        float p1[3];
        float yaw;
        int x2;
        int z2;
        float p2[3];
        bool expectedSuccess;
        int expectedKind; // 0 = empty, 1 = straight, 2 = curve
        bool trimmed;
    };

    const PointCase cases[] = {
        {"zero", 0, 0, {0, 0, 0}, 0, 0, 0, {0, 0, 0}, true, 0, false},
        {"straight", 0, 0, {0, 0, 0}, 0, 0, 0, {0, 0, -100}, true, 1, false},
        {"near-axis-straight", 0, 0, {0, 0, 0}, 0, 0, 0, {0.04f, 0, -100}, true, 1, false},
        {"outside-straight-tolerance", 0, 0, {0, 0, 0}, 0, 0, 0, {0.06f, 0, -100}, true, 2, false},
        {"shallow-right", 0, 0, {0, 0, 0}, 0, 0, 0,
            {10000.0f * (1.0f - std::cos(0.005f)), 0, -10000.0f * std::sin(0.005f)}, true, 2, false},
        {"shallow-left", 0, 0, {0, 0, 0}, 0, 0, 0,
            {-10000.0f * (1.0f - std::cos(0.005f)), 0, -10000.0f * std::sin(0.005f)}, true, 2, false},
        {"right-quarter", 0, 0, {0, 0, 0}, 0, 0, 0, {20, 0, -20}, true, 2, false},
        {"left-quarter", 0, 0, {0, 0, 0}, 0, 0, 0, {-20, 0, -20}, true, 2, false},
        {"semicircle", 0, 0, {0, 0, 0}, 0, 0, 0, {40, 0, 0}, true, 2, false},
        {"behind", 0, 0, {0, 0, 0}, 0, 0, 0, {0, 0, 20}, false, 0, false},
        {"too-tight", 0, 0, {0, 0, 0}, 0, 0, 0, {10, 0, 0}, false, 0, false},
        {"rotated-straight", 0, 0, {0, 0, 0}, (float)M_PI / 2.0f, 0, 0, {100, 0, 0}, true, 1, false},
        {"tile-boundary", 0, 0, {1000, 0, 0}, (float)M_PI / 2.0f, 1, 0, {-1000, 0, 0}, true, 1, false},
        {"trimmed-straight", 0, 0, {0, 0, 0}, 0, 0, -1, {0, 0, -952}, true, 1, true},
    };

    int failed = 0;
    int passed = 0;
    for (const PointCase &c : cases) {
        float got[10] = {0};
        float p1[3] = {c.p1[0], c.p1[1], c.p1[2]};
        float p2[3] = {c.p2[0], c.p2[1], c.p2[2]};
        const bool ok = Flex::NewFlexToPoint(c.x1, c.z1, p1, c.yaw, c.x2, c.z2, p2, got);
        bool caseOk = (ok == c.expectedSuccess);

        if (caseOk && ok) {
            const bool hasStraight = got[0] > 0.01f || got[4] > 0.01f || got[8] > 0.01f;
            const bool hasCurve = (std::fabs(got[2]) > 1e-6f && got[3] > 0.1f)
                    || (std::fabs(got[6]) > 1e-6f && got[7] > 0.1f);
            if (c.expectedKind == 0)
                caseOk = !hasStraight && !hasCurve;
            else if (c.expectedKind == 1)
                caseOk = hasStraight && !hasCurve;
            else if (c.expectedKind == 2)
                caseOk = hasCurve && !hasStraight;

            if (caseOk && !c.trimmed) {
                FlexCase poseCase;
                poseCase.x1 = c.x1;
                poseCase.z1 = c.z1;
                poseCase.x2 = c.x2;
                poseCase.z2 = c.z2;
                std::copy(c.p1, c.p1 + 3, poseCase.p1);
                std::copy(c.p2, c.p2 + 3, poseCase.p2);
                poseCase.q1[1] = c.yaw;
                const FlexEndCheck check = checkFlexEndPose(poseCase, got);
                caseOk = check.posErr < 0.1f;
                if (verbose)
                    qInfo() << "[tests:flex-point]" << c.name << "posErr=" << check.posErr;

                float startQ[4] = {
                    0.0f,
                    std::sin(-c.yaw * 0.5f),
                    0.0f,
                    std::cos(-c.yaw * 0.5f)
                };
                int endTileX = 0;
                int endTileZ = 0;
                float endPosition[3] = {0, 0, 0};
                float endQ[4] = {0, 0, 0, 1};
                caseOk = Flex::DyntrackEndpoint(
                        c.x1,
                        c.z1,
                        c.p1,
                        startQ,
                        got,
                        endTileX,
                        endTileZ,
                        endPosition,
                        endQ);
                if(caseOk) {
                    const float dx = endTileX * 2048.0f + endPosition[0]
                            - (c.x2 * 2048.0f + c.p2[0]);
                    const float dz = endTileZ * 2048.0f + endPosition[2]
                            - (c.z2 * 2048.0f + c.p2[2]);
                    const float endpointError = std::sqrt(dx * dx + dz * dz);
                    const float expectedEndYaw = wrapPi(c.yaw + got[2] + got[6]);
                    const float endpointYaw = Flex::TdbYawFromTrackQuaternion(endQ);
                    caseOk = endpointError < 0.1f
                            && std::fabs(wrapPi(endpointYaw - expectedEndYaw)) < 1e-4f;
                    if(verbose)
                        qInfo() << "[tests:flex-point]" << c.name
                                << "chainPosErr=" << endpointError
                                << "chainYawErr="
                                << std::fabs(wrapPi(endpointYaw - expectedEndYaw));
                }
            }

            if (caseOk && c.trimmed)
                caseOk = nearlyEqual(centerlineLength(got), 2048.0f, 0.1f);

            if (caseOk && hasCurve)
                caseOk = std::fabs(got[2]) <= (float)M_PI + 1e-4f
                        && std::fabs(got[6]) <= (float)M_PI + 1e-4f;
        }

        if (caseOk) {
            passed++;
        } else {
            failed++;
            qWarning() << "[tests:flex-point] failed:" << c.name
                       << "expectedSuccess=" << c.expectedSuccess
                       << "actualSuccess=" << ok;
        }
    }

    struct YawCase {
        const char *name;
        float objectYaw;
    };
    const YawCase yawCases[] = {
        {"yaw-zero", 0.0f},
        {"yaw-right", (float)M_PI / 2.0f},
        {"yaw-left", -(float)M_PI / 2.0f},
        {"yaw-reverse", (float)M_PI},
    };
    for (const YawCase &c : yawCases) {
        float q[4] = {
            0.0f,
            std::sin(c.objectYaw * 0.5f),
            0.0f,
            std::cos(c.objectYaw * 0.5f)
        };
        const float gotYaw = Flex::TdbYawFromTrackQuaternion(q);
        const bool caseOk = std::fabs(wrapPi(gotYaw + c.objectYaw)) < 1e-4f;
        if (caseOk) {
            passed++;
        } else {
            failed++;
            qWarning() << "[tests:flex-point] failed:" << c.name
                       << "objectYaw=" << c.objectYaw << "tdbYaw=" << gotYaw;
        }
    }

    int guardCaseCount = 0;
    {
        guardCaseCount++;
        float p1[3] = {0, 0, 0};
        float p2[3] = {0, 0, -10};
        p2[0] = std::numeric_limits<float>::quiet_NaN();
        float sections[10];
        std::fill(sections, sections + 10, 123.0f);
        const bool rejected = !Flex::NewFlexToPoint(
                0, 0, p1, 0, 0, 0, p2, sections);
        bool cleared = true;
        for(float value : sections)
            cleared = cleared && value == 0.0f;
        if(rejected && cleared)
            passed++;
        else {
            failed++;
            qWarning() << "[tests:flex-point] failed: non-finite point guard";
        }
    }
    {
        guardCaseCount++;
        float p[3] = {0, 0, 0};
        float q[4] = {0, 0, 0, 1};
        float sections[10] = {0};
        sections[0] = std::numeric_limits<float>::quiet_NaN();
        int endTileX = 0;
        int endTileZ = 0;
        float endPosition[3] = {0, 0, 0};
        float endQ[4] = {0, 0, 0, 1};
        if(!Flex::DyntrackEndpoint(
                0, 0, p, q, sections,
                endTileX, endTileZ, endPosition, endQ))
            passed++;
        else {
            failed++;
            qWarning() << "[tests:flex-point] failed: non-finite endpoint guard";
        }
    }

    struct OffsetPoseCase {
        const char *name;
        int sourceTileX;
        int sourceTileZ;
        float sourcePosition[3];
        float tdbYaw;
        float rightOffset;
        int expectedTileX;
        int expectedTileZ;
        float expectedPosition[3];
    };
    const OffsetPoseCase offsetCases[] = {
        {"offset-identity", 5, -2, {10, 3, -20}, 0, 4,
            5, -2, {14, 3, -20}},
        {"offset-heading-positive-x", 0, 0, {0, 7, 0},
            (float)M_PI / 2.0f, 4,
            0, 0, {0, 7, 4}},
        {"offset-heading-negative-x", 0, 0, {0, 7, 0},
            -(float)M_PI / 2.0f, 4,
            0, 0, {0, 7, -4}},
        {"offset-heading-positive-z", 0, 0, {0, 7, 0},
            (float)M_PI, 4,
            0, 0, {-4, 7, 0}},
        {"offset-positive-tile-crossing", 0, 0, {1023, 0, 0}, 0, 4,
            1, 0, {-1021, 0, 0}},
        {"offset-negative-tile-crossing", 0, 0, {-1023, 0, 0}, 0, -4,
            -1, 0, {1021, 0, 0}},
        {"offset-large-negative-tiles", -5306, -14961,
            {-313.659821f, 0.983149f, -91.258560f}, 0, -4,
            -5306, -14961,
            {-317.659821f, 0.983149f, -91.258560f}},
    };
    for(const OffsetPoseCase &c : offsetCases) {
        const float objectYaw = -c.tdbYaw;
        const float pitch = 7.0f * (float)M_PI / 180.0f;
        const float sx = std::sin(pitch * 0.5f);
        const float cx = std::cos(pitch * 0.5f);
        const float sy = std::sin(objectYaw * 0.5f);
        const float cy = std::cos(objectYaw * 0.5f);
        float sourceQ[4] = {
            cy * sx,
            sy * cx,
            -sy * sx,
            cy * cx
        };
        int targetTileX = 0;
        int targetTileZ = 0;
        float targetPosition[3] = {0, 0, 0};
        float targetQ[4] = {0, 0, 0, 1};
        const bool ok = Flex::OffsetWorldPose(
                c.sourceTileX,
                c.sourceTileZ,
                c.sourcePosition,
                sourceQ,
                c.rightOffset,
                targetTileX,
                targetTileZ,
                targetPosition,
                targetQ);
        bool caseOk = ok
                && targetTileX == c.expectedTileX
                && targetTileZ == c.expectedTileZ;
        for(int i = 0; i < 3; i++)
            caseOk = caseOk
                    && nearlyEqual(targetPosition[i], c.expectedPosition[i], 1e-4f);
        for(int i = 0; i < 4; i++)
            caseOk = caseOk && nearlyEqual(targetQ[i], sourceQ[i], 1e-6f);
        if(caseOk) {
            passed++;
        } else {
            failed++;
            qWarning() << "[tests:flex-point] failed:" << c.name
                    << "tile=" << targetTileX << targetTileZ
                    << "position=" << targetPosition[0]
                    << targetPosition[1] << targetPosition[2];
        }
    }

    int endpointOrientationCaseCount = 0;
    {
        endpointOrientationCaseCount++;
        float startPosition[3] = {1000, 5, -1000};
        const float pitch = 5.0f * (float)M_PI / 180.0f;
        const float objectYaw = 35.0f * (float)M_PI / 180.0f;
        const float sx = std::sin(pitch * 0.5f);
        const float cx = std::cos(pitch * 0.5f);
        const float sy = std::sin(objectYaw * 0.5f);
        const float cy = std::cos(objectYaw * 0.5f);
        float startQ[4] = {
            cy * sx, sy * cx, -sy * sx, cy * cx
        };
        float sections[10] = {
            10, 0,
            (float)M_PI / 2.0f, 20,
            5, 0,
            -(float)M_PI / 4.0f, 30,
            8, 0
        };
        int mainEndTileX = 0;
        int mainEndTileZ = 0;
        float mainEndPosition[3] = {0, 0, 0};
        float mainEndQ[4] = {0, 0, 0, 1};
        bool caseOk = Flex::DyntrackEndpoint(
                0, 0, startPosition, startQ, sections,
                mainEndTileX, mainEndTileZ, mainEndPosition, mainEndQ);
        const float expectedEndTdbYaw = wrapPi(
                -objectYaw + sections[2] + sections[6]);
        const float actualEndTdbYaw =
                Flex::TdbYawFromTrackQuaternion(mainEndQ);
        float endForward[3] = {0, 0, 1};
        Vec3::transformQuat(endForward, endForward, mainEndQ);
        const float actualPitch = std::atan2(
                -endForward[1],
                std::sqrt(endForward[0] * endForward[0]
                    + endForward[2] * endForward[2]));
        caseOk = caseOk
                && std::fabs(wrapPi(actualEndTdbYaw - expectedEndTdbYaw)) < 1e-5f
                && std::fabs(actualPitch - pitch) < 1e-5f;
        if(caseOk) {
            passed++;
        } else {
            failed++;
            qWarning() << "[tests:flex-point] failed: pitched endpoint orientation"
                    << "expectedYaw=" << expectedEndTdbYaw
                    << "actualYaw=" << actualEndTdbYaw
                    << "expectedPitch=" << pitch
                    << "actualPitch=" << actualPitch;
        }
    }
    {
        endpointOrientationCaseCount++;
        float startPosition[3] = {
            -313.659821f, 0.983149f, -91.258560f
        };
        float startQ[4] = {0, 0, 0, 1};
        float sections[10] = {10, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        int endTileX = 0;
        int endTileZ = 0;
        float endPosition[3] = {0, 0, 0};
        float endQ[4] = {0, 0, 0, 1};
        const bool caseOk = Flex::DyntrackEndpoint(
                -5306, -14961,
                startPosition, startQ, sections,
                endTileX, endTileZ, endPosition, endQ)
                && endTileX == -5306
                && endTileZ == -14961
                && nearlyEqual(endPosition[0], startPosition[0], 1e-4f)
                && nearlyEqual(
                    endPosition[2], startPosition[2] - 10.0f, 1e-4f);
        if(caseOk) {
            passed++;
        } else {
            failed++;
            qWarning() << "[tests:flex-point] failed: large-tile endpoint precision"
                    << "tile=" << endTileX << endTileZ
                    << "position=" << endPosition[0] << endPosition[2];
        }
    }

    int parallelCaseCount = 0;
    {
        float mainSections[10] = {
            0, 0, (float)M_PI / 2.0f, 20, 0, 0, 0, 0, 0, 0
        };
        const float startYaws[] = {0.0f, (float)M_PI / 2.0f};
        const float offsets[] = {-4.0f, 4.0f};
        for(float startYaw : startYaws) {
            const float objectYaw = -startYaw;
            float startQ[4] = {
                0,
                std::sin(objectYaw * 0.5f),
                0,
                std::cos(objectYaw * 0.5f)
            };
            float mainStartPosition[3] = {100, 5, -200};
            int mainEndTileX = 0;
            int mainEndTileZ = 0;
            float mainEndPosition[3] = {0, 0, 0};
            float mainEndQ[4] = {0, 0, 0, 1};
            const bool mainOk = Flex::DyntrackEndpoint(
                    0, 0, mainStartPosition, startQ, mainSections,
                    mainEndTileX, mainEndTileZ,
                    mainEndPosition, mainEndQ);

            for(float offset : offsets) {
                parallelCaseCount++;
                int sideStartTileX = 0;
                int sideStartTileZ = 0;
                float sideStartPosition[3] = {0, 0, 0};
                float sideStartQ[4] = {0, 0, 0, 1};
                int targetEndTileX = 0;
                int targetEndTileZ = 0;
                float targetEndPosition[3] = {0, 0, 0};
                float targetEndQ[4] = {0, 0, 0, 1};
                float sideSections[10] = {0};
                bool caseOk = mainOk
                        && Flex::OffsetWorldPose(
                            0, 0, mainStartPosition, startQ, offset,
                            sideStartTileX, sideStartTileZ,
                            sideStartPosition, sideStartQ)
                        && Flex::OffsetWorldPose(
                            mainEndTileX, mainEndTileZ,
                            mainEndPosition, mainEndQ, offset,
                            targetEndTileX, targetEndTileZ,
                            targetEndPosition, targetEndQ)
                        && Flex::ParallelDyntrackSections(
                            mainSections, offset, sideSections);

                int sideEndTileX = 0;
                int sideEndTileZ = 0;
                float sideEndPosition[3] = {0, 0, 0};
                float sideEndQ[4] = {0, 0, 0, 1};
                caseOk = caseOk && Flex::DyntrackEndpoint(
                        sideStartTileX, sideStartTileZ,
                        sideStartPosition, sideStartQ, sideSections,
                        sideEndTileX, sideEndTileZ,
                        sideEndPosition, sideEndQ);
                if(caseOk) {
                    const float dx = (sideEndTileX - targetEndTileX) * 2048.0f
                            + sideEndPosition[0] - targetEndPosition[0];
                    const float dz = (sideEndTileZ - targetEndTileZ) * 2048.0f
                            + sideEndPosition[2] - targetEndPosition[2];
                    caseOk = std::sqrt(dx * dx + dz * dz) < 0.001f
                            && nearlyEqual(
                                sideStartPosition[2] - mainStartPosition[2],
                                offset * std::sin(startYaw),
                                1e-4f);
                }
                if(caseOk) {
                    passed++;
                } else {
                    failed++;
                    qWarning() << "[tests:flex-point] failed: parallel axis case"
                            << "startYaw=" << startYaw
                            << "offset=" << offset;
                }
            }
        }
    }
    {
        // Parallel curves must choose their pitch from their own local
        // forward depth. Using the horizontal endpoint chord leaves inner
        // and outer tracks at different heights.
        float mainSections[10] = {
            0, 0, (float)M_PI / 3.0f, 100, 0, 0, 0, 0, 0, 0
        };
        constexpr int startTileX = -5306;
        constexpr int startTileZ = -14961;
        constexpr float startYaw = 0.7f;
        constexpr float mainGrade = 100.0f;
        float mainStartPosition[3] = {1019.0f, 12.0f, -1018.0f};
        float mainStartQ[4] = {0, 0, 0, 1};
        Quat::rotateY(mainStartQ, mainStartQ, -startYaw);
        Quat::rotateX(mainStartQ, mainStartQ,
                std::asin(mainGrade / 1000.0f));
        int mainEndTileX = 0;
        int mainEndTileZ = 0;
        float mainEndPosition[3] = {0, 0, 0};
        float mainEndQ[4] = {0, 0, 0, 1};
        const bool mainOk = Flex::DyntrackEndpoint(
                startTileX, startTileZ,
                mainStartPosition, mainStartQ, mainSections,
                mainEndTileX, mainEndTileZ,
                mainEndPosition, mainEndQ);

        const float offsets[] = {-4.0f, 4.0f};
        for(float offset : offsets) {
            parallelCaseCount++;
            int sideStartTileX = 0;
            int sideStartTileZ = 0;
            float sideStartPosition[3] = {0, 0, 0};
            float sideStartQ[4] = {0, 0, 0, 1};
            int targetEndTileX = 0;
            int targetEndTileZ = 0;
            float targetEndPosition[3] = {0, 0, 0};
            float targetEndQ[4] = {0, 0, 0, 1};
            float sideSections[10] = {0};
            float sideGrade = 0.0f;
            bool caseOk = mainOk
                    && Flex::OffsetWorldPose(
                        startTileX, startTileZ,
                        mainStartPosition, mainStartQ, offset,
                        sideStartTileX, sideStartTileZ,
                        sideStartPosition, sideStartQ)
                    && Flex::OffsetWorldPose(
                        mainEndTileX, mainEndTileZ,
                        mainEndPosition, mainEndQ, offset,
                        targetEndTileX, targetEndTileZ,
                        targetEndPosition, targetEndQ)
                    && Flex::ParallelDyntrackSections(
                        mainSections, offset, sideSections)
                    && Flex::RigidElevationForEndpointHeight(
                        sideSections,
                        targetEndPosition[1] - sideStartPosition[1],
                        sideGrade);

            float solvedSideQ[4] = {0, 0, 0, 1};
            if(caseOk) {
                Quat::rotateY(solvedSideQ, solvedSideQ, -startYaw);
                Quat::rotateX(solvedSideQ, solvedSideQ,
                        std::asin(sideGrade / 1000.0f));
            }
            int sideEndTileX = 0;
            int sideEndTileZ = 0;
            float sideEndPosition[3] = {0, 0, 0};
            float sideEndQ[4] = {0, 0, 0, 1};
            caseOk = caseOk && Flex::DyntrackEndpoint(
                    sideStartTileX, sideStartTileZ,
                    sideStartPosition, solvedSideQ, sideSections,
                    sideEndTileX, sideEndTileZ,
                    sideEndPosition, sideEndQ);
            if(caseOk) {
                const double dx = (sideEndTileX - targetEndTileX) * 2048.0
                        + (double)sideEndPosition[0]
                        - (double)targetEndPosition[0];
                const double dz = (sideEndTileZ - targetEndTileZ) * 2048.0
                        + (double)sideEndPosition[2]
                        - (double)targetEndPosition[2];
                caseOk = nearlyEqual(
                            sideEndPosition[1], targetEndPosition[1], 1e-4f)
                        && std::hypot(dx, dz) < 0.03
                        && ((offset > 0.0f && sideGrade > mainGrade)
                            || (offset < 0.0f && sideGrade < mainGrade));
            }
            if(caseOk) {
                passed++;
            } else {
                failed++;
                qWarning() << "[tests:flex-point] failed: elevated parallel endpoint"
                        << "offset=" << offset
                        << "grade=" << sideGrade
                        << "expectedY=" << targetEndPosition[1]
                        << "actualY=" << sideEndPosition[1];
            }
        }
    }

    int exactRadiusCaseCount = 0;
    {
        exactRadiusCaseCount++;
        const float expectedRadius = 10000.0f;
        const float turn = 0.005f;
        float p1[3] = {0, 0, 0};
        float p2[3] = {
            expectedRadius * (1.0f - std::cos(turn)),
            0,
            -expectedRadius * std::sin(turn)
        };
        float q1[4] = {0, 0, 0, 1};
        float q2[4] = {0, turn, 0, 1};
        float sections[10] = {0};
        const bool solved = Flex::NewFlex(
                0, 0, p1, q1,
                0, 0, p2, q2,
                sections, 0.0f, false);
        const bool caseOk = solved
                && nearlyEqual(sections[2], turn, 1e-5f)
                && nearlyEqual(sections[3], expectedRadius, 0.5f);
        if(caseOk) {
            passed++;
        } else {
            failed++;
            qWarning() << "[tests:flex-point] failed: shallow snapped radius"
                    << "solved=" << solved
                    << "sections=" << sections[0] << sections[2]
                    << sections[3] << sections[4]
                    << sections[6] << sections[7] << sections[8];
        }
    }
    {
        exactRadiusCaseCount++;
        const float expectedRadius = 333.0f;
        const float turn = 0.6f;
        float p1[3] = {0, 0, 0};
        float p2[3] = {
            expectedRadius * (1.0f - std::cos(turn)),
            0,
            -expectedRadius * std::sin(turn)
        };
        float q1[4] = {0, 0, 0, 1};
        float q2[4] = {0, turn, 0, 1};
        float sections[10] = {0};
        const bool solved = Flex::NewFlex(
                0, 0, p1, q1,
                0, 0, p2, q2,
                sections, 0.0f, false);
        const bool caseOk = solved
                && std::fabs(sections[0]) < 0.01f
                && std::fabs(sections[4]) < 0.01f
                && std::fabs(sections[8]) < 0.01f
                && nearlyEqual(sections[2], turn, 1e-4f)
                && nearlyEqual(sections[3], expectedRadius, 0.01f)
                && std::fabs(sections[6]) < 0.01f;
        if(caseOk) {
            passed++;
        } else {
            failed++;
            qWarning() << "[tests:flex-point] failed: exact snapped radius"
                    << "solved=" << solved
                    << "sections=" << sections[0] << sections[2]
                    << sections[3] << sections[4]
                    << sections[6] << sections[7] << sections[8];
        }
    }
    {
        exactRadiusCaseCount++;
        const float expectedRadius = 333.0f;
        const float turn = 0.6f;
        const float endStraight = 3.0f;
        float p1[3] = {0, 0, 0};
        float p2[3] = {
            expectedRadius * (1.0f - std::cos(turn))
                    + endStraight * std::sin(turn),
            0,
            -(expectedRadius * std::sin(turn)
                    + endStraight * std::cos(turn))
        };
        float q1[4] = {0, 0, 0, 1};
        float q2[4] = {0, turn, 0, 1};
        float sections[10] = {0};
        const bool solved = Flex::NewFlex(
                0, 0, p1, q1,
                0, 0, p2, q2,
                sections, 0.0f, false);
        const bool caseOk = solved
                && std::fabs(sections[0]) < 0.01f
                && nearlyEqual(sections[2], turn, 0.001f)
                && nearlyEqual(sections[3], expectedRadius, 0.05f)
                && nearlyEqual(sections[4], endStraight, 0.3f)
                && std::fabs(sections[6]) < 0.01f
                && std::fabs(sections[8]) < 0.01f;
        if(caseOk) {
            passed++;
        } else {
            failed++;
            qWarning() << "[tests:flex-point] failed: exact snapped L+C+L boundary radius"
                    << "solved=" << solved
                    << "sections=" << sections[0] << sections[2]
                    << sections[3] << sections[4]
                    << sections[6] << sections[7] << sections[8];
        }
    }
    {
        guardCaseCount++;
        const float roadRadius = 6.0f;
        float p1[3] = {0, 0, 0};
        float p2[3] = {roadRadius, 0, -roadRadius};
        float defaultSections[10] = {0};
        float roadSections[10] = {0};
        const bool defaultRejected = !Flex::NewFlexToPoint(
                0, 0, p1, 0.0f,
                0, 0, p2, defaultSections,
                15.0f);
        const bool roadSolved = Flex::NewFlexToPoint(
                0, 0, p1, 0.0f,
                0, 0, p2, roadSections,
                roadRadius);
        const bool caseOk = defaultRejected
                && roadSolved
                && nearlyEqual(roadSections[3], roadRadius, 0.001f);
        if(caseOk)
            passed++;
        else {
            failed++;
            qWarning() << "[tests:flex-point] failed: road free-point minimum radius"
                    << "defaultRejected=" << defaultRejected
                    << "roadSolved=" << roadSolved
                    << "radius=" << roadSections[3];
        }
    }
    {
        guardCaseCount++;
        const float roadRadius = 6.0f;
        const float turn = 0.6f;
        float p1[3] = {0, 0, 0};
        float p2[3] = {
            roadRadius * (1.0f - std::cos(turn)),
            0,
            -roadRadius * std::sin(turn)
        };
        float q1[4] = {0, 0, 0, 1};
        float q2[4] = {0, turn, 0, 1};
        float roadSections[10] = {0};
        float strictSections[10] = {0};
        const bool roadSolved = Flex::NewFlex(
                0, 0, p1, q1,
                0, 0, p2, q2,
                roadSections, 0.0f, false, roadRadius);
        const bool strictSolved = Flex::NewFlex(
                0, 0, p1, q1,
                0, 0, p2, q2,
                strictSections, 0.0f, false, 7.0f);
        bool strictFloorRespected = true;
        if(strictSolved) {
            for(int section = 1; section < 5; section += 2) {
                const int angleIndex = section * 2;
                const int radiusIndex = angleIndex + 1;
                if(std::fabs(strictSections[angleIndex]) > 1e-6f
                        && strictSections[radiusIndex] < 7.0f - 0.001f)
                    strictFloorRespected = false;
            }
        }
        const bool caseOk = roadSolved
                && nearlyEqual(roadSections[3], roadRadius, 0.01f)
                && strictFloorRespected;
        if(caseOk)
            passed++;
        else {
            failed++;
            qWarning() << "[tests:flex-point] failed: snapped hard minimum radius"
                    << "roadSolved=" << roadSolved
                    << "roadRadius=" << roadSections[3]
                    << "strictSolved=" << strictSolved
                    << "strictFloorRespected=" << strictFloorRespected;
        }
    }
    {
        guardCaseCount++;
        float p1[3] = {0, 0, 0};
        float p2[3] = {0.17f, 0, -100.0f};
        float sections[10] = {0};
        const float gridTolerance = 0.25f / std::sqrt(2.0f);
        const bool solved = Flex::NewFlexToPoint(
                0, 0, p1, 0.0f,
                0, 0, p2, sections,
                15.0f, gridTolerance);
        const bool caseOk = solved
                && sections[0] > 99.9f
                && std::fabs(sections[2]) < 1e-6f
                && std::fabs(sections[6]) < 1e-6f;
        if(caseOk)
            passed++;
        else {
            failed++;
            qWarning() << "[tests:flex-point] failed: grid-aware straight tolerance";
        }
    }
    {
        guardCaseCount++;
        Vector2f inner(0.7175f, 0.0f);
        Vector2f outer(0.8675f, 0.0f);
        inner.rotate(0.001f, 200000000.0f);
        outer.rotate(0.001f, 200000000.0f);
        const float dx = outer.x - inner.x;
        const float dy = outer.y - inner.y;
        const float separation = std::sqrt(dx * dx + dy * dy);
        if(nearlyEqual(separation, 0.15f, 1e-4f))
            passed++;
        else {
            failed++;
            qWarning() << "[tests:flex-point] failed: large-radius rail separation"
                    << "separation=" << separation;
        }
    }
    {
        guardCaseCount++;
        DynTrackObj dyntrack;
        dyntrack.load(0, 0);
        float sections[10] = {0, 0, 0.005f, 10000.0f, 0, 0, 0, 0, 0, 0};
        dyntrack.set(QStringLiteral("dyntrackdata"), sections);
        if(dyntrack.sections[1].sectIdx == 0)
            passed++;
        else {
            failed++;
            qWarning() << "[tests:flex-point] failed: shallow curve storage guard";
        }
    }
    {
        guardCaseCount++;
        float startPosition[3] = {0, 2, 0};
        float targetPosition[3] = {20, 7, -20};
        int planarTileX = 0;
        int planarTileZ = 0;
        float planarPosition[3] = {0, 0, 0};
        float gradePromille = 0.0f;
        float sections[10] = {0};
        const bool prepared = Flex::ElevatedPlanarTarget(
                0, 0, startPosition, 0.0f,
                0, 0, targetPosition,
                planarTileX, planarTileZ, planarPosition, gradePromille);
        const bool solved = prepared && Flex::NewFlexToPoint(
                0, 0, startPosition, 0.0f,
                planarTileX, planarTileZ, planarPosition,
                sections, 5.0f);
        float startQ[4] = {0, 0, 0, 1};
        if(solved)
            Quat::rotateX(startQ, startQ,
                    std::asin(gradePromille / 1000.0f));
        int endTileX = 0;
        int endTileZ = 0;
        float endPosition[3] = {0, 0, 0};
        float endQ[4] = {0, 0, 0, 1};
        const bool endpointOk = solved && Flex::DyntrackEndpoint(
                0, 0, startPosition, startQ, sections,
                endTileX, endTileZ, endPosition, endQ);
        const bool caseOk = endpointOk
                && endTileX == 0
                && endTileZ == 0
                && nearlyEqual(endPosition[0], targetPosition[0], 0.01f)
                && nearlyEqual(endPosition[1], targetPosition[1], 0.01f)
                && nearlyEqual(endPosition[2], targetPosition[2], 0.01f);
        if(caseOk)
            passed++;
        else {
            failed++;
            qWarning() << "[tests:flex-point] failed: elevated curved endpoint"
                    << "prepared=" << prepared << "solved=" << solved
                    << "grade=" << gradePromille
                    << "end=" << endTileX << endTileZ
                    << endPosition[0] << endPosition[1] << endPosition[2];
        }
    }
    {
        guardCaseCount++;
        const int startTileX = 100;
        const int startTileZ = -200;
        const float yaw = 0.8f;
        const double lateral = 15.0;
        const double forward = 30.0;
        const double dx = lateral * std::cos((double)yaw)
                + forward * std::sin((double)yaw);
        const double dz = lateral * std::sin((double)yaw)
                - forward * std::cos((double)yaw);
        float startPosition[3] = {1020, 10, -1000};
        const double targetAbsoluteX = startTileX * 2048.0
                + (double)startPosition[0] + dx;
        const double targetAbsoluteZ = startTileZ * 2048.0
                + (double)startPosition[2] + dz;
        const int targetTileX = (int)std::floor(
                (targetAbsoluteX + 1024.0) / 2048.0);
        const int targetTileZ = (int)std::floor(
                (targetAbsoluteZ + 1024.0) / 2048.0);
        float targetPosition[3] = {
            (float)(targetAbsoluteX - targetTileX * 2048.0),
            6.0f,
            (float)(targetAbsoluteZ - targetTileZ * 2048.0)
        };
        int planarTileX = 0;
        int planarTileZ = 0;
        float planarPosition[3] = {0, 0, 0};
        float gradePromille = 0.0f;
        float sections[10] = {0};
        const bool prepared = Flex::ElevatedPlanarTarget(
                startTileX, startTileZ, startPosition, yaw,
                targetTileX, targetTileZ, targetPosition,
                planarTileX, planarTileZ, planarPosition, gradePromille);
        const bool solved = prepared && Flex::NewFlexToPoint(
                startTileX, startTileZ, startPosition, yaw,
                planarTileX, planarTileZ, planarPosition,
                sections, 5.0f);
        float startQ[4] = {0, 0, 0, 1};
        Quat::rotateY(startQ, startQ, -yaw);
        if(solved)
            Quat::rotateX(startQ, startQ,
                    std::asin(gradePromille / 1000.0f));
        int endTileX = 0;
        int endTileZ = 0;
        float endPosition[3] = {0, 0, 0};
        float endQ[4] = {0, 0, 0, 1};
        const bool endpointOk = solved && Flex::DyntrackEndpoint(
                startTileX, startTileZ, startPosition, startQ, sections,
                endTileX, endTileZ, endPosition, endQ);
        const bool caseOk = endpointOk
                && endTileX == targetTileX
                && endTileZ == targetTileZ
                && nearlyEqual(endPosition[0], targetPosition[0], 0.01f)
                && nearlyEqual(endPosition[1], targetPosition[1], 0.01f)
                && nearlyEqual(endPosition[2], targetPosition[2], 0.01f);
        if(caseOk)
            passed++;
        else {
            failed++;
            qWarning() << "[tests:flex-point] failed: rotated elevated tile endpoint"
                    << "prepared=" << prepared << "solved=" << solved
                    << "expected=" << targetTileX << targetTileZ
                    << targetPosition[0] << targetPosition[1] << targetPosition[2]
                    << "actual=" << endTileX << endTileZ
                    << endPosition[0] << endPosition[1] << endPosition[2];
        }
    }
    {
        guardCaseCount++;
        DynTrackObj dyntrack;
        dyntrack.load(0, 0);
        float yawQ[4] = {0, 0, 0, 1};
        Quat::rotateY(yawQ, yawQ, -0.7f);
        dyntrack.setQdirection(yawQ);
        dyntrack.setElevation(120.0f);
        dyntrack.setElevation(-45.0f);
        const float actualPromille = std::sin(dyntrack.getElevation()) * 1000.0f;
        if(nearlyEqual(actualPromille, -45.0f, 0.001f))
            passed++;
        else {
            failed++;
            qWarning() << "[tests:flex-point] failed: exact absolute elevation"
                    << "actual=" << actualPromille;
        }
    }
    {
        guardCaseCount++;
        float sections[10] = {0};
        sections[2] = (float)M_PI * 0.5f - 0.001f;
        sections[3] = 100.0f;
        const bool belowNinetyAccepted =
                Flex::CanUseRigidElevation(sections);
        sections[2] = (float)M_PI * 0.5f + 0.001f;
        const bool aboveNinetyRejected =
                !Flex::CanUseRigidElevation(sections);
        sections[2] = (float)M_PI * 0.4f;
        sections[6] = (float)M_PI * 0.2f;
        sections[7] = 100.0f;
        const bool cumulativeTurnRejected =
                !Flex::CanUseRigidElevation(sections);
        if(belowNinetyAccepted && aboveNinetyRejected
                && cumulativeTurnRejected)
            passed++;
        else {
            failed++;
            qWarning() << "[tests:flex-point] failed: rigid elevation turn limit";
        }
    }
    int tdbBoundaryCaseCount = 0;
    {
        tdbBoundaryCaseCount++;

        // Regression captured from route bbb, DynTrack UiD 101. The second
        // vector section follows a sizeable curve, so the former tangent-
        // relative append pitch produced a clearly excessive height.
        constexpr int shapeId = 900000;
        constexpr int firstSectionId = 900001;
        TSectionDAT sectionDat(false, false);
        TSection firstCurve(firstSectionId, 1, -0.634851f, 100.0f);
        TSection firstCurveReverse(
                firstSectionId + 1, 1, 0.634851f, 100.0f);
        TSection middleStraight(firstSectionId + 2, 0, 87.7f, 0.0f);
        TSection finalCurveReverse(
                firstSectionId + 3, 1, -0.0432589f, 100.0f);
        TSection finalCurve(
                firstSectionId + 4, 1, 0.0432589f, 100.0f);
        sectionDat.sekcja[firstSectionId] = &firstCurve;
        sectionDat.sekcja[firstSectionId + 1] = &firstCurveReverse;
        sectionDat.sekcja[firstSectionId + 2] = &middleStraight;
        sectionDat.sekcja[firstSectionId + 3] = &finalCurveReverse;
        sectionDat.sekcja[firstSectionId + 4] = &finalCurve;

        TrackShape::SectionIdx path = {};
        path.n = 3;
        path.sect[0] = firstSectionId;
        path.sect[1] = firstSectionId + 2;
        path.sect[2] = firstSectionId + 4;
        TrackShape shape(shapeId);
        shape.dyntrack = false;
        shape.numpaths = 1;
        shape.path = &path;
        sectionDat.shape[shapeId] = &shape;

        const int startTileX = -5306;
        const int startTileZ = -14961;
        float startPosition[3] = {-313.659821f, 0.983149f, -91.258560f};
        float startQ[4] = {0.0630665f, 0.0f, 0.0f, 0.998009f};

        TDB database(&sectionDat, false);
        bool caseOk = database.placeTrack(
                startTileX, startTileZ, startPosition, startQ,
                shapeId, 101);

        int vectorNodeId = -1;
        TRnode* vectorNode = NULL;
        if(caseOk) {
            for(const auto &entry : database.trackNodes) {
                if(entry.second != NULL && entry.second->typ == 1) {
                    vectorNodeId = entry.first;
                    vectorNode = entry.second;
                    break;
                }
            }
            caseOk = vectorNode != NULL && vectorNode->iTrv == 3;
        }

        auto storedPositionMatches = [](
                int actualTileX, int actualTdbTileZ,
                float actualX, float actualY, float actualTdbZ,
                int expectedTileX, int expectedTileZ,
                const float *expectedPosition) {
            const double dx = actualTileX * 2048.0 + (double)actualX
                    - (expectedTileX * 2048.0 + (double)expectedPosition[0]);
            const double dy = (double)actualY - (double)expectedPosition[1];
            const double dz = (-actualTdbTileZ) * 2048.0 - (double)actualTdbZ
                    - (expectedTileZ * 2048.0 + (double)expectedPosition[2]);
            return std::sqrt(dx * dx + dy * dy + dz * dz) < 0.002;
        };

        float prefixSections[10] = {0};
        const float sectionValues[3][2] = {
            {-0.634851f, 100.0f},
            {87.7f, 0.0f},
            {0.0432589f, 100.0f}
        };
        const int dyntrackSlots[3] = {1, 2, 3};
        float cumulativeLength = 0.0f;
        bool transportedRollFound = false;
        for(int prefix = 0; caseOk && prefix < 3; prefix++) {
            prefixSections[dyntrackSlots[prefix] * 2] = sectionValues[prefix][0];
            prefixSections[dyntrackSlots[prefix] * 2 + 1] = sectionValues[prefix][1];
            int expectedTileX = 0;
            int expectedTileZ = 0;
            float expectedPosition[3] = {0};
            float expectedQ[4] = {0, 0, 0, 1};
            caseOk = Flex::DyntrackEndpoint(
                    startTileX, startTileZ, startPosition, startQ,
                    prefixSections, expectedTileX, expectedTileZ,
                    expectedPosition, expectedQ);
            if(!caseOk)
                break;

            TSection* currentSection = sectionDat.sekcja[
                    path.sect[prefix]];
            cumulativeLength += currentSection->getDlugosc();

            float drawPosition[7] = {0};
            caseOk = database.getDrawPositionOnTrNode(
                    drawPosition, vectorNodeId, cumulativeLength);
            if(caseOk) {
                const double drawAbsoluteX = drawPosition[5] * 2048.0
                        + drawPosition[0];
                const double drawAbsoluteZ = -drawPosition[6] * 2048.0
                        - drawPosition[2];
                const double expectedAbsoluteX = expectedTileX * 2048.0
                        + expectedPosition[0];
                const double expectedAbsoluteZ = expectedTileZ * 2048.0
                        + expectedPosition[2];
                const double dx = drawAbsoluteX - expectedAbsoluteX;
                const double dy = drawPosition[1] - expectedPosition[1];
                const double dz = drawAbsoluteZ - expectedAbsoluteZ;
                caseOk = std::sqrt(dx * dx + dy * dy + dz * dz)
                        < 0.002;
                if(!caseOk)
                    qWarning() << "[tests:flex-point] subsection endpoint" << prefix
                               << "delta" << dx << dy << dz;
            }

            const auto frame = vectorNode->trVectorSection[prefix].frame();
            caseOk = caseOk
                    && std::isfinite(frame[0])
                    && std::isfinite(frame[1])
                    && std::isfinite(frame[2]);
            if(prefix > 0 && std::fabs(frame[2]) > 1e-5f)
                transportedRollFound = true;

            if(caseOk && prefix < 2) {
                const auto &stored = vectorNode->trVectorSection[prefix + 1];
                caseOk = storedPositionMatches(
                        stored.tileX, stored.tileZ,
                        stored.x, stored.y, stored.z,
                        expectedTileX, expectedTileZ, expectedPosition);
            } else if(caseOk) {
                TRnode* endNode =
                        database.trackNodes[vectorNode->pins[1].link];
                caseOk = endNode != NULL && storedPositionMatches(
                        (int)endNode->uid.tileX, (int)endNode->uid.tileZ,
                        endNode->uid.x, endNode->uid.y, endNode->uid.z,
                        expectedTileX, expectedTileZ, expectedPosition);
            }
        }

        caseOk = caseOk && transportedRollFound;
        if(!caseOk)
            qWarning() << "[tests:flex-point] subsection placement/frame check failed";

        struct AbsoluteSample {
            double x;
            double y;
            double z;
        };
        auto sampleVector = [&database](int nodeId, float distance,
                AbsoluteSample &sample) {
            float drawPosition[7] = {0};
            if(!database.getDrawPositionOnTrNode(
                    drawPosition, nodeId, distance))
                return false;
            sample.x = drawPosition[5] * 2048.0 + drawPosition[0];
            sample.y = drawPosition[1];
            sample.z = -drawPosition[6] * 2048.0 - drawPosition[2];
            return std::isfinite(sample.x)
                    && std::isfinite(sample.y)
                    && std::isfinite(sample.z);
        };
        auto samplesMatch = [](const AbsoluteSample &a,
                const AbsoluteSample &b) {
            const double dx = a.x - b.x;
            const double dy = a.y - b.y;
            const double dz = a.z - b.z;
            return std::sqrt(dx * dx + dy * dy + dz * dz) < 0.002;
        };

        const float firstLength = firstCurve.getDlugosc();
        const float middleLength = middleStraight.getDlugosc();
        const float finalLength = finalCurve.getDlugosc();
        const float totalLength = firstLength + middleLength + finalLength;
        const float sampleDistances[] = {
            0.0f,
            firstLength * 0.5f,
            firstLength,
            firstLength + middleLength * 0.5f,
            firstLength + middleLength,
            firstLength + middleLength + finalLength * 0.5f,
            totalLength
        };
        AbsoluteSample forwardSamples[7] = {};
        for(int i = 0; caseOk && i < 7; i++)
            caseOk = sampleVector(
                    vectorNodeId, sampleDistances[i], forwardSamples[i]);

        // The yellow/collision-line matrix must describe the same path as
        // the hot TDB sampler. The final curve has transported roll. The
        // tessellator divides it into equal intervals, including both ends.
        QVector<float> finalCurvePoints;
        if(caseOk) {
            database.getVectorSectionPoints(startTileX, -startTileZ,
                    vectorNodeId, 2, finalCurvePoints);
            caseOk = finalCurvePoints.size() >= 6;
        }
        for(int point = 0; caseOk && point < finalCurvePoints.size() / 3; ++point) {
            AbsoluteSample sampledPoint = {};
            const float distance = finalLength * point
                    / (finalCurvePoints.size() / 3 - 1);
            caseOk = sampleVector(vectorNodeId,
                    firstLength + middleLength + distance, sampledPoint);
            const double expectedX = sampledPoint.x
                    - startTileX * 2048.0;
            const double expectedZ = sampledPoint.z
                    - startTileZ * 2048.0;
            const double dx = finalCurvePoints[point * 3] - expectedX;
            const double dy = finalCurvePoints[point * 3 + 1] - sampledPoint.y;
            const double dz = finalCurvePoints[point * 3 + 2] - expectedZ;
            caseOk = std::sqrt(dx * dx + dy * dy + dz * dz) < 0.002;
            if(!caseOk)
                qWarning() << "[tests:flex-point] subsection line point delta" << dx << dy << dz;
        }

        caseOk = caseOk && database.rotate(vectorNodeId) == 0;
        if(caseOk) {
            vectorNode = database.trackNodes[vectorNodeId];
            caseOk = vectorNode != NULL
                    && (int)vectorNode->trVectorSection[0].sectionIndex
                            == firstSectionId + 3
                    && (int)vectorNode->trVectorSection[1].sectionIndex
                            == firstSectionId + 2
                    && (int)vectorNode->trVectorSection[2].sectionIndex
                            == firstSectionId + 1;
        }
        for(int i = 0; caseOk && i < 7; i++) {
            AbsoluteSample reversedSample = {};
            caseOk = sampleVector(vectorNodeId,
                    totalLength - sampleDistances[i], reversedSample)
                    && samplesMatch(forwardSamples[i], reversedSample);
        }

        caseOk = caseOk && database.rotate(vectorNodeId) == 0;
        for(int i = 0; caseOk && i < 7; i++) {
            AbsoluteSample restoredSample = {};
            caseOk = sampleVector(
                    vectorNodeId, sampleDistances[i], restoredSample)
                    && samplesMatch(forwardSamples[i], restoredSample);
        }

        if(caseOk)
            passed++;
        else {
            failed++;
            qWarning() << "[tests:flex-point] failed: complete TDB subsection frames";
        }
    }
    {
        tdbBoundaryCaseCount++;

        // Route bbb endpoints 308-309, vector 310. These three identical
        // one-degree curves were independently rotated before being joined;
        // their stored yaws are intentionally not tangent-continuous.
        constexpr int forwardSectionId = 36170;
        constexpr int reverseSectionId = 36171;
        constexpr int startNodeId = 309;
        constexpr int endNodeId = 308;
        constexpr int vectorNodeId = 310;
        TSectionDAT sectionDat(false, false);
        TSection forwardSection(
                forwardSectionId, 1, -(float)M_PI / 180.0f, 1000.0f);
        TSection reverseSection(
                reverseSectionId, 1, (float)M_PI / 180.0f, 1000.0f);
        sectionDat.sekcja[forwardSectionId] = &forwardSection;
        sectionDat.sekcja[reverseSectionId] = &reverseSection;

        TDB database(&sectionDat, false);
        TRnode *startNode = new TRnode();
        TRnode *endNode = new TRnode();
        TRnode *vectorNode = new TRnode();
        database.trackNodes[startNodeId] = startNode;
        database.trackNodes[endNodeId] = endNode;
        database.trackNodes[vectorNodeId] = vectorNode;
        database.iTRnodes = vectorNodeId;

        startNode->typ = 0;
        const TrackNodeUid startUid = {
            -5306, 14961, 133, 0, -5306, 14961,
            -755.71405f, 0.97610611f, -280.55771f,
            0.0f, (float)M_PI, 0.0f
        };
        startNode->uid = startUid;
        startNode->pins[0].link = vectorNodeId;
        startNode->pins[0].direction = 1;

        endNode->typ = 0;
        const TrackNodeUid endUid = {
            -5306, 14961, 135, 1, -5306, 14961,
            -746.98889f, 0.9761017f, -230.54849f,
            -0.00049897865f, -0.0023593903f, 1.1773519e-06f
        };
        endNode->uid = endUid;
        endNode->pins[0].link = vectorNodeId;
        endNode->pins[0].direction = 0;

        vectorNode->typ = 1;
        vectorNode->iTrv = 3;
        vectorNode->trVectorSection = new TrackVectorSection[3];
        const TrackVectorSection capturedSections[3] = {
            {36170, 33262, -5306, 14961, 133, 0, 1, 0,
             -5306, 14961, -755.71405f, 0.97610611f, -280.55771f,
             0.0f, 0.0f, 0.0f},
            {36170, 33262, -5306, 14961, 134, 0, 1, 0,
             -5306, 14961, -755.86633f, 0.97610611f, -263.10532f,
             0.0f, 0.5325464f, 0.0f},
            {36170, 33262, -5306, 14961, 135, 0, 1, 0,
             -5306, 14961, -747.13647f, 0.97610611f, -247.99245f,
             0.0f, 0.015093067f, 0.0f}
        };
        for(int i = 0; i < 3; ++i)
            vectorNode->trVectorSection[i] = capturedSections[i];
        vectorNode->pins[0].link = startNodeId;
        vectorNode->pins[1].link = endNodeId;
        vectorNode->pins[0].direction = 1;
        vectorNode->pins[1].direction = 1;

        struct CapturedSample {
            double x;
            double y;
            double z;
        };
        auto sample = [&database](float distance, CapturedSample &result) {
            float drawPosition[7] = {0};
            if(!database.getDrawPositionOnTrNode(
                    drawPosition, vectorNodeId, distance))
                return false;
            result.x = drawPosition[5] * 2048.0 + drawPosition[0];
            result.y = drawPosition[1];
            result.z = -drawPosition[6] * 2048.0 - drawPosition[2];
            return true;
        };
        auto matches = [](const CapturedSample &a, const CapturedSample &b) {
            const double dx = a.x - b.x;
            const double dy = a.y - b.y;
            const double dz = a.z - b.z;
            // The captured final curve and endpoint 308 disagree by about
            // 3.75 cm. Preserve that stored boundary rather than hiding it
            // by regenerating a new endpoint during reversal.
            return std::sqrt(dx * dx + dy * dy + dz * dz) < 0.05;
        };

        const float sectionLength = forwardSection.getDlugosc();
        const float totalLength = sectionLength * 3.0f;
        const float distances[6] = {
            sectionLength * 0.25f, sectionLength * 0.75f,
            sectionLength * 1.25f, sectionLength * 1.75f,
            sectionLength * 2.25f, sectionLength * 2.75f
        };
        CapturedSample forwardSamples[6] = {};
        bool caseOk = true;
        for(int i = 0; caseOk && i < 6; ++i)
            caseOk = sample(distances[i], forwardSamples[i]);
        const float originalStartFrame[3] = {
            startNode->uid.ax, startNode->uid.ay, startNode->uid.az
        };
        const float originalEndFrame[3] = {
            endNode->uid.ax, endNode->uid.ay, endNode->uid.az
        };

        caseOk = caseOk && database.rotate(vectorNodeId) == 0;
        if(caseOk) {
            vectorNode = database.trackNodes[vectorNodeId];
            auto sameStart = [](const auto &a, const auto &b) {
                return a.tileX == b.tileX && a.tileZ == b.tileZ
                        && a.x == b.x && a.y == b.y && a.z == b.z;
            };
            caseOk = vectorNode != NULL
                    && sameStart(endNode->uid, vectorNode->trVectorSection[0])
                    && sameStart(capturedSections[2], vectorNode->trVectorSection[1])
                    && sameStart(capturedSections[1], vectorNode->trVectorSection[2]);
        }
        for(int i = 0; caseOk && i < 6; ++i) {
            CapturedSample reversedSample = {};
            const bool sampled = sample(
                    totalLength - distances[i], reversedSample);
            caseOk = sampled && matches(forwardSamples[i], reversedSample);
        }
        const bool endpointFramesUnchanged =
                std::equal(originalStartFrame, originalStartFrame + 3,
                        startNode->uid.frame().begin())
                && std::equal(originalEndFrame, originalEndFrame + 3,
                        endNode->uid.frame().begin());
        caseOk = caseOk && endpointFramesUnchanged;

        caseOk = caseOk && database.rotate(vectorNodeId) == 0;
        for(int i = 0; caseOk && i < 6; ++i) {
            CapturedSample restoredSample = {};
            caseOk = sample(distances[i], restoredSample)
                    && matches(forwardSamples[i], restoredSample);
        }

        if(caseOk)
            passed++;
        else {
            failed++;
            qWarning() << "[tests:flex-point] failed: stored-boundary vector reversal";
        }
    }
    {
        guardCaseCount++;
        float p[3] = {0, 0, 0};
        float q[4] = {0, 0, 0, 1};
        int targetTileX = 0;
        int targetTileZ = 0;
        float targetPosition[3] = {0, 0, 0};
        float targetQ[4] = {0, 0, 0, 1};
        if(!Flex::OffsetWorldPose(
                0, 0, p, q,
                std::numeric_limits<float>::quiet_NaN(),
                targetTileX, targetTileZ, targetPosition, targetQ))
            passed++;
        else {
            failed++;
            qWarning() << "[tests:flex-point] failed: non-finite offset guard";
        }
    }
    const int caseCount = (int)(sizeof(cases) / sizeof(cases[0]))
            + (int)(sizeof(yawCases) / sizeof(yawCases[0]))
            + (int)(sizeof(offsetCases) / sizeof(offsetCases[0]))
            + endpointOrientationCaseCount
            + parallelCaseCount
            + exactRadiusCaseCount
            + tdbBoundaryCaseCount
            + guardCaseCount;
    qInfo() << "[tests:flex-point] cases=" << caseCount
            << "passed=" << passed << "failed=" << failed;
    return failed == 0 ? 0 : 1;
}

static int runProceduralPolicySuite(bool verbose) {
    int passed = 0;
    int failed = 0;
    const QStringList templates = {"DefaultTrack", "AsphaltRoad"};

    auto expect = [&](const char *name, ProceduralTracksMode mode, const QString &request,
            ProceduralTrackBackend backend, const QString &resolved,
            bool missingRequested = false) {
        const ProceduralTrackResolution actual =
                ProceduralTrackPolicy::resolve(mode, request, templates);
        const bool ok = actual.backend == backend
                && actual.templateName == resolved
                && actual.missingRequested == missingRequested;
        if(ok){
            passed++;
            if(verbose)
                qInfo() << "[tests:procedural-policy] PASS" << name;
        } else {
            failed++;
            qWarning() << "[tests:procedural-policy] FAIL" << name
                       << "backend=" << (int)actual.backend
                       << "template=" << actual.templateName
                       << "missingRequested=" << actual.missingRequested;
        }
    };

    expect("disabled-default", ProceduralTracksMode::Disabled, "DEFAULT",
           ProceduralTrackBackend::Fallback, "");
    expect("forced-empty", ProceduralTracksMode::Forced, "",
           ProceduralTrackBackend::Procedural, "DefaultTrack");
    expect("forced-disabled", ProceduralTracksMode::Forced, "DISABLED",
           ProceduralTrackBackend::Fallback, "");
    expect("forced-custom", ProceduralTracksMode::Forced, "asphaltroad",
           ProceduralTrackBackend::Procedural, "AsphaltRoad");
    expect("forced-missing", ProceduralTracksMode::Forced, "Missing",
           ProceduralTrackBackend::Procedural, "DefaultTrack", true);
    expect("enabled-empty", ProceduralTracksMode::Enabled, "",
           ProceduralTrackBackend::Fallback, "");
    expect("enabled-default", ProceduralTracksMode::Enabled, "DEFAULT",
           ProceduralTrackBackend::Procedural, "DefaultTrack");
    expect("enabled-disabled", ProceduralTracksMode::Enabled, "disabled",
           ProceduralTrackBackend::Fallback, "");
    expect("enabled-custom", ProceduralTracksMode::Enabled, "AsphaltRoad",
           ProceduralTrackBackend::Procedural, "AsphaltRoad");
    expect("enabled-missing", ProceduralTracksMode::Enabled, "Missing",
           ProceduralTrackBackend::Fallback, "", true);
    // Task tracks 16: as Enabled for what objects request.
    expect("superelevation-empty", ProceduralTracksMode::Superelevation, "",
           ProceduralTrackBackend::Fallback, "");
    expect("superelevation-custom", ProceduralTracksMode::Superelevation, "AsphaltRoad",
           ProceduralTrackBackend::Procedural, "AsphaltRoad");
    expect("superelevation-disabled", ProceduralTracksMode::Superelevation, "DISABLED",
           ProceduralTrackBackend::Fallback, "");

    const ProceduralTrackResolution noDefault = ProceduralTrackPolicy::resolve(
            ProceduralTracksMode::Forced, "Missing", {"AsphaltRoad"});
    if(noDefault.backend == ProceduralTrackBackend::Fallback
            && noDefault.missingRequested && noDefault.missingDefault){
        passed++;
    } else {
        failed++;
        qWarning() << "[tests:procedural-policy] FAIL missing-default";
    }

    const bool modesOk =
            ProceduralTrackPolicy::modeFromSetting("true") == ProceduralTracksMode::Forced
            && ProceduralTrackPolicy::modeFromSetting("FORCED") == ProceduralTracksMode::Forced
            && ProceduralTrackPolicy::modeFromSetting("enabled") == ProceduralTracksMode::Enabled
            && ProceduralTrackPolicy::modeFromSetting("Superelevation") == ProceduralTracksMode::Superelevation
            && ProceduralTrackPolicy::modeFromSetting("false") == ProceduralTracksMode::Disabled
            && ProceduralTrackPolicy::modeFromSetting("disabled") == ProceduralTracksMode::Disabled;
    if(modesOk)
        passed++;
    else {
        failed++;
        qWarning() << "[tests:procedural-policy] FAIL setting-mapping";
    }

    qInfo() << "[tests:procedural-policy] cases=" << (passed + failed)
            << "passed=" << passed << "failed=" << failed;
    return failed == 0 ? 0 : 1;
}

static int runDynTrackRoadSuite(bool verbose) {
    int passed = 0;
    int failed = 0;

    auto check = [&](bool condition, const char *name) {
        if(condition){
            passed++;
            if(verbose)
                qInfo() << "[tests:dyntrack-road] PASS" << name;
        } else {
            failed++;
            qWarning() << "[tests:dyntrack-road] FAIL" << name;
        }
    };

    check(!DynTrackObj::isRoadStaticFlags(
                  DynTrackObj::DefaultStaticFlags),
          "rail-static-flags");
    check(DynTrackObj::isRoadStaticFlags(
                  DynTrackObj::RoadStaticFlags),
          "road-static-flags");

    Ref generated;
    generated.ensureDynTrackItems();
    generated.ensureDynTrackItems();
    int generatedRail = 0;
    int generatedRoad = 0;
    for(auto it = generated.refItems.begin();
            it != generated.refItems.end(); ++it){
        for(const Ref::RefItem &item : it.value()){
            if(item.type != "dyntrack")
                continue;
            if(DynTrackObj::isRoadStaticFlags(item.staticFlags))
                generatedRoad++;
            else
                generatedRail++;
        }
    }
    check(generatedRail == 1 && generatedRoad == 1,
          "generate-missing-items-once");

    QString serialized;
    QTextStream generatedStream(&serialized);
    generated.saveToStream(&generatedStream);
    generatedStream.flush();
    check(serialized.trimmed().isEmpty(),
          "generated-items-are-transient");

    Ref legacy;
    Ref::RefItem legacyRail;
    legacyRail.type = "dyntrack";
    legacyRail.clas = "Dynamic track";
    legacyRail.filename.push_back("DYNTRACK");
    legacy.refItems[legacyRail.clas].push_back(legacyRail);
    legacy.ensureDynTrackItems();

    int legacyRailCount = 0;
    int legacyRoadCount = 0;
    for(const Ref::RefItem &item : legacy.refItems["Dynamic track"]){
        if(DynTrackObj::isRoadStaticFlags(item.staticFlags))
            legacyRoadCount++;
        else
            legacyRailCount++;
        check(item.value == -1, "dyntrack-ref-has-no-trackshape");
    }
    check(legacyRailCount == 1 && legacyRoadCount == 1,
          "legacy-rail-kept-road-added");

    qInfo() << "[tests:dyntrack-road] cases=" << (passed + failed)
            << "passed=" << passed << "failed=" << failed;
    return failed == 0 ? 0 : 1;
}

namespace {

// The packets profile objects submit, and how.
struct ProfileSubmissions : RenderQueue {
    QVector<RenderItem *> packets;
    QVector<SubmitOrder> orders;
    using RenderQueue::submit;
    void submit(RenderItem *item, quint32 = 0, SubmitOrder order = SUBMIT_GROUPED) override {
        packets.push_back(item);
        orders.push_back(order);
    }
    void submit(const QVector<RenderItem *> &items, quint32 = 0) override {
        for(RenderItem *item : items)
            submit(item, 0, SUBMIT_GROUPED);
    }
    void submitFrameItem(RenderItem *item) override { delete item; }
};

// Whether a 10 m straight of the profile draws as asked (OglObj::setSurface):
// each object one packet of the surface; a track or road profile's flat
// blended layers in order (Material::blendInOrder, the end of the
// alpha-tested pass), the rest grouped as shapes' parts, PBR blended ones
// drawn in two (Pbr::inTwoParts). In submission order in the opaque pass, a
// blended layer's edge hid what was drawn after it (the user, 2026-11-19);
// drawn in two, a track's layers doubled their draws (2026-11-20).
bool profileDrawsAs(const OrtsTrackProfile &profile, unsigned char surface, bool inTwoParts,
                    bool inOrder = false) {
    QVector<TSection> straight;
    straight.append(TSection(0, 0, 10.0f, 0));
    QVector<OglObj *> shape;
    bool ok = OrtsTrackProfileRenderer::generate(profile, straight, shape,
                                                 QDir::tempPath() + "/tsre-profile-surface")
            && !shape.isEmpty();
    ProfileSubmissions queue;
    for(OglObj *object : shape)
        object->pushRenderItem(queue, 0, 0);
    ok = ok && queue.packets.size() == shape.size();
    for(int i = 0; ok && i < queue.packets.size(); ++i)
        ok = queue.orders[i] == (inOrder ? RenderQueue::SUBMIT_ORDERED : RenderQueue::SUBMIT_GROUPED)
                && queue.packets[i]->material.surface == surface
                && queue.packets[i]->material.blendInOrder == inOrder
                && queue.packets[i]->pbr.inTwoParts == inTwoParts;
    for(OglObj *object : shape){
        object->deleteVBO();
        delete object;
    }
    return ok;
}

}

static int runOrtsProfileSuite(bool verbose) {
    const QString stf =
            "SIMISA@@@@@@@@@@JINX0p0t______\n"
            "TrProfile (\n"
            " Name ( \"Test profile\" )\n"
            " LODMethod ( ComponentAdditive )\n"
            " ChordSpan ( 1 )\n"
            " PitchControl ( ChordLength )\n"
            " PitchControlScalar ( 10m )\n"
            " TrackGauge ( 1.435m )\n"
            " SuperElevationMethod ( Outside )\n"
            " LOD (\n"
            "  CutoffRadius ( 1200m )\n"
            "  LODItem (\n"
            "   Name ( Surface ) TexName ( test.ace ) ShaderName ( TexDiff )\n"
            "   LightModelName ( OptSpecular0 ) AlphaTestMode ( 0 )\n"
            "   TexAddrModeName ( Wrap ) ESD_Alternative_Texture ( 0 )\n"
            "   MipMapLevelOfDetailBias ( 0 )\n"
            "   Polyline ( Name ( top ) DeltaTexCoord ( 0 0.2 )\n"
            "    Vertex ( Position ( -1 0.2 ) Normal ( 0 1 0 ) "
            "TexCoord ( 0 0 ) PositionControl ( All ) )\n"
            "    Vertex ( Position ( 1 0.2 ) Normal ( 0 1 0 ) "
            "TexCoord ( 1 0 ) PositionControl ( All ) )\n"
            "   )\n"
            "  )\n"
            " )\n"
            ")\n";
    const QString xml =
            "<TrProfile Name=\"Test profile\" LODMethod=\"ComponentAdditive\" "
            "ChordSpan=\"1\" PitchControl=\"ChordLength\" "
            "PitchControlScalar=\"10\" TrackGauge=\"1.435\" "
            "SuperElevationMethod=\"Outside\">"
            "<LOD CutoffRadius=\"1200\"><LODItem Name=\"Surface\" "
            "TexName=\"test.ace\" ShaderName=\"TexDiff\" "
            "LightModelName=\"OptSpecular0\" AlphaTestMode=\"0\" "
            "TexAddrModeName=\"Wrap\" ESD_Alternative_Texture=\"0\" "
            "MipMapLevelOfDetailBias=\"0\">"
            "<Polyline Name=\"top\" DeltaTexCoord=\"0 0.2\">"
            "<Vertex Position=\"-1 0.2 0\" Normal=\"0 1 0\" "
            "TexCoord=\"0 0\" PositionControl=\"All\"/>"
            "<Vertex Position=\"1 0.2 0\" Normal=\"0 1 0\" "
            "TexCoord=\"1 0\" PositionControl=\"All\"/>"
            "</Polyline></LODItem></LOD></TrProfile>";

    int passed = 0;
    int failed = 0;
    auto check = [&](bool condition, const char *name) {
        if(condition){
            passed++;
            if(verbose)
                qInfo() << "[tests:orts-profile] PASS" << name;
        } else {
            failed++;
            qWarning() << "[tests:orts-profile] FAIL" << name;
        }
    };
    auto generatedFloatCount = [](
            const QVector<OrtsGeneratedProfileMesh> &meshes) {
        int count = 0;
        for(const OrtsGeneratedProfileMesh &mesh : meshes)
            count += mesh.vertices.size();
        return count;
    };

    QStringList stfDiagnostics;
    QStringList xmlDiagnostics;
    const QSharedPointer<OrtsTrackProfile> stfProfile =
            OrtsTrackProfileParser::parseStf(stf, "TrProfileStf", &stfDiagnostics);
    const QSharedPointer<OrtsTrackProfile> xmlProfile =
            OrtsTrackProfileParser::parseXml(xml, "TrProfileXml", &xmlDiagnostics);
    check(stfProfile != nullptr && stfProfile->valid, "parse-stf");
    check(xmlProfile != nullptr && xmlProfile->valid, "parse-xml");
    check(stfProfile != nullptr && xmlProfile != nullptr
          && stfProfile->name == xmlProfile->name
          && stfProfile->lods.size() == xmlProfile->lods.size()
          && stfProfile->lods[0].items[0].polylines[0].vertices.size()
             == xmlProfile->lods[0].items[0].polylines[0].vertices.size(),
          "stf-xml-equivalence");

    // LightModelName as Open Rails reads it: the MSTS light materials of S
    // files, specular included (task shapes 13).
    if(stfProfile != nullptr && stfProfile->valid){
        OrtsProfileLodItem named = stfProfile->lods[0].items[0];
        bool known = false;
        const int normal = named.lightMaterial(&known);
        const bool normalKnown = known;
        named.lightModelName = "optspecular750 ";
        const int glint = named.lightMaterial();
        named.lightModelName = "DarkShade";
        const int dark = named.lightMaterial();
        named.lightModelName = "Shiny";
        const int unknown = named.lightMaterial(&known);
        check(normal == -5 && normalKnown && glint == -7 && dark == -12
              && unknown == -5 && !known,
              "light-model-names");

        OrtsTrackProfile sheen = *stfProfile;
        sheen.lods[0].items[0].lightModelName = "OptSpecular25";
        QVector<TSection> straight;
        straight.append(TSection(0, 0, 10.0f, 0));
        QVector<OrtsGeneratedProfileMesh> sheenMeshes;
        bool sheenLight = OrtsTrackProfileRenderer::buildMeshes(sheen, straight, sheenMeshes)
                && !sheenMeshes.isEmpty();
        for(const OrtsGeneratedProfileMesh &mesh : sheenMeshes)
            sheenLight = sheenLight && mesh.lightMaterial == -6;
        check(sheenLight, "light-model-reaches-meshes");

        RenderItem item;
        item.setVertexAttributes(RenderItem::VNTA);
        MstsMaterials::applyLight(item, -6);
        const bool sheenItem = item.material.lit && item.material.specularPower == 25.0f
                && !item.material.nightFromDay && item.material.nightStrength == 1.0f;
        // Full and half bright are their own night textures (task driving
        // 08), half bright at a lower strength.
        MstsMaterials::applyLight(item, -8);
        const bool full = item.material.nightFromDay && item.material.nightStrength == 1.0f;
        MstsMaterials::applyLight(item, -11);
        const bool half = item.material.nightFromDay && item.material.nightStrength > 0.4f
                && item.material.nightStrength < 0.7f;
        MstsMaterials::applyLight(item, -12);
        check(sheenItem && !item.material.lit && item.material.brightness == 0.5f
              && item.material.specularPower == 0.0f && full && half && !item.material.nightFromDay
              && item.material.nightStrength == 1.0f,
              "light-model-packet-material");
    }

    // TSRE PBR materials on profiles (task shapes 13): the ORM and normal
    // maps and the factors; TexDiff or BlendATexDiff with all three tokens
    // draw as PbrTexDiff or BlendAPbrTexDiff.
    {
        const QString tokens = "ShaderName ( TexDiff ) TSREOrmTexName ( test_orm.png ) "
                               "TSRENormalTexName ( test_normal.png ) "
                               "ESD_TSREMaterial ( 1 1 1 1 0 0.4 0.7 1 1 0.05 )";
        QString pbrStf = stf;
        pbrStf.replace("ShaderName ( TexDiff )", tokens);
        const QSharedPointer<OrtsTrackProfile> pbrProfile =
                OrtsTrackProfileParser::parseStf(pbrStf, "TrProfilePbr");
        QString pbrXml = xml;
        pbrXml.replace("ShaderName=\"TexDiff\"",
                       "ShaderName=\"TexDiff\" TSREOrmTexName=\"test_orm.png\" "
                       "TSRENormalTexName=\"test_normal.png\" "
                       "ESD_TSREMaterial=\"1 1 1 1 0 0.4 0.7 1 1 0.05\"");
        const QSharedPointer<OrtsTrackProfile> pbrXmlProfile =
                OrtsTrackProfileParser::parseXml(pbrXml, "TrProfilePbrXml");
        bool upgraded = false;
        const bool stfRead = pbrProfile != nullptr && pbrProfile->valid
                && pbrProfile->lods[0].items[0].ormTextureName == "test_orm.png"
                && pbrProfile->lods[0].items[0].normalTextureName == "test_normal.png"
                && pbrProfile->lods[0].items[0].materialFactors.size() == 10
                && pbrProfile->lods[0].items[0].shader(&upgraded) == "PbrTexDiff" && upgraded;
        const bool xmlRead = pbrXmlProfile != nullptr && pbrXmlProfile->valid
                && pbrXmlProfile->lods[0].items[0].ormTextureName == "test_orm.png"
                && pbrXmlProfile->lods[0].items[0].materialFactors
                   == pbrProfile->lods[0].items[0].materialFactors
                && pbrXmlProfile->lods[0].items[0].shader() == "PbrTexDiff";
        check(stfRead && xmlRead, "pbr-tokens-stf-xml");
        // A line copied from an .sd keeps its texture key: skipped.
        QString keyedStf = pbrStf;
        keyedStf.replace("ESD_TSREMaterial ( 1 ", "ESD_TSREMaterial ( test.png 1 ");
        const QSharedPointer<OrtsTrackProfile> keyedProfile =
                OrtsTrackProfileParser::parseStf(keyedStf, "TrProfilePbrKeyed");
        check(keyedProfile != nullptr && keyedProfile->valid && pbrProfile != nullptr
              && keyedProfile->lods[0].items[0].materialFactors
                 == pbrProfile->lods[0].items[0].materialFactors,
              "pbr-material-skips-sd-key");

        if(pbrProfile != nullptr && pbrProfile->valid){
            OrtsProfileLodItem partial = pbrProfile->lods[0].items[0];
            partial.hasMaterialFactors = false;
            partial.materialFactors.clear();
            OrtsProfileLodItem named = partial;
            named.shaderName = "PbrTexDiff";
            check(partial.shader(&upgraded) == "TexDiff" && !upgraded
                  && named.shader(&upgraded) == "PbrTexDiff" && !upgraded,
                  "pbr-upgrade-needs-all-three-tokens");

            OrtsTrackProfile glass = *pbrProfile;
            glass.lods[0].items[0].shaderName = "BlendATexDiff";
            QVector<TSection> straight;
            straight.append(TSection(0, 0, 10.0f, 0));
            QVector<OrtsGeneratedProfileMesh> glassMeshes;
            bool glassMaterial = OrtsTrackProfileRenderer::buildMeshes(glass, straight, glassMeshes)
                    && !glassMeshes.isEmpty();
            for(const OrtsGeneratedProfileMesh &mesh : glassMeshes)
                glassMaterial = glassMaterial
                        && mesh.materialPass == OrtsGeneratedProfileMesh::MaterialPass::Blended
                        && mesh.pbr.shader == MstsMaterials::Shader::PbrBlended
                        && mesh.pbr.ormTextureName == "test_orm.png"
                        && std::abs(mesh.pbr.factors.roughness - 0.4f) < 1e-6f
                        && std::abs(mesh.pbr.factors.clearcoatRoughness - 0.05f) < 1e-6f;
            check(glassMaterial, "pbr-material-reaches-meshes");
            OrtsTrackProfile staticGlass = glass;
            staticGlass.objectType = OrtsTrackProfile::ObjectType::Static;
            check(profileDrawsAs(glass, RenderItem::SURFACE_BLENDED, false, true)
                  && profileDrawsAs(staticGlass, RenderItem::SURFACE_BLENDED, true)
                  && profileDrawsAs(*pbrProfile, RenderItem::SURFACE_OPAQUE, false),
                  "pbr-blended-layers-in-order-or-in-two");

            // The PBR layout: positions, normals and texture coordinates kept,
            // unit tangents across the normals, the second coordinates the first.
            QVector<OrtsGeneratedProfileMesh> pbrMeshes;
            OrtsTrackProfileRenderer::buildMeshes(*pbrProfile, straight, pbrMeshes);
            bool layout = !pbrMeshes.isEmpty();
            for(const OrtsGeneratedProfileMesh &mesh : pbrMeshes){
                const QVector<float> pbr = OrtsTrackProfileRenderer::pbrVertices(mesh.vertices);
                const int count = mesh.vertices.size() / RenderItem::VNTA;
                layout = layout && pbr.size() == count * RenderItem::PBR;
                for(int v = 0; layout && v < count; ++v){
                    const float *s = mesh.vertices.constData() + v * RenderItem::VNTA;
                    const float *d = pbr.constData() + v * RenderItem::PBR;
                    const float t[3] = {d[9], d[10], d[11]};
                    const float length = std::sqrt(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]);
                    const float across = t[0] * s[3] + t[1] * s[4] + t[2] * s[5];
                    layout = std::equal(s, s + 8, d) && d[13] == s[6] && d[14] == s[7]
                            && std::abs(length - 1.0f) < 1e-3f && std::abs(across) < 1e-3f
                            && std::abs(std::abs(d[12]) - 1.0f) < 1e-6f;
                }
            }
            check(layout, "pbr-vertex-layout");
        }
    }
    check(stfProfile != nullptr
          && stfProfile->objectType == OrtsTrackProfile::ObjectType::Track
          && stfProfile->objectRole == OrtsTrackProfile::ObjectRole::Main
          && !stfProfile->objectTypeExplicit,
          "missing-object-type-defaults-to-track-main");

    QString roadSingleXml = xml;
    roadSingleXml.replace("<TrProfile ",
                          "<TrProfile ObjectType=\"ROAD SINGLE\" ");
    const QSharedPointer<OrtsTrackProfile> roadSingleXmlProfile =
            OrtsTrackProfileParser::parseXml(
                roadSingleXml, "RdXml", &xmlDiagnostics);
    check(roadSingleXmlProfile != nullptr && roadSingleXmlProfile->valid
          && roadSingleXmlProfile->id == "RdXml_single"
          && roadSingleXmlProfile->objectType
                == OrtsTrackProfile::ObjectType::Road
          && roadSingleXmlProfile->objectRole
                == OrtsTrackProfile::ObjectRole::Single,
          "parse-xml-object-type");

    const QSharedPointer<OrtsTrackProfile> badSignature =
            OrtsTrackProfileParser::parseStf("TrProfile ( )", "Bad");
    const QSharedPointer<OrtsTrackProfile> missingLod =
            OrtsTrackProfileParser::parseXml("<TrProfile Name=\"Bad\"/>", "Bad");
    QString invalidVertexXml = xml;
    invalidVertexXml.replace("Normal=\"0 1 0\"", "Normal=\"0 0 0\"");
    const QSharedPointer<OrtsTrackProfile> invalidVertex =
            OrtsTrackProfileParser::parseXml(invalidVertexXml, "BadVertex");
    check(badSignature == nullptr, "reject-stf-signature");
    check(missingLod != nullptr && !missingLod->valid, "reject-missing-lod");
    check(invalidVertex != nullptr && !invalidVertex->valid,
          "reject-invalid-vertex");

    QTemporaryDir templateDirectory;
    const QString templateObj =
            "# whitespace and unknown directives are accepted\n"
            "o test\n"
            "v  -1 0 0\n"
            "v\t1\t0\t0\n"
            "v -1 0 -1\n"
            "v 1 0 -1\n"
            "vt 0 0\nvt 1 0\nvt 0 1\nvt 1 1\n"
            "vn 0 1 0\n"
            "f 1/1/1 2/2/1 3/3/1\n"
            "f 2/2/1 4/4/1 3/3/1\n";
    const QString templateStf =
            "SIMISA@@@@@@@@@@JINX0p0t______\n"
            "TrProfile ( Name ( MeshTest ) LODMethod ( ComponentAdditive )\n"
            " LOD ( CutoffRadius ( 1000 ) LODItem ( Name ( Mixed )\n"
            "  TexName ( test.ace ) PathFrameMode ( NoRoll )\n"
            "  Polyline ( DeltaTexCoord ( 0 1 )\n"
            "   Vertex ( Position ( -1 0 ) Normal ( 0 1 0 ) TexCoord ( 0 0 ) )\n"
            "   Vertex ( Position ( 1 0 ) Normal ( 0 1 0 ) TexCoord ( 1 0 ) ) )\n"
            "  Template3D ( GenerationMode ( Sweep )\n"
            "   ShapeSelectionMode ( DeterministicRandom )\n"
            "   Shape ( mesh.obj ) Offset ( 0 0 0 ) )\n"
            " ) ) )\n";
    QSharedPointer<OrtsTrackProfile> templateProfile;
    if(templateDirectory.isValid()){
        QFile objFile(templateDirectory.path() + "/mesh.obj");
        QFile profileFile(templateDirectory.path() + "/MeshProfile.stf");
        if(objFile.open(QIODevice::WriteOnly | QIODevice::Text)){
            objFile.write(templateObj.toUtf8());
            objFile.close();
        }
        if(profileFile.open(QIODevice::WriteOnly | QIODevice::Text)){
            profileFile.write(templateStf.toUtf8());
            profileFile.close();
        }
        templateProfile = OrtsTrackProfileParser::parseFile(
                profileFile.fileName());
    }
    check(templateProfile != nullptr && templateProfile->valid
          && templateProfile->lods[0].items[0].pathFrameMode
                == OrtsProfileLodItem::PathFrameMode::NoRoll
          && templateProfile->lods[0].items[0].templates3D.size() == 1
          && templateProfile->lods[0].items[0].templates3D[0].generationMode
                == OrtsProfileTemplate3D::GenerationMode::Sweep
          && templateProfile->lods[0].items[0].templates3D[0].geometryMode
                == OrtsProfileTemplate3D::GeometryMode::Baked,
          "parse-template3d-and-frame-mode");
    QString invalidRepeatStf = templateStf;
    invalidRepeatStf.replace("GenerationMode ( Sweep )",
                             "GenerationMode ( Repeat )");
    const QSharedPointer<OrtsTrackProfile> invalidRepeat =
            OrtsTrackProfileParser::parseStf(invalidRepeatStf, "BadRepeat");
    check(invalidRepeat != nullptr && !invalidRepeat->valid,
          "reject-repeat-without-spacing");
    QString invalidSharedSweepStf = templateStf;
    invalidSharedSweepStf.replace("GenerationMode ( Sweep )",
            "GenerationMode ( Sweep ) GeometryMode ( Shared )");
    const QSharedPointer<OrtsTrackProfile> invalidSharedSweep =
            OrtsTrackProfileParser::parseStf(
                invalidSharedSweepStf, "BadSharedSweep");
    check(invalidSharedSweep != nullptr && !invalidSharedSweep->valid,
          "reject-shared-deformed-template3d");
    QString nodesPlacementStf = templateStf;
    nodesPlacementStf.replace("GenerationMode ( Sweep )",
            "GenerationMode ( Place ) Placement ( Nodes AlongPath )");
    const QSharedPointer<OrtsTrackProfile> nodesPlacementProfile =
            OrtsTrackProfileParser::parseStf(
                nodesPlacementStf, "NodesPlacement");
    check(nodesPlacementProfile != nullptr && nodesPlacementProfile->valid
          && nodesPlacementProfile->lods[0].items[0]
                .templates3D[0].placements.size() == 1
          && nodesPlacementProfile->lods[0].items[0]
                .templates3D[0].placements[0].location
                == OrtsProfileTemplate3D::PlacementLocation::Nodes,
          "parse-nodes-placement");
    QString invalidNodesFacingStf = nodesPlacementStf;
    invalidNodesFacingStf.replace("Nodes AlongPath", "Nodes Outward");
    const QSharedPointer<OrtsTrackProfile> invalidNodesFacing =
            OrtsTrackProfileParser::parseStf(
                invalidNodesFacingStf, "BadNodesFacing");
    check(invalidNodesFacing != nullptr && !invalidNodesFacing->valid,
          "reject-ambiguous-nodes-facing");
    QString endpointPlacementStf = templateStf;
    endpointPlacementStf.replace("GenerationMode ( Sweep )",
            "GenerationMode ( Place )"
            " Placement ( SpanBoth Outward )"
            " Placement ( PathBoth Inward )");
    const QSharedPointer<OrtsTrackProfile> endpointPlacementProfile =
            OrtsTrackProfileParser::parseStf(
                endpointPlacementStf, "EndpointPlacement");
    check(endpointPlacementProfile != nullptr
          && endpointPlacementProfile->valid
          && endpointPlacementProfile->lods[0].items[0]
                .templates3D[0].placements.size() == 4
          && endpointPlacementProfile->lods[0].items[0]
                .templates3D[0].placements[0].location
                == OrtsProfileTemplate3D::PlacementLocation::SpanStart
          && endpointPlacementProfile->lods[0].items[0]
                .templates3D[0].placements[1].location
                == OrtsProfileTemplate3D::PlacementLocation::SpanEnd
          && endpointPlacementProfile->lods[0].items[0]
                .templates3D[0].placements[2].location
                == OrtsProfileTemplate3D::PlacementLocation::PathStart
          && endpointPlacementProfile->lods[0].items[0]
                .templates3D[0].placements[3].location
                == OrtsProfileTemplate3D::PlacementLocation::PathEnd,
          "parse-span-and-path-endpoint-placement");
    QString legacyPlacementStf = templateStf;
    legacyPlacementStf.replace("GenerationMode ( Sweep )",
            "GenerationMode ( Place ) Placement ( Start AlongPath )");
    const QSharedPointer<OrtsTrackProfile> legacyPlacementProfile =
            OrtsTrackProfileParser::parseStf(
                legacyPlacementStf, "LegacyPlacement");
    check(legacyPlacementProfile != nullptr && !legacyPlacementProfile->valid,
          "reject-ambiguous-legacy-endpoint-placement");

    if(templateProfile != nullptr && templateProfile->valid){
        QVector<TSection> templateStraight;
        templateStraight.append(TSection(0, 0, 10.0f, 0));
        QVector<OrtsGeneratedProfileMesh> templateMeshes;
        check(OrtsTrackProfileRenderer::buildMeshes(
                    *templateProfile, templateStraight, templateMeshes)
              && templateMeshes.size() == 1
              && templateMeshes[0].vertices.size() == 594,
              "mixed-polyline-and-swept-template3d");

        OrtsTrackProfile stretchProfile = *templateProfile;
        stretchProfile.lods[0].items[0].polylines.clear();
        OrtsProfileTemplate3D &stretch =
                stretchProfile.lods[0].items[0].templates3D[0];
        QVector<OrtsGeneratedProfileMesh> sweptTextureMeshes;
        check(OrtsTrackProfileRenderer::buildMeshes(
                    stretchProfile, templateStraight, sweptTextureMeshes)
              && sweptTextureMeshes.size() == 1
              && sweptTextureMeshes[0].vertices.size() == 540
              && std::abs(sweptTextureMeshes[0].vertices[25] - 1.0f)
                    < 0.001f
              && std::abs(sweptTextureMeshes[0].vertices[511] - 10.0f)
                    < 0.001f,
              "swept-template3d-path-length-texture");

        stretch.generationMode = OrtsProfileTemplate3D::GenerationMode::Stretch;
        QVector<OrtsGeneratedProfileMesh> stretchMeshes;
        check(OrtsTrackProfileRenderer::buildMeshes(
                    stretchProfile, templateStraight, stretchMeshes)
              && stretchMeshes.size() == 1
              && stretchMeshes[0].vertices.size() == 54
              && std::abs(stretchMeshes[0].vertices[7]) < 0.001f
              && std::abs(stretchMeshes[0].vertices[16]) < 0.001f
              && std::abs(stretchMeshes[0].vertices[25] - 1.0f) < 0.001f,
              "stretched-template3d-preserved-texture");

        OrtsTrackProfile repeatProfile = stretchProfile;
        OrtsProfileTemplate3D &repeat =
                repeatProfile.lods[0].items[0].templates3D[0];
        repeat.generationMode = OrtsProfileTemplate3D::GenerationMode::Repeat;
        repeat.spacing = 2;
        repeat.phase = 1;
        QVector<OrtsGeneratedProfileMesh> repeatMeshes;
        check(OrtsTrackProfileRenderer::buildMeshes(
                    repeatProfile, templateStraight, repeatMeshes)
              && repeatMeshes.size() == 1
              && repeatMeshes[0].vertices.size() == 270,
              "repeated-template3d-spacing-and-phase");

        // Tracks task 17 step 8: repeats and distance-running texture
        // coordinates in step with the track (road) database's vector.
        {
            OrtsTrackProfile phased = repeatProfile;
            phased.lods[0].items[0].templates3D[0].spacing = 0.6f;
            phased.lods[0].items[0].templates3D[0].phase = 0.3f;
            auto onVector = [](float start, float direction) {
                OrtsProfileRoll roll;
                roll.inVector = true;
                roll.vectorStart = start;
                roll.vectorDirection = direction;
                return roll;
            };
            // Each copy's start along the piece (its mesh runs 1 m from it).
            auto copies = [&](const OrtsProfileRoll *roll, float length) {
                QVector<TSection> straight;
                straight.append(TSection(0, 0, length, 0));
                QVector<OrtsGeneratedProfileMesh> meshes;
                OrtsTrackProfileRenderer::buildMeshes(phased, straight, meshes, nullptr, 0, 0, nullptr, 0, roll);
                QVector<float> starts;
                for(const OrtsGeneratedProfileMesh &mesh : meshes)
                    for(int i = 0; i + 53 < mesh.vertices.size(); i += 54){
                        float least = 1e9f;
                        for(int v = 0; v < 6; v++)
                            least = std::min(least, mesh.vertices[i + v * 9 + 2]);
                        starts.append(least);
                    }
                std::sort(starts.begin(), starts.end());
                return starts;
            };
            auto evenly = [](const QVector<float> &starts, float first, float spacing) {
                for(int k = 0; k < starts.size(); k++)
                    if(std::abs(starts[k] - (first + k * spacing)) > 0.002f)
                        return false;
                return true;
            };
            const QVector<float> alone = copies(nullptr, 10);
            const OrtsProfileRoll a = onVector(0, 1), b = onVector(10, 1), c = onVector(20, -1);
            const QVector<float> first = copies(&a, 10), second = copies(&b, 10), against = copies(&c, 10);
            check(alone.size() == 17 && evenly(alone, 0.3f, 0.6f) && first == alone,
                  "vector-phase-none-or-first-piece-as-before");
            check(second.size() == 16 && evenly(second, 0.5f, 0.6f)
                  && std::abs((second.first() + 10) - first.last() - 0.6f) < 0.002f,
                  "vector-phase-next-piece-runs-on-over-the-joint");
            bool same = against.size() == second.size();
            for(int k = 0; same && k < against.size(); k++)
                // Each copy's origin at the same vector distance (a sleeper
                // mesh is centred on its origin).
                same = std::abs((20 - against[k]) - (10 + second[second.size() - 1 - k])) < 0.002f;
            check(same, "vector-phase-piece-against-its-vector-at-the-same-places");
            // A copy at a joint: the next piece's alone.
            const OrtsProfileRoll joined = onVector(10.5f, 1);
            const QVector<float> before = copies(&a, 10.5f), after = copies(&joined, 10);
            check(before.size() == 17 && std::abs(before.last() - 9.9f) < 0.002f
                  && !after.isEmpty() && std::abs(after.first()) < 0.002f,
                  "vector-phase-copy-at-a-joint-drawn-once");

            // The polyline's V (DeltaTexCoord 0 1) at a joint at 10.25 m.
            OrtsTrackProfile bed = *templateProfile;
            bed.lods[0].items[0].templates3D.clear();
            auto vAt = [&](const OrtsProfileRoll *roll, float length, bool atEnd) {
                QVector<TSection> straight;
                straight.append(TSection(0, 0, length, 0));
                QVector<OrtsGeneratedProfileMesh> meshes;
                OrtsTrackProfileRenderer::buildMeshes(bed, straight, meshes, nullptr, 0, 0, nullptr, 0, roll);
                float z = atEnd ? -1e9f : 1e9f, v = 0;
                for(const OrtsGeneratedProfileMesh &mesh : meshes)
                    for(int i = 0; i + 8 < mesh.vertices.size(); i += 9)
                        if(atEnd ? mesh.vertices[i + 2] > z : mesh.vertices[i + 2] < z){
                            z = mesh.vertices[i + 2];
                            v = mesh.vertices[i + 7];
                        }
                const float whole = std::floor(v);
                return v - whole;
            };
            const OrtsProfileRoll startsAt = onVector(10.25f, 1), runsBack = onVector(30.25f, -1);
            check(std::abs(vAt(&a, 10.25f, true) - 0.25f) < 0.002f && std::abs(vAt(&startsAt, 10, false) - 0.25f) < 0.002f
                  && std::abs(vAt(&runsBack, 10, false) - 0.25f) < 0.002f && std::abs(vAt(&runsBack, 10, true) - 0.25f) < 0.002f,
                  "vector-phase-texture-runs-on-over-joints");
        }

        OrtsTrackProfile placeProfile = stretchProfile;
        OrtsProfileTemplate3D &place =
                placeProfile.lods[0].items[0].templates3D[0];
        place.generationMode = OrtsProfileTemplate3D::GenerationMode::Place;
        place.placements.clear();
        OrtsProfileTemplate3D::Placement startPlacement;
        startPlacement.location =
                OrtsProfileTemplate3D::PlacementLocation::SpanStart;
        startPlacement.facing =
                OrtsProfileTemplate3D::PlacementFacing::Outward;
        OrtsProfileTemplate3D::Placement endPlacement = startPlacement;
        endPlacement.location =
                OrtsProfileTemplate3D::PlacementLocation::SpanEnd;
        place.placements = {startPlacement, endPlacement};
        QVector<OrtsGeneratedProfileMesh> placeMeshes;
        check(OrtsTrackProfileRenderer::buildMeshes(
                    placeProfile, templateStraight, placeMeshes)
              && placeMeshes.size() == 1
              && placeMeshes[0].vertices.size() == 108,
              "placed-template3d-endpoints");

        QVector<TSection> thresholdStraight;
        thresholdStraight.append(TSection(
                0, 0,
                OrtsTrackProfileRenderer::GeneratedChunkingThreshold, 0));
        QVector<OrtsGeneratedProfileMesh> thresholdMeshes;
        check(OrtsTrackProfileRenderer::buildMeshes(
                    *templateProfile, thresholdStraight, thresholdMeshes)
              && thresholdMeshes.size() == 1,
              "generated-chunk-threshold-remains-single");

        QVector<TSection> longStraight;
        longStraight.append(TSection(0, 0, 250.0f, 0));
        QVector<OrtsGeneratedProfileMesh> longMixedMeshes;
        check(OrtsTrackProfileRenderer::buildMeshes(
                    *templateProfile, longStraight, longMixedMeshes)
              && longMixedMeshes.size() == 3
              && generatedFloatCount(longMixedMeshes) == 13662,
              "generated-polyline-and-sweep-balanced-chunks");

        QVector<OrtsGeneratedProfileMesh> longStretchMeshes;
        check(OrtsTrackProfileRenderer::buildMeshes(
                    stretchProfile, longStraight, longStretchMeshes)
              && longStretchMeshes.size() == 1
              && longStretchMeshes[0].vertices.size() == 54,
              "generated-stretch-remains-unsplit");

        QVector<OrtsGeneratedProfileMesh> longRepeatMeshes;
        check(OrtsTrackProfileRenderer::buildMeshes(
                    repeatProfile, longStraight, longRepeatMeshes)
              && longRepeatMeshes.size() == 3
              && generatedFloatCount(longRepeatMeshes) == 6750,
              "generated-repeat-chunks-without-duplicates");

        QVector<OrtsGeneratedProfileMesh> longPlaceMeshes;
        check(OrtsTrackProfileRenderer::buildMeshes(
                    placeProfile, longStraight, longPlaceMeshes)
              && longPlaceMeshes.size() == 2
              && generatedFloatCount(longPlaceMeshes) == 108,
              "generated-place-boundaries-have-one-owner");

        OrtsTrackProfile mixedStretchProfile = *templateProfile;
        mixedStretchProfile.lods[0].items[0].polylines.clear();
        OrtsProfileTemplate3D mixedStretch =
                mixedStretchProfile.lods[0].items[0].templates3D[0];
        mixedStretch.generationMode =
                OrtsProfileTemplate3D::GenerationMode::Stretch;
        mixedStretchProfile.lods[0].items[0].templates3D.append(
                mixedStretch);
        QVector<OrtsGeneratedProfileMesh> mixedStretchMeshes;
        check(OrtsTrackProfileRenderer::buildMeshes(
                    mixedStretchProfile, longStraight, mixedStretchMeshes)
              && mixedStretchMeshes.size() == 4
              && generatedFloatCount(mixedStretchMeshes) == 13554,
              "generated-mixed-sweep-chunks-and-unsplit-stretch");

        auto verticalRange = [](const QVector<OrtsGeneratedProfileMesh> &meshes) {
            float minimum = std::numeric_limits<float>::max();
            float maximum = -std::numeric_limits<float>::max();
            for(const OrtsGeneratedProfileMesh &mesh : meshes){
                for(int index = 1; index < mesh.vertices.size(); index += 9){
                    minimum = std::min(minimum, mesh.vertices[index]);
                    maximum = std::max(maximum, mesh.vertices[index]);
                }
            }
            return maximum - minimum;
        };
        ProceduralPathTransform bankedPath;
        bankedPath.enabled = true;
        Quat::rotateZ(bankedPath.rotation, bankedPath.rotation, 0.3f);
        OrtsTrackProfile fullFrameProfile = repeatProfile;
        fullFrameProfile.lods[0].items[0].pathFrameMode =
                OrtsProfileLodItem::PathFrameMode::Full;
        OrtsTrackProfile noRollFrameProfile = fullFrameProfile;
        noRollFrameProfile.lods[0].items[0].pathFrameMode =
                OrtsProfileLodItem::PathFrameMode::NoRoll;
        QVector<OrtsGeneratedProfileMesh> fullFrameMeshes;
        QVector<OrtsGeneratedProfileMesh> noRollFrameMeshes;
        const bool frameModesBuilt = OrtsTrackProfileRenderer::buildMeshes(
                    fullFrameProfile, templateStraight, fullFrameMeshes,
                    nullptr, 0, 0, &bankedPath)
                && OrtsTrackProfileRenderer::buildMeshes(
                    noRollFrameProfile, templateStraight, noRollFrameMeshes,
                    nullptr, 0, 0, &bankedPath);
        check(frameModesBuilt
              && verticalRange(fullFrameMeshes) > 0.5f
              && verticalRange(noRollFrameMeshes) < 0.001f,
              "template3d-no-roll-frame");

        ProceduralPathTransform pitchedPathForMesh;
        pitchedPathForMesh.enabled = true;
        Quat::rotateX(pitchedPathForMesh.rotation,
                      pitchedPathForMesh.rotation, 0.3f);
        OrtsTrackProfile pitchedMeshProfile = placeProfile;
        pitchedMeshProfile.lods[0].items[0].templates3D[0].placements = {
            startPlacement
        };
        pitchedMeshProfile.lods[0].items[0].pathFrameMode =
                OrtsProfileLodItem::PathFrameMode::NoRoll;
        OrtsTrackProfile uprightMeshProfile = pitchedMeshProfile;
        uprightMeshProfile.lods[0].items[0].pathFrameMode =
                OrtsProfileLodItem::PathFrameMode::Upright;
        QVector<OrtsGeneratedProfileMesh> pitchedMeshMeshes;
        QVector<OrtsGeneratedProfileMesh> uprightMeshMeshes;
        const bool uprightModesBuilt = OrtsTrackProfileRenderer::buildMeshes(
                    pitchedMeshProfile, templateStraight, pitchedMeshMeshes,
                    nullptr, 0, 0, &pitchedPathForMesh)
                && OrtsTrackProfileRenderer::buildMeshes(
                    uprightMeshProfile, templateStraight, uprightMeshMeshes,
                    nullptr, 0, 0, &pitchedPathForMesh);
        check(uprightModesBuilt
              && verticalRange(pitchedMeshMeshes) > 0.2f
              && verticalRange(uprightMeshMeshes) < 0.001f,
              "template3d-upright-frame");

        QVector<TSection> templateCurve;
        templateCurve.append(TSection(
                0, 1, (float)M_PI / 2.0f, 10.0f));
        QVector<OrtsGeneratedProfileMesh> curvedTemplateMeshes;
        bool curvedTemplateFinite = OrtsTrackProfileRenderer::buildMeshes(
                *templateProfile, templateCurve, curvedTemplateMeshes)
                && !curvedTemplateMeshes.isEmpty();
        for(const OrtsGeneratedProfileMesh &mesh : curvedTemplateMeshes){
            for(float value : mesh.vertices)
                curvedTemplateFinite = curvedTemplateFinite
                        && std::isfinite(value);
        }
        check(curvedTemplateFinite, "curved-template3d-finite");

        QVector<ComplexLinePoint> rulerPoints(3);
        Vec3::set(rulerPoints[0].position, 100, 5, 200);
        Vec3::set(rulerPoints[1].position, 100, 5, 210);
        Vec3::set(rulerPoints[2].position, 110, 5, 210);
        ComplexLine rulerLine;
        rulerLine.init(rulerPoints);
        ComplexLineFrame rulerStart;
        ComplexLineFrame rulerCorner;
        ComplexLineFrame rulerEnd;
        ComplexLineFrame firstSpanEnd;
        ComplexLineFrame averagedCorner;
        ComplexLineFrame secondSpanStart;
        const bool rulerFramesBuilt = rulerLine.getFrame(rulerStart, 0)
                && rulerLine.getFrame(rulerCorner, 10, 2)
                && rulerLine.getFrame(rulerEnd, 20)
                && rulerLine.getSpanFrame(firstSpanEnd, 0, true)
                && rulerLine.getNodeFrame(averagedCorner, 1)
                && rulerLine.getSpanFrame(secondSpanStart, 1, false);
        check(rulerFramesBuilt
              && std::abs(rulerLine.getLength() - 20) < 0.001f
              && rulerLine.getNodeDistances().size() == 3
              && std::abs(rulerLine.getNodeDistances()[1] - 10) < 0.001f
              && std::abs(rulerStart.position[0]) < 0.001f
              && std::abs(rulerStart.position[2]) < 0.001f
              && std::abs(rulerStart.forward[2] - 1) < 0.001f
              && std::abs(rulerCorner.position[0]) < 0.001f
              && std::abs(rulerCorner.position[2] - 8) < 0.001f
              && std::abs(rulerCorner.forward[0] - 1) < 0.001f
              && std::abs(rulerEnd.position[0] - 10) < 0.001f
              && std::abs(rulerEnd.position[2] - 10) < 0.001f
              && std::abs(firstSpanEnd.forward[2] - 1) < 0.001f
              && std::abs(firstSpanEnd.forward[0]) < 0.001f
              && std::abs(averagedCorner.forward[0]
                    - std::sqrt(0.5f)) < 0.001f
              && std::abs(averagedCorner.forward[2]
                    - std::sqrt(0.5f)) < 0.001f
              && std::abs(secondSpanStart.forward[0] - 1) < 0.001f
              && std::abs(secondSpanStart.forward[2]) < 0.001f,
              "complex-line-multispan-frames");

        OrtsTrackProfile rulerStretchProfile = stretchProfile;
        rulerStretchProfile.lods[0].items[0].templates3D[0].generationMode =
                OrtsProfileTemplate3D::GenerationMode::Stretch;
        QVector<OrtsGeneratedProfileMesh> rulerStretchMeshes;
        bool rulerStretchFinite = OrtsTrackProfileRenderer::buildMeshes(
                rulerStretchProfile, rulerLine, rulerStretchMeshes)
                && rulerStretchMeshes.size() == 2
                && rulerStretchMeshes[0].vertices.size() == 54
                && rulerStretchMeshes[1].vertices.size() == 54;
        bool rulerStretchCornerJoined = rulerStretchFinite;
        for(const OrtsGeneratedProfileMesh &mesh : rulerStretchMeshes){
            for(float value : mesh.vertices)
                rulerStretchFinite = rulerStretchFinite
                        && std::isfinite(value);
        }
        if(rulerStretchCornerJoined){
            for(int axis = 0; axis < 3; axis++)
                rulerStretchCornerJoined = rulerStretchCornerJoined
                        && std::abs(
                            rulerStretchMeshes[0].vertices[18 + axis]
                            - rulerStretchMeshes[1].vertices[axis]) < 0.001f;
            rulerStretchCornerJoined = rulerStretchCornerJoined
                    && std::abs(rulerStretchMeshes[0].vertices[18]
                        - std::sqrt(0.5f)) < 0.001f
                    && std::abs(rulerStretchMeshes[0].vertices[20]
                        - (10.0f - std::sqrt(0.5f))) < 0.001f;
        }
        check(rulerStretchFinite && rulerStretchCornerJoined,
              "ruler-multispan-stretched-template3d");

        OrtsTrackProfile rulerPlaceProfile = rulerStretchProfile;
        OrtsProfileTemplate3D &rulerPlace =
                rulerPlaceProfile.lods[0].items[0].templates3D[0];
        rulerPlace.generationMode =
                OrtsProfileTemplate3D::GenerationMode::Place;
        rulerPlace.placements = {startPlacement};
        QVector<OrtsGeneratedProfileMesh> rulerPlaceMeshes;
        check(OrtsTrackProfileRenderer::buildMeshes(
                    rulerPlaceProfile, rulerLine, rulerPlaceMeshes)
              && rulerPlaceMeshes.size() == 2
              && rulerPlaceMeshes[0].vertices.size() == 54
              && rulerPlaceMeshes[1].vertices.size() == 54,
              "ruler-multispan-placed-template3d");

        rulerPlace.geometryMode =
                OrtsProfileTemplate3D::GeometryMode::Shared;
        QVector<OrtsGeneratedProfileMesh> sharedPlaceBakedMeshes;
        QVector<OrtsGeneratedProfileSharedMesh> sharedPlaceMeshes;
        const bool sharedPlaceBuilt = OrtsTrackProfileRenderer::buildMeshes(
                    rulerPlaceProfile, rulerLine, sharedPlaceBakedMeshes,
                    nullptr, 0, &sharedPlaceMeshes)
              && sharedPlaceBakedMeshes.isEmpty()
              && sharedPlaceMeshes.size() == 1
              && sharedPlaceMeshes[0].vertices.size() == 54
              && sharedPlaceMeshes[0].transforms.size() == 2;
        bool sharedPlaceMatchesBaked = sharedPlaceBuilt;
        if(sharedPlaceMatchesBaked){
            const OrtsGeneratedProfileSharedMesh &shared =
                    sharedPlaceMeshes[0];
            for(int span = 0; span < 2; span++){
                const std::array<float, 16> &matrix =
                        shared.transforms[span];
                const float *source = shared.vertices.constData();
                const float transformed[3] = {
                    matrix[0] * source[0] + matrix[4] * source[1]
                            + matrix[8] * source[2] + matrix[12],
                    matrix[1] * source[0] + matrix[5] * source[1]
                            + matrix[9] * source[2] + matrix[13],
                    matrix[2] * source[0] + matrix[6] * source[1]
                            + matrix[10] * source[2] + matrix[14]
                };
                for(int axis = 0; axis < 3; axis++)
                    sharedPlaceMatchesBaked = sharedPlaceMatchesBaked
                            && std::abs(transformed[axis]
                                - rulerPlaceMeshes[span].vertices[axis])
                                    < 0.001f;
            }
        }
        check(sharedPlaceBuilt && sharedPlaceMatchesBaked,
              "ruler-shared-place-reuses-source-mesh");

        OrtsProfileTemplate3D::Placement pathStartPlacement;
        pathStartPlacement.location =
                OrtsProfileTemplate3D::PlacementLocation::PathStart;
        pathStartPlacement.facing =
                OrtsProfileTemplate3D::PlacementFacing::AlongPath;
        OrtsProfileTemplate3D::Placement pathEndPlacement =
                pathStartPlacement;
        pathEndPlacement.location =
                OrtsProfileTemplate3D::PlacementLocation::PathEnd;
        rulerPlace.placements = {pathStartPlacement, pathEndPlacement};
        rulerPlace.geometryMode =
                OrtsProfileTemplate3D::GeometryMode::Baked;
        QVector<OrtsGeneratedProfileMesh> pathEndpointBakedMeshes;
        const bool pathEndpointBakedBuilt =
                OrtsTrackProfileRenderer::buildMeshes(
                    rulerPlaceProfile, rulerLine, pathEndpointBakedMeshes)
              && pathEndpointBakedMeshes.size() == 2
              && generatedFloatCount(pathEndpointBakedMeshes) == 108;
        rulerPlace.geometryMode =
                OrtsProfileTemplate3D::GeometryMode::Shared;
        QVector<OrtsGeneratedProfileMesh> pathEndpointSharedBakedMeshes;
        QVector<OrtsGeneratedProfileSharedMesh> pathEndpointSharedMeshes;
        const bool pathEndpointSharedBuilt =
                OrtsTrackProfileRenderer::buildMeshes(
                    rulerPlaceProfile, rulerLine,
                    pathEndpointSharedBakedMeshes, nullptr, 0,
                    &pathEndpointSharedMeshes)
              && pathEndpointSharedBakedMeshes.isEmpty()
              && pathEndpointSharedMeshes.size() == 1
              && pathEndpointSharedMeshes[0].transforms.size() == 2;
        bool pathEndpointFramesCorrect = pathEndpointSharedBuilt;
        if(pathEndpointFramesCorrect){
            const QVector<std::array<float, 16>> &transforms =
                    pathEndpointSharedMeshes[0].transforms;
            pathEndpointFramesCorrect =
                    std::abs(transforms[0][12]) < 0.001f
                    && std::abs(transforms[0][14]) < 0.001f
                    && std::abs(transforms[0][8]) < 0.001f
                    && std::abs(transforms[0][10] - 1) < 0.001f
                    && std::abs(transforms[1][12] - 10) < 0.001f
                    && std::abs(transforms[1][14] - 10) < 0.001f
                    && std::abs(transforms[1][8] - 1) < 0.001f
                    && std::abs(transforms[1][10]) < 0.001f;
        }
        check(pathEndpointBakedBuilt && pathEndpointSharedBuilt
                && pathEndpointFramesCorrect,
              "ruler-path-endpoints-place-once-on-complete-multiline");

        OrtsProfileTemplate3D::Placement nodesPlacement;
        nodesPlacement.location =
                OrtsProfileTemplate3D::PlacementLocation::Nodes;
        nodesPlacement.facing =
                OrtsProfileTemplate3D::PlacementFacing::AlongPath;
        rulerPlace.placements = {nodesPlacement};
        QVector<OrtsGeneratedProfileMesh> nodesBakedMeshes;
        rulerPlace.geometryMode =
                OrtsProfileTemplate3D::GeometryMode::Baked;
        const bool nodesBakedBuilt = OrtsTrackProfileRenderer::buildMeshes(
                    rulerPlaceProfile, rulerLine, nodesBakedMeshes)
              && nodesBakedMeshes.size() == 2
              && nodesBakedMeshes[0].vertices.size() == 54
              && nodesBakedMeshes[1].vertices.size() == 108;
        rulerPlace.geometryMode =
                OrtsProfileTemplate3D::GeometryMode::Shared;
        QVector<OrtsGeneratedProfileMesh> nodesSharedBakedMeshes;
        QVector<OrtsGeneratedProfileSharedMesh> nodesSharedMeshes;
        const bool nodesSharedBuilt = OrtsTrackProfileRenderer::buildMeshes(
                    rulerPlaceProfile, rulerLine, nodesSharedBakedMeshes,
                    nullptr, 0, &nodesSharedMeshes)
              && nodesSharedBakedMeshes.isEmpty()
              && nodesSharedMeshes.size() == 1
              && nodesSharedMeshes[0].transforms.size() == 3;
        bool nodesFramesCorrect = nodesSharedBuilt;
        if(nodesFramesCorrect){
            const QVector<std::array<float, 16>> &transforms =
                    nodesSharedMeshes[0].transforms;
            nodesFramesCorrect =
                    std::abs(transforms[0][12]) < 0.001f
                    && std::abs(transforms[0][14]) < 0.001f
                    && std::abs(transforms[0][8]) < 0.001f
                    && std::abs(transforms[0][10] - 1) < 0.001f
                    && std::abs(transforms[1][12]) < 0.001f
                    && std::abs(transforms[1][14] - 10) < 0.001f
                    && std::abs(transforms[1][8]
                        - std::sqrt(0.5f)) < 0.001f
                    && std::abs(transforms[1][10]
                        - std::sqrt(0.5f)) < 0.001f
                    && std::abs(transforms[2][12] - 10) < 0.001f
                    && std::abs(transforms[2][14] - 10) < 0.001f
                    && std::abs(transforms[2][8] - 1) < 0.001f
                    && std::abs(transforms[2][10]) < 0.001f;
        }
        check(nodesBakedBuilt && nodesSharedBuilt && nodesFramesCorrect,
              "ruler-nodes-place-once-with-averaged-corner-frame");

        OrtsTrackProfile rulerRepeatProfile = rulerStretchProfile;
        OrtsProfileTemplate3D &rulerRepeat =
                rulerRepeatProfile.lods[0].items[0].templates3D[0];
        rulerRepeat.generationMode =
                OrtsProfileTemplate3D::GenerationMode::Repeat;
        rulerRepeat.spacing = 5;
        rulerRepeat.phase = 0;
        QVector<OrtsGeneratedProfileMesh> rulerRepeatMeshes;
        check(OrtsTrackProfileRenderer::buildMeshes(
                    rulerRepeatProfile, rulerLine, rulerRepeatMeshes)
              && rulerRepeatMeshes.size() == 2
              && rulerRepeatMeshes[0].vertices.size() == 108
              && rulerRepeatMeshes[1].vertices.size() == 162,
              "ruler-repeat-boundary-has-one-owner");

        QVector<ComplexLinePoint> longRulerPoints(2);
        Vec3::set(longRulerPoints[0].position, 0, 0, 0);
        Vec3::set(longRulerPoints[1].position, 0, 0, 250);
        ComplexLine longRulerLine;
        longRulerLine.init(longRulerPoints);
        QVector<OrtsGeneratedProfileMesh> longRulerMixedMeshes;
        check(OrtsTrackProfileRenderer::buildMeshes(
                    *templateProfile, longRulerLine,
                    longRulerMixedMeshes)
              && longRulerMixedMeshes.size() == 3
              && generatedFloatCount(longRulerMixedMeshes) == 13662,
              "ruler-long-span-chunks-non-stretch-geometry");
        QVector<OrtsGeneratedProfileMesh> longRulerStretchMeshes;
        check(OrtsTrackProfileRenderer::buildMeshes(
                    rulerStretchProfile, longRulerLine,
                    longRulerStretchMeshes)
              && longRulerStretchMeshes.size() == 1
              && longRulerStretchMeshes[0].vertices.size() == 54,
              "ruler-long-stretch-span-remains-unsplit");

        QVector<ComplexLinePoint> longMultispanRulerPoints(3);
        Vec3::set(longMultispanRulerPoints[0].position, 0, 0, 0);
        Vec3::set(longMultispanRulerPoints[1].position, 0, 0, 125);
        Vec3::set(longMultispanRulerPoints[2].position, 125, 0, 125);
        ComplexLine longMultispanRulerLine;
        longMultispanRulerLine.init(longMultispanRulerPoints);
        rulerPlace.placements = {pathStartPlacement, pathEndPlacement};
        rulerPlace.geometryMode =
                OrtsProfileTemplate3D::GeometryMode::Baked;
        QVector<OrtsGeneratedProfileMesh> longPathEndpointMeshes;
        check(OrtsTrackProfileRenderer::buildMeshes(
                    rulerPlaceProfile, longMultispanRulerLine,
                    longPathEndpointMeshes)
              && longPathEndpointMeshes.size() == 2
              && generatedFloatCount(longPathEndpointMeshes) == 108,
              "ruler-long-chunked-path-endpoints-remain-unique");

        QVector<TSection> overLimitTrack;
        overLimitTrack.append(TSection(
                0, 0,
                OrtsTrackProfileRenderer::MaximumGeneratedPathLength + 1,
                0));
        QVector<OrtsGeneratedProfileMesh> overLimitTrackMeshes;
        QStringList overLimitTrackDiagnostics;
        check(OrtsTrackProfileRenderer::buildMeshes(
                    rulerPlaceProfile, overLimitTrack,
                    overLimitTrackMeshes, &overLimitTrackDiagnostics)
              && !overLimitTrackMeshes.isEmpty()
              && generatedFloatCount(overLimitTrackMeshes) == 54
              && overLimitTrackDiagnostics.join(' ').contains(
                    "truncated to the 2048 m safety limit"),
              "truncate-over-limit-track-without-false-path-end");

        QVector<ComplexLinePoint> overLimitRulerPoints(2);
        Vec3::set(overLimitRulerPoints[0].position, 0, 0, 0);
        Vec3::set(overLimitRulerPoints[1].position, 0, 0,
                OrtsTrackProfileRenderer::MaximumGeneratedPathLength + 1);
        ComplexLine overLimitRulerLine;
        overLimitRulerLine.init(overLimitRulerPoints);
        QVector<OrtsGeneratedProfileMesh> overLimitRulerMeshes;
        QStringList overLimitRulerDiagnostics;
        check(OrtsTrackProfileRenderer::buildMeshes(
                    rulerPlaceProfile, overLimitRulerLine,
                    overLimitRulerMeshes, &overLimitRulerDiagnostics)
              && !overLimitRulerMeshes.isEmpty()
              && generatedFloatCount(overLimitRulerMeshes) == 54
              && overLimitRulerDiagnostics.join(' ').contains(
                    "truncated to the 2048 m safety limit"),
              "truncate-over-limit-ruler-without-false-path-end");
    }

    if(templateDirectory.isValid()){
        QFile malformedFile(templateDirectory.path() + "/malformed.obj");
        if(malformedFile.open(QIODevice::WriteOnly | QIODevice::Text)){
            malformedFile.write("v 0 0 0\nvt 0 0\nvn 0 1 0\n"
                                "f 1/1/1 2/1/1 1/1/1\n");
            malformedFile.close();
        }
        const ObjFile malformed(malformedFile.fileName());
        check(!malformed.valid && malformed.points.isEmpty(),
              "reject-malformed-template-obj");
    }

    if(xmlProfile != nullptr){
        QVector<TSection> straight;
        straight.append(TSection(0, 0, 10.0f, 0));
        QVector<OrtsGeneratedProfileMesh> straightMeshes;
        QStringList renderDiagnostics;
        check(OrtsTrackProfileRenderer::buildMeshes(
                      *xmlProfile, straight, straightMeshes, &renderDiagnostics)
              && straightMeshes.size() == 1
              && straightMeshes[0].vertices.size() == 54
              && std::abs(straightMeshes[0].vertices[8] - 1.0f) < 0.001f
              && std::abs(straightMeshes[0].bounds[0] - 1.0f) < 0.001f
              && std::abs(straightMeshes[0].bounds[1] + 1.0f) < 0.001f
              && std::abs(straightMeshes[0].bounds[4] - 10.0f) < 0.001f,
              "straight-geometry");
        bool profileBasisHandedness = false;
        if(!straightMeshes.isEmpty()){
            bool sourceLeftUvFound = false;
            bool sourceRightUvFound = false;
            const QVector<float> &vertices = straightMeshes[0].vertices;
            for(int i = 0; i < vertices.size(); i += 9){
                sourceLeftUvFound = sourceLeftUvFound
                        || (std::abs(vertices[i] - 1.0f) < 0.001f
                            && std::abs(vertices[i + 6]) < 0.001f);
                sourceRightUvFound = sourceRightUvFound
                        || (std::abs(vertices[i] + 1.0f) < 0.001f
                            && std::abs(vertices[i + 6] - 1.0f) < 0.001f);
            }
            profileBasisHandedness = sourceLeftUvFound && sourceRightUvFound;
        }
        check(profileBasisHandedness,
              "orts-minus-z-to-tsre-plus-z-profile-basis");
        bool counterClockwiseTopFace = false;
        if(!straightMeshes.isEmpty()
                && straightMeshes[0].vertices.size() >= 27){
            const QVector<float> &vertices = straightMeshes[0].vertices;
            const float abX = vertices[9] - vertices[0];
            const float abZ = vertices[11] - vertices[2];
            const float acX = vertices[18] - vertices[0];
            const float acZ = vertices[20] - vertices[2];
            const float normalY = abZ * acX - abX * acZ;
            counterClockwiseTopFace = normalY > 0;
        }
        check(counterClockwiseTopFace,
              "profile-basis-keeps-opengl-front-face");
        // Known light models (OptSpecular0 here) are drawn as S files draw
        // them, and PositionControl is applied (task tracks 16): no
        // diagnostic.
        check(!renderDiagnostics.join(' ').contains("PositionControl")
              && !renderDiagnostics.join(' ').contains("LightModelName"),
              "compatibility-diagnostics");

        OrtsTrackProfile blendedProfile = *xmlProfile;
        blendedProfile.lods[0].items[0].shaderName = "BlendATexDiff";
        QVector<OrtsGeneratedProfileMesh> blendedMeshes;
        check(OrtsTrackProfileRenderer::buildMeshes(
                      blendedProfile, straight, blendedMeshes)
              && blendedMeshes.size() == 1
              && blendedMeshes[0].materialPass
                    == OrtsGeneratedProfileMesh::MaterialPass::Blended
              && std::abs(blendedMeshes[0].vertices[8] + 1.0f / 255.0f)
                    < 0.001f,
              "blendatex-transparent-cutoff");

        OrtsTrackProfile alphaTestProfile = blendedProfile;
        alphaTestProfile.lods[0].items[0].alphaTestMode = 1;
        QVector<OrtsGeneratedProfileMesh> alphaTestMeshes;
        check(OrtsTrackProfileRenderer::buildMeshes(
                      alphaTestProfile, straight, alphaTestMeshes)
              && alphaTestMeshes.size() == 1
              && alphaTestMeshes[0].materialPass
                    == OrtsGeneratedProfileMesh::MaterialPass::AlphaTest
              && std::abs(alphaTestMeshes[0].vertices[8] + 0.51f) < 0.001f,
              "alpha-test-cutoff");
        // A static profile's flat layer, and a track profile's upright one
        // (a fence across the 2 m it stands), stay in the blended pass.
        OrtsTrackProfile staticBlended = blendedProfile;
        staticBlended.objectType = OrtsTrackProfile::ObjectType::Static;
        OrtsTrackProfile uprightBlended = blendedProfile;
        for(OrtsProfilePolyline &line : uprightBlended.lods[0].items[0].polylines)
            for(int v = 0; v < line.vertices.size(); ++v){
                line.vertices[v].position[0] = 1.0f;
                line.vertices[v].position[1] = 2.0f * v;
            }
        check(profileDrawsAs(*xmlProfile, RenderItem::SURFACE_OPAQUE, false)
              && profileDrawsAs(blendedProfile, RenderItem::SURFACE_BLENDED, false, true)
              && profileDrawsAs(staticBlended, RenderItem::SURFACE_BLENDED, false)
              && profileDrawsAs(uprightBlended, RenderItem::SURFACE_BLENDED, false)
              && profileDrawsAs(alphaTestProfile, RenderItem::SURFACE_ALPHA_TEST, false),
              "layers-drawn-in-their-passes");

        OrtsTrackProfile replacementProfile = *xmlProfile;
        replacementProfile.lodMethod =
                OrtsTrackProfile::LodMethod::CompleteReplacement;
        OrtsProfileLod secondLod = replacementProfile.lods.first();
        secondLod.cutoffRadius = 2400;
        replacementProfile.lods.append(secondLod);
        QVector<OrtsGeneratedProfileMesh> replacementMeshes;
        check(OrtsTrackProfileRenderer::buildMeshes(
                      replacementProfile, straight, replacementMeshes)
              && replacementMeshes.size() == 2
              && replacementMeshes[0].minimumDistance < 0
              && std::abs(replacementMeshes[0].maximumDistance - 1200) < 0.001f
              && std::abs(replacementMeshes[1].minimumDistance - 1200) < 0.001f
              && std::abs(replacementMeshes[1].maximumDistance - 2400) < 0.001f,
              "replacement-lod-ranges");

        QVector<TSection> curves;
        curves.append(TSection(0, 1, (float)M_PI / 2.0f, 100.0f));
        QVector<OrtsGeneratedProfileMesh> curveMeshes;
        bool finite = OrtsTrackProfileRenderer::buildMeshes(
                *xmlProfile, curves, curveMeshes) && !curveMeshes.isEmpty();
        if(finite){
            for(const OrtsGeneratedProfileMesh &mesh : curveMeshes)
                for(float value : mesh.vertices)
                    finite = finite && std::isfinite(value);
        }
        check(finite && generatedFloatCount(curveMeshes) > 54,
              "curve-subdivision");
        bool endpointFound = false;
        if(finite){
            for(const OrtsGeneratedProfileMesh &mesh : curveMeshes){
                const QVector<float> &vertices = mesh.vertices;
                for(int i = 0; i < vertices.size(); i += 9){
                    if(std::abs(vertices[i] + 100.0f) < 0.01f
                            && std::abs(vertices[i + 2] - 100.0f) < 1.01f){
                        endpointFound = true;
                        break;
                    }
                }
            }
        }
        check(endpointFound, "curve-endpoint");

        // ComplexLine reports its TSection yaw using TSRE's object-transform
        // convention. A swept cross-section must keep each X-side at a
        // constant radius instead of twisting from the outside of the curve
        // to the inside.
        bool constantCurveSides = false;
        if(finite){
            bool outerEndpointFound = false;
            bool innerEndpointFound = false;
            for(const OrtsGeneratedProfileMesh &mesh : curveMeshes){
                const QVector<float> &vertices = mesh.vertices;
                for(int i = 0; i < vertices.size(); i += 9){
                    const float x = vertices[i];
                    const float z = vertices[i + 2];
                    const float textureU = vertices[i + 6];
                    outerEndpointFound = outerEndpointFound
                            || (std::abs(x + 100.0f) < 0.01f
                                && std::abs(z - 101.0f) < 0.01f
                                && std::abs(textureU) < 0.01f);
                    innerEndpointFound = innerEndpointFound
                            || (std::abs(x + 100.0f) < 0.01f
                                && std::abs(z - 99.0f) < 0.01f
                                && std::abs(textureU - 1.0f) < 0.01f);
                }
            }
            constantCurveSides = outerEndpointFound && innerEndpointFound;
        }
        check(constantCurveSides, "curve-cross-section-handedness");

        // DynTrack objects carry their complete MSTS orientation in the
        // world quaternion. Procedural profiles draw with yaw only and bake
        // the residual rotation into the path. The cross-section must then
        // be rebuilt against global up instead of inheriting the bank of the
        // object's original rigid X/Z plane.
        ProceduralPathTransform pitchedPath;
        pitchedPath.enabled = true;
        pitchedPath.uprightCrossSections = true;
        Quat::rotateX(pitchedPath.rotation, pitchedPath.rotation, 0.12f);
        QVector<OrtsGeneratedProfileMesh> pitchedCurveMeshes;
        const bool pitchedCurveBuilt = OrtsTrackProfileRenderer::buildMeshes(
                *xmlProfile, curves, pitchedCurveMeshes,
                nullptr, 0, 0, &pitchedPath)
                && !pitchedCurveMeshes.isEmpty();
        bool pitchedCurveUpright = false;
        if(pitchedCurveBuilt) {
            const float endpointV = 0.2f * curves[0].getDlugosc();
            float left[3] = {0, 0, 0};
            float right[3] = {0, 0, 0};
            bool leftFound = false;
            bool rightFound = false;
            for(const OrtsGeneratedProfileMesh &mesh : pitchedCurveMeshes){
                const QVector<float> &vertices = mesh.vertices;
                for(int i = 0; i < vertices.size(); i += 9) {
                    if(std::abs(vertices[i + 7] - endpointV) > 0.001f)
                        continue;
                    if(!leftFound && std::abs(vertices[i + 6]) < 0.001f) {
                        Vec3::copy(left, vertices.constData() + i);
                        leftFound = true;
                    }
                    if(!rightFound
                            && std::abs(vertices[i + 6] - 1.0f) < 0.001f) {
                        Vec3::copy(right, vertices.constData() + i);
                        rightFound = true;
                    }
                }
            }
            float expectedCenter[3] = {-100.0f, 0.0f, 100.0f};
            Vec3::transformQuat(expectedCenter, expectedCenter,
                    pitchedPath.rotation);
            pitchedCurveUpright = leftFound && rightFound
                    && std::abs(left[1] - right[1]) < 0.001f
                    && std::abs(0.5f * (left[0] + right[0])
                                - expectedCenter[0]) < 0.01f
                    && std::abs(0.5f * (left[1] + right[1])
                                - expectedCenter[1] - 0.2f) < 0.01f
                    && std::abs(0.5f * (left[2] + right[2])
                                - expectedCenter[2]) < 0.01f;
        }
        check(pitchedCurveUpright,
              "baked-pitch-keeps-curve-cross-section-upright");

        float dynTrackQuaternion[4] = {0, 0, 0, 1};
        constexpr float bakedTestYaw = 0.73f;
        Quat::rotateY(dynTrackQuaternion, dynTrackQuaternion,
                -bakedTestYaw);
        Quat::rotateX(dynTrackQuaternion, dynTrackQuaternion, 0.12f);
        const ProceduralPathTransform dynTrackTransform =
                ProceduralPath::bakedObjectTransform(
                    dynTrackQuaternion, bakedTestYaw);
        float basisFlip[4] = {0, 0, 0, 1};
        Quat::rotateY(basisFlip, basisFlip, -(float)M_PI);
        float fullFinal[4];
        Quat::multiply(fullFinal, dynTrackQuaternion, basisFlip);
        float yawOnly[4] = {0, 0, 0, 1};
        Quat::rotateY(yawOnly, yawOnly, -bakedTestYaw);
        float yawFinal[4];
        Quat::multiply(yawFinal, yawOnly, basisFlip);
        float fullResult[3] = {3.0f, 1.0f, 7.0f};
        float bakedResult[3] = {3.0f, 1.0f, 7.0f};
        Vec3::transformQuat(fullResult, fullResult, fullFinal);
        Vec3::transformQuat(bakedResult, bakedResult,
                const_cast<float*>(dynTrackTransform.rotation));
        Vec3::transformQuat(bakedResult, bakedResult, yawFinal);
        check(dynTrackTransform.enabled
              && Vec3::distance(fullResult, bakedResult) < 0.0001f,
              "baked-dyntrack-transform-preserves-world-position");

        // Native TSRE templates convert their rebuilt right/up/forward frame
        // back to a quaternion before transforming source ObjFile vertices.
        // A transposed basis reverses curve yaw while remaining difficult to
        // spot on a straight, so verify both lateral and forward axes here.
        float nativeAngles[3] = {(float)M_PI, -0.67f, 0};
        float nativeFrame[4];
        Quat::fromRotationXYZ(nativeFrame, nativeAngles);
        float nativeRight[3] = {1, 0, 0};
        float nativeUp[3] = {0, 1, 0};
        float nativeForward[3] = {0, 0, 1};
        Vec3::transformQuat(nativeRight, nativeRight, nativeFrame);
        Vec3::transformQuat(nativeUp, nativeUp, nativeFrame);
        Vec3::transformQuat(nativeForward, nativeForward, nativeFrame);
        float rebuiltNativeFrame[4];
        const bool nativeFrameBuilt = ProceduralPath::quaternionFromBasis(
                rebuiltNativeFrame, nativeRight, nativeUp, nativeForward);
        float rebuiltRight[3] = {1, 0, 0};
        float rebuiltForward[3] = {0, 0, 1};
        Vec3::transformQuat(rebuiltRight, rebuiltRight, rebuiltNativeFrame);
        Vec3::transformQuat(rebuiltForward, rebuiltForward,
                rebuiltNativeFrame);
        check(nativeFrameBuilt
              && Vec3::distance(nativeRight, rebuiltRight) < 0.0001f
              && Vec3::distance(nativeForward, rebuiltForward) < 0.0001f,
              "native-procedural-basis-keeps-curve-handedness");

        QVector<OrtsGeneratedProfileMesh> apronMeshes;
        bool endApron = OrtsTrackProfileRenderer::buildMeshes(
                *xmlProfile, curves, apronMeshes, nullptr, 0.25f, 0.002f)
                && !apronMeshes.isEmpty();
        bool exactApronEndpointFound = false;
        bool loweredApronEndpointFound = false;
        if(endApron){
            for(const OrtsGeneratedProfileMesh &mesh : apronMeshes){
                const QVector<float> &vertices = mesh.vertices;
                for(int i = 0; i < vertices.size(); i += 9){
                    const float x = vertices[i];
                    const float y = vertices[i + 1];
                    exactApronEndpointFound = exactApronEndpointFound
                            || (std::abs(x + 100.0f) < 0.001f
                                && std::abs(y - 0.2f) < 0.0001f);
                    loweredApronEndpointFound = loweredApronEndpointFound
                            || (std::abs(x + 100.25f) < 0.001f
                                && std::abs(y - 0.198f) < 0.0001f);
                }
            }
        }
        check(endApron && exactApronEndpointFound
              && loweredApronEndpointFound,
              "road-end-apron-render-only-extension");

        QVector<OrtsGeneratedProfileMesh> overlapMeshes;
        bool generatedTrackOverlap = OrtsTrackProfileRenderer::buildMeshes(
                *xmlProfile, curves, overlapMeshes, nullptr,
                OrtsTrackProfileRenderer::GeneratedTrackEndOverlap, 0)
                && !overlapMeshes.isEmpty();
        bool overlapEndpointFound = false;
        if(generatedTrackOverlap){
            for(const OrtsGeneratedProfileMesh &mesh : overlapMeshes){
                const QVector<float> &vertices = mesh.vertices;
                for(int i = 0; i < vertices.size(); i += 9){
                    const float x = vertices[i];
                    const float y = vertices[i + 1];
                    overlapEndpointFound = overlapEndpointFound
                            || (std::abs(x + 100.0f
                                + OrtsTrackProfileRenderer::GeneratedTrackEndOverlap)
                                < 0.001f
                                && std::abs(y - 0.2f) < 0.0001f);
                }
            }
        }
        check(generatedTrackOverlap && overlapEndpointFound,
              "generated-track-ten-centimetre-end-overlap");

        QVector<TSection> reverseCurves;
        reverseCurves.append(TSection(0, 1, -(float)M_PI / 2.0f, 100.0f));
        QVector<OrtsGeneratedProfileMesh> reverseCurveMeshes;
        bool reverseCurveSides = OrtsTrackProfileRenderer::buildMeshes(
                *xmlProfile, reverseCurves, reverseCurveMeshes)
                && !reverseCurveMeshes.isEmpty();
        bool reverseInnerEndpointFound = false;
        bool reverseOuterEndpointFound = false;
        if(reverseCurveSides){
            for(const OrtsGeneratedProfileMesh &mesh : reverseCurveMeshes){
                const QVector<float> &vertices = mesh.vertices;
                for(int i = 0; i < vertices.size(); i += 9){
                    const float x = vertices[i];
                    const float z = vertices[i + 2];
                    const float textureU = vertices[i + 6];
                    reverseInnerEndpointFound = reverseInnerEndpointFound
                            || (std::abs(x - 100.0f) < 0.01f
                                && std::abs(z - 99.0f) < 0.01f
                                && std::abs(textureU) < 0.01f);
                    reverseOuterEndpointFound = reverseOuterEndpointFound
                            || (std::abs(x - 100.0f) < 0.01f
                                && std::abs(z - 101.0f) < 0.01f
                                && std::abs(textureU - 1.0f) < 0.01f);
                }
            }
        }
        check(reverseCurveSides && reverseInnerEndpointFound
              && reverseOuterEndpointFound,
              "reverse-curve-cross-section-handedness");
    }

    QTemporaryDir temporaryDirectory;
    bool precedenceOk = temporaryDirectory.isValid();
    bool routeOverrideOk = false;
    bool familyCatalogOk = false;
    bool familyResolutionOk = false;
    bool familyDiagnosticsOk = false;
    if(precedenceOk){
        QDir().mkpath(temporaryDirectory.path() + "/TRACKPROFILES");
        QFile stfFile(temporaryDirectory.path()
                      + "/TRACKPROFILES/TrProfileDual.stf");
        QFile xmlFile(temporaryDirectory.path()
                      + "/TRACKPROFILES/TrProfileDual.xml");
        QFile roadFile(temporaryDirectory.path()
                       + "/TRACKPROFILES/RdProfile.stf");
        QFile sparseRoadFile(temporaryDirectory.path()
                             + "/TRACKPROFILES/AnyRoadName.stf");
        QFile staticFile(temporaryDirectory.path()
                         + "/TRACKPROFILES/FenceFamily.stf");
        precedenceOk = stfFile.open(QIODevice::WriteOnly)
                && stfFile.write(stf.toUtf8()) > 0;
        stfFile.close();
        QString precedenceXml = xml;
        precedenceXml.replace("Test profile", "XML wins");
        precedenceOk = precedenceOk && xmlFile.open(QIODevice::WriteOnly)
                && xmlFile.write(precedenceXml.toUtf8()) > 0;
        xmlFile.close();

        auto typedStfBlock = [&](const QString &name,
                                 const QString &objectType) {
            QString block = stf.mid(stf.indexOf("TrProfile"));
            block.replace("TrProfile (\n", "TrProfile (\n ObjectType ( "
                          + objectType + " )\n");
            block.replace("Test profile", name);
            return block;
        };
        const QString signature = "SIMISA@@@@@@@@@@JINX0p0t______\n";
        const QString roadFamily = signature
                + typedStfBlock("Road Main", "ROAD MAIN")
                + typedStfBlock("Road Single", "ROAD SINGLE")
                + typedStfBlock("Road Right", "ROAD RIGHT")
                + typedStfBlock("Road Middle", "ROAD MIDDLE")
                + typedStfBlock("Road Left", "ROAD LEFT")
                + typedStfBlock("Ignored duplicate right", "ROAD RIGHT");
        precedenceOk = precedenceOk && roadFile.open(QIODevice::WriteOnly)
                && roadFile.write(roadFamily.toUtf8()) > 0;
        roadFile.close();

        const QString sparseRoad = signature
                + typedStfBlock("Sparse Road", "ROAD");
        precedenceOk = precedenceOk
                && sparseRoadFile.open(QIODevice::WriteOnly)
                && sparseRoadFile.write(sparseRoad.toUtf8()) > 0;
        sparseRoadFile.close();

        const QString staticProfile = signature
                + typedStfBlock("Fence", "STATIC SINGLE");
        precedenceOk = precedenceOk && staticFile.open(QIODevice::WriteOnly)
                && staticFile.write(staticProfile.toUtf8()) > 0;
        staticFile.close();

        OrtsTrackProfileCatalog::load(temporaryDirectory.path(), true);
        const QSharedPointer<const OrtsTrackProfile> selected =
                OrtsTrackProfileCatalog::find(
                    "TrProfileDual", OrtsTrackProfile::ObjectType::Track);
        precedenceOk = precedenceOk && selected != nullptr
                && selected->name == "XML wins"
                && OrtsTrackProfileCatalog::find(
                    "XML wins", OrtsTrackProfile::ObjectType::Track) == nullptr;

        const QStringList roadSelections =
                OrtsTrackProfileCatalog::profileIds(
                    OrtsTrackProfile::ObjectType::Road, true);
        const QStringList trackSelections =
                OrtsTrackProfileCatalog::profileIds(
                    OrtsTrackProfile::ObjectType::Track, true);
        const QStringList staticSelections =
                OrtsTrackProfileCatalog::profileIds(
                    OrtsTrackProfile::ObjectType::Static, true);
        const QStringList roadFamilies =
                OrtsTrackProfileCatalog::familyIds(
                    OrtsTrackProfile::ObjectType::Road);
        const QVector<OrtsTrackProfile::ObjectRole> roadRoles =
                OrtsTrackProfileCatalog::familyRoles(
                    "RdProfile", OrtsTrackProfile::ObjectType::Road);
        const QVector<OrtsTrackProfile::ObjectRole> staticRoles =
                OrtsTrackProfileCatalog::familyRoles(
                    "FenceFamily", OrtsTrackProfile::ObjectType::Static);
        familyCatalogOk = roadSelections.contains("RdProfile")
                && roadSelections.contains("RdProfile_single")
                && !roadSelections.contains("RdProfile_left")
                && trackSelections.contains("TrProfileDual")
                && !trackSelections.contains("RdProfile")
                && staticSelections.contains("FenceFamily_single")
                && roadFamilies.contains("RdProfile")
                && roadFamilies.contains("AnyRoadName")
                && !roadFamilies.contains("RdProfile_left")
                && roadRoles == QVector<OrtsTrackProfile::ObjectRole>({
                    OrtsTrackProfile::ObjectRole::Main,
                    OrtsTrackProfile::ObjectRole::Single,
                    OrtsTrackProfile::ObjectRole::Left,
                    OrtsTrackProfile::ObjectRole::Middle,
                    OrtsTrackProfile::ObjectRole::Right
                })
                && staticRoles == QVector<OrtsTrackProfile::ObjectRole>({
                    OrtsTrackProfile::ObjectRole::Single
                })
                && OrtsTrackProfileCatalog::hasFamily(
                    "RdProfile", OrtsTrackProfile::ObjectType::Road)
                && !OrtsTrackProfileCatalog::hasFamily(
                    "RdProfile", OrtsTrackProfile::ObjectType::Track)
                && OrtsTrackProfileCatalog::find(
                    "RdProfile_right",
                    OrtsTrackProfile::ObjectType::Road) != nullptr;

        const QVector<QSharedPointer<const OrtsTrackProfile>> roadPaths =
                OrtsTrackProfileCatalog::profilesForPaths(
                    "RdProfile", OrtsTrackProfile::ObjectType::Road,
                    {0, 0, 0, 0});
        const QVector<QSharedPointer<const OrtsTrackProfile>> crossingPaths =
                OrtsTrackProfileCatalog::profilesForPaths(
                    "RdProfile", OrtsTrackProfile::ObjectType::Road,
                    {0, 0, 90, 90});
        const QVector<QSharedPointer<const OrtsTrackProfile>> reversedPaths =
                OrtsTrackProfileCatalog::profilesForPaths(
                    "RdProfile", OrtsTrackProfile::ObjectType::Road,
                    {0, 0, 180, 180});
        const QVector<QSharedPointer<const OrtsTrackProfile>> singlePaths =
                OrtsTrackProfileCatalog::profilesForPaths(
                    "RdProfile_single", OrtsTrackProfile::ObjectType::Road,
                    {0, 0, 90});
        const QVector<QSharedPointer<const OrtsTrackProfile>> sparsePaths =
                OrtsTrackProfileCatalog::profilesForPaths(
                    "AnyRoadName", OrtsTrackProfile::ObjectType::Road,
                    {0, 0});
        familyResolutionOk = roadPaths.size() == 4
                && roadPaths[0]->id == "RdProfile_left"
                && roadPaths[1]->id == "RdProfile_middle"
                && roadPaths[2]->id == "RdProfile_middle"
                && roadPaths[3]->id == "RdProfile_right"
                && crossingPaths.size() == 4
                && crossingPaths[0]->id == "RdProfile_left"
                && crossingPaths[1]->id == "RdProfile_right"
                && crossingPaths[2]->id == "RdProfile_left"
                && crossingPaths[3]->id == "RdProfile_right"
                && reversedPaths.size() == 4
                && reversedPaths[0]->id == "RdProfile_left"
                && reversedPaths[1]->id == "RdProfile_right"
                && reversedPaths[2]->id == "RdProfile_left"
                && reversedPaths[3]->id == "RdProfile_right"
                && singlePaths.size() == 3
                && singlePaths[0]->id == "RdProfile_single"
                && singlePaths[1]->id == "RdProfile_single"
                && singlePaths[2]->id == "RdProfile_single"
                && sparsePaths.size() == 2
                && sparsePaths[0]->id == "AnyRoadName"
                && sparsePaths[1]->id == "AnyRoadName";
        familyDiagnosticsOk = OrtsTrackProfileCatalog::diagnostics().join(' ')
                .contains("Duplicate ObjectType", Qt::CaseInsensitive);

        QStringList availableNames =
                OrtsTrackProfileCatalog::selectionNames(
                    OrtsTrackProfile::ObjectType::Track, true);
        const QStringList globalNames = {
            "TrProfileDual", "GlobalOnly"
        };
        for(const QString &globalName : globalNames){
            if(OrtsTrackProfileCatalog::find(
                    globalName, OrtsTrackProfile::ObjectType::Track) == nullptr)
                availableNames.append(globalName);
        }
        const ProceduralTrackResolution idCollision =
                ProceduralTrackPolicy::resolve(
                    ProceduralTracksMode::Forced,
                    "TrProfileDual", availableNames);
        routeOverrideOk = availableNames.indexOf("TrProfileDual")
                        < availableNames.indexOf("GlobalOnly")
                && availableNames.count("TrProfileDual") == 1
                && OrtsTrackProfileCatalog::find(
                    idCollision.templateName,
                    OrtsTrackProfile::ObjectType::Track) != nullptr;
    }
    check(precedenceOk, "xml-precedence-with-filename-identity");
    check(familyCatalogOk, "typed-multi-profile-catalog");
    check(familyResolutionOk,
          "static-path-left-middle-right-resolution-and-fallback");
    check(familyDiagnosticsOk, "duplicate-object-type-first-wins");
    check(routeOverrideOk, "route-profile-overrides-global-template");

    // Tracks task 17: a family's COMPLEX member, its ComplexTrack values,
    // the part generation modes (read only there) and StretchZone.
    {
        auto vertex = [](const char *x) {
            return QString("   Vertex ( Position ( %1 0.2 0 ) Normal ( 0 1 0 ) TexCoord ( 0 0 ) )\n").arg(x);
        };
        const QString polyline = "  Polyline ( Name ( \"bed\" ) DeltaTexCoord ( 0 0.2 )\n"
                + vertex("-2") + vertex("2") + "  )\n";
        const QString family =
                "SIMISA@@@@@@@@@@JINX0p0t______\n"
                "TrProfile ( Name ( \"Main\" ) ObjectType ( TRACK MAIN )\n"
                " ComplexTrack ( TieSpacing ( 0.7 ) )\n"
                " LOD ( CutoffRadius ( 100 ) LODItem ( Name ( \"rails\" ) TexName ( \"r.ace\" ) ShaderName ( TexDiff )\n"
                + polyline +
                "  Template3D ( GenerationMode ( Rail ) Shape ( \"rail.obj\" ) )\n"
                " ) ) )\n"
                "TrProfile ( Name ( \"Complex\" ) ObjectType ( TRACK COMPLEX )\n"
                " ComplexTrack ( TieSpacing ( 0.65 ) TiePhase ( 0.325 ) TieGap ( 0.12 ) MaxBearerLength ( 5 )"
                "  MaxSharedAngle ( 55 ) ConductorClearance ( 25cm ) )\n"
                " LOD ( CutoffRadius ( 150 ) LODItem ( Name ( \"parts\" ) TexName ( \"p.ace\" ) ShaderName ( TexDiff )\n"
                + polyline +
                "  Template3D ( GenerationMode ( Rail ) Shape ( \"rail.obj\" ) Offset ( 0 0.153 0 ) )\n"
                "  Template3D ( GenerationMode ( Tie ) Shape ( \"tie.obj\" ) StretchZone ( -0.3 0.3 ) )\n"
                "  Template3D ( GenerationMode ( bearer ) Shape ( \"bearer.obj\" ) )\n"
                "  Template3D ( GenerationMode ( Fastener ) Shape ( \"clip.obj\" ) )\n"
                "  Template3D ( GenerationMode ( ConductorRail ) Shape ( \"third.obj\" ) Offset ( 1.2 0.2 0 ) )\n"
                "  Template3D ( GenerationMode ( RackRail ) Shape ( \"rack.obj\" ) StretchZone ( 0 1 ) )\n"
                "  Template3D ( GenerationMode ( Bearer ) Shape ( \"bearer.obj\" ) StretchZone ( 1 0 ) )\n"
                " ) ) )\n";
        QStringList diagnostics;
        const QVector<QSharedPointer<OrtsTrackProfile>> members =
                OrtsTrackProfileParser::parseStfProfiles(family, "Fam", &diagnostics);
        const OrtsTrackProfile *mainMember = members.size() == 2 ? members[0].data() : nullptr;
        const OrtsTrackProfile *complexMember = members.size() == 2 ? members[1].data() : nullptr;
        check(complexMember != nullptr && complexMember->valid
                && complexMember->objectRole == OrtsTrackProfile::ObjectRole::Complex
                && complexMember->id == "Fam_complex", "complex-member-role-and-id");
        if(complexMember != nullptr){
            const OrtsProfileComplexTrack &values = complexMember->complexTrack;
            check(std::abs(values.tieSpacing - 0.65f) < 1e-5f && std::abs(values.tiePhase - 0.325f) < 1e-5f
                    && std::abs(values.tieGap - 0.12f) < 1e-5f && std::abs(values.maxBearerLength - 5) < 1e-5f
                    && std::abs(values.maxSharedAngle - 55) < 1e-4f
                    && std::abs(values.conductorClearance - 0.25f) < 1e-5f,
                    "complex-track-values");
            const QVector<OrtsProfileTemplate3D> &parts = complexMember->lods[0].items[0].templates3D;
            using Mode = OrtsProfileTemplate3D::GenerationMode;
            check(parts.size() == 7 && parts[0].generationMode == Mode::Rail
                    && parts[1].generationMode == Mode::Tie && parts[2].generationMode == Mode::Bearer
                    && parts[3].generationMode == Mode::Fastener
                    && parts[4].generationMode == Mode::ConductorRail
                    && parts[5].generationMode == Mode::RackRail
                    && parts[0].complexPart() && std::abs(parts[4].offset[0] - 1.2f) < 1e-5f,
                    "complex-part-generation-modes");
            check(parts.size() == 7 && parts[1].stretchZone[0] == -0.3f && parts[1].stretchZone[1] == 0.3f
                    && parts[5].stretchZone[0] == 0 && parts[5].stretchZone[1] == 0
                    && parts[6].stretchZone[0] == 0 && parts[6].stretchZone[1] == 0,
                    "stretch-zone-on-ties-only");
        }
        check(mainMember != nullptr && mainMember->valid
                && mainMember->lods[0].items[0].templates3D.isEmpty()
                && std::abs(mainMember->complexTrack.tieSpacing - 0.6f) < 1e-5f,
                "complex-parts-and-values-ignored-outside-complex");
        const QString words = diagnostics.join(" | ");
        check(diagnostics.size() == 4
                && words.contains("ComplexTrack is read only in a COMPLEX member")
                && words.contains("GenerationMode Rail is read only in a COMPLEX member")
                && words.contains("StretchZone is read only on Tie and Bearer")
                && words.contains("StretchZone needs ( x0 x1 )"),
                "complex-member-diagnostics");
        if(diagnostics.size() != 4)
            qWarning() << "[tests:orts-profile] complex member diagnostics:" << diagnostics;

        QStringList rangeWords;
        const QSharedPointer<OrtsTrackProfile> outOfRange = OrtsTrackProfileParser::parseStf(
                "SIMISA@@@@@@@@@@JINX0p0t______\n"
                "TrProfile ( ObjectType ( ROAD COMPLEX ) ComplexTrack ( TieSpacing ( 0 ) MaxSharedAngle ( 95 ) Foo ( 1 ) )\n"
                " LOD ( CutoffRadius ( 100 ) LODItem ( Name ( \"bed\" ) TexName ( \"b.ace\" ) ShaderName ( TexDiff )\n"
                + polyline + " ) ) )\n", "Road", &rangeWords);
        check(outOfRange != nullptr && outOfRange->valid
                && outOfRange->objectType == OrtsTrackProfile::ObjectType::Road
                && outOfRange->objectRole == OrtsTrackProfile::ObjectRole::Complex
                && std::abs(outOfRange->complexTrack.tieSpacing - 0.6f) < 1e-5f
                && std::abs(outOfRange->complexTrack.maxSharedAngle - 60) < 1e-5f
                && rangeWords.size() == 3, "complex-track-out-of-range-defaults");

        // Step 7: switch drives and indicators (decisions 35, 36, 38).
        QStringList switchWords;
        const QVector<QSharedPointer<OrtsTrackProfile>> switchMembers = OrtsTrackProfileParser::parseStfProfiles(
                "SIMISA@@@@@@@@@@JINX0p0t______\n"
                "TrProfile ( ObjectType ( TRACK MAIN )\n"
                " LOD ( CutoffRadius ( 100 ) LODItem ( Name ( \"main\" ) TexName ( \"b.ace\" ) ShaderName ( TexDiff )\n"
                + polyline +
                "  Template3D ( GenerationMode ( SwitchDrive ) Shape ( \"motor.obj\" ) ) ) ) )\n"
                "TrProfile ( ObjectType ( TRACK COMPLEX )\n"
                " LOD ( CutoffRadius ( 100 ) LODItem ( Name ( \"switch\" ) TexName ( \"s.ace\" ) ShaderName ( TexDiff )\n"
                "  Template3D ( GenerationMode ( SwitchDrive ) Shape ( \"motor.obj\" ) Offset ( 1.55 0.15 -0.25 ) Spacing ( 5 ) )\n"
                "  Template3D ( GenerationMode ( switchdrive ) Shape ( \"lever.obj\" ) Offset ( 1.6 0.15 -0.3 ) HandOperated ( 1 ) )\n"
                "  Template3D ( GenerationMode ( SwitchIndicator ) Shape ( \"main.obj\" ) Shape ( \"diverging.obj\" )"
                " Offset ( -1.8 0 -0.85 ) )\n"
                "  Template3D ( GenerationMode ( SwitchDrive ) Shape ( \"m.obj\" ) Spacing ( -1 ) HandOperated ( 2 ) )\n"
                "  Template3D ( GenerationMode ( Tie ) Shape ( \"tie.obj\" ) HandOperated ( 1 ) ) ) ) )\n",
                "Sw", &switchWords);
        const OrtsTrackProfile *switchMember = switchMembers.size() == 2 ? switchMembers[1].data() : nullptr;
        if(switchMember != nullptr && switchMember->valid && switchMember->lods[0].items[0].templates3D.size() == 5){
            const QVector<OrtsProfileTemplate3D> &parts = switchMember->lods[0].items[0].templates3D;
            using Mode = OrtsProfileTemplate3D::GenerationMode;
            check(parts[0].generationMode == Mode::SwitchDrive && !parts[0].handOperated
                    && std::abs(parts[0].spacing - 5) < 1e-5f && std::abs(parts[0].offset[2] + 0.25f) < 1e-5f
                    && parts[1].generationMode == Mode::SwitchDrive && parts[1].handOperated
                    && parts[2].generationMode == Mode::SwitchIndicator && parts[2].shapes.size() == 2
                    && parts[0].complexPart() && parts[2].complexPart()
                    && parts[3].spacing == 0 && !parts[3].handOperated && !parts[4].handOperated,
                    "switch-parts");
        } else
            check(false, "switch-parts");
        check(switchMembers.size() == 2 && switchMembers[0]->lods[0].items[0].templates3D.isEmpty(),
                "switch-parts-only-in-complex");
        const QString switchText = switchWords.join(" | ");
        check(switchWords.size() == 4
                && switchText.contains("GenerationMode SwitchDrive is read only in a COMPLEX member")
                && switchText.contains("HandOperated needs ( 0 ) or ( 1 )")
                && switchText.contains("SwitchDrive Spacing below 0, one drive")
                && switchText.contains("HandOperated is read only on SwitchDrive"),
                "switch-parts-diagnostics");
        if(switchWords.size() != 4)
            qWarning() << "[tests:orts-profile] switch part diagnostics:" << switchWords;

        // The per-path renderer never sweeps the parts; the bed alone.
        if(complexMember != nullptr){
            OrtsTrackProfile bedOnly = *complexMember;
            bedOnly.lods[0].items[0].templates3D.clear();
            QVector<TSection> straight;
            straight.append(TSection(0, 0, 10.0f, 0));
            QVector<OrtsGeneratedProfileMesh> withParts, without;
            OrtsTrackProfileRenderer::buildMeshes(*complexMember, straight, withParts);
            OrtsTrackProfileRenderer::buildMeshes(bedOnly, straight, without);
            int partVertices = 0, bedVertices = 0;
            for(const OrtsGeneratedProfileMesh &mesh : withParts)
                partVertices += mesh.vertices.size();
            for(const OrtsGeneratedProfileMesh &mesh : without)
                bedVertices += mesh.vertices.size();
            check(bedVertices > 0 && partVertices == bedVertices, "complex-parts-not-swept-per-path");
        }
    }

    qInfo() << "[tests:orts-profile] cases=" << (passed + failed)
            << "passed=" << passed << "failed=" << failed;
    return failed == 0 ? 0 : 1;
}

static int runTerrainGridSuite(bool verbose) {
    int passed = 0;
    int failed = 0;
    auto check = [&](bool condition, const char *name) {
        if (condition) {
            ++passed;
            if (verbose)
                qInfo() << "[tests:terrain-grid] PASS" << name;
        } else {
            ++failed;
            qWarning() << "[tests:terrain-grid] FAIL" << name;
        }
    };
    auto accepts = [](int samples, float spacing, int patches = 16,
                      float rotation = 0.0f) {
        TerrainGridLayout layout;
        QString error;
        return TerrainGridLayout::tryCreate(samples, spacing, patches, rotation,
                                             layout, error);
    };

    const Brush defaultBrush;
    check(Brush::TerrainAdjustmentUnitMetres == 1
          && defaultBrush.eSize * Brush::TerrainAdjustmentUnitMetres == 16
          && defaultBrush.eRadius * Brush::TerrainAdjustmentUnitMetres == 160
          && std::abs(Brush::terrainSlopeRatio(45) - 1.0f) < 0.000001f
          && std::abs(Brush::terrainSlopeRatio(defaultBrush.eCut) - 0.625f)
                < 0.001f,
          "terrain-adjustment-metre-and-degree-units-preserve-defaults");

    float sectionMatrix[16];
    Mat4::identity(sectionMatrix);
    QVector<float> sectionPoints;
    TSection firstStraight(0, 0, 10.0f, 0.0f);
    firstStraight.getPoints(sectionPoints, sectionMatrix);
    TSection secondStraight(0, 0, 2.0f, 0.0f);
    secondStraight.getPoints(sectionPoints, sectionMatrix);
    check(sectionPoints.size() == 18
          && std::abs(sectionPoints[sectionPoints.size() - 3]) < 0.000001f
          && std::abs(sectionPoints[sectionPoints.size() - 2]) < 0.000001f
          && std::abs(sectionPoints[sectionPoints.size() - 1] - 12.0f)
                < 0.000001f
          && std::abs(sectionMatrix[14] - 12.0f) < 0.000001f,
          "tsection-points-chain-straights-at-exact-endpoints");

    Mat4::identity(sectionMatrix);
    sectionPoints.clear();
    TSection curve(0, 1, 0.1f, 100.0f);
    curve.getPoints(sectionPoints, sectionMatrix);
    float curveEndpoint[3] = {0.0f, 0.0f, 0.0f};
    Vec3::transformMat4(curveEndpoint, curveEndpoint, sectionMatrix);
    check(sectionPoints.size() == 12
          && std::abs(sectionPoints[sectionPoints.size() - 3]
                      - curveEndpoint[0]) < 0.000001f
          && std::abs(sectionPoints[sectionPoints.size() - 2]
                      - curveEndpoint[1]) < 0.000001f
          && std::abs(sectionPoints[sectionPoints.size() - 1]
                      - curveEndpoint[2]) < 0.000001f,
          "tsection-points-curve-ends-at-output-matrix");

    TerrainActionRaster actionRaster(-9.0f, -9.0f, 9.0f, 9.0f, 2);
    check(actionRaster.isValid()
          && actionRaster.minimumX() == -10
          && actionRaster.minimumZ() == -10
          && actionRaster.maximumX() == 10
          && actionRaster.maximumZ() == 10,
          "terrain-action-raster-aligned-bounds");
    float actionFactor = -1.0f;
    actionRaster.stampLegacyPoint(0.0f, 0.0f, 8.0f, 2.0f);
    check(actionRaster.sampleNearest(0.0f, 0.0f, actionFactor)
          && std::abs(actionFactor) < 0.000001f,
          "terrain-action-raster-flat-bed");
    check(actionRaster.sampleNearest(4.0f, 0.0f, actionFactor)
          && std::abs(actionFactor - 2.0f) < 0.000001f,
          "terrain-action-raster-native-distance");
    actionRaster.stampLegacyPoint(4.0f, 0.0f, 8.0f, 2.0f);
    check(actionRaster.sampleNearest(4.0f, 0.0f, actionFactor)
          && std::abs(actionFactor) < 0.000001f,
          "terrain-action-raster-overlap-selects-strongest");
    check(!actionRaster.sampleNearest(10.0f, 10.0f, actionFactor),
          "terrain-action-raster-uncovered-sample");
    TerrainActionRaster segmentRaster(-12.0f, -12.0f, 12.0f, 12.0f, 2);
    segmentRaster.stampSegment(-8.0f, -8.0f, 8.0f, 8.0f, 8.0f, 0.0f);
    const float expectedDiagonalDistance = std::sqrt(2.0f);
    check(segmentRaster.sampleNearest(0.0f, 2.0f, actionFactor)
          && std::abs(actionFactor - expectedDiagonalDistance) < 0.000001f,
          "terrain-action-raster-continuous-segment-distance");
    TerrainActionRaster bedRaster(-12.0f, -8.0f, 12.0f, 8.0f, 2);
    bedRaster.stampSegment(-8.0f, 0.0f, 8.0f, 0.0f, 8.0f, 2.0f);
    check(bedRaster.sampleNearest(0.0f, 2.0f, actionFactor)
          && std::abs(actionFactor) < 0.000001f
          && bedRaster.sampleNearest(0.0f, 4.0f, actionFactor)
          && std::abs(actionFactor - 2.0f) < 0.000001f,
          "terrain-action-raster-segment-flat-bed-and-slope");

    const TerrainGridLayout standard = TerrainGridLayout::profile(
                TerrainHeightProfile::Standard256x8);
    {
        TerrainProfileSelector selector(nullptr, true);
        const auto *name = selector.findChild<QLabel *>("msts19Name");
        const auto *status = selector.findChild<QLabel *>("msts19Status");
        auto checkCompatibility = [&](TerrainHeightProfile profile, int patches,
                                      const QString &prefix, const QString &color,
                                      const char *testName) {
            selector.setSelection(profile, patches);
            check(name && status && status->text().startsWith(prefix)
                  && name->styleSheet().contains(color), testName);
        };
        checkCompatibility(TerrainHeightProfile::Ultra1024x2, 16,
                           "Supported; runtime-confirmed", Game::StyleGreenText,
                           "profile-msts19-1024-p16-r64-confirmed");
        checkCompatibility(TerrainHeightProfile::High512x4, 8,
                           "Within patched limits", "#d6a000",
                           "profile-msts19-other-r64-untested");
        checkCompatibility(TerrainHeightProfile::Ultra1024x2, 8,
                           "Not compatible", Game::StyleRedText,
                           "profile-msts19-r128-rejected");
        checkCompatibility(TerrainHeightProfile::Extreme2048x1, 32,
                           "Not compatible", Game::StyleRedText,
                           "profile-msts19-n2048-rejected");
        checkCompatibility(TerrainHeightProfile::Ultra1024x2, 32,
                           "Supported; runtime-confirmed", Game::StyleGreenText,
                           "profile-msts19-p32-support-retained");
    }
    const TerrainGridLayout low = TerrainGridLayout::profile(
                TerrainHeightProfile::Low128x16);
    const TerrainGridLayout high = TerrainGridLayout::profile(
                TerrainHeightProfile::High512x4);
    const TerrainGridLayout ultra = TerrainGridLayout::profile(
                TerrainHeightProfile::Ultra1024x2);
    const TerrainGridLayout extreme = TerrainGridLayout::profile(
                TerrainHeightProfile::Extreme2048x1);
    const TerrainGridLayout standardFourPatches = TerrainGridLayout::profile(
                TerrainHeightProfile::Standard256x8, 4);
    const TerrainGridLayout standardEightPatches = TerrainGridLayout::profile(
                TerrainHeightProfile::Standard256x8, 8);
    const TerrainGridLayout standardThirtyTwoPatches = TerrainGridLayout::profile(
                TerrainHeightProfile::Standard256x8, 32);
    check(standard.sampleCount == 256 && standard.sampleSpacing == 8
          && standard.patchResolution == 16
          && standard.terrainWorldSize == TerrainGridLayout::WorldTileSize,
          "profile-256-8");
    check(TerrainGridLayout::heightProfileName(
                  TerrainHeightProfile::Standard256x8)
                  == "Standard - 256 x 256 samples at 8 m"
          && TerrainGridLayout::profileName(
                  TerrainHeightProfile::High512x4, 32)
                  == "High resolution - 512 x 512 samples at 4 m; "
                     "32 x 32 patches; R=16",
          "profile-meaningful-names");
    check(low.sampleCount == 128 && low.sampleSpacing == 16
          && low.patchResolution == 8
          && low.terrainWorldSize == TerrainGridLayout::WorldTileSize,
          "profile-128-16");
    check(high.sampleCount == 512 && high.sampleSpacing == 4
          && high.patchResolution == 32
          && high.terrainWorldSize == TerrainGridLayout::WorldTileSize,
          "profile-512-4");
    check(ultra.sampleCount == 1024 && ultra.sampleSpacing == 2
          && ultra.patchResolution == 64
          && ultra.terrainWorldSize == TerrainGridLayout::WorldTileSize,
          "profile-1024-2");
    check(extreme.sampleCount == 2048 && extreme.sampleSpacing == 1
          && extreme.patchesPerSide == 16
          && extreme.patchResolution == 128
          && extreme.terrainWorldSize == TerrainGridLayout::WorldTileSize,
          "profile-2048-1");
    const TerrainGridLayout extremeThirtyTwoPatches = TerrainGridLayout::profile(
                TerrainHeightProfile::Extreme2048x1, 32);
    const TerrainGridLayout unsupportedExtremeEightPatches =
            TerrainGridLayout::profile(TerrainHeightProfile::Extreme2048x1, 8);
    check(extremeThirtyTwoPatches.sampleCount == 2048
          && extremeThirtyTwoPatches.patchResolution == 64
          && unsupportedExtremeEightPatches.sampleCount == 0,
          "profile-2048-supported-patch-grids");
    check(standardFourPatches.patchesPerSide == 4
          && standardFourPatches.patchResolution == 64,
          "profile-256-8-four-patches");
    check(standardEightPatches.patchesPerSide == 8
          && standardEightPatches.patchResolution == 32,
          "profile-256-8-eight-patches");
    check(standardThirtyTwoPatches.patchesPerSide == 32
          && standardThirtyTwoPatches.patchResolution == 8
          && standardThirtyTwoPatches.patchRecordCount() == 1024
          && standardThirtyTwoPatches.supportsEditing(),
          "profile-256-8-thirty-two-patches");
    check(standard.supportsEditing(), "sixteen-patch-grid-is-editable");
    TerrainGridLayout fourPatchLayout;
    QString fourPatchError;
    check(TerrainGridLayout::tryCreate(64, 32.0f, 4, 0.0f,
                                       fourPatchLayout, fourPatchError)
          && fourPatchLayout.supportsEditing(),
          "four-patch-grid-is-editable");
    check(fourPatchLayout.patchRecordCount() == 16
          && fourPatchLayout.isPatchIndexValid(15)
          && !fourPatchLayout.isPatchIndexValid(16),
          "four-patch-active-record-range");
    check(fourPatchLayout.patchRow(11) == 2
          && fourPatchLayout.patchColumn(11) == 3
          && fourPatchLayout.patchIndex(2, 3) == 11,
          "four-patch-index-round-trip");
    TerrainGridLayout eightPatchLayout;
    QString eightPatchError;
    check(TerrainGridLayout::tryCreate(256, 8.0f, 8, 0.0f,
                                       eightPatchLayout, eightPatchError)
          && eightPatchLayout.supportsEditing(),
          "eight-patch-grid-is-editable");
    check(eightPatchLayout.defaultPatchTextureScale() == 0.03125f,
          "texture-scale-follows-samples-per-patch");
    TerrainGridLayout futureLargePatchLayout;
    futureLargePatchLayout.patchesPerSide = 33;
    check(!futureLargePatchLayout.supportsEditing(),
          "above-maximum-patch-grid-is-read-only");
    check(!accepts(16, 128.0f), "reject-patch-resolution-below-four");
    check(accepts(64, 32.0f, 16), "minimum-patch-resolution-four");
    check(accepts(64, 32.0f), "lower-resolution-whole-world-tile");
    check(accepts(2048, 1.0f), "maximum-resolution");
    check(!accepts(2048, 1.0f, 4), "reject-patch-resolution-above-128");
    check(!accepts(2049, 1.0f), "reject-above-maximum");
    check(!accepts(15, 256.0f), "reject-below-minimum");
    check(!accepts(64, 8.0f), "reject-sub-world-tile-footprint");
    check(accepts(64, 32.0f, 4), "accept-four-patch-grid");
    check(accepts(256, 8.0f, 32), "accept-thirty-two-patch-grid");
    check(!accepts(2048, 1.0f, 33), "reject-above-maximum-patch-count");
    check(!accepts(256, 8.0f, 10), "reject-non-divisible-patch-count");
    check(!accepts(512, 4.5f), "reject-fractional-spacing");
    check(!accepts(512, 4.0f, 16, 1.0f), "reject-rotated-grid");
    auto generatedLodIndexBytes = [](const TerrainGridLayout &layout) {
        std::size_t count = 0;
        const QVector<int> steps = TerrainLod::availableSourceSteps(layout);
        for (int level = 0; level < steps.size(); ++level) {
            const int cells = layout.patchResolution / steps[level];
            const int lastMask = cells >= 2 && cells % 2 == 0 ? 15 : 0;
            for (int mask = 0; mask <= lastMask; ++mask)
                count += TerrainMeshPaged::buildLodIndices(
                            layout.patchResolution, steps[level],
                            static_cast<quint8>(mask)).size();
        }
        return count * sizeof(quint16);
    };
    check(standard.pagedVerticesPerPatch() == 17 * 17
          && standard.pagedIndicesPerPatch() == 16 * 16 * 6
          && standard.pagedPageCount() == 1
          && standardThirtyTwoPatches.pagedPageCount() == 4
          && standard.pagedPatchVertexBytes
                == static_cast<std::size_t>(17 * 17 * sizeof(TerrainVertex8Derived)),
          "paged-layout-sizes-and-pages");
    check(standard.pagedIndexBytes == generatedLodIndexBytes(standard)
          && ultra.pagedIndexBytes == generatedLodIndexBytes(ultra),
          "paged-layout-lod-index-memory-accounting");

    const QVector<quint16> twoCellIndices =
            TerrainMeshPaged::buildRegularIndices(2);
    check(twoCellIndices.size() == 24
          && twoCellIndices[0] == 0 && twoCellIndices[1] == 3
          && twoCellIndices[2] == 4 && twoCellIndices[3] == 0
          && twoCellIndices[4] == 4 && twoCellIndices[5] == 1
          && twoCellIndices[6] == 4 && twoCellIndices[7] == 5
          && twoCellIndices[8] == 2 && twoCellIndices[9] == 1
          && twoCellIndices[10] == 4 && twoCellIndices[11] == 2,
          "paged-checkerboard-index-topology");

    bool lodTopologyOk = true;
    const int topologyResolutions[] = {4, 8, 16, 32, 64, 128};
    for (int resolution : topologyResolutions) {
        for (int sourceStep = 1; sourceStep <= resolution;
             sourceStep *= 2) {
            if (resolution % sourceStep != 0)
                break;
            const int cells = resolution / sourceStep;
            const int lastMask = cells >= 2 && (cells % 2) == 0 ? 15 : 0;
            for (int mask = 0; mask <= lastMask; ++mask) {
                const QVector<quint16> indices =
                        TerrainMeshPaged::buildLodIndices(
                            resolution, sourceStep,
                            static_cast<quint8>(mask));
                int edgeCount = 0;
                for (int bit = 0; bit < 4; ++bit)
                    edgeCount += (mask >> bit) & 1;
                const int expectedTriangles = 2 * cells * cells
                        - edgeCount * (cells / 2);
                lodTopologyOk = lodTopologyOk
                        && indices.size() == expectedTriangles * 3;
                const int side = resolution + 1;
                int doubledArea = 0;
                std::set<std::array<int, 3>> uniqueTriangles;
                for (int index = 0; index + 2 < indices.size(); index += 3) {
                    const int first = indices[index];
                    const int second = indices[index + 1];
                    const int third = indices[index + 2];
                    lodTopologyOk = lodTopologyOk
                            && first >= 0 && first < side * side
                            && second >= 0 && second < side * side
                            && third >= 0 && third < side * side
                            && first != second && first != third
                            && second != third;
                    const int x0 = first % side;
                    const int z0 = first / side;
                    const int x1 = second % side;
                    const int z1 = second / side;
                    const int x2 = third % side;
                    const int z2 = third / side;
                    const int signedArea = (x1 - x0) * (z2 - z0)
                            - (z1 - z0) * (x2 - x0);
                    lodTopologyOk = lodTopologyOk && signedArea < 0;
                    doubledArea -= signedArea;
                    std::array<int, 3> triangleKey = {first, second, third};
                    std::sort(triangleKey.begin(), triangleKey.end());
                    lodTopologyOk = lodTopologyOk
                            && uniqueTriangles.insert(triangleKey).second;
                    const int vertices[] = {first, second, third};
                    for (int vertex : vertices) {
                        const int x = vertex % side;
                        const int z = vertex / side;
                        const int levelX = x / sourceStep;
                        const int levelZ = z / sourceStep;
                        lodTopologyOk = lodTopologyOk
                                && x % sourceStep == 0
                                && z % sourceStep == 0
                                && !((mask & TerrainLod::LocalX0)
                                     && x == 0 && (levelZ & 1))
                                && !((mask & TerrainLod::LocalXMax)
                                     && x == resolution && (levelZ & 1))
                                && !((mask & TerrainLod::LocalZ0)
                                     && z == 0 && (levelX & 1))
                                && !((mask & TerrainLod::LocalZMax)
                                     && z == resolution && (levelX & 1));
                    }
                }
                lodTopologyOk = lodTopologyOk
                        && doubledArea == 2 * resolution * resolution;
            }
        }
    }
    check(lodTopologyOk, "paged-lod-all-transition-topologies");

    const QVector<TerrainLodLevel> lodProfile = {
        {4, 1000}, {8, 2000}, {16, 4000}
    };
    QString lodProfileError;
    check(TerrainLod::validateProfile(lodProfile, &lodProfileError)
          && TerrainLod::defaultProfile()
             == QVector<TerrainLodLevel>({{1, 500}, {2, 1000},
                                          {4, 2000}, {8, 8000}})
          && TerrainLod::requestedSampleSpacing(lodProfile, 500.0f * 500.0f) == 4
          && TerrainLod::requestedSampleSpacing(lodProfile, 1500.0f * 1500.0f) == 8
          && TerrainLod::requestedSampleSpacing(lodProfile, 5000.0f * 5000.0f) == 16
          && !TerrainLod::validateProfile({{4, 1000}, {16, 2000}},
                                          &lodProfileError)
          && !TerrainLod::validateProfile({{4, 1000}, {8, 900}},
                                          &lodProfileError),
          "terrain-lod-profile-validation-and-last-range");

    const QVector<int> ultraSteps = TerrainLod::availableSourceSteps(ultra);
    check(ultraSteps == QVector<int>({1, 2, 4, 8, 16})
          && TerrainLod::sourceStepForRequest(ultra, 1) == 1
          && TerrainLod::sourceStepForRequest(ultra, 8) == 4
          && TerrainLod::sourceStepForRequest(ultra, 32) == 16
          && TerrainLod::sourceStepForRequest(standard, 4) == 1,
          "terrain-lod-available-level-selection");

    QVector<quint8> noGaps(ultra.patchRecordCount(), 0);
    QVector<TerrainPatchLodState> tileLod = TerrainLod::buildTileState(
                ultra, {{2, 200}, {4, 500}, {8, 1000}, {16, 2000}},
                1024.0f, 1024.0f, noGaps);
    bool tileLodOk = tileLod.size() == ultra.patchRecordCount();
    for (int patchId = 0; patchId < tileLod.size(); ++patchId) {
        const int row = ultra.patchRow(patchId);
        const int column = ultra.patchColumn(patchId);
        if (row == 0 || column == 0
                || row == ultra.patchesPerSide - 1
                || column == ultra.patchesPerSide - 1)
            tileLodOk = tileLodOk && tileLod[patchId].sourceStep == 1;
        const int neighbours[2][2] = {{row, column + 1}, {row + 1, column}};
        for (const auto &neighbour : neighbours) {
            if (neighbour[0] >= ultra.patchesPerSide
                    || neighbour[1] >= ultra.patchesPerSide)
                continue;
            const int neighbourId = ultra.patchIndex(neighbour[0], neighbour[1]);
            const int lower = std::min(tileLod[patchId].sourceStep,
                                       tileLod[neighbourId].sourceStep);
            const int higher = std::max(tileLod[patchId].sourceStep,
                                        tileLod[neighbourId].sourceStep);
            tileLodOk = tileLodOk && higher <= lower * 2;
        }
    }
    QVector<quint8> oneGap = noGaps;
    const int gapPatch = ultra.patchIndex(8, 8);
    oneGap[gapPatch] = 1;
    const QVector<TerrainPatchLodState> gapLod = TerrainLod::buildTileState(
                ultra, {{2, 1}, {4, 2}, {8, 3}, {16, 4}, {32, 5}},
                0.0f, 0.0f, oneGap);
    tileLodOk = tileLodOk
            && gapLod[gapPatch].sourceStep == 1
            && gapLod[ultra.patchIndex(7, 8)].sourceStep == 1
            && gapLod[ultra.patchIndex(9, 8)].sourceStep == 1
            && gapLod[ultra.patchIndex(8, 7)].sourceStep == 1
            && gapLod[ultra.patchIndex(8, 9)].sourceStep == 1;
    bool profileViolation = false;
    TerrainLod::buildTileState(
                ultra, {{2, 1}, {4, 2}, {8, 3}, {16, 4}, {32, 5}},
                8.5f * ultra.patchWorldSize,
                8.5f * ultra.patchWorldSize,
                noGaps, &profileViolation);
    tileLodOk = tileLodOk && profileViolation;
    check(tileLodOk, "terrain-lod-tile-constraints-and-gap-pinning");

    auto makeLodState = [](const TerrainGridLayout &layout, int spacing) {
        TerrainLodTileState state;
        state.layout = layout;
        state.gaps.fill(0, layout.patchRecordCount());
        state.patches = TerrainLod::buildTileState(layout, {{spacing, 1000}},
                                                  0, 0, state.gaps, nullptr, false);
        return state;
    };
    QVector<TerrainLodTileState> connected = {makeLodState(ultra, 32),
                                             makeLodState(standard, 32)};
    const int fineEdge = ultra.patchIndex(8, ultra.patchesPerSide - 1);
    const int coarseEdge = standard.patchIndex(8, 0);
    const QVector<TerrainLodConnection> links = {{0, fineEdge, TerrainLod::LocalXMax,
                                                 1, coarseEdge, TerrainLod::LocalX0}};
    check(connected[0].patches[fineEdge].effectiveSampleSpacing == 32,
          "terrain-lod-coordinated-outer-ring-not-pinned");
    connected[0].gaps[fineEdge] = 1;
    connected[0].patches[fineEdge] = {1, ultra.sampleSpacing, 0};
    TerrainLod::connectTileStates(connected, links);
    check(connected[1].patches[coarseEdge].sourceStep == 1
          && connected[0].patches[fineEdge].edgeMask & TerrainLod::LocalXMax,
          "terrain-lod-cross-tile-gap-pinning-and-native-mismatch");
    bool finalInternalRatios = true;
    for (const auto &tile : connected)
        for (int id = 0; id < tile.patches.size(); ++id) {
            const int row = tile.layout.patchRow(id), col = tile.layout.patchColumn(id);
            for (int next : {col + 1 < tile.layout.patchesPerSide ? id + 1 : -1,
                            row + 1 < tile.layout.patchesPerSide ? id + tile.layout.patchesPerSide : -1}) {
                if (next < 0) continue;
                const int a = tile.patches[id].sourceStep, b = tile.patches[next].sourceStep;
                finalInternalRatios &= std::max(a, b) <= std::min(a, b) * 2;
            }
        }
    check(finalInternalRatios, "terrain-lod-cross-tile-refinement-propagates-inward");
    auto coarseNative = ultra;
    coarseNative.sampleSpacing = 64;
    connected = {makeLodState(ultra, 32), makeLodState(coarseNative, 32)};
    TerrainLod::connectTileStates(connected, links);
    const auto topLevel = connected[0].patches[fineEdge];
    check(topLevel.effectiveSampleSpacing == 32
          && topLevel.edgeMask == TerrainLod::LocalXMax
          && !TerrainMeshPaged::buildLodIndices(ultra.patchResolution,
                        topLevel.sourceStep, topLevel.edgeMask).isEmpty(),
          "terrain-lod-coarsest-level-can-stitch-to-coarser-native-tile");
    connected = {makeLodState(ultra, 4), makeLodState(standard, 8),
                 makeLodState(ultra, 4)};
    QVector<TerrainLodConnection> mixedLinks = links;
    mixedLinks.append({0, fineEdge, TerrainLod::LocalXMax,
                       2, coarseEdge, TerrainLod::LocalX0});
    TerrainLod::connectTileStates(connected, mixedLinks);
    check((connected[0].patches[fineEdge].edgeMask & TerrainLod::LocalXMax)
          && connected[0].bestEffortBoundary,
          "terrain-lod-mixed-edge-spans-use-coarse-mask-and-report-best-effort");

    Trk serializedTrk;
    check(serializedTrk.terrainLodLevels.isEmpty()
          && serializedTrk.effectiveTerrainLodLevels()
             == TerrainLod::defaultProfile()
          && serializedTrk.terrainLodSummary()
             == "Not set; using TSRE default."
          && TerrainLod::sourceStepForRequest(
                 standard, TerrainLod::requestedSampleSpacing(
                     TerrainLod::defaultProfile(), 9000.0f * 9000.0f)) == 1,
          "terrain-lod-default-profile-and-legacy-native-fallback");
    serializedTrk.terrainLodLevels = lodProfile;
    QString serializedTrkText;
    QTextStream serializedTrkStream(&serializedTrkText);
    serializedTrk.saveToStream(serializedTrkStream);
    check(serializedTrkText.contains("TsreTerrainLod (\n")
          && serializedTrkText.contains("Level ( 4 1000 )")
          && serializedTrkText.contains("Level ( 16 4000 )")
          && serializedTrk.terrainLodSummary()
             == "0 - 4 m - 1000 m - 8 m - 2000 m - 16 m - 4000 m",
          "terrain-lod-trk-serialization");

    auto parseTrkText = [](const QString &text) {
        const int byteCount = text.size() * int(sizeof(char16_t));
        unsigned char *bytes = new unsigned char[byteCount];
        std::memcpy(bytes, text.utf16(), static_cast<std::size_t>(byteCount));
        FileBuffer data(bytes, byteCount);
        Trk parsed;
        parsed.loadUtf16Data(&data);
        return parsed.terrainLodLevels;
    };
    const QVector<TerrainLodLevel> parsedLod = parseTrkText(
                "Tr_RouteFile ( TsreTerrainLod ( Level ( 4 1000 ) "
                "Level ( 8 2000 ) Level ( 16 4000 ) ) )");
    const QVector<TerrainLodLevel> malformedLod = parseTrkText(
                "Tr_RouteFile ( TsreTerrainLod ( Level ( 4 1000 ) "
                "Level ( 16 2000 ) ) )");
    check(parsedLod == lodProfile && malformedLod.isEmpty(),
          "terrain-lod-trk-parse-and-malformed-fallback");
    check(TerrainMeshPaged::packNormal(0.0f, 1.0f, 0.0f)
                == (511u << 10)
          && TerrainMeshPaged::packNormal(0.0f, 1.0f, 0.0f, true)
                == ((511u << 10) | (1u << 30))
          && sizeof(TerrainVertex8Derived) == 8
          && sizeof(TerrainPatchGpuParams) == 32,
          "paged-packed-normal-and-record-layout");

    int tileX = 10;
    int tileZ = 20;
    float localX = 1024.0f;
    float localZ = -1024.0f;
    check(TerrainGridLayout::normalizeWorldPosition(
              tileX, tileZ, localX, localZ)
          && tileX == 11 && tileZ == 20
          && localX == -1024.0f && localZ == -1024.0f,
          "positive-edge-selects-outside-world-cell");
    tileX = 10;
    tileZ = 20;
    localX = 3072.0f;
    localZ = -3072.0f;
    check(TerrainGridLayout::normalizeWorldPosition(
              tileX, tileZ, localX, localZ)
          && tileX == 12 && tileZ == 19
          && localX == -1024.0f && localZ == -1024.0f,
          "multi-world-tile-normalization");
    localX = std::numeric_limits<float>::infinity();
    check(!TerrainGridLayout::normalizeWorldPosition(
              tileX, tileZ, localX, localZ),
          "reject-non-finite-world-position");

    QTemporaryDir overwriteDirectory;
    const QString originalRoot = Game::root;
    const QString originalRoute = Game::route;
    const bool originalWriteEnabled = Game::writeEnabled;
    bool overwriteDescriptorsOk = overwriteDirectory.isValid();
    if (overwriteDescriptorsOk) {
        Game::root = overwriteDirectory.path();
        Game::route = "terrain-overwrite-test";
        const QString tilesPath = overwriteDirectory.path()
                + "/ROUTES/" + Game::route + "/TILES";
        overwriteDescriptorsOk = QDir().mkpath(tilesPath);
        Game::writeEnabled = false;
        overwriteDescriptorsOk = overwriteDescriptorsOk
                && !Terrain::SaveEmpty("writeDisabled", 256, 8, 32)
                && !QFile::exists(tilesPath + "/writeDisabled.t")
                && !QFile::exists(tilesPath + "/writeDisabled_y.raw");
        Game::writeEnabled = true;
        struct OverwriteCase {
            const char *name;
            int samples;
            int spacing;
        };
        const OverwriteCase overwriteCases[] = {
            {"overwrite256", 256, 8},
            {"overwrite512", 512, 4}
        };
        for (const OverwriteCase &overwriteCase : overwriteCases) {
            const QString name = overwriteCase.name;
            QFile staleE(tilesPath + "/" + name + "_e.raw");
            QFile staleN(tilesPath + "/" + name + "_n.raw");
            overwriteDescriptorsOk = overwriteDescriptorsOk
                    && staleE.open(QIODevice::WriteOnly)
                    && staleE.write("stale") == 5;
            staleE.close();
            overwriteDescriptorsOk = overwriteDescriptorsOk
                    && staleN.open(QIODevice::WriteOnly)
                    && staleN.write("stale") == 5;
            staleN.close();
            overwriteDescriptorsOk = overwriteDescriptorsOk
                    && Terrain::SaveEmpty(name, overwriteCase.samples,
                                          overwriteCase.spacing, 16,
                                          false, true);
            TFile descriptor;
            overwriteDescriptorsOk = overwriteDescriptorsOk
                    && descriptor.readT(tilesPath + "/" + name + ".t")
                    && descriptor.samples.e.has_value()
                    && *descriptor.samples.e == name + "_e.raw"
                    && descriptor.samples.n.has_value()
                    && *descriptor.samples.n == name + "_n.raw"
                    && !QFile::exists(tilesPath + "/" + name + "_e.raw")
                    && !QFile::exists(tilesPath + "/" + name + "_n.raw");
        }

        const QString roundTripName = "patches32";
        overwriteDescriptorsOk = overwriteDescriptorsOk
                && Terrain::SaveEmpty(roundTripName, 512, 4, 32);
        TFile createdDescriptor;
        overwriteDescriptorsOk = overwriteDescriptorsOk
                && createdDescriptor.readT(
                        tilesPath + "/" + roundTripName + ".t")
                && createdDescriptor.patchCount() == 32
                && createdDescriptor.activeSet() != nullptr
                && std::abs(createdDescriptor.patchValue(
                        0, TFile::PatchField::FactorY) - 49.74062729f)
                        < 0.00001f
                && std::abs(createdDescriptor.patchValue(
                        1023, TFile::PatchField::FactorY)
                    - 49.74062729f) < 0.00001f
                && std::abs(createdDescriptor.patchValue(
                        1023, TFile::PatchField::TextureW) - 0.0625f)
                        < 0.000001f;
        const std::array<TFile::PatchField, TFile::PatchFieldCount> fields = {
            TFile::PatchField::CenterX,
            TFile::PatchField::AverageY,
            TFile::PatchField::CenterZ,
            TFile::PatchField::FactorY,
            TFile::PatchField::RangeY,
            TFile::PatchField::RadiusM,
            TFile::PatchField::ShaderIndex,
            TFile::PatchField::TextureX,
            TFile::PatchField::TextureY,
            TFile::PatchField::TextureW,
            TFile::PatchField::TextureB,
            TFile::PatchField::TextureC,
            TFile::PatchField::TextureH
        };
        for (int i = 0; i < static_cast<int>(fields.size()); ++i) {
            const float value = fields[i] == TFile::PatchField::ShaderIndex
                    ? 0.0f : 10.25f + static_cast<float>(i);
            createdDescriptor.setPatchValue(17, fields[i], value);
        }
        createdDescriptor.patches()[17].flags = 0x010000c3;
        createdDescriptor.patches()[17].errorBias = 4.75f;
        const QString fieldRoundTripPath = tilesPath + "/fields-round-trip.t";
        createdDescriptor.save(fieldRoundTripPath);
        TFile fieldRoundTripDescriptor;
        overwriteDescriptorsOk = overwriteDescriptorsOk
                && fieldRoundTripDescriptor.readT(fieldRoundTripPath)
                && fieldRoundTripDescriptor.patches()[17].flags == 0x010000c3
                && std::abs(fieldRoundTripDescriptor.patches()[17].errorBias - 4.75f)
                    < 0.000001f;
        for (int i = 0; i < static_cast<int>(fields.size()); ++i) {
            const float expected = fields[i] == TFile::PatchField::ShaderIndex
                    ? 0.0f : 10.25f + static_cast<float>(i);
            overwriteDescriptorsOk = overwriteDescriptorsOk
                    && std::abs(fieldRoundTripDescriptor.patchValue(17, fields[i])
                                - expected) < 0.000001f;
        }
        TerrainInfo terrainInfo;
        terrainInfo.cx = 0;
        terrainInfo.cy = 0;
        terrainInfo.name = roundTripName;
        Terrain terrain(&terrainInfo);
        overwriteDescriptorsOk = overwriteDescriptorsOk
                && terrain.loaded && terrain.isEditable()
                && terrain.getGridLayout().patchRecordCount() == 1024;
        if (terrain.loaded && terrain.isEditable()) {
            const int heightSide = terrain.getSampleCount() + 1;
            std::vector<float> heights(
                        static_cast<std::size_t>(heightSide) * heightSide,
                        10.0f);
            heights[0] = 30.0f;
            terrain.fillHeightMap(heights.data());
            terrain.refreshModified();
            terrain.setErrorBias(0, 0, 1023.0f, 1023.0f, 3.5f);
            terrain.setPatchFlags(0, 0, 1023.0f, 1023.0f, 7);
            terrain.save();
        }
        TFile savedDescriptor;
        overwriteDescriptorsOk = overwriteDescriptorsOk
                && savedDescriptor.readT(
                        tilesPath + "/" + roundTripName + ".t")
                && savedDescriptor.patchCount() == 32
                && savedDescriptor.activeSet() != nullptr
                && std::abs(savedDescriptor.patches()[1023].errorBias - 3.5f) < 0.000001f
                && savedDescriptor.patches()[1023].flags == 7
                && std::abs(savedDescriptor.patchValue(
                        0, TFile::PatchField::CenterX) - 32.0f) < 0.000001f
                && std::abs(savedDescriptor.patchValue(
                        0, TFile::PatchField::CenterZ) + 32.0f) < 0.000001f
                && std::abs(savedDescriptor.patchValue(
                        0, TFile::PatchField::AverageY) - 20.0f) < 0.000001f
                && std::abs(savedDescriptor.patchValue(
                        0, TFile::PatchField::RangeY) - 10.0f) < 0.000001f
                && std::abs(savedDescriptor.patchValue(
                        0, TFile::PatchField::RadiusM) - 32.0f) < 0.000001f
                && std::abs(savedDescriptor.patchValue(
                        0, TFile::PatchField::FactorY)
                    - std::sqrt(49.74062729f * 49.74062729f + 100.0f))
                        < 0.00001f;
    }
    Game::root = originalRoot;
    Game::route = originalRoute;
    Game::writeEnabled = originalWriteEnabled;
    check(overwriteDescriptorsOk,
          "write-guard-overwrite-and-thirty-two-patch-round-trip");

    qInfo() << "[tests:terrain-grid] cases=" << (passed + failed)
            << "passed=" << passed << "failed=" << failed;
    return failed == 0 ? 0 : 1;
}

struct TerrainCorpusRouteResult {
    int files = 0;
    int descriptorsAccepted = 0;
    int loaded = 0;
    int editable = 0;
    int readOnly = 0;
    int variablePatchEditChecks = 0;
    int variablePatchEditFailures = 0;
    int descriptorRejected = 0;
    int payloadFailed = 0;
};

static int runTerrainFilesSuite(const TsreTests::TestRunOptions &opts) {
    const QString scanRoot = QDir::cleanPath(opts.casesFile);
    if (scanRoot.isEmpty() || !QDir(scanRoot).exists()) {
        qWarning() << "[tests:terrain-files] --test-cases must name an existing directory:"
                   << opts.casesFile;
        return 2;
    }

    QStringList descriptors;
    QDirIterator iterator(scanRoot, QStringList() << "*.t", QDir::Files,
                          QDirIterator::Subdirectories);
    while (iterator.hasNext()) {
        const QString path = QDir::cleanPath(iterator.next());
        const QString directoryName = QFileInfo(path).dir().dirName();
        if (directoryName.compare("tiles", Qt::CaseInsensitive) == 0
                || directoryName.compare("lo_tiles", Qt::CaseInsensitive) == 0) {
            QDir routes=QFileInfo(path).dir();routes.cdUp();routes.cdUp();
            // Terrain resolves Game::root/ROUTES/route. Archived snapshots at
            // arbitrary nesting cannot be loaded through that application API.
            // The descriptor-only scanner still covers those files separately.
            if(routes.dirName().compare("routes",Qt::CaseInsensitive)==0)
                descriptors.append(path);
        }
    }
    descriptors.sort(Qt::CaseInsensitive);

    if (descriptors.isEmpty()) {
        qWarning() << "[tests:terrain-files] no terrain descriptors found below"
                   << scanRoot;
        return 2;
    }

    const QString originalRoot = Game::root;
    const QString originalRoute = Game::route;
    QMap<QString, TerrainCorpusRouteResult> routeResults;
    QStringList rejectedDescriptors;

    for (int index = 0; index < descriptors.size(); ++index) {
        const QString descriptorPath = descriptors[index];
        const QFileInfo descriptorInfo(descriptorPath);
        const QDir tileDirectory = descriptorInfo.dir();
        QDir routeDirectory(tileDirectory);
        routeDirectory.cdUp();
        QDir routesDirectory(routeDirectory);
        routesDirectory.cdUp();
        QDir simulatorRoot(routesDirectory);
        simulatorRoot.cdUp();

        Game::root = simulatorRoot.absolutePath();
        Game::route = routeDirectory.dirName();

        TerrainInfo terrainInfo;
        terrainInfo.name = descriptorInfo.completeBaseName();
        terrainInfo.low = tileDirectory.dirName().compare(
                    "lo_tiles", Qt::CaseInsensitive) == 0;

        if (opts.verbose)
            qInfo() << "[tests:terrain-files] LOAD"
                    << (index + 1) << "/" << descriptors.size()
                    << descriptorPath;

        Terrain terrain(&terrainInfo);
        TerrainCorpusRouteResult &result = routeResults[Game::route];
        ++result.files;
        if (terrain.getGridLayout().sampleCount > 0) {
            ++result.descriptorsAccepted;
            if (terrain.isEditable())
                ++result.editable;
            else
                ++result.readOnly;
            if (terrain.loaded) {
                ++result.loaded;
                const TerrainGridLayout &layout = terrain.getGridLayout();
                if (opts.verbose) {
                    qInfo() << "[tests:terrain-files] GRID"
                            << descriptorPath
                            << "samples" << layout.sampleCount
                            << "spacing" << layout.sampleSpacing
                            << "patches" << layout.patchesPerSide
                            << "patch_resolution" << layout.patchResolution
                            << "first_transform"
                            << terrain.getPatchTexTransformString(0)
                            << "last_transform"
                            << terrain.getPatchTexTransformString(
                                   layout.patchRecordCount() - 1);
                }
                if (layout.patchesPerSide
                        != TerrainGridLayout::DefaultPatchesPerSide) {
                    ++result.variablePatchEditChecks;
                    const int lastPatch = layout.patchRecordCount() - 1;
                    const QString originalTransform =
                            terrain.getPatchTexTransformString(lastPatch);
                    const QString probeTransform =
                            "0.125 0.25 0.03125 0 0 0.03125";
                    terrain.setPatchTexTransform(probeTransform, lastPatch);
                    const bool editOk = !originalTransform.isEmpty()
                            && terrain.getPatchTexTransformString(lastPatch)
                            == probeTransform;
                    terrain.setPatchTexTransform(originalTransform, lastPatch);
                    if (!editOk) {
                        ++result.variablePatchEditFailures;
                        qWarning() << "[tests:terrain-files] VARIABLE_PATCH_EDIT_FAILURE"
                                   << descriptorPath
                                   << "patches" << layout.patchesPerSide;
                    }
                }
            } else {
                ++result.payloadFailed;
                qWarning() << "[tests:terrain-files] PAYLOAD_FAILURE"
                           << descriptorPath;
            }
        } else {
            ++result.descriptorRejected;
            rejectedDescriptors.append(descriptorPath);
            qWarning() << "[tests:terrain-files] REJECT" << descriptorPath;
        }
    }

    Game::root = originalRoot;
    Game::route = originalRoute;

    int loaded = 0;
    int descriptorsAccepted = 0;
    int descriptorRejected = 0;
    int payloadFailed = 0;
    int editable = 0;
    int readOnly = 0;
    int variablePatchEditChecks = 0;
    int variablePatchEditFailures = 0;
    for (auto it = routeResults.cbegin(); it != routeResults.cend(); ++it) {
        descriptorsAccepted += it->descriptorsAccepted;
        loaded += it->loaded;
        editable += it->editable;
        readOnly += it->readOnly;
        variablePatchEditChecks += it->variablePatchEditChecks;
        variablePatchEditFailures += it->variablePatchEditFailures;
        descriptorRejected += it->descriptorRejected;
        payloadFailed += it->payloadFailed;
        qInfo() << "[tests:terrain-files] ROUTE" << it.key()
                << "files=" << it->files
                << "descriptors_accepted=" << it->descriptorsAccepted
                << "loaded=" << it->loaded
                << "editable=" << it->editable
                << "read_only=" << it->readOnly
                << "variable_patch_edit_checks=" << it->variablePatchEditChecks
                << "variable_patch_edit_failures=" << it->variablePatchEditFailures
                << "descriptor_rejected=" << it->descriptorRejected
                << "payload_failed=" << it->payloadFailed;
    }
    qInfo() << "[tests:terrain-files] root=" << scanRoot
            << "files=" << descriptors.size()
            << "descriptors_accepted=" << descriptorsAccepted
            << "loaded=" << loaded
            << "editable=" << editable
            << "read_only=" << readOnly
            << "variable_patch_edit_checks=" << variablePatchEditChecks
            << "variable_patch_edit_failures=" << variablePatchEditFailures
            << "descriptor_rejected=" << descriptorRejected
            << "payload_failed=" << payloadFailed;
    return rejectedDescriptors.isEmpty() && variablePatchEditFailures == 0
            ? 0 : 1;
}

} // namespace

QStringList TsreTests::listSuites() {
    return {
        "dyntrack-road",
        "flex",
        "flex-point",
        "orts-profile",
        "procedural-profile-benchmark",
        "people-steering-benchmark",
        "procedural-policy",
        "route-load",
        "world-tile-loading",
        "world-cells",
        "selection-id",
        "shape-materials",
        "shape-lights",
        "shape-emitters",
        "shape-axes",
        "car-gangways",
        "mesh-store",
        "editor-tools",
        "map-view",
        "mesh-upload-rhi-benchmark",
        "environment-map-gl",
        "water-gl",
        "rhi-shaders",
        "texture-readback",
        "local-lights",
        "time-of-day",
        "sound",
        "sound-corpus",
        "ogg-corpus",
        "weather",
        "sky",
        "dxt-codec",
        "ktx2",
        "texture-load-benchmark",
        "texture-residency",
        "gltf-pbr-gl",
        "consist-preview-gl",
        "renderer-capture",
        "renderer-compare",
        "shape-viewer-capture",
        "shape-viewer-compare",
        "paint-text",
        "signal-selection",
        "sigcfg",
        "units",
        "units-content",
        "eng-lights",
        "vehicle-file",
        "driving",
        "driving-corpus",
        "train-compare",
        "maszyna-brakes",
        "steam",
        "heating",
        "exhaust-particles",
        "keys",
        "cabview",
        "cabview-corpus",
        "vehicle-file-corpus",
        "vehicle-load",
        "shape-animation",
        "car-animation",
        "script",
        "rmlui",
        "displays",
        "display-render",
        "cab3d",
        "night-textures",
        "gltf-lod",
        "gltf-quantization",
        "gltf-load",
        "shape-copies",
        "gltf-skin",
        "humans-crowd",
        "character-body",
        "walk-areas",
        "station-people",
        "e3d-file",
        "e3d-corpus",
        "e3d-shape",
        "maszyna-vehicle",
        "maszyna-vehicle-corpus",
        "vehicle-files",
        "fiz-file",
        "fiz-corpus",
        "maszyna-scripts",
        "mmd-cab",
        "mmd-cab-corpus",
        "mmd-cab-script",
        "mmd-sound",
        "mmd-sound-corpus",
        "mmd-sound-player",
        "forest-objects",
        "environment-window",
        "tokens",
        "content-path",
        "shape-complex",
        "shape-complex-gl",
        "shape-complex-corpus",
        "shape-complex-corpus-gl",
        "token-world",
        "token-shape-gl",
        "settings",
        "osm-data",
        "elevation-ui",
        "activity-ui",
        "timetable-ui",
        "activity-roundtrip",
        "activity-edit",
        "activity-check",
        "activity-check-route",
        "activity-export",
        "simulation-core",
        "simulation-route",
        "simulation-boarding",
        "simulation-host",
        "simulation-ui",
        "simulation-session",
        "simulation-wire",
        "server-simulation",
        "simulation-scaling",
        "simulation-events",
        "simulation-coupling",
        "simulation-characters",
        "simulation-work",
        "level-crossings",
        "road-cars",
        "timetable-read",
        "timetable-route",
        "timetable-trains",
        "timetable-commands",
        "timetable-commands-more",
        "new-route",
        "tdb-load",
        "tdb-roundtrip",
        "path-edit",
        "path-roundtrip",
        "parser-exponents",
        "tdb-ordering",
        "tdb-editing",
        "track-cant",
        "track-shape-analysis",
        "track-profile-filters",
        "track-cant-benchmark",
        "server",
        "route-switch",
        "explore-window",
        "explore-lists",
        "explore-start",
        "explore-wait",
        "track-monitor",
        "tdb-fields",
        "terrain-files",
        "terrain-tfile",
        "quadtree-recovery",
        "terrain-grid",
        "terrain-edges",
        "terrain-raw-benchmark",
        "terrain-brush-benchmark",
        "terrain-brush",
        "terrain-normals",
        "terrain-normal-benchmark",
        "terrain-material",
        "terrain-material-gl",
        "transfer-mesh",
        "transfer-depth-gl",
        "terrain-mesh-gl",
        "terrain-material-benchmark"
    };
}

int TsreTests::run(const TestRunOptions &opts) {
    const QString suite = suiteNameNormalized(opts.suite);

    Game::gui = false;
    // Suites named -gl test the OpenGL renderer, whichever the profile selects.
    const QScopedValueRollback<QString> backend(
            Game::renderBackend, suite.endsWith("-gl") ? QString("opengl") : Game::renderBackend);

    if (suite.isEmpty() || suite == "flex-point")
        return runFlexPointSuite(opts.verbose);

    if (suite == "flex")
        return runFlexSuite(opts.casesFile, opts.verbose);

    if (suite == "route-load")
        return runRouteLoadSuite(opts);
    if (suite == "world-tile-loading")
        return runWorldTileLoadingSuite(opts);
    if (suite == "world-cells")
        return runWorldCellsSuite(opts);

    if (suite == "selection-id")
        return runSelectionIdSuite(opts.verbose);
    if (suite == "shape-materials")
        return runShapeMaterialsSuite(opts.casesFile, opts.verbose);
    if (suite == "shape-lights")
        return runShapeLightsSuite(opts.verbose);
    if (suite == "shape-emitters")
        return runShapeEmittersSuite(opts.verbose);
    if (suite == "shape-axes")
        return runShapeAxesSuite(opts.verbose);
    if (suite == "car-gangways")
        return runCarGangwaysSuite(opts.verbose);
    if (suite == "mesh-store")
        return runMeshStoreSuite(opts.verbose);
    if (suite == "editor-tools")
        return runEditorToolsSuite(opts.verbose);
    if (suite == "map-view")
        return runMapViewSuite(opts.verbose);
    if (suite == "mesh-upload-rhi-benchmark")
        return runMeshUploadRhiBenchmark(opts.verbose);
    if (suite == "environment-map-gl")
        return runEnvironmentMapGlSuite(opts.verbose);
    if (suite == "water-gl")
        return runWaterGlSuite(opts.verbose);
    if (suite == "rhi-shaders")
        return runRhiShaderSuite(opts.verbose);
    if (suite == "texture-readback")
        return runTextureReadbackSuite(opts.verbose);
    if (suite == "local-lights")
        return runLocalLightsSuite(opts.verbose);
    if (suite == "time-of-day")
        return runTimeOfDaySuite(opts.verbose);
    if (suite == "sound")
        return runSoundSuite(opts.verbose);
    if (suite == "sound-corpus")
        return runSoundCorpus(opts.casesFile, opts.verbose);
    if (suite == "ogg-corpus")
        return runOggCorpus(opts.verbose);
    if (suite == "weather")
        return runWeatherSuite(opts.casesFile, opts.verbose);
    if (suite == "sky")
        return runSkySuite(opts.verbose);
    if (suite == "dxt-codec")
        return runDxtCodecSuite(opts.verbose);
    if (suite == "ktx2")
        return runKtx2Suite(opts.verbose);
    if (suite == "texture-load-benchmark")
        return runTextureLoadBenchmark(opts.casesFile, opts.verbose);
    if (suite == "texture-residency")
        return runTextureResidencySuite(opts.verbose);
    if (suite == "gltf-pbr-gl")
        return runGltfPbrGlSuite(opts.verbose);

    if (suite == "consist-preview-gl")
        return runConsistPreviewSuite(opts.verbose);

    if (suite == "renderer-capture")
        return runRendererCaptureSuite(opts.casesFile, opts.label, opts.verbose);

    if (suite == "renderer-compare")
        return runRendererCompareSuite(opts.casesFile, opts.baseline, opts.label, opts.verbose);

    if (suite == "shape-viewer-capture")
        return runShapeViewerCaptureSuite(opts.casesFile, opts.label, opts.verbose);

    if (suite == "shape-viewer-compare")
        return runShapeViewerCompareSuite(opts.casesFile, opts.baseline, opts.label, opts.verbose);

    if (suite == "paint-text")
        return runPaintTexSuite(opts.verbose);

    if (suite == "signal-selection")
        return runSignalSelectionSuite(opts.casesFile, opts.verbose);

    if (suite == "units-content")
        return runUnitsContentSuite(opts.verbose);
    if (suite == "units")
        return runUnitsSuite(opts.verbose);
    if (suite == "sigcfg")
        return runSigCfgSuite(opts.casesFile, opts.verbose);

    if (suite == "driving")
        return runDrivingSuite(opts.verbose);
    if (suite == "driving-corpus")
        return runDrivingCorpusSuite(opts.verbose);
    if (suite == "train-compare")
        return runTrainCompareSuite(opts.verbose);
    if (suite == "maszyna-brakes")
        return runMaszynaBrakesSuite(opts.verbose);
    if (suite == "steam")
        return runSteamSuite(opts.verbose);
    if (suite == "heating")
        return runSteamHeatingSuite(opts.verbose);
    if (suite == "exhaust-particles")
        return runExhaustParticlesSuite(opts.verbose);
    if (suite == "keys")
        return runKeysSuite(opts.verbose);
    if (suite == "cabview")
        return runCabViewSuite(opts.verbose);
    if (suite == "cabview-corpus")
        return runCabViewCorpusSuite(opts.verbose);
    if (suite == "vehicle-file")
        return runVehicleFileSuite(opts.verbose);
    if (suite == "vehicle-file-corpus")
        return runVehicleFileCorpusSuite(opts.verbose);
    if (suite == "vehicle-load")
        return runVehicleLoadBench(opts.verbose);
    if (suite == "eng-lights")
        return runEngLightsSuite(opts.verbose);
    if (suite == "shape-animation")
        return runShapeAnimationSuite(opts.verbose);
    if (suite == "car-animation")
        return runCarAnimationSuite(opts.verbose);
    if (suite == "script")
        return runScriptSuite(opts.verbose);
    if (suite == "rmlui")
        return runRmlUiSuite(opts.verbose);
    if (suite == "displays")
        return runDisplaysSuite(opts.verbose);
    if (suite == "display-render")
        return runDisplayRenderSuite(opts.casesFile, opts.verbose);
    if (suite == "cab3d")
        return runCab3DSuite(opts.verbose);
    if (suite == "night-textures")
        return runNightTexturesSuite(opts.verbose);
    if (suite == "gltf-lod")
        return runGltfLodSuite(opts.verbose);
    if (suite == "gltf-quantization")
        return runGltfQuantizationSuite(opts.casesFile, opts.verbose);
    if (suite == "shape-copies")
        return runShapeCopiesSuite(opts.verbose);
    if (suite == "gltf-load")
        return runGltfLoadBenchSuite(opts.casesFile, opts.verbose);
    if (suite == "gltf-skin")
        return runGltfSkinSuite(opts.verbose);
    if (suite == "humans-crowd")
        return runHumansCrowdSuite(opts.verbose);
    if (suite == "character-body")
        return runCharacterBodySuite(opts.verbose);
    if (suite == "walk-areas")
        return runWalkAreaSuite(opts.verbose);
    if (suite == "station-people")
        return runStationPeopleSuite(opts.verbose);
    if (suite == "e3d-file")
        return runE3dFileSuite(opts.verbose);
    if (suite == "e3d-corpus")
        return runE3dCorpusSuite(opts.verbose);
    if (suite == "e3d-shape")
        return runE3dShapeSuite(opts.verbose);
    if (suite == "maszyna-vehicle")
        return runMaszynaVehicleSuite(opts.verbose);
    if (suite == "maszyna-vehicle-corpus")
        return runMaszynaVehicleCorpusSuite(opts.verbose);
    if (suite == "vehicle-files")
        return runVehicleFilesSuite(opts.verbose);
    if (suite == "fiz-file")
        return runFizFileSuite(opts.verbose);
    if (suite == "fiz-corpus")
        return runFizCorpusSuite(opts.verbose);
    if (suite == "maszyna-scripts")
        return runMaszynaScriptsSuite(opts.verbose);
    if (suite == "mmd-cab")
        return runMmdCabSuite(opts.verbose);
    if (suite == "mmd-cab-corpus")
        return runMmdCabCorpusSuite(opts.verbose);
    if (suite == "mmd-cab-script")
        return runMmdCabScriptSuite(opts.verbose);
    if (suite == "mmd-sound")
        return runMmdSoundSuite(opts.verbose);
    if (suite == "mmd-sound-corpus")
        return runMmdSoundCorpusSuite(opts.verbose);
    if (suite == "mmd-sound-player")
        return runMmdSoundPlayerSuite(opts.verbose);
    if (suite == "forest-objects")
        return runForestObjectsSuite(opts.verbose);

    if (suite == "environment-window")
        return runEnvironmentWindowSuite(opts.casesFile, opts.verbose);

    if (suite == "shape-complex" || suite == "shape-complex-gl")
        return runSFileComplexSuite(opts.verbose, suite == "shape-complex-gl");
    if (suite == "shape-complex-corpus" || suite == "shape-complex-corpus-gl")
        return runSFileComplexCorpus(opts.casesFile, suite == "shape-complex-corpus-gl");

    if (suite == "content-path")
        return runContentPathSuite(opts.verbose);
    if (suite == "tokens")
        return runTokenIdSuite(opts.verbose);
    if (suite == "token-world" || suite == "token-shape-gl")
        return runTokenWorldSuite(opts.verbose, suite == "token-shape-gl");

    if (suite == "tdb-load")
        return runTdbLoadSuite(opts.verbose);
    if (suite == "path-edit")
        return runPathEditSuite(opts.verbose);
    if (suite == "path-roundtrip")
        return runPathRoundTripSuite(opts.casesFile, opts.verbose);
    if (suite == "tdb-roundtrip")
        return runTdbRoundTripSuite(opts.casesFile);
    if (suite == "parser-exponents")
        return runParserExponentSuite();
    if (suite == "tdb-ordering")
        return runTdbOrderingSuite();
    if (suite == "tdb-editing")
        return runTdbEditingSuite();
    if (suite == "tdb-fields")
        return runTrackNodeDataSuite();

    if (suite == "procedural-policy")
        return runProceduralPolicySuite(opts.verbose);

    if (suite == "dyntrack-road")
        return runDynTrackRoadSuite(opts.verbose);

    if (suite == "orts-profile")
        return runOrtsProfileSuite(opts.verbose);

    if (suite == "people-steering-benchmark")
        return runPeopleSteeringBenchmark(opts.verbose);
    if (suite == "procedural-profile-benchmark")
        return runProceduralProfileBenchmark(opts);

    if (suite == "settings")
        return runSettingsSuite(opts.verbose);

    if (suite == "osm-data")
        return runOsmDataSuite(opts.verbose);

    if (suite == "elevation-ui")
        return runElevationUiSuite(opts.casesFile, opts.verbose);

    if (suite == "activity-ui")
        return runActivityUiSuite(opts.verbose);
    if (suite == "timetable-ui")
        return runTimetableUiSuite(opts.verbose);

    if (suite == "activity-roundtrip")
        return runActivityRoundTripSuite(opts.casesFile, opts.verbose);

    if (suite == "activity-edit")
        return runActivityEditSuite(opts.verbose);

    if (suite == "activity-check")
        return runActivityCheckSuite(opts.verbose);

    if (suite == "activity-check-route")
        return runActivityCheckRouteSuite(opts.verbose);

    if (suite == "activity-export")
        return runActivityExportSuite(opts.verbose);

    if (suite == "simulation-core")
        return runSimulationCoreSuite(opts.verbose);
    if (suite == "simulation-events")
        return runSimulationEventsSuite(opts.verbose);
    if (suite == "simulation-coupling")
        return runSimulationCouplingSuite(opts.verbose);
    if (suite == "simulation-characters")
        return runSimulationCharactersSuite(opts.verbose);
    if (suite == "simulation-work")
        return runSimulationWorkSuite(opts.verbose);
    if (suite == "level-crossings")
        return runLevelCrossingsSuite(opts.verbose);
    if (suite == "road-cars")
        return runRoadCarsSuite(opts.verbose);
    if (suite == "timetable-read")
        return runTimetableReadSuite(opts.verbose);
    if (suite == "timetable-route")
        return runTimetableRouteSuite(opts.verbose);
    if (suite == "timetable-trains")
        return runTimetableTrainsSuite(opts.verbose);
    if (suite == "timetable-commands")
        return runTimetableCommandsSuite(opts.verbose);
    if (suite == "timetable-commands-more")
        return runTimetableMoreCommandsSuite(opts.verbose);

    if (suite == "simulation-route")
        return runSimulationRouteSuite(opts.verbose);

    if (suite == "simulation-boarding")
        return runSimulationBoardingSuite(opts.verbose);

    if (suite == "simulation-host")
        return runSimulationHostSuite(opts.verbose);

    if (suite == "simulation-ui")
        return runSimulationUiSuite(opts.verbose);

    if (suite == "simulation-session")
        return runSimulationSessionSuite(opts.verbose);

    if (suite == "simulation-wire")
        return runSimulationWireSuite(opts.verbose);

    if (suite == "server-simulation")
        return runServerSimulationSuite(opts.verbose);

    if (suite == "simulation-scaling")
        return runSimulationScalingSuite(opts.verbose);

    if (suite == "new-route")
        return runNewRouteSuite(opts.verbose);

    if (suite == "track-cant")
        return runTrackCantSuite(opts.verbose);
    if (suite == "track-shape-analysis")
        return runTrackShapeAnalysisSuite(opts.verbose);
    if (suite == "track-profile-filters")
        return runTrackProfileFiltersSuite(opts.verbose);
    if (suite == "server")
        return runServerSuite(opts.verbose);
    if (suite == "route-switch")
        return runRouteSwitchSuite(opts.verbose);
    if (suite == "explore-window")
        return runExploreWindowSuite(opts.verbose);
    if (suite == "explore-lists")
        return runExploreListsSuite(opts.verbose);
    if (suite == "explore-start")
        return runExploreStartSuite(opts.verbose);
    if (suite == "explore-wait")
        return runExploreWaitSuite(opts.verbose);
    if (suite == "track-monitor")
        return runTrackMonitorSuite(opts.verbose);
    if (suite == "track-cant-benchmark")
        return runTrackCantBenchmark(opts.verbose);

    if (suite == "terrain-grid")
        return runTerrainGridSuite(opts.verbose);

    if (suite == "terrain-edges")
        return runTerrainEdgeSuite(opts.verbose);

    if (suite == "quadtree-recovery")
        return runQuadTreeRecoverySuite(opts.verbose, opts.casesFile);

    if (suite == "terrain-files")
        return runTerrainFilesSuite(opts);

    if (suite == "terrain-raw-benchmark")
        return runTerrainRawBenchmark(opts);

    if (suite == "terrain-brush-benchmark")
        return runTerrainBrushBenchmark(opts);

    if (suite == "terrain-brush")
        return runTerrainBrushSuite(opts.verbose);

    if (suite == "terrain-normals")
        return runTerrainNormalSuite(opts.verbose);

    if (suite == "terrain-normal-benchmark")
        return runTerrainNormalBenchmark(opts);

    if (suite == "terrain-material" || suite == "terrain-material-benchmark")
        return runTerrainMaterialSuite(opts.verbose, suite == "terrain-material-benchmark");
    if (suite == "terrain-tfile")
        return runTerrainFileSuite(opts.verbose);
    if (suite == "terrain-material-gl")
        return runTerrainMaterialGlSuite();
    if (suite == "transfer-mesh")
        return runTransferMeshSuite(opts.verbose);
    if (suite == "transfer-depth-gl")
        return runTransferDepthGlSuite();
    if (suite == "terrain-mesh-gl")
        return runTerrainMeshGlSuite();

    if (suite == "all") {
        int rc = 0;
        rc = std::max(rc, runFlexSuite(opts.casesFile, opts.verbose));
        rc = std::max(rc, runFlexPointSuite(opts.verbose));
        rc = std::max(rc, runProceduralPolicySuite(opts.verbose));
        rc = std::max(rc, runDynTrackRoadSuite(opts.verbose));
        rc = std::max(rc, runOrtsProfileSuite(opts.verbose));
        rc = std::max(rc, runRouteLoadSuite(opts));
        rc = std::max(rc, runSelectionIdSuite(opts.verbose));
        rc = std::max(rc, runShapeMaterialsSuite(QString(), opts.verbose));
        rc = std::max(rc, runShapeLightsSuite(opts.verbose));
        rc = std::max(rc, runShapeEmittersSuite(opts.verbose));
        rc = std::max(rc, runShapeAxesSuite(opts.verbose));
        rc = std::max(rc, runCarGangwaysSuite(opts.verbose));
        rc = std::max(rc, runTokenIdSuite(opts.verbose));
        rc = std::max(rc, runTerrainFileSuite(opts.verbose));
        rc = std::max(rc, runTokenWorldSuite(opts.verbose));
        rc = std::max(rc, runSettingsSuite(opts.verbose));
        rc = std::max(rc, runOsmDataSuite(opts.verbose));
        rc = std::max(rc, runWeatherSuite(QString(), opts.verbose));
        rc = std::max(rc, runSkySuite(opts.verbose));
        rc = std::max(rc, runNewRouteSuite(opts.verbose));
        rc = std::max(rc, runTdbLoadSuite(opts.verbose));
        rc = std::max(rc, runTdbEditingSuite());
        rc = std::max(rc, runTrackCantSuite(opts.verbose));
        rc = std::max(rc, runTrackNodeDataSuite());
        rc = std::max(rc, runTerrainGridSuite(opts.verbose));
        rc = std::max(rc, runTerrainEdgeSuite(opts.verbose));
        rc = std::max(rc, runTerrainBrushSuite(opts.verbose));
        rc = std::max(rc, runTerrainNormalSuite(opts.verbose));
        rc = std::max(rc, runTerrainMaterialSuite(opts.verbose));
        return rc;
    }

    qWarning() << "[tests] unknown suite:" << opts.suite;
    qWarning() << "[tests] available suites:" << TsreTests::listSuites();
    return 2;
}
