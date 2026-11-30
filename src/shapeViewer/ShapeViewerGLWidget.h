/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors. 
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later. 
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef GLSHAPEWIDGET_H
#define	GLSHAPEWIDGET_H

#include <QWidget>
#include <tsre/renderer/RenderSurface.h>
#include <QOpenGLFunctions>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLBuffer>
#include <QMatrix4x4>
#include <QBasicTimer>
#include <QElapsedTimer>
#include <math.h>
#include <tsre/shape/ShapeLib.h>
#include <tsre/trains/CarAnimation.h>
#include <tsre/shape/ShapeClock.h>
#include <memory>
#include <vector>
#include <tsre/ui/UiDisplayDocument.h>
#include <tsre/ui/UiShapeDisplays.h>

class ComplexShape;
class OglObj;
class RenderQueue;
class Eng;
class Consist;
class GLUU;
class Camera;
class EngLib;
class Renderer;
class EnvironmentMap;
class QImage;
class ShapeTextureInfo;
class ShapeHierarchyInfo;
class ContentHierarchyInfo;
namespace Humans { class Crowd; class Locomotion; }

QT_FORWARD_DECLARE_CLASS(QOpenGLShaderProgram)

class ShapeViewerGLWidget : public QWidget, public RenderSurfaceClient,
        protected QOpenGLFunctions {
    Q_OBJECT
public:
    ShapeViewerGLWidget(QWidget *parent = 0,
                        ShapeLib::MstsBackend backend = ShapeLib::MstsBackend::ConfiguredDefault);
    virtual ~ShapeViewerGLWidget();
    
    QSize minimumSizeHint() const Q_DECL_OVERRIDE;
    QSize sizeHint() const Q_DECL_OVERRIDE;
    int heightForWidth(int w) const {
        return w/10;
    }
    void setCamera(Camera* cam);
    ShapeLib *currentShapeLib = NULL;
    //EngLib *currentEngLib = NULL;
    void setMode(QString n);
    void resetRot();
    // Turns the shown model by yaw radians from the default view, and tilts
    // it by pitch radians (as dragging with the right button).
    void setModelRotation(float yaw, float pitch = 0.0f);
    // The light the view draws with, whatever the route's sun (task
    // renderer 23): the direction towards the sun in the view's frame (the
    // camera looks along +x, y up) and the sun's and the ambient light's
    // greys. By default a studio light: the sun above, behind the camera and
    // to one side, the ambient light strong enough for the ambient
    // occlusion to show.
    struct Light {
        float sun[3] = {-0.597f, 0.6965f, 0.398f};
        float sunColor = 0.6f;
        float ambient = 0.5f;
    };
    void setLight(const Light &light);
    // Moves the camera closer than the fitted view by this factor (1: the
    // whole model in view) when the next model is framed.
    void setFrameZoom(float zoom) { frameZoom = zoom > 0.0f ? zoom : 1.0f; }
    // Shows generated objects (procedural track profiles, task tracks 17
    // and the profile captures) in place of a shape: the view owns them,
    // each part at its distance-based level of detail, framed as a shape.
    void showGenerated(const QVector<OglObj*> &objects);
    // Frames these bounds (maxX, minX, maxY, minY, maxZ, minZ) in place of
    // the generated objects' (a part of them close up).
    void setFrameBound(const float *bound);
    void setBackgroundGlColor(float r, float g, float b);
    // Smoke and steam in its view (task shapes 15): the standalone Shape
    // Viewer's main view only (the particles are one system, the main
    // view's); the shown shape's emitters, an engine's at the test state's
    // values. Off, it draws none.
    void setExhaust(bool on);
    void fillCurrentShapeHierarchyInfo(ShapeHierarchyInfo *info);
    void fillCurrentShapeTextureInfo(QHash<int, ShapeTextureInfo*> &list);
    void fillCurrentContentHierarchyInfo(QVector<ContentHierarchyInfo*> &list);

    // The render surface does the drawing; these forward to it.
    void update();
    void makeCurrent();
    void doneCurrent();
    QImage grabFramebuffer();
    bool isValid() const { return surface->isValid(); }
    QString graphicsInfo() { return surface->graphicsInfo(); }
    // Picking the shown shape's primitives (task shapes 13, the materials
    // editor): a click (not a drag) picks the primitive under it
    // (primitivePicked; Ctrl adds), and these are drawn highlighted.
    void setPrimitivePicking(bool on);
    bool primitivePicking() const { return pickPrimitives; }
    void setPickedPrimitives(const QVector<int> &primitives);
    // The shown shape's seats (task humans 09, 3D View > Seats): its .sd's
    // aisles (cyan), passages (yellow) and seats (green, a tick the way the
    // sitter faces), where the car is drawn, as lines over it.
    void setShowSeats(bool on);
    bool showingSeats() const { return showSeats; }
    const QVector<int> &pickedPrimitives() const { return picked; }
    // The shape shown on its own (Shape Viewer files), else null.
    ComplexShape *shownShape() const { return renderItem == 4 ? complexShape : nullptr; }
    // A crowd test scene (task humans 03) instead of the shown glTF human:
    // `count` people (0: none) of it and of the other human files given,
    // on a grid ahead of the camera (`columns` across, `across` metres
    // apart; rows `along` metres apart going away from it, the first
    // `start` metres ahead), a share of them walking in circles, a clips
    // file added to every human. The camera is put at `camera`, looking
    // along the rows (+x), `look` degrees up, and moves freely. Play
    // advances the crowd's time; captures fix it (setCrowdTime).
    struct CrowdOptions {
        int count = 0;
        QStringList humans;
        QString clipsFile;
        int columns = 10;
        float across = 1.5f;
        float along = 2.0f;
        float start = 2.0f;
        float walking = 0.3f;
        quint32 seed = 1;
        float camera[3] = {-2.0f, 1.7f, 0.0f};
        float look = 0.0f;
        // Sizes within 6 % either way.
        bool heights = true;
        // Over the people quality setting's tuning (0: the setting's): the
        // cap on own poses, the coverage factor (above 1 the meshes end
        // nearer; 1000: impostors all but at the camera), impostor
        // directions.
        int nearCap = 0;
        float coverageScale = 0.0f;
        int directions = 0;
        // The first person a player's character (task characters 01): a
        // controlled person (Crowd::control) at the grid's first place,
        // facing `way` (degrees about +y from +z), its clips Locomotion's:
        // moving at `velocity` (its frame: x to its left, z ahead; m/s),
        // crouching or not, an action's clips (by name) begun `actionAt`
        // seconds in, the last looped when `actionLoop`. The crowd's time
        // is how long it has moved, from the start at 30 steps a second.
        bool controlled = false;
        float velocity[2] = {0.0f, 0.0f};
        bool crouch = false;
        QStringList action;
        bool actionLoop = false;
        float actionAt = 0.0f;
        float way = 0.0f;
    };
    void setCrowd(const CrowdOptions &options);
    const CrowdOptions &crowdShown() const { return crowdOptions; }
    // A fixed time (seconds) for the crowd; negative: Play advances it.
    void setCrowdTime(double seconds) { crowdTime = seconds; }
    // The crowd drawn (its figures: Crowd::stats), null without one.
    const Humans::Crowd *crowd() const { return crowdScene.get(); }
public slots:
    void showEng(QString path, QString name);
    void showEng(Eng *e);
    void showEngSet(int id);
    void showCon(int id);
    void showConSimple(Consist *currentCon);
    void showConSimple(int id);
    void showCon(int aid, int id);
    // Texture directory of a shape opened on its own: a route SHAPES
    // directory uses the route's TEXTURES next to it, anything else the
    // shape's own directory. The same rule applies to .s and glTF files.
    static QString textureDirectory(const QString &shapePath);
    void showShape(QString path, QString texPath, ComplexShape **currentShape = NULL);
    void showShape(ComplexShape *currentShape = NULL);
    void cleanup();
    // Animation (task shapes 12): playing (a car's wheels and running gear
    // turning as if it ran at 15 km/h, a shape's own looping animation), a
    // shape's keyed parts at their last frame (else at rest), and a car's
    // parts open or up (CarAnimation's groups).
    void setAnimationPlaying(bool on);
    void setAnimationEnd(bool on);
    // `now`: at once (captures), else moving as Open Rails moves them.
    void setCarAnimation(int group, bool on, bool now = false);
    // Metres a shown car has gone (its wheels and running gear; captures).
    void setAnimationTravelled(double metres) { animationTravelled = metres; }
    // An analog clock's time (task shapes 22): the seconds after midnight
    // its hands show; 00:00 when a shape is shown, running while Play is on
    // (captures set it).
    void setClockSeconds(double seconds) { clockSeconds = seconds; }
    // glTF clips (task humans 02), by name, found once the shape has loaded:
    // the clip played (empty: the rest pose), a second one blended in by
    // weight at the same share of its length, the playing speed, and the
    // time (seconds; Play advances it). A clips file's clips are added to
    // the shown glTF shape (by joint names) once it has loaded.
    void setClipName(const QString &name) { clipName = name; }
    QString currentClipName() const { return clipName; }
    void setBlend(const QString &name, float weight) { blendName = name; blendWeight = weight; }
    void setBlendWeight(float weight) { blendWeight = weight; }
    void setBlendName(const QString &name) { blendName = name; }
    void setClipSpeed(float speed) { clipSpeed = speed; }
    void setClipTime(float seconds) { clipTime = seconds; }
    void setClipsFile(const QString &path) { clipsFile = path; clipsFileFor = nullptr; }
    QString currentClipsFile() const { return clipsFile; }
    // The shown shape's clips, empty when it has none (or is not loaded).
    QStringList currentClipNames() const;
    void flipConSelected();
    void leftConSelected();
    void rightConSelected();
    void deleteConSelected();
    void copyUnitConSelected();
    void pasteUnitConSelected();
    
signals:
    void selected(int id);
    void refreshItem();
    // A primitive picked in the view (-1: none, the background); `add`:
    // with Ctrl, to add to the picked ones or take it out.
    void primitivePicked(int primitive, bool add);
    
protected:
    void surfaceInitialize() override;
    void surfacePaint() override;
    void surfaceResize(int width, int height) override;
    void surfaceRelease() override;
    void paintEvent(QPaintEvent *event) Q_DECL_OVERRIDE;
    void wheelEvent(QWheelEvent *event) Q_DECL_OVERRIDE;
    void mousePressEvent(QMouseEvent *event) Q_DECL_OVERRIDE;
    void mouseReleaseEvent(QMouseEvent* event) Q_DECL_OVERRIDE;
    void mouseMoveEvent(QMouseEvent *event) Q_DECL_OVERRIDE;
    void showContextMenu(const QPoint & point);
    void keyPressEvent(QKeyEvent * event) Q_DECL_OVERRIDE;
    void keyReleaseEvent(QKeyEvent * event) Q_DECL_OVERRIDE;
    void timerEvent(QTimerEvent *event) Q_DECL_OVERRIDE;

private:
    RenderSurface *surface = nullptr;
    void renderFrame(bool selectionPass);
    // Draws the current item through this widget's renderer.
    void renderGathered(quint32 selectionId);
    // Owned; draws this widget's frames.
    Renderer *renderer = nullptr;
    // The shown shape's displays (task scripting 02), with sample data.
    std::unique_ptr<Ui::ShapeDisplays> displays;
    // Its cameras' and mirrors' surfaces (task scripting 11): its own, its
    // renderer's textures.
    Ui::ViewSurfaces viewSurfaces;
    ComplexShape *displaysShape = nullptr;
    void updateDisplays();
    void releaseDisplays();
    // Its exhaust frames (setExhaust): the particles' caps, clock and air;
    // the item shown (its smoke dropped when another is); the setting, read
    // once and when it changes.
    bool exhaust = false;
    int exhaustQuality = 1;
    bool exhaustSettingWatched = false;
    QElapsedTimer exhaustClock;
    const void *exhaustShown = nullptr;
    bool beginExhaustFrame();
    // Owned; a procedural warehouse interior for reflections.
    EnvironmentMap *environmentMap = nullptr;
    QPointF selectionPosition;
    void setupVertexAttribs();
    QBasicTimer timer;
    unsigned long long int lastTime;
    unsigned long long int timeNow;
    bool m_core;
    int m_xRot;
    int m_yRot;
    int m_zRot;
    int fps;
    QPointF m_lastPos;
    GLUU* gluu;
    float mousex, mousey;
    bool mousePressed = false;
    bool mouseRPressed = false;
    bool mouseLPressed = false;
    ComplexShape* complexShape = NULL;
    Eng* eng = NULL;
    Consist* con = NULL;
    Camera* camera = NULL;
    int renderItem = 0;
    QString mode = "";
    float rotY = M_PI;
    float rotZ = 0;
    Light light;
    bool selection = false;
    bool pickPrimitives = false;
    bool showSeats = false;
    QString seatsFor;
    std::unique_ptr<OglObj> seatLines[5];
    void pushSeats(RenderQueue &queue);
    bool pickAdd = false;
    QVector<int> picked;
    // Where the left button went down (widget pixels), to tell a click
    // from a drag.
    QPointF pressPosition;
    float backgroundGlColor[3];
    bool cameraInit = false;
    // Near clip distance, scaled with the shown shape so small ones are not clipped.
    float nearPlane = 0.2f;
    // showGenerated's objects (renderItem 6), their bounds; framing's zoom.
    QVector<OglObj*> generated;
    float generatedBound[6] = {0, 0, 0, 0, 0, 0};
    // setFrameBound's bound frames a shape too (a capture's focus), until another shape is shown.
    bool framesBound = false;
    float frameZoom = 1.0f;
    void deleteGenerated();
    // This frame's projection (without the camera) and depth planes, which
    // the renderer's screen-space effects need (setSceneProjection).
    float sceneProjection[16] = {};
    float sceneNear = 0.2f;
    float sceneFar = 1.0f;
    
    QMap<QString, QAction*> defaultMenuActions;
    bool animationPlaying = false;
    bool animationEnd = false;
    bool carGroups[CarAnimation::GroupCount] = {};
    bool carGroupsNow = false;
    // A shape opened on its own: its car parts, as an engine's are
    // (animate), and the shape it was found on.
    std::unique_ptr<CarAnimation> shapeCar;
    const ComplexShape *shapeCarFor = nullptr;
    int shapeCarParts = 0;
    // Metres a shown car has gone while playing.
    double animationTravelled = 0.0;
    // The shown shape's analog clock hands (task shapes 22), the shape and
    // part count they were found for, and the viewer's clock.
    std::vector<ShapeClock::HandPart> clockHands;
    const ComplexShape *clockFor = nullptr;
    int clockParts = -1;
    double clockSeconds = 0.0;
    // glTF clips (setClipName ...).
    QString clipName, blendName, clipsFile;
    float blendWeight = 0.0f, clipSpeed = 1.0f, clipTime = 0.0f;
    const ComplexShape *clipsFileFor = nullptr;
    void animateClips(float seconds);
    // The crowd test scene (setCrowd), made for the shown shape once it
    // has loaded; the camera put once.
    CrowdOptions crowdOptions;
    std::unique_ptr<Humans::Crowd> crowdScene;
    // The controlled person's blend (CrowdOptions::controlled), how long it
    // has moved and whether its action has begun.
    std::unique_ptr<Humans::Locomotion> crowdLocomotion;
    int controlledPerson = -1;
    float controlledAt[3] = {0.0f, 0.0f, 0.0f};
    double locomotionTime = 0.0;
    bool locomotionActed = false;
    void controlCrowd(double seconds);
    const ComplexShape *crowdFor = nullptr;
    bool crowdCameraPending = false;
    double crowdTime = -1.0;
    // core.rendering.humanQuality, read when a crowd is first made and when
    // it changes (the crowd is made again then); -1 not read yet.
    int humanQuality = -1;
    bool crowdActive() const { return crowdOptions.count > 0 && renderItem == 4 && complexShape != nullptr; }
    void buildCrowd();
    void animateCrowd(float seconds);
    // The settings above on what is shown, `seconds` after the last time.
    void animate(float seconds);
    void animateEng(Eng *shown);
};

#endif	/* GLSHAPEWIDGET_H */

