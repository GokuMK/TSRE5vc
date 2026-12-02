/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors. 
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later. 
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/fileFunctions/ContentPath.h>
#include <tsre/Game.h>
#include <tsre/geo/GeoCoordinates.h>
#include <TSRE5Version.h>
#include <QDebug>
#include <QFile>
#include <QDir>
#include <QString>
#include <QEventLoop>
//#include <QCoreApplication>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QTemporaryDir>
//#include <QUrl>
//#include <QUrlQuery>
//#include <routeEditor/RouteEditorWindow.h>
//#include <routeEditor/LoadWindow.h>
//#include <conEditor/CELoadWindow.h"
#include <tsre/world/SoundList.h>
#include <tsre/shape/ShapeLib.h>
#include <tsre/trains/EngLib.h>
#include <QtWidgets>
#include <QColor>
#include <tsre/fileFunctions/TarFile.h>
#include <tsre/texture/AceLib.h>
#include <tsre/texture/DdsLib.h>
#include <tsre/texture/KtxLib.h>
#include <tsre/texture/ImageLib.h>
#include <tsre/world/TerrainGridLayout.h>
#include <settings/SettingsManager.h>
#include <tsre/world/TerrainMaterialMap.h>

bool Game::ServerMode = false;
QString Game::serverLogin = "";
QString Game::serverAuth = "";
RouteEditorClient *Game::serverClient = NULL;
GeoWorldCoordinateConverter *Game::GeoCoordConverter = NULL;
TDB *Game::trackDB = NULL;
TDB *Game::roadDB = NULL;    
SoundList *Game::soundList = NULL;    
TerrainLib *Game::terrainLib = NULL;   

bool Game::UseWorkingDir = false;
QString Game::AppName = "TSRE5";
QString Game::AppVersion = "v" TSRE5_VERSION;
QString Game::AppDataVersion = "0.7";
bool Game::caseInsensitiveFS = true;
QString Game::root = "C:/tsdata/Train Simulator/";
QString Game::route = "bbb1";
QString Game::routeName = "bbb";
QString Game::trkName = "bbb";
QString Game::trkFileName;
QString Game::season = "";
//QString Game::route = "traska";
//QString Game::route = "cmk";
QString Game::mainWindowLayout = "PWT";
QString Game::ceWindowLayout = "C1";
bool Game::exploreMode = false;
bool Game::useNetworkEng = false;
bool Game::useQuadTree = true;
bool Game::useTdbEmptyItems = true;
int Game::objectLoadingTokens = 10;
int Game::maxObjLag = 10;
bool Game::ignoreLoadLimits = false;
float Game::objectLod = 3000;
float Game::distantLod = 100000;
int Game::tileLod = 2;
bool Game::ignoreMissingGlobalShapes = false;
bool Game::deleteTrWatermarks = false;
bool Game::deleteViewDbSpheres = false;
bool Game::createNewRoutes = false;
bool Game::writeEnabled = false;
bool Game::writeTDB = false;
bool Game::writeTDBSessionAllowed = true;
bool Game::systemTheme = false;
bool Game::toolsHidden = false;
bool Game::usenNumPad = false;
float Game::cameraFov = 55.0f;
float Game::cameraSpeedMin = 1.0;
float Game::cameraSpeedStd = 3.0;
float Game::cameraSpeedMax = 40.0;
float Game::mouseSpeed = 1.0;
bool Game::cameraStickToTerrain = false;
bool Game::mstsShadows = false;

bool Game::viewWorldGrid = true;
bool Game::viewTileGrid = true;
bool Game::viewTerrainGrid = false;
bool Game::viewTerrainShape = true;
bool Game::viewInteractives = true;
bool Game::viewTrackDbLines = true;
bool Game::viewTsectionLines = true;
bool Game::viewPointer3d = true;
bool Game::viewMarkers = false;
bool Game::viewSnapable = false;
bool Game::viewCompass = false;
bool Game::warningBox = false;
bool Game::leaveTrackShapeAfterDelete = false;
bool Game::renderTrItems = false;
bool Game::viewWalkAreas = qEnvironmentVariable("TSRE_WALK_AREAS") == "1";
bool Game::consoleOutput = false;
bool Game::flexLogEnabled = false;
bool Game::flexLogCandidates = false;
QString Game::flexLogFile = "";
int Game::fpsLimit = 0;
bool Game::ortsEngEnable = true;
bool Game::sortTileObjects = true;
int Game::oglDefaultLineWidth = 1;
bool Game::showWorldObjPivotPoints = false;
Game::TerrainMeshMode Game::terrainMeshMode = Game::TERRAIN_MESH_PAGED;
bool Game::textureLoaderThreaded = true;
int Game::shadowMapSize = 2048;
int Game::shadowLowMapSize = 1024;
int Game::shadowsEnabled = 1;
QString Game::renderBackend = "qrhi";
QString Game::rhiApi = "auto";
bool Game::environmentMapEnabled = true;
int Game::blendedParts = 1;
QString Game::mapPalette = "light";
int Game::environmentMapSize = 256;
int Game::environmentMapFacesPerFrame = 1;
float Game::environmentMapObjectDistance = 300.0f;
bool Game::environmentMapPreview = false;
bool Game::waterShaded = true;
bool Game::waterReflection = true;
bool Game::localLightsEnabled = true;
int Game::ambientOcclusionQuality = 0;
int Game::skyModel = 0;
int Game::cloudQuality = 0;
int Game::lightShafts = 0;
bool Game::skyEnclosure = false;
float Game::enclosedAmbient = 0.3f;
int Game::toneMapping = 0;
float Game::exposure = 0.0f;
float Game::bloomStrength = 3.0f;
bool Game::timeOfDayEnabled = true;
float Game::timeOfDayHours = 12.0f;
QString Game::timeOfDayDate = "2026-06-21";
float Game::localLightsExposure = 1.0f;
float Game::localLightsEmissiveGain = 1.0f;
bool Game::animationFrozen = false;
float Game::sunLightDirection[] = {-1.0,2.0,1.0};
float Game::sunElevation = 45.0f;
int Game::textureQuality = 1;
float Game::snapableRadius = 20;
bool Game::snapableOnlyRot = false;
float Game::trackElevationMaxPm = 700.0;
ProceduralTracksMode Game::proceduralTracks = ProceduralTracksMode::Disabled;
bool Game::fullscreen = false;
bool Game::hudEnabled = false;
float Game::hudScale = 1.0;
bool Game::hudDocument = true;
bool Game::editorFpsHudEnabled = false;
bool Game::markerLines = false;

