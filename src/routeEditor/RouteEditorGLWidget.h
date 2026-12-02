/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors. 
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later. 
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef GLWIDGET_H
#define GLWIDGET_H

#include <functional>
#include <QVector3D>
#include <QWidget>
#include <tsre/renderer/RenderSurface.h>
#include <tsre/renderer/Renderer.h>
#include <tsre/world/SkySatellites.h>
#include <vector>
#include <array>
#include <chrono>
#include <future>
#include <QOpenGLFunctions>
//#include <QOpenGLFunctions_3_2_Core>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLBuffer>
#include <QMatrix4x4>
#include <QBasicTimer>
#include <QElapsedTimer>
#include <tsre/camera/CameraFree.h>
#include <tsre/camera/CameraConsist.h>
#include <tsre/camera/DisplayFocus.h>
#include <tsre/world/objects/WorldObj.h>
#include <tsre/world/objects/GroupObj.h>
#include <tsre/ogl/Pointer3d.h>
#include <tsre/world/Ref.h>
#include <unordered_map>
#include <memory>
#include "tools/ToolContext.h"
#include <tsre/map/MapLayers.h>
#include <tsre/map/MapPalette.h>
#include <tsre/sound/SoundSource.h>

class Tile;
class Eng;
class Consist;
class OglObj;
class GLUU;
class Route;
class Brush;
class PreciseTileCoordinate;
class Coords;
class ImageryWindow;
class ShapeLib;
class EngLib;
class QOpenGLFunctions_3_3_Core;
class QAction;
class KeyTaker;
class GuiGlCompass;
class DynTrackObj;
class RulerObj;
class TelepoleObj;
class Renderer;
class EnvironmentMap;
class PlanarReflection;
class RenderQueue;
class ToolRegistry;
class CameraMap;
class TrackMapLayer;
class TrackItemMapLayer;
class ActivityMapLayer;
class MapSelection;
class TerrainMapLayer;
class MapOverlayFade;
class OsmMapLayer;
class ImageryMapLayer;
class WeatherMapLayer;
class FogMapLayer;
#include <tsre/environment/FogFloor.h>
#include <tsre/environment/TerrainShade.h>
#include <tsre/environment/WeatherFog.h>
#include <tsre/world/FogFloorSampler.h>
#include <tsre/environment/WeatherImport.h>
#include <tsre/environment/WeatherGenerator.h>
class Weather;
class MapMeasureLayer;
class MapScaleBar;
class QLabel;
class MapLabelLayer;
class MapLabelAtlas;
struct MapLabel;
class Coords;

QT_FORWARD_DECLARE_CLASS(QOpenGLShaderProgram)

namespace Ui {
class DisplayDocument;
class Hud;
class LocoControls;
class Screen;
}
namespace Characters {
class Character;
}

