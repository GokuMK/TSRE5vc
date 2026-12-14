/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors. 
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later. 
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef GAMESETTINGS_H
#define	GAMESETTINGS_H

#include <QString>
#include <QHash>
#include <tsre/procedural/ProceduralTrackPolicy.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

//class RouteEditorWindow;
//class LoadWindow;
class TDB;
class SoundList;
class ShapeLib;
class EngLib;
class QColor;
class Route;
class GameObj;
class TerrainLib;
class GeoWorldCoordinateConverter;
enum class GeoProjectionType;
class RouteEditorClient;
enum class TerrainHeightProfile;

class Game {
public:
    enum TerrainMeshMode {
        TERRAIN_MESH_LEGACY = 0,
        TERRAIN_MESH_PAGED = 1
    };
    
    static bool ServerMode;
    static QString serverLogin;
    static QString serverAuth;
    static RouteEditorClient* serverClient;
    
    static GeoWorldCoordinateConverter *GeoCoordConverter;
    
    static TDB *trackDB;
    static TDB *roadDB;
    static SoundList *soundList;
    static TerrainLib *terrainLib;
    
    static bool UseWorkingDir;
    static QString AppVersion;
    static QString AppDataVersion;
    static QString AppName;
    // Legacy API only. Physical content paths always retain their spelling.
    static bool caseInsensitiveFS;
    static QString root;
    static QString route;
    static QString routeName;
    static QString trkName;
    static QString trkFileName; // Exact filename discovered when selecting a route.
    static QString season;
    static QString mainWindowLayout;
    static QString ceWindowLayout;
    static bool useQuadTree;
    static bool useTdbEmptyItems;
    // The explore mode window runs (task explore 01): no editing anywhere
    // (it replaced the player mode setting).
    static bool exploreMode;
    static bool useNetworkEng;
    static float objectLod;
    static float distantLod;
    static int tileLod;
    static int objectLoadingTokens;
    static int maxObjLag;
    static bool ignoreLoadLimits;
    static void applyRuntimeSettings(const QStringList &changedKeys = QStringList());
    static void InitAssets();
    //static bool loadRouteEditor();
    //static bool loadConEditor();
    static bool checkRoot(QString dir);
    // A server client's game root: its heavy folders; GLOBAL/tsection.dat
    // and the route's other files are its server's (task server 03).
    static bool checkClientRoot(QString dir);
    static bool checkCERoot(QString dir);
    static bool checkRoute(QString dir);
    // The folder of the route being run or edited (root's ROUTES/<route>);
    // empty while none is loaded (the Shape Viewer, the consist editor
    // alone): the includes' and the displays' [[Route]].
    static QString routeFolder();
    static bool checkRemoteRoute(QString dir);
    template<class T>
    static void check_coords(T&& x, T&& z, float* p);
    template<class T, class K>
    static void check_coords(T&& x, T&& z, K&& px, K&& pz);
    static bool ignoreMissingGlobalShapes;
    static bool deleteTrWatermarks;
    static bool deleteViewDbSpheres;
    static bool createNewRoutes;
    static bool writeEnabled;
    static bool writeTDB;
    static bool writeTDBSessionAllowed;
    static bool systemTheme;
    static bool toolsHidden;
    static bool usenNumPad;
    static float cameraFov;
    static float cameraSpeedMin;
    static float cameraSpeedStd;
    static float cameraSpeedMax;
    static float mouseSpeed;
    static bool cameraStickToTerrain;
    static bool mstsShadows;
    static bool viewWorldGrid;
    static bool viewTileGrid;
    static bool viewTerrainGrid;
    static bool viewTerrainShape;
    static bool viewInteractives;
    static bool viewTrackDbLines;
    static bool viewTsectionLines;
    static bool viewMarkers;
    static bool viewSnapable;
    static bool viewCompass;
    static bool warningBox;
    static bool viewPointer3d;
    static bool leaveTrackShapeAfterDelete;
    static bool renderTrItems;
    // Walk areas of stations near the camera (task humans 04): View > Walk
    // Areas; TSRE_WALK_AREAS=1 starts with them shown.
    static bool viewWalkAreas;
    static QString geoPath;
    static ShapeLib *currentShapeLib;
    static EngLib *currentEngLib;
    static Route *currentRoute;
    static GameObj *currentSelectedGameObj;
    static QColor *colorConView;
    static QColor *colorShapeView;
    static bool consoleOutput;