bool Game::loadAllWFiles = false;
bool Game::autoFix = false;
bool Game::gui = true;

QString Game::geoPath = "hgst";

//RouteEditorWindow* Game::window = NULL;
//LodWindow* Game::loadWindow = NULL;
ShapeLib *Game::currentShapeLib = NULL;
EngLib *Game::currentEngLib = NULL;
Route *Game::currentRoute = NULL;
GameObj *Game::currentSelectedGameObj = NULL;
QColor *Game::colorConView = NULL;
QColor *Game::colorShapeView = NULL;

QString Game::StyleMainLabel = "#770000";
QString Game::StyleGreenButton = "#55FF55";
QString Game::StyleRedButton = "#FF5555";
QString Game::StyleYellowButton = "#FFFF55";
QString Game::StyleBlueButton = "#5599FF";
QString Game::StyleGreenText = "#009900";
QString Game::StyleRedText = "#990000";

int Game::mapImageResolution = 4096;

bool Game::autoNewTiles = false;
bool Game::autoGeoTerrain = false;
TerrainHeightProfile Game::defaultTerrainHeightProfile =
        TerrainHeightProfile::Standard256x8;
int Game::defaultTerrainPatchCount = TerrainGridLayout::DefaultPatchesPerSide;

int Game::trackCantForced = -1;

bool Game::trackCantShown(){
    return (proceduralTracks == ProceduralTracksMode::Superelevation
            || proceduralTracks == ProceduralTracksMode::Forced)
            && trackCantForced != 0;
}

bool Game::soundEnabled = false;

int Game::AASamples = 0;
bool Game::AARemoveBorder = false;
float Game::PixelRatio = 1.0;

float Game::fogDensity = 0.7;
float Game::shadow1Res = 2500.0;
float Game::shadow2Res = 4000.0;
float Game::shadow2Bias = 0.002;
//float fogColor[4]{0.5, 0.75, 1.0, 1.0};
float Game::fogColor[4] = {230.0/255.0,248.0/255,255.0/255.0, 1.0};
float Game::skyColor[4] = {230.0/255.0,248.0/255,255.0/255.0, 1.0};

int Game::DefaultElevationBox = 0;
float Game::DefaultMoveStep = 0.25;

bool Game::seasonalEditing = false;
int Game::numRecentItems = 11;
bool Game::useOnlyPositiveQuaternions = false;

QStringList Game::objectsToRemove;
QString Game::routeMergeString;
    
QHash<QString, int> Game::TextureFlags {
        {"None", 0x0},
        {"Snow", 0x1},
        {"SnowTrack", 0x2},
        {"Spring", 0x4},
        {"Autumn", 0x8},
        {"Winter", 0x10},
        {"SpringSnow", 0x20},
        {"AutumnSnow", 0x40},
        {"WinterSnow", 0x80},
        {"Night", 0x100},
        {"Underground", 0x40000000}
    };

Game::TerrainMeshMode Game::ParseTerrainMeshMode(QString value, TerrainMeshMode fallback){
    const QString mode = value.trimmed().toLower();
    if(mode == "legacy")
        return TERRAIN_MESH_LEGACY;
    if(mode == "paged")
        return TERRAIN_MESH_PAGED;
    return fallback;
}

QString Game::TerrainMeshModeName(TerrainMeshMode value){
    return value == TERRAIN_MESH_PAGED ? "paged" : "legacy";
}

