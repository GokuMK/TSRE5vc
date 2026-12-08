/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/tests/RendererParityTestSuite.h>

#include <QKeyEvent>
#include <QKeySequence>
#include <QApplication>
#include <QScreen>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QMouseEvent>
#include <QWheelEvent>
#include <tsre/geo/TerrainOverlays.h>
#include <tsre/renderer/FrameLog.h>
#include <QJsonDocument>
#include <tsre/environment/WeatherGenerator.h>
#include <QJsonObject>
#include <QScopedValueRollback>
#include <QTextStream>
#include <QTimer>
#include <QDebug>

#include <algorithm>
#include <cmath>

#include <routeEditor/RouteEditorClient.h>
#include <routeEditor/RouteEditorGLWidget.h>
#include <shapeViewer/ShapeViewerGLWidget.h>
#include <tsre/shape/ComplexShape.h>
#include <tsre/camera/CameraConsist.h>
#include <tsre/camera/CameraRot.h>
#include <tsre/trains/ConLib.h>
#include <tsre/trains/Consist.h>
#include <tsre/trains/EngLib.h>
#include <tsre/trains/Eng.h>
#include <tsre/Game.h>
#include <tsre/geo/GeoCoordinates.h>
#include <tsre/geo/GeoPresetData.h>
#include <tsre/coords/CoordsCountryPlaces.h>
#include <tsre/world/TerrainLib.h>
#include <tsre/renderer/RenderStats.h>
#include <tsre/renderer/SelectionId.h>
#include <tsre/world/Ref.h>
#include <tsre/world/objects/ForestObj.h>
#include <tsre/world/Route.h>
#include <tsre/world/Tile.h>
#include <tsre/world/objects/TrackObj.h>
#include <tsre/tdb/TDB.h>
#include <tsre/tdb/TSectionDAT.h>
#include <tsre/tdb/TrackShape.h>
#include <tsre/world/TerrainLib.h>
#include <tsre/shape/ShapeLoader.h>
#include <settings/SettingsManager.h>
#include <tsre/sim/RemoteSimulationLink.h>
#include <tsre/sim/SimulationController.h>
#include <tsre/sound/SoundCsv.h>
#include <tsre/sound/SoundSystem.h>
#include <tsre/trains/Activity.h>
#include <QThread>
#include <QTime>
#include <tsre/math3d/GLMatrix.h>
#include <tsre/renderer/Mesh.h>
#include <tsre/renderer/MemoryLog.h>
#include <tsre/renderer/rhi/RhiContext.h>
#include <tsre/renderer/rhi/RhiTextures.h>
#include <tsre/humans/Crowd.h>
#include <QFileInfo>
#include <QSet>
#include <tsre/ogl/OglObj.h>
#include <tsre/procedural/OrtsTrackProfile.h>
#include <tsre/procedural/OrtsTrackProfileRenderer.h>
#include <tsre/procedural/ComplexTrackCache.h>
#include <tsre/procedural/TrackProfileFilters.h>
#include <tsre/tdb/TSectionDAT.h>
#include <tsre/tdb/TrackShape.h>
#include <tsre/texture/Texture.h>
#include <tsre/tdb/TSection.h>
#include <tsre/humans/StationWalkAreas.h>
#include <tsre/shape/ShapeLib.h>
#include <tsre/fileFunctions/ContentPath.h>
#include <tsre/texture/TexLib.h>
#include <tsre/texture/Texture.h>
#include <tsre/world/TerrainLibQt.h>

namespace {

// Tracks task 17 step 9: every junction track object in the loaded tiles
// set at once to a path other than its MainRoute (other) or back to it.
void setSwitchesOther(bool other) {
    if (Game::currentRoute == nullptr || Game::trackDB == nullptr || Game::trackDB->tsection == nullptr)
        return;
    int set = 0;
    for (Tile *tile : Game::currentRoute->tile) {
        if (tile == nullptr || tile->loaded != 1)
            continue;
        for (const auto &entry : tile->obiekty) {
            TrackObj *track = dynamic_cast<TrackObj *>(entry.second);
            if (track == nullptr)
                continue;
            const auto found = Game::trackDB->tsection->shape.find(track->sectionIdx);
            if (found == Game::trackDB->tsection->shape.end() || found->second == nullptr
                    || found->second->numpaths < 2 || found->second->mainroute < 0)
                continue;
            const int main = found->second->mainroute;
            track->setSwitchRoute(other ? (main == 0 ? 1 : 0) : -1, false);
            set++;
        }
    }
    qInfo().noquote() << "[tests:renderer-capture] switches" << (other ? "set to another path:" : "set back:") << set;
}

const char *CaptureLog = "[tests:renderer-capture]";

// Where memory goes after a view, for finding what grows as the camera
// jumps: the process, QRhi's allocations, library textures, meshes, and how
// many textures, shapes and world tiles are loaded.
QJsonObject memoryReport(const QString &view) {
    const MemoryLog::Process process = MemoryLog::process();
    QJsonObject memory;
    memory["privateMB"] = process.privateMB;
    memory["workingSetMB"] = process.workingSetMB;
    memory["peakWorkingSetMB"] = process.peakWorkingSetMB;
    memory["systemUsedMB"] = process.systemUsedMB;
    memory["systemTotalMB"] = process.systemTotalMB;
    memory["commitMB"] = process.commitMB;
    memory["commitLimitMB"] = process.commitLimitMB;
    // QRhi's allocator (Vulkan): memory its allocations use, and what its
    // blocks hold unused. The driver's total usage reads 0 on the Deck.
    double rhiUsedMB = -1, rhiUnusedMB = -1;
    if (RhiContext *context = RhiContext::instance(); context != nullptr && context->rhi() != nullptr) {
        const QRhiStats stats = context->rhi()->statistics();
        rhiUsedMB = double(stats.usedBytes) / 1048576.0;
        rhiUnusedMB = double(stats.unusedBytes) / 1048576.0;
        memory["rhiAllocations"] = double(stats.allocCount);
        memory["rhiBlocks"] = double(stats.blockCount);
    }
    memory["rhiUsedMB"] = rhiUsedMB;
    memory["rhiUnusedMB"] = rhiUnusedMB;
    memory["rhiTextures"] = RhiTextures::memorySummary();
    memory["meshes"] = Meshes::rhiTraceSummary();
    int textures = 0, uploaded = 0, failed = 0, waiting = 0;
    qint64 textureBytes = 0, textureCpuBytes = 0;
    // Entries of one file (a texture loaded anew instead of shared), and an
    // .ace and its .dds both loaded (one is chosen for both names).
    QHash<QString, int> files;
    int duplicates = 0;
    for (const auto &entry : TexLib::mtex) {
        const Texture *texture = entry.second;
        if (texture == nullptr)
            continue;
        ++textures;
        if (!ContentPath::synthetic(texture->pathid)) {
            const QString key = ContentPath::key(texture->pathid);
            if (files.contains(key))
                ++duplicates;
            ++files[key];
        }
        if (texture->glLoaded) {
            ++uploaded;
            textureBytes += texture->estimatedVramBytes();
        }
        if (texture->missing || texture->error)
            ++failed;
        // Loaded, never uploaded: its pixels wait in CPU memory for a draw.
        if (texture->loaded && !texture->glLoaded)
            ++waiting;
        textureCpuBytes += texture->estimatedCpuBytes();
    }
    int twins = 0;
    for (auto it = files.cbegin(); it != files.cend(); ++it)
        if (it.key().endsWith(".ace") && files.contains(it.key().left(it.key().size() - 4) + ".dds"))
            ++twins;
    memory["libraryTextures"] = textures;
    memory["libraryTexturesDuplicate"] = duplicates;
    memory["libraryTextureTwins"] = twins;
    memory["libraryTexturesUploaded"] = uploaded;
    memory["libraryTexturesFailed"] = failed;
    memory["libraryTextureMB"] = double(textureBytes) / 1048576.0;
    memory["libraryTexturesWaiting"] = waiting;
    memory["libraryTextureCpuMB"] = double(textureCpuBytes) / 1048576.0;
    memory["shapes"] = Game::currentShapeLib != nullptr ? int(Game::currentShapeLib->shape.size()) : -1;
    memory["worldTiles"] = Game::currentRoute != nullptr ? int(Game::currentRoute->tile.size()) : -1;
    const auto *terrain = dynamic_cast<const TerrainLibQt *>(Game::terrainLib);
    memory["terrainTiles"] = terrain != nullptr ? terrain->loadedTileCount(false) : -1;
    memory["distantTerrainTiles"] = terrain != nullptr ? terrain->loadedTileCount(true) : -1;
    qInfo().noquote() << CaptureLog << view << "memory: private MB" << qRound(process.privateMB)
                      << "working set MB" << qRound(process.workingSetMB)
                      << "system used MB" << qRound(process.systemUsedMB) << "of" << qRound(process.systemTotalMB)
                      << "commit MB" << qRound(process.commitMB) << "of" << qRound(process.commitLimitMB)
                      << "| QRhi used MB" << qRound(rhiUsedMB) << "unused" << qRound(rhiUnusedMB)
                      << "| library textures" << textures << "duplicate" << duplicates << "twins" << twins
                      << "uploaded" << uploaded << "failed" << failed
                      << "MB" << qRound(double(textureBytes) / 1048576.0) << "waiting" << waiting
                      << "CPU MB" << qRound(double(textureCpuBytes) / 1048576.0)
                      << "| shapes" << memory["shapes"].toInt() << "world tiles" << memory["worldTiles"].toInt()
                      << "terrain tiles" << memory["terrainTiles"].toInt() << "distant" << memory["distantTerrainTiles"].toInt()
                      << "| textures" << memory["rhiTextures"].toString() << "| meshes" << memory["meshes"].toString();
    return memory;
}
const char *CompareLog = "[tests:renderer-compare]";

struct SettleOptions {
    int minFrames = 20;
    int stableFrames = 4;
    int maxFrames = 600;
    int maxSeconds = 240;
    int frameIntervalMs = 20;
};

struct Thresholds {
    double maxRmse = -1.0;
    double maxDiffPixelRatio = -1.0;
    int maxPickMismatches = -1;
};

struct ViewSpec {
    QString name;
    bool hasTile = false;
    int tileX = 0;
    int tileZ = 0;
    bool hasPos = false;
    float pos[3] = {0, 0, 0};
    // The camera by a simulated train (RouteEditorGLWidget::viewTrain), by
    // its back, or riding it with "trainView": "cab", "front" or "back"
    // (rideTrain, Follow's keys 1 to 3).
    int train = -1;
    QString trainView;
    // Riding the cab, its place (task maszyna 04: 1 pressed again): its 3D
    // cab's next viewpoints, then the window's eye.
    int cabPlace = 0;
    // Looking from it that way ("cabLook": [yaw, pitch] in degrees, as
    // core.startup.camera gives them; task renderer 46 C: a cab's ceiling).
    bool hasCabLook = false;
    float cabLook[2] = {0, 0};
    // Riding one of its vehicles (as its consist lists them) from an eye
    // looking at a point, both in that vehicle's frame (its front at the
    // origin, ahead -z, x to its right, metres): "trainVehicle", "trainEye",
    // "trainAt" (close views of its parts).
    int trainVehicle = -1;
    float trainEye[3] = {0, 0, 0};
    float trainAt[3] = {0, 0, 0};
    // The simulation run on to this time before the view ("HH:mm:ss",
    // after the file's "simulateTo"): what a train does a few seconds on,
    // such as doors opening at a stop.
    QString simulateTo;
    // The simulation run on by this many seconds after the view settled, and
    // its next frame captured, its motion over that step (motion blur, task
    // renderer 38).
    double motionSeconds = 0.0;
    // The camera's own move (m) and turn (degrees, yaw and pitch; riding,
    // the head's) over that step.
    float motionMove[3] = {0.0f, 0.0f, 0.0f};
    float motionTurn[2] = {0.0f, 0.0f};
    // Of the timing frames, how many move (the rest stand still: the
    // camera stopped); every frame saved (name-NN.png), to see what a move
    // does frame by frame.
    int motionFrames = -1;
    bool saveFrames = false;
    // Then the run played at a pace for so many simulated seconds, the view
    // ticking meanwhile (task sound 02: heard trains' shadows step only
    // while a run runs, not while it runs to a time); simulated seconds a
    // second.
    double runFor = 0.0;
    double runSpeed = 1.0;
    // Painted while it runs, as the view does (its tick pinning the frame,
    // then a paint), each paint a frame log line (TSRE_FRAME_LOG): the
    // smoothness of train motion in real time.
    bool runPaints = false;
    // Or the view left to its own timer while it runs ("runLive": the
    // event loop, the frame-rate limit, paints to the window and the idle
    // time between them), each paint a frame log line: a real session.
    bool runLive = false;
    // With "runLive": the world's own simulation runs meanwhile ("traffic":
    // car spawners' cars, animations, level crossings), paused for captures
    // otherwise; with a simulation too (task traffic 01).
    bool traffic = false;
    // Messages to the driven train's cab before that (task driving 02):
    // "commands": [["pantograph1", "down"], ["headlight", 2]].
    QVector<QPair<QString, QVariant>> commands;
    // The driven train given back to the AI before that ("leave": Leave
    // driving, task server 04's live checks).
    bool leave = false;
    // A walking character from the view's camera (task characters 02):
    // "walk": {"keys": ["W", "Shift"], "seconds": 2, "third": false}, the
    // keys held so long, then the character held for the capture, seen
    // from its eyes (or behind it); its place logged ("Character:").
    // "back": true: the run's character where it was left (Walk), not from
    // the camera (Here); "fly": true: Fly after it, the character left
    // standing, the camera behind it (step 5). A view without "walk" ends
    // walking where the camera is: the character left as it stands.
    bool walk = false;
    QStringList walkKeys;
    double walkSeconds = 0.0;
    bool walkThird = false;
    bool walkBack = false;
    bool walkFly = false;
    // Then the nearest usable thing of a kind used ("use": "board" or
    // "off"), "useSeconds" (4) more (task characters 03).
    QString walkUse;
    double walkUseSeconds = 4.0;
    // A timeline taken while the run runs, never paused (task sound 03, the
    // comparison with MaSzyna: one drive): its steps in order, each after
    // its wait ("after": simulated seconds after the step before ended),
    // its commands sent ("every": again each so many seconds) until its
    // value holds ("until": [name, ">=" or "<=", number], the driven cab
    // vehicle's value or speedKmh, or a list of them, any holding; "max":
    // seconds at most), "mark" logged
    // as it starts and "done" as it ends (TSRE_SOUND_CSV's marks.csv too);
    // "end": the run ends. "periodic": {"every": s, "commands": [...],
    // "release": [...]} through the run (the alerter: pressed, released
    // half a second later), "periodicMark" logged each time.
    struct Step {
        double after = 0.0;
        QVector<QPair<QString, QVariant>> commands;
        double every = 0.0;
        struct Condition {
            QString name;
            bool atMost = false;
            double value = 0.0;
        };
        QVector<Condition> until;
        double max = 0.0;
        QString mark;
        QString done;
        bool end = false;
    };
    QVector<Step> timeline;
    double periodicEvery = 0.0;
    QVector<QPair<QString, QVariant>> periodicCommands;
    QVector<QPair<QString, QVariant>> periodicRelease;
    QString periodicMark;
    // The driven train's cab vehicle's values logged after the view's run,
    // "logValues": ["mainPower", "controllerPosition"] (what its loco script
    // publishes; "missing" for one it does not).
    QStringList logValues;
    // Mouse actions on the view once it has settled (task driving 08: a 3D
    // cab's controls): ["press", x, y], ["move", x, y], ["release", x, y],
    // ["wheel", x, y, angle], pixels of the image; then the run played on
    // this many simulated seconds and the view settled again. With
    // mousePlaying the run plays while they act (a moving train under the
    // mouse), and ["tick", ms] lets it go on that long, then runs one view
    // tick with its frame not drawn before the next action. ["turn", yaw,
    // pitch] turns the head (degrees, as motionTurn) and draws the view
    // again (task maszyna 04: a desk off the start view). ["keydown", key]
    // and ["keyup", key] (QKeySequence's names: "E", "Esc"; task scripting
    // 10: E on a display, held, Esc), ["key", key] both with no frame
    // between (a tap: a frame here may take longer than a tap is); a key
    // with its modifiers ("Alt+R"). ["hold", key, ms]: down, that long with
    // no frame, up (task scripting 13: E held part way out on a machine
    // whose frames are longer than the hold).
    QVector<QVariantList> mouse;
    double mouseRunFor = 0.0;
    bool mousePlaying = false;
    bool hasOffset = false;
    float offset[3] = {0, 0, 0};
    bool hasRot = false;
    // Off the train the camera rides (an activity starts it in the player's
    // cab), standing at the view's place: the free camera's view.
    bool freeCamera = false;
    float rot[2] = {0, 0};
    // Map mode (task editor 04): centred on the view's ground position.
    bool map = false;
    float metresPerPixel = 2.0f;
    float bearing = 0.0f;
    bool fadedOverlay = false;
    bool osmData = false;
    bool osmTransparentAreas = false;
    bool imagery = false;
    // Map mode weather (task environment 01): the layer, a preset weather and
    // its seed, and its hours (NaN: the editor's time of day).
    bool weather = false;
    QString weatherPreset;
    quint32 weatherSeed = 1;
    // A generated front instead of a preset (WeatherGenerator::scenarioNames).
    QString weatherScenario;
    double weatherHeading = 70.0;
    double weatherSpeed = 35.0;
    double weatherArrival = 14.0;
    double weatherTime = std::nan("");
    // Time of day (hours) for this view; NaN keeps the profile's.
    double time = std::nan("");
    // Settings (key: JSON value) for this view and the following ones, applied
    // to the running editor as the Settings Editor's Apply to Running TSRE.
    QJsonObject settings;
    // Settling options of this view over the file's (minFrames, stableFrames, maxFrames).
    QJsonObject settle;
    // terrainOverlayTool actions run at the view's centre ("osm", "show"), and the
    // overlay opacity (0 to 1).
    QStringList overlayActions;
    double overlayOpacity = 1.0;
    // Path tool menu entries run on the selected path (task editor 06):
    // [entry, dx, dz], the entry ("start", "end", "other", "reverse",
    // "removeReverse", "removeWait", "repair") at the view's centre moved
    // by dx, dz metres.
    QJsonArray pathActions;
    // Measure Distance: from and to, metres from the view's centre (x east, z south).
    bool hasMeasure = false;
    float measure[4] = {0, 0, 0, 0};
    // Centred on a latitude and longitude through the route's projection, instead of
    // tile and pos (map views of OSM data).
    bool markers = false;  // Map > Markers
    bool terrain = true;   // Map > Terrain (off: a server's client's tiles may still come)
    // Map > Track Objects and Activity Objects: the kinds drawn (bits by
    // TrackItemMapLayer::Kind and MapActivityKind), all by default.
    unsigned trackObjectKinds = ~0u;
    unsigned activityKinds = ~0u;
    bool viewMarkers = false;  // 3D View > Markers
    bool hasLatLon = false;
    double lat = 0.0, lon = 0.0;
    // Edit the distant terrain (TerrainLib's current tree) for this view.
    bool editDistant = false;
    // Move the placed objects by this much (metres) before the view, as the
    // editor moves an object (cached shadow maps, task renderer 37).
    bool hasMoveObjects = false;
    float moveObjects[3] = {0.0f, 0.0f, 0.0f};
    // Tracks task 17 step 9: every junction track object in the loaded
    // tiles set at once to a path other than its MainRoute ("switchesOther":
    // true), or back to it (false); absent: as they are.
    bool hasSwitchesOther = false;
    bool switchesOther = false;
    // Height above the terrain, replacing the view's own height.
    bool hasAboveGround = false;
    float aboveGround = 0.0f;
    // Editor size for this view and the following ones, as when a tool
    // panel is hidden or shown (0: unchanged).
    int windowWidth = 0, windowHeight = 0;
};

// A static object placed for the capture only (not saved): a shape of the
// route's SHAPES directory, at an offset (x, height above the terrain, z)
// from the start view's position, turned by yaw degrees.
// A view's weather: a preset, or a front generated over the route's area
// (40 km around its track), at the view's weather time.
void applyViewWeather(RouteEditorGLWidget &widget, const ViewSpec &spec) {
    const int scenario = WeatherGenerator::scenarioNames().indexOf(spec.weatherScenario);
    if (scenario < 0) {
        widget.setDiagnosticWeather(spec.weatherPreset, spec.weatherSeed, spec.weatherTime);
        return;
    }
    WeatherGenerator::Settings s;
    s.scenario = WeatherGenerator::Scenario(scenario);
    s.heading = spec.weatherHeading;
    s.speed = spec.weatherSpeed;
    s.arrival = spec.weatherArrival;
    s.seed = spec.weatherSeed;
    double west, north, east, south;
    if (!widget.routeArea(west, north, east, south))
        return;
    s.west = west - 40000.0;
    s.east = east + 40000.0;
    s.south = south - 40000.0;
    s.north = north + 40000.0;
    widget.generateWeather(s);
    widget.setDiagnosticWeatherTime(spec.weatherTime);
}

struct PlacedObject {
    QString file;
    float offset[3] = {0.0f, 0.0f, 0.0f};
    float yaw = 0.0f;
    // At a tile and position of its own (y absolute) instead of an offset
    // from the start, which needs the terrain there.
    bool absolute = false;
    int tileX = 0;
    int tileZ = 0;
    float position[3] = {0.0f, 0.0f, 0.0f};
    // A forest instead of a static object: the forests.dat definition's
    // name ("file" unused), its area (metres) and population.
    QString forest;
    float area[2] = {100.0f, 100.0f};
    int population = 10;
    // Its W file's TSRERepaint (task shapes 18): a MaSzyna model's skin.
    QString repaint;
};

struct Options {
    QVector<PlacedObject> objects;
    int width = 960;
    int height = 540;
    QString outputDir = "renderer-parity";
    SettleOptions settle;
    int pickColumns = 16;
    int pickRows = 9;
    int timingFrames = 3;
    int diffTolerance = 16;
    bool hud = false;
    // The Route Editor's FPS counter, painted over the frame.
    bool fpsHud = false;
    bool compass = true;
    bool pointer = false;
    // The pick and pointer probes after each view render frames of their
    // own (a selection pass, a frame for the pointer's depth): off for
    // sequences of views (the camera moved frame by frame), which they
    // would interleave with frames the editor never draws.
    bool probes = true;
    // -1 keeps the profile setting.
    int shadows = -1;
    // Editor view toggles that have no profile setting.
    bool pivotPoints = false;
    bool snapable = false;
    // The editor's helpers all off, as 3D View > Unselect All (TrackDB and
    // section lines, track items, interactives, grids, markers, the pointer)
    // and the compass: the scene alone.
    bool hideAll = false;
    // The window shown on screen ("onScreen"), for views left to the view's
    // own timer ("runLive"): offscreen nothing presents, and only the
    // captures' own paints run.
    bool onScreen = false;
    // The display it is shown on ("screen": "secondary", the first one
    // that is not the primary, a number in Qt's list, or a part of a
    // screen's name or model): one nothing covers, as a covered window may
    // present less often or not at all. The log lists the screens.
    QString screen;
    // false: no image written per view (motion sequences timing frames: a
    // PNG takes half a second, a pause the loaders would use).
    bool saveImages = true;
    Thresholds thresholds;
    // Map mode layers: an activity and a path to select, by file name.
    QString activity;
    // Country code: Country Places written into the route (as Route > Generate Country
    // Places does) and selected as the marker set.
    QString countryPlaces;
    // A marker set to select by its Navi window name (for example "plan.kml").
    QString markerSet;
    QString path;
    // The activity's AI trains shown, as the Timetable window shows them:
    // "all", an AI train's place in the activity's traffic (the one
    // chosen), or both ("all,3").
    QString aiTrains;
    // A simulation of the activity run to this time of day ("08:10:00"),
    // or "start" (started, paused at its start, as Start does) before the
    // views (task simulation 01); the train outlined, and the one followed.
    QString simulateTo;
    int simulationChosen = -1;
    int simulationFollowed = -1;
    // The train driven from there (task driving 02), -1 none.
    int simulationDriven = -1;
    // A server's client (task server 05): "server": {"url": "ws://host:port",
    // "user", "password"}. The route comes from the server and the run is
    // the server's, run by its console: "simulateTo" ("start": any time)
    // waits for the run's frame paused at that time, and "runFor" for the
    // run's time to pass as the console plays it.
    QString serverUrl;
    QString serverUser;
    QString serverPassword;
    QVector<ViewSpec> views;
};

struct ImageDiff {
    bool valid = false;
    double rmse = 0.0;
    qint64 diffPixels = 0;
    qint64 pixels = 0;
    int maxChannelDiff = 0;
    QImage heatmap;
};

// "commands": [["pantograph1", "down"], ["headlight", 2]].
QVector<QPair<QString, QVariant>> readCommands(const QJsonValue &list) {
    QVector<QPair<QString, QVariant>> commands;
    for (const QJsonValue &command : list.toArray()) {
        const QJsonArray pair = command.toArray();
        if (pair.size() == 2)
            commands.push_back({pair.at(0).toString(), pair.at(1).toVariant()});
    }
    return commands;
}

// Messages to the driven train's cab, as their JSON values give them.
void sendCommands(const QVector<QPair<QString, QVariant>> &commands) {
    for (const auto &[name, value] : commands) {
        Sim::MessageValue sent = value.toString();
        if (value.typeId() == QMetaType::Bool)
            sent = value.toBool();
        else if (value.typeId() == QMetaType::Double || value.typeId() == QMetaType::Int
                 || value.typeId() == QMetaType::LongLong)
            sent = value.toDouble();
        Sim::SimulationController::instance()->command(name, sent);
    }
}

// A view's timeline while its run runs (ViewSpec::timeline).
class Timeline {
public:
    explicit Timeline(const ViewSpec &view) : spec(view) {}

