#include <settings/SettingsRegistration.h>

#include <settings/SettingsRegistry.h>
#include <tsre/geo/ElevationSource.h>
#include <tsre/geo/ImagerySource.h>
#include <QDebug>

#include <QSet>
#include <QCoreApplication>
#include <QMap>

namespace {
QString applyModeForAccess(const QString &access) {
    static const QSet<QString> dynamic{
        "hot-cache", "cached", "session-state", "session-safety-state",
        "session-cache", "simulation-cache",
        "action-time", "save-time", "direct", "request-time", "generation-time",
        "allocation-time", "texture-load-time", "rolling-stock-load-time"
    };
    static const QSet<QString> routeReload{
        "startup-default", "route-reload", "load-time", "route-load-time",
        "route-construction", "route-cache", "route-tools-load-time",
        "marker-load-time", "terrain-load-save-time", "object-render-cache"
    };
    static const QSet<QString> rendererRestart{
        "renderer-restart", "renderer-construction"
    };
    if (dynamic.contains(access)) return "dynamic";
    if (routeReload.contains(access)) return "routeReload";
    if (rendererRestart.contains(access)) return "rendererRestart";
    return "applicationRestart";
}

bool add(SettingsRegistry &registry, SettingsDefinition definition,
         const QString &legacyKey, const QString &legacySymbol,
         const QString &owner, bool runtimeCache, const QString &access,
         QString *error) {
    if (!legacyKey.isEmpty())
        definition.legacyFileKey(legacyKey);
    if (!legacySymbol.isEmpty())
        definition.legacyCodeSymbol(legacySymbol);
    definition.implementedBy(owner, runtimeCache, access)
            .applies(applyModeForAccess(access));
    return registry.define(definition, error);
}

QVector<SettingOption> choices(std::initializer_list<std::pair<const char*, const char*> > values) {
    QVector<SettingOption> result;
    for (const auto &value : values)
        result.append({QString::fromUtf8(value.first), QString::fromUtf8(value.second)});
    return result;
}

QVector<SettingOption> numericChoices(
        std::initializer_list<std::pair<int, const char*> > values) {
    QVector<SettingOption> result;
    for (const auto &value : values)
        result.append({value.first, QString::fromUtf8(value.second)});
    return result;
}
}