void Game::applyRuntimeSettings(const QStringList &changedKeys) {
    SettingsManager &settings = SettingsManager::instance();
    const bool initial = changedKeys.isEmpty();
    auto claim = [&](const char *key, SettingType type) {
        settings.setSupported(QString::fromLatin1(key), type);
    };
    auto appliesNow = [&](const char *key) {
        const QString settingKey = QString::fromLatin1(key);
        if (initial)
            return true;
        if (!changedKeys.contains(settingKey))
            return false;
        const SettingsDefinition *definition = settings.registry().definition(settingKey);
        return definition && definition->apply == "dynamic";
    };
    auto boolean = [&](const char *key, bool &target) {
        claim(key, SettingType::Bool);
        if (appliesNow(key)) target = settings.runtimeBool(QString::fromLatin1(key));
    };
    auto integer = [&](const char *key, int &target) {
        claim(key, SettingType::Int);
        if (appliesNow(key)) target = settings.runtimeInt(QString::fromLatin1(key));
    };
    auto floating = [&](const char *key, float &target) {
        claim(key, SettingType::Float);
        if (appliesNow(key)) target = float(settings.runtimeFloat(QString::fromLatin1(key)));
    };
    auto string = [&](const char *key, QString &target, SettingType type = SettingType::String) {
        claim(key, type);
        if (appliesNow(key)) target = settings.runtimeString(QString::fromLatin1(key));
    };

    boolean("core.system.consoleOutput", consoleOutput);
    boolean("core.system.systemTheme", systemTheme);
    // TranslationManager consumes this startup-only setting after QApplication
    // is constructed. Claim its runtime support here with the other registered
    // startup settings even though it is not copied into a Game field.
    claim("core.interface.language", SettingType::Enum);
    // RouteEditorWindow::applyStartWindowMode reads it as the window opens
    // (task editor 09); Game::fullscreen is no longer set.
    claim("core.interface.routeEditor.windowMode", SettingType::Enum);
    // Explore::Window reads them as it opens and when they change (task
    // explore 01).
    claim("core.explore.resolution", SettingType::Enum);
    claim("core.explore.fillScreen", SettingType::Bool);
    // RouteEditorGLWidget keeps it for the walking character's mouse look.
    claim("core.explore.mouseSensitivity", SettingType::Float);
    claim("core.explore.character", SettingType::String);
    string("core.interface.routeEditor.mapPalette", mapPalette);
    integer("core.system.fpsLimit", fpsLimit);
    boolean("core.system.soundEnabled", soundEnabled);

    string("core.paths.gameRoot", root, SettingType::Directory);
    string("core.paths.geoData", geoPath, SettingType::Directory);
    claim("geo.elevation.source", SettingType::Enum);
    claim("geo.elevation.fallback", SettingType::Enum);
    claim("geo.imagery.source", SettingType::Enum);
    claim("core.paths.osmData", SettingType::Directory);
    claim("geo.osm.originalAfterConversion", SettingType::Enum);
    string("core.startup.route", route);
    // Read by the Route Editor when it places its camera
    // (RouteEditorGLWidget::cameraInit), not kept here.
    claim("core.startup.useTilePosition", SettingType::Bool);
    claim("core.startup.tileX", SettingType::Int);
    claim("core.startup.tileZ", SettingType::Int);
    claim("core.startup.camera", SettingType::String);
    string("core.startup.season", season, SettingType::Enum);

    boolean("core.startup.createMissingRoute", createNewRoutes);
    boolean("core.route.saving.enabled", writeEnabled);
    claim("core.route.saving.trackDatabase", SettingType::Bool);
    if (appliesNow("core.route.saving.trackDatabase"))
        writeTDB = settings.runtimeBool("core.route.saving.trackDatabase");
    boolean("core.editing.deleteTrackWatermarks", deleteTrWatermarks);
    boolean("core.editing.deleteViewDbSpheres", deleteViewDbSpheres);
    boolean("core.editing.leaveTrackShapeAfterDelete", leaveTrackShapeAfterDelete);
    boolean("core.route.validation.autoFix", autoFix);
    integer("core.interface.routeEditor.recentItemLimit", numRecentItems);
    boolean("core.editing.sortTileObjects", sortTileObjects);
    claim("core.editing.objectsToRemove", SettingType::StringList);
    if (appliesNow("core.editing.objectsToRemove"))
        objectsToRemove = settings.runtimeStringList("core.editing.objectsToRemove");

    floating("core.camera.fieldOfView", cameraFov);
    floating("core.camera.speed.minimum", cameraSpeedMin);
    floating("core.camera.speed.standard", cameraSpeedStd);
    floating("core.camera.speed.maximum", cameraSpeedMax);
    floating("core.camera.mouseSensitivity", mouseSpeed);
    boolean("core.camera.stickToTerrain", cameraStickToTerrain);
    boolean("core.camera.useNumericKeypad", usenNumPad);

    integer("core.rendering.tileRadius", tileLod);
    floating("core.rendering.objectLodDistance", objectLod);
    integer("core.rendering.objectLoading.targetTokens", maxObjLag);
    claim("core.rendering.threadedShapeLoading", SettingType::Bool);
    claim("core.rendering.objectLoading.parallelShapes", SettingType::Int);
    claim("core.rendering.terrainMesh", SettingType::Enum);
    if (appliesNow("core.rendering.terrainMesh"))
        terrainMeshMode = ParseTerrainMeshMode(
                    settings.runtimeString("core.rendering.terrainMesh"));
    boolean("core.rendering.threadedTextureLoading", textureLoaderThreaded);
    if (appliesNow("core.rendering.threadedTextureLoading")) {
        AceLib::IsThread = textureLoaderThreaded;
        DdsLib::IsThread = textureLoaderThreaded;
        KtxLib::IsThread = textureLoaderThreaded;
        ImageLib::IsThread = textureLoaderThreaded;
    }
    claim("core.rendering.textureDownscaleFactor", SettingType::Enum);
    if (appliesNow("core.rendering.textureDownscaleFactor"))
        textureQuality = settings.runtimeInt("core.rendering.textureDownscaleFactor");
    claim("core.rendering.antiAliasingSamples", SettingType::Enum);
    if (appliesNow("core.rendering.antiAliasingSamples"))
        AASamples = settings.runtimeInt("core.rendering.antiAliasingSamples");
    claim("core.rendering.shadows.enabled", SettingType::Bool);
    if (appliesNow("core.rendering.shadows.enabled"))
        shadowsEnabled = settings.runtimeBool("core.rendering.shadows.enabled") ? 1 : 0;
    claim("core.rendering.shadow.primaryMapSize", SettingType::Enum);
    if (appliesNow("core.rendering.shadow.primaryMapSize")) {
        shadowMapSize = settings.runtimeInt("core.rendering.shadow.primaryMapSize");
        if (shadowMapSize == 8192) shadow1Res = 3000.0;
        else if (shadowMapSize == 4096) shadow1Res = 2500.0;
    }
    // Read by RouteEditorGLWidget when it makes the maps.
    claim("core.rendering.shadow.middleMapSize", SettingType::Enum);
    claim("core.rendering.shadow.dynamicMapSize", SettingType::Enum);
    // Kept by RouteEditorGLWidget as it changes (the cab's and car's filter).
    claim("core.rendering.shadow.interiorQuality", SettingType::Enum);
    claim("core.rendering.shadow.distantMapSize", SettingType::Enum);
    if (appliesNow("core.rendering.shadow.distantMapSize")) {
        shadowLowMapSize = settings.runtimeInt("core.rendering.shadow.distantMapSize");
        if (shadowLowMapSize >= 2048) { shadow2Res = 4000.0; shadow2Bias = 0.001; }
    }
    string("core.rendering.backend", renderBackend, SettingType::Enum);
    string("core.rendering.rhiApi", rhiApi, SettingType::Enum);
    boolean("core.rendering.environmentMap.enabled", environmentMapEnabled);
    claim("core.rendering.blendedParts", SettingType::Enum);
    if (appliesNow("core.rendering.blendedParts"))
        blendedParts = settings.runtimeInt("core.rendering.blendedParts");
    claim("core.rendering.environmentMap.faceSize", SettingType::Enum);
    if (appliesNow("core.rendering.environmentMap.faceSize"))
        environmentMapSize = settings.runtimeInt("core.rendering.environmentMap.faceSize");
    claim("core.rendering.environmentMap.facesPerFrame", SettingType::Enum);
    if (appliesNow("core.rendering.environmentMap.facesPerFrame"))
        environmentMapFacesPerFrame = settings.runtimeInt("core.rendering.environmentMap.facesPerFrame");
    floating("core.rendering.environmentMap.objectDistance", environmentMapObjectDistance);
    boolean("core.rendering.environmentMap.preview", environmentMapPreview);
    boolean("core.rendering.water.shaded", waterShaded);
    boolean("core.rendering.water.reflection", waterReflection);
    // Read by the renderers and WaterWaves each frame (task renderer 18).
    claim("core.rendering.water.depth", SettingType::Bool);
    // Read by RouteEditorGLWidget each frame (task renderer 29).
    claim("core.rendering.lampsByDay", SettingType::Enum);
    claim("core.rendering.lampShadows", SettingType::Enum);
    claim("core.rendering.movingLampShadows", SettingType::Enum);
    // Kept by RouteEditorGLWidget, handed to the renderer's final pass.
    claim("core.rendering.warmth", SettingType::Float);
    // Read by RhiRenderer when it starts (task 38).
    claim("core.rendering.motionBlur", SettingType::Enum);
    claim("core.rendering.motionBlurQuality", SettingType::Enum);
    claim("core.rendering.antiAliasing", SettingType::Enum);
    // Kept by RouteEditorGLWidget, passed to the renderer with the fog (task
    // renderer 33).
    claim("core.rendering.mist", SettingType::Enum);
    // Kept by RouteEditorGLWidget (task renderer 41).
    claim("core.rendering.exhaust", SettingType::Enum);
    // Read by the crowds' owners (Humans::Crowd::quality, task humans 03).
    claim("core.rendering.humanQuality", SettingType::Enum);
    // Read by the stations' people (Humans::StationPeople, task humans 05).
    claim("core.content.people", SettingType::Enum);
    // Read by the simulation controller as a run starts (task humans 06).
    claim("core.simulation.boardingHolds", SettingType::Bool);
    claim("core.network.serverSimulationFrames", SettingType::Int);
    claim("core.rendering.water.windSpeed", SettingType::Float);
    claim("core.rendering.water.windDirection", SettingType::Float);
    boolean("core.rendering.localLights.enabled", localLightsEnabled);
    claim("core.rendering.ambientOcclusion", SettingType::Enum);
    if (appliesNow("core.rendering.ambientOcclusion"))
        ambientOcclusionQuality = settings.runtimeInt("core.rendering.ambientOcclusion");
    claim("core.rendering.toneMapping", SettingType::Enum);
    if (appliesNow("core.rendering.toneMapping"))
        toneMapping = settings.runtimeInt("core.rendering.toneMapping");
    floating("core.rendering.exposure", exposure);
    floating("core.rendering.bloom", bloomStrength);
    boolean("core.rendering.timeOfDay.enabled", timeOfDayEnabled);
    floating("core.rendering.timeOfDay.time", timeOfDayHours);
    string("core.rendering.timeOfDay.date", timeOfDayDate, SettingType::String);
    // Kept by RouteEditorGLWidget, which runs the time on (the clock).
    claim("core.rendering.timeOfDay.running", SettingType::Bool);
    // Read by ShapeLod, cached and refreshed as the profile changes.
    claim("core.rendering.lodBias", SettingType::Int);
    // Read by RouteDisplays each frame (the displays' redraws).
    claim("core.rendering.displayRedraws", SettingType::Int);
    // Read by RouteDisplays each frame (the displays' textures out of view).
    claim("core.rendering.displayKeepUnseen", SettingType::Int);
    // Read where they are used: TexLib (the budget), the QRhi renderer (the
    // upload budget, the mipmaps through Texture::readMipmapSettings) and
    // the frame log.
    claim("core.rendering.textureMemoryBudget", SettingType::Int);
    claim("core.rendering.objectLoading.uploadBudgetMs", SettingType::Int);
    claim("core.system.frameLog", SettingType::Bool);
    claim("core.rendering.shapeTextures.mipmaps", SettingType::Bool);
    claim("core.rendering.shapeTextures.mipmapSource", SettingType::Enum);
    claim("core.rendering.textureLodBias", SettingType::Float);
    // Read by RhiRenderer when it starts.
    claim("core.rendering.anisotropicFiltering", SettingType::Enum);
    // Read by SkySatellites each frame (task editor 05).
    claim("core.rendering.sky.sun", SettingType::Bool);
    claim("core.rendering.sky.moon", SettingType::Bool);
    claim("core.rendering.sky.sunSize", SettingType::Float);
    claim("core.rendering.sky.model", SettingType::Enum);
    if (appliesNow("core.rendering.sky.model"))
        skyModel = settings.runtimeInt("core.rendering.sky.model");
    claim("core.rendering.clouds", SettingType::Enum);
    if (appliesNow("core.rendering.clouds"))
        cloudQuality = settings.runtimeInt("core.rendering.clouds");
    claim("core.rendering.lightShafts", SettingType::Enum);
    if (appliesNow("core.rendering.lightShafts"))
        lightShafts = settings.runtimeInt("core.rendering.lightShafts");
    boolean("core.rendering.skyEnclosure", skyEnclosure);
    floating("core.rendering.enclosedAmbient", enclosedAmbient);
    floating("core.rendering.localLights.exposure", localLightsExposure);
    floating("core.rendering.localLights.emissiveGain", localLightsEmissiveGain);
    integer("core.rendering.defaultLineWidth", oglDefaultLineWidth);
    floating("core.rendering.fogDensity", fogDensity);
    auto colour = [&](const char *key, float target[4]) {
        claim(key, SettingType::Color);
        if (!appliesNow(key)) return;
        const QColor value(settings.runtimeString(QString::fromLatin1(key)));
        if (!value.isValid()) return;
        target[0] = value.redF(); target[1] = value.greenF(); target[2] = value.blueF();
        target[3] = value.alphaF();
    };
    colour("core.rendering.fogColor", fogColor);
    colour("core.rendering.skyColor", skyColor);
    boolean("core.rendering.renderTrackItems", renderTrItems);

    boolean("core.interface.hideTools", toolsHidden);
    string("core.interface.mainWindowLayout", mainWindowLayout);
    string("core.interface.consistWindowLayout", ceWindowLayout);
    auto nullableColour = [&](const char *key, QColor *&target) {
        claim(key, SettingType::Color);
        if (!appliesNow(key)) return;
        delete target;
        target = nullptr;
        const QVariant value = settings.runtimeValue(QString::fromLatin1(key));
        if (value.isValid() && !value.isNull())
            target = new QColor(value.toString());
    };
    nullableColour("core.interface.consistBackground", colorConView);
    nullableColour("core.interface.shapeBackground", colorShapeView);
    boolean("core.interface.hud.enabled", hudEnabled);
    floating("core.interface.hud.scale", hudScale);
    boolean("core.interface.hud.document", hudDocument);
    boolean("core.interface.hud.showEditorFps", editorFpsHudEnabled);
    boolean("core.interface.markerLines", markerLines);

    claim("core.track.defaultGradeFormat", SettingType::Enum);
    if (appliesNow("core.track.defaultGradeFormat")) {
        const QString grade = settings.runtimeString("core.track.defaultGradeFormat");
        DefaultElevationBox = grade == "percent" ? 1 : grade == "oneInX" ? 2
                                  : grade == "angle" ? 3 : 0;
    }
    floating("core.editing.defaultMoveStep", DefaultMoveStep);
    floating("core.track.maximumElevationPermille", trackElevationMaxPm);
    boolean("core.track.snapRotationOnly", snapableOnlyRot);
    floating("core.track.snapRadius", snapableRadius);
    claim("core.track.proceduralMode", SettingType::Enum);
    if (appliesNow("core.track.proceduralMode"))
        proceduralTracks = ProceduralTrackPolicy::modeFromSetting(
                    settings.runtimeString("core.track.proceduralMode"));
    boolean("core.terrain.seasonalEditing", seasonalEditing);
    boolean("core.terrain.procedural.enabled", TerrainMaterialMap::Enabled);
    floating("core.terrain.procedural.detailDistance", TerrainMaterialMap::DetailDistanceMeters);
    boolean("core.terrain.procedural.validateBakeInputs", TerrainMaterialMap::ValidateBakeOnLoad);
    claim("core.terrain.procedural.patchTextureSize", SettingType::Enum);
    if (appliesNow("core.terrain.procedural.patchTextureSize"))
        TerrainMaterialMap::OutputSide = settings.runtimeInt("core.terrain.procedural.patchTextureSize");
    claim("core.terrain.procedural.bakedTextureSize", SettingType::Enum);
    if (appliesNow("core.terrain.procedural.bakedTextureSize"))
        TerrainMaterialMap::BakedSide = settings.runtimeInt("core.terrain.procedural.bakedTextureSize");
    boolean("core.route.loading.preloadAllWorldFiles", loadAllWFiles);
    boolean("core.geometry.positiveQuaternionsOnly", useOnlyPositiveQuaternions);

    integer("core.maps.imageResolution", mapImageResolution);
    boolean("core.content.loading.preferOpenRailsEng", ortsEngEnable);
    string("core.interface.accentColor", StyleMainLabel, SettingType::Color);
    string("core.network.clientLogin", serverLogin);
    string("core.network.serverAuthenticationMode", serverAuth, SettingType::Enum);
    boolean("core.network.useNetworkEngine", useNetworkEng);
    boolean("core.advanced.useQuadTree", useQuadTree);
    boolean("core.advanced.useEmptyTrackItems", useTdbEmptyItems);
    boolean("core.advanced.ignoreMissingGlobalShapes", ignoreMissingGlobalShapes);
}