    // The run's next moment: true when it ends.
    bool advance(Sim::SimulationController *simulation) {
        const double now = simulation->frame()->time;
        if (spec.periodicEvery > 0.0) {
            if (periodicNext < 0.0)
                periodicNext = now + spec.periodicEvery;
            if (now >= periodicNext) {
                sendCommands(spec.periodicCommands);
                releaseAt = now + 0.5;
                periodicNext = now + spec.periodicEvery;
                if (!spec.periodicMark.isEmpty())
                    mark(spec.periodicMark, now);
            }
            if (releaseAt >= 0.0 && now >= releaseAt) {
                sendCommands(spec.periodicRelease);
                releaseAt = -1.0;
            }
        }
        while (index < spec.timeline.size()) {
            const ViewSpec::Step &step = spec.timeline[index];
            if (waitFrom < 0.0)
                waitFrom = now;
            if (!started) {
                if (now < waitFrom + step.after)
                    return false;
                sendCommands(step.commands);
                started = true;
                begun = now;
                sent = now;
                if (!step.mark.isEmpty())
                    mark(step.mark, now);
            }
            if (!step.until.isEmpty()) {
                bool holds = false;
                for (const ViewSpec::Step::Condition &c : step.until) {
                    const double v = value(simulation, c.name);
                    holds = holds || (c.atMost ? v <= c.value : v >= c.value);
                }
                const bool late = step.max > 0.0 && now >= begun + step.max;
                if (!holds && !late) {
                    // Kept to its cadence (a tick lands late: the next one
                    // is not).
                    if (step.every > 0.0 && now >= sent + step.every) {
                        sendCommands(step.commands);
                        sent = std::max(sent + step.every, now - step.every);
                    }
                    return false;
                }
                if (!step.done.isEmpty())
                    mark(holds ? step.done : step.done + QStringLiteral(" (timeout)"), now);
            } else if (!step.done.isEmpty()) {
                mark(step.done, now);
            }
            if (step.end)
                return true;
            ++index;
            waitFrom = now;
            started = false;
        }
        return false;
    }

private:
    // The driven cab vehicle's value (a flag 0 or 1, a text's number), or
    // the driven train's speed (speedKmh); NaN unknown.
    static double value(Sim::SimulationController *simulation, const QString &name) {
        const auto driven = simulation->drivenValues();
        if (driven == nullptr)
            return std::nan("");
        if (name == QLatin1String("speedKmh")) {
            const auto frame = simulation->frame();
            return driven->train >= 0 && size_t(driven->train) < frame->trains.size()
                           ? std::fabs(frame->trains[size_t(driven->train)].state.speed) * 3.6
                           : std::nan("");
        }
        if (driven->cab < 0 || size_t(driven->cab) >= driven->values.size())
            return std::nan("");
        const auto &cab = driven->values[size_t(driven->cab)];
        const auto found = cab.constFind(name);
        if (found == cab.constEnd())
            return std::nan("");
        if (std::holds_alternative<bool>(*found))
            return std::get<bool>(*found) ? 1.0 : 0.0;
        return Sim::Message{QString(), *found}.number(std::nan(""));
    }

    void mark(const QString &event, double now) {
        qInfo().noquote() << CaptureLog << spec.name << "mark" << event << "at" << QString::number(now, 'f', 2);
        SoundCsv::mark(SoundSystem::clock(), now, event);
    }