class RouteEditorGLWidget : public QWidget, public RenderSurfaceClient,
        protected QOpenGLFunctions, private ToolContext
{
    Q_OBJECT

public:
    // What the view is for (task explore 01): the editor's, or explore
    // mode's, which edits nothing: no tools, no pointer, no selection by a
    // click, no right-click menus, its map with fewer layers, a frame (the
    // UI over black) drawn without a route. The cab's controls still work.
    enum class Role { Editor, Explore };
    RouteEditorGLWidget(QWidget *parent = 0, Role role = Role::Editor);
    ~RouteEditorGLWidget();
    bool exploring() const { return viewRole == Role::Explore; }
    // The editing tool chosen (empty: none) and the map's layers (checks).
    const QString &chosenTool() const { return toolEnabled; }
    const MapLayers &shownMapLayers() const { return mapLayers; }
    // Called each frame with the view's UI screen before its documents are
    // updated and drawn (explore mode's menus, task explore 01).
    void setUiFrame(std::function<void(Ui::Screen &)> frame) { uiFrame = std::move(frame); }

    QSize minimumSizeHint() const Q_DECL_OVERRIDE;
    QSize sizeHint() const Q_DECL_OVERRIDE;
    
    bool initRoute();
    // Task editor 10: the loaded route left. The view stops (no ticks,
    // drawing or input) until the next route is in; what it keeps of the
    // route is dropped (RouteSwitch::leave does the rest).
    void leaveRoute();
    // The next route (Game::route) loaded and shown: at the camera's place
    // for the same route (keepCamera), at its start for another. false when
    // it did not load (a client's loads on; initRoute2 ends it).
    bool enterRoute(bool keepCamera);
    // Explore mode (task explore 02): Game::route loaded for a run, the
    // first time with the view's libraries (initRoute), after a run left
    // with the route switch's entering (`sameRoute`: the one left, read
    // again). False when it did not load.
    bool exploreEnterRoute(bool sameRoute);
    // A run's route left (the route switch: the simulation stopped) and no
    // route shown: the UI over black, as before the first run. Called while
    // a frame is painted (a run failing in its per-frame step, the UI's
    // frame hook), it leaves right after that frame: the rest of the frame
    // still uses the route (it crashed reading the null route, 2026-11-25).
    void exploreLeaveRoute();
    // Explore mode's walking runs (task explore 04): the run's character at
    // the place nearest `at` (the editor's tile and the place in it;
    // Character::placeNear), facing `yaw` (the camera's way), the camera at
    // its eyes and the pointer captured. False with no run or no place.
    bool exploreWalkFrom(const int *tile, const float *at, float yaw);
    // The pointer captured again for the walking character (Resume).
    void exploreResumeWalking();
    // The view's shapes as the route's (a collision read outside its
    // paint).
    void exploreUseShapes() const;
    // Explore mode's wait (task explore 06): T while walking (the view's
    // keys, not at a driver's place) calls `handler`; true when it opened
    // the dialog (the pointer let go).
    void setExploreWaitKey(std::function<bool()> handler) { exploreWaitKey = std::move(handler); }
    // Explore mode's track monitor (task explore 07): F4 (Shift+F4: `shift`
    // true) calls `handler`; true when it took the key (a train driven).
    void setExploreMonitorKey(std::function<bool(bool shift)> handler) { exploreMonitorKey = std::move(handler); }
    // The player's walking character, null when none walks or it sits at a
    // driver's place.
    Characters::Character *exploreWalker() const;
    // The world not drawn, the UI alone over black (a wait skipped).
    void setExploreWorldHidden(bool hidden);
    bool exploreWorldHidden() const { return worldHidden; }
    // What the camera rides (a train's consist), null for none; whether a
    // route is shown.
    GameObj *riddenObject() const;
    bool showsRoute() const;
    bool changingRoute() const { return routeChanging; }
    void cameraInit();

    void getUnsavedInfo(QVector<QString> &items);

    // The camera as a core.startup.camera value.
    QString cameraSetting() const;
    bool hasCamera() const { return camera != NULL; }
    // A client's start tile terrain comes from the server after the camera
    // is placed: it is put 20 m above it when it arrives, as a local load
    // does, unless the camera was moved first (task server 01, B1).
    void settleStartHeight();
    bool startHeightPending = false;
    int startHeightTile[2] = {0, 0};
    float startHeightPos[3] = {0, 0, 0};
    // Renderer parity harness hooks (and the startup camera).
    void setDiagnosticView(int tileX, int tileZ, float x, float y, float z,
                           float rotX, float rotY);
    void diagnosticView(int &tileX, int &tileZ, float *pos,
                        float &rotX, float &rotY) const;
    // Captures: runs a terrainOverlayTool action ("osm", "show", ...) at the
    // view's centre, as a click with that action would.
    bool runDiagnosticOverlayAction(const QString &action);
    // Captures: runs a path tool menu entry ("start", "end", "other",
    // "reverse", "removeReverse", "removeWait", "repair") on the selected
    // path at the map view's centre moved by dx, dz metres, and logs the
    // menu.
    bool runDiagnosticPathAction(const QString &action, float dx, float dz);
    // Captures: a Measure Distance line, or none (null ends).
    void setDiagnosticMapMeasurement(const MapGroundPoint *from, const MapGroundPoint *to);
    // Map mode centred on a ground point, at a scale, with a compass
    // bearing (degrees, 0: north) at the top of the screen.
    void setDiagnosticMapView(int tileX, int tileZ, float x, float z,
                              float metresPerPixel, float bearingDegrees);
    // Selects an activity and a path by file name, as the activity tools
    // do; empty names leave them as they are.
    void setDiagnosticActivity(const QString &activity, const QString &path);
    // The camera by a simulated train (task simulation 01): behind it and
    // above, looking at it, or on the map centred on it; false when the
    // train is not on the track.
    bool viewTrain(int train);
    // The camera riding a simulated train's consist (Follow; keys 1 to 3):
    // in its leading 3D cab, where it has one, else at its leading cab's
    // window (the consist camera's own place), ahead of its front looking
    // back at it, or behind its back, as it runs; false when the train is
    // not on the track.
    enum class RideView { Cab, Front, Back };
    // `cabPlace`: the cab's place (Cab), round its places (followViewKey).
    bool rideTrain(int train, RideView view, int cabPlace = 0);
    // The camera turned to look that way (degrees, as core.startup.camera
    // gives them: the yaw and pitch it shows), whatever it rides: a cab's
    // view looking at its ceiling (the harness, task renderer 46 C).
    void diagnosticLook(float yaw, float pitch);
    // Riding a simulated train's vehicle (as its consist lists them) from
    // `eye` looking at `at`, both in that vehicle's frame (its front at the
    // origin, ahead -z, x to its right); captures' close views.
    bool rideTrainVehicle(int train, int vehicle, const float *eye, const float *at);
    // A consist about to be ridden otherwise (its properties' camera, Play)
    // in its first vehicle's 3D cab, where it has one.
    void rideCab3D(GameObj *obj);
    // The current activity's AI trains shown: "all", an AI train's place in
    // its traffic (the one chosen), or both ("all,3").
    void setDiagnosticAITrains(const QString &trains);
    // The editor's tools, for the tool panels to know which work in a view
    // mode.
    const ToolRegistry *toolRegistry() const { return tools.get(); }
    // Renders one selection pass and reads the IDs at device-pixel points
    // without applying a selection.
    QVector<quint32> probeSelectionIds(const QVector<QPoint> &devicePoints);
    // What a debug id the last selection pass gave was (TSRE_SELECT_DEBUG,
    // Renderer::selectionDebugInfo); empty for other ids.
    QString selectionDebugInfo(quint32 id) const;
    // A picked world object's file and, for a track object, where its
    // procedural profile came from (tracks task 17); empty for other ids.
    QString selectionObjectInfo(quint32 id) const;
    // Renders a frame with the mouse at a device-pixel point and returns
    // the 3D pointer position read from the depth there.
    QVector3D probePointer(const QPoint &devicePoint);
    // Stops simulation updates (traffic, animation, the clock) so separate
    // processes render the same scene. Content loading continues.
    void setSimulationPaused(bool paused);
    Route *currentRoute() const override { return route; }
    // The view mode (task editor 04): the 3D scene, or the map from straight
    // above. Switching moves to the pointer's place in the other mode; tools
    // the new mode does not support are put aside until the mode returns.
    void setViewMode(ViewMode mode);
    // Shows or hides a layer of the map mode (the Map menu).
    void setMapLayerVisible(MapLayer layer, bool visible);
    // Within Track Objects and Activity, one kind drawn or not (the Map
    // menu's Track Objects and Activity Objects).
    void setMapTrackObjectKind(int kind, bool visible);
    void setMapActivityKind(MapActivityKind kind, bool visible);
    // Before Map > OSM Data is switched on: checks the OSM directory and the route's
    // geographic reference (telling the user what is missing) and offers to convert the
    // downloads covering the view. False when the layer cannot be shown.
    bool prepareOsmLayer();
    // Before Map > Imagery is switched on: checks the route's geographic reference and
    // the imagery catalogue's world source. False when the layer cannot be shown.
    bool prepareImageryLayer();
    // A map layer is still building on a worker thread (captures wait for it).
    bool mapLayersBusy() const;

    // The editor's environment (task environment 01): the env file whose
    // weather the map and the Environment panel (F5) show; editor.env at
    // first.
    struct EnvironmentSlot {
        QString name;       // SpringClear ...
        QString file;
    };
    // The TRK's season and weather slots with their env files.
    QVector<EnvironmentSlot> environmentSlots() const;
    // The env files in the route's ENVFILES.
    QStringList environmentFiles() const;
    QString environmentFile() const { return currentEnvironmentFile; }
    QString environmentSlot() const { return currentEnvironmentSlot; }
    // Reads another env file as the editor's environment (its water and
    // weather); slot: the TRK slot chosen, if any.
    bool chooseEnvironment(const QString &file, const QString &slot, QString *error);
    // The weather of a preset, or with an empty name the env file's own.
    void setWeatherPreset(const QString &preset, quint32 seed);
    // Writes the env file with the weather as its block.
    bool saveEnvironment(QString *error);
    bool environmentModified() const { return weatherModified; }
    const Weather *currentWeather() const;
    // The weather's hours at the editor's date and time.
    double weatherHours() const;
    // Captures: a preset weather and its hours (NaN: the editor's time).
    void setDiagnosticWeather(const QString &preset, quint32 seed, double hours);
    // The track database's extent (MSTS world metres); false without track.
    bool routeArea(double &west, double &north, double &east, double &south) const;
    // The camera's place (MSTS world metres).
    void cameraWorldPosition(double &east, double &north) const;
    // The weather's fog at the camera now (task renderer 33), with the sun
    // at the camera's place.
    WeatherFog::State weatherFog() const;
    // A weather from historical data (task environment 01, step 3) for the
    // request's area, set as the editor's weather (unsaved, as a preset).
    // A route-scale weather from a scenario (a front over the route), in
    // place of the environment's, not saved.
    bool generateWeather(const WeatherGenerator::Settings &settings);
    // The weather's hour for captures (NaN: the editor's time).
    void setDiagnosticWeatherTime(double hours) { diagnosticWeatherHours = hours; }
    bool importWeather(const WeatherImport::Request &request, QString *error,
                       const std::function<bool()> &cancelled = {});

    // The render surface does the drawing; these forward to it so the view
    // code reads as before.
    void update();
    void makeCurrent();
    void doneCurrent();
    QImage grabFramebuffer();
    bool isValid() const { return surface->isValid(); }
    QString graphicsInfo() { return surface->graphicsInfo(); }
    unsigned int defaultFramebufferObject() const;

public slots:
    // Received data replaced an object, a tile's objects, or all of them (a
    // refresh): a selection holding an old one is dropped (task server 02).
    void dropObject(GameObj *old);
    void dropTile(int x, int z);
    void dropAll();
    void cleanup();
    void toggleViewMode();
    void enableTool(QString name);
    void setPaintBrush(Brush* brush);
    void jumpTo(PreciseTileCoordinate*);
    void jumpTo(float *posT, float *pos);
    void jumpTo(int X, int Z, float x, float y, float z);
    
    void msg(QString text);
    void msg(QString name, bool val);
    void msg(QString name, int val);
    void msg(QString name, float val);
    void msg(QString name, QString val);
    
    void editCopy();
    void editPaste();
    void editSelect();
    void editFind1x1();
    void editFind3x3();
    void editFind(int radius = 0);
    void editUndo();
    void showTrkEditr();
    void showContextMenu(const QPoint & point);
    void createNewTiles(QMap<int, QPair<int, int>*> list);
    void createNewLoTiles(QMap<int, QPair<int, int>*> list);
    void objectSelected(GameObj* obj);
    void objectSelected(QVector<GameObj*> obj);
    
    void selectToolresetMoveStep();
    void selectToolresetRot();
    void reloadRefFile();
    void reloadTrackProfiles();
    void refreshMarkerList();
    void setCameraObject(GameObj* obj);
    // A walking player's character (task characters 02): the run's
    // character taken again where it stands (left by Fly), else one from the
    // nearest place it may stand to the camera; the camera at its eyes and
    // the pointer captured. While walking, back to the free camera (Fly):
    // the character left standing, the camera behind it.
    void walk();
    // The run's character from the nearest place it may stand to the camera
    // (made when none; step 5: Walk here), walking.
    void walkHere();
    // Captures (task characters 02): Walk here (with `back`: Walk, the run's
    // character where it stands), `keys` held (W, A, S, D, Shift, Ctrl,
    // Space, C by name) for `seconds` in steps of 1/30 s, first or third
    // person, then the characters held as they are for the capture. False
    // when it could not walk.
    bool diagnosticWalk(const QStringList &keys, double seconds, bool third, bool back = false);
    // Captures (task characters 03): the nearest usable thing of a kind
    // ("board", "off", "sit", "drive", "cabout", "cabin"; "stand": up from
    // its seat; "standcab": up from the driver's place) used, then `seconds` more in steps of 1/30 s; false
    // when none was near.
    bool diagnosticUse(const QString &kind, double seconds);
    // Walking ended, the character left standing; with `flyBack`, the
    // camera behind it (Fly), else where it is.
    void diagnosticEndWalk(bool flyBack = false) { endWalking(flyBack); }
    // The camera off the object it rides, where it is (Follow ends).
    void releaseCameraObject();
    void setMoveStep(float val);
    void setTerrainToObj();
    void adjustObjPositionToTerrainMenu();
    void adjustObjRotationToTerrainMenu();
    void pickObjForPlacement();
    void pickObjRotForPlacement();
    void pickObjRotElevForPlacement();
    
    void initRoute2();
    
signals:
    // Walking began or ended (task characters 02).
    void walkingChanged();
    void showWindow();
    void routeLoaded(Route * a);
    void itemSelected(Ref::RefItem* pointer);
    void naviInfo(int all, int hidden);
    // Sun and moon at the camera (true bearing); NaN where unknown (no
    // moon, or no sun bearing, without time of day).
    void environmentInfo(float sunElevation, float sunAzimuth, float moonElevation, float moonFraction);
    // Another env file or weather (task environment 01).
    void weatherChanged();
    void posInfo(PreciseTileCoordinate* pos);
    void pointerInfo(float* pos);
    void setToolbox(QString name);
    void setBrushTextureId(int val);
    void terrainMaterialPicked();
    void showProperties(GameObj* obj);
    void updateProperties(GameObj* obj);
    void flexData(int x, int z, float* p);
    void mkrList(QMap<QString, Coords*> list);
    void refreshObjLists();
    
    void sendMsg(QString name);
    void sendMsg(QString name, bool val);
    void sendMsg(QString name, int val);
    void sendMsg(QString name, float val);
    void sendMsg(QString name, QString val);
    // An activity's train chosen by clicking its consist: 0 the player's,
    // an AI train's place in the activity's traffic + 1.
    void activityTrainSelected(int shownId);

protected:
    bool eventFilter(QObject *object, QEvent *event);
    // While a ridden object takes the keys: the window's shortcuts give way
    // to it, and Tab is a key, not a move of the focus.
    bool event(QEvent *event) Q_DECL_OVERRIDE;
    void surfaceInitialize() override;
    void updateSound(float seconds);
    // How the camera hears the consist it rides (play mode): from outside
    // (it sits outside the train), or Cab for the lead engine's cab sounds.
    SoundView playSoundView = SoundView::External;
    void surfacePaint() override;
    bool logsFrames() const override { return true; }
    void surfaceFrameShown() override;
    void surfaceRelease() override;
    void renderShadowMaps();
    // Renders the scheduled environment map faces from the camera position.
    void renderEnvironmentMap();
    // The environment cube's view limits: its faces' and, for now, the
    // cameras' and mirrors' views' (renderer task 53).
    static Renderer::ViewLimits environmentLimits();
    // Draws the mirrored scene for shaded water; false when none is needed.
    bool renderWaterReflection();
    // Draws the water pass, counting its samples when the reflection needs
    // to know whether water was on screen (Renderer::measuredSamples).
    void renderWaterPass(bool measure);
    void computeShadowMatrices();
    // Each map's centre this frame and the view's direction on the ground
    // (computeShadowMatrices); not snapped with the sun straight overhead.
    float shadowCentres[3][3] = {};
    float shadowForward[2] = {0.0f, 1.0f};
    bool shadowSnapped = false;
    // The cab's sun shadow map (cabShadows()): on while the camera rides a
    // 3D cab, fading in from when it started; or a car's (task renderer 49),
    // while the camera is in one with the walking character: what it is for
    // (none, the cab, a car), fading in again when that changes.
    const void *cabShadowFor = nullptr;
    QElapsedTimer cabShadowSince;
    // The cab's or car's map holding the train alone, cached (task renderer
    // 50, computeShadowMatrices): what it was drawn for, its clip space from
    // the vehicle's frame, and the cab's centre in it; drawn this frame when
    // trainShadowRedraw; the train's cars (Eng::viewerTrain).
    struct TrainShadowCache {
        const void *vehicle = nullptr;
        bool car = false;
        int width = 0;
        int height = 0;
        quint64 content = 0;
        float sunLocal[3] = {0.0f, 0.0f, 0.0f};
        float local[16] = {};
        float centreLocal[3] = {0.0f, 0.0f, 0.0f};
        bool centred = false;
        bool valid = false;
    };
    TrainShadowCache trainShadowCache;
    bool trainShadowRedraw = false;
    std::vector<const void *> trainShadowCars;
    // Cached static shadow casters (task renderer 37): each map's cache and
    // what it was drawn for.
    struct ShadowCache {
        bool valid = false;
        float matrix[16] = {};
        float centre[3] = {};
        float forward[2] = {};
        int tile[2] = {};
        float sun[3] = {};
        int size = 0;
        quint64 signature = 0;
        unsigned uploads = 0;
        unsigned shapes = 0;
        // Some casters were skipped, their mesh or texture still coming.
        bool incomplete = false;
        qint64 drawnAt = 0;
    } shadowCaches[3];
    // Time of day (Game::timeOfDayEnabled): puts the sun where it stands over
    // the camera and lights the scene for it; off, restores the fixed light.
    void applyTimeOfDay();
    // The physical sky (task 28): the renderer's sky and the fog colour.
    void applySky();
    bool physicalSkyApplied = false;
    // The clouds (task 28): the weather around the camera for the renderer.
    void applyClouds();
    // The sky enclosure map (task 27), after the shadow maps.
    void renderSkyEnclosure();
    // The main view's motion since last frame (task renderer 38), before the
    // gather: last frame's view in this frame's space, the reference the
    // camera holds still in (the object it rides, else the world), moving
    // objects' last-frame matrices shifted with the tile.
    void updateViewMotion();
    struct MotionHistory {
        bool valid = false;
        float view[16];
        float tile[2] = {0.0f, 0.0f};
        float position[3] = {0.0f, 0.0f, 0.0f};
        float fov = 0.0f;
        bool riding = false;
        float placement[8];
        const void *object = nullptr;
    } motionHistory;
    QElapsedTimer motionClock;
public:
    // The time between frames motion blur takes (s; captures: their step);
    // 0 the clock's.
    float motionFrameSeconds = 0.0f;
    // A capture's view tick without a paint (task renderer 38): the
    // simulation's latest frame taken, the camera following its train.
    void diagnosticTick();
    // A capture's camera moved (m) and turned (radians; riding, the head)
    // between two frames (task renderer 38).
    void diagnosticCameraStep(const float move[3], float yaw, float pitch);
protected:
    // Where the sky enclosure map was last drawn from (snapped), and the
    // frames since: it is kept while the camera stays in its cell.
    float enclosureEye[3] = {0.0f, 0.0f, 0.0f};
    int enclosureAge = -1;
    float farEnclosureEye[3] = {0.0f, 0.0f, 0.0f};
    int farEnclosureAge = -1;
    // The objects and shapes the near and far maps were drawn with (the
    // queue's scene signature, shapes loaded): an object moved, edited,
    // added or deleted draws them again (task 37).
    quint64 enclosureScene = 0;
    quint64 farEnclosureScene = 0;
    Renderer::Clouds cloudState;
    quint64 weatherRevision = 0;
    quint64 cloudWeatherRevision = ~0ull;
    double cloudHours = std::nan("");
    // The keyframes' blend the clouds' weather was sampled at.
    int cloudBlendA = -1;
    int cloudBlendB = -1;
    double cloudBlendWeight = 0.0;
    // The share of the sky the clouds cover around the camera (0-1), and
    // whether the overcast light changed the frame's colours.
    float cloudOvercast = 0.0f;
    bool overcastApplied = false;
    struct TimeOfDayState {
        bool saved = false;
        bool applied = false;
        // The fixed light, restored when time of day is switched off.
        float sunDirection[3];
        float sky[4], fog[4], diffuse[4], ambient[4];
        // Latitude and longitude of the camera's tile.
        int tileX = 0, tileZ = 0;
        bool located = false;
        double latitude = 50.0, longitude = 0.0;
        // True bearing (degrees clockwise from north) of the world's -z axis:
        // the projection's grid north turns away from true north.
        double gridNorth = 0.0;
    } timeOfDay;
    // Direction towards the shadow-casting sun, and whether it casts shadows.
    float shadowSunDirection[3] = {-1.0f, 1.5f, 1.0f};
    bool sunCastsShadows = true;
    // The sun and the moon on the sky (task editor 05).
    SkySatellites skySatellites;
    SkySatellites::State skyState;
    // The moon's light of this frame (display units; 0 without moonlight),
    // for the sky (task 31).
    float moonLight[3] = {0.0f, 0.0f, 0.0f};
    // Sky or fog settings changed; applyTimeOfDay takes them.
    bool environmentChanged = false;
    float reportedEnvironment[4] = {-1000.0f, -1000.0f, -1000.0f, -1000.0f};
    void reportEnvironment(float sunElevation, float sunAzimuth, float moonElevation, float moonFraction);
    // The view's tick (timerEvent): started at the frame-rate limit
    // (core.system.fpsLimit), timed again at each tick.
    void startViewTick();
    void nextViewTick();
    void handleSelection();
    void applySelection(quint32 selectionId, int cameraTileX, int cameraTileZ);
    void surfaceResize(int width, int height) override;
    void paintEvent(QPaintEvent *event) Q_DECL_OVERRIDE;
    void mousePressEvent(QMouseEvent *event) Q_DECL_OVERRIDE;
    void mouseReleaseEvent(QMouseEvent* event) Q_DECL_OVERRIDE;
    void mouseMoveEvent(QMouseEvent *event) Q_DECL_OVERRIDE;
    void wheelEvent(QWheelEvent *event) Q_DECL_OVERRIDE;
    void keyPressEvent(QKeyEvent * event) Q_DECL_OVERRIDE;
    // The camera, and what takes the keys, let go of the keys they hold.
    void focusOutEvent(QFocusEvent *event) Q_DECL_OVERRIDE;
    void keyReleaseEvent(QKeyEvent * event) Q_DECL_OVERRIDE;
    void timerEvent(QTimerEvent *event) Q_DECL_OVERRIDE;
    void pushRenderPointer(RenderQueue &queue);
    void updatePointerPosition();
    void readPointerPosition();
    void applyPointerToLiveTools();
    float pointerDisplayY() const;
private:
    // ToolContext: what the tools reach (tools/ToolContext.h).
    QWidget *view() override { return this; }
    ViewMode viewMode() const override { return currentViewMode; }
    int tileX() const override;
    int tileZ() const override;
    float *pointer() override { return aktPointerPos; }
    float cameraHeading() const override;
    Brush *brush() override { return defaultPaintBrush; }
    GameObj *selected() const override { return selectedObj; }
    void select(GameObj *object) override { setSelectedObj(object); }
    void setLastSelected(GameObj *object) override { lastSelectedObj = object; }
    void requestSelectionPass() override { selection = true; }
    bool pointerOnTrack(int &tileX, int &tileZ, float *position) override;
    bool prepareTerrainEdit(bool procedural) override;
    bool prepareTerrainTile() override;
    ObjectEdit objectEdit() const override;
    void setObjectEdit(ObjectEdit edit) override;
    bool pointerSticksToTerrain() const override { return stickPointerToTerrain; }
    void setPointerSticksToTerrain(bool terrainOnly) override { stickPointerToTerrain = terrainOnly; }
    bool shiftDown() const override { return keyShiftEnabled; }
    bool controlDown() const override { return keyControlEnabled; }
    float keyMoveStep() const override { return moveStep; }
    void resetKeyMoveStep() override { selectToolresetMoveStep(); }
    float *placementRotation() override { return placeRot; }
    float placementElevation() const override { return placeElev; }
    bool autoAddToTrackDb() const override { return autoAddToTDB; }
    void resetPlacementRotation() override { selectToolresetRot(); }
    void rememberPlacement() override;
    void terrainToSelected() override { setTerrainToObj(); }
    void selectedPositionToTerrain() override { adjustObjPositionToTerrainMenu(); }
    void selectedRotationToTerrain() override { adjustObjRotationToTerrainMenu(); }
    void pickPlacementFromSelected() override { pickObjForPlacement(); }
    void pickPlacementRotation() override { pickObjRotForPlacement(); }
    void pickPlacementRotationAndElevation() override { pickObjRotElevForPlacement(); }
    bool placeContinuousFlex(float *rotation) override;
    bool placeContinuousRulerPoint(const float *rotation) override;
    void startTelepole(TelepoleObj *telepole) override { beginLiveTelepole(telepole); }
    void activateTool(const QString &id) override { enableTool(id); }
    void setMapMeasurement(const MapGroundPoint &from, const MapGroundPoint &to) override;
    void clearMapMeasurement() override;
    void message(const QString &name) override { emit sendMsg(name); }
    void message(const QString &name, const QString &value) override { emit sendMsg(name, value); }
    void sendFlexData() override;
    void reportTextureId(int textureId) override { emit setBrushTextureId(textureId); }
    void reportMaterialPicked() override { emit terrainMaterialPicked(); }
    void terrainChanged() override;
    void openImageryWindow(Terrain *terrain) override;
    // The active tool's object; null for no tool or a name without one.
    EditorTool *activeTool() const;
    // Draws the map mode's frame.
    void paintMap();
    // The map's selection pass: the layers' selectable shapes with 3D's IDs,
    // read and applied as in 3D.
    void paintMapSelection(int width, int height);
    // The pointer in map mode: the ground under the mouse, on the map
    // plane (height 0; the map loads no terrain).
    void updateMapPointer();

    bool startLiveFlex(bool reuseUndoState = false, bool deleteOnCancel = false,
            bool initialDirectionFromMouse = false);
    bool updateLiveFlex(int pointerTileX, int pointerTileZ,
            const float *pointerPosition, bool force = false);
    void finishLiveFlex(bool accept, bool keepContinuousTool = false);
    bool placeContinuousFlexTrack(int tileX, int tileZ, float *position,
            float *quaternion, bool initialMousePlacement = false);
    DynTrackObj* placeRawDynTrack(int tileX, int tileZ, float *position, float *quaternion);
    bool createLiveFlexCompanions();
    QString continuousFlexProfileForRole(const QString &role = QString()) const;
    void applyContinuousFlexProfiles();
    void discardLiveFlexCompanions();
    bool updateLiveFlexCompanions(const float *mainSections);
    float effectiveContinuousFlexMinimumRadius() const;
    bool placeContinuousRuler(int tileX, int tileZ,
            const float *position, const float *quaternion);
    bool updateLiveRuler(int pointerTileX, int pointerTileZ,
            const float *pointerPosition, bool force = false);
    bool acceptLiveRulerPoint();
    void finishLiveRuler(bool keepContinuousTool = false);
    bool beginLiveTelepole(TelepoleObj *telepole);
    bool updateLiveTelepole(int pointerTileX, int pointerTileZ,
            const float *pointerPosition, bool force = false);
    void finishLiveTelepole(bool accept);
    static void quantizeContinuousPoint(int &tileX, int &tileZ,
            float *position, float step);
    void paintScene();
    bool canRenderFrame() const;
    void drawEditorFpsHud();
    void setupVertexAttribs();
    bool routeChanging = false;
    // A frame being painted (surfacePaint), and how many routes were entered
    // (exploreEnterRoute): a leave asked for during a frame happens after
    // it, unless another route was entered meanwhile.
    bool painting = false;
    quint64 routeEnters = 0;
    // A route was loaded before: the start options (core.startup.camera,
    // the start tile) were its, not the next one's.
    bool routeEntered = false;
    bool keepCameraOnEnter = false;
    // The camera was kept when the route was left (it had loaded).
    bool cameraKept = false;
    int keptCameraTile[2] = {0, 0};
    float keptCameraPos[3] = {0, 0, 0};
    float keptCameraRot[2] = {0, 0};
    void setSelectedObj(GameObj* o);
    void dropSelected(const std::function<bool(GameObj*)> &isOld);
    void abandonLiveEdits();
    QBasicTimer timer;
    // With a frame-rate limit: the tick's period and when the next one is
    // due (ns on viewTickPace); 0 without a limit.
    qint64 viewTickPeriodNs = 0;
    qint64 nextViewTickNs = 0;
    QElapsedTimer viewTickPace;
    // The idle time the last frame left for uploads (ns): before the next
    // tick and after the GPU's frame, less a margin; the least worth using;
    // frames left out after an idle phase ran past its tick (task renderer
    // 43).
    qint64 idleNs = 0;
    int idlePause = 0;
    static constexpr qint64 IdleMarginNs = 2000000;
    static constexpr qint64 MinIdleNs = 4000000;
    static constexpr int IdlePauseFrames = 10;
    unsigned long long int lastTime;
    unsigned long long int timeNow;
    bool m_core;
    int m_xRot;
    int m_yRot;
    int m_zRot;
    int fps;
    int fpsDisplay = 0;
    // GPU time of a recent frame where the renderer measures it, else < 0.
    float gpuMsDisplay = -1.0f;
    double fpsDisplayAccumMs = 0.0;
    int fpsDisplayAccumFrames = 0;
    unsigned long long int fpsDisplayLastUpdate = 0;
    // The frame time the camera moves by: smoothed, at most 250 ms.
    double cameraFrameMs = 0.0;
    QPointF m_lastPos;
    Eng* eng;
    Tile* tile;
    Route* route = NULL;
    GLUU* gluu;
    QOpenGLFunctions_3_3_Core* funcs = 0;
    unsigned int fbo[3];
    // Height of the renderer's selection target while a selection pass
    // draws, 0 otherwise.
    int selectionTargetHeight = 0;
    bool m_transparent;
    Camera* camera = NULL;
    CameraFree* cameraFree = NULL;
    CameraConsist* cameraObj = NULL;
    bool selection = false;
    float mousex, mousey;
    QVector<QPoint> selectionProbePoints;
    bool simulationPaused = false;
    // Follow (task simulation 01): the train the camera follows, how it
    // rides it in 3D (keys 1 to 3: cab, front, back), and where the train
    // was last frame for the map (tile and place in the camera's space).
    int followedTrain = -1;
    // The frame log's diagnostics of train motion: the view's ticks, the
    // wall time between the last two (ms), and the train it watches
    // (TSRE_WATCH_TRAIN, else the one followed, else the nearest moving).
    QElapsedTimer viewTickClock;
    unsigned long long viewTicks = 0;
    double viewTickMs = 0.0;
    int frameLogTrain = -1;
    void logSimulationFrame();
    RideView followedView = RideView::Cab;
    // The place in the cab 1 rides (rideTrain): a 3D cab's viewpoints, then
    // the window's eye.
    int followedCabPlace = 0;
    bool followedKnown = false;
    int followedTile[2] = {0, 0};
    float followedPlace[3] = {0, 0, 0};
    void followTrain();
    // 1 to 3 while following: the ride's view; whether it was one.
    bool followViewKey(QKeyEvent *event);
    // The free camera off a simulated train's consist it rides.
    void stopRiding();
    // What takes the view's keys (task driving 07): the 3D camera's ridden
    // object's taker, or NULL. A taker no longer ridden lets go of what it
    // holds; a new one gets the keyboard's focus for the view (Drive is
    // pressed in another window).
    KeyTaker *keysTaker();
    KeyTaker *keysHolder = NULL;
public:
    // Each interactive part of the ridden 3D cab where it is on the screen
    // (device pixels): "TYPE order kind at x y" (a test's map of the cab).
    QStringList cabControlsOnScreen();
private:
    // A 3D cab's control held by the mouse (task driving 08): the Eng whose
    // cab it is, the control (in its .cvf), whether it is dragged (a lever
    // or a switch of several states) along its part's path on the screen
    // (device pixels, a key frame each), the frame last sent.
    struct CabGrab {
        Eng *eng = nullptr;
        int control = -1;
        bool drag = false;
        std::vector<QPointF> path;
        std::vector<float> frames;
        int sent = -1;
        // The path's point the mouse was last nearest (task maszyna 04).
        size_t at = 0;
    };
    CabGrab cabGrab;
    Eng *cabEng();
    Eng *drivenCabEng();
    bool cabViewProjection(const Eng *eng, QMatrix4x4 &out);
    bool cabRay(const Eng *eng, const QPointF &pixel, float *origin, float *direction);
    // The ray through a pixel (device pixels from the top left) of a
    // view-projection: from the near plane, as long as to the far one.
    bool rayThrough(const QMatrix4x4 &viewProjection, const QPointF &pixel, float *origin, float *direction);
    // The ray through a pixel of the view as drawn (its zoom), in the view's
    // space: the route displays' squares' (task scripting 13).
    bool viewRay(const QPointF &pixel, float *origin, float *direction);
    bool cabPress(QMouseEvent *event);
    bool cabDrag(QMouseEvent *event);
    bool cabRelease(QMouseEvent *event);
    bool cabWheel(QWheelEvent *event);
    void cabLetGo();
    // The ridden cab's displays under the mouse (task scripting 07: touch):
    // the document of the nearest square at `pixel` and the point in its
    // pixels, unless a control stands more than 5 cm in front of it (a
    // control lying on the screen is passed over: the document gets every
    // touch on it); false for none. The document pressed (its touch kept
    // till released, where it was last), the one the mouse is over (told
    // when the mouse leaves it).
    bool cabDisplayAt(Eng *eng, const QPointF &pixel, std::shared_ptr<Ui::DisplayDocument> &document, QPointF &at);
    void cabDisplayHover(const QPointF &pixel);
    std::weak_ptr<Ui::DisplayDocument> cabTouched, cabHovered;
    bool cabTouching = false;
    QPointF cabTouchAt;
    // A control named as a display's key, pressed (task scripting 07): its
    // document and key, told when it is let go.
    std::weak_ptr<Ui::DisplayDocument> cabKeyed;
    QString cabKeyName;
    // The press was a display's key of its own (no control, task maszyna 08).
    bool cabKeyOnly = false;
    // The control named by the mouse resting on it (task driving 08): when
    // the mouse last moved over the view, where, whether the cab was asked
    // since; the name painted once into an atlas page, one quad by the
    // mouse in the UI pass.
    qint64 cabMouseMoved = 0;
    QPointF cabMouseAt;
    bool cabHoverAsked = true;
    bool cabLabelShown = false;
    QString cabLabelText;
    std::unique_ptr<MapLabelAtlas> cabLabelAtlas;
    std::unique_ptr<OglObj> cabLabel;
    // A text's quad in the UI pass's pixels (y up) from the label atlas,
    // its top left at (left, top) in the view's pixels (y down), kept in
    // the view; false when it cannot be made.
    bool labelQuad(OglObj &quad, const QString &text, float left, float top, bool centred = false);
    // Walking (task characters 03): the mark in the view's middle while
    // the pointer is captured, the label of what the character aims at
    // under it (cabLabel's quad).
    std::unique_ptr<OglObj> useMark;
    bool useMarkShown = false;
    QString useLabelText;
    void useHover();
    // A closer look at a display (task scripting 10): E on a display (the
    // ridden cab's under the mouse, a square in the world the walking
    // character aims at within LookReach) takes the camera in front of it;
    // E held takes it out gradually, Esc back. What it looks at (its
    // document; the cab's Eng, or walking), the display the walking aim
    // meets now (its face in the view's space). E: when it went down (ms, 0
    // up; a tap is let go sooner than TapMs, 500 at the driver's place
    // where held it stands the character up), the cab's clickable control
    // it presses (-1 none) and its Eng.
    static constexpr float LookReach = 10.0f;
    static constexpr qint64 TapMs = 250;
    DisplayFocus displayFocus;
    std::weak_ptr<Ui::DisplayDocument> focusedDocument;
    Eng *focusEng = nullptr;
    bool focusWalking = false;
    std::weak_ptr<Ui::DisplayDocument> walkLookDocument;
    DisplayFocus::Face walkLookFace;
    bool walkLookLogged = false;
    qint64 useKeyDown = 0;
    int useKeyControl = -1;
    Eng *useKeyEng = nullptr;
    // E on a display's key of its own (no control): its document and key.
    std::weak_ptr<Ui::DisplayDocument> useKeyed;
    QString useKeyName;
    // The camera's view in its own space (getPos's), its field of view as
    // the main view's.
    DisplayFocus::View cameraView();
    // E pressed and let go (true: taken); the cab's display under the
    // mouse looked at (false for none); the camera taken to look from
    // `eye` along `forward` (the view's space) at `document`, the view
    // zoomed by `zoom`.
    bool useKeyPress(QKeyEvent *event);
    bool useKeyRelease();
    // E while at a display (task scripting 13): its press went to the
    // document looked at; its release still to go there.
    bool useKeyTyping = false;
    void releaseTypedKey();
    // In a cab, the mouse over a display other than `looked`.
    bool cabOtherDisplay(const std::shared_ptr<Ui::DisplayDocument> &looked);
    // The mouse while a walking player looks at a route display (task
    // scripting 13): its document's hover, press, release, wheel (the
    // cursor's ray met with its squares); true while the look takes the
    // mouse. The pointer was captured as the look began: captured again
    // as it ends. The document pressed, where; hovered.
    bool walkLookMouse(QEvent::Type type, const QPointF &pixel, float wheel = 0.0f);
    bool focusRecapture = false;
    bool walkTouching = false;
    bool walkHovering = false;
    QPointF walkTouchAt;
    bool focusCabDisplay(Eng *eng, const QPointF &pixel);
    bool focusOn(const float *eye, const float *forward, float zoom,
                 const std::shared_ptr<Ui::DisplayDocument> &document, Eng *eng, bool walking);
    // The view's zoom while looking at a small display (DisplayFocus::Pose),
    // 1 otherwise; the main view's vertical field of view with it (radians).
    float viewZoom = 1.0f;
    float viewFov() const;
    // Each frame after the camera's update: the way in or out (E held past
    // a tap), over once back or what it looked at is gone.
    void stepDisplayFocus(double seconds);
    // Over at once; `back` the camera at its head's place and look.
    void endDisplayFocus(bool back);
    // A key while looking at a display: its document's first; true when
    // taken (walking: every key, the character stands).
    bool focusedKey(QKeyEvent *event, bool pressed);
    // The cab (task characters 03 step 5): the character at the driver's
    // place of the driven train the camera rides (null none); its train
    // driven since it sat (a Leave stands it up); E held since (ms, 0 none);
    // a cab kept drawn while the character stands in it (train, vehicle,
    // viewpoint); the captured pointer's cursor while a cab lever is held.
    Characters::Character *cabDriver() const;
    bool cabDriverSeenDriving = false;
    qint64 cabStandHeld = 0;
    int keptCab[3] = {-1, -1, -1};
    QPointF cabVirtualCursor;
    void takeDrive(Characters::Character *character);
    void standFromDrive(Characters::Character *character);
    void keepStandingCab();
    // A walking player's character (task characters 02): the run's cast's
    // player (Characters::Cast), and whether the pointer is captured for its
    // look (Esc lets it go, a click takes it again).
    Characters::Character *walker() const;
    bool pointerCaptured = false;
    // core.explore.mouseSensitivity, the look's mouse speed, kept as
    // lampsByDay (the editor's other mouse moves use Game::mouseSpeed).
    float walkMouseSensitivity = 1.0f;
    // The look's pointer back to the view's middle; where it really landed,
    // in the screen's pixels (LookPointer), is what the next moves are read
    // against. lookOffsetLogged: the middle's error as Qt read it, logged
    // once a capture.
    void centrePointer();
    QPoint lookAnchor;
    bool lookAnchorKnown = false;
    bool lookOffsetLogged = false;
    // Without LookPointer (Linux for now; on Windows with
    // TSRE_LOOK_QT_POINTER=1, for testing): Qt's event positions, less
    // lookLanding, where the centred pointer reads against the middle in
    // view pixels. It is fixed while the window stays where it is; taken
    // from the event the capture's centring makes.
    bool lookQtOnly = false;
    bool lookLandingKnown = false;
    QPointF lookLanding;
    // Captures: the characters held as they are (no time passes for them).
    bool characterHeld = false;
    void stepCharacter(double seconds);
    // The camera rides it, its keys and the pointer the player's.
    void takeCharacter(Characters::Character *taken);
    // Walking ended, the character left where it stands; with `flyBack`
    // the camera behind it (Fly).
    void endWalking(bool flyBack = false);
    // The run's characters let go of (the run ended, the route left).
    void leaveCharacters();
    void capturePointer(bool on);
    void cabHover();
    void cabHoverOff();
    // Ctrl, Shift and Alt pressed or released: the move step and the
    // modifiers' flags the mouse tools read.
    void modifierKey(int key, bool down);
    // Tools that change the activity, refused while a simulation exists.
    static bool editsActivity(const QString &tool);
    // The first view, and the view after a camera jump, are shown with their
    // shapes loaded (loadWholeView()); after a jump the wait ends after
    // limitMs and the rest loads while the view is shown. The camera's
    // position in the last frame, in metres, tells a jump.
    bool wholeViewPending = true;
    double lastViewPosition[2] = {0.0, 0.0};
    void loadWholeView(const char *reason, qint64 limitMs);
    // The train the camera starts riding (task renderer 43), with its 3D
    // cab where it rides one, is shown loaded too (loadWholeRide()), its
    // shapes and texture files, without the jump's short wait: a cab is of
    // no use half drawn, and the train's large textures made later would
    // stall the first frames of the ride. What it rode last frame (compared,
    // never used), the cab's vehicle (-1: from outside), and whether its
    // load is still to come (the consist itself loading).
    const Consist *rideSeen = nullptr;
    int rideSeenCab = -1;
    bool rideLoadPending = false;
    static constexpr qint64 RideWaitMs = 10000;
    void loadWholeRide(Consist *consist, bool cab, qint64 limitMs);
    // From a whole view's start to the next frame: the time it was shown.
    QElapsedTimer wholeViewShown;
    // core.rendering.lampsByDay (0 dimmed, 1 full strength, 2 auto exposure),
    // kept from the settings as they change: frames read no settings.
    int lampsByDay = 0;
    // core.rendering.lampShadows (0 off, 1 low, 2 medium, 3 high), kept as
    // lampsByDay; core.rendering.movingLampShadows too (trains' head lamps).
    int lampShadows = 2;
    int movingLampShadows = 1;
    // core.rendering.shadow.interiorQuality (1 low, 2 medium, 3 high: the
    // cab's and car's map read with one tap, a tent over 3 texels or over
    // 7), kept as lampsByDay.
    int interiorShadows = 3;
    // core.rendering.warmth, the view's white balance, kept as lampsByDay.
    float warmth = 0.0f;
    // Auto exposure (task 29): this frame's control, set by applyTimeOfDay
    // and handed over once camera jumps are known.
    Renderer::ExposureControl exposure;
    QElapsedTimer exposureClock;
    float lastSceneLight = 1.0f;
    float lastExposureHours = 0.0f;
    const char *wholeViewReason = nullptr;
    // Its phases, from its start: loaded, frame gathered, frame drawn.
    qint64 wholeViewMarks[3] = {0, 0, 0};
    QVector<quint32> selectionProbeResults;
    GameObj* selectedObj = NULL;
    GameObj* lastSelectedObj = NULL;
    WorldObj* copyPasteObj = NULL;
    GroupObj* groupObj = NULL;
    GroupObj* copyPasteGroupObj = NULL;
    Pointer3d* pointer3d;
    float lastPointerPos[3];
    float aktPointerPos[3];
    // When the pointer last read the depth (it reads at most every 50 ms).
    unsigned long long pointerReadTime = 0;
    // The next pointer read waits for this frame's depth (probePointer);
    // otherwise it takes the latest completed read.
    bool pointerReadExact = false;
    bool mouseLPressed = false;
    bool mouseRPressed = false;
    bool mouseClick = false;
    QString toolEnabled = "";
    std::unique_ptr<ToolRegistry> tools;
    ViewMode currentViewMode = ViewMode::Scene3D;
    CameraMap *cameraMap = NULL;
    std::unique_ptr<TrackMapLayer> trackMap;
    // The UI over the view and its documents (task scripting 01); the
    // screen made first, gone last.
    std::unique_ptr<Ui::Screen> uiScreen;
    std::unique_ptr<Ui::Hud> uiHud;
    // The driven loco's controls (task driving 02).
    std::unique_ptr<Ui::LocoControls> uiLocoControls;
    bool uiCursor = false;
    // The UI over the view, made on first use: false when it cannot start.
    bool uiScreenReady();
    // The UI's documents updated and drawn over the frame, the uiFrame
    // hook first.
    void drawUiScreen();
    // Explore mode without a route: the UI over black.
    void paintEmpty();
    Role viewRole = Role::Editor;
    std::function<void(Ui::Screen &)> uiFrame;
    std::function<bool()> exploreWaitKey;
    std::function<bool(bool)> exploreMonitorKey;
    bool worldHidden = false;
    // The editor's map layers or explore mode's fewer (task explore 01).
    void setExploreMapLayers();
    std::unique_ptr<TrackItemMapLayer> trackItemMap;
    std::unique_ptr<ActivityMapLayer> activityMap;
    std::unique_ptr<TerrainMapLayer> terrainMap;
    std::unique_ptr<MapOverlayFade> mapFade;
    std::unique_ptr<OsmMapLayer> osmMap;
    // Map > Imagery: the imagery catalogue's world tile source, with its attribution
    // in the bottom right corner while shown.
    std::unique_ptr<ImageryMapLayer> imageryMap;
    std::unique_ptr<WeatherMapLayer> weatherMap;
    // Where fog lies (task renderer 33): the fog at the camera, kept while
    // the weather's time moves under a minute and the camera under a km; the
    // floor map around the camera, sampled a few tiles a frame while there
    // is fog or the terrain's shade is wanted; drawn over the weather in map
    // mode.
    WeatherFog::State fogNow;
    double fogNowHours = std::nan(""), fogNowEast = 0.0, fogNowNorth = 0.0;
    quint64 fogNowRevision = 0;
    FogFloor fogFloor;
    FogFloorSampler fogFloorSampler;
    QElapsedTimer fogFloorAge;
    quint64 fogFloorTerrain = 0;  // the terrain's availability revision sampled
    quint64 fogFloorBuilds = 0;   // floor maps completed
    qint64 fogFloorSamplingNs = 0, fogFloorSamplingPeakNs = 0;  // the map being sampled: time, the longest step
    int fogFloorSamplingSteps = 0;
    std::unique_ptr<FogMapLayer> fogMap;
    void updateFog();
    // The fog for the renderer: core.rendering.mist (kept as lampsByDay), the
    // fog now, the floor map's cells (floor, share, ground, moisture) made
    // again when a new map is complete.
    int mistQuality = 0;
    std::vector<float> fogMapCells;
    quint64 fogMapBuilt = ~0ull;
    quint64 fogMapRevision = 0;
    void applyFog();
    // Smoke and steam (task renderer 41): core.rendering.exhaust (0 off, 1
    // normal, 2 high; kept as lampsByDay). Each frame of the main view the
    // particles move on in the weather's air near the ground, before the
    // trains give out the frame's gas (false: off); their tile follows the
    // camera's. TSRE_EXHAUST_DEBUG=1 draws each particle's centre.
    int exhaustQuality = 1;
    bool beginExhaustFrame();
    void pushExhaustDebug(RenderQueue &queue);
    bool exhaustTileKnown = false;
    float exhaustTile[2] = {0.0f, 0.0f};
    const void *exhaustRoute = nullptr;
    QElapsedTimer exhaustClock;
    std::unique_ptr<OglObj> exhaustDebug;
    // The terrain's shade of a low sun or moon past the shadow maps, from the
    // floor map: with shadows, the volumetric light shafts or mist on. Made
    // again when the floor map is new or the light has moved.
    TerrainShade terrainShade;
    std::future<TerrainShade> terrainShadeBuilding;
    float terrainShadeLight[3] = {0.0f, 0.0f, 0.0f};  // the light the last one was made for
    quint64 terrainShadeFloor = ~0ull;                 // the floor map it was made from
    quint64 terrainShadeLogged = ~0ull;
    quint64 terrainShadeRevision = 0;
    bool terrainShadeWanted() const;
    void applyTerrainShade();
    QString currentEnvironmentFile = QStringLiteral("editor.env");
    QString currentEnvironmentSlot;
    bool weatherModified = false;
    double diagnosticWeatherHours = std::nan("");
    QLabel *imageryAttribution = NULL;
    void showImageryAttribution(bool show);
    // Map labels: the marker set (Map > Markers), stations, platforms and sidings (Map >
    // Track Objects), location events (Map > Activity), placed together. Rebuilt when a
    // source or its size changes, or when edits invalidate the map's items.
    std::unique_ptr<MapLabelLayer> mapLabels;
    // The map's Measure Distance tool's line and length (labelled with mapLabels).
    std::unique_ptr<MapMeasureLayer> mapMeasure;
    std::unique_ptr<MapScaleBar> mapScaleBar;
    // The tool active before Measure Distance was chosen from the map's menu, to
    // return to when it is unchecked there.
    QString toolBeforeMeasure;
    // The map's right-click menu: Measure Distance first, then the active tool's
    // actions at the pointer.
    void showMapContextMenu(const QPoint &position);
    std::vector<const void *> mapLabelSources;
    bool mapLabelsInvalid = true;
    // The trains' names on the map, when last taken, and a count of changes.
    std::vector<MapLabel> trainLabels;
    QElapsedTimer trainLabelsTaken;
    quint64 trainLabelsVersion = 0;
    void updateMapLabels();
    // Where a press began in map mode: a left click that moves the map no
    // more than this goes to the active tool.
    static constexpr float MapClickPixels = 4.0f;
    QPointF mapPressPos;
    // A left press on the map that picked the selected activity object:
    // the drag moves it instead of the map.
    bool mapDraggingObject = false;
    // A left press with a tool that edits by dragging (painting): the drag
    // goes to the tool, the right button moves the map.
    bool mapEditing = false;
    std::unique_ptr<MapSelection> mapSelection;
    // The ID of the last selection applied, to know a press is on it.
    quint32 appliedSelectionId = 0;
    OglObj *mapPointer = NULL;
    MapPalette mapPalette;
    MapLayers mapLayers;
    // The setting value mapPalette was read for.
    QString mapPaletteSetting;
    // The tool active when map mode began, for the return to 3D.
    QString toolBeforeMap;
    float defaultMoveStep = 0.25;
    float moveStep = 0.25;
    //float moveUltraStep = 2.0;
    float moveMaxStep = 0.25;
    //float moveMinStep = 0.01;
    bool resizeTool = false;
    bool rotateTool = false;
    bool translateTool = false;
    bool liveFlexActive = false;
    bool continuousFlexMode = false;
    bool continuousFlexRoadMode = false;
    bool liveFlexDeleteOnCancel = false;
    bool liveFlexInitialDirectionFromMouse = false;
    bool liveFlexSolutionValid = false;
    DynTrackObj *liveFlexObj = NULL;
    DynTrackObj *lastAcceptedFlexObj = NULL;
    int liveFlexStartTileX = 0;
    int liveFlexStartTileZ = 0;
    float liveFlexStartPosition[3] = {0, 0, 0};
    float liveFlexStartQ[4] = {0, 0, 0, 1};
    float liveFlexOriginalSections[10] = {0};
    bool liveFlexHasLastTarget = false;
    int liveFlexLastTargetTileX = 0;
    int liveFlexLastTargetTileZ = 0;
    int liveFlexLastEndpointId = -2;
    float liveFlexLastTargetPosition[3] = {0, 0, 0};
    unsigned long long liveFlexLastUpdateTime = 0;
    QVector<DynTrackObj*> liveFlexCompanions;
    QVector<float> liveFlexCompanionOffsets;
    bool liveFlexCompanionsValid = true;
    bool continuousFlexLeftEnabled = false;
    bool continuousFlexRightEnabled = false;
    float continuousFlexSeparation = 4.0f;
    float continuousFlexMinimumRadius = 15.0f;
    QString continuousFlexProfile;
    bool continuousRulerMode = false;
    bool liveRulerActive = false;
    bool liveRulerHasCommittedSegment = false;
    bool liveRulerSolutionValid = false;
    RulerObj *liveRulerObj = NULL;
    bool liveRulerHasLastTarget = false;
    int liveRulerLastTargetTileX = 0;
    int liveRulerLastTargetTileZ = 0;
    float liveRulerLastTargetPosition[3] = {0, 0, 0};
    unsigned long long liveRulerLastUpdateTime = 0;
    QString liveRulerDraftTemplate;
    QString liveRulerDraftNodeShape;
    QString continuousRulerProfile;
    QString continuousRulerNodeShape;
    bool liveTelepoleActive = false;
    bool liveTelepoleSolutionValid = false;
    TelepoleObj *liveTelepoleObj = NULL;
    bool liveTelepoleHasLastTarget = false;
    int liveTelepoleLastTargetTileX = 0;
    int liveTelepoleLastTargetTileZ = 0;
    float liveTelepoleLastTargetPosition[3] = {0, 0, 0};
    unsigned long long liveTelepoleLastUpdateTime = 0;
    float continuousPlacementYOffset = 0.0f;
    bool stickPointerToTerrain = true;
    bool autoAddToTDB = true;
    float lastNewObjPos[3];
    float lastNewObjPosT[2];
    float placeRot[4];
    float placeElev = 0;
    long long int lastMousePressTime = 0;
    bool keyControlEnabled = false;
    bool keyShiftEnabled = false;
    bool keyAltEnabled = false;
    // Near, mid and far shadow maps.
    int shadowMapSize = 2048;
    int middleShadowMapSize = 2048;
    int distantShadowMapSize = 1024;
    // The dynamic maps' size divisor (task 48, core.rendering.shadow.dynamicMapSize): 2 half the static maps', 1 the same.
    int dynamicShadowDivisor = 2;
    Brush* defaultPaintBrush;
    ImageryWindow* imageryWindow;
    ShapeLib *currentShapeLib = NULL;
    EngLib *engLib = NULL;
    
    /*struct DefaultMenuActions {
        QAction *undo;
        QAction *copy;
        QAction *paste;
        QAction *find1x1;
        QAction *find3x3;
        QAction *select;
        void init(RouteEditorGLWidget *widget);
    };*/
    //DefaultMenuActions defaultMenuActions;
    QMap<QString, QAction*> defaultMenuActions;
    bool bolckContextMenu = false;
    
    // Owned; draws this widget's frames.
    Renderer *renderer = NULL;
    EnvironmentMap *environmentMap = NULL;
    // The scene's light level each cube face was drawn under (renderEnvironmentMap).
    float environmentFaceLight[6] = {};
    RenderSurface *surface = NULL;
    PlanarReflection *waterReflection = NULL;
    // Mirror plane of the last reflection (n . p + d = 0).
    float waterReflectionPlane[4] = {0.0f, 1.0f, 0.0f, 0.0f};
    std::vector<float> waterBounds;
    GuiGlCompass * compass = NULL;
    OglObj * compassPointer = NULL;
    
    
    
};

#endif