namespace {
bool downloadResourceDirectory(const QString &parent, const QString &name) {
    const QString target=QDir(parent).absoluteFilePath(name);
    if (QFileInfo::exists(target)) return QDir(target).exists();
    if (!QDir().mkpath(parent)) return false;
    const QUrl url("https://koniec.org/tsre5/data/appdata/"+name+".tar");
    qInfo() << "Downloading optional/missing resources" << url;
    QNetworkAccessManager manager;
    QNetworkRequest request(url);
    request.setTransferTimeout(30000);
    QNetworkReply *reply=manager.get(request);
    QEventLoop loop;
    QObject::connect(reply,&QNetworkReply::finished,&loop,&QEventLoop::quit);
    loop.exec();
    if (reply->error()!=QNetworkReply::NoError) {
        qWarning() << "Resource download failed:" << url << reply->errorString();
        return false;
    }
    const QByteArray archive=reply->readAll();
    if (archive.size()<1024 || archive.size()%512 || archive.size()>64*1024*1024) {
        qWarning() << "Invalid resource archive length" << url << archive.size();
        return false;
    }
    QTemporaryDir staging(QDir(parent).filePath(".download-XXXXXX"));
    if (!staging.isValid()) {
        qWarning() << "Cannot stage resource download" << parent << staging.errorString();
        return false;
    }
    auto *bytes=new unsigned char[archive.size()];
    std::copy(archive.constData(),archive.constData()+archive.size(),bytes);
    TarFile tar(new FileBuffer(bytes,archive.size()),false);
    if (!tar.extractResourceTo(staging.path(),name)) {
        qWarning() << "Invalid or unwritable resource archive" << url;
        return false;
    }
    // Same-filesystem rename installs only a completed directory. Never replace
    // an existing local directory, including one created while we downloaded.
    const QString stagedRoot=QDir(staging.path()).absoluteFilePath(name);
    if (QFileInfo::exists(target) || !QDir().rename(stagedRoot,target)) {
        qWarning() << "Cannot install staged resource directory" << stagedRoot << target
                   << "source exists" << QDir(stagedRoot).exists() << "target exists" << QFileInfo::exists(target);
        return false;
    }
    qInfo() << "Installed resource directory" << target;
    return true;
}
}