namespace {
bool registerCoreDefinitions(SettingsRegistry &registry, QString *error) {
    const QVector<SettingsGroupDefinition> groups = {
        {"system",
         //% "System"
         QT_TRID_NOOP("settings.group.system.name"),
         //% "Application startup, logging, and general behaviour."
         QT_TRID_NOOP("settings.group.system.description"), 10,
         {{"startup",
           //% "Startup"
           QT_TRID_NOOP("settings.group.system.subgroup.startup.name"),
           //% "Process and application startup behaviour."
           QT_TRID_NOOP("settings.group.system.subgroup.startup.description"), 10},
          {"logging",
           //% "Logging"
           QT_TRID_NOOP("settings.group.system.subgroup.logging.name"),
           //% "Diagnostic output."
           QT_TRID_NOOP("settings.group.system.subgroup.logging.description"), 20},
          {"audio",
           //% "Audio"
           QT_TRID_NOOP("settings.group.system.subgroup.audio.name"),
           //% "Sound playback."
           QT_TRID_NOOP("settings.group.system.subgroup.audio.description"), 30},
          {"explore",
           //% "Explore mode"
           QT_TRID_NOOP("settings.group.system.subgroup.explore.name"),
           //% "Explore mode: its window and controls."
           QT_TRID_NOOP("settings.group.system.subgroup.explore.description"), 40},
          {"legacy",
           //% "Legacy or inactive"
           QT_TRID_NOOP("settings.group.system.subgroup.legacy.name"),
           //% "Parsed legacy values with no effective implementation."
           QT_TRID_NOOP("settings.group.system.subgroup.legacy.description"), 90}}},
        {"content",
         //% "Content"
         QT_TRID_NOOP("settings.group.content.name"),
         //% "Content locations, route startup, loading, saving, and recovery."
         QT_TRID_NOOP("settings.group.content.description"), 20,
         {{"locations",
           //% "Locations"
           QT_TRID_NOOP("settings.group.content.subgroup.locations.name"),
           //% "Directories containing simulator or geographic content."
           QT_TRID_NOOP("settings.group.content.subgroup.locations.description"), 10},
          {"routeStartup",
           //% "Route startup"
           QT_TRID_NOOP("settings.group.content.subgroup.route.startup.name"),
           //% "Initial route and camera location."
           QT_TRID_NOOP("settings.group.content.subgroup.route.startup.description"), 20},
          {"loading",
           //% "Loading"
           QT_TRID_NOOP("settings.group.content.subgroup.loading.name"),
           //% "Content loading and format compatibility."
           QT_TRID_NOOP("settings.group.content.subgroup.loading.description"), 30},
          {"savingRecovery",
           //% "Saving and recovery"
           QT_TRID_NOOP("settings.group.content.subgroup.saving.recovery.name"),
           //% "Advanced write, validation, cleanup, and recovery policy."
           QT_TRID_NOOP("settings.group.content.subgroup.saving.recovery.description"), 40}}},
        {"editing",
         //% "Editing"
         QT_TRID_NOOP("settings.group.editing.name"),
         //% "Track and world-object editing behaviour."
         QT_TRID_NOOP("settings.group.editing.description"), 30,
         {{"track",
           //% "Track editing"
           QT_TRID_NOOP("settings.group.editing.subgroup.track.name"),
           //% "Track grade, snapping, movement, and procedural rendering."
           QT_TRID_NOOP("settings.group.editing.subgroup.track.description"), 10},
          {"objects",
           //% "Object editing"
           QT_TRID_NOOP("settings.group.editing.subgroup.objects.name"),
           //% "Placement and deletion behaviour."
           QT_TRID_NOOP("settings.group.editing.subgroup.objects.description"), 20}}},
        {"camera",
         //% "Camera"
         QT_TRID_NOOP("settings.group.camera.name"),
         //% "Camera movement and navigation controls."
         QT_TRID_NOOP("settings.group.camera.description"), 40,
         {{"view",
           //% "View"
           QT_TRID_NOOP("settings.group.camera.subgroup.view.name"),
           //% "Camera projection."
           QT_TRID_NOOP("settings.group.camera.subgroup.view.description"), 10},
          {"movement",
           //% "Movement"
           QT_TRID_NOOP("settings.group.camera.subgroup.movement.name"),
           //% "Camera movement speeds and terrain following."
           QT_TRID_NOOP("settings.group.camera.subgroup.movement.description"), 20},
          {"input",
           //% "Input"
           QT_TRID_NOOP("settings.group.camera.subgroup.input.name"),
           //% "Mouse and keyboard controls."
           QT_TRID_NOOP("settings.group.camera.subgroup.input.description"), 30}}},
        {"rendering",
         //% "Rendering"
         QT_TRID_NOOP("settings.group.rendering.name"),
         //% "Renderer, texture, shadow, fog, and visibility options."
         QT_TRID_NOOP("settings.group.rendering.description"), 50,
         {{"performance",
           //% "Performance"
           QT_TRID_NOOP("settings.group.rendering.subgroup.performance.name"),
           //% "Frame timing and rendering performance limits."
           QT_TRID_NOOP("settings.group.rendering.subgroup.performance.description"), 5},
          {"visibility",
           //% "Visibility"
           QT_TRID_NOOP("settings.group.rendering.subgroup.visibility.name"),
           //% "Scene radius, distance, and load throttling."
           QT_TRID_NOOP("settings.group.rendering.subgroup.visibility.description"), 10},
          {"pipeline",
           //% "Renderer pipeline"
           QT_TRID_NOOP("settings.group.rendering.subgroup.pipeline.name"),
           //% "Renderer backend selection and diagnostics."
           QT_TRID_NOOP("settings.group.rendering.subgroup.pipeline.description"), 20},
          {"textures",
           //% "Textures"
           QT_TRID_NOOP("settings.group.rendering.subgroup.textures.name"),
           //% "Texture loading and resolution."
           QT_TRID_NOOP("settings.group.rendering.subgroup.textures.description"), 30},
          {"shadows",
           //% "Shadows and anti-aliasing"
           QT_TRID_NOOP("settings.group.rendering.subgroup.shadows.name"),
           //% "Framebuffer and sampling options."
           QT_TRID_NOOP("settings.group.rendering.subgroup.shadows.description"), 40},
          {"reflections",
           //% "Reflections"
           QT_TRID_NOOP("settings.group.rendering.subgroup.reflections.name"),
           //% "Environment cube map rendered around the camera for reflections."
           QT_TRID_NOOP("settings.group.rendering.subgroup.reflections.description"), 45},
          {"water",
           //% "Water"
           QT_TRID_NOOP("settings.group.rendering.subgroup.water.name"),
           //% "How route water surfaces are drawn."
           QT_TRID_NOOP("settings.group.rendering.subgroup.water.description"), 47},
          {"lights",
           //% "Local lights"
           QT_TRID_NOOP("settings.group.rendering.subgroup.lights.name"),
           //% "Light from lamps and glowing surfaces in the scene (QRhi renderer)."
           QT_TRID_NOOP("settings.group.rendering.subgroup.lights.description"), 48},
          {"image",
           //% "Image"
           QT_TRID_NOOP("settings.group.rendering.subgroup.image.name"),
           //% "Exposure, tone mapping and glow of the final image (QRhi renderer)."
           QT_TRID_NOOP("settings.group.rendering.subgroup.image.description"), 49},
          {"environment",
           //% "Environment"
           QT_TRID_NOOP("settings.group.rendering.subgroup.environment.name"),
           //% "Fog and sky appearance."
           QT_TRID_NOOP("settings.group.rendering.subgroup.environment.description"), 50},
          {"overlays",
           //% "Editor overlays"
           QT_TRID_NOOP("settings.group.rendering.subgroup.overlays.name"),
           //% "Track items and line rendering."
           QT_TRID_NOOP("settings.group.rendering.subgroup.overlays.description"), 60}}},
        {"interface",
         //% "Interface"
         QT_TRID_NOOP("settings.group.interface.name"),
         //% "Window layout, colours, HUD, and UI behaviour."
         QT_TRID_NOOP("settings.group.interface.description"), 60,
         {{"appearance",
           //% "Appearance"
           QT_TRID_NOOP("settings.group.interface.subgroup.appearance.name"),
           //% "Shared theme and accent appearance."
           QT_TRID_NOOP("settings.group.interface.subgroup.appearance.description"), 5},
          {"routeEditor",
           //% "Route Editor"
           QT_TRID_NOOP("settings.group.interface.subgroup.route.editor.name"),
           //% "Route Editor windows and markers."
           QT_TRID_NOOP("settings.group.interface.subgroup.route.editor.description"), 10},
          {"consistEditor",
           //% "Consist Editor"
           QT_TRID_NOOP("settings.group.interface.subgroup.consist.editor.name"),
           //% "Consist Editor layout and preview."
           QT_TRID_NOOP("settings.group.interface.subgroup.consist.editor.description"), 20},
          {"shapeViewer",
           //% "Shape Viewer"
           QT_TRID_NOOP("settings.group.interface.subgroup.shape.viewer.name"),
           //% "Shape preview appearance."
           QT_TRID_NOOP("settings.group.interface.subgroup.shape.viewer.description"), 30},
          {"hud",
           //% "HUD"
           QT_TRID_NOOP("settings.group.interface.subgroup.hud.name"),
           //% "Heads-up display."
           QT_TRID_NOOP("settings.group.interface.subgroup.hud.description"), 40}}},
        {"terrain",
         //% "Terrain"
         QT_TRID_NOOP("settings.group.terrain.name"),
         //% "Terrain and seasonal editing options."
         QT_TRID_NOOP("settings.group.terrain.description"), 70,
         {{"terrain",
           //% "Static materials"
           QT_TRID_NOOP("settings.group.terrain.subgroup.terrain.name"),
           //% "Terrain loading and seasonal editing."
           QT_TRID_NOOP("settings.group.terrain.subgroup.terrain.description"), 20},
          {"proceduralMaterials",
           //% "Procedural materials"
           QT_TRID_NOOP("settings.group.terrain.subgroup.procedural.materials.name"),
           //% "Procedural terrain display, output quality and diagnostics."
           QT_TRID_NOOP("settings.group.terrain.subgroup.procedural.materials.description"), 25},
          {"serialization",
           //% "Geometry serialization"
           QT_TRID_NOOP("settings.group.terrain.subgroup.serialization.name"),
           //% "Compatibility rules used when saving objects."
           QT_TRID_NOOP("settings.group.terrain.subgroup.serialization.description"), 30}}},
        {"maps",
         //% "Maps and geodata"
         QT_TRID_NOOP("settings.group.maps.name"),
         //% "Map imagery and geographic data sources."
         QT_TRID_NOOP("settings.group.maps.description"), 80,
         {{"geodata",
           //% "Geodata"
           QT_TRID_NOOP("settings.group.maps.subgroup.geodata.name"),
           //% "Local elevation and geographic-data sources."
           QT_TRID_NOOP("settings.group.maps.subgroup.geodata.description"), 5},
          {"imagery",
           //% "Online imagery"
           QT_TRID_NOOP("settings.group.maps.subgroup.imagery.name"),
           //% "Background-map download and output options."
           QT_TRID_NOOP("settings.group.maps.subgroup.imagery.description"), 10}}},
        {"network",
         //% "Network"
         QT_TRID_NOOP("settings.group.network.name"),
         //% "Server, client, and remote editor options."
         QT_TRID_NOOP("settings.group.network.description"), 100,
         {{"client",
           //% "Route Editor client"
           QT_TRID_NOOP("settings.group.network.subgroup.client.name"),
           //% "Remote editor connection."
           QT_TRID_NOOP("settings.group.network.subgroup.client.description"), 10},
          {"server",
           //% "Route Editor server"
           QT_TRID_NOOP("settings.group.network.subgroup.server.name"),
           //% "Server authentication."
           QT_TRID_NOOP("settings.group.network.subgroup.server.description"), 20}}},
        {"advanced",
         //% "Advanced"
         QT_TRID_NOOP("settings.group.advanced.name"),
         //% "Specialized and compatibility settings."
         QT_TRID_NOOP("settings.group.advanced.description"), 110,
         {{"routeStorage",
           //% "Route storage"
           QT_TRID_NOOP("settings.group.advanced.subgroup.route.storage.name"),
           //% "World and TrackDB storage implementations."
           QT_TRID_NOOP("settings.group.advanced.subgroup.route.storage.description"), 10},
          {"simulation",
           //% "Experimental simulation"
           QT_TRID_NOOP("settings.group.advanced.subgroup.simulation.name"),
           //% "Experimental player and external simulation integration."
           QT_TRID_NOOP("settings.group.advanced.subgroup.simulation.description"), 20},
          {"safetyRecovery",
           //% "Route safety and recovery"
           QT_TRID_NOOP("settings.group.advanced.subgroup.safety.recovery.name"),
           //% "Dangerous route write and destructive validation controls."
           QT_TRID_NOOP("settings.group.advanced.subgroup.safety.recovery.description"), 30},
          {"compatibility",
           //% "Compatibility"
           QT_TRID_NOOP("settings.group.advanced.subgroup.compatibility.name"),
           //% "Legacy content compatibility behaviour."
           QT_TRID_NOOP("settings.group.advanced.subgroup.compatibility.description"), 40}}}
    };
    for (const SettingsGroupDefinition &group : groups) {
        if (!registry.defineGroup(group, error))
            return false;
    }

    int order = 0;
#define ADD(def, oldKey, symbol, owner, runtimeCache, access) \
    do { SettingsDefinition value = (def); value.order = (order += 10); \
         if (!add(registry, value, oldKey, symbol, owner, runtimeCache, access, error)) return false; } while (false)

    ADD(SettingsDefinition::boolean("core.system.consoleOutput", false)
            .withNameId(
                //% "Console output"
                QT_TRID_NOOP("settings.core.system.console.output.name")).withDescriptionId(
                //% "Mirror Qt log messages to the process console as well as log.txt."
                QT_TRID_NOOP("settings.core.system.console.output.description")).inGroup("system").inSubgroup("logging"),
        "consoleOutput", "Game::consoleOutput", "Game", false, "startup");
    ADD(SettingsDefinition::boolean("core.system.frameLog", false)
            .withNameId(
                //% "Frame log"
                QT_TRID_NOOP("settings.core.system.frame.log.name")).withDescriptionId(
                //% "Write one line a frame of the 3D view to frames-YYYYMMDD-HHMMSS.csv beside log.txt, a file each session: where the frame's time went (waiting for the GPU, gathering, shadows, the scene, the submit), the GPU's time, the textures and meshes made, the world and terrain tiles loaded, and where the camera was. For finding stutter in a real session. Applies after a restart."
                QT_TRID_NOOP("settings.core.system.frame.log.description")).inGroup("system").inSubgroup("logging").asAdvanced(),
        "", "", "FrameLog", false, "startup");
    ADD(SettingsDefinition::boolean("core.system.systemTheme", false)
            .withNameId(
                //% "Use system theme"
                QT_TRID_NOOP("settings.core.system.system.theme.name")).withDescriptionId(
                //% "Use the operating-system palette instead of TSRE's built-in dark theme. The configurable accent colour is used only with this system-theme mode."
                QT_TRID_NOOP("settings.core.system.system.theme.description")).inGroup("interface").inSubgroup("appearance"),
        "systemTheme", "Game::systemTheme", "Game", false, "startup");
    ADD(SettingsDefinition::enumeration("core.interface.language", "system")
            .withNameId(
                //% "Interface language"
                QT_TRID_NOOP("settings.core.interface.language.name")).withDescriptionId(
                //% "Language used by TSRE's graphical interface. System uses the first supported operating-system UI language. Requires an application restart."
                QT_TRID_NOOP("settings.core.interface.language.description")).withOptions(choices({{"system",
                //% "System / Automatic"
                QT_TRID_NOOP("settings.core.interface.language.option.system")}, {"en",
                //% "English"
                QT_TRID_NOOP("settings.core.interface.language.option.en")}, {"pl",
                //% "Polski"
                QT_TRID_NOOP("settings.core.interface.language.option.pl")}, {"zh-CN",
                //% "Simplified Chinese"
                QT_TRID_NOOP("settings.core.interface.language.option.zh.cn")}})).inGroup("interface").inSubgroup("appearance"),
        "", "", "TranslationManager", false, "startup");
    ADD(SettingsDefinition::enumeration("core.interface.units", 0)
            .withNameId(
                //% "Units"
                QT_TRID_NOOP("settings.core.interface.units.name")).withDescriptionId(
                //% "Units the editors' fields show values in: speeds, lengths, masses, forces, power, pressures and temperatures. System follows the operating system's measurement system. Values the route itself shows, such as speed posts and mileposts, keep the units the route's designer chose."
                QT_TRID_NOOP("settings.core.interface.units.description")).withOptions(numericChoices({{0,
                //% "System / Automatic"
                QT_TRID_NOOP("settings.core.interface.units.option.system")}, {1,
                //% "Metric"
                QT_TRID_NOOP("settings.core.interface.units.option.metric")}, {2,
                //% "Imperial (US)"
                QT_TRID_NOOP("settings.core.interface.units.option.imperial.us")}, {3,
                //% "Imperial (UK)"
                QT_TRID_NOOP("settings.core.interface.units.option.imperial.uk")}})).inGroup("interface").inSubgroup("appearance"),
        "", "", "Units", true, "cached");
    // Task editor 09: replaced core.interface.routeEditor.startMaximized (a
    // switch; SettingsManager moves a profile's value over on load).
    ADD(SettingsDefinition::enumeration("core.interface.routeEditor.windowMode", 0)
            .withNameId(
                //% "Route Editor window"
                QT_TRID_NOOP("settings.core.interface.route.editor.window.mode.name")).withDescriptionId(
                //% "How the Route Editor's window opens. Maximized: over the desktop without the title bar. Full screen: over the whole screen and the taskbar, with no title bar; the menu bar slides in when the mouse touches the top edge of the screen. F11 or Alt+Enter switches full screen on and off while the editor runs."
                QT_TRID_NOOP("settings.core.interface.route.editor.window.mode.description"))
            .withOptions(numericChoices({{0,
                //% "Normal"
                QT_TRID_NOOP("settings.core.interface.route.editor.window.mode.option.normal")}, {1,
                //% "Maximized"
                QT_TRID_NOOP("settings.core.interface.route.editor.window.mode.option.maximized")}, {2,
                //% "Full screen"
                QT_TRID_NOOP("settings.core.interface.route.editor.window.mode.option.full.screen")}})).inGroup("interface").inSubgroup("routeEditor"),
        "fullscreen", "Game::fullscreen", "RouteEditorWindow", false, "startup");
    ADD(SettingsDefinition::integer("core.system.fpsLimit", 0)
            .withNameId(
                //% "Frame-rate limit"
                QT_TRID_NOOP("settings.core.system.fps.limit.name")).withDescriptionId(
                //% "The most frames per second the Route Editor draws, for example 30 or 60. 0: the default, about 67."
                QT_TRID_NOOP("settings.core.system.fps.limit.description")).withRange(0, 1000, 1).withUnit("fps").inGroup("rendering").inSubgroup("performance"),
        "fpsLimit", "Game::fpsLimit", "RouteEditorGLWidget", false, "hot-cache");
    ADD(SettingsDefinition::boolean("core.system.soundEnabled", false)
            .withNameId(
                //% "Enable route sounds"
                QT_TRID_NOOP("settings.core.system.sound.enabled.name")).withDescriptionId(
                //% "Load and update route, rolling-stock, and ambient sounds in the Route Editor."
                QT_TRID_NOOP("settings.core.system.sound.enabled.description")).inGroup("system").inSubgroup("audio"),
        "soundEnabled", "Game::soundEnabled", "SoundSystem", true, "route-reload");
    // Task explore 01: the explore mode window's size, in physical pixels as
    // games count them, and full screen without borders.
    ADD(SettingsDefinition::enumeration("core.explore.resolution", "1280x720")
            .withNameId(
                //% "Resolution"
                QT_TRID_NOOP("settings.core.explore.resolution.name")).withDescriptionId(
                //% "The explore mode window's size in screen pixels. The window can still be resized. Not used with Fill screen."
                QT_TRID_NOOP("settings.core.explore.resolution.description"))
            .withOptions(choices({{"640x480",
                //% "640 × 480 (4:3)"
                QT_TRID_NOOP("settings.core.explore.resolution.option.640x480")}, {"1024x768",
                //% "1024 × 768 (4:3)"
                QT_TRID_NOOP("settings.core.explore.resolution.option.1024x768")}, {"1280x720",
                //% "1280 × 720"
                QT_TRID_NOOP("settings.core.explore.resolution.option.1280x720")}, {"1600x900",
                //% "1600 × 900"
                QT_TRID_NOOP("settings.core.explore.resolution.option.1600x900")}, {"1920x1080",
                //% "1920 × 1080"
                QT_TRID_NOOP("settings.core.explore.resolution.option.1920x1080")}, {"2560x1440",
                //% "2560 × 1440"
                QT_TRID_NOOP("settings.core.explore.resolution.option.2560x1440")}, {"3840x2160",
                //% "3840 × 2160"
                QT_TRID_NOOP("settings.core.explore.resolution.option.3840x2160")}})).inGroup("system").inSubgroup("explore"),
        "", "", "Explore::Window", false, "hot-cache");
    ADD(SettingsDefinition::boolean("core.explore.fillScreen", false)
            .withNameId(
                //% "Fill screen"
                QT_TRID_NOOP("settings.core.explore.fill.screen.name")).withDescriptionId(
                //% "A window without borders over the whole screen, the taskbar too. The screen's own resolution is used."
                QT_TRID_NOOP("settings.core.explore.fill.screen.description")).inGroup("system").inSubgroup("explore"),
        "", "", "Explore::Window", false, "hot-cache");
    // The walking character's head turned by the mouse, in explore mode and
    // in the editor; the editor's other mouse moves keep
    // core.camera.mouseSensitivity. Here until a controls tab exists.
    ADD(SettingsDefinition::floating("core.explore.mouseSensitivity", 1.0)
            .withNameId(
                //% "Mouse sensitivity"
                QT_TRID_NOOP("settings.core.explore.mouse.sensitivity.name")).withDescriptionId(
                //% "How fast the mouse turns the walking person's head, in explore mode and in the Route Editor. 1: the default."
                QT_TRID_NOOP("settings.core.explore.mouse.sensitivity.description")).withRange(0.01, 10, 0.05).inGroup("system").inSubgroup("explore"),
        "", "", "RouteEditorGLWidget", false, "hot-cache");
    ADD(SettingsDefinition::string("core.explore.character", "")
            .withNameId(
                //% "Your character"
                QT_TRID_NOOP("settings.core.explore.character.name")).withDescriptionId(
                //% "The person you walk as: a human of TSRE's own (its file in appdata's humans, for example woman2.glb); empty: picked for you. On a server it is sent at the login and the server shows it to the others."
                QT_TRID_NOOP("settings.core.explore.character.description")).inGroup("system").inSubgroup("explore"),
        "", "", "Character", false, "hot-cache");

    order = 0;
    ADD(SettingsDefinition::string("core.paths.gameRoot", "", SettingType::Directory)
            .withNameId(
                //% "Train Simulator root"
                QT_TRID_NOOP("settings.core.paths.game.root.name")).withDescriptionId(
                //% "Root directory containing GLOBAL, ROUTES, and TRAINS. Editors can replace it while selecting content."
                QT_TRID_NOOP("settings.core.paths.game.root.description")).inGroup("content").inSubgroup("locations"),
        "gameRoot", "Game::root", "Content session", false, "startup-default");
    ADD(SettingsDefinition::string("core.paths.geoData", "", SettingType::Directory)
            .withNameId(
                //% "Geodata and elevation cache directory"
                QT_TRID_NOOP("settings.core.paths.geo.data.name")).withDescriptionId(
                //% "Geodata root: user-managed elevation products in their catalogue directories; downloaded elevation and imagery data in cache/."
                QT_TRID_NOOP("settings.core.paths.geo.data.description")).inGroup("maps").inSubgroup("geodata"),
        "geoPath", "Game::geoPath", "GeoTools", false, "direct");
    ADD(SettingsDefinition::string("core.paths.osmData", "", SettingType::Directory)
            .withNameId(
                //% "OpenStreetMap data directory"
                QT_TRID_NOOP("settings.core.paths.osm.data.name")).withDescriptionId(
                //% "Downloaded .osm.pbf extracts, for example from Geofabrik. TSRE converts each file once into a spatially sorted copy (.tsre.osm.pbf) next to it. Subdirectories are not read."
                QT_TRID_NOOP("settings.core.paths.osm.data.description")).inGroup("maps").inSubgroup("geodata"),
        "", "", "OSM data", false, "direct");
    ADD(SettingsDefinition::string("geo.osm.originalAfterConversion", "keep", SettingType::Enum)
            .withNameId(
                //% "Downloaded OSM file after conversion"
                QT_TRID_NOOP("settings.geo.osm.original.after.conversion.name")).withDescriptionId(
                //% "Keep the downloaded .osm.pbf next to its converted copy, or delete it once the conversion has finished. The converted copy has the same content and is used for everything; deleting saves about half of the space."
                QT_TRID_NOOP("settings.geo.osm.original.after.conversion.description"))
            .withOptions(choices({{"keep",
                //% "Keep both files"
                QT_TRID_NOOP("settings.geo.osm.original.after.conversion.option.keep")}, {"delete",
                //% "Delete the download"
                QT_TRID_NOOP("settings.geo.osm.original.after.conversion.option.delete")}}))
            .inGroup("maps").inSubgroup("geodata"),
        "", "", "OSM data", false, "action-time");
    QString elevationCatalogueError;
    const auto elevationCatalogue = Elevation::datasets(elevationCatalogueError);
    const QString defaultElevationSource = Elevation::defaultFileSourceId(elevationCatalogue);
    const QString defaultElevationFallback = Elevation::defaultFallbackSourceId(elevationCatalogue);
    if (!elevationCatalogueError.isEmpty()) qWarning().noquote() << elevationCatalogueError;
    ADD(SettingsDefinition::string("geo.elevation.source", defaultElevationSource, SettingType::Enum)
            .withNameId(
                //% "Terrain elevation source"
                QT_TRID_NOOP("settings.geo.elevation.source.name")).withDescriptionId(
                //% "Source for manual and automatic terrain elevation. Missing coverage uses the selected fallback."
                QT_TRID_NOOP("settings.geo.elevation.source.description"))
            .withOptionsProvider([] {
                QVector<SettingOption> result;
                QString error;
                for (const auto &dataset : Elevation::datasets(error))
                    result.push_back({dataset.id, {}, dataset.name});
                if (!error.isEmpty()) qWarning().noquote() << error;
                return result;
            }).asReference()
            .inGroup("maps").inSubgroup("geodata"),
        "", "", "Terrain elevation", false, "generation-time");
    ADD(SettingsDefinition::string("geo.elevation.fallback", defaultElevationFallback, SettingType::Enum)
            .withNameId(
                //% "Terrain elevation fallback"
                QT_TRID_NOOP("settings.geo.elevation.fallback.name")).withDescriptionId(
                //% "Approved secondary source used for missing coverage or NoData. If both sources fail, elevation generation remains unresolved."
                QT_TRID_NOOP("settings.geo.elevation.fallback.description"))
            .withOptionsProvider([] {
                QVector<SettingOption> result;
                QString error;
                for (const auto &dataset : Elevation::datasets(error))
                    if (dataset.fallbackApproved)
                        result.push_back({dataset.id, {}, dataset.name});
                if (!error.isEmpty()) qWarning().noquote() << error;
                return result;
            }).asReference()
            .inGroup("maps").inSubgroup("geodata"),
        "", "", "Terrain elevation", false, "generation-time");
    QString imageryCatalogueError;
    const auto imageryCatalogue = Imagery::datasets(imageryCatalogueError);
    const QString defaultImagerySource = Imagery::defaultDetailedSourceId(imageryCatalogue);
    if (!imageryCatalogueError.isEmpty()) qWarning().noquote() << imageryCatalogueError;
    ADD(SettingsDefinition::string("geo.imagery.source", defaultImagerySource, SettingType::Enum)
            .withNameId(
                //% "Terrain imagery source"
                QT_TRID_NOOP("settings.geo.imagery.source.name")).withDescriptionId(
                //% "Source used by Load Imagery for detailed terrain. Distant terrain uses an approved source without replacing this saved choice."
                QT_TRID_NOOP("settings.geo.imagery.source.description"))
            .withOptionsProvider([] {
                QVector<SettingOption> result;
                QString error;
                for (const auto &dataset : Imagery::datasets(error))
                    result.push_back({dataset.id, {}, dataset.name});
                if (!error.isEmpty()) qWarning().noquote() << error;
                return result;
            }).asReference()
            .inGroup("maps").inSubgroup("imagery"),
        "", "", "Terrain imagery", false, "generation-time");
    ADD(SettingsDefinition::string("core.startup.route", "")
            .withNameId(
                //% "Startup route"
                QT_TRID_NOOP("settings.core.startup.route.name")).withDescriptionId(
                //% "Default route directory opened at startup; route selection can replace it for the current session."
                QT_TRID_NOOP("settings.core.startup.route.description")).inGroup("content").inSubgroup("routeStartup"),
        "routeName", "Game::route", "Route selection", false, "startup-default");
    ADD(SettingsDefinition::boolean("core.startup.useTilePosition", false)
            .withNameId(
                //% "Use startup tile position"
                QT_TRID_NOOP("settings.core.startup.use.tile.position.name")).withDescriptionId(
                //% "Start the Route Editor camera at the configured tile coordinates. When disabled, use the route's normal starting position."
                QT_TRID_NOOP("settings.core.startup.use.tile.position.description")).inGroup("content").inSubgroup("routeStartup"),
        "", "", "Route Editor startup", false, "startup");
    ADD(SettingsDefinition::integer("core.startup.tileX", 0)
            .withNameId(
                //% "Startup tile X"
                QT_TRID_NOOP("settings.core.startup.tile.x.name")).withDescriptionId(
                //% "World tile X coordinate used for the initial Route Editor camera position when both startup tile coordinates are provided."
                QT_TRID_NOOP("settings.core.startup.tile.x.description")).withRange(-32768, 32767, 1).inGroup("content").inSubgroup("routeStartup"),
        "startTileX", "Game::startTileX", "Route Editor startup", false, "startup");
    ADD(SettingsDefinition::integer("core.startup.tileZ", 0)
            .withNameId(
                //% "Startup tile Z"
                QT_TRID_NOOP("settings.core.startup.tile.z.name")).withDescriptionId(
                //% "World tile Z coordinate used for the initial Route Editor camera position; the legacy file calls it startTileY."
                QT_TRID_NOOP("settings.core.startup.tile.z.description")).withRange(-32768, 32767, 1).inGroup("content").inSubgroup("routeStartup"),
        "startTileY", "Game::startTileY", "Route Editor startup", false, "startup");
    ADD(SettingsDefinition::string("core.startup.camera", "", SettingType::String)
            .withNameId(
                //% "Startup camera"
                QT_TRID_NOOP("settings.core.startup.camera.name")).withDescriptionId(
                //% "Initial Route Editor camera as tileX,tileZ,x,y,z,yaw,pitch: tile and position as in the navigation window, angles in degrees (yaw and pitch may be left out). Tools > Copy Camera Position copies the current one. Overrides the startup tile and the route's starting position; empty to leave them."
                QT_TRID_NOOP("settings.core.startup.camera.description")).inGroup("content").inSubgroup("routeStartup"),
        "", "", "Route Editor startup", false, "startup");
    ADD(SettingsDefinition::string("core.startup.season", "", SettingType::Enum)
            .withNameId(
                //% "Content season"
                QT_TRID_NOOP("settings.core.startup.season.name")).withDescriptionId(
                //% "Static/procedural terrain and transfers share seasonal texture fallback, including rain and snow-free Winter. Shapes retain their existing alternative-texture flags; rain textures for shapes are not implemented. Reload the route after changing season."
                QT_TRID_NOOP("settings.core.startup.season.description"))
            .withOptions(choices({{"",
                //% "Default"
                QT_TRID_NOOP("settings.core.startup.season.option.default")},
                {"SpringClear",
                //% "Spring Clear"
                QT_TRID_NOOP("settings.core.startup.season.option.spring.clear")}, {"SpringRain",
                //% "Spring Rain"
                QT_TRID_NOOP("settings.core.startup.season.option.spring.rain")}, {"SpringSnow",
                //% "Spring Snow"
                QT_TRID_NOOP("settings.core.startup.season.option.spring.snow")},
                {"SummerClear",
                //% "Summer Clear"
                QT_TRID_NOOP("settings.core.startup.season.option.summer.clear")}, {"SummerRain",
                //% "Summer Rain"
                QT_TRID_NOOP("settings.core.startup.season.option.summer.rain")}, {"SummerSnow",
                //% "Summer Snow"
                QT_TRID_NOOP("settings.core.startup.season.option.summer.snow")},
                {"AutumnClear",
                //% "Autumn Clear"
                QT_TRID_NOOP("settings.core.startup.season.option.autumn.clear")}, {"AutumnRain",
                //% "Autumn Rain"
                QT_TRID_NOOP("settings.core.startup.season.option.autumn.rain")}, {"AutumnSnow",
                //% "Autumn Snow"
                QT_TRID_NOOP("settings.core.startup.season.option.autumn.snow")},
                {"WinterClear",
                //% "Winter Clear"
                QT_TRID_NOOP("settings.core.startup.season.option.winter.clear")}, {"WinterRain",
                //% "Winter Rain"
                QT_TRID_NOOP("settings.core.startup.season.option.winter.rain")}, {"WinterSnow",
                //% "Winter Snow"
                QT_TRID_NOOP("settings.core.startup.season.option.winter.snow")}}))
            .inGroup("content").inSubgroup("routeStartup").applies("routeReload").asAdvanced(),
        "season", "Game::season", "Route content session", true, "route-reload");

    order = 0;
    ADD(SettingsDefinition::boolean("core.startup.createMissingRoute", false)
            .withNameId(
                //% "Create missing startup route"
                QT_TRID_NOOP("settings.core.startup.create.missing.route.name")).withDescriptionId(
                //% "Create a new route when the configured startup route directory does not exist."
                QT_TRID_NOOP("settings.core.startup.create.missing.route.description")).inGroup("content").inSubgroup("routeStartup"),
        "createNewIfNotExist", "Game::createNewRoutes", "Route", false, "startup");
    ADD(SettingsDefinition::boolean("core.route.saving.enabled", true)
            .withNameId(
                //% "Enable route writes"
                QT_TRID_NOOP("settings.core.route.saving.enabled.name")).withDescriptionId(
                //% "Master permission for saving route, terrain, world, and related files."
                QT_TRID_NOOP("settings.core.route.saving.enabled.description")).inGroup("advanced").inSubgroup("safetyRecovery").asAdvanced(),
        "writeEnabled", "Game::writeEnabled", "Route", true, "hot-cache");
    ADD(SettingsDefinition::boolean("core.route.saving.trackDatabase", true)
            .withNameId(
                //% "Write track databases"
                QT_TRID_NOOP("settings.core.route.saving.track.database.name")).withDescriptionId(
                //% "Recommended: enabled. Disabling TrackDB and RoadDB writes is intended only for special recovery or inspection work and is unsafe during normal editing: other route files may still be saved, leaving the route databases inconsistent with them. Route validation can temporarily suspend database writes after a serious error."
                QT_TRID_NOOP("settings.core.route.saving.track.database.description")).inGroup("advanced").inSubgroup("safetyRecovery").asAdvanced(),
        "writeTDB", "Game::writeTDB", "Route/TDB", true, "session-safety-state");
    ADD(SettingsDefinition::boolean("core.editing.deleteTrackWatermarks", false)
            .withNameId(
                //% "Omit track watermarks when saving"
                QT_TRID_NOOP("settings.core.editing.delete.track.watermarks.name")).withDescriptionId(
                //% "Do not serialize legacy track watermark objects into world files. Intended only for route diagnostics or recovery."
                QT_TRID_NOOP("settings.core.editing.delete.track.watermarks.description")).inGroup("advanced").inSubgroup("safetyRecovery").asAdvanced(),
        "deleteTrWatermarks", "Game::deleteTrWatermarks", "TrWatermarkObj", false, "save-time");
    ADD(SettingsDefinition::boolean("core.editing.deleteViewDbSpheres", false)
            .withNameId(
                //% "Omit ViewDB spheres when saving"
                QT_TRID_NOOP("settings.core.editing.delete.view.db.spheres.name")).withDescriptionId(
                //% "Do not serialize legacy ViewDB sphere records into world files. Intended only for route diagnostics or recovery."
                QT_TRID_NOOP("settings.core.editing.delete.view.db.spheres.description")).inGroup("advanced").inSubgroup("safetyRecovery").asAdvanced(),
        "deleteViewDbSpheres", "Game::deleteViewDbSpheres", "Tile", false, "save-time");
    ADD(SettingsDefinition::boolean("core.editing.leaveTrackShapeAfterDelete", false)
            .withNameId(
                //% "Keep track shape after deleting database item"
                QT_TRID_NOOP("settings.core.editing.leave.track.shape.after.delete.name")).withDescriptionId(
                //% "Leave the visible world track object after deleting its TrackDB entry."
                QT_TRID_NOOP("settings.core.editing.leave.track.shape.after.delete.description")).inGroup("editing").inSubgroup("objects"),
        "leaveTrackShapeAfterDelete", "Game::leaveTrackShapeAfterDelete", "RouteEditorGLWidget", false, "action-time");
    ADD(SettingsDefinition::boolean("core.route.validation.autoFix", false)
            .withNameId(
                //% "Automatically fix supported errors"
                QT_TRID_NOOP("settings.core.route.validation.auto.fix.name")).withDescriptionId(
                //% "Permit Tile and TrackDB validation to apply supported repairs while loading route data."
                QT_TRID_NOOP("settings.core.route.validation.auto.fix.description")).inGroup("content").inSubgroup("savingRecovery").asAdvanced(),
        "autoFix", "Game::autoFix", "Tile/TDB", false, "load-time");
    ADD(SettingsDefinition::string("core.interface.routeEditor.mapPalette", "light")
            .withNameId(
                //% "Map mode colours"
                QT_TRID_NOOP("settings.core.interface.route.editor.map.palette.name")).withDescriptionId(
                //% "Colour palette of the Route Editor's map mode: light, dark, or the name of a palette file (name.json) in the map-palettes folder of the configuration directory."
                QT_TRID_NOOP("settings.core.interface.route.editor.map.palette.description")).inGroup("interface").inSubgroup("routeEditor"),
        "mapPalette", "Game::mapPalette", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::integer("core.interface.routeEditor.recentItemLimit", 11)
            .withNameId(
                //% "Recent placement item limit"
                QT_TRID_NOOP("settings.core.interface.route.editor.recent.item.limit.name")).withDescriptionId(
                //% "Maximum number of recently used object-placement items shown by Route Editor object tools."
                QT_TRID_NOOP("settings.core.interface.route.editor.recent.item.limit.description")).withRange(0, 100, 1).inGroup("interface").inSubgroup("routeEditor"),
        "numRecentItems", "Game::numRecentItems", "ObjTools", false, "ui-construction");
    ADD(SettingsDefinition::boolean("core.editing.sortTileObjects", true)
            .withNameId(
                //% "Sort tile objects when saving"
                QT_TRID_NOOP("settings.core.editing.sort.tile.objects.name")).withDescriptionId(
                //% "Write world objects grouped by detail level. Disabling this is intended only for diagnostics or examination of old route files."
                QT_TRID_NOOP("settings.core.editing.sort.tile.objects.description")).inGroup("advanced").inSubgroup("safetyRecovery").asAdvanced(),
        "sortTileObjects", "Game::sortTileObjects", "Tile", false, "save-time");
    ADD(SettingsDefinition::stringList("core.editing.objectsToRemove")
            .withNameId(
                //% "Object types to remove while validating"
                QT_TRID_NOOP("settings.core.editing.objects.to.remove.name")).withDescriptionId(
                //% "Colon-separated legacy world-object type names removed by Tile error checking. This is destructive and intended only for controlled route recovery work."
                QT_TRID_NOOP("settings.core.editing.objects.to.remove.description")).inGroup("advanced").inSubgroup("safetyRecovery").asAdvanced(),
        "objectsToRemove", "Game::objectsToRemove", "Tile", false, "load-time");

    order = 0;
    ADD(SettingsDefinition::floating("core.camera.fieldOfView", 55.0)
            .withNameId(
                //% "Field of view"
                QT_TRID_NOOP("settings.core.camera.field.of.view.name")).withDescriptionId(
                //% "Vertical perspective field of view used by Route Editor cameras."
                QT_TRID_NOOP("settings.core.camera.field.of.view.description")).withRange(1, 179, 1).withUnit("degrees").inGroup("camera").inSubgroup("view"),
        "cameraFov", "Game::cameraFov", "Camera", true, "cached");
    ADD(SettingsDefinition::floating("core.camera.speed.minimum", 1.0)
            .withNameId(
                //% "Slow movement speed"
                QT_TRID_NOOP("settings.core.camera.speed.minimum.name")).withDescriptionId(
                //% "Camera translation speed selected while the slow-movement modifier is held."
                QT_TRID_NOOP("settings.core.camera.speed.minimum.description")).withRange(0.01, 1000, 0.1).inGroup("camera").inSubgroup("movement"),
        "cameraSpeedMin", "Game::cameraSpeedMin", "Camera", true, "cached");
    ADD(SettingsDefinition::floating("core.camera.speed.standard", 3.0)
            .withNameId(
                //% "Standard movement speed"
                QT_TRID_NOOP("settings.core.camera.speed.standard.name")).withDescriptionId(
                //% "Normal camera translation speed."
                QT_TRID_NOOP("settings.core.camera.speed.standard.description")).withRange(0.01, 1000, 0.1).inGroup("camera").inSubgroup("movement"),
        "cameraSpeedStd", "Game::cameraSpeedStd", "Camera", true, "cached");
    ADD(SettingsDefinition::floating("core.camera.speed.maximum", 40.0)
            .withNameId(
                //% "Fast movement speed"
                QT_TRID_NOOP("settings.core.camera.speed.maximum.name")).withDescriptionId(
                //% "Camera translation speed selected while the fast-movement modifier is held."
                QT_TRID_NOOP("settings.core.camera.speed.maximum.description")).withRange(0.01, 5000, 1).inGroup("camera").inSubgroup("movement"),
        "cameraSpeedMax", "Game::cameraSpeedMax", "Camera", true, "cached");
    ADD(SettingsDefinition::floating("core.camera.mouseSensitivity", 1.0)
            .withNameId(
                //% "Mouse look sensitivity"
                QT_TRID_NOOP("settings.core.camera.mouse.sensitivity.name")).withDescriptionId(
                //% "Multiplier applied to mouse-driven camera rotation."
                QT_TRID_NOOP("settings.core.camera.mouse.sensitivity.description")).withRange(0.01, 10, 0.05).inGroup("camera").inSubgroup("input"),
        "mouseSpeed", "Game::mouseSpeed", "Camera", true, "cached");
    ADD(SettingsDefinition::boolean("core.camera.stickToTerrain", false)
            .withNameId(
                //% "Stick camera to terrain"
                QT_TRID_NOOP("settings.core.camera.stick.to.terrain.name")).withDescriptionId(
                //% "Keep the free camera above the terrain surface while it moves."
                QT_TRID_NOOP("settings.core.camera.stick.to.terrain.description")).inGroup("camera").inSubgroup("movement"),
        "cameraStickToTerrain", "Game::cameraStickToTerrain", "Camera", true, "cached");
    ADD(SettingsDefinition::boolean("core.camera.useNumericKeypad", false)
            .withNameId(
                //% "Use numeric keypad controls"
                QT_TRID_NOOP("settings.core.camera.use.numeric.keypad.name")).withDescriptionId(
                //% "Enable the Route Editor's numeric-keypad camera bindings."
                QT_TRID_NOOP("settings.core.camera.use.numeric.keypad.description")).inGroup("camera").inSubgroup("input"),
        "usenNumPad", "Game::usenNumPad", "Camera", true, "cached");

    order = 0;
    ADD(SettingsDefinition::integer("core.rendering.tileRadius", 2)
            .withNameId(
                //% "Tile rendering radius"
                QT_TRID_NOOP("settings.core.rendering.tile.radius.name")).withDescriptionId(
                //% "Number of full 2048 m world tiles loaded and rendered outward from the camera tile. The visible square is (2 x radius + 1) tiles wide; very large debug values can require extreme memory and processing time."
                QT_TRID_NOOP("settings.core.rendering.tile.radius.description")).withRange(0, 128, 1).withUnit("tiles").inGroup("rendering").inSubgroup("visibility"),
        "tileLod", "Game::tileLod", "Renderer", true, "cached");
    ADD(SettingsDefinition::floating("core.rendering.objectLodDistance", 3000.0)
            .withNameId(
                //% "Object visibility distance"
                QT_TRID_NOOP("settings.core.rendering.object.lod.distance.name")).withDescriptionId(
                //% "Far clipping and culling distance for ordinary route objects and terrain patches."
                QT_TRID_NOOP("settings.core.rendering.object.lod.distance.description")).withRange(100, 200000, 100).withUnit("m").inGroup("rendering").inSubgroup("visibility"),
        "objectLod", "Game::objectLod", "RouteEditor renderer", true, "hot-cache");
    ADD(SettingsDefinition::integer("core.rendering.lodBias", 0)
            .withNameId(
                //% "Level of detail bias"
                QT_TRID_NOOP("settings.core.rendering.lod.bias.name")).withDescriptionId(
                //% "Where shapes change their level of detail, as Open Rails' LOD bias: above 0 more detail farther away, below 0 less detail nearer (for weaker hardware). 100: always the most detailed level; -100: always the least detailed (tree impostors)."
                QT_TRID_NOOP("settings.core.rendering.lod.bias.description")).withRange(-100, 100, 1).withUnit("%").inGroup("rendering").inSubgroup("visibility"),
        "", "", "ShapeLod", false, "hot-cache");
    ADD(SettingsDefinition::enumeration("core.rendering.humanQuality", 2)
            .withNameId(
                //% "People quality"
                QT_TRID_NOOP("settings.core.rendering.human.quality.name")).withDescriptionId(
                //% "How animated people are drawn: how many of the nearest move on their own every frame, how far their full shapes reach before flat pictures of them (impostors) take over, from how many directions those pictures are made, and whether people farther off cast shadows. Lower quality draws more people as pictures, never fewer people."
                QT_TRID_NOOP("settings.core.rendering.human.quality.description"))
            .withOptions(numericChoices({{0,
                //% "Low"
                QT_TRID_NOOP("settings.core.rendering.human.quality.option.low")}, {1,
                //% "Medium"
                QT_TRID_NOOP("settings.core.rendering.human.quality.option.medium")}, {2,
                //% "High"
                QT_TRID_NOOP("settings.core.rendering.human.quality.option.high")}, {3,
                //% "Ultra"
                QT_TRID_NOOP("settings.core.rendering.human.quality.option.ultra")}})).inGroup("rendering").inSubgroup("visibility"),
        "", "", "Humans::Crowd", false, "hot-cache");
    ADD(SettingsDefinition::integer("core.rendering.objectLoading.targetTokens", 10)
            .withNameId(
                //% "Object loading budget target"
                QT_TRID_NOOP("settings.core.rendering.object.loading.target.tokens.name")).withDescriptionId(
                //% "Pace of loading on the main thread: forests, transfers, and shapes when threaded shape loading is off. Each load takes two tokens; rendering adds two per update up to this level."
                QT_TRID_NOOP("settings.core.rendering.object.loading.target.tokens.description")).withRange(0, 10000, 1).inGroup("rendering").inSubgroup("visibility").applies("dynamic").asAdvanced(),
        "maxObjLag", "Game::maxObjLag", "Shape loading scheduler", true, "hot-cache");
    ADD(SettingsDefinition::boolean("core.rendering.threadedShapeLoading", true)
            .withNameId(
                //% "Threaded shape loading"
                QT_TRID_NOOP("settings.core.rendering.threaded.shape.loading.name")).withDescriptionId(
                //% "Load shapes (MSTS and glTF) on worker threads. Off: shapes load on the main thread, paced by the object loading budget. Either way, the first view of a route and the view after a camera jump are shown with their shapes loaded. Applies after a restart."
                QT_TRID_NOOP("settings.core.rendering.threaded.shape.loading.description")).inGroup("rendering").inSubgroup("visibility"),
        "", "", "ShapeLoader", false, "startup");
    ADD(SettingsDefinition::integer("core.rendering.objectLoading.parallelShapes", 4)
            .withNameId(
                //% "Shapes loaded at once"
                QT_TRID_NOOP("settings.core.rendering.object.loading.parallel.shapes.name")).withDescriptionId(
                //% "Shapes loading at once on worker threads when threaded shape loading is on. Applies after a restart."
                QT_TRID_NOOP("settings.core.rendering.object.loading.parallel.shapes.description")).withRange(1, 32, 1).inGroup("rendering").inSubgroup("visibility").asAdvanced(),
        "", "", "ShapeLoader", false, "startup");
    ADD(SettingsDefinition::integer("core.rendering.objectLoading.uploadBudgetMs", 4)
            .withNameId(
                //% "GPU upload time per frame (ms)"
                QT_TRID_NOOP("settings.core.rendering.object.loading.upload.budget.name")).withDescriptionId(
                //% "Time a frame may spend making the textures and meshes of newly loaded objects; the rest waits for the next frames, and those objects appear a little later instead of the frame stuttering. Terrain, the first view and the view after a camera jump are not limited. 0: no limit. Applies after a restart."
                QT_TRID_NOOP("settings.core.rendering.object.loading.upload.budget.description")).withRange(0, 50, 1).inGroup("rendering").inSubgroup("visibility").asAdvanced(),
        "", "", "Renderer", false, "startup");
    ADD(SettingsDefinition::integer("core.rendering.displayRedraws", 2)
            .withNameId(
                //% "Display redraws per frame"
                QT_TRID_NOOP("settings.core.rendering.display.redraws.name")).withDescriptionId(
                //% "Displays on route objects (timetables, clocks) drawn again in one frame at most, one of them loaded; the others due wait for the next frames, those waiting longest first, nearer ones before farther ones."
                QT_TRID_NOOP("settings.core.rendering.display.redraws.description")).withRange(1, 32, 1).inGroup("rendering").inSubgroup("visibility").applies("dynamic").asAdvanced(),
        "", "", "RouteDisplays", false, "direct");
    ADD(SettingsDefinition::integer("core.rendering.displayKeepUnseen", 60)
            .withNameId(
                //% "Display textures kept out of view (s)"
                QT_TRID_NOOP("settings.core.rendering.display.keep.unseen.name")).withDescriptionId(
                //% "A display's texture (timetables, clocks on route objects and trains) is freed when none of its displays has been drawn for this long: out of view or far away. It is drawn again when one comes back, its document still loaded. 0: kept while the route is open."
                QT_TRID_NOOP("settings.core.rendering.display.keep.unseen.description")).withRange(0, 3600, 10).inGroup("rendering").inSubgroup("visibility").applies("dynamic").asAdvanced(),
        "", "", "RouteDisplays", false, "direct");
    ADD(SettingsDefinition::integer("core.rendering.textureMemoryBudget", 0)
            .withNameId(
                //% "Texture memory budget (MB)"
                QT_TRID_NOOP("settings.core.rendering.texture.memory.budget.name")).withDescriptionId(
                //% "Memory for textures: on the GPU, and loaded ones waiting for their first draw. Above it, the textures unused the longest are released and load again when they are needed. Edited textures are always kept. 0: automatic, with a discrete GPU 60% of its memory (1 to 16 GB), else an eighth of the installed memory (1 to 4 GB). Applies after a restart."
                QT_TRID_NOOP("settings.core.rendering.texture.memory.budget.description")).withRange(0, 32768, 256).inGroup("rendering").inSubgroup("visibility").asAdvanced(),
        "", "", "TexLib", false, "startup");
    ADD(SettingsDefinition::string("core.rendering.terrainMesh", "paged", SettingType::Enum)
            .withNameId(
                //% "Terrain mesh backend"
                QT_TRID_NOOP("settings.core.rendering.terrain.mesh.name")).withDescriptionId(
                //% "Select the precomputed legacy terrain mesh or the experimental GPU-oriented paged terrain mesh. A route reload is required."
                QT_TRID_NOOP("settings.core.rendering.terrain.mesh.description"))
            .withOptions(choices({{"legacy",
                //% "Precomputed / Legacy"
                QT_TRID_NOOP("settings.core.rendering.terrain.mesh.option.legacy")}, {"paged",
                //% "On GPU / Experimental"
                QT_TRID_NOOP("settings.core.rendering.terrain.mesh.option.paged")}})).inGroup("rendering").inSubgroup("pipeline").applies("routeReload").asAdvanced(),
        "terrainMesh", "Game::terrainMeshMode", "Terrain renderer", true, "route-reload");
    ADD(SettingsDefinition::string("core.rendering.backend", "qrhi", SettingType::Enum)
            .withNameId(
                //% "Renderer"
                QT_TRID_NOOP("settings.core.rendering.backend.name")).withDescriptionId(
                //% "The QRhi renderer (Vulkan, with glow, local lights and tone mapping), or the OpenGL renderer. Where Vulkan is not available the QRhi renderer falls back to the OpenGL renderer. Applies after a restart."
                QT_TRID_NOOP("settings.core.rendering.backend.description.qrhi.default"))
            .withOptions(choices({{"opengl",
                //% "OpenGL"
                QT_TRID_NOOP("settings.core.rendering.backend.option.opengl")}, {"qrhi",
                //% "QRhi (Vulkan)"
                QT_TRID_NOOP("settings.core.rendering.backend.option.qrhi.vulkan")}})).inGroup("rendering").inSubgroup("pipeline").asAdvanced(),
        "renderBackend", "Game::renderBackend", "RouteEditorGLWidget", false, "renderer-restart");
    ADD(SettingsDefinition::string("core.rendering.rhiApi", "auto", SettingType::Enum)
            .withNameId(
                //% "QRhi graphics API"
                QT_TRID_NOOP("settings.core.rendering.rhi.api.name")).withDescriptionId(
                //% "Graphics API of the QRhi renderer. Automatic uses Vulkan; without Vulkan the editor uses the OpenGL renderer. OpenGL runs the QRhi renderer on OpenGL, slower than the OpenGL renderer for now. Applies after a restart."
                QT_TRID_NOOP("settings.core.rendering.rhi.api.description"))
            .withOptions(choices({{"auto",
                //% "Automatic"
                QT_TRID_NOOP("settings.core.rendering.rhi.api.option.auto")}, {"vulkan",
                //% "Vulkan"
                QT_TRID_NOOP("settings.core.rendering.rhi.api.option.vulkan")}, {"opengl",
                //% "OpenGL"
                QT_TRID_NOOP("settings.core.rendering.rhi.api.option.opengl")}})).inGroup("rendering").inSubgroup("pipeline").asAdvanced(),
        "rhiApi", "Game::rhiApi", "RouteEditorGLWidget", false, "renderer-restart");
    ADD(SettingsDefinition::boolean("core.rendering.shapeTextures.mipmaps", true)
            .withNameId(
                //% "Mipmaps on shape textures"
                QT_TRID_NOOP("settings.core.rendering.shape.textures.mipmaps.name")).withDescriptionId(
                //% "Sample shape textures through mipmaps: no shimmer at a distance, usually less GPU time, a little softer (anisotropic filtering keeps surfaces at a slant sharp). Off: their full-size image only. Applies after a restart."
                QT_TRID_NOOP("settings.core.rendering.shape.textures.mipmaps.description")).inGroup("rendering").inSubgroup("textures"),
        "", "", "Texture", false, "startup");
    ADD(SettingsDefinition::string("core.rendering.shapeTextures.mipmapSource", "improve", SettingType::Enum)
            .withNameId(
                //% "Shape texture mipmaps from"
                QT_TRID_NOOP("settings.core.rendering.shape.textures.mipmap.source.name")).withDescriptionId(
                //% "Where the mipmaps of shape textures come from, with mipmaps on. The file's own: as their authors made them, some of them ugly; made only where a file has none. Made again: from the full image, colours mixed as light, alpha-tested leaves and fences as dense at a distance as close up. Improved: the file's own where they look like the full image made smaller, made again from the first that does not. Made again and improved take extra time as textures load (decoding and encoding compressed textures). Applies after a restart."
                QT_TRID_NOOP("settings.core.rendering.shape.textures.mipmap.source.description"))
            .withOptions(choices({{"file",
                //% "The file's own"
                QT_TRID_NOOP("settings.core.rendering.shape.textures.mipmap.source.option.file")}, {"regenerate",
                //% "Made again"
                QT_TRID_NOOP("settings.core.rendering.shape.textures.mipmap.source.option.regenerate")}, {"improve",
                //% "Improved"
                QT_TRID_NOOP("settings.core.rendering.shape.textures.mipmap.source.option.improve")}})).inGroup("rendering").inSubgroup("textures"),
        "", "", "Texture", false, "startup");
    ADD(SettingsDefinition::floating("core.rendering.textureLodBias", 0.0)
            .withNameId(
                //% "Texture sharpness bias"
                QT_TRID_NOOP("settings.core.rendering.texture.lod.bias.name")).withDescriptionId(
                //% "Shifts which mipmap level textures use: below 0 sharper at a distance (some shimmer), above 0 softer. QRhi renderer. Applies after a restart."
                QT_TRID_NOOP("settings.core.rendering.texture.lod.bias.description")).withRange(-2, 2, 0.25).inGroup("rendering").inSubgroup("textures"),
        "", "", "Texture", false, "startup");
    ADD(SettingsDefinition::enumeration("core.rendering.anisotropicFiltering", 16)
            .withNameId(
                //% "Anisotropic filtering"
                QT_TRID_NOOP("settings.core.rendering.anisotropic.filtering.name")).withDescriptionId(
                //% "Keeps textures sharp on surfaces seen at a slant (track, ground, platforms), which mipmaps blur. QRhi with Vulkan, the default; a graphics driver's forced setting does not reach it. Applies after a restart."
                QT_TRID_NOOP("settings.core.rendering.anisotropic.filtering.description"))
            .withOptions(numericChoices({{1,
                //% "Off"
                QT_TRID_NOOP("settings.core.rendering.anisotropic.filtering.option.1")}, {2,
                //% "2x"
                QT_TRID_NOOP("settings.core.rendering.anisotropic.filtering.option.2")}, {4,
                //% "4x"
                QT_TRID_NOOP("settings.core.rendering.anisotropic.filtering.option.4")}, {8,
                //% "8x"
                QT_TRID_NOOP("settings.core.rendering.anisotropic.filtering.option.8")}, {16,
                //% "16x"
                QT_TRID_NOOP("settings.core.rendering.anisotropic.filtering.option.16")}})).inGroup("rendering").inSubgroup("textures"),
        "", "", "RhiRenderer", false, "startup");
    ADD(SettingsDefinition::boolean("core.rendering.threadedTextureLoading", true)
            .withNameId(
                //% "Threaded texture loading"
                QT_TRID_NOOP("settings.core.rendering.threaded.texture.loading.name")).withDescriptionId(
                //% "Load textures (ACE, DDS and images such as PNG and JPEG) on worker threads."
                QT_TRID_NOOP("settings.core.rendering.threaded.texture.loading.description")).inGroup("rendering").inSubgroup("textures"),
        "textureLoaderThreaded", "Game::textureLoaderThreaded", "AceLib/DdsLib/ImageLib", true, "startup-cache");
    ADD(SettingsDefinition::enumeration("core.rendering.textureDownscaleFactor", 1)
            .withNameId(
                //% "Texture downscale factor"
                QT_TRID_NOOP("settings.core.rendering.texture.downscale.factor.name")).withDescriptionId(
                //% "Divide loaded ACE texture width and height by this factor; 1 preserves the source dimensions."
                QT_TRID_NOOP("settings.core.rendering.texture.downscale.factor.description"))
            .withOptions(numericChoices({{1,
                //% "Original size"
                QT_TRID_NOOP("settings.core.rendering.texture.downscale.factor.option.1")}, {2,
                //% "1/2"
                QT_TRID_NOOP("settings.core.rendering.texture.downscale.factor.option.2")}, {4,
                //% "1/4"
                QT_TRID_NOOP("settings.core.rendering.texture.downscale.factor.option.4")}, {8,
                //% "1/8"
                QT_TRID_NOOP("settings.core.rendering.texture.downscale.factor.option.8")}, {16,
                //% "1/16"
                QT_TRID_NOOP("settings.core.rendering.texture.downscale.factor.option.16")}})).inGroup("rendering").inSubgroup("textures"),
        "textureQuality", "Game::textureQuality", "AceLib", true, "texture-load-time");
    ADD(SettingsDefinition::enumeration("core.rendering.antiAliasingSamples", 0)
            .withNameId(
                //% "Anti-aliasing samples"
                QT_TRID_NOOP("settings.core.rendering.anti.aliasing.samples.name")).withDescriptionId(
                //% "OpenGL multisample count requested before the application and rendering contexts are created; support depends on the graphics driver."
                QT_TRID_NOOP("settings.core.rendering.anti.aliasing.samples.description"))
            .withOptions(numericChoices({{0,
                //% "Disabled"
                QT_TRID_NOOP("settings.core.rendering.anti.aliasing.samples.option.0")}, {2,
                //% "2x"
                QT_TRID_NOOP("settings.core.rendering.anti.aliasing.samples.option.2")}, {4,
                //% "4x"
                QT_TRID_NOOP("settings.core.rendering.anti.aliasing.samples.option.4")}, {8,
                //% "8x"
                QT_TRID_NOOP("settings.core.rendering.anti.aliasing.samples.option.8")}, {16,
                //% "16x"
                QT_TRID_NOOP("settings.core.rendering.anti.aliasing.samples.option.16")}})).inGroup("rendering").inSubgroup("shadows"),
        "AASamples", "Game::AASamples", "Renderer", false, "startup");
    ADD(SettingsDefinition::enumeration("core.rendering.antiAliasing", 0)
            .withNameId(
                //% "Anti-aliasing"
                QT_TRID_NOOP("settings.core.rendering.anti.aliasing.name")).withDescriptionId(
                //% "Smooths thin wires, rails, foliage and fences: each frame is drawn a fraction of a pixel apart and blended with the last frames where each surface was (TAA). Graphics card time, not processor time. QRhi renderer. Applies after a restart."
                QT_TRID_NOOP("settings.core.rendering.anti.aliasing.description"))
            .withOptions(numericChoices({{0,
                //% "Off"
                QT_TRID_NOOP("settings.core.rendering.anti.aliasing.option.0")}, {1,
                //% "TAA"
                QT_TRID_NOOP("settings.core.rendering.anti.aliasing.option.1")}})).inGroup("rendering").inSubgroup("shadows"),
        "", "", "RhiRenderer", false, "startup");
    ADD(SettingsDefinition::boolean("core.rendering.shadows.enabled", true)
            .withNameId(
                //% "Enable shadows"
                QT_TRID_NOOP("settings.core.rendering.shadows.enabled.name")).withDescriptionId(
                //% "Render Route Editor shadow passes. The legacy integer was only tested as greater than zero; Consist Editor and Shape Viewer disable shadows for their sessions."
                QT_TRID_NOOP("settings.core.rendering.shadows.enabled.description")).inGroup("rendering").inSubgroup("shadows"),
        "shadowsEnabled", "Game::shadowsEnabled", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::enumeration("core.rendering.shadow.primaryMapSize", 2048)
            .withNameId(
                //% "Near shadow-map size"
                QT_TRID_NOOP("settings.core.rendering.shadow.primary.map.size.name")).withDescriptionId(
                //% "Width and height of the near shadow depth texture (about 160 m around the camera) created when the Route Editor renderer initializes; the middle one's too unless it has its own size."
                QT_TRID_NOOP("settings.core.rendering.shadow.primary.map.size.description"))
            .withOptions(numericChoices({{256,
                //% "256 px"
                QT_TRID_NOOP("settings.core.rendering.shadow.primary.map.size.option.256")}, {512,
                //% "512 px"
                QT_TRID_NOOP("settings.core.rendering.shadow.primary.map.size.option.512")}, {1024,
                //% "1024 px"
                QT_TRID_NOOP("settings.core.rendering.shadow.primary.map.size.option.1024")}, {2048,
                //% "2048 px"
                QT_TRID_NOOP("settings.core.rendering.shadow.primary.map.size.option.2048")}, {4096,
                //% "4096 px"
                QT_TRID_NOOP("settings.core.rendering.shadow.primary.map.size.option.4096")}, {8192,
                //% "8192 px"
                QT_TRID_NOOP("settings.core.rendering.shadow.primary.map.size.option.8192")}, {16384,
                //% "16384 px"
                QT_TRID_NOOP("settings.core.rendering.shadow.primary.map.size.option.16384")}})).withUnit("px").inGroup("rendering").inSubgroup("shadows"),
        "shadowMapSize", "Game::shadowMapSize", "RouteEditorGLWidget", false, "renderer-restart");
    ADD(SettingsDefinition::enumeration("core.rendering.shadow.middleMapSize", 0)
            .withNameId(
                //% "Middle shadow-map size"
                QT_TRID_NOOP("settings.core.rendering.shadow.middle.map.size.name")).withDescriptionId(
                //% "Width and height of the middle shadow depth texture (about 600 m around the camera, beyond the near one) created when the Route Editor renderer initializes. Same as near: the near map's size."
                QT_TRID_NOOP("settings.core.rendering.shadow.middle.map.size.description"))
            .withOptions(numericChoices({{0,
                //% "Same as near"
                QT_TRID_NOOP("settings.core.rendering.shadow.middle.map.size.option.0")}, {256,
                //% "256 px"
                QT_TRID_NOOP("settings.core.rendering.shadow.middle.map.size.option.256")}, {512,
                //% "512 px"
                QT_TRID_NOOP("settings.core.rendering.shadow.middle.map.size.option.512")}, {1024,
                //% "1024 px"
                QT_TRID_NOOP("settings.core.rendering.shadow.middle.map.size.option.1024")}, {2048,
                //% "2048 px"
                QT_TRID_NOOP("settings.core.rendering.shadow.middle.map.size.option.2048")}, {4096,
                //% "4096 px"
                QT_TRID_NOOP("settings.core.rendering.shadow.middle.map.size.option.4096")}, {8192,
                //% "8192 px"
                QT_TRID_NOOP("settings.core.rendering.shadow.middle.map.size.option.8192")}, {16384,
                //% "16384 px"
                QT_TRID_NOOP("settings.core.rendering.shadow.middle.map.size.option.16384")}})).withUnit("px").inGroup("rendering").inSubgroup("shadows"),
        "", "", "RouteEditorGLWidget", false, "renderer-restart");
    ADD(SettingsDefinition::enumeration("core.rendering.shadow.distantMapSize", 1024)
            .withNameId(
                //% "Distant shadow-map size"
                QT_TRID_NOOP("settings.core.rendering.shadow.distant.map.size.name")).withDescriptionId(
                //% "Width and height of the distant shadow depth texture created when the Route Editor renderer initializes."
                QT_TRID_NOOP("settings.core.rendering.shadow.distant.map.size.description"))
            .withOptions(numericChoices({{256,
                //% "256 px"
                QT_TRID_NOOP("settings.core.rendering.shadow.distant.map.size.option.256")}, {512,
                //% "512 px"
                QT_TRID_NOOP("settings.core.rendering.shadow.distant.map.size.option.512")}, {1024,
                //% "1024 px"
                QT_TRID_NOOP("settings.core.rendering.shadow.distant.map.size.option.1024")}, {2048,
                //% "2048 px"
                QT_TRID_NOOP("settings.core.rendering.shadow.distant.map.size.option.2048")}, {4096,
                //% "4096 px"
                QT_TRID_NOOP("settings.core.rendering.shadow.distant.map.size.option.4096")}, {8192,
                //% "8192 px"
                QT_TRID_NOOP("settings.core.rendering.shadow.distant.map.size.option.8192")}, {16384,
                //% "16384 px"
                QT_TRID_NOOP("settings.core.rendering.shadow.distant.map.size.option.16384")}})).withUnit("px").inGroup("rendering").inSubgroup("shadows"),
        "shadowLowMapSize", "Game::shadowLowMapSize", "RouteEditorGLWidget", false, "renderer-restart");
    // What moves (trains, animated objects) in shadow maps of its own,
    // drawn every frame over the cached static ones (task renderer 48): the
    // static maps' size divided by the value.
    ADD(SettingsDefinition::enumeration("core.rendering.shadow.dynamicMapSize", 2)
            .withNameId(
                //% "Dynamic shadows"
                QT_TRID_NOOP("settings.core.rendering.shadow.dynamic.map.size.name")).withDescriptionId(
                //% "Size of the shadow maps of what moves (trains, animated objects), drawn every frame beside the static ones: half the near, middle and distant maps' sizes, or the same (sharper moving shadows, more GPU time). The cab's shadow map follows the near one. Takes effect when the Route Editor renderer initializes."
                QT_TRID_NOOP("settings.core.rendering.shadow.dynamic.map.size.description"))
            .withOptions(numericChoices({{2,
                //% "Half size"
                QT_TRID_NOOP("settings.core.rendering.shadow.dynamic.map.size.option.2")}, {1,
                //% "Same size"
                QT_TRID_NOOP("settings.core.rendering.shadow.dynamic.map.size.option.1")}})).inGroup("rendering").inSubgroup("shadows"),
        "", "", "RouteEditorGLWidget", false, "renderer-restart");
    // The sun's shadows inside a 3D cab or a car from their own map (tasks
    // renderer 49 and 50; the user, 2026-11-24): its filter, one tap, a tent
    // over 3 texels or over 7; the map 2048 at every setting for now.
    ADD(SettingsDefinition::enumeration("core.rendering.shadow.interiorQuality", 3)
            .withNameId(
                //% "Interior shadows"
                QT_TRID_NOOP("settings.core.rendering.shadow.interior.quality.name")).withDescriptionId(
                //% "How soft the sun's shadows are inside a 3D cab or a car, which have a shadow map of their own: Low samples it once (the sharpest edges, some stepped), Medium softens the edges a little, High most, at the most GPU time. QRhi renderer."
                QT_TRID_NOOP("settings.core.rendering.shadow.interior.quality.description"))
            .withOptions(numericChoices({{1,
                //% "Low"
                QT_TRID_NOOP("settings.core.rendering.shadow.interior.quality.option.low")}, {2,
                //% "Medium"
                QT_TRID_NOOP("settings.core.rendering.shadow.interior.quality.option.medium")}, {3,
                //% "High"
                QT_TRID_NOOP("settings.core.rendering.shadow.interior.quality.option.high")}})).inGroup("rendering").inSubgroup("shadows"),
        "", "", "RouteEditorGLWidget", false, "hot-cache");
    ADD(SettingsDefinition::enumeration("core.rendering.blendedParts", 1)
            .withNameId(
                //% "Blended shape parts"
                QT_TRID_NOOP("settings.core.rendering.blended.parts.name")).withDescriptionId(
                //% "MSTS shapes mark many opaque parts as blended or alpha-tested. Draw such parts with the opaque ones when their texture has no transparent texels, so they sort correctly, receive ambient occlusion and count as cover in the sky enclosure."
                QT_TRID_NOOP("settings.core.rendering.blended.parts.description"))
            .withOptions(numericChoices({{0,
                //% "As marked in the shape"
                QT_TRID_NOOP("settings.core.rendering.blended.parts.option.0")}, {1,
                //% "Opaque when the texture is opaque"
                QT_TRID_NOOP("settings.core.rendering.blended.parts.option.1")}, {2,
                //% "Also alpha-tested when the texture alpha is on/off"
                QT_TRID_NOOP("settings.core.rendering.blended.parts.option.2")}})).inGroup("rendering").inSubgroup("pipeline"),
        "blendedParts", "Game::blendedParts", "RenderItem::drawSurface", true, "hot-cache");
    ADD(SettingsDefinition::boolean("core.rendering.environmentMap.enabled", true)
            .withNameId(
                //% "Render environment map"
                QT_TRID_NOOP("settings.core.rendering.environment.map.enabled.name")).withDescriptionId(
                //% "Render a low-resolution cube map of the surroundings from the Route Editor camera, for reflections. The Shape Viewer always uses a fixed warehouse interior."
                QT_TRID_NOOP("settings.core.rendering.environment.map.enabled.description")).inGroup("rendering").inSubgroup("reflections"),
        "environmentMap", "Game::environmentMapEnabled", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::enumeration("core.rendering.environmentMap.faceSize", 256)
            .withNameId(
                //% "Environment map face size"
                QT_TRID_NOOP("settings.core.rendering.environment.map.face.size.name")).withDescriptionId(
                //% "Width and height of each of the six cube faces. 512 px gives sharper reflections, for screenshots: each face costs about four times as much to render and the cube four times the memory."
                QT_TRID_NOOP("settings.core.rendering.environment.map.face.size.description"))
            .withOptions(numericChoices({{128,
                //% "128 px"
                QT_TRID_NOOP("settings.core.rendering.environment.map.face.size.option.128")}, {256,
                //% "256 px"
                QT_TRID_NOOP("settings.core.rendering.environment.map.face.size.option.256")}, {512,
                //% "512 px"
                QT_TRID_NOOP("settings.core.rendering.environment.map.face.size.option.512")}})).withUnit("px").inGroup("rendering").inSubgroup("reflections"),
        "environmentMapSize", "Game::environmentMapSize", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::enumeration("core.rendering.environmentMap.facesPerFrame", 1)
            .withNameId(
                //% "Environment map faces per frame"
                QT_TRID_NOOP("settings.core.rendering.environment.map.faces.per.frame.name")).withDescriptionId(
                //% "Cube faces rendered each frame, in turn. At 1 the whole cube is new every six frames, five times a second at 30 frames per second; 2 or 3 suit a stronger graphics card; six refreshes the whole cube every frame."
                QT_TRID_NOOP("settings.core.rendering.environment.map.faces.per.frame.description"))
            .withOptions(numericChoices({{1,
                //% "1"
                QT_TRID_NOOP("settings.core.rendering.environment.map.faces.per.frame.option.1")}, {2,
                //% "2"
                QT_TRID_NOOP("settings.core.rendering.environment.map.faces.per.frame.option.2")}, {3,
                //% "3"
                QT_TRID_NOOP("settings.core.rendering.environment.map.faces.per.frame.option.3")}, {6,
                //% "6"
                QT_TRID_NOOP("settings.core.rendering.environment.map.faces.per.frame.option.6")}})).inGroup("rendering").inSubgroup("reflections"),
        "environmentMapFacesPerFrame", "Game::environmentMapFacesPerFrame", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::floating("core.rendering.environmentMap.objectDistance", 300)
            .withNameId(
                //% "Environment map object distance"
                QT_TRID_NOOP("settings.core.rendering.environment.map.object.distance.name")).withDescriptionId(
                //% "Objects farther than this from the camera, and objects too small to cover a cube texel, are left out of the cube. Terrain and sky are always drawn."
                QT_TRID_NOOP("settings.core.rendering.environment.map.object.distance.description")).withRange(25, 2000, 25).withUnit("m").inGroup("rendering").inSubgroup("reflections"),
        "environmentMapObjectDistance", "Game::environmentMapObjectDistance", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::boolean("core.rendering.environmentMap.preview", false)
            .withNameId(
                //% "Show environment map"
                QT_TRID_NOOP("settings.core.rendering.environment.map.preview.name")).withDescriptionId(
                //% "Diagnostic: draw the cube faces unfolded in the lower-left corner of the Route Editor and Shape Viewer."
                QT_TRID_NOOP("settings.core.rendering.environment.map.preview.description")).inGroup("rendering").inSubgroup("reflections"),
        "environmentMapPreview", "Game::environmentMapPreview", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::boolean("core.rendering.water.shaded", true)
            .withNameId(
                //% "Shaded water"
                QT_TRID_NOOP("settings.core.rendering.water.shaded.name")).withDescriptionId(
                //% "Draw water as one surface with waves, reflections and sun glints, coloured by the route's water textures. When off, the water layers of the route's ENV file are drawn as stacked textures."
                QT_TRID_NOOP("settings.core.rendering.water.shaded.description")).inGroup("rendering").inSubgroup("water"),
        "waterShaded", "Game::waterShaded", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::boolean("core.rendering.water.reflection", true)
            .withNameId(
                //% "Water reflects the scene"
                QT_TRID_NOOP("settings.core.rendering.water.reflection.name")).withDescriptionId(
                //% "Shaded water mirrors the terrain, objects and sky around it, from an extra half-resolution view drawn when water is in sight. When off, water reflects the environment map or a sky gradient only."
                QT_TRID_NOOP("settings.core.rendering.water.reflection.description")).inGroup("rendering").inSubgroup("water"),
        "waterReflection", "Game::waterReflection", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::boolean("core.rendering.water.depth", true)
            .withNameId(
                //% "See into shallow water"
                QT_TRID_NOOP("settings.core.rendering.water.depth.name")).withDescriptionId(
                //% "Shaded water shows the ground under it where it is shallow, bent by the waves, and turns to the route's water colour with depth; shores blend into the water. Uses a copy of the frame drawn before the water."
                QT_TRID_NOOP("settings.core.rendering.water.depth.description")).inGroup("rendering").inSubgroup("water"),
        "", "", "Renderer", false, "hot-cache");
    ADD(SettingsDefinition::floating("core.rendering.water.windSpeed", 3.0)
            .withNameId(
                //% "Wind speed"
                QT_TRID_NOOP("settings.core.rendering.water.wind.speed.name")).withDescriptionId(
                //% "Wind over shaded water, which makes its waves: 0 leaves only small ripples, 3 is a light breeze, 10 a strong wind."
                QT_TRID_NOOP("settings.core.rendering.water.wind.speed.description")).withRange(0, 20, 0.5).withUnit("m/s").inGroup("rendering").inSubgroup("water"),
        "", "", "WaterWaves", false, "hot-cache");
    ADD(SettingsDefinition::floating("core.rendering.water.windDirection", 45.0)
            .withNameId(
                //% "Wind direction"
                QT_TRID_NOOP("settings.core.rendering.water.wind.direction.name")).withDescriptionId(
                //% "The way the wind blows, in degrees from north towards east: 0 to the north, 90 to the east. Waves run mostly with the wind."
                QT_TRID_NOOP("settings.core.rendering.water.wind.direction.description")).withRange(0, 360, 5).withUnit("°").inGroup("rendering").inSubgroup("water"),
        "", "", "WaterWaves", false, "hot-cache");
    ADD(SettingsDefinition::boolean("core.rendering.localLights.enabled", true)
            .withNameId(
                //% "Local lights"
                QT_TRID_NOOP("settings.core.rendering.local.lights.enabled.name")).withDescriptionId(
                //% "glTF lamps and emissive surfaces light the scene around them. QRhi renderer only."
                QT_TRID_NOOP("settings.core.rendering.local.lights.enabled.description")).inGroup("rendering").inSubgroup("lights"),
        "localLightsEnabled", "Game::localLightsEnabled", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::enumeration("core.rendering.lampsByDay", 0)
            .withNameId(
                //% "Lamps by day"
                QT_TRID_NOOP("settings.core.rendering.lamps.by.day.name")).withDescriptionId(
                //% "How lamps compare with daylight. Dimmed fades them as the sun rises, a stand-in for the eye's adaptation. Full strength keeps their night strength all day. Auto exposure keeps them at one strength and lets the view adapt to the light instead, as an eye or a camera does: tunnels brighten after a moment, night stays night. Auto exposure needs the QRhi renderer and tone mapping (AgX suits it); otherwise lamps are dimmed. Applies with time of day on."
                QT_TRID_NOOP("settings.core.rendering.lamps.by.day.description"))
            .withOptions(numericChoices({{0,
                //% "Dimmed"
                QT_TRID_NOOP("settings.core.rendering.lamps.by.day.option.dimmed")}, {1,
                //% "Full strength"
                QT_TRID_NOOP("settings.core.rendering.lamps.by.day.option.full")}, {2,
                //% "Auto exposure"
                QT_TRID_NOOP("settings.core.rendering.lamps.by.day.option.auto")}})).inGroup("rendering").inSubgroup("lights"),
        "", "", "RouteEditorGLWidget", false, "hot-cache");
    ADD(SettingsDefinition::enumeration("core.rendering.lampShadows", 2)
            .withNameId(
                //% "Lamp shadows"
                QT_TRID_NOOP("settings.core.rendering.lamp.shadows.name")).withDescriptionId(
                //% "Street and yard lamps cast shadows of what stands in their light: buildings, poles, trains. Each lamp's shadow is drawn once and kept, and drawn again only when something near it changes; moving trains are drawn over it as boxes each frame (the driven cab and the cab ridden with their own shapes). Low gives every lamp the same small shadow map (about 25 MB of graphics memory); Medium sharpens the 16 nearest lamps (about 40 MB); High is sharper still (about 160 MB). QRhi renderer, with local lights on."
                QT_TRID_NOOP("settings.core.rendering.lamp.shadows.description"))
            .withOptions(numericChoices({{0,
                //% "Off"
                QT_TRID_NOOP("settings.core.rendering.lamp.shadows.option.off")}, {1,
                //% "Low"
                QT_TRID_NOOP("settings.core.rendering.lamp.shadows.option.low")}, {2,
                //% "Medium"
                QT_TRID_NOOP("settings.core.rendering.lamp.shadows.option.medium")}, {3,
                //% "High"
                QT_TRID_NOOP("settings.core.rendering.lamp.shadows.option.high")}})).inGroup("rendering").inSubgroup("lights"),
        "", "", "RouteEditorGLWidget", false, "hot-cache");
    ADD(SettingsDefinition::enumeration("core.rendering.movingLampShadows", 1)
            .withNameId(
                //% "Moving lamp shadows"
                QT_TRID_NOOP("settings.core.rendering.moving.lamp.shadows.name")).withDescriptionId(
                //% "Trains' head lamps cast shadows while the trains move: their shadows are drawn again every frame, the lamps at one end of a locomotive sharing one. Low: the 2 nearest locomotive ends (a train passing on the next track); Medium: 3; High: 6. Needs Lamp shadows on."
                QT_TRID_NOOP("settings.core.rendering.moving.lamp.shadows.description"))
            .withOptions(numericChoices({{0,
                //% "Off"
                QT_TRID_NOOP("settings.core.rendering.moving.lamp.shadows.option.off")}, {1,
                //% "Low"
                QT_TRID_NOOP("settings.core.rendering.moving.lamp.shadows.option.low")}, {2,
                //% "Medium"
                QT_TRID_NOOP("settings.core.rendering.moving.lamp.shadows.option.medium")}, {3,
                //% "High"
                QT_TRID_NOOP("settings.core.rendering.moving.lamp.shadows.option.high")}})).inGroup("rendering").inSubgroup("lights"),
        "", "", "RouteEditorGLWidget", false, "hot-cache");
    ADD(SettingsDefinition::enumeration("core.rendering.ambientOcclusion", 0)
            .withNameId(
                //% "Ambient occlusion"
                QT_TRID_NOOP("settings.core.rendering.ambient.occlusion.name")).withDescriptionId(
                //% "Darkens ambient light in corners, under objects and where surfaces meet, computed from the view's depth (QRhi renderer). Higher quality costs more time per frame."
                QT_TRID_NOOP("settings.core.rendering.ambient.occlusion.description"))
            .withOptions(numericChoices({{0,
                //% "Off"
                QT_TRID_NOOP("settings.core.rendering.ambient.occlusion.option.off")}, {1,
                //% "Low"
                QT_TRID_NOOP("settings.core.rendering.ambient.occlusion.option.low")}, {2,
                //% "Medium"
                QT_TRID_NOOP("settings.core.rendering.ambient.occlusion.option.medium")}, {3,
                //% "High"
                QT_TRID_NOOP("settings.core.rendering.ambient.occlusion.option.high")}})).inGroup("rendering").inSubgroup("lights"),
        "ambientOcclusionQuality", "Game::ambientOcclusionQuality", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::enumeration("core.rendering.toneMapping", 0)
            .withNameId(
                //% "Tone mapping"
                QT_TRID_NOOP("settings.core.rendering.tone.mapping.name")).withDescriptionId(
                //% "How light brighter than white (lamps, glowing surfaces, sun glints) is fitted to the screen. Off clips it as before; Soft shoulder keeps the usual look and only rolls off highlights; ACES and AgX are filmic curves that also change mid-tones. QRhi renderer."
                QT_TRID_NOOP("settings.core.rendering.tone.mapping.description"))
            .withOptions(numericChoices({{0,
                //% "Off"
                QT_TRID_NOOP("settings.core.rendering.tone.mapping.option.off")}, {1,
                //% "Soft shoulder"
                QT_TRID_NOOP("settings.core.rendering.tone.mapping.option.soft")}, {2,
                //% "ACES"
                QT_TRID_NOOP("settings.core.rendering.tone.mapping.option.aces")}, {3,
                //% "AgX"
                QT_TRID_NOOP("settings.core.rendering.tone.mapping.option.agx")}})).inGroup("rendering").inSubgroup("image"),
        "toneMapping", "Game::toneMapping", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::floating("core.rendering.exposure", 0.0)
            .withNameId(
                //% "Exposure"
                QT_TRID_NOOP("settings.core.rendering.exposure.name")).withDescriptionId(
                //% "Brightens (positive) or darkens (negative) the final image, in stops: +1 doubles the light. QRhi renderer."
                QT_TRID_NOOP("settings.core.rendering.exposure.description")).withRange(-4, 4, 0.25).withUnit("EV").inGroup("rendering").inSubgroup("image"),
        "exposure", "Game::exposure", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::floating("core.rendering.warmth", 0.2)
            .withNameId(
                //% "Warmth"
                QT_TRID_NOOP("settings.core.rendering.warmth.name")).withDescriptionId(
                //% "White balance of the route view, as a camera's: positive values make the image warmer (more red, less blue), negative cooler, at the same brightness; 0 leaves the colours as lit. QRhi renderer with tone mapping, exposure or bloom."
                QT_TRID_NOOP("settings.core.rendering.warmth.description")).withRange(-1, 1, 0.05).inGroup("rendering").inSubgroup("image"),
        "", "", "RouteEditorGLWidget", false, "hot-cache");
    ADD(SettingsDefinition::floating("core.rendering.bloom", 3.0)
            .withNameId(
                //% "Glow (bloom)"
                QT_TRID_NOOP("settings.core.rendering.bloom.name")).withDescriptionId(
                //% "Strength of the halo around light-emitting surfaces such as lamps and signal or train lights. Only emitted light glows, never surfaces that are merely bright. 0 turns it off. QRhi renderer."
                QT_TRID_NOOP("settings.core.rendering.bloom.description")).withRange(0, 4, 0.05).inGroup("rendering").inSubgroup("image"),
        "bloomStrength", "Game::bloomStrength", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::enumeration("core.rendering.motionBlur", 0)
            .withNameId(
                //% "Motion blur"
                QT_TRID_NOOP("settings.core.rendering.motion.blur.name")).withDescriptionId(
                //% "Blur of fast motion as a camera's exposure shows it: riding a train, the scenery streaks by its speed, while the cab and the train stay sharp; trains and cars passing a camera streak by their own speed. Moving or turning the camera yourself blurs nothing. The longer the exposure, the stronger. QRhi renderer. Applies after a restart."
                QT_TRID_NOOP("settings.core.rendering.motion.blur.description"))
            .withOptions(numericChoices({{0,
                //% "Off"
                QT_TRID_NOOP("settings.core.rendering.motion.blur.option.0")}, {250,
                //% "Light (1/250 s)"
                QT_TRID_NOOP("settings.core.rendering.motion.blur.option.250")}, {120,
                //% "Normal (1/120 s)"
                QT_TRID_NOOP("settings.core.rendering.motion.blur.option.120")}, {60,
                //% "Strong (1/60 s)"
                QT_TRID_NOOP("settings.core.rendering.motion.blur.option.60")}, {30,
                //% "Very strong (1/30 s)"
                QT_TRID_NOOP("settings.core.rendering.motion.blur.option.30")}})).inGroup("rendering").inSubgroup("image"),
        "", "", "RhiRenderer", false, "startup");
    ADD(SettingsDefinition::enumeration("core.rendering.motionBlurQuality", 1)
            .withNameId(
                //% "Motion blur quality"
                QT_TRID_NOOP("settings.core.rendering.motion.blur.quality.name")).withDescriptionId(
                //% "How long a streak may be and how many samples draw it: Normal up to 3 % of the view's width with 12 samples, High 8 % with 32. Longer exposures and faster trains need the longer streaks; the samples cost graphics card time, not processor time. QRhi renderer. Applies after a restart."
                QT_TRID_NOOP("settings.core.rendering.motion.blur.quality.description"))
            .withOptions(numericChoices({{1,
                //% "Normal"
                QT_TRID_NOOP("settings.core.rendering.motion.blur.quality.option.1")}, {2,
                //% "High"
                QT_TRID_NOOP("settings.core.rendering.motion.blur.quality.option.2")}})).inGroup("rendering").inSubgroup("image"),
        "", "", "RhiRenderer", false, "startup");
    ADD(SettingsDefinition::floating("core.rendering.localLights.exposure", 1.0)
            .withNameId(
                //% "Lamp brightness"
                QT_TRID_NOOP("settings.core.rendering.local.lights.exposure.name")).withDescriptionId(
                //% "Scale of glTF lamp intensities. At 1 a lamp of 1 candela lights a white surface 1 m away to 1/pi of the sun's light, as in the Khronos sample viewer."
                QT_TRID_NOOP("settings.core.rendering.local.lights.exposure.description")).withRange(0, 100, 0.1).inGroup("rendering").inSubgroup("lights"),
        "localLightsExposure", "Game::localLightsExposure", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::floating("core.rendering.localLights.emissiveGain", 1.0)
            .withNameId(
                //% "Glow brightness"
                QT_TRID_NOOP("settings.core.rendering.local.lights.emissive.gain.name")).withDescriptionId(
                //% "Scale of the light emissive surfaces cast. At 1 a surface lights its surroundings as a lamp of its brightness and size would."
                QT_TRID_NOOP("settings.core.rendering.local.lights.emissive.gain.description")).withRange(0, 1000, 1).inGroup("rendering").inSubgroup("lights"),
        "localLightsEmissiveGain", "Game::localLightsEmissiveGain", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::integer("core.rendering.defaultLineWidth", 1)
            .withNameId(
                //% "Default line width"
                QT_TRID_NOOP("settings.core.rendering.default.line.width.name")).withDescriptionId(
                //% "OpenGL width used for editor line primitives when an item does not request a custom width."
                QT_TRID_NOOP("settings.core.rendering.default.line.width.description")).withRange(1, 16, 1).withUnit("px").inGroup("rendering").inSubgroup("overlays"),
        "oglDefaultLineWidth", "Game::oglDefaultLineWidth", "OpenGL renderer", true, "hot-cache");
    ADD(SettingsDefinition::floating("core.rendering.fogDensity", 0.7)
            .withNameId(
                //% "Fog density"
                QT_TRID_NOOP("settings.core.rendering.fog.density.name")).withDescriptionId(
                //% "With the physical sky: how hazy the air is, scaling the weather's haze (0.3 about a fifth of it, 0.7 all of it, 0 clear air). Otherwise the most the classic fog covers."
                QT_TRID_NOOP("settings.core.rendering.fog.density.description")).withRange(0, 1, 0.01).inGroup("rendering").inSubgroup("environment"),
        "fogDensity", "Game::fogDensity", "GLUU", true, "hot-cache");
    ADD(SettingsDefinition::string("core.rendering.fogColor", "#E6F8FF", SettingType::Color)
            .withNameId(
                //% "Fog colour"
                QT_TRID_NOOP("settings.core.rendering.fog.color.name")).withDescriptionId(
                //% "Colour used for distance fog and copied into the scene renderer."
                QT_TRID_NOOP("settings.core.rendering.fog.color.description")).inGroup("rendering").inSubgroup("environment"),
        "fogColor", "Game::fogColor", "GLUU", true, "hot-cache");
    ADD(SettingsDefinition::string("core.rendering.skyColor", "#E6F8FF", SettingType::Color)
            .withNameId(
                //% "Sky colour"
                QT_TRID_NOOP("settings.core.rendering.sky.color.name")).withDescriptionId(
                //% "Base clear colour copied into the scene renderer."
                QT_TRID_NOOP("settings.core.rendering.sky.color.description")).inGroup("rendering").inSubgroup("environment"),
        "skyColor", "Game::skyColor", "GLUU", true, "hot-cache");
    ADD(SettingsDefinition::boolean("core.rendering.timeOfDay.enabled", true)
            .withNameId(
                //% "Time of day"
                QT_TRID_NOOP("settings.core.rendering.time.of.day.enabled.name")).withDescriptionId(
                //% "Light the Route Editor as the sun would at the camera's latitude and longitude at the time and date below: sun direction, shadows, light and sky colours. When off, the editor uses its fixed light."
                QT_TRID_NOOP("settings.core.rendering.time.of.day.enabled.description")).inGroup("rendering").inSubgroup("environment"),
        "timeOfDayEnabled", "Game::timeOfDayEnabled", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::floating("core.rendering.timeOfDay.time", 12.0)
            .withNameId(
                //% "Time"
                QT_TRID_NOOP("settings.core.rendering.time.of.day.time.name")).withDescriptionId(
                //% "Local mean solar time in hours: 12 is when the sun is highest on average, whatever the route's time zone."
                QT_TRID_NOOP("settings.core.rendering.time.of.day.time.description")).withRange(0, 24, 0.25).withUnit("h").inGroup("rendering").inSubgroup("environment"),
        "timeOfDayHours", "Game::timeOfDayHours", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::string("core.rendering.timeOfDay.date", "2026-06-21", SettingType::String)
            .withNameId(
                //% "Date"
                QT_TRID_NOOP("settings.core.rendering.time.of.day.date.name")).withDescriptionId(
                //% "Date for the sun's path, as yyyy-MM-dd."
                QT_TRID_NOOP("settings.core.rendering.time.of.day.date.description")).inGroup("rendering").inSubgroup("environment"),
        "timeOfDayDate", "Game::timeOfDayDate", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::boolean("core.rendering.timeOfDay.running", true)
            .withNameId(
                //% "Time runs"
                QT_TRID_NOOP("settings.core.rendering.time.of.day.running.name")).withDescriptionId(
                //% "The time of day and the weather run on while the editor runs (at the speed set in the Environment panel); off keeps the time set (Environment panel: Stop / Resume)."
                QT_TRID_NOOP("settings.core.rendering.time.of.day.running.description")).inGroup("rendering").inSubgroup("environment"),
        "", "", "RouteEditorGLWidget", false, "hot-cache");
    ADD(SettingsDefinition::boolean("core.rendering.sky.sun", true)
            .withNameId(
                //% "Sun on the sky"
                QT_TRID_NOOP("settings.core.rendering.sky.sun.name")).withDescriptionId(
                //% "Draw the sun as a disc on the sky, where time of day puts it (or where the editor's fixed light comes from when time of day is off)."
                QT_TRID_NOOP("settings.core.rendering.sky.sun.description")).inGroup("rendering").inSubgroup("environment"),
        "", "", "SkySatellites", false, "hot-cache");
    ADD(SettingsDefinition::boolean("core.rendering.sky.moon", true)
            .withNameId(
                //% "Moon on the sky"
                QT_TRID_NOOP("settings.core.rendering.sky.moon.name")).withDescriptionId(
                //% "Draw the moon on the sky, at its place and phase for the time and date of time of day. Only with time of day on."
                QT_TRID_NOOP("settings.core.rendering.sky.moon.description")).inGroup("rendering").inSubgroup("environment"),
        "", "", "SkySatellites", false, "hot-cache");
    ADD(SettingsDefinition::floating("core.rendering.sky.sunSize", 1.2)
            .withNameId(
                //% "Sun and moon size"
                QT_TRID_NOOP("settings.core.rendering.sky.sun.size.name")).withDescriptionId(
                //% "Width of the sun and moon discs in degrees. Both are about 0.53 degrees in the real sky; the bloom makes the sun look larger."
                QT_TRID_NOOP("settings.core.rendering.sky.sun.size.description")).withRange(0.2, 5, 0.1).withUnit("°").inGroup("rendering").inSubgroup("environment"),
        "", "", "SkySatellites", false, "hot-cache");
    ADD(SettingsDefinition::enumeration("core.rendering.sky.model", 0)
            .withNameId(
                //% "Sky"
                QT_TRID_NOOP("settings.core.rendering.sky.model.name")).withDescriptionId(
                //% "Classic draws the route's sky dome in the time of day's colours. Physical computes the sky from the atmosphere for the sun's place (blue by day, red at sunset, dark at night) and takes the fog colour from it. QRhi renderer; the OpenGL renderer keeps the classic sky."
                QT_TRID_NOOP("settings.core.rendering.sky.model.description"))
            .withOptions(numericChoices({{0,
                //% "Classic"
                QT_TRID_NOOP("settings.core.rendering.sky.model.option.classic")}, {1,
                //% "Physical"
                QT_TRID_NOOP("settings.core.rendering.sky.model.option.physical")}})).inGroup("rendering").inSubgroup("environment"),
        "skyModel", "Game::skyModel", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::enumeration("core.rendering.clouds", 0)
            .withNameId(
                //% "Clouds"
                QT_TRID_NOOP("settings.core.rendering.clouds.name")).withDescriptionId(
                //% "Volumetric clouds from the environment's weather, with the physical sky (QRhi renderer). Higher quality marches the clouds in finer steps and costs more time per frame."
                QT_TRID_NOOP("settings.core.rendering.clouds.description"))
            .withOptions(numericChoices({{0,
                //% "Off"
                QT_TRID_NOOP("settings.core.rendering.clouds.option.off")}, {1,
                //% "Low"
                QT_TRID_NOOP("settings.core.rendering.clouds.option.low")}, {2,
                //% "Medium"
                QT_TRID_NOOP("settings.core.rendering.clouds.option.medium")}, {3,
                //% "High"
                QT_TRID_NOOP("settings.core.rendering.clouds.option.high")}, {4,
                //% "Ultra"
                QT_TRID_NOOP("settings.core.rendering.clouds.option.ultra")}})).inGroup("rendering").inSubgroup("environment"),
        "cloudQuality", "Game::cloudQuality", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::enumeration("core.rendering.lightShafts", 0)
            .withNameId(
                //% "Light shafts"
                QT_TRID_NOOP("settings.core.rendering.light.shafts.name")).withDescriptionId(
                //% "Rays of sunlight through gaps in clouds, trees and buildings. Screen space draws them when the sun is on the screen or near it; volumetric marches the haze in front of the camera, so shafts under clouds and through trees show from any view, at more cost. QRhi renderer."
                QT_TRID_NOOP("settings.core.rendering.light.shafts.description.modes"))
            .withOptions(numericChoices({{0,
                //% "Off"
                QT_TRID_NOOP("settings.core.rendering.light.shafts.option.off")}, {1,
                //% "Screen space"
                QT_TRID_NOOP("settings.core.rendering.light.shafts.option.screen")}, {2,
                //% "Volumetric"
                QT_TRID_NOOP("settings.core.rendering.light.shafts.option.volumetric")}})).inGroup("rendering").inSubgroup("environment"),
        "lightShafts", "Game::lightShafts", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::enumeration("core.rendering.mist", 0)
            .withNameId(
                //% "Mist and fog"
                QT_TRID_NOOP("settings.core.rendering.mist.name")).withDescriptionId(
                //% "Fog lying on the ground, from the weather: in valleys and over rivers after calm, clear nights, burning off as the sun climbs, lit by the sun through trees and clouds. With the physical sky (QRhi renderer on Vulkan or Direct3D 11). High is finer near the camera and costs more time per frame."
                QT_TRID_NOOP("settings.core.rendering.mist.description"))
            .withOptions(numericChoices({{0,
                //% "Off"
                QT_TRID_NOOP("settings.core.rendering.mist.option.off")}, {1,
                //% "Low"
                QT_TRID_NOOP("settings.core.rendering.mist.option.low")}, {2,
                //% "High"
                QT_TRID_NOOP("settings.core.rendering.mist.option.high")}})).inGroup("rendering").inSubgroup("environment"),
        "", "", "RouteEditorGLWidget", false, "hot-cache");
    ADD(SettingsDefinition::enumeration("core.rendering.exhaust", 1)
            .withNameId(
                //% "Smoke and steam"
                QT_TRID_NOOP("settings.core.rendering.exhaust.name")).withDescriptionId(
                //% "Smoke and steam from locomotives and cars: a diesel's exhaust, a steam engine's beats, steam from cocks, safety valves and heating, carried by the train and the wind, rising, spreading and thinning; steam lasts longer on cold damp days. QRhi renderer. High keeps more of it at once and costs more time per frame."
                QT_TRID_NOOP("settings.core.rendering.exhaust.description"))
            .withOptions(numericChoices({{0,
                //% "Off"
                QT_TRID_NOOP("settings.core.rendering.exhaust.option.off")}, {1,
                //% "Normal"
                QT_TRID_NOOP("settings.core.rendering.exhaust.option.normal")}, {2,
                //% "High"
                QT_TRID_NOOP("settings.core.rendering.exhaust.option.high")}})).inGroup("rendering").inSubgroup("environment"),
        "", "", "RouteEditorGLWidget", false, "hot-cache");
    ADD(SettingsDefinition::boolean("core.rendering.skyEnclosure", false)
            .withNameId(
                //% "Sky enclosure"
                QT_TRID_NOOP("settings.core.rendering.sky.enclosure.name")).withDescriptionId(
                //% "Finds where the sky is hidden (tunnels, underpasses, bridges, roofs) from a depth map seen from above: lamps there keep their night strength by day and the sky's ambient light drops to the enclosed ambient. QRhi renderer."
                QT_TRID_NOOP("settings.core.rendering.sky.enclosure.description")).inGroup("rendering").inSubgroup("lights"),
        "skyEnclosure", "Game::skyEnclosure", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::floating("core.rendering.enclosedAmbient", 0.3)
            .withNameId(
                //% "Enclosed ambient"
                QT_TRID_NOOP("settings.core.rendering.enclosed.ambient.name")).withDescriptionId(
                //% "The share of the sky's ambient light left where the sky is fully hidden, so tunnels of old routes without lamps stay readable. A route can set its own in its settings (TsreEnclosedAmbient in the TRK file)."
                QT_TRID_NOOP("settings.core.rendering.enclosed.ambient.description")).withRange(0, 1, 0.05).inGroup("rendering").inSubgroup("lights"),
        "enclosedAmbient", "Game::enclosedAmbient", "RouteEditorGLWidget", true, "hot-cache");
    ADD(SettingsDefinition::boolean("core.rendering.renderTrackItems", false)
            .withNameId(
                //% "Render TrackDB items"
                QT_TRID_NOOP("settings.core.rendering.render.track.items.name")).withDescriptionId(
                //% "Display TrackDB and RoadDB interactive-item markers in the Route Editor scene."
                QT_TRID_NOOP("settings.core.rendering.render.track.items.description")).inGroup("rendering").inSubgroup("overlays"),
        "renderTrItems", "Game::renderTrItems", "RouteEditor", true, "hot-cache");

    order = 0;
    ADD(SettingsDefinition::boolean("core.interface.hideTools", false)
            .withNameId(
                //% "Hide Route Editor tools"
                QT_TRID_NOOP("settings.core.interface.hide.tools.name")).withDescriptionId(
                //% "Hide the Route Editor's auxiliary tool windows after its saved layout is created."
                QT_TRID_NOOP("settings.core.interface.hide.tools.description")).inGroup("interface").inSubgroup("routeEditor"),
        "toolsHidden", "Game::toolsHidden", "RouteEditor", false, "startup");
    ADD(SettingsDefinition::string("core.interface.accentColor", "#770000", SettingType::Color)
            .withNameId(
                //% "System-theme accent colour"
                QT_TRID_NOOP("settings.core.interface.accent.color.name")).withDescriptionId(
                //% "Used only when Use system theme is enabled. Controls interface headings and selections, with contrast adjusted against light or dark system palettes. TSRE's built-in dark theme retains its own coordinated accent colours."
                QT_TRID_NOOP("settings.core.interface.accent.color.description")).inGroup("interface").inSubgroup("appearance"),
        "", "Game::StyleMainLabel", "Application theme", true, "startup");
    ADD(SettingsDefinition::string("core.interface.mainWindowLayout", "PWT")
            .withNameId(
                //% "Route Editor window layout"
                QT_TRID_NOOP("settings.core.interface.main.window.layout.name")).withDescriptionId(
                //% "Compact startup code: P enables Properties, T enables Tools, and W denotes the main world view."
                QT_TRID_NOOP("settings.core.interface.main.window.layout.description")).inGroup("interface").inSubgroup("routeEditor"),
        "mainWindowLayout", "Game::mainWindowLayout", "RouteEditor", false, "startup");
    ADD(SettingsDefinition::string("core.interface.consistWindowLayout", "C1")
            .withNameId(
                //% "Consist Editor window layout"
                QT_TRID_NOOP("settings.core.interface.consist.window.layout.name")).withDescriptionId(
                //% "Compact startup code controlling the C, 1, 2, and U Consist Editor panels."
                QT_TRID_NOOP("settings.core.interface.consist.window.layout.description")).inGroup("interface").inSubgroup("consistEditor"),
        "ceWindowLayout", "Game::ceWindowLayout", "ConEditor", false, "startup");
    ADD(SettingsDefinition::string("core.interface.consistBackground", "", SettingType::Color).withNullDefault()
            .withNameId(
                //% "Consist preview background"
                QT_TRID_NOOP("settings.core.interface.consist.background.name")).withDescriptionId(
                //% "Background colour applied to the Consist Editor's consist preview when its window is created."
                QT_TRID_NOOP("settings.core.interface.consist.background.description")).inGroup("interface").inSubgroup("consistEditor"),
        "colorConView", "Game::colorConView", "ConEditor", false, "startup");
    ADD(SettingsDefinition::string("core.interface.shapeBackground", "", SettingType::Color).withNullDefault()
            .withNameId(
                //% "Shape preview background"
                QT_TRID_NOOP("settings.core.interface.shape.background.name")).withDescriptionId(
                //% "Background colour applied to shape preview widgets in the Consist Editor and Shape Viewer."
                QT_TRID_NOOP("settings.core.interface.shape.background.description")).inGroup("interface").inSubgroup("shapeViewer"),
        "colorShapeView", "Game::colorShapeView", "ShapeViewer", false, "startup");
    ADD(SettingsDefinition::boolean("core.interface.hud.enabled", false)
            .withNameId(
                //% "Show the HUD"
                QT_TRID_NOOP("settings.core.interface.hud.enabled.name")).withDescriptionId(
                //% "Show the heads-up display over the view: a ridden train's speed, distance, throttle and brake; while a train is driven, its controls instead."
                QT_TRID_NOOP("settings.core.interface.hud.enabled.description")).inGroup("interface").inSubgroup("hud"),
        "hudEnabled", "Game::hudEnabled", "HUD", true, "cached");
    ADD(SettingsDefinition::floating("core.interface.hud.scale", 1.0)
            .withNameId(
                //% "HUD scale"
                QT_TRID_NOOP("settings.core.interface.hud.scale.name")).withDescriptionId(
                //% "Scale multiplier used to build the Route Editor HUD projection."
                QT_TRID_NOOP("settings.core.interface.hud.scale.description")).withRange(0.25, 4, 0.05).inGroup("interface").inSubgroup("hud"),
        "hudScale", "Game::hudScale", "HUD", true, "cached");
    ADD(SettingsDefinition::boolean("core.interface.hud.document", true)
            .withNameId(
                //% "HUD from the UI document"
                QT_TRID_NOOP("settings.core.interface.hud.document.name")).withDescriptionId(
                //% "Draw the HUD from TSRE's UI document (appdata, ui/hud.rml) rather than the built-in one."
                QT_TRID_NOOP("settings.core.interface.hud.document.description")).inGroup("interface").inSubgroup("hud"),
        "", "Game::hudDocument", "HUD", true, "cached");
    ADD(SettingsDefinition::boolean("core.interface.hud.showEditorFps", false)
            .withNameId(
                //% "Show editor FPS"
                QT_TRID_NOOP("settings.core.interface.hud.show.editor.fps.name")).withDescriptionId(
                //% "Display Route Editor frame-rate diagnostics in the HUD."
                QT_TRID_NOOP("settings.core.interface.hud.show.editor.fps.description")).inGroup("interface").inSubgroup("hud"),
        "editorFpsHudEnabled", "Game::editorFpsHudEnabled", "HUD", true, "cached");
    ADD(SettingsDefinition::boolean("core.interface.markerLines", false)
            .withNameId(
                //% "Show route marker lines"
                QT_TRID_NOOP("settings.core.interface.marker.lines.name")).withDescriptionId(
                //% "Create line geometry connecting imported route-marker points."
                QT_TRID_NOOP("settings.core.interface.marker.lines.description")).inGroup("interface").inSubgroup("routeEditor"),
        "markerLines", "Game::markerLines", "Route markers", false, "marker-load-time");

    order = 0;
    ADD(SettingsDefinition::enumeration("core.track.defaultGradeFormat", "permille")
            .withNameId(
                //% "Default track grade format"
                QT_TRID_NOOP("settings.core.track.default.grade.format.name")).withDescriptionId(
                //% "Initial grade input format in track, dynamic-track, and ruler properties."
                QT_TRID_NOOP("settings.core.track.default.grade.format.description"))
            .withOptions(choices({{"permille",
                //% "Permille"
                QT_TRID_NOOP("settings.core.track.default.grade.format.option.permille")}, {"percent",
                //% "Percent"
                QT_TRID_NOOP("settings.core.track.default.grade.format.option.percent")}, {"oneInX",
                //% "1 in X"
                QT_TRID_NOOP("settings.core.track.default.grade.format.option.one.in.x")}, {"angle",
                //% "Angle"
                QT_TRID_NOOP("settings.core.track.default.grade.format.option.angle")}})).inGroup("editing").inSubgroup("track"),
        "defaultElevationBox", "Game::DefaultElevationBox", "Track property panels", false, "ui-construction");
    ADD(SettingsDefinition::floating("core.editing.defaultMoveStep", 0.25)
            .withNameId(
                //% "Default movement step"
                QT_TRID_NOOP("settings.core.editing.default.move.step.name")).withDescriptionId(
                //% "Initial translation increment and live-track quantization grid used by Route Editor controls."
                QT_TRID_NOOP("settings.core.editing.default.move.step.description")).withRange(0.001, 1000, 0.01).withUnit("m").inGroup("editing").inSubgroup("track"),
        "defaultMoveStep", "Game::DefaultMoveStep", "RouteEditorGLWidget/track properties", true, "session-cache");
    ADD(SettingsDefinition::floating("core.track.maximumElevationPermille", 700.0)
            .withNameId(
                //% "Maximum absolute track grade"
                QT_TRID_NOOP("settings.core.track.maximum.elevation.permille.name")).withDescriptionId(
                //% "Clamp track and dynamic-track property input to this absolute grade, expressed in per mille."
                QT_TRID_NOOP("settings.core.track.maximum.elevation.permille.description")).withRange(0, 1000, 1).withUnit("permille").inGroup("editing").inSubgroup("track"),
        "trackElevationMaxPm", "Game::trackElevationMaxPm", "Track property panels", false, "action-time");
    ADD(SettingsDefinition::boolean("core.track.snapRotationOnly", false)
            .withNameId(
                //% "Default to rotation-only snapping"
                QT_TRID_NOOP("settings.core.track.snap.rotation.only.name")).withDescriptionId(
                //% "Initial state of the Auto Placement 'Only Rot' option for each newly loaded route. Panel changes affect only the current route session and do not update this profile default."
                QT_TRID_NOOP("settings.core.track.snap.rotation.only.description")).inGroup("editing").inSubgroup("objects"),
        "snapableOnlyRot", "Game::snapableOnlyRot", "Route", true, "route-cache");
    ADD(SettingsDefinition::floating("core.track.snapRadius", 20.0)
            .withNameId(
                //% "Default placement snap radius"
                QT_TRID_NOOP("settings.core.track.snap.radius.name")).withDescriptionId(
                //% "Initial maximum snapping distance used by Auto Placement for each newly loaded route. Panel changes affect only the current route session and do not update this profile default."
                QT_TRID_NOOP("settings.core.track.snap.radius.description")).withRange(1, 999, 1).withUnit("m").inGroup("editing").inSubgroup("objects"),
        "", "Game::snapableRadius", "Route/ObjTools", true, "route-cache");
    ADD(SettingsDefinition::string("core.track.proceduralMode", "Enabled", SettingType::Enum)
            .withNameId(
                //% "Procedural track mode"
                QT_TRID_NOOP("settings.core.track.procedural.mode.name")).withDescriptionId(
                //% "Disabled always uses fallback geometry; Enabled uses requested procedural templates when available; Superelevation also makes superelevated track procedural, as Open Rails does, and shows tracks and trains superelevated; Forced makes all track procedural, superelevated too."
                QT_TRID_NOOP("settings.core.track.procedural.mode.description"))
            .withOptions(choices({{"Disabled",
                //% "Disabled"
                QT_TRID_NOOP("settings.core.track.procedural.mode.option.disabled")}, {"Enabled",
                //% "Enabled"
                QT_TRID_NOOP("settings.core.track.procedural.mode.option.enabled")}, {"Superelevation",
                //% "Superelevation"
                QT_TRID_NOOP("settings.core.track.procedural.mode.option.superelevation")}, {"Forced",
                //% "Forced"
                QT_TRID_NOOP("settings.core.track.procedural.mode.option.forced")}})).inGroup("editing").inSubgroup("track"),
        "proceduralTracks", "Game::proceduralTracks", "ProceduralTrackPolicy", true, "object-render-cache");
    ADD(SettingsDefinition::boolean("core.terrain.seasonalEditing", false)
            .withNameId(
                //% "Edit seasonal terrain files"
                QT_TRID_NOOP("settings.core.terrain.seasonal.editing.name")).withDescriptionId(
                //% "When a content season is selected, load and save terrain texture and raw files in that season's directories."
                QT_TRID_NOOP("settings.core.terrain.seasonal.editing.description")).inGroup("terrain").inSubgroup("terrain").asAdvanced(),
        "seasonalEditing", "Game::seasonalEditing", "Terrain", true, "terrain-load-save-time");
    ADD(SettingsDefinition::boolean("core.terrain.procedural.enabled", true)
            .withNameId(
                //% "Enable procedural materials"
                QT_TRID_NOOP("settings.core.terrain.procedural.enabled.name")).withDescriptionId(
                //% "Generate and display procedural terrain materials. When disabled, use saved static textures without loading or rewriting procedural maps or bakes. Procedural texture tools are unavailable; saved material data is preserved. Requires an application restart."
                QT_TRID_NOOP("settings.core.terrain.procedural.enabled.description")).inGroup("terrain").inSubgroup("proceduralMaterials"),
        "", "", "TerrainMaterialMap", true, "startup");
    ADD(SettingsDefinition::floating("core.terrain.procedural.detailDistance", 2048)
            .withNameId(
                //% "Detailed texture distance"
                QT_TRID_NOOP("settings.core.terrain.procedural.detail.distance.name")).withDescriptionId(
                //% "Horizontal camera-to-patch-centre distance for detailed procedural textures. Beyond this distance use the saved tile bake when available. Independent of terrain geometry and object draw distances; applies immediately."
                QT_TRID_NOOP("settings.core.terrain.procedural.detail.distance.description")).withRange(0, 200000, 128).withUnit("m").inGroup("terrain").inSubgroup("proceduralMaterials"),
        "", "", "TerrainMaterialMap", true, "hot-cache");
    ADD(SettingsDefinition::enumeration("core.terrain.procedural.patchTextureSize", 512)
            .withNameId(
                //% "Patch texture size"
                QT_TRID_NOOP("settings.core.terrain.procedural.patch.texture.size.name")).withDescriptionId(
                //% "Width and height of each generated detailed patch texture. Higher values increase generation time and memory use. Does not resize the painted material-ID map. Requires an application restart."
                QT_TRID_NOOP("settings.core.terrain.procedural.patch.texture.size.description")).withOptions(numericChoices({{128,
                //% "128 x 128"
                QT_TRID_NOOP("settings.core.terrain.procedural.patch.texture.size.option.128")},{256,
                //% "256 x 256"
                QT_TRID_NOOP("settings.core.terrain.procedural.patch.texture.size.option.256")},{512,
                //% "512 x 512"
                QT_TRID_NOOP("settings.core.terrain.procedural.patch.texture.size.option.512")},{1024,
                //% "1024 x 1024"
                QT_TRID_NOOP("settings.core.terrain.procedural.patch.texture.size.option.1024")},{2048,
                //% "2048 x 2048"
                QT_TRID_NOOP("settings.core.terrain.procedural.patch.texture.size.option.2048")}})).withUnit("px").inGroup("terrain").inSubgroup("proceduralMaterials"),
        "", "", "TerrainMaterialMap", true, "startup");
    ADD(SettingsDefinition::enumeration("core.terrain.procedural.bakedTextureSize", 1024)
            .withNameId(
                //% "Baked tile texture size"
                QT_TRID_NOOP("settings.core.terrain.procedural.baked.texture.size.name")).withDescriptionId(
                //% "Width and height of the whole-tile DXT1 fallback texture. Existing bakes remain visible; a changed size is generated on the next tile save after restarting. Does not resize the material-ID map."
                QT_TRID_NOOP("settings.core.terrain.procedural.baked.texture.size.description")).withOptions(numericChoices({{256,
                //% "256 x 256"
                QT_TRID_NOOP("settings.core.terrain.procedural.baked.texture.size.option.256")},{512,
                //% "512 x 512"
                QT_TRID_NOOP("settings.core.terrain.procedural.baked.texture.size.option.512")},{1024,
                //% "1024 x 1024"
                QT_TRID_NOOP("settings.core.terrain.procedural.baked.texture.size.option.1024")},{2048,
                //% "2048 x 2048"
                QT_TRID_NOOP("settings.core.terrain.procedural.baked.texture.size.option.2048")}})).withUnit("px").inGroup("terrain").inSubgroup("proceduralMaterials"),
        "", "", "TerrainMaterialMap", true, "startup");
    ADD(SettingsDefinition::boolean("core.terrain.procedural.validateBakeInputs", false)
            .withNameId(
                //% "Validate baked texture inputs"
                QT_TRID_NOOP("settings.core.terrain.procedural.validate.bake.inputs.name")).withDescriptionId(
                //% "Diagnostic/repair mode: hash the entire material-ID map and generation/source metadata on load and save. A mismatch requests a full rebake on save, but keeps displaying the existing fallback. Can cause pauses; leave off for normal editing. Requires an application restart."
                QT_TRID_NOOP("settings.core.terrain.procedural.validate.bake.inputs.description")).inGroup("terrain").inSubgroup("proceduralMaterials").asAdvanced(),
        "", "", "TerrainMaterialMap", true, "startup");
    ADD(SettingsDefinition::boolean("core.route.loading.preloadAllWorldFiles", false)
            .withNameId(
                //% "Preload all world files"
                QT_TRID_NOOP("settings.core.route.loading.preload.all.world.files.name")).withDescriptionId(
                //% "Load every route world tile during route initialization instead of only the normal working set; server mode forces this on."
                QT_TRID_NOOP("settings.core.route.loading.preload.all.world.files.description")).inGroup("content").inSubgroup("loading").asAdvanced(),
        "loadAllWFiles", "Game::loadAllWFiles", "Route", true, "route-load-time");
    ADD(SettingsDefinition::boolean("core.geometry.positiveQuaternionsOnly", false)
            .withNameId(
                //% "Canonicalize quaternion signs"
                QT_TRID_NOOP("settings.core.geometry.positive.quaternions.only.name")).withDescriptionId(
                //% "Convert object rotations to the equivalent representation with a non-negative W component. Existing affected objects are marked as modified when loaded. Intended for route compatibility or migration."
                QT_TRID_NOOP("settings.core.geometry.positive.quaternions.only.description")).inGroup("content").inSubgroup("savingRecovery").asAdvanced(),
        "useOnlyPositiveQuaternions", "Game::useOnlyPositiveQuaternions", "WorldObj", false, "route-load-and-save-time");

    order = 0;
    ADD(SettingsDefinition::integer("core.maps.imageResolution", 4096)
            .withNameId(
                //% "Generated map resolution"
                QT_TRID_NOOP("settings.core.maps.image.resolution.name")).withDescriptionId(
                //% "Width and height of the composite terrain-map image created after downloaded map tiles are assembled."
                QT_TRID_NOOP("settings.core.maps.image.resolution.description")).withRange(256, 16384, 256).withUnit("px").inGroup("maps").inSubgroup("imagery"),
        "mapImageResolution", "Game::mapImageResolution", "MapWindow", false, "generation-time");

    order = 0;
    ADD(SettingsDefinition::boolean("core.content.loading.preferOpenRailsEng", true)
            .withNameId(
                //% "Load OpenRails ENG overrides"
                QT_TRID_NOOP("settings.core.content.loading.prefer.open.rails.eng.name")).withDescriptionId(
                //% "For each locomotive, first try its ENG file and include paths under the trainset OpenRails subdirectory."
                QT_TRID_NOOP("settings.core.content.loading.prefer.open.rails.eng.description")).inGroup("content").inSubgroup("loading"),
        "ortsEngEnable", "Game::ortsEngEnable", "Eng", false, "rolling-stock-load-time");
    ADD(SettingsDefinition::enumeration("core.content.people", 0)
            .withNameId(
                //% "People at stations"
                QT_TRID_NOOP("settings.core.content.people.name")).withDescriptionId(
                //% "Which animated people wait at stations, board trains and get off them: Always (the route's own people, listed in its humans.dat, else TSRE's default people), Route defined (only routes that ship their own people), Never."
                QT_TRID_NOOP("settings.core.content.people.description"))
            .withOptions(numericChoices({{0,
                //% "Always"
                QT_TRID_NOOP("settings.core.content.people.option.always")}, {1,
                //% "Route defined"
                QT_TRID_NOOP("settings.core.content.people.option.route.defined")}, {2,
                //% "Never"
                QT_TRID_NOOP("settings.core.content.people.option.never")}})).inGroup("content").inSubgroup("loading"),
        "", "", "Humans::StationPeople", false, "hot-cache");

    order = 0;
    ADD(SettingsDefinition::string("core.network.clientLogin", "")
            .withNameId(
                //% "Route Editor client login"
                QT_TRID_NOOP("settings.core.network.client.login.name")).withDescriptionId(
                //% "Connection template in username[:password]@[ws://|wss://]host[:port] form; wss:// connects through TLS (a TLS proxy in front of the server). Insert protected parts with {secret:ID}, for example user:{secret:network.clientPassword}@server:port. A non-empty value starts remote-client mode."
                QT_TRID_NOOP("settings.core.network.client.login.description")).inGroup("network").inSubgroup("client"),
        "serverLogin", "Game::serverLogin", "RouteEditorClient", false, "startup");
    ADD(SettingsDefinition::string("core.network.serverAuthenticationMode", "", SettingType::Enum)
            .withNameId(
                //% "Server authentication mode"
                QT_TRID_NOOP("settings.core.network.server.authentication.mode.name")).withDescriptionId(
                //% "Select no authentication or validate users against users.json in the profile's folder (or the file given by --users)."
                QT_TRID_NOOP("settings.core.network.server.authentication.mode.description"))
            .withOptions(choices({{"",
                //% "None"
                QT_TRID_NOOP("settings.core.network.server.authentication.mode.option.default")}, {"file",
                //% "Users file"
                QT_TRID_NOOP("settings.core.network.server.authentication.mode.option.file")}})).inGroup("network").inSubgroup("server"),
        "serverAuth", "Game::serverAuth", "RouteEditorServer", false, "server-startup");
    ADD(SettingsDefinition::integer("core.network.serverSimulationFrames", 30)
            .withNameId(
                //% "Simulation frames a second"
                QT_TRID_NOOP("settings.core.network.server.simulation.frames.name")).withDescriptionId(
                //% "How many frames of a run the server sends each client a second. More frames move the trains more smoothly; fewer send less."
                QT_TRID_NOOP("settings.core.network.server.simulation.frames.description")).withRange(1, 100, 1).withUnit("fps").inGroup("network").inSubgroup("server"),
        "", "", "SimulationServer", false, "server-startup");
    ADD(SettingsDefinition::boolean("core.simulation.boardingHolds", true)
            .withNameId(
                //% "Trains wait for boarding passengers"
                QT_TRID_NOOP("settings.core.simulation.boarding.holds.name")).withDescriptionId(
                //% "AI trains stand at stations until the passengers waiting there are on, at most 30 s past their time. Off: trains keep Open Rails' stop times (for routes and timetables made for Open Rails); passengers are still counted and drawn."
                QT_TRID_NOOP("settings.core.simulation.boarding.holds.description")).inGroup("advanced").inSubgroup("simulation"),
        "", "", "Sim::SimulationController", false, "action-time");
    ADD(SettingsDefinition::boolean("core.network.useNetworkEngine", false)
            .withNameId(
                //% "Use external locomotive data"
                QT_TRID_NOOP("settings.core.network.use.network.engine.name")).withDescriptionId(
                //% "Experimental integration that reads locomotive speed from TrainNetworkEng and publishes elevation, path distance, and geographic position during simulation updates."
                QT_TRID_NOOP("settings.core.network.use.network.engine.description")).inGroup("advanced").inSubgroup("simulation").asAdvanced(),
        "useNetworkEng", "Game::useNetworkEng", "Eng/TrainNetworkEng", true, "simulation-cache");

    order = 0;
    ADD(SettingsDefinition::boolean("core.advanced.useQuadTree", true)
            .withNameId(
                //% "Use saved terrain QuadTree"
                QT_TRID_NOOP("settings.core.advanced.use.quad.tree.name")).withDescriptionId(
                //% "Use the route's saved terrain index. When disabled, reconstruct a temporary index from terrain descriptors; use Errors and Messages > Fix to adopt it for ordinary saving. Remote clients always use the server's index."
                QT_TRID_NOOP("settings.core.advanced.use.quad.tree.description")).inGroup("advanced").inSubgroup("routeStorage").asAdvanced(),
        "useQuadTree", "Game::useQuadTree", "Route", false, "route-construction");
    ADD(SettingsDefinition::boolean("core.advanced.useEmptyTrackItems", true)
            .withNameId(
                //% "Reuse empty TrackDB item slots"
                QT_TRID_NOOP("settings.core.advanced.use.empty.track.items.name")).withDescriptionId(
                //% "Allocate new TrackDB items into existing emptyitem slots before extending the TrackDB item array."
                QT_TRID_NOOP("settings.core.advanced.use.empty.track.items.description")).inGroup("advanced").inSubgroup("routeStorage").asAdvanced(),
        "useTdbEmptyItems", "Game::useTdbEmptyItems", "TDB", true, "allocation-time");
    ADD(SettingsDefinition::boolean("core.advanced.ignoreMissingGlobalShapes", false)
            .withNameId(
                //% "Hide missing GLOBAL track shapes"
                QT_TRID_NOOP("settings.core.advanced.ignore.missing.global.shapes.name")).withDescriptionId(
                //% "Filter TrackSection shapes whose files are absent from GLOBAL/SHAPES out of Route Editor placement lists."
                QT_TRID_NOOP("settings.core.advanced.ignore.missing.global.shapes.description")).inGroup("advanced").inSubgroup("compatibility").asAdvanced(),
        "ignoreMissingGlobalShapes", "Game::ignoreMissingGlobalShapes", "ObjTools", false, "route-tools-load-time");

#undef ADD
    return true;
}

QMap<QString, SettingsRegistration::Provider> &extensionProviders() {
    static QMap<QString, SettingsRegistration::Provider> providers;
    return providers;
}
}

bool SettingsRegistration::addProvider(const QString &id,
                                       const Provider &provider,
                                       QString *error) {
    const QString normalized = id.trimmed();
    if (normalized.isEmpty() || !provider) {
        if (error) *error = "Settings provider requires an ID and callback.";
        return false;
    }
    if (extensionProviders().contains(normalized)) {
        if (error) *error = QString("Duplicate settings provider: %1").arg(normalized);
        return false;
    }
    extensionProviders().insert(normalized, provider);
    return true;
}

bool SettingsRegistration::registerAll(SettingsRegistry &registry, QString *error) {
    if (!registerCoreDefinitions(registry, error))
        return false;
    for (auto it = extensionProviders().constBegin();
         it != extensionProviders().constEnd(); ++it) {
        if (!it.value()(registry, error)) {
            if (error && error->isEmpty())
                *error = QString("Settings provider failed: %1").arg(it.key());
            return false;
        }
    }
    return true;
}