    const ViewSpec &spec;
    int index = 0;
    double waitFrom = -1.0;
    bool started = false;
    double begun = 0.0;
    double sent = 0.0;
    double periodicNext = -1.0;
    double releaseAt = -1.0;
};

// A server's run (task server 05) paused at `target` seconds (any time when
// negative), as its console ran it: false after `ms`.
bool waitForServerRun(double target, int ms) {
    Sim::SimulationController *simulation = Sim::SimulationController::instance();
    QElapsedTimer waited;
    waited.start();
    qint64 told = 0;
    while (waited.elapsed() < ms) {
        QCoreApplication::processEvents();
        simulation->poll();
        const auto frame = simulation->frame();
        // A frame of the run itself, not the view's empty one (the review:
        // at "start" it was taken before any frame came).
        if (simulation->exists() && frame->runId != 0 && frame->runId == simulation->linkInUse()->runId()
                && frame->mode == Sim::RunMode::Paused && (target < 0.0 || std::fabs(frame->time - target) < 0.5))
            return true;
        // What the view has, every 30 s.
        if (waited.elapsed() - told >= 30000) {
            told = waited.elapsed();
            const auto *link = dynamic_cast<const Sim::RemoteSimulationLink *>(simulation->linkInUse());
            qInfo().noquote() << CaptureLog << "waiting for the server's run at" << target << ": shown"
                              << simulation->exists() << "link run" << simulation->linkInUse()->runId() << "frame run" << frame->runId
                              << "time" << frame->time << "paused" << (frame->mode == Sim::RunMode::Paused)
                              << "frames decoded" << (link != nullptr ? link->framesDecoded() : -1);
        }
        QThread::msleep(2);
    }
    return false;
}

void pumpEvents(int milliseconds) {
    QEventLoop loop;
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    loop.exec();
}

QByteArray imageHash(const QImage &image) {
    const QImage rgb = image.convertToFormat(QImage::Format_RGB32);
    return QCryptographicHash::hash(
                QByteArray::fromRawData(reinterpret_cast<const char *>(rgb.constBits()),
                                        rgb.sizeInBytes()),
                QCryptographicHash::Sha1);
}

bool readFloatArray(const QJsonValue &value, float *out, int count) {
    const QJsonArray array = value.toArray();
    if (array.size() != count)
        return false;
    for (int i = 0; i < count; ++i)
        out[i] = static_cast<float>(array[i].toDouble());
    return true;
}

bool loadOptions(const QString &casesFile, Options &options, QString &error) {
    if (casesFile.isEmpty()) {
        ViewSpec start;
        start.name = "start";
        options.views.push_back(start);
        return true;
    }
    QFile file(casesFile);
    if (!file.open(QIODevice::ReadOnly)) {
        error = QString("cannot open cases file %1").arg(casesFile);
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (!document.isObject()) {
        error = QString("invalid cases JSON: %1").arg(parseError.errorString());
        return false;
    }
    const QJsonObject root = document.object();
    options.width = root.value("width").toInt(options.width);
    options.height = root.value("height").toInt(options.height);
    options.outputDir = root.value("output").toString(options.outputDir);
    options.timingFrames = std::max(1, root.value("timingFrames").toInt(options.timingFrames));
    options.diffTolerance = root.value("diffTolerance").toInt(options.diffTolerance);
    options.hud = root.value("hud").toBool(options.hud);
    options.fpsHud = root.value("fpsHud").toBool(options.fpsHud);
    options.compass = root.value("compass").toBool(options.compass);
    options.pointer = root.value("pointer").toBool(options.pointer);
    options.probes = root.value("probes").toBool(options.probes);
    if (root.contains("shadows"))
        options.shadows = root.value("shadows").toBool() ? 1 : 0;
    options.pivotPoints = root.value("pivotPoints").toBool(options.pivotPoints);
    options.snapable = root.value("snapable").toBool(options.snapable);
    options.hideAll = root.value("hideAll").toBool(options.hideAll);
    options.onScreen = root.value("onScreen").toBool(options.onScreen);
    options.screen = root.value("screen").toString();
    options.saveImages = root.value("saveImages").toBool(options.saveImages);
    if (options.hideAll)
        options.compass = options.pointer = options.pivotPoints = options.snapable = false;

    const QJsonObject settle = root.value("settle").toObject();
    options.settle.minFrames = settle.value("minFrames").toInt(options.settle.minFrames);
    options.settle.stableFrames = settle.value("stableFrames").toInt(options.settle.stableFrames);
    options.settle.maxFrames = settle.value("maxFrames").toInt(options.settle.maxFrames);
    options.settle.maxSeconds = settle.value("maxSeconds").toInt(options.settle.maxSeconds);

    const QJsonArray pickGrid = root.value("pickGrid").toArray();
    if (pickGrid.size() == 2) {
        options.pickColumns = std::max(0, pickGrid[0].toInt());
        options.pickRows = std::max(0, pickGrid[1].toInt());
    }

    const QJsonObject thresholds = root.value("thresholds").toObject();
    options.thresholds.maxRmse = thresholds.value("maxRmse").toDouble(-1.0);
    options.thresholds.maxDiffPixelRatio = thresholds.value("maxDiffPixelRatio").toDouble(-1.0);
    options.thresholds.maxPickMismatches = thresholds.value("maxPickMismatches").toInt(-1);

    options.activity = root.value("activity").toString();
    options.countryPlaces = root.value("countryPlaces").toString();
    options.markerSet = root.value("markerSet").toString();
    options.path = root.value("path").toString();
    options.aiTrains = root.value("aiTrains").toVariant().toString();
    options.simulateTo = root.value("simulateTo").toString();
    options.simulationChosen = root.value("simulationChosen").toInt(-1);
    options.simulationFollowed = root.value("simulationFollowed").toInt(-1);
    options.simulationDriven = root.value("simulationDriven").toInt(-1);
    const QJsonObject server = root.value("server").toObject();
    options.serverUrl = server.value("url").toString();
    options.serverUser = server.value("user").toString();
    options.serverPassword = server.value("password").toString();

    const QJsonArray objects = root.value("objects").toArray();
    for (const QJsonValue &value : objects) {
        const QJsonObject object = value.toObject();
        PlacedObject placed;
        placed.file = object.value("file").toString();
        placed.forest = object.value("forest").toString();
        readFloatArray(object.value("area"), placed.area, 2);
        placed.population = object.value("population").toInt(placed.population);
        placed.repaint = object.value("repaint").toString();
        if (placed.file.isEmpty() && !placed.forest.isEmpty())
            placed.file = placed.forest;
        readFloatArray(object.value("offset"), placed.offset, 3);
        placed.yaw = float(object.value("yaw").toDouble(0.0));
        const QJsonArray objectTile = object.value("tile").toArray();
        if (objectTile.size() == 2 && readFloatArray(object.value("pos"), placed.position, 3)) {
            placed.absolute = true;
            placed.tileX = objectTile[0].toInt();
            placed.tileZ = objectTile[1].toInt();
        }
        if (placed.file.isEmpty()) {
            error = "placed object without a file";
            return false;
        }
        options.objects.push_back(placed);
    }

    const QJsonArray views = root.value("views").toArray();
    for (int i = 0; i < views.size(); ++i) {
        const QJsonObject object = views[i].toObject();
        ViewSpec view;
        view.name = object.value("name").toString(QString("view%1").arg(i));
        const QJsonArray tile = object.value("tile").toArray();
        if (tile.size() == 2) {
            view.hasTile = true;
            view.tileX = tile[0].toInt();
            view.tileZ = tile[1].toInt();
        }
        view.hasPos = readFloatArray(object.value("pos"), view.pos, 3);
        view.hasOffset = readFloatArray(object.value("offset"), view.offset, 3);
        view.hasRot = readFloatArray(object.value("rot"), view.rot, 2);
        view.freeCamera = object.value("freeCamera").toBool(false);
        view.map = object.value("mode").toString() == "map";
        view.train = object.value("train").toInt(-1);
        view.trainView = object.value("trainView").toString();
        view.cabPlace = object.value("cabPlace").toInt(0);
        view.hasCabLook = readFloatArray(object.value("cabLook"), view.cabLook, 2);
        view.trainVehicle = object.value("trainVehicle").toInt(-1);
        view.simulateTo = object.value("simulateTo").toString();
        view.motionSeconds = object.value("motionSeconds").toDouble(0.0);
        readFloatArray(object.value("motionMove"), view.motionMove, 3);
        readFloatArray(object.value("motionTurn"), view.motionTurn, 2);
        view.motionFrames = object.value("motionFrames").toInt(-1);
        view.saveFrames = object.value("saveFrames").toBool(false);
        view.runFor = object.value("runFor").toDouble(0.0);
        view.runSpeed = object.value("runSpeed").toDouble(1.0);
        view.runPaints = object.value("runPaints").toBool(false);
        view.runLive = object.value("runLive").toBool(false);
        view.traffic = object.value("traffic").toBool(false);
        view.commands = readCommands(object.value("commands"));
        view.leave = object.value("leave").toBool(false);
        const QJsonObject walk = object.value("walk").toObject();
        if (object.contains("walk")) {
            view.walk = true;
            for (const QJsonValue &key : walk.value("keys").toArray())
                view.walkKeys << key.toString();
            view.walkSeconds = walk.value("seconds").toDouble(0.0);
            view.walkThird = walk.value("third").toBool(false);
            view.walkBack = walk.value("back").toBool(false);
            view.walkFly = walk.value("fly").toBool(false);
            view.walkUse = walk.value("use").toString();
            view.walkUseSeconds = walk.value("useSeconds").toDouble(4.0);
        }
        for (const QJsonValue &item : object.value("timeline").toArray()) {
            const QJsonObject o = item.toObject();
            ViewSpec::Step step;
            step.after = o.value("after").toDouble(0.0);
            step.commands = readCommands(o.value("commands"));
            step.every = o.value("every").toDouble(0.0);
            QJsonArray until = o.value("until").toArray();
            if (!until.isEmpty() && !until.at(0).isArray())
                until = QJsonArray{until};
            for (const QJsonValue &c : until) {
                const QJsonArray condition = c.toArray();
                if (condition.size() == 3)
                    step.until.push_back({condition.at(0).toString(), condition.at(1).toString() == QLatin1String("<="),
                                          condition.at(2).toDouble()});
            }
            step.max = o.value("max").toDouble(0.0);
            step.mark = o.value("mark").toString();
            step.done = o.value("done").toString();
            step.end = o.value("end").toBool(false);
            view.timeline.push_back(step);
        }
        const QJsonObject periodic = object.value("periodic").toObject();
        view.periodicEvery = periodic.value("every").toDouble(0.0);
        view.periodicCommands = readCommands(periodic.value("commands"));
        view.periodicRelease = readCommands(periodic.value("release"));
        view.periodicMark = periodic.value("mark").toString();
        for (const QJsonValue &name : object.value("logValues").toArray())
            view.logValues << name.toString();
        for (const QJsonValue &action : object.value("mouse").toArray())
            view.mouse.push_back(action.toArray().toVariantList());
        view.mouseRunFor = object.value("mouseRunFor").toDouble(0.0);
        view.mousePlaying = object.value("mousePlaying").toBool(false);
        readFloatArray(object.value("trainEye"), view.trainEye, 3);
        readFloatArray(object.value("trainAt"), view.trainAt, 3);
        view.metresPerPixel = float(object.value("metresPerPixel").toDouble(2.0));
        view.bearing = float(object.value("bearing").toDouble(0.0));
        view.fadedOverlay = object.value("fadedOverlay").toBool(false);
        view.osmData = object.value("osmData").toBool(false);
        view.osmTransparentAreas = object.value("osmTransparentAreas").toBool(false);
        view.imagery = object.value("imagery").toBool(false);
        view.weather = object.value("weather").toBool(false);
        view.weatherPreset = object.value("weatherPreset").toString();
        view.weatherSeed = quint32(object.value("weatherSeed").toInt(1));
        view.weatherScenario = object.value("weatherScenario").toString();
        view.weatherHeading = object.value("weatherHeading").toDouble(70.0);
        view.weatherSpeed = object.value("weatherSpeed").toDouble(35.0);
        view.weatherArrival = object.value("weatherArrival").toDouble(14.0);
        if (object.contains("weatherTime"))
            view.weatherTime = object.value("weatherTime").toDouble();
        if (object.contains("time"))
            view.time = object.value("time").toDouble();
        view.settings = object.value("settings").toObject();
        // Its own settling, over the file's (a frame right after a turn).
        view.settle = object.value("settle").toObject();
        for (const QJsonValue &action : object.value("overlay").toArray())
            view.overlayActions << action.toString();
        view.overlayOpacity = object.value("overlayOpacity").toDouble(1.0);
        view.pathActions = object.value("pathActions").toArray();
        const QJsonArray measure = object.value("measure").toArray();
        view.hasMeasure = measure.size() == 4;
        for (int i = 0; i < 4 && view.hasMeasure; ++i)
            view.measure[i] = float(measure[i].toDouble());
        view.markers = object.value("markers").toBool(false);
        view.terrain = object.value("terrain").toBool(true);
        view.trackObjectKinds = unsigned(object.value("trackObjectKinds").toInteger(-1));
        view.activityKinds = unsigned(object.value("activityKinds").toInteger(-1));
        view.viewMarkers = object.value("viewMarkers").toBool(false);
        const QJsonArray latLon = object.value("latLon").toArray();
        view.hasLatLon = latLon.size() == 2;
        if (view.hasLatLon) {
            view.lat = latLon[0].toDouble();
            view.lon = latLon[1].toDouble();
        }
        view.editDistant = object.value("editDistant").toBool(false);
        view.hasMoveObjects = readFloatArray(object.value("moveObjects"), view.moveObjects, 3);
        view.hasSwitchesOther = object.contains("switchesOther");
        view.switchesOther = object.value("switchesOther").toBool(false);
        view.hasAboveGround = object.contains("aboveGround");
        if (object.value("windowSize").isArray() && object.value("windowSize").toArray().size() == 2) {
            view.windowWidth = object.value("windowSize").toArray()[0].toInt(0);
            view.windowHeight = object.value("windowSize").toArray()[1].toInt(0);
        }
        view.aboveGround = float(object.value("aboveGround").toDouble(0.0));
        if (view.hasTile != view.hasPos) {
            error = QString("view %1 needs both tile and pos").arg(view.name);
            return false;
        }
        options.views.push_back(view);
    }
    if (options.views.isEmpty()) {
        ViewSpec start;
        start.name = "start";
        options.views.push_back(start);
    }
    return true;
}

// Captures for one route live under <output>/<route>/<label>/.
QString routeOutputDir(const Options &options) {
    return QDir(options.outputDir).absoluteFilePath(Game::route);
}

// A label names a capture directory, so it must be a single path component.
bool validLabel(const QString &label) {
    return !label.isEmpty() && label != "." && label != ".."
            && !label.contains('/') && !label.contains('\\');
}

ImageDiff compareImages(const QImage &baselineImage, const QImage &currentImage, int tolerance) {
    ImageDiff diff;
    const QImage a = baselineImage.convertToFormat(QImage::Format_RGB32);
    const QImage b = currentImage.convertToFormat(QImage::Format_RGB32);
    if (a.size() != b.size() || a.isNull())
        return diff;
    diff.valid = true;
    diff.heatmap = QImage(a.size(), QImage::Format_RGB32);
    double squared = 0.0;
    for (int y = 0; y < a.height(); ++y) {
        const QRgb *rowA = reinterpret_cast<const QRgb *>(a.constScanLine(y));
        const QRgb *rowB = reinterpret_cast<const QRgb *>(b.constScanLine(y));
        QRgb *out = reinterpret_cast<QRgb *>(diff.heatmap.scanLine(y));
        for (int x = 0; x < a.width(); ++x) {
            const int dr = std::abs(qRed(rowA[x]) - qRed(rowB[x]));
            const int dg = std::abs(qGreen(rowA[x]) - qGreen(rowB[x]));
            const int db = std::abs(qBlue(rowA[x]) - qBlue(rowB[x]));
            const int maxDiff = std::max(dr, std::max(dg, db));
            squared += dr * dr + dg * dg + db * db;
            diff.maxChannelDiff = std::max(diff.maxChannelDiff, maxDiff);
            if (maxDiff > tolerance) {
                diff.diffPixels++;
                // Red: the current capture differs; brightness follows the difference.
                out[x] = qRgb(128 + maxDiff / 2, 0, 0);
            } else {
                // Dimmed baseline image keeps the context readable.
                const int gray = qGray(rowA[x]) / 4;
                out[x] = qRgb(gray, gray, gray);
            }
        }
    }
    diff.pixels = qint64(a.width()) * a.height();
    diff.rmse = std::sqrt(squared / (3.0 * diff.pixels));
    return diff;
}

QString kindName(SelectionIdCodec::Kind kind) {
    switch (kind) {
    case SelectionIdCodec::Kind::None: return "none";
    case SelectionIdCodec::Kind::WorldObject: return "world";
    case SelectionIdCodec::Kind::Terrain: return "terrain";
    case SelectionIdCodec::Kind::ActivityObject: return "activity";
    case SelectionIdCodec::Kind::DatabaseItem: return "tdb-item";
    case SelectionIdCodec::Kind::ActivityService: return "service";
    default: return "unknown";
    }
}

QString describeSelection(quint32 id) {
    const SelectionIdCodec::DecodedSelection decoded = SelectionIdCodec::decode(id);
    if (!decoded.valid)
        return QString("invalid(0x%1)").arg(id, 8, 16, QChar('0'));
    switch (decoded.kind) {
    case SelectionIdCodec::Kind::None:
        return "none";
    case SelectionIdCodec::Kind::WorldObject:
        return QString("world tile(%1,%2) obj %3 part %4")
                .arg(decoded.tileXOffset).arg(decoded.tileZOffset)
                .arg(decoded.primaryId).arg(decoded.part);
    case SelectionIdCodec::Kind::Terrain:
        return QString("terrain tile(%1,%2) patch %3")
                .arg(decoded.tileXOffset).arg(decoded.tileZOffset).arg(decoded.patchId);
    case SelectionIdCodec::Kind::DatabaseItem:
        return QString("tdb-item db %1 item %2")
                .arg(static_cast<int>(decoded.databaseKind)).arg(decoded.databaseItemId);
    default:
        return QString("%1 %2 part %3").arg(kindName(decoded.kind))
                .arg(decoded.primaryId).arg(decoded.part);
    }
}

// Same selectable thing, ignoring the sub-part.
bool sameSelectionTarget(quint32 a, quint32 b) {
    const SelectionIdCodec::DecodedSelection da = SelectionIdCodec::decode(a);
    const SelectionIdCodec::DecodedSelection db = SelectionIdCodec::decode(b);
    if (da.valid != db.valid || da.kind != db.kind)
        return false;
    return da.tileXOffset == db.tileXOffset && da.tileZOffset == db.tileZOffset
            && da.primaryId == db.primaryId && da.patchId == db.patchId
            && da.databaseKind == db.databaseKind && da.databaseItemId == db.databaseItemId;
}

QString number(double value, int precision = 2) {
    return QString::number(value, 'f', precision);
}

QJsonObject readJsonObject(const QString &path, QString &error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = QString("cannot open %1").arg(path);
        return QJsonObject();
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (!document.isObject()) {
        error = QString("invalid JSON in %1: %2").arg(path, parseError.errorString());
        return QJsonObject();
    }
    return document.object();
}

quint64 jsonCount(const QJsonObject &stats, const QString &phase, const QString &field) {
    return quint64(stats["phases"].toObject()[phase].toObject()[field].toDouble());
}

} // namespace

int TsreTests::runRendererCaptureSuite(const QString &casesFile, const QString &label,
                                        bool verbose) {
    Q_UNUSED(verbose);
    Options options;
    QString error;
    if (!loadOptions(casesFile, options, error)) {
        qWarning() << CaptureLog << error;
        return 2;
    }
    if (!validLabel(label)) {
        qWarning() << CaptureLog << "invalid capture label:" << label;
        return 2;
    }
    // A server's client: the route the server's (its root holds the heavy
    // folders only).
    const bool client = !options.serverUrl.isEmpty();
    if (!(client ? Game::checkClientRoot(Game::root) : Game::checkRoot(Game::root))) {
        qWarning() << CaptureLog << "invalid MSTS root:" << Game::root;
        return 2;
    }
    if (!client && (Game::route.trimmed().isEmpty() || !Game::checkRoute(Game::route))) {
        qWarning() << CaptureLog << "route not found:" << Game::route;
        return 2;
    }

    QString outputDir;
    const auto makeOutputDir = [&] {
        outputDir = QDir(routeOutputDir(options)).absoluteFilePath(label);
        if (QDir().mkpath(outputDir))
            return true;
        qWarning() << CaptureLog << "cannot create output directory" << outputDir;
        return false;
    };
    if (!client && !makeOutputDir())
        return 2;

    QScopedValueRollback<bool> restoreFpsHud(Game::editorFpsHudEnabled, options.fpsHud);
    // Animated shading (water waves) must stand still to settle.
    QScopedValueRollback<bool> restoreAnimation(Game::animationFrozen, true);
    QScopedValueRollback<bool> restoreHud(Game::hudEnabled, options.hud);
    QScopedValueRollback<bool> restoreCompass(Game::viewCompass, options.compass);
    QScopedValueRollback<bool> restorePointer(Game::viewPointer3d, options.pointer);
    QScopedValueRollback<int> restoreShadows(Game::shadowsEnabled);
    if (options.shadows >= 0)
        Game::shadowsEnabled = options.shadows > 0 ? std::max(1, Game::shadowsEnabled) : 0;
    QScopedValueRollback<bool> restorePivots(Game::showWorldObjPivotPoints, options.pivotPoints);
    QScopedValueRollback<bool> restoreSnapable(Game::viewSnapable, options.snapable);
    QScopedValueRollback<bool> restoreTrackDb(Game::viewTrackDbLines, Game::viewTrackDbLines && !options.hideAll);
    QScopedValueRollback<bool> restoreTsection(Game::viewTsectionLines, Game::viewTsectionLines && !options.hideAll);
    QScopedValueRollback<bool> restoreTrackItems(Game::renderTrItems, Game::renderTrItems && !options.hideAll);
    QScopedValueRollback<bool> restoreInteractives(Game::viewInteractives, Game::viewInteractives && !options.hideAll);
    QScopedValueRollback<bool> restoreWorldGrid(Game::viewWorldGrid, Game::viewWorldGrid && !options.hideAll);
    QScopedValueRollback<bool> restoreTileGrid(Game::viewTileGrid, Game::viewTileGrid && !options.hideAll);
    QScopedValueRollback<bool> restoreTerrainGrid(Game::viewTerrainGrid, Game::viewTerrainGrid && !options.hideAll);
    RenderStats::setEnabled(true);

    RouteEditorGLWidget widget;
    if (!options.onScreen)
        widget.setAttribute(Qt::WA_DontShowOnScreen);
    widget.resize(options.width, options.height);
    if (options.onScreen && !options.screen.isEmpty()) {
        const QList<QScreen *> screens = QGuiApplication::screens();
        QScreen *chosen = nullptr;
        bool number = false;
        const int index = options.screen.toInt(&number);
        for (int i = 0; i < screens.size(); ++i) {
            QScreen *screen = screens[i];
            qInfo().noquote() << CaptureLog << "screen" << i << screen->name() << screen->manufacturer()
                              << screen->model() << screen->geometry()
                              << (screen == QGuiApplication::primaryScreen() ? "primary" : "");
            const bool wanted = number ? i == index
                    : options.screen.compare("secondary", Qt::CaseInsensitive) == 0
                    ? screen != QGuiApplication::primaryScreen()
                    : screen->name().contains(options.screen, Qt::CaseInsensitive)
                            || screen->model().contains(options.screen, Qt::CaseInsensitive);
            if (wanted && chosen == nullptr)
                chosen = screen;
        }
        if (chosen != nullptr) {
            widget.move(chosen->geometry().topLeft() + QPoint(8, 30));
            qInfo().noquote() << CaptureLog << "shown on" << chosen->name() << chosen->geometry();
        } else {
            qWarning().noquote() << CaptureLog << "no screen" << options.screen;
        }
    }
    QElapsedTimer loadTimer;
    loadTimer.start();
    if (client) {
        // As the editor's window does: the route loaded once the server
        // sends it, entered once its files have come.
        RouteEditorClient *serverClient = new RouteEditorClient(options.serverUrl, options.serverUser,
                                                                options.serverPassword);
        Game::serverClient = serverClient;
        bool entered = false;
        QObject::connect(serverClient, &RouteEditorClient::loadRoute, &widget, [&widget] { widget.initRoute(); });
        QObject::connect(&widget, &RouteEditorGLWidget::showWindow, &widget, [&entered] { entered = true; });
        serverClient->connectNow();
        QElapsedTimer waited;
        waited.start();
        while (!entered && waited.elapsed() < 300000) {
            QCoreApplication::processEvents();
            QThread::msleep(2);
        }
        if (!entered) {
            qWarning() << CaptureLog << "no route from the server" << options.serverUrl;
            return 2;
        }
        if (!makeOutputDir())
            return 2;
    } else if (!widget.initRoute()) {
        qWarning() << CaptureLog << "route failed to load:" << Game::route;
        return 2;
    }
    // Traffic and animation advance with wall-clock time, which separate
    // processes do not share.
    widget.setSimulationPaused(true);
    widget.show();
    QApplication::processEvents();
    if (!widget.isValid()) {
        qWarning() << CaptureLog << "no valid OpenGL context";
        return 2;
    }
    Game::PixelRatio = widget.devicePixelRatioF();
    qInfo() << CaptureLog << label << "route" << Game::route
            << "loaded in" << loadTimer.elapsed() << "ms";

    int startTileX = 0, startTileZ = 0;
    float startPos[3];
    float startRot[2];
    widget.diagnosticView(startTileX, startTileZ, startPos, startRot[0], startRot[1]);
    QVector<WorldObj *> placedObjects;
    for (const PlacedObject &placed : options.objects) {
        Ref::RefItem item;
        item.type = "static";
        item.filename.push_back(placed.file);
        item.currentFilename = placed.file;
        if (!placed.forest.isEmpty()) {
            // As the editor's forest items: the definition, area and
            // population packed in the value (ForestObj::getRefInfo).
            int definition = -1;
            for (int i = 0; i < ForestObj::forestList.size(); ++i)
                if (ForestObj::forestList[i].name == placed.forest)
                    definition = i;
            if (definition < 0) {
                qWarning() << CaptureLog << "no forest definition" << placed.forest;
                continue;
            }
            item.type = "forest";
            item.value = (long long)definition & 0xFFFF;
            item.value |= ((long long)placed.area[0] & 0xFFF) << 16;
            item.value |= ((long long)placed.area[1] & 0xFFF) << 28;
            item.value |= ((long long)placed.population & 0xFFFFFF) << 40;
        }
        int tileX = startTileX, tileZ = startTileZ;
        float position[3] = {startPos[0] + placed.offset[0], 0.0f, startPos[2] + placed.offset[2]};
        if (placed.absolute) {
            tileX = placed.tileX;
            tileZ = placed.tileZ;
            std::copy(placed.position, placed.position + 3, position);
        } else {
            Game::check_coords(tileX, tileZ, position);
            position[1] = Game::terrainLib->getHeight(tileX, tileZ, position[0], position[2]) + placed.offset[1];
        }
        float rotation[4];
        float up[3] = {0.0f, 1.0f, 0.0f};
        Quat::setAxisAngle(rotation, up, placed.yaw * float(M_PI) / 180.0f);
        WorldObj *placedObject = widget.currentRoute() != nullptr
                ? widget.currentRoute()->placeObject(tileX, tileZ, position, rotation, 0.0f, &item) : nullptr;
        if (placedObject == nullptr)
            qWarning() << CaptureLog << "could not place" << placed.file;
        else {
            placedObject->tsreRepaint = placed.repaint;
            placedObjects.push_back(placedObject);
        }
    }

    if (!client) {
        widget.setDiagnosticActivity(options.activity, options.path);
        widget.setDiagnosticAITrains(options.aiTrains);
    }
    if (!options.simulateTo.isEmpty()) {
        Sim::SimulationController *simulation = Sim::SimulationController::instance();
        const QTime time = QTime::fromString(options.simulateTo, "HH:mm:ss");
        QString error;
        Activity *activity = widget.currentRoute() != nullptr ? widget.currentRoute()->getCurrentActivity() : nullptr;
        const bool started = client
                ? (options.simulateTo == "start" || time.isValid())
                        && waitForServerRun(options.simulateTo == "start" ? -1.0 : time.msecsSinceStartOfDay() / 1000, 600000)
                : options.simulateTo == "start" ? simulation->start(activity, &error)
                : time.isValid() && simulation->runTo(activity, time.msecsSinceStartOfDay() / 1000, &error);
        if (!started && client)
            error = "the server's run is not paused at " + options.simulateTo;
        // The run's activity chosen, as Activity Tools chooses it on a
        // client (the map shows its trains).
        if (started && client && widget.currentRoute() != nullptr) {
            widget.currentRoute()->activitySelected(simulation->activity());
            widget.setDiagnosticAITrains(options.aiTrains);
        }
        if (!started) {
            qWarning() << CaptureLog << "no simulation:" << error;
        } else {
            QElapsedTimer waited;
            waited.start();
            while (waited.elapsed() < 300000) {
                QCoreApplication::processEvents();
                simulation->poll();
                const auto frame = simulation->frame();
                if (frame->acknowledged >= simulation->lastCommand() && frame->mode == Sim::RunMode::Paused)
                    break;
                QThread::msleep(2);
            }
            simulation->choose(options.simulationChosen);
            simulation->follow(options.simulationFollowed);
            // A train taken over (task driving 02): driven once its model has
            // stepped (its values there).
            if (options.simulationDriven >= 0) {
                QString driveError;
                if (!simulation->drive(options.simulationDriven, &driveError))
                    qWarning() << CaptureLog << "not driven:" << driveError;
                QElapsedTimer driving;
                driving.start();
                while (driving.elapsed() < 10000) {
                    QCoreApplication::processEvents();
                    simulation->poll();
                    if (simulation->frame()->isDriven(options.simulationDriven))
                        break;
                    QThread::msleep(2);
                }
                qInfo().noquote() << CaptureLog << "driven" << simulation->frame()->driven;
            }
            qInfo().noquote() << CaptureLog << "simulated to" << simulation->frame()->time << "in" << waited.elapsed()
                              << "ms, input" << simulation->inputMilliseconds() << "ms:" << simulation->statusText();
            // The trains by number, as the views name them.
            for (const Sim::TrainPlan &plan : simulation->input()->trains)
                qInfo().noquote() << CaptureLog << "train" << plan.id << (plan.player ? "player" : "AI") << plan.service
                                  << QTime::fromMSecsSinceStartOfDay(plan.startTime % 86400 * 1000).toString("HH:mm:ss")
                                  << simulation->stateText(plan.id);
        }
    }
    if (!options.countryPlaces.isEmpty() && widget.currentRoute() != nullptr) {
        GeoPlacePresetIndex places;
        QString placesError;
        const QString code = options.countryPlaces.trimmed().toUpper();
        const QString file = QDir(Game::root).filePath(QStringLiteral("ROUTES/%1/%2")
                .arg(Game::route, CoordsCountryPlaces::fileNameForCountry(code)));
        if (!places.loadDefault(&placesError) || !CoordsCountryPlaces::write(file, code, places, &placesError)
                || !widget.currentRoute()->reloadCountryPlaces(code, &placesError))
            qWarning() << CaptureLog << "country places" << code << placesError;
        else
            widget.currentRoute()->setMkrFile(QStringLiteral("| Country places: %1").arg(code));
    }
    if (!options.markerSet.isEmpty() && widget.currentRoute() != nullptr) {
        if (!widget.currentRoute()->getMkrList().contains(options.markerSet))
            qWarning() << CaptureLog << "no marker set" << options.markerSet;
        widget.currentRoute()->setMkrFile(options.markerSet);
    }
    QJsonArray viewReports;
    for (const ViewSpec &spec : options.views) {
        QElapsedTimer viewTimer;
        viewTimer.start();
        if (spec.leave && Sim::SimulationController::instance()->exists()) {
            Sim::SimulationController *simulation = Sim::SimulationController::instance();
            simulation->leave();
            QElapsedTimer waited;
            waited.start();
            while (waited.elapsed() < 10000 && !simulation->frame()->driven.empty()) {
                QCoreApplication::processEvents();
                simulation->poll();
                QThread::msleep(2);
            }
            qInfo().noquote() << CaptureLog << spec.name << "left: driven" << simulation->frame()->driven;
        }
        sendCommands(spec.commands);
        if (!spec.simulateTo.isEmpty()) {
            Sim::SimulationController *simulation = Sim::SimulationController::instance();
            const QTime time = QTime::fromString(spec.simulateTo, "HH:mm:ss");
            QString error;
            Activity *activity = widget.currentRoute() != nullptr ? widget.currentRoute()->getCurrentActivity() : nullptr;
            if (!time.isValid()
                    || (client ? !waitForServerRun(time.msecsSinceStartOfDay() / 1000, 600000)
                               : !simulation->runTo(activity, time.msecsSinceStartOfDay() / 1000, &error))) {
                qWarning() << CaptureLog << spec.name << "no simulation to" << spec.simulateTo << error;
            } else {
                QElapsedTimer waited;
                waited.start();
                while (waited.elapsed() < 300000) {
                    QCoreApplication::processEvents();
                    simulation->poll();
                    const auto frame = simulation->frame();
                    if (frame->acknowledged >= simulation->lastCommand() && frame->mode == Sim::RunMode::Paused)
                        break;
                    QThread::msleep(2);
                }
                qInfo().noquote() << CaptureLog << spec.name << "simulated to" << simulation->frame()->time
                                  << (spec.train >= 0 ? simulation->stateText(spec.train) : QString());
            }
        }
        // Without a simulation, a live view only runs its own timer.
        if (spec.runFor > 0.0 && spec.runLive && !Sim::SimulationController::instance()->exists()) {
            if (spec.traffic)
                widget.setSimulationPaused(false);
            pumpEvents(int(spec.runFor * 1000.0));
            if (spec.traffic)
                widget.setSimulationPaused(true);
        }
        if (spec.runFor > 0.0 && Sim::SimulationController::instance()->exists()) {
            Sim::SimulationController *simulation = Sim::SimulationController::instance();
            Activity *activity = widget.currentRoute() != nullptr ? widget.currentRoute()->getCurrentActivity() : nullptr;
            // A live run, or one painted as it runs, is seen and heard from
            // the view's train view (its cab place too), not only its capture
            // after it.
            if ((spec.runLive || spec.runPaints) && !spec.map && spec.train >= 0 && spec.trainVehicle < 0 && !spec.trainView.isEmpty()) {
                const RouteEditorGLWidget::RideView live = spec.trainView == "front" ? RouteEditorGLWidget::RideView::Front
                        : spec.trainView == "back" ? RouteEditorGLWidget::RideView::Back : RouteEditorGLWidget::RideView::Cab;
                // Placed on the track once the view has drawn it: the view
                // taken to it first and painted until it can ride it.
                bool riding = widget.rideTrain(spec.train, live, spec.cabPlace);
                for (int attempt = 0; !riding && attempt < 30; ++attempt) {
                    if (attempt == 0)
                        widget.viewTrain(spec.train);
                    widget.diagnosticTick();
                    widget.grabFramebuffer();
                    riding = widget.rideTrain(spec.train, live, spec.cabPlace);
                }
                if (!riding)
                    qWarning() << CaptureLog << "train" << spec.train << "is not on the track";
            }
            const double until = simulation->frame()->time + spec.runFor;
            if (!client)
                simulation->setSpeed(spec.runSpeed);
            // "traffic": the world's own simulation runs with the run (car
            // spawners' cars, level crossings: task traffic 01).
            if (spec.traffic)
                widget.setSimulationPaused(false);
            QString error;
            if (!simulation->play(activity, &error)) {
                qWarning() << CaptureLog << spec.name << "no simulation to play" << error;
            } else {
                QElapsedTimer waited;
                waited.start();
                Timeline timeline(spec);
                while (waited.elapsed() < 600000 && simulation->frame()->time < until - 1e-6) {
                    QCoreApplication::processEvents();
                    simulation->poll();
                    if (timeline.advance(simulation))
                        break;
                    if (spec.runLive) {
                        pumpEvents(20);
                        continue;
                    }
                    if (!spec.runPaints) {
                        QThread::msleep(2);
                        continue;
                    }
                    // The view's tick, then its paint, back to back.
                    widget.diagnosticTick();
                    const bool logged = FrameLog::enabled();
                    if (logged) {
                        FrameLog::frameStart();
                        FrameLog::frameBegun();
                    }
                    widget.grabFramebuffer();
                    if (logged) {
                        FrameLog::framePainted();
                        FrameLog::frameEnd();
                    }
                }
                if (!client)
                    simulation->pause();
                while (!client && waited.elapsed() < 600000) {
                    QCoreApplication::processEvents();
                    simulation->poll();
                    const auto frame = simulation->frame();
                    if (frame->acknowledged >= simulation->lastCommand() && frame->mode == Sim::RunMode::Paused)
                        break;
                    QThread::msleep(2);
                }
                qInfo().noquote() << CaptureLog << spec.name << "ran to" << simulation->frame()->time
                                  << (spec.train >= 0 ? simulation->stateText(spec.train) : QString());
            }
            if (spec.traffic)
                widget.setSimulationPaused(true);
        }
        // The view placed by the latest frame, not the one its last tick
        // pinned before the run moved on.
        if (Sim::SimulationController::instance()->exists())
            Sim::SimulationController::instance()->pinViewFrame();
        if (spec.windowWidth > 0 && spec.windowHeight > 0) {
            widget.resize(spec.windowWidth, spec.windowHeight);
            QCoreApplication::processEvents();
        }
        int tileX = spec.hasTile ? spec.tileX : startTileX;
        int tileZ = spec.hasTile ? spec.tileZ : startTileZ;
        float pos[3] = {startPos[0], startPos[1], startPos[2]};
        float rot[2] = {startRot[0], startRot[1]};
        if (spec.hasLatLon && Game::GeoCoordConverter != nullptr) {
            IghCoordinate igh;
            PreciseTileCoordinate tile;
            Game::GeoCoordConverter->ConvertToInternal(spec.lat, spec.lon, &igh);
            Game::GeoCoordConverter->ConvertToTile(&igh, &tile);
            tileX = tile.TileX;
            tileZ = -tile.TileZ;
            pos[0] = float(tile.X * 2048.0 - 1024.0);
            pos[2] = float(tile.Z * 2048.0 - 1024.0);
        }
        if (spec.hasPos)
            std::copy(spec.pos, spec.pos + 3, pos);
        if (spec.hasOffset)
            for (int i = 0; i < 3; ++i)
                pos[i] += spec.offset[i];
        if (spec.hasRot)
            std::copy(spec.rot, spec.rot + 2, rot);
        if (spec.hasAboveGround) {
            int groundX = tileX, groundZ = tileZ;
            float ground[3] = {pos[0], 0.0f, pos[2]};
            Game::check_coords(groundX, groundZ, ground);
            pos[1] = Game::terrainLib->getHeight(groundX, groundZ, ground[0], ground[2]) + spec.aboveGround;
        }
        Game::viewMarkers = spec.viewMarkers && !options.hideAll;
        if (spec.freeCamera)
            widget.releaseCameraObject();
        widget.diagnosticEndWalk();
        widget.setDiagnosticView(tileX, tileZ, pos[0], pos[1], pos[2], rot[0], rot[1]);
        if (spec.hasMoveObjects)
            for (WorldObj *placedObject : placedObjects)
                placedObject->translate(spec.moveObjects[0], spec.moveObjects[1], spec.moveObjects[2]);
        if (spec.hasSwitchesOther)
            setSwitchesOther(spec.switchesOther);
        if (spec.map) {
            widget.setDiagnosticMapView(tileX, tileZ, pos[0], pos[2], spec.metresPerPixel,
                                        spec.bearing);
            widget.setMapLayerVisible(MapLayer::FadedOverlay, spec.fadedOverlay);
            widget.setMapLayerVisible(MapLayer::OsmData, spec.osmData);
            widget.setMapLayerVisible(MapLayer::OsmTransparentAreas, spec.osmTransparentAreas);
            widget.setMapLayerVisible(MapLayer::Imagery, spec.imagery);
            widget.setMapLayerVisible(MapLayer::Weather, spec.weather);
            if (spec.weather)
                applyViewWeather(widget, spec);
            TerrainOverlays::setOpacity(float(spec.overlayOpacity));
            for (const QString &action : spec.overlayActions)
                widget.runDiagnosticOverlayAction(action);
            for (const QJsonValue &value : spec.pathActions) {
                const QJsonArray entry = value.toArray();
                const bool done = widget.runDiagnosticPathAction(
                    entry.at(0).toString(), float(entry.at(1).toDouble()), float(entry.at(2).toDouble()));
                qInfo().noquote() << "path action" << entry.at(0).toString() << (done ? "done" : "not available");
            }
            const MapGroundPoint measureFrom{tileX, tileZ, pos[0] + spec.measure[0], pos[2] + spec.measure[1]};
            const MapGroundPoint measureTo{tileX, tileZ, pos[0] + spec.measure[2], pos[2] + spec.measure[3]};
            widget.setDiagnosticMapMeasurement(spec.hasMeasure ? &measureFrom : nullptr,
                                               spec.hasMeasure ? &measureTo : nullptr);
            widget.setMapLayerVisible(MapLayer::Markers, spec.markers);
            widget.setMapLayerVisible(MapLayer::Terrain, spec.terrain);
            for (int kind = 0; kind < 32; ++kind) {
                widget.setMapTrackObjectKind(kind, MapLayers::has(spec.trackObjectKinds, kind));
                if (kind < int(MapActivityKind::Count))
                    widget.setMapActivityKind(MapActivityKind(kind), MapLayers::has(spec.activityKinds, kind));
            }
            if (spec.train >= 0)
                widget.viewTrain(spec.train);
            if (spec.editDistant)
                Game::terrainLib->setDistantAsCurrent();
            else
                Game::terrainLib->setDetailedAsCurrent();
        } else if (!spec.weatherPreset.isEmpty() || !spec.weatherScenario.isEmpty()) {
            // The weather of a 3D view (the clouds).
            applyViewWeather(widget, spec);
        }
        const RouteEditorGLWidget::RideView ride = spec.trainView == "front" ? RouteEditorGLWidget::RideView::Front
                : spec.trainView == "back" ? RouteEditorGLWidget::RideView::Back : RouteEditorGLWidget::RideView::Cab;
        if (!spec.map && spec.train >= 0 && spec.trainVehicle >= 0) {
            if (!widget.rideTrainVehicle(spec.train, spec.trainVehicle, spec.trainEye, spec.trainAt))
                qWarning() << CaptureLog << "train" << spec.train << "vehicle" << spec.trainVehicle << "is not on the track";
        } else if (!spec.map && spec.train >= 0
                && !(spec.trainView.isEmpty() ? widget.viewTrain(spec.train) : widget.rideTrain(spec.train, ride, spec.cabPlace)))
            qWarning() << CaptureLog << "train" << spec.train << "is not on the track";
        else if (!spec.map && spec.train >= 0 && spec.hasCabLook)
            widget.diagnosticLook(spec.cabLook[0], spec.cabLook[1]);
        if (!spec.map && spec.train >= 0)
            qInfo().noquote() << CaptureLog << spec.name << "camera" << widget.cameraSetting();
        // Walking from the view's camera, a train's too (task characters
        // 03: from inside a car).
        if (spec.walk && !widget.diagnosticWalk(spec.walkKeys, spec.walkSeconds, spec.walkThird, spec.walkBack))
            qWarning() << CaptureLog << spec.name << "could not walk from the camera";
        else if (spec.walk && !spec.walkUse.isEmpty() && !widget.diagnosticUse(spec.walkUse, spec.walkUseSeconds))
            qWarning() << CaptureLog << spec.name << "found nothing to use:" << spec.walkUse;
        if (spec.walk && spec.walkFly)
            widget.diagnosticEndWalk(true);
        if (!spec.settings.isEmpty()) {
            SettingsManager &settings = SettingsManager::instance();
            QJsonObject document = settings.document();
            QJsonArray entries = document.value("settings").toArray();
            for (int i = 0; i < entries.size(); ++i) {
                QJsonObject entry = entries[i].toObject();
                const QString key = entry.value("key").toString();
                if (spec.settings.contains(key)) {
                    entry["value"] = spec.settings.value(key);
                    entries[i] = entry;
                }
            }
            document["settings"] = entries;
            QString error;
            if (!settings.applyProfileToRuntime(document, nullptr, &error))
                qWarning() << CaptureLog << "settings not applied:" << error;
        }
        if (!std::isnan(spec.time))
            Game::timeOfDayHours = float(spec.time);

        SettleOptions settle = options.settle;
        settle.minFrames = spec.settle.value("minFrames").toInt(settle.minFrames);
        settle.stableFrames = spec.settle.value("stableFrames").toInt(settle.stableFrames);
        settle.maxFrames = spec.settle.value("maxFrames").toInt(settle.maxFrames);
        QElapsedTimer settleTimer;
        settleTimer.start();
        QByteArray lastHash;
        int stableCount = 0;
        unsigned lastShapeProgress = ShapeLoader::progress();
        int frames = 0;
        bool settled = false;
        const qint64 setupMs = viewTimer.elapsed();
        // Every frame of the view: the slowest one and the GPU resources
        // made (camera motion sequences: stutter as content streams in).
        double slowestFrameMs = 0.0, slowestCpuMs = 0.0;
        quint64 viewTextures = 0, viewDeferred = 0;
        double viewTextureMs = 0.0, viewMeshMs = 0.0, viewBindingMs = 0.0, viewPipelineMs = 0.0;
        int viewFrames = 0;
        auto countFrame = [&](double ms) {
            const RenderStats::FrameStats last = RenderStats::lastFrame();
            slowestFrameMs = std::max(slowestFrameMs, ms);
            slowestCpuMs = std::max(slowestCpuMs, last.cpuMs);
            viewTextures += last.texturesCreated;
            viewDeferred += last.uploadsDeferred;
            viewTextureMs += last.textureCreateMs;
            viewMeshMs += last.meshCreateMs;
            viewBindingMs += last.bindingCreateMs;
            viewPipelineMs += last.pipelineCreateMs;
            ++viewFrames;
        };
        QElapsedTimer settleFrameTimer;
        while (frames < settle.maxFrames
               && settleTimer.elapsed() < qint64(settle.maxSeconds) * 1000) {
            pumpEvents(settle.frameIntervalMs);
            settleFrameTimer.start();
            const QByteArray hash = imageHash(widget.grabFramebuffer());
            countFrame(settleFrameTimer.nsecsElapsed() / 1e6);
            frames++;
            stableCount = hash == lastHash ? stableCount + 1 : 0;
            lastHash = hash;
            // Nor settled while uploads wait for the per-frame budget.
            if (RenderStats::lastFrame().uploadsDeferred > 0)
                stableCount = 0;
            // A frame can repeat while shapes still load on the workers.
            const unsigned shapeProgress = ShapeLoader::progress();
            if (shapeProgress != lastShapeProgress)
                stableCount = 0;
            lastShapeProgress = shapeProgress;
            // Map layers built on a worker (OSM data) draw the same until they are ready.
            if (widget.mapLayersBusy())
                stableCount = 0;
            // Nor while world tiles are read and made (task world tile-streaming).
            if (Game::currentRoute != nullptr && Game::currentRoute->tilesLoading() > 0)
                stableCount = 0;
            // Nor while a station's walk area builds (task humans 04).
            if (Game::viewWalkAreas && Humans::StationWalkAreas::instance().busy())
                stableCount = 0;
            if (frames >= settle.minFrames && stableCount >= settle.stableFrames
                    && !ShapeLoader::busy()) {
                settled = true;
                break;
            }
        }
        const qint64 settleMs = settleTimer.elapsed();

        // The mouse on the settled view, a frame drawn after each action; the
        // run played on so the commands act; the view settled again.
        if (!spec.mouse.isEmpty()) {
            Sim::SimulationController *simulation = Sim::SimulationController::instance();
            Activity *activity = widget.currentRoute() != nullptr ? widget.currentRoute()->getCurrentActivity() : nullptr;
            if (spec.mousePlaying && simulation->exists()) {
                QString error;
                if (!simulation->play(activity, &error))
                    qWarning().noquote() << CaptureLog << spec.name << "the run does not play:" << error;
            }
            Qt::MouseButtons held = Qt::NoButton;
            for (const QVariantList &action : spec.mouse) {
                const QString kind = action.value(0).toString();
                const QPointF at(action.value(1).toDouble() / Game::PixelRatio, action.value(2).toDouble() / Game::PixelRatio);
                const QPointF global = widget.mapToGlobal(at);
                if (kind == "press") {
                    held = Qt::LeftButton;
                    QMouseEvent e(QEvent::MouseButtonPress, at, global, Qt::LeftButton, held, Qt::NoModifier);
                    QCoreApplication::sendEvent(&widget, &e);
                } else if (kind == "move") {
                    QMouseEvent e(QEvent::MouseMove, at, global, Qt::NoButton, held, Qt::NoModifier);
                    QCoreApplication::sendEvent(&widget, &e);
                } else if (kind == "release") {
                    held = Qt::NoButton;
                    QMouseEvent e(QEvent::MouseButtonRelease, at, global, Qt::LeftButton, held, Qt::NoModifier);
                    QCoreApplication::sendEvent(&widget, &e);
                } else if (kind == "wait") {
                    // The view's timer runs (a control named once the mouse rests).
                    QElapsedTimer waited;
                    waited.start();
                    while (waited.elapsed() < action.value(1).toInt())
                        pumpEvents(15);
                } else if (kind == "turn") {
                    const float still[3] = {0.0f, 0.0f, 0.0f};
                    widget.diagnosticCameraStep(still, float(action.value(1).toDouble() * M_PI / 180.0),
                                                float(action.value(2).toDouble() * M_PI / 180.0));
                } else if (kind == "list") {
                    for (const QString &line : widget.cabControlsOnScreen())
                        qInfo().noquote() << CaptureLog << spec.name << "cab control" << line;
                } else if (kind == "hold") {
                    const QKeySequence sequence(action.value(1).toString());
                    const int key = sequence.isEmpty() ? 0 : int(sequence[0].key());
                    const QString typed = key >= Qt::Key_A && key <= Qt::Key_Z ? QString(QChar(key)).toLower() : QString();
                    QKeyEvent down(QEvent::KeyPress, key, Qt::NoModifier, typed);
                    QCoreApplication::sendEvent(&widget, &down);
                    QThread::msleep(action.value(2).toUInt());
                    QKeyEvent up(QEvent::KeyRelease, key, Qt::NoModifier, typed);
                    QCoreApplication::sendEvent(&widget, &up);
                } else if (kind == "keydown" || kind == "keyup" || kind == "key") {
                    const QKeySequence sequence(action.value(1).toString());
                    const int key = sequence.isEmpty() ? 0 : int(sequence[0].key());
                    // With its modifiers ("Alt+R": the cab radio, DrivingKeys).
                    const Qt::KeyboardModifiers modifiers =
                        sequence.isEmpty() ? Qt::NoModifier : sequence[0].keyboardModifiers();
                    const QString typed = key >= Qt::Key_A && key <= Qt::Key_Z ? QString(QChar(key)).toLower() : QString();
                    if (kind != "keyup") {
                        QKeyEvent e(QEvent::KeyPress, key, modifiers, typed);
                        QCoreApplication::sendEvent(&widget, &e);
                    }
                    if (kind != "keydown") {
                        QKeyEvent e(QEvent::KeyRelease, key, modifiers, typed);
                        QCoreApplication::sendEvent(&widget, &e);
                    }
                } else if (kind == "wheel") {
                    QWheelEvent e(at, global, QPoint(), QPoint(0, action.value(3).toInt()), Qt::NoButton,
                                  Qt::NoModifier, Qt::NoScrollPhase, false);
                    QCoreApplication::sendEvent(&widget, &e);
                } else if (kind == "tick") {
                    // The run goes on (its own thread), then the view's tick
                    // moves the camera with the train and asks for a frame,
                    // which the next action comes before: as a click between
                    // the view's tick and its frame.
                    QThread::msleep(action.value(1).toInt());
                    simulation->poll();
                    QTimerEvent tick(Qt::TimerId::Invalid);
                    QCoreApplication::sendEvent(&widget, &tick);
                    continue;
                }
                pumpEvents(settle.frameIntervalMs);
                widget.grabFramebuffer();
            }
            if ((spec.mouseRunFor > 0.0 || spec.mousePlaying) && simulation->exists()) {
                const double until = simulation->frame()->time + spec.mouseRunFor;
                QString error;
                if (simulation->play(activity, &error)) {
                    QElapsedTimer waited;
                    waited.start();
                    while (waited.elapsed() < 600000 && simulation->frame()->time < until - 1e-6) {
                        QCoreApplication::processEvents();
                        simulation->poll();
                        QThread::msleep(2);
                    }
                    simulation->pause();
                    while (waited.elapsed() < 600000) {
                        QCoreApplication::processEvents();
                        simulation->poll();
                        const auto frame = simulation->frame();
                        if (frame->acknowledged >= simulation->lastCommand() && frame->mode == Sim::RunMode::Paused)
                            break;
                        QThread::msleep(2);
                    }
                }
                simulation->pinViewFrame();
            }
            for (int i = 0; i < std::max(settle.minFrames, 2); ++i) {
                pumpEvents(settle.frameIntervalMs);
                widget.grabFramebuffer();
            }
            qInfo().noquote() << CaptureLog << spec.name << "mouse:" << spec.mouse.size() << "actions"
                              << (spec.train >= 0 ? simulation->stateText(spec.train) : QString());
        }

        // Motion (task renderer 38): the simulation run on by the step before
        // each timing frame, which the frame takes as its last, as a ride
        // does; the camera moved and turned by its own step; the last frame
        // captured.
        auto motionStep = [&]() {
            Sim::SimulationController *simulation = Sim::SimulationController::instance();
            QString error;
            const double from = simulation->frame()->time;
            if (!simulation->runToSeconds(from + spec.motionSeconds, &error)) {
                qWarning() << CaptureLog << spec.name << "no motion step" << error;
            } else {
                QElapsedTimer waited;
                waited.start();
                while (waited.elapsed() < 60000) {
                    QCoreApplication::processEvents();
                    simulation->poll();
                    const auto frame = simulation->frame();
                    if (frame->acknowledged >= simulation->lastCommand() && frame->mode == Sim::RunMode::Paused)
                        break;
                    QThread::msleep(1);
                }
                qInfo().noquote() << CaptureLog << spec.name << "motion step" << from << "to"
                                  << simulation->frame()->time
                                  << (spec.train >= 0 ? simulation->stateText(spec.train) : QString());
            }
            // The view takes the new frame, as its tick does, without a
            // paint; the step as the simulation took it (0.1 s at least).
            widget.diagnosticTick();
            widget.diagnosticCameraStep(spec.motionMove, spec.motionTurn[0] * float(M_PI / 180.0),
                                        spec.motionTurn[1] * float(M_PI / 180.0));
            const double taken = simulation->frame()->time - from;
            widget.motionFrameSeconds = float(taken > 0.0 ? taken : spec.motionSeconds);
        };
        const bool moving = spec.motionSeconds > 0.0;

        // Timing frames run without events, so they see one simulation state.
        QImage image;
        QByteArray previousHash;
        bool stable = true;
        double minCpuMs = -1.0;
        RenderStats::FrameStats stats;
        // Whole frames: a grab waits for the GPU and reads the image back,
        // so its time is the CPU's, the GPU's and a fixed readback.
        std::vector<double> frameMs;
        QElapsedTimer frameTimer;
        for (int i = 0; i < options.timingFrames; ++i) {
            if (moving && (spec.motionFrames < 0 || i < spec.motionFrames))
                motionStep();
            frameTimer.start();
            image = widget.grabFramebuffer();
            if (spec.saveFrames && options.saveImages)
                image.save(QDir(outputDir).filePath(QString("%1-%2.png").arg(spec.name).arg(i, 2, 10, QChar('0'))));
            frameMs.push_back(frameTimer.nsecsElapsed() / 1e6);
            countFrame(frameMs.back());
            const QByteArray hash = imageHash(image);
            if (i > 0 && hash != previousHash)
                stable = false;
            previousHash = hash;
            stats = RenderStats::lastFrame();
            if (minCpuMs < 0.0 || stats.cpuMs < minCpuMs)
                minCpuMs = stats.cpuMs;
        }
        widget.motionFrameSeconds = 0.0f;

        QVector<QPoint> points;
        for (int row = 0; row < options.pickRows; ++row)
            for (int column = 0; column < options.pickColumns; ++column)
                points.push_back(QPoint((2 * column + 1) * image.width() / (2 * options.pickColumns),
                                        (2 * row + 1) * image.height() / (2 * options.pickRows)));
        // No selection pass without points to pick.
        QVector<quint32> picks;
        if (options.probes && !points.isEmpty())
            picks = widget.probeSelectionIds(points);
        // The 3D pointer under the centre, from the depth read there.
        QVector3D pointer;
        if (options.probes)
            pointer = widget.probePointer(QPoint(image.width() / 2, image.height() / 2));

        // The exhaust on the viewed train's vehicles (task driving 05), as the
        // renderer would take it: each kind's flow, temperature, soot, beats.
        if (spec.train >= 0 && Sim::SimulationController::instance()->exists()) {
            Consist *consist = Sim::SimulationController::instance()->consistOf(spec.train);
            for (int v = 0; consist != nullptr && v < consist->engItems.size(); ++v) {
                Eng *eng = consist->engItems[v].engPointer;
                const CarExhaust *exhaust = eng != nullptr ? eng->exhaust() : nullptr;
                if (exhaust == nullptr)
                    continue;
                QStringList kinds;
                for (size_t k = 0; k < exhaust->outputs.size() && k < size_t(eng->definition->exhaustKinds.size()); ++k) {
                    const ExhaustOutput &x = exhaust->outputs[k];
                    kinds << QString("%1 %2 m³/s %3 m/s %4 °C steam %5 soot %6 beats %7")
                                     .arg(eng->definition->exhaustKinds[int(k)])
                                     .arg(x.flow, 0, 'f', 2).arg(x.speed, 0, 'f', 1).arg(x.temperature, 0, 'f', 0)
                                     .arg(x.steam, 0, 'f', 2).arg(x.soot, 0, 'f', 2).arg(x.beats, 0, 'f', 2);
                }
                qInfo().noquote() << CaptureLog << spec.name << "exhaust, vehicle" << v << kinds.join("; ");
            }
        }
        // The driven train's steam heating (task driving 06): the outside air,
        // the feeding loco's valve, pressure and steam, the pipe at the last
        // heated car, each heated car's air.
        if (const auto driven = Sim::SimulationController::instance()->exists()
                    ? Sim::SimulationController::instance()->drivenValues()
                    : nullptr;
            driven != nullptr && driven->train == spec.train) {
            const auto number = [](const QHash<QString, Sim::MessageValue> &values, const char *name) {
                return Sim::Message{QString(), values.value(name, -1.0)}.number();
            };
            QString feeding;
            QStringList cars;
            for (size_t v = 0; v < driven->values.size(); ++v) {
                const auto &values = driven->values[v];
                if (values.contains("steamHeat"))
                    feeding = QString("vehicle %1 valve %2 holding %3 bar giving %4 kg/h")
                                      .arg(v).arg(number(values, "steamHeat"), 0, 'f', 2)
                                      .arg(number(values, "steamHeatPressure") / 1e5, 0, 'f', 2)
                                      .arg(number(values, "heatingSteam") * 3600.0, 0, 'f', 0);
                if (values.contains("compartmentTemperature"))
                    cars << QString("%1: %2 °C %3 bar").arg(v)
                                    .arg(number(values, "compartmentTemperature"), 0, 'f', 1)
                                    .arg(number(values, "heatingPipe") / 1e5, 0, 'f', 2);
            }
            const auto &cab = driven->values[size_t(std::max(0, driven->cab))];
            if (!spec.logValues.isEmpty()) {
                QStringList shown;
                for (const QString &name : spec.logValues) {
                    const auto found = cab.constFind(name);
                    shown << name + " " + (found == cab.constEnd() ? QString("missing")
                                           : std::holds_alternative<QString>(*found) ? std::get<QString>(*found)
                                           : QString::number(Sim::Message{QString(), *found}.number(), 'g', 4));
                }
                qInfo().noquote() << CaptureLog << spec.name << "cab vehicle" << driven->cab << "values:" << shown.join(", ");
            }
            qInfo().noquote() << CaptureLog << spec.name << "heating, air" << number(cab, "airTemperature") << "°C;"
                              << (feeding.isEmpty() ? QString("no valve") : feeding) << "; at the last car"
                              << number(cab, "heatingEnd") / 1e5 << "bar; cars" << cars.join(", ");
        }

        const QString imageName = spec.name + ".png";
        QElapsedTimer saveTimer;
        saveTimer.start();
        if (options.saveImages)
            image.save(QDir(outputDir).filePath(imageName));
        const qint64 saveMs = saveTimer.elapsed();

        QJsonArray pointList;
        QJsonArray idList;
        QJsonArray describedList;
        for (int i = 0; i < points.size(); ++i) {
            pointList.append(QJsonArray{points[i].x(), points[i].y()});
            idList.append(i < picks.size() ? double(picks[i]) : -1.0);
            // A draw without an id, under TSRE_SELECT_DEBUG: what it was.
            const bool debugDraw = i < picks.size()
                    && SelectionIdCodec::isKind(picks[i], SelectionIdCodec::Kind::DebugDraw);
            QString described = debugDraw ? "debug " + widget.selectionDebugInfo(picks[i])
                    : i < picks.size() ? describeSelection(picks[i]) : QString();
            // The picked object (tracks task 17: a track object's profile
            // source, as its properties show it).
            const QString object = i < picks.size() ? widget.selectionObjectInfo(picks[i]) : QString();
            if (!object.isEmpty())
                described += ": " + object;
            describedList.append(described);
        }
        QJsonObject picking;
        picking["valid"] = picks.size() == points.size();
        picking["points"] = pointList;
        picking["ids"] = idList;
        // What each id is (tile, object and part), for reading the report.
        picking["described"] = describedList;

        QJsonObject statsJson = RenderStats::toJson(stats);
        statsJson["minCpuMs"] = minCpuMs;
        if (!frameMs.empty()) {
            std::sort(frameMs.begin(), frameMs.end());
            statsJson["minFrameMs"] = frameMs.front();
            statsJson["medianFrameMs"] = frameMs[frameMs.size() / 2];
            qInfo().noquote() << CaptureLog << spec.name << "frame ms: min"
                              << QString::number(frameMs.front(), 'f', 1) << "median"
                              << QString::number(frameMs[frameMs.size() / 2], 'f', 1)
                              << "cpu" << QString::number(minCpuMs, 'f', 1);
        }

        QJsonObject view;
        view["name"] = spec.name;
        view["tile"] = QJsonArray{tileX, tileZ};
        view["pos"] = QJsonArray{pos[0], pos[1], pos[2]};
        view["rot"] = QJsonArray{rot[0], rot[1]};
        view["settled"] = settled;
        view["settleFrames"] = frames;
        view["settleMs"] = double(settleTimer.elapsed());
        view["stableAcrossTimingFrames"] = stable;
        view["image"] = options.saveImages ? imageName : QString();
        view["picking"] = picking;
        view["pointer"] = QJsonArray{pointer.x(), pointer.y(), pointer.z()};
        view["stats"] = statsJson;
        QJsonObject frameSummary;
        frameSummary["frames"] = viewFrames;
        frameSummary["slowestMs"] = slowestFrameMs;
        frameSummary["slowestCpuMs"] = slowestCpuMs;
        frameSummary["texturesCreated"] = double(viewTextures);
        frameSummary["uploadsDeferred"] = double(viewDeferred);
        frameSummary["textureCreateMs"] = viewTextureMs;
        frameSummary["meshCreateMs"] = viewMeshMs;
        frameSummary["bindingCreateMs"] = viewBindingMs;
        frameSummary["pipelineCreateMs"] = viewPipelineMs;
        view["frames"] = frameSummary;
        QElapsedTimer memoryTimer;
        memoryTimer.start();
        view["memory"] = memoryReport(spec.name);
        const qint64 memoryMs = memoryTimer.elapsed();
        viewReports.append(view);

        qInfo().noquote() << CaptureLog << spec.name << "frames" << viewFrames << "slowest"
                          << QString::number(slowestFrameMs, 'f', 1) << "ms, CPU"
                          << QString::number(slowestCpuMs, 'f', 1) << "ms; made" << viewTextures
                          << "textures" << QString::number(viewTextureMs, 'f', 1) << "ms, meshes"
                          << QString::number(viewMeshMs, 'f', 1) << "ms, resource sets"
                          << QString::number(viewBindingMs, 'f', 1) << "ms, pipelines"
                          << QString::number(viewPipelineMs, 'f', 1) << "ms, deferred" << viewDeferred
                          << "; view" << viewTimer.elapsed()
                          << "ms (setup" << setupMs << ", image save" << saveMs << ", memory report" << memoryMs << ")";
        qInfo().noquote() << CaptureLog << spec.name
                          << (settled ? "settled" : "did not settle") << "after" << frames
                          << "frames," << settleMs << "ms; draws" << stats.drawCalls
                          << "items created" << stats.renderItemsCreated
                          << "matrix clones" << stats.matrixClones;
    }

    QJsonObject report;
    report["route"] = Game::route;
    report["root"] = Game::root;
    report["label"] = label;
    report["generated"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    report["glRenderer"] = widget.graphicsInfo();
    report["shadowsEnabled"] = Game::shadowsEnabled;
    report["views"] = viewReports;
    QFile jsonFile(QDir(outputDir).filePath("capture.json"));
    if (!jsonFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        qWarning() << CaptureLog << "cannot write" << jsonFile.fileName();
        return 2;
    }
    jsonFile.write(QJsonDocument(report).toJson(QJsonDocument::Indented));
    qInfo() << CaptureLog << "capture written to" << outputDir;

    widget.makeCurrent();
    RenderStats::setEnabled(false);
    return 0;
}

int TsreTests::runRendererCompareSuite(const QString &casesFile, const QString &baselineLabel,
                                        const QString &label, bool verbose) {
    Options options;
    QString error;
    if (!loadOptions(casesFile, options, error)) {
        qWarning() << CompareLog << error;
        return 2;
    }
    if (!validLabel(baselineLabel) || !validLabel(label) || baselineLabel == label) {
        qWarning() << CompareLog << "need two different capture labels, not"
                   << baselineLabel << "and" << label;
        return 2;
    }
    const QDir routeDir(routeOutputDir(options));
    const QJsonObject baseline = readJsonObject(
                routeDir.filePath(baselineLabel + "/capture.json"), error);
    if (baseline.isEmpty()) {
        qWarning() << CompareLog << error;
        return 2;
    }
    const QJsonObject current = readJsonObject(routeDir.filePath(label + "/capture.json"), error);
    if (current.isEmpty()) {
        qWarning() << CompareLog << error;
        return 2;
    }

    QHash<QString, QJsonObject> currentViews;
    for (const QJsonValue &value : current["views"].toArray())
        currentViews[value.toObject()["name"].toString()] = value.toObject();

    QJsonArray viewReports;
    QStringList markdownRows;
    QStringList notes;
    bool thresholdsFailed = false;
    if (baseline["shadowsEnabled"].toInt() != current["shadowsEnabled"].toInt())
        notes << "Shadow settings differ between the two captures.";

    for (const QJsonValue &baselineValue : baseline["views"].toArray()) {
        const QJsonObject l = baselineValue.toObject();
        const QString name = l["name"].toString();
        if (!currentViews.contains(name)) {
            notes << QString("%1: missing from capture %2.").arg(name, label);
            continue;
        }
        const QJsonObject g = currentViews[name];
        if (l["tile"] != g["tile"] || l["pos"] != g["pos"] || l["rot"] != g["rot"])
            notes << QString("%1: camera differs between captures.").arg(name);

        const QImage baselineImage(routeDir.filePath(baselineLabel + "/" + l["image"].toString()));
        const QImage currentImage(routeDir.filePath(label + "/" + g["image"].toString()));
        const ImageDiff diff = compareImages(baselineImage, currentImage, options.diffTolerance);
        if (!diff.valid)
            notes << QString("%1: images are missing or differ in size.").arg(name);
        if (diff.valid)
            diff.heatmap.save(routeDir.filePath(name + "-diff.png"));
        const double diffRatio = diff.pixels > 0 ? double(diff.diffPixels) / diff.pixels : 1.0;

        const QJsonObject lp = l["picking"].toObject();
        const QJsonObject gp = g["picking"].toObject();
        const QJsonArray lIds = lp["ids"].toArray();
        const QJsonArray gIds = gp["ids"].toArray();
        const QJsonArray points = lp["points"].toArray();
        const bool picksValid = lp["valid"].toBool() && gp["valid"].toBool()
                && lIds.size() == gIds.size() && lp["points"] == gp["points"];
        int exactMatches = 0;
        int targetMatches = 0;
        QJsonArray mismatches;
        if (picksValid) {
            for (int i = 0; i < lIds.size(); ++i) {
                const quint32 a = quint32(lIds[i].toDouble());
                const quint32 b = quint32(gIds[i].toDouble());
                if (a == b) {
                    exactMatches++;
                    continue;
                }
                const bool sameTarget = sameSelectionTarget(a, b);
                if (sameTarget)
                    targetMatches++;
                QJsonObject mismatch;
                mismatch["point"] = points[i];
                mismatch["baseline"] = describeSelection(a);
                mismatch["current"] = describeSelection(b);
                mismatch["sameTarget"] = sameTarget;
                mismatches.append(mismatch);
            }
        }
        const int pickMismatches = picksValid ? lIds.size() - exactMatches - targetMatches : -1;

        QStringList failures;
        if (options.thresholds.maxRmse >= 0.0 && (!diff.valid || diff.rmse > options.thresholds.maxRmse))
            failures << QString("rmse %1 > %2").arg(number(diff.rmse)).arg(options.thresholds.maxRmse);
        if (options.thresholds.maxDiffPixelRatio >= 0.0
                && diffRatio > options.thresholds.maxDiffPixelRatio)
            failures << QString("diff ratio %1 > %2").arg(number(diffRatio, 4))
                        .arg(options.thresholds.maxDiffPixelRatio);
        if (options.thresholds.maxPickMismatches >= 0
                && (pickMismatches < 0 || pickMismatches > options.thresholds.maxPickMismatches))
            failures << QString("pick mismatches %1 > %2").arg(pickMismatches)
                        .arg(options.thresholds.maxPickMismatches);
        thresholdsFailed = thresholdsFailed || !failures.isEmpty();

        const QJsonObject ls = l["stats"].toObject();
        const QJsonObject gs = g["stats"].toObject();
        if (!l["settled"].toBool() || !g["settled"].toBool())
            notes << QString("%1: did not settle (%2: %3, %4: %5); streaming or "
                             "animation may affect the comparison.")
                     .arg(name, baselineLabel).arg(l["settled"].toBool() ? "yes" : "no").arg(label)
                     .arg(g["settled"].toBool() ? "yes" : "no");
        if (!l["stableAcrossTimingFrames"].toBool() || !g["stableAcrossTimingFrames"].toBool())
            notes << QString("%1: consecutive frames differed during capture.").arg(name);
        if (jsonCount(ls, "shadow", "primitives") > 0 && jsonCount(gs, "shadow", "primitives") == 0)
            notes << QString("%1: %2 renders no shadow pass.").arg(name, label);

        QJsonObject image;
        image["valid"] = diff.valid;
        image["rmse"] = diff.rmse;
        image["diffPixels"] = double(diff.diffPixels);
        image["diffPixelRatio"] = diffRatio;
        image["maxChannelDiff"] = diff.maxChannelDiff;
        image["tolerance"] = options.diffTolerance;
        QJsonObject picking;
        picking["samples"] = lIds.size();
        picking["valid"] = picksValid;
        picking["exact"] = exactMatches;
        picking["sameTargetOtherPart"] = targetMatches;
        picking["mismatches"] = pickMismatches;
        picking["details"] = mismatches;
        QJsonObject view;
        view["name"] = name;
        view["image"] = image;
        view["picking"] = picking;
        view["stats"] = QJsonObject{{"baseline", ls}, {"current", gs}};
        QJsonArray failureList;
        for (const QString &failure : failures)
            failureList.append(failure);
        view["thresholdFailures"] = failureList;
        viewReports.append(view);

        markdownRows << QString("| %1 | %2 / %3 | %4 | %5% | %6/%7 | %8 / %9 | %10 / %11 | %12 / %13 | %14 / %15 | %16 / %17 | %18 |")
                        .arg(name)
                        .arg(l["settled"].toBool() ? "yes" : "no")
                        .arg(g["settled"].toBool() ? "yes" : "no")
                        .arg(number(diff.rmse))
                        .arg(number(diffRatio * 100.0))
                        .arg(pickMismatches).arg(lIds.size())
                        .arg(jsonCount(ls, "scene", "primitives"))
                        .arg(jsonCount(gs, "scene", "primitives"))
                        .arg(jsonCount(ls, "scene", "samples"))
                        .arg(jsonCount(gs, "scene", "samples"))
                        .arg(ls["drawCalls"].toDouble())
                        .arg(gs["drawCalls"].toDouble())
                        .arg(ls["renderItemsCreated"].toDouble())
                        .arg(gs["renderItemsCreated"].toDouble())
                        .arg(ls["matrixClones"].toDouble())
                        .arg(gs["matrixClones"].toDouble())
                        .arg(failures.isEmpty() ? "ok" : failures.join("; "));

        qInfo().noquote() << CompareLog << name << "rmse" << number(diff.rmse)
                          << "diff" << number(diffRatio * 100.0) + "%"
                          << "pick mismatches" << pickMismatches << "/" << lIds.size();
        if (verbose) {
            for (const QJsonValue &value : mismatches) {
                const QJsonObject m = value.toObject();
                const QJsonArray point = m["point"].toArray();
                qInfo().noquote() << CompareLog << "  pick" << point[0].toInt() << point[1].toInt()
                                  << baselineLabel + ":" << m["baseline"].toString()
                                  << label + ":" << m["current"].toString();
            }
        }
    }

    QJsonObject report;
    report["route"] = baseline["route"];
    report["baseline"] = baselineLabel;
    report["current"] = label;
    report["generated"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    report["glRenderer"] = QJsonObject{{"baseline", baseline["glRenderer"]},
                                       {"current", current["glRenderer"]}};
    report["views"] = viewReports;
    report["notes"] = QJsonArray::fromStringList(notes);
    QFile jsonFile(routeDir.filePath("report.json"));
    if (jsonFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
        jsonFile.write(QJsonDocument(report).toJson(QJsonDocument::Indented));

    QFile markdownFile(routeDir.filePath("report.md"));
    if (markdownFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        QTextStream out(&markdownFile);
        out << "# Renderer comparison: " << baseline["route"].toString() << "\n\n";
        out << "Baseline (B): " << baselineLabel << "; current (C): " << label << ".\n\n";
        out << "GL renderer: " << current["glRenderer"].toString() << "\n\n";
        out << "Scene primitives and samples are GPU query totals for the scene phase "
               "(terrain, world, water, overlays, pointer).\n\n";
        out << "| View | Settled B / C | RMSE | Diff px | Pick mismatches "
               "| Scene prims B / C | Scene samples B / C | Draws B / C "
               "| Items created B / C | Matrix clones B / C | Thresholds |\n";
        out << "|---|---|---|---|---|---|---|---|---|---|---|\n";
        for (const QString &row : markdownRows)
            out << row << "\n";
        if (!notes.isEmpty()) {
            out << "\n## Notes\n\n";
            for (const QString &note : notes)
                out << "- " << note << "\n";
        }
    }
    qInfo() << CompareLog << "report written to" << routeDir.absolutePath();
    return thresholdsFailed ? 1 : 0;
}

namespace {

const char *ViewerCaptureLog = "[tests:shape-viewer-capture]";
const char *ViewerCompareLog = "[tests:shape-viewer-compare]";

// One item shown in the Shape Viewer: a shape, an engine or a consist.
// Paths are relative to the cases file's itemRoot, or the game root.
struct ViewerItem {
    QString name;
    QString type;
    QString path;
    QString file;
    QString textures;
    // Degrees the model is turned from the default view and tilted
    // (shapes only).
    double yaw = 0.0;
    double pitch = 0.0;
    // Profiles (the profile captures, tracks task 17): camera closer than
    // the fitted view by "zoom"; the path, "track": a preset ("straight",
    // "curve", "long"), "sections" of its own ([length, radius] each, radius
    // 0 straight, negative to the other side) or "tsection": the game root's
    // GLOBAL/tsection.dat shape "shape" (a FileName), its complex groups from
    // the file's COMPLEX member, "filter" its trackprofiles.dat filter's
    // values (IncludedParts, IncludedTrackShape, ...).
    double zoom = 1.0;
    QString track = "straight";
    QVector<QPair<double, double>> sections;
    QString shape;
    QString filter;
    // "focus": [x, z, radius]: frame that circle of the shape (shape space,
    // metres) in place of the whole (a profile's, a shape's).
    QVector<float> focus;
    // A shape's repaint and distance level (-1: as it comes).
    QString repaint;
    int level = -1;
    // Once the camera has fitted the shape: degrees of view (a zoom; 0
    // keeps the fit) and degrees the camera looks up.
    double fov = 0.0;
    double look = 0.0;
    // Animation (task shapes 12): a car's groups shown open or up
    // ("animation": ["pantograph1", "doorLeft", ...], CarAnimation's
    // groups by name), a shape at its last frame ("animationEnd") and the
    // metres a car has gone ("travelled": its wheels and running gear).
    QStringList animation;
    bool animationEnd = false;
    double travelled = 0.0;
    // An analog clock's time (task shapes 22): "clockTime" ("HH:mm:ss").
    double clockSeconds = 0.0;
    // A tsection junction drawn procedurally (tracks task 17 step 9): the
    // path set ("switchRoute", -1 its MainRoute) and how far its switches
    // have moved to it ("switchPose", 0 to 1; 1 there).
    int switchRoute = -1;
    double switchPose = 1.0;
    // A glTF shape's clip at a time (task humans 02): "clip" (its name),
    // "clipTime" (seconds), "blend" and "blendWeight" (a second clip mixed
    // in at the same share of its length), "clipsFile" (a clips file's
    // clips added by joint names; relative to itemRoot).
    QString clip, blend, clipsFile;
    double clipTime = 0.0, blendWeight = 0.0;
    // The view's light (ShapeViewerGLWidget::Light; "light": {"sun": [x, y,
    // z] towards it, "sunColor": grey, "ambient": grey}); otherwise the
    // view's default.
    bool hasLight = false;
    float sun[3] = {-1.0f, 0.0f, 0.0f};
    float sunColor = 0.7f;
    float ambient = 0.3f;
    // A shape's primitives shown picked (task shapes 13: "picked": [0, 3]).
    QVector<int> picked;
    // Its seats drawn over it (task humans 09: "seats": true).
    bool seats = false;
    // A crowd test scene (task humans 03): "crowd": {"count", "humans"
    // (other human files), "clipsFile" (both relative to itemRoot),
    // "columns", "across", "along", "start", "walking", "seed", "camera"
    // ([x, y, z]), "look" (degrees), "heights" (sizes within 6 %, on),
    // "nearCap", "coverageScale", "directions" (impostors; over the people
    // quality setting's), "time" (seconds), "controlled" (task characters
    // 01: the first person a player's character, the item's shape:
    // {"velocity": [x to its left, z ahead] m/s, "crouch", "action": [clip
    // names], "actionLoop", "actionAt" s, "way" degrees}; "time" how long it
    // has moved)}: the item's shape and the others, the camera where given;
    // the crowd's and the frame's figures logged.
    ShapeViewerGLWidget::CrowdOptions crowd;
    double crowdTime = 0.0;
};

struct ViewerOptions {
    int width = 800;
    int height = 500;
    QString outputDir = "build/shape-viewer-parity";
    int diffTolerance = 16;
    SettleOptions settle;
    // Directory item paths are relative to; empty means the game root.
    QString itemRoot;
    // The MSTS shape backend ("backend": "legacy" or "complex", the Shape
    // Viewer window's); otherwise the configured one.
    ShapeLib::MstsBackend backend = ShapeLib::MstsBackend::ConfiguredDefault;
    // Smoke and steam as the standalone Shape Viewer draws them ("exhaust":
    // true; task shapes 15).
    bool exhaust = false;
    // Background colour (0..1), or the viewer's own when not set.
    QVector<float> background;
    QVector<ViewerItem> items;
};

bool loadViewerOptions(const QString &casesFile, ViewerOptions &options, QString &error) {
    QFile file(casesFile);
    if (casesFile.isEmpty() || !file.open(QIODevice::ReadOnly)) {
        error = QString("cannot open cases file %1").arg(casesFile);
        return false;
    }
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    options.width = root.value("width").toInt(options.width);
    options.height = root.value("height").toInt(options.height);
    options.outputDir = root.value("output").toString(options.outputDir);
    options.diffTolerance = root.value("diffTolerance").toInt(options.diffTolerance);
    // A leading $NAME takes an environment variable, for content outside the
    // game root such as the Khronos glTF sample models.
    options.itemRoot = root.value("itemRoot").toString();
    const QString backend = root.value("backend").toString();
    options.backend = backend == "complex" ? ShapeLib::MstsBackend::Complex
            : backend == "legacy" ? ShapeLib::MstsBackend::Legacy : ShapeLib::MstsBackend::ConfiguredDefault;
    options.exhaust = root.value("exhaust").toBool(false);
    for (const QJsonValue &channel : root.value("background").toArray())
        options.background.push_back(float(channel.toDouble()));
    if (!options.background.isEmpty() && options.background.size() != 3) {
        error = "background needs three channels";
        return false;
    }
    if (options.itemRoot.startsWith('$')) {
        const int end = options.itemRoot.indexOf('/');
        const QString name = options.itemRoot.mid(1, end < 0 ? -1 : end - 1);
        const QString value = qEnvironmentVariable(name.toLatin1().constData());
        if (value.isEmpty()) {
            error = QString("set %1 for the item root").arg(name);
            return false;
        }
        options.itemRoot = value + (end < 0 ? QString() : options.itemRoot.mid(end));
    }
    const QJsonObject settle = root.value("settle").toObject();
    options.settle.minFrames = settle.value("minFrames").toInt(10);
    options.settle.stableFrames = settle.value("stableFrames").toInt(3);
    options.settle.maxFrames = settle.value("maxFrames").toInt(200);
    options.settle.maxSeconds = settle.value("maxSeconds").toInt(120);
    for (const QJsonValue &value : root.value("items").toArray()) {
        const QJsonObject object = value.toObject();
        ViewerItem item;
        item.name = object.value("name").toString();
        item.type = object.value("type").toString();
        item.path = object.value("path").toString();
        item.file = object.value("file").toString();
        item.textures = object.value("textures").toString();
        item.yaw = object.value("yaw").toDouble(0.0);
        // Track is seen from above by default, so ties and ballast show.
        item.pitch = object.value("pitch").toDouble(item.type == "profile" ? 25.0 : 0.0);
        item.zoom = object.value("zoom").toDouble(1.0);
        item.track = object.value("track").toString(item.track);
        for (const QJsonValue &section : object.value("sections").toArray()) {
            const QJsonArray pair = section.toArray();
            item.sections.push_back({pair.at(0).toDouble(), pair.at(1).toDouble()});
        }
        item.shape = object.value("shape").toString();
        item.filter = object.value("filter").toString();
        for (const QJsonValue &value : object.value("focus").toArray())
            item.focus.push_back(float(value.toDouble()));
        item.repaint = object.value("repaint").toString();
        item.level = object.value("level").toInt(-1);
        item.fov = object.value("fov").toDouble(0.0);
        item.look = object.value("look").toDouble(0.0);
        for (const QJsonValue &group : object.value("animation").toArray())
            item.animation << group.toString();
        item.animationEnd = object.value("animationEnd").toBool(false);
        item.switchRoute = object.value("switchRoute").toInt(-1);
        item.switchPose = object.value("switchPose").toDouble(1.0);
        item.travelled = object.value("travelled").toDouble(0.0);
        if (object.contains("clockTime"))
            item.clockSeconds = QTime::fromString(object.value("clockTime").toString(), "HH:mm:ss").msecsSinceStartOfDay() / 1000.0;
        item.clip = object.value("clip").toString();
        item.clipTime = object.value("clipTime").toDouble(0.0);
        item.blend = object.value("blend").toString();
        item.blendWeight = object.value("blendWeight").toDouble(0.0);
        item.clipsFile = object.value("clipsFile").toString();
        const QJsonObject light = object.value("light").toObject();
        item.hasLight = !light.isEmpty();
        readFloatArray(light.value("sun"), item.sun, 3);
        item.sunColor = float(light.value("sunColor").toDouble(item.sunColor));
        item.ambient = float(light.value("ambient").toDouble(item.ambient));
        for (const QJsonValue &primitive : object.value("picked").toArray())
            item.picked << primitive.toInt();
        item.seats = object.value("seats").toBool(false);
        const QJsonObject crowd = object.value("crowd").toObject();
        if (!crowd.isEmpty()) {
            const QDir root(options.itemRoot.isEmpty() ? Game::root : options.itemRoot);
            ShapeViewerGLWidget::CrowdOptions &c = item.crowd;
            c.count = crowd.value("count").toInt(100);
            for (const QJsonValue &human : crowd.value("humans").toArray())
                c.humans << root.absoluteFilePath(human.toString());
            if (crowd.contains("clipsFile"))
                c.clipsFile = root.absoluteFilePath(crowd.value("clipsFile").toString());
            c.columns = crowd.value("columns").toInt(c.columns);
            c.across = float(crowd.value("across").toDouble(c.across));
            c.along = float(crowd.value("along").toDouble(c.along));
            c.start = float(crowd.value("start").toDouble(c.start));
            c.walking = float(crowd.value("walking").toDouble(c.walking));
            c.seed = quint32(crowd.value("seed").toInt(int(c.seed)));
            readFloatArray(crowd.value("camera"), c.camera, 3);
            c.look = float(crowd.value("look").toDouble(c.look));
            c.nearCap = crowd.value("nearCap").toInt(c.nearCap);
            c.heights = crowd.value("heights").toBool(c.heights);
            c.coverageScale = float(crowd.value("coverageScale").toDouble(c.coverageScale));
            c.directions = crowd.value("directions").toInt(c.directions);
            item.crowdTime = crowd.value("time").toDouble(0.0);
            const QJsonObject controlled = crowd.value("controlled").toObject();
            if (!controlled.isEmpty()) {
                c.controlled = true;
                readFloatArray(controlled.value("velocity"), c.velocity, 2);
                c.crouch = controlled.value("crouch").toBool(false);
                for (const QJsonValue &name : controlled.value("action").toArray())
                    c.action << name.toString();
                c.actionLoop = controlled.value("actionLoop").toBool(false);
                c.actionAt = float(controlled.value("actionAt").toDouble(0.0));
                c.way = float(controlled.value("way").toDouble(0.0));
            }
        }
        if (item.name.isEmpty() || item.path.isEmpty()) {
            error = "every item needs a name and a path";
            return false;
        }
        options.items.push_back(item);
    }
    if (options.items.isEmpty()) {
        error = "no items in cases file";
        return false;
    }
    return true;
}

// The path a profile is built along, as track sections.
bool profilePath(const ViewerItem &item, QVector<TSection> &sections, QString &error) {
    QVector<QPair<double, double>> parts = item.sections;
    if (parts.isEmpty()) {
        if (item.track == "straight")
            parts = {{10.0, 0.0}, {10.0, 0.0}};
        else if (item.track == "curve")
            parts = {{10.0, 0.0}, {20.0, 100.0}};
        else if (item.track == "long")
            parts = {{100.0, 0.0}, {100.0, 500.0}};
        else {
            error = QString("unknown track preset %1").arg(item.track);
            return false;
        }
    }
    for (const auto &part : parts) {
        if (!(part.first > 0.0)) {
            error = "section lengths must be positive";
            return false;
        }
        if (part.second == 0.0)
            sections.append(TSection(sections.size(), 0, float(part.first), 0.0f));
        else
            sections.append(TSection(sections.size(), 1, float(part.first / part.second),
                                     float(std::abs(part.second))));
    }
    return true;
}

// The route a profile file belongs to, for its textures: the parent of a
// TRACKPROFILES directory, otherwise the file's own directory.
QString profileRoute(const QString &profileFile) {
    QDir directory = QFileInfo(profileFile).absoluteDir();
    if (directory.dirName().compare("TRACKPROFILES", Qt::CaseInsensitive) == 0)
        directory.cdUp();
    return directory.absolutePath();
}

// The game root's global tsection.dat, read once.
const TSectionDAT *globalTsection() {
    static TSectionDAT *tsection = nullptr;
    static QString root;
    if (tsection == nullptr || root != Game::root) {
        const QString route = Game::route;
        Game::route.clear();
        delete tsection;
        tsection = new TSectionDAT(false, false);
        Game::route = route;
        root = Game::root;
    }
    return tsection;
}

// A tsection shape drawn from a profile file (tracks task 17): its complex
// groups from the file's COMPLEX member, its other paths each from the
// chosen profile, in shape space.
void buildTsectionShape(const ViewerItem &item, const OrtsTrackProfile &chosen,
                        const QVector<QSharedPointer<OrtsTrackProfile>> &profiles,
                        const QString &route, QVector<OglObj*> &objects, QStringList &diagnostics) {
    const TSectionDAT *tsection = globalTsection();
    const TrackShape *shape = nullptr;
    for (const auto &entry : tsection->shape)
        if (entry.second != nullptr && entry.second->filename.compare(item.shape, Qt::CaseInsensitive) == 0)
            shape = entry.second;
    if (shape == nullptr) {
        diagnostics << QString("no tsection shape %1 in %2/GLOBAL/tsection.dat").arg(item.shape, Game::root);
        return;
    }
    QSharedPointer<OrtsTrackProfile> member;
    for (const auto &profile : profiles)
        if (profile->valid && profile->objectRole == OrtsTrackProfile::ObjectRole::Complex
                && profile->objectType == chosen.objectType)
            member = profile;
    QVector<TrackProfileFilters::Filter> filters;
    if (!item.filter.isEmpty()) {
        QStringList filterDiagnostics;
        filters = TrackProfileFilters::parse("TrackProfileFilters ( Filter ( Shapes ( \"*\" ) Profile ( "
                + chosen.familyId + " ) " + item.filter + " ) )", &filterDiagnostics);
        for (const QString &line : filterDiagnostics)
            diagnostics << "filter: " + line;
    }
    const TrackProfileFilters::Filter *filter = filters.isEmpty() ? nullptr : &filters.first();
    QVector<int> independent;
    for (int i = 0; i < shape->numpaths; i++)
        independent << i;
    QStringList buildDiagnostics;
    if (member != nullptr) {
        const ComplexTrackPlan plan = ComplexTrackCache::plan(*shape, *tsection, *member, filter, &buildDiagnostics);
        if (!plan.groups.isEmpty()) {
            independent.clear();
            for (int i : plan.independent)
                if (i < shape->numpaths)
                    independent << i;
            int bearers = 0, own = 0, square = 0, fasteners = 0, railStretches = 0;
            QStringList references;
            for (const ComplexTrackPlan::Group &group : plan.groups) {
                fasteners += group.fasteners.size();
                for (const ComplexTrackPlan::Tie &tie : group.ties) {
                    bearers += tie.kind == ComplexTrackPlan::Tie::Kind::Bearer;
                    own += tie.kind == ComplexTrackPlan::Tie::Kind::Own;
                    square += tie.kind == ComplexTrackPlan::Tie::Kind::Square;
                }
                static const char *types[] = {"none (steep)", "path", "bisector", "mean"};
                references << QString("%1 paths, reference %2").arg(group.paths.size())
                                      .arg(types[int(group.reference.type)]);
            }
            for (const ComplexTrackPlan::RailLine &rail : plan.rails)
                railStretches += rail.drawn.size();
            qInfo().noquote() << ViewerCaptureLog << item.name << shape->filename << "complex:"
                              << references.join("; ") << QString("| %1 bearers, %2 own ties, %3 square, "
                                 "%4 fastenings, %5 rail stretches, independent %6")
                                 .arg(bearers).arg(own).arg(square).arg(fasteners).arg(railStretches)
                                 .arg(independent.size()) << plan.notes.join("; ");
            OrtsTrackProfileRenderer::generateComplex(*member, plan, objects, route, &buildDiagnostics);
            // Step 9: the switches' moving parts as the item's set path
            // has them, a share switchPose of the way there.
            const QVector<OrtsTrackProfileRenderer::SwitchMeshes> switches =
                    OrtsTrackProfileRenderer::buildSwitchMeshes(*member, plan, &buildDiagnostics);
            for (int s = 0; s < switches.size(); s++) {
                const bool other = item.switchRoute >= 0 && plan.switches[s].other == item.switchRoute;
                const float key = other ? float(std::clamp(item.switchPose, 0.0, 1.0)) : 0.0f;
                const QVector<OrtsGeneratedProfileMesh> blades = key <= 0 ? switches[s].blades[0]
                        : key >= 1 ? switches[s].blades[1]
                        : OrtsTrackProfileRenderer::blendMeshes(switches[s].blades[0], switches[s].blades[1], key);
                objects += OrtsTrackProfileRenderer::complexObjects(blades, route);
                objects += OrtsTrackProfileRenderer::complexObjects(switches[s].parts[key < 0.5f ? 0 : 1], route);
            }
            if (item.switchRoute >= 0)
                qInfo().noquote() << ViewerCaptureLog << item.name << "switch route" << item.switchRoute
                                  << "pose" << item.switchPose << "|" << switches.size() << "switches";
        }
    }
    if (!independent.isEmpty()) {
        TrackShape subset;
        subset.id = shape->id;
        subset.numpaths = independent.size();
        subset.path = new TrackShape::SectionIdx[independent.size()];
        for (int k = 0; k < independent.size(); k++)
            subset.path[k] = shape->path[independent[k]];
        OrtsTrackProfileRenderer::generate(chosen, subset, {}, objects, route, &buildDiagnostics,
                                           0, 0, nullptr, nullptr, 0, tsection);
        delete[] subset.path;
        subset.path = nullptr;
    }
    for (const QString &line : buildDiagnostics)
        diagnostics << "build: " + line;
}

// Builds a profile of a file along the item's path. Reports the file's
// profiles and every diagnostic; objects stay empty when nothing was built.
void buildProfile(const ViewerItem &item, const QString &file, const QString &route,
                  QVector<OglObj*> &objects, QStringList &diagnostics) {
    QStringList parseDiagnostics;
    const auto profiles = OrtsTrackProfileParser::parseFileProfiles(file, &parseDiagnostics);
    for (const QString &line : parseDiagnostics)
        diagnostics << "parse: " + line;
    QSharedPointer<OrtsTrackProfile> chosen;
    QStringList names;
    for (const auto &profile : profiles) {
        names << profile->name + (profile->valid ? "" : " (invalid)");
        if (chosen == nullptr && profile->objectRole != OrtsTrackProfile::ObjectRole::Complex
                && (item.file.isEmpty() || profile->name == item.file || profile->id == item.file))
            chosen = profile;
    }
    qInfo().noquote() << ViewerCaptureLog << item.name << "profiles in file:"
                      << (names.isEmpty() ? QString("none") : names.join(", "));
    if (chosen == nullptr) {
        diagnostics << QString("no profile %1 in %2").arg(item.file, file);
        return;
    }
    for (const QString &line : chosen->diagnostics)
        diagnostics << "profile: " + line;
    if (item.track == "tsection") {
        buildTsectionShape(item, *chosen, profiles, route, objects, diagnostics);
        return;
    }
    QVector<TSection> sections;
    QString error;
    if (!profilePath(item, sections, error)) {
        diagnostics << error;
        return;
    }
    QStringList buildDiagnostics;
    OrtsTrackProfileRenderer::generate(*chosen, sections, objects, route, &buildDiagnostics);
    for (const QString &line : buildDiagnostics)
        diagnostics << "build: " + line;
}

} // namespace

int TsreTests::runShapeViewerCaptureSuite(const QString &casesFile, const QString &label,
                                           bool verbose) {
    Q_UNUSED(verbose);
    ViewerOptions options;
    QString error;
    if (!loadViewerOptions(casesFile, options, error)) {
        qWarning() << ViewerCaptureLog << error;
        return 2;
    }
    if (!validLabel(label)) {
        qWarning() << ViewerCaptureLog << "invalid capture label:" << label;
        return 2;
    }
    if (!Game::checkRoot(Game::root)) {
        qWarning() << ViewerCaptureLog << "invalid MSTS root:" << Game::root;
        return 2;
    }
    const QString outputDir = QDir(options.outputDir).absoluteFilePath(label);
    if (!QDir().mkpath(outputDir)) {
        qWarning() << ViewerCaptureLog << "cannot create" << outputDir;
        return 2;
    }

    EngLib engines;
    QScopedValueRollback<EngLib*> restoreEngines(Game::currentEngLib, &engines);
    QScopedValueRollback<bool> restoreAnimation(Game::animationFrozen, true);
    QScopedValueRollback<ShapeLib*> restoreShapes(Game::currentShapeLib);

    // The same cameras as the Shape Viewer and Consist Editor windows.
    CameraRot shapeCamera;
    shapeCamera.setPos(0, 2.5, 0);
    shapeCamera.setPlayerRot(M_PI / 2.0, 0);
    CameraConsist consistCamera;
    consistCamera.setPos(-100, 2.5, 42);
    consistCamera.setPlayerRot(M_PI / 2.0, 0);

    ShapeViewerGLWidget widget(nullptr, options.backend);
    widget.setExhaust(options.exhaust);
    widget.setAttribute(Qt::WA_DontShowOnScreen);
    widget.resize(options.width, options.height);
    widget.setCamera(&shapeCamera);
    widget.show();
    QApplication::processEvents();
    if (!widget.isValid()) {
        qWarning() << ViewerCaptureLog << "no valid OpenGL context";
        return 2;
    }

    if (!options.background.isEmpty())
        widget.setBackgroundGlColor(options.background[0], options.background[1],
                                    options.background[2]);
    QJsonArray items;
    for (const ViewerItem &item : options.items) {
        // A relative item root is under the game root.
        const QDir itemRoot(options.itemRoot.isEmpty() ? Game::root
                            : QDir(Game::root).absoluteFilePath(options.itemRoot));
        const QString path = itemRoot.absoluteFilePath(item.path);
        widget.setFrameZoom(float(item.zoom));
        // Profiles: what the parser and generator reported, and the textures
        // the generated parts use.
        QStringList diagnostics;
        QSet<int> textureIds;
        bool shown = true;
        if (item.type == "shape") {
            widget.setCamera(&shapeCamera);
            widget.setMode("rot");
            // Without textures, follow the Shape Viewer window's rule.
            const QString textures = item.textures.isEmpty()
                    ? ShapeViewerGLWidget::textureDirectory(path)
                    : itemRoot.absoluteFilePath(item.textures);
            ComplexShape *shape = nullptr;
            widget.showShape(path, textures, &shape);
            if (shape != nullptr) {
                shape->setRepaint(0, item.repaint);
                shape->setCurrentDistanceLevel(0, std::max(item.level, 0));
            }
            if (item.focus.size() == 3) {
                // A circle of the shape (its drawn space: x as written,
                // height 0.5 to 3 m) framed in place of the whole.
                const float x = item.focus[0], z = item.focus[1], r = item.focus[2];
                const float bound[6] = {x + r, x - r, 3.0f, 0.5f, z + r, z - r};
                widget.setFrameBound(bound);
            }
            widget.setModelRotation(float(item.yaw * M_PI / 180.0), float(item.pitch * M_PI / 180.0));
        } else if (item.type == "eng") {
            widget.setCamera(&shapeCamera);
            widget.setMode("rot");
            widget.showEng(path, item.file);
            // As the Consist Editor's engine view: back by its length.
            const int engine = Game::currentEngLib->addEng(path, item.file);
            const float back = engine >= 0 ? -Game::currentEngLib->eng[engine]->definition->size[2] - 1.0f : -15.0f;
            shapeCamera.setPos(std::min(back, -15.0f), 2.5f, 0.0f);
            shapeCamera.setPlayerRot(M_PI / 2.0, 0);
            widget.setModelRotation(float(item.yaw * M_PI / 180.0), float(item.pitch * M_PI / 180.0));
        } else if (item.type == "profile") {
            const QString route = item.textures.isEmpty() ? profileRoute(path)
                                                          : itemRoot.absoluteFilePath(item.textures);
            QVector<OglObj*> objects;
            buildProfile(item, path, route, objects, diagnostics);
            for (OglObj *object : objects)
                if (object != NULL && object->getTexId() >= 0)
                    textureIds.insert(object->getTexId());
            widget.setCamera(&shapeCamera);
            widget.setMode("rot");
            widget.showGenerated(objects);
            if (item.focus.size() == 3) {
                // Generated objects are in the renderer's space: x mirrored.
                const float x = -item.focus[0], z = item.focus[1], r = item.focus[2];
                const float bound[6] = {x + r, x - r, 0.5f, 0.0f, z + r, z - r};
                widget.setFrameBound(bound);
            }
            widget.setModelRotation(float(item.yaw * M_PI / 180.0), float(item.pitch * M_PI / 180.0));
            shown = !objects.isEmpty();
        } else if (item.type == "consist") {
            const int id = ConLib::addCon(path, item.file);
            if (id < 0) {
                shown = false;
            } else {
                widget.setCamera(&consistCamera);
                widget.setMode("");
                widget.showCon(id);
            }
        } else {
            shown = false;
        }
        for (const QString &line : diagnostics)
            qWarning().noquote() << ViewerCaptureLog << item.name << line;
        if (!shown) {
            qWarning() << ViewerCaptureLog << item.name << "could not be shown";
            items.append(QJsonObject{{"name", item.name}, {"shown", false},
                                     {"diagnostics", QJsonArray::fromStringList(diagnostics)}});
            continue;
        }
        ShapeViewerGLWidget::Light light;
        if (item.hasLight) {
            std::copy(item.sun, item.sun + 3, light.sun);
            light.sunColor = item.sunColor;
            light.ambient = item.ambient;
        }
        widget.setLight(light);
        static const QStringList groups = {"doorLeft", "doorRight", "pantograph1", "pantograph2", "pantograph3",
                                           "pantograph4", "mirrors", "wipers", "windows"};
        for (int g = 0; g < groups.size(); ++g)
            widget.setCarAnimation(g, item.animation.contains(groups[g]), true);
        widget.setAnimationEnd(item.animationEnd);
        widget.setAnimationTravelled(item.travelled);
        widget.setClockSeconds(item.clockSeconds);
        widget.setClipName(item.clip);
        widget.setClipTime(float(item.clipTime));
        widget.setBlend(item.blend, float(item.blendWeight));
        widget.setClipsFile(item.clipsFile.isEmpty() ? QString()
                            : QDir(options.itemRoot).absoluteFilePath(item.clipsFile));
        widget.setPrimitivePicking(!item.picked.isEmpty());
        widget.setPickedPrimitives(item.picked);
        widget.setShowSeats(item.seats);
        widget.setCrowd(item.crowd);
        widget.setCrowdTime(item.crowd.count > 0 ? item.crowdTime : -1.0);
        const bool statsWere = RenderStats::enabled();
        if (item.crowd.count > 0)
            RenderStats::setEnabled(true);

        QElapsedTimer settleTimer;
        settleTimer.start();
        QByteArray lastHash;
        int stableCount = 0, frames = 0;
        unsigned lastShapeProgress = ShapeLoader::progress();
        bool settled = false;
        QImage image;
        const float fittedFov = shapeCamera.fov;
        bool zoomPending = item.type == "shape" && (item.fov > 0.0 || item.look != 0.0);
        while (frames < options.settle.maxFrames
               && settleTimer.elapsed() < qint64(options.settle.maxSeconds) * 1000) {
            pumpEvents(options.settle.frameIntervalMs);
            image = widget.grabFramebuffer();
            const QByteArray hash = imageHash(image);
            frames++;
            stableCount = hash == lastHash ? stableCount + 1 : 0;
            lastHash = hash;
            // A frame can repeat while shapes still load on the workers.
            const unsigned shapeProgress = ShapeLoader::progress();
            if (shapeProgress != lastShapeProgress)
                stableCount = 0;
            lastShapeProgress = shapeProgress;
            // A crowd's impostors baking on the workers.
            if (widget.crowd() != nullptr && widget.crowd()->baking())
                stableCount = 0;
            if (frames >= options.settle.minFrames && stableCount >= options.settle.stableFrames
                    && !ShapeLoader::busy()) {
                // The camera has fitted the loaded shape: zoom, and settle
                // again.
                if (zoomPending) {
                    zoomPending = false;
                    if (item.fov > 0.0)
                        shapeCamera.fov = float(item.fov);
                    shapeCamera.setPlayerRot(M_PI / 2.0, float(item.look * M_PI / 180.0));
                    stableCount = 0;
                    continue;
                }
                settled = true;
                break;
            }
        }
        shapeCamera.fov = fittedFov;
        shapeCamera.setPlayerRot(M_PI / 2.0, 0);
        if (const Humans::Crowd *crowd = widget.crowd()) {
            // A frame more, timed, for the crowd's figures and the frame's.
            pumpEvents(options.settle.frameIntervalMs);
            widget.grabFramebuffer();
            const Humans::Crowd::Stats &s = crowd->stats();
            const RenderStats::FrameStats frame = RenderStats::lastFrame();
            qInfo().noquote() << ViewerCaptureLog << item.name << QString("crowd: %1 people (%2 waiting), near %3, "
                                 "middle %4, far %5 (%6 impostors); own poses %7, bank states %8; update %9 ms, "
                                 "push %10 ms; %11 impostors baked in %12 ms; frame: %13 draws, %14 instanced "
                                 "(%15 instances), %16 culled")
                                 .arg(s.people).arg(s.waiting).arg(s.nearTier).arg(s.middleTier).arg(s.farTier)
                                 .arg(s.impostorsDrawn).arg(s.ownPoses).arg(s.bankStates).arg(s.updateMs, 0, 'f', 3)
                                 .arg(s.pushMs, 0, 'f', 3).arg(s.impostorsBaked).arg(s.bakeMs, 0, 'f', 1)
                                 .arg(frame.drawCalls).arg(frame.instancedDraws).arg(frame.instancedInstances)
                                 .arg(frame.culledInstances);
        }
        RenderStats::setEnabled(statsWere);
        image.save(QDir(outputDir).filePath(item.name + ".png"));
        QJsonObject entry{{"name", item.name}, {"settled", settled}, {"frames", frames}};
        if (item.type == "profile") {
            // Textures the profile names but that did not load.
            QStringList missing;
            for (int id : std::as_const(textureIds)) {
                auto found = TexLib::mtex.find(id);
                if (found != TexLib::mtex.end() && found->second != nullptr
                        && (found->second->missing || found->second->error))
                    missing << found->second->pathid;
            }
            missing.sort();
            for (const QString &texture : missing)
                qWarning().noquote() << ViewerCaptureLog << item.name << "texture missing:" << texture;
            entry["diagnostics"] = QJsonArray::fromStringList(diagnostics);
            entry["missingTextures"] = QJsonArray::fromStringList(missing);
        }
        items.append(entry);
        qInfo().noquote() << ViewerCaptureLog << item.name
                          << (settled ? "settled" : "did not settle") << "after" << frames << "frames";
    }

    QJsonObject report{{"label", label}, {"items", items}};
    QFile json(QDir(outputDir).filePath("capture.json"));
    if (json.open(QIODevice::WriteOnly | QIODevice::Truncate))
        json.write(QJsonDocument(report).toJson(QJsonDocument::Indented));
    widget.makeCurrent();
    return 0;
}

int TsreTests::runShapeViewerCompareSuite(const QString &casesFile,
                                           const QString &baselineLabel,
                                           const QString &label, bool verbose) {
    Q_UNUSED(verbose);
    ViewerOptions options;
    QString error;
    if (!loadViewerOptions(casesFile, options, error)) {
        qWarning() << ViewerCompareLog << error;
        return 2;
    }
    if (!validLabel(baselineLabel) || !validLabel(label) || baselineLabel == label) {
        qWarning() << ViewerCompareLog << "need two different capture labels, not"
                   << baselineLabel << "and" << label;
        return 2;
    }
    const QDir dir(QDir(options.outputDir).absolutePath());
    QStringList rows;
    for (const ViewerItem &item : options.items) {
        const QImage baseline(dir.filePath(baselineLabel + "/" + item.name + ".png"));
        const QImage current(dir.filePath(label + "/" + item.name + ".png"));
        const ImageDiff diff = compareImages(baseline, current, options.diffTolerance);
        if (!diff.valid) {
            rows << QString("| %1 | missing | | |").arg(item.name);
            continue;
        }
        diff.heatmap.save(dir.filePath(item.name + "-diff.png"));
        const double ratio = double(diff.diffPixels) / diff.pixels;
        rows << QString("| %1 | %2 | %3% | %4 |").arg(item.name).arg(number(diff.rmse))
                .arg(number(ratio * 100.0)).arg(diff.maxChannelDiff);
        qInfo().noquote() << ViewerCompareLog << item.name << "rmse" << number(diff.rmse)
                          << "diff" << number(ratio * 100.0) + "%";
    }
    QFile markdown(dir.filePath("report.md"));
    if (markdown.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        QTextStream out(&markdown);
        out << "# Shape Viewer comparison\n\nBaseline: " << baselineLabel << "; current: "
            << label << ".\n\n| Item | RMSE | Diff px | Max channel diff |\n|---|---|---|---|\n";
        for (const QString &row : rows)
            out << row << "\n";
    }
    return 0;
}