void Game::InitAssets() {
    QString path;
    path = "./assets/";
    QFile appFile3(path);
    if (!appFile3.exists()){
        QDir().mkdir(path);
    }
    
    path = "./appdata/";
    
    QFile appFile1(path);
    if (!appFile1.exists()){
        QMessageBox msgBox;
        msgBox.setWindowTitle(
            //% "TSRE"
            qtTrId("tsre.game.title.tsre"));
        msgBox.setText(
            //% "Welcome in TSRE!\n\nThis is experimental version.\nUsing it may seriously damage your data.\nMake backup first!\n\n\nNow TSRE will download app data."
            qtTrId("tsre.game.text.welcome.in.tsre.this.is.experimental.version"));
        msgBox.setIcon(QMessageBox::Warning);
        msgBox.exec();
        QDir().mkdir(path);
    }
    
    path += Game::AppDataVersion;
    
    if (!QDir(path).exists()){
        qDebug() << "no appdata";
        DownloadAppData(path);
    }
    if (!QDir(path).exists()){
        qDebug() << "appdata failed to load";
        return;
    }
    if (!downloadResourceDirectory("./assets", "procedural_examples"))
        qWarning() << "Procedural examples unavailable; continuing startup. Will retry if still missing next time.";
    // Bundled appdata no longer goes through DownloadAppData. Keep the optional
    // launchers available on both installation paths without replacing user edits.
    const QString executable=QFileInfo(QCoreApplication::applicationFilePath()).fileName();
    for (const auto &launcher : {qMakePair(QString("ConsistEditor.bat"),QString(" --conedit")),
                                 qMakePair(QString("ShapeViewer.bat"),QString(" --shapeview"))}) {
        QFile file(launcher.first);
        if (file.exists()) continue;
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            qWarning() << "Failed to create" << launcher.first;
            continue;
        }
        QTextStream out(&file);
        out << '"' << executable << '"' << launcher.second << '\n';
    }
}