    // Runtime-only debugging / testing toggles (not persisted in settings.txt).
    static bool flexLogEnabled;
    static bool flexLogCandidates;
    static QString flexLogFile;
    static int fpsLimit;
    static bool ortsEngEnable;
    static bool sortTileObjects;
    static int oglDefaultLineWidth;
    static bool showWorldObjPivotPoints;
    static TerrainMeshMode terrainMeshMode;
    static bool textureLoaderThreaded;
    static int shadowMapSize;
    static int shadowLowMapSize;
    static int shadowsEnabled;
    // Renderer chosen at startup: "opengl" or "qrhi", and the QRhi API.
    static QString renderBackend;
    static QString rhiApi;
    // Environment cube map for reflections (see EnvironmentMap).
    static bool environmentMapEnabled;
    // MSTS parts marked as blended: 0 as marked, 1 opaque when their texture
    // is opaque, 2 also alpha-tested when its alpha is binary.
    static int blendedParts;
    // Colours of the Route Editor's map mode (MapPalette::named).
    static QString mapPalette;
    static int environmentMapSize;
    static int environmentMapFacesPerFrame;
    static float environmentMapObjectDistance;
    static bool environmentMapPreview;
    // Water drawn as one shaded surface instead of the stacked ENV layers.
    static bool waterShaded;
    // Shaded water mirrors the scene around it (PlanarReflection).
    static bool waterReflection;
    // Light from punctual lights and emissive surfaces (QRhi renderer, task
    // 21): on or off, the scale of punctual lights and of emissive ones.
    static bool localLightsEnabled;
    // Ambient occlusion on the QRhi renderer: 0 off, 1 low, 2 medium, 3 high.
    static int ambientOcclusionQuality;
    // Sky (0 classic, 1 physical) and cloud quality (0 off to 3), task 28.
    static int skyModel;
    static int cloudQuality;
    // Light shafts: 0 off, 1 screen space, 2 volumetric (task 28).
    static int lightShafts;
    // Sky enclosure and the ambient left where the sky is hidden (task 27).
    static bool skyEnclosure;
    static float enclosedAmbient;
    // QRhi renderer image: tone curve (0 off, 1 soft shoulder, 2 ACES,
    // 3 AgX), exposure in stops and bloom strength (0 off).
    static int toneMapping;
    static float exposure;
    static float bloomStrength;
    // Time of day in the Route Editor: the sun stands where it would over
    // the camera at this local mean solar time (hours) and date
    // (yyyy-MM-dd); off, the fixed editor light.
    static bool timeOfDayEnabled;
    static float timeOfDayHours;
    static QString timeOfDayDate;
    static float localLightsExposure;
    static float localLightsEmissiveGain;
    // Shader animation (water waves) stands still, for repeatable captures.
    static bool animationFrozen;
    static float sunLightDirection[];
    // The sun's elevation in degrees (negative below the horizon), as the
    // view last worked it out (a day's sun before any view): displays' sun.
    static float sunElevation;
    static int textureQuality;
    static float snapableRadius;
    static bool snapableOnlyRot;
    static float trackElevationMaxPm;    
    static ProceduralTracksMode proceduralTracks;
    static QString StyleMainLabel;
    static QString StyleGreenButton;
    static QString StyleRedButton;
    static QString StyleYellowButton;
    // Explore in the Load window (task explore 01).
    static QString StyleBlueButton;
    static QString StyleGreenText;
    static QString StyleRedText;
    static int mapImageResolution;
    static bool autoNewTiles;
    static bool autoGeoTerrain;
    static TerrainHeightProfile defaultTerrainHeightProfile;
    static int defaultTerrainPatchCount;
    // Task tracks 16: the route's ORTSForceSuperElevation (-1: not given),
    // set with its superelevation.
    static int trackCantForced;
    // Tracks and cars show superelevation: the procedural mode
    // Superelevation or Forced, unless the route forces it off. Cached
    // values only, for per-frame code.
    static bool trackCantShown();
    static bool soundEnabled;
    static bool fullscreen;
    
    static float fogDensity;// = 0.7;
    static float shadow1Res;
    static float shadow2Res;
    static float shadow2Bias;
    //float fogColor[4]{0.5, 0.75, 1.0, 1.0};
    static float fogColor[4];//{230.0/255.0,248.0/255,255.0/255.0, 1.0};
    static float skyColor[4];//{230.0/255.0,248.0/255,255.0/255.0, 1.0};
    
    static int AASamples;
    static bool AARemoveBorder;
    // Pixels per logical pixel: the application's at start, then the route
    // editor view's own at each of its paints (they differ under Wayland's
    // fractional scaling).
    static float PixelRatio;
    
    static int DefaultElevationBox;
    static float DefaultMoveStep;
    
    static bool hudEnabled;
    static float hudScale;
    // The HUD from TSRE's UI document (appdata/<version>/ui/hud.rml).
    static bool hudDocument;
    static bool editorFpsHudEnabled;
    
    static bool markerLines;
    static bool seasonalEditing;
    static int numRecentItems;
    
    static bool loadAllWFiles;
    static bool autoFix;
    static bool gui;
    
    static QHash<QString, int> TextureFlags;
    
    static bool useOnlyPositiveQuaternions;
    
    static QString routeMergeString;
    static QStringList objectsToRemove;
    static TerrainMeshMode ParseTerrainMeshMode(QString value, TerrainMeshMode fallback = TERRAIN_MESH_PAGED);
    static QString TerrainMeshModeName(TerrainMeshMode value);
    
private:
    //static RouteEditorWindow* window;
    //static LoadWindow* loadWindow;
    static void CreateNewSettingsFile();
    static void loadLegacySettings();
    static void DownloadAppData(QString path);
};

#endif	/* GAMESETTINGS_H */