void Game::loadLegacySettings() {
    
    QString sh;
    QString path;
    AceLib::IsThread = textureLoaderThreaded;
    DdsLib::IsThread = textureLoaderThreaded;
    KtxLib::IsThread = textureLoaderThreaded;
    ImageLib::IsThread = textureLoaderThreaded;
    
    path = "settings.txt";
    QFile file(path);
    
    if (!file.exists()){
        qDebug() << "creating new settings file";
        CreateNewSettingsFile();
    }
    
    if (!file.open(QIODevice::ReadOnly)){
        qDebug() << "settings file fails to open";
        return;
    }
    
    qDebug() << path;

    QTextStream in(&file);
    //in.setCodec("UTF-8");
    in.setEncoding(QStringConverter::Utf8);
    QString line;
    QStringList args;
    QString val;
    while (!in.atEnd()) {
        line = in.readLine();
        //qDebug() << line;
        if(line.startsWith("#", Qt::CaseInsensitive)) continue;
        //args = line.split("=");
        args.clear();
        args.push_back(line.section('=', 0, 0));
        args.push_back(line.section('=', 1));
        //qDebug() << args[0] << args[1];
        if(args.count() < 2) continue;
        val = args[0].trimmed();
        //qDebug() << args[0].trimmed() << " "<< args[1].trimmed();
        if(val == "consoleOutput"){
            if(args[1].trimmed().toLower() == "true")
                Game::consoleOutput = true;
            else
                Game::consoleOutput = false;
        }
        if(val == "gameRoot")
            root = args[1].trimmed();
        if(val == "routeName")
            route = args[1].trimmed();

        if(val == "deleteTrWatermarks"){
            if(args[1].trimmed().toLower() == "true")
                deleteTrWatermarks = true;
            else
                deleteTrWatermarks = false;
        }
        if(val == "deleteViewDbSpheres"){
            if(args[1].trimmed().toLower() == "true")
                deleteViewDbSpheres = true;
            else
                deleteViewDbSpheres = false;
        }
        if(val == "createNewIfNotExist"){
            if(args[1].trimmed().toLower() == "true")
                createNewRoutes = true;
            else
                createNewRoutes = false;
        }
        if(val == "writeEnabled"){
            if(args[1].trimmed().toLower() == "true")
                writeEnabled = true;
            else
                writeEnabled = false;
        }
        if(val == "writeTDB"){
            if(args[1].trimmed().toLower() == "true")
                writeTDB = true;
            else
                writeTDB = false;
        }
        if(val == "systemTheme"){
            if(args[1].trimmed().toLower() == "true")
                systemTheme = true;
            else
                systemTheme = false;
        }
        if(val == "toolsHidden"){
            if(args[1].trimmed().toLower() == "true")
                toolsHidden = true;
            else
                toolsHidden = false;
        }
        if(val == "usenNumPad"){
            if(args[1].trimmed().toLower() == "true")
                usenNumPad = true;
            else
                usenNumPad = false;
        }
        if(val == "tileLod"){
            tileLod = args[1].trimmed().toInt();
        }
        if(val == "objectLod"){
            objectLod = args[1].trimmed().toInt();
        }
        if(val == "maxObjLag"){
            maxObjLag = args[1].trimmed().toInt();
        }
        if(val == "fpsLimit"){
            fpsLimit = args[1].trimmed().toInt();
        }
        if(val == "cameraFov"){
            cameraFov = args[1].trimmed().toFloat();
        }
        if(val == "warningBox"){
            if(args[1].trimmed().toLower() == "true")
                warningBox = true;
            else
                warningBox = false;
        }
        if(val == "leaveTrackShapeAfterDelete"){
            if(args[1].trimmed().toLower() == "true")
                leaveTrackShapeAfterDelete = true;
            else
                leaveTrackShapeAfterDelete = false;
        }
        if(val == "renderTrItems"){
            if(args[1].trimmed().toLower() == "true")
                renderTrItems = true;
            else
                renderTrItems = false;
        }
        if(val == "textureLoaderThreaded"){
            if(args[1].trimmed().toLower() == "true")
                textureLoaderThreaded = true;
            else
                textureLoaderThreaded = false;
            AceLib::IsThread = textureLoaderThreaded;
            DdsLib::IsThread = textureLoaderThreaded;
            KtxLib::IsThread = textureLoaderThreaded;
            ImageLib::IsThread = textureLoaderThreaded;
        }
        if(val == "geoPath")
            geoPath = args[1].trimmed();
        if(val == "colorConView")
            colorConView = new QColor(args[1].trimmed());
        if(val == "colorShapeView")
            colorShapeView = new QColor(args[1].trimmed());
        if(val == "ortsEngEnable"){
            if(args[1].trimmed().toLower() == "true")
                ortsEngEnable = true;
            else
                ortsEngEnable = false;
        }
        if(val == "sortTileObjects"){
            if(args[1].trimmed().toLower() == "true")
                sortTileObjects = true;
            else
                sortTileObjects = false;
        }
        if(val == "ignoreMissingGlobalShapes"){
            if(args[1].trimmed().toLower() == "true")
                ignoreMissingGlobalShapes = true;
            else
                ignoreMissingGlobalShapes = false;
        }
        if(val == "snapableOnlyRot"){
            if(args[1].trimmed().toLower() == "true")
                snapableOnlyRot = true;
            else
                snapableOnlyRot = false; 
        }
        if(val == "oglDefaultLineWidth"){
            oglDefaultLineWidth = args[1].trimmed().toInt();
        }
        if(val == "shadowsEnabled"){
            shadowsEnabled = args[1].trimmed().toInt();
        }
        if(val == "shadowMapSize"){
            shadowMapSize = args[1].trimmed().toInt();
            if(shadowMapSize == 8192){
                shadow1Res = 3000.0;
            }
            if(shadowMapSize == 4096){
                shadow1Res = 2500.0;
            }
        }
        if(val == "shadowLowMapSize"){
            shadowLowMapSize = args[1].trimmed().toInt();
            if(shadowLowMapSize >= 2048){
                shadow2Res = 4000.0;
                shadow2Bias = 0.001;
            }
        }
        if(val == "textureQuality"){
            textureQuality = args[1].trimmed().toInt();
        }
        if(val == "mapImageResolution"){
            mapImageResolution = args[1].trimmed().toInt();
        }
        if(val == "AASamples"){
            AASamples = args[1].trimmed().toInt();
        }
        if(val == "cameraStickToTerrain"){
            if(args[1].trimmed().toLower() == "true")
                cameraStickToTerrain = true;
            else
                cameraStickToTerrain = false; 
        }
        if(val == "proceduralTracks"){
            proceduralTracks = ProceduralTrackPolicy::modeFromSetting(args[1]);
        }
        if(val == "fullscreen"){
            if(args[1].trimmed().toLower() == "true")
                fullscreen = true;
            else
                fullscreen = false; 
        }
        if(val == "soundEnabled"){
            if(args[1].trimmed().toLower() == "true")
                soundEnabled = true;
            else
                soundEnabled = false; 
        }
        
        if(val == "cameraSpeedMin"){
            cameraSpeedMin = args[1].trimmed().toFloat();
        }
        if(val == "cameraSpeedStd"){
            cameraSpeedStd = args[1].trimmed().toFloat();
        }
        if(val == "cameraSpeedMax"){
            cameraSpeedMax = args[1].trimmed().toFloat();
        }
        if(val == "mouseSpeed"){
            mouseSpeed = args[1].trimmed().toFloat();
        }
        if(val == "trackElevationMaxPm"){
            trackElevationMaxPm = args[1].trimmed().toFloat();
        }
        if(val == "mainWindowLayout"){
            mainWindowLayout = args[1].trimmed();
        }
        if(val == "ceWindowLayout"){
            ceWindowLayout = args[1].trimmed();
        }
        if(val == "useQuadTree"){
            if(args[1].trimmed().toLower() == "true")
                useQuadTree = true;
            else
                useQuadTree = false; 
        }
        if(val == "useNetworkEng"){
            if(args[1].trimmed().toLower() == "true")
                useNetworkEng = true;
            else
                useNetworkEng = false; 
        }
        if(val == "fogDensity"){
            fogDensity = args[1].trimmed().toFloat();
        }
        if(val == "fogColor"){
            QColor tcolor(args[1].trimmed());
            fogColor[0] = tcolor.redF();
            fogColor[1] = tcolor.greenF();
            fogColor[2] = tcolor.blueF();
        }
        if(val == "skyColor"){
            QColor tcolor(args[1].trimmed());
            skyColor[0] = tcolor.redF();
            skyColor[1] = tcolor.greenF();
            skyColor[2] = tcolor.blueF();
        }
        if(val == "defaultElevationBox"){
            DefaultElevationBox = args[1].trimmed().toInt();
        }
        if(val == "defaultMoveStep"){
            DefaultMoveStep = args[1].trimmed().toFloat();
        }
        if(val == "hudEnabled"){
            if(args[1].trimmed().toLower() == "true")
                hudEnabled = true;
            else
                hudEnabled = false; 
        }
        if(val == "hudScale"){
            hudScale = args[1].trimmed().toFloat();
        }
        if(val == "editorFpsHudEnabled"){
            if(args[1].trimmed().toLower() == "true")
                editorFpsHudEnabled = true;
            else
                editorFpsHudEnabled = false;
        }
        if(val == "useTdbEmptyItems"){
            if(args[1].trimmed().toLower() == "true")
                useTdbEmptyItems = true;
            else
                useTdbEmptyItems = false; 
        }
        if(val == "useWorkingDir"){
            if(args[1].trimmed().toLower() == "true")
                UseWorkingDir = true;
            else
                UseWorkingDir = false; 
        }
        if(val == "numRecentItems"){
            numRecentItems = args[1].trimmed().toInt();
        }
        if(val == "season"){
            season = args[1].trimmed();
        }
        if(val == "markerLines"){
            if(args[1].trimmed().toLower() == "true")
                markerLines = true;
            else
                markerLines = false; 
        }
        if(val == "seasonalEditing"){
            if(args[1].trimmed().toLower() == "true")
                seasonalEditing = true;
            else
                seasonalEditing = false; 
        }
        if(val == "loadAllWFiles"){
            if(args[1].trimmed().toLower() == "true")
                loadAllWFiles = true;
            else
                loadAllWFiles = false; 
        }
        if(val == "autoFix"){
            if(args[1].trimmed().toLower() == "true")
                autoFix = true;
            else
                autoFix = false; 
        }
        if(val == "useOnlyPositiveQuaternions"){
            if(args[1].trimmed().toLower() == "true")
                useOnlyPositiveQuaternions = true;
            else
                useOnlyPositiveQuaternions = false; 
        }
        if(val == "routeMergeString")
            routeMergeString = args[1].trimmed();
        if(val == "objectsToRemove")
            objectsToRemove = args[1].trimmed().split(":");
        if(val == "serverLogin"){
            serverLogin = args[1].trimmed();
        }
        if(val == "serverAuth"){
            serverAuth = args[1].trimmed();
        }
        
    }
}
/*
bool Game::loadRouteEditor(){
    
    window = new RouteEditorWindow();
    if(Game::fullscreen){
        window->setWindowFlags(Qt::CustomizeWindowHint);
        window->setWindowState(Qt::WindowMaximized);
    } else {
        window->resize(1280, 800);
    }
    
    loadWindow = new LoadWindow();
    QObject::connect(window, SIGNAL(exitNow()),
                      loadWindow, SLOT(exitNow()));
    
    QObject::connect(loadWindow, SIGNAL(showMainWindow()),
                      window, SLOT(show()));
    
    if(Game::checkRoot(Game::root) && (Game::checkRoute(Game::route) || Game::createNewRoutes)){
        Game::window->show();
    } else {
        Game::loadWindow->show();
    }
}

bool Game::loadConEditor(){
    //if(Game::warningBox){
    //    QMessageBox msgBox;
    //    msgBox.setText("This is experimental version.\nUsing it may seriously damage your consists."
    //                   "\nMake backup first!\n\nTo disable this window, set 'warningBox = false' in settings.txt.");
    //    msgBox.setIcon(QMessageBox::Warning);
    //    msgBox.exec();
    //}
    CELoadWindow* ceLoadWindow = new CELoadWindow();
    ceLoadWindow->show();
    //ConEditorWindow* cwindow = new ConEditorWindow();
    //cwindow->resize(1280, 720);
    //cwindow->show();
}
*/
bool Game::checkRoot(QString dir){
    return ContentPath::requiredDirectory(ContentPath::join(dir,"ROUTES"))
            && ContentPath::requiredDirectory(ContentPath::join(dir,"GLOBAL"))
            && ContentPath::readable(ContentPath::join(dir,"GLOBAL/tsection.dat"));
}

bool Game::checkClientRoot(QString dir){
    return ContentPath::requiredDirectory(ContentPath::join(dir,"ROUTES"))
            && ContentPath::requiredDirectory(ContentPath::join(dir,"GLOBAL"));
}

QString Game::routeFolder(){
    return currentRoute != NULL ? root + "/ROUTES/" + route : QString();
}

bool Game::checkCERoot(QString dir){
    return ContentPath::requiredDirectory(ContentPath::join(dir,"TRAINS/TRAINSET"))
            && ContentPath::requiredDirectory(ContentPath::join(dir,"TRAINS/CONSISTS"));
}

bool Game::checkRoute(QString dir){
    Game::trkFileName.clear();
    QFile file;
    file.setFileName(Game::root+"/ROUTES/"+dir+"/"+dir+".trk");
    if(file.exists()){
        Game::trkName = dir;
        Game::trkFileName = dir + ".trk";
        return true;
    }
    QDir folder(Game::root+"/ROUTES/"+dir+"/");
    folder.setNameFilters(QStringList() << "*.trk");
    folder.setFilter(QDir::Files);
    foreach(QString dirFile, folder.entryList()){
        Game::trkName = QFileInfo(dirFile).completeBaseName();
        Game::trkFileName = dirFile;
        //qDebug() << Game::trkName;
        return true;
    }
    
    //qDebug() << file.fileName();
    //qDebug() << file.exists();
    return false;
}

bool Game::checkRemoteRoute(QString dir){
    QFile file;
    file.setFileName(Game::root+"/ROUTES/"+dir);
    if(file.exists()){
        //Game::trkName = dir;
        return true;
    }
    return false;
}

template<class T>
void Game::check_coords(T&& x, T&& z, float* p) {
    check_coords(x, z, p[0], p[2]);
}
template void Game::check_coords(int& x, int& z, float* p);
template void Game::check_coords(float& x, float& z, float* p);

template<class T, class K>
void Game::check_coords(T&& x, T&& z, K&& px, K&& pz) {
    // Into the tile holding the position, however far: positions within a
    // tile and a half (the 3D pointer) move as before; map mode's pointer can
    // lie several tiles from the view's tile. Positions in [-1024, 1024).
    auto normalize = [](auto &tile, auto &position) {
        if (!std::isfinite(double(position)))
            return;
        const double steps = std::floor((double(position) + 1024.0) / 2048.0);
        if (steps == 0.0)
            return;
        position -= decltype(position + 0)(steps * 2048.0);
        tile += decltype(tile + 0)(steps);
    };
    normalize(x, px);
    normalize(z, pz);
}
template void Game::check_coords(int& x, int& z, int& px, int& pz);
template void Game::check_coords(int& x, int& z, float& px, float& pz);
template void Game::check_coords(float& x, float& z, float& px, float& pz);

void Game::CreateNewSettingsFile(){
    QFile file;
    QTextStream out;
    QString filepath;

    filepath = "./settings.txt";
    file.setFileName(filepath);
    //qDebug() << filepath;
    if(file.open(QIODevice::WriteOnly | QIODevice::Text)){
        out.setDevice(&file);
    }
    else {
        qDebug() << "Failed to create settings file";
        return;
    }
    
    out << "consoleOutput = false\n";
    out << "\n";
    out << "# main directory of your game data\n";
    out << "gameRoot = F:/train simulator\n";
    out << "\n";
    out << "# route directory name to load on startup by default\n";
    out << "routeName = asdasasdasd1233\n";
    out << "\n";
    out << "# optional start tile\n";
    out << "#startTileX = -5306\n";
    out << "#startTileY = 14961\n";
    out << "\n";
    out << "# route edit\n";
    out << "#createNewIfNotExist = true\n";
    out << "writeEnabled = true\n";
    out << "writeTDB = true\n";
    out << "#deleteTrWatermarks = true\n";
    out << "#deleteViewDbSpheres = true\n";
    out << "\n";
    out << "# geo data\n";
    out << "geoPath = F:/hgst\n";
    out << "\n";
    out << "# misc\n";
    out << "#systemTheme = true\n";
    out << "#colorConView = #FF0000\n";
    out << "#colorShapeView = #00FF00\n";
    out << "#toolsHidden = true\n";
    out << "usenNumPad = true\n";
    out << "tileLod = 2\n";
    out << "objectLod = 4000\n";
    out << "maxObjLag = 10\n";
    out << "#cameraFov = 20.0\n";
    out << "leaveTrackShapeAfterDelete = false\n";
    out << "#renderTrItems = true\n";
    out << "#textureLoaderThreaded = false\n";
    out << "#useImperial = false\n";
    out << "#ortsEngEnable = false\n";
    out << "#oglDefaultLineWidth = 2\n";
    out << "shadowsEnabled = 1\n";
    out << "#shadowMapSize = 8192\n";
    out << "#textureQuality = 4\n";
    out << "ignoreMissingGlobalShapes = true\n";
    out << "snapableOnlyRot = false\n";
    out << "#AASamples = 16\n";
    out << "#mapImageResolution = 2048\n";
    out << "#cameraStickToTerrain = true\n";
    out << "#mouseSpeed = 0.1\n";
    out << "#mainWindowLayout = W\n";
    out << "#ceindowLayout = CU1\n";
    out << "#useQuadTree = false\n";
    out << "#fogColor = #D0D0FF\n";
    out << "#fogDensity = 0.5\n";
    out << "#editorFpsHudEnabled = false\n";
    out << "#defaultElevationBox = 0\n";
    out << "#defaultMoveStep = 0.25\n";
    out.flush();
    file.close();
}

void Game::DownloadAppData(QString path){
    if (!downloadResourceDirectory("./appdata",Game::AppDataVersion) || !QDir(path).exists())
        qWarning() << "Appdata archive did not provide" << path;
}
