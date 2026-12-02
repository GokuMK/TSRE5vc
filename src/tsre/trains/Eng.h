/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors. 
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later. 
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef ENG_H
#define	ENG_H
#include <QString>
#include <QVector>
#include <QHash>
#include <future>
#include <memory>
#include <tsre/trains/EngLights.h>
#include <tsre/trains/CarAnimation.h>
#include <tsre/trains/CabControls.h>
#include <tsre/trains/CabPicker.h>
#include <tsre/trains/CabView.h>

struct SoundListener;
#include <vector>
#include <tsre/camera/CameraMount.h>
#include <tsre/camera/DisplayFocus.h>
#include <tsre/trains/VehicleDefinition.h>
#include <tsre/sound/CarSoundInput.h>
#include <tsre/trains/CarExhaust.h>
#include <tsre/maszyna/MaszynaLamps.h>
#include <tsre/maszyna/MaszynaSmoke.h>
#include <map>
#include <QStringList>
#include <QVector3D>

class RenderQueue;

class OglObj;
class GLUU;
class Ruch;
class SoundSource;
class TrackSound;
class CarSounds;
class PlayDriver;
struct SoundValues;
class TrainNetworkEng;
class ContentHierarchyInfo;
class CarLights;
class ComplexShape;
namespace Ui {
struct PlacedDisplays;
class DisplayDocument;
}

struct MapFeatures;

class Eng {
public:
    // The vehicle's footprint on the track for the map mode.
    void getMapFeatures(MapFeatures &features, int tileX, int tileZ);
    // Its file as read (task driving 01): made once, shared by every car
    // made from it, the editors and the simulation; never null (an empty
    // one for a file not read).
    std::shared_ptr<const VehicleDefinition> definition = VehicleDefinition::empty();
    using Coupling = VehicleDefinition::Coupling;
    using Cab3D = VehicleDefinition::Cab3D;
    QString name;
    QString path;
    QString pathid;
    QString hashid; // Cached logical key; pathid preserves the filename used for I/O.
    // Its shapes in each shape library (by the library's address): its own
    // and its freight animations' (as definition->freightAnims); -1 none.
    QHash<long long int, int> shapeIds;
    QVector<QHash<long long int, int>> freightShapeIds;
    // The states its extra shapes draw in, when it has a livery.
    std::vector<std::pair<ComplexShape *, unsigned int>> freightStates;
    unsigned int freightState(int index, ComplexShape *freight);
    // Parts of its own shapes hidden while its cab is ridden
    // (Cab3D::Viewpoint::hiddenParts), by the shape's state.
    struct HiddenParts {
        const ComplexShape *shape = nullptr;
        unsigned int state = 0;
        QStringList names;
    };
    std::vector<HiddenParts> hiddenOn;
    void hideParts(ComplexShape *shape, unsigned int state, const QStringList &names);
    void forgetHidden(const ComplexShape *shape, unsigned int state);
    QStringList partsHiddenFrom(bool drawn) const;
    // Its cab's light on its own shapes' light classes (Cab3D::lightClass).
    void lightCabClasses(ComplexShape *shape, unsigned int state);
    void releaseFreightStates();
    // Its shapes in the current shape library, loaded: its own, its extra
    // ones, its 3D cab's.
    QVector<ComplexShape *> usedShapes();
    // Its Lights block (task renderer 34), kept as its text by load() and
    // read on first use (the Consist Editor loads every car and needs no
    // lights), shared by its copies; null without one.
    const EngLights *getLights();
    // The state its lights show, set by its consist.
    EngLights::Train lightsTrain;
    // The cab's shape seen from a viewpoint (-1: the one ridden): a MaSzyna
    // end's cab model, else definition->cab3DShapePath; empty for none.
    QString cab3DShapePath(int viewpoint = -1) const;
    // The viewpoint in the cab at the end its shape faces (rear false) or
    // the other: the first looking that way (a start direction beyond 90
    // degrees either way looks back); -1 none.
    int cab3DViewpoint(bool rear) const;
    // Every viewpoint looking that way, in order (task maszyna 04: [1] in
    // the cab goes through them).
    std::vector<int> cab3DViewpoints(bool rear) const;
    // A camera riding it from that viewpoint: as getCameraPosition, the
    // origin at the head (placed as its shape is, tilted and leaning with
    // it); its mount there, looking and moving no farther than the cab
    // allows (false without the viewpoint).
    void cab3DCameraPosition(int viewpoint, float *out);
    bool cab3DMount(int viewpoint, CameraMount &mount) const;
    // Seen from inside its 3D cab, from that viewpoint (-1 not): the cab
    // drawn in place of its body (set by its consist).
    int cabViewpoint = -1;
    // The driven train's cab car or the cab ridden (set by its consist):
    // drawn in the lamps' tiles with its own shape, not as boxes (task
    // renderer 46 A).
    bool lampDetail = false;
    // The car the camera is in with the walking character (set by the view
    // each frame), null for none: with its cab view, the camera inside a
    // car, whose lamps' ambient fills light (task renderer 46 C).
    static const Eng *viewerCar;
    // The cars of the train the camera is in (its 3D cab ridden, the walking
    // character in one of its cars), set by the view each frame: never
    // standing (the static shadow maps leave them out; task renderer 50).
    static std::vector<const Eng *> viewerTrain;

    int flip = flip;
    int loaded = -1;
    bool kierunek = false;
    int ref = 0;
    Eng();
    Eng(Eng *o);
    virtual ~Eng();
    Eng(QString p, QString n);
    // `read`: its definition read already (EngLib::loadAll's workers), else
    // read here.
    Eng(QString src, QString p, QString n, std::shared_ptr<const VehicleDefinition> read = nullptr);
    void load(std::shared_ptr<const VehicleDefinition> read = nullptr);
    float getFullWidth();
    QString getCouplingsName();
    void select();
    void unselect();
    bool isSelected();
    void pushDrawBorder(RenderQueue &queue);
    void pushDrawBorder3d(RenderQueue &queue);
    bool engFilter(QString q);
    bool couplingFilter(QString q);
    bool searchFilter(QString q);
    // On the track at the position (node, distance), moved by offset
    // metres along it (behind when negative) in one go.
    void initOnTrack(float *tpos, int direction, QMap<int, int>* junctionDirections, float offset = 0);
    // Placed by the simulation (task simulation 01): its front and rear (as
    // the consist lists it) at those distances along those vector nodes,
    // each facing the node's way (direction 0) or the other (1).
    void placeOnTrack(int frontNode, float frontDistance, int frontDirection,
                      int rearNode, float rearDistance, int rearDirection);
    // Then moved on along the track by `metres` the way its train runs
    // (`backwards`: against the way its ends face), taking `junctions`'
    // branches; without them, not past the end of either end's node.
    void moveOnTrack(float metres, bool backwards, QMap<int, int> *junctions);
    void getCameraPosition(float *out = NULL);
    // What its sounds read (speed, throttle...); NULL without sound.
    const SoundValues *soundValues();
    void pushRenderItemOnTrack(RenderQueue &queue, float* playerT, quint32 selectionId, bool selected = false);
    // Whether the shapes it is drawn with have loaded (or failed): its 3D
    // cab's (`cab`), else its body's and its loads'; true when its own file
    // failed (never drawn).
    bool shapesLoaded(bool cab);
    void move(float m);
    float getCurrentElevation();
    float getTotalDistanceDownPath();
    void reload();
    bool isBroken();
    void updateSim(float deltaTime);
    float getCurrentSpeed();
    // `exhaustOwner`: its smoke's source (a consist's car; itself if none).
    void pushRenderItems(RenderQueue &queue, quint32 selectionId = 0, const void *exhaustOwner = nullptr);
    // Drawn on the track as part of a static consist (Consist): not animated,
    // in the cached static shadow maps and a roof in the sky enclosure (task
    // renderer 37), its place in their sums. Trains are animated, standing
    // or not (doors, pantographs).
    bool staticOnTrack = false;
    // Its placement's hash and when it last changed (WorldObj::clock, ms):
    // standing StandingMs, it goes into the lamps' cached maps (task
    // renderer 46).
    quint64 placedHash = 0;
    qint64 placedSince = 0;
    static constexpr qint64 StandingMs = 2000;
    // What it draws in its own frame (RenderQueue::CarBox::content): its
    // shapes loaded, its cab shown or not, its parts at rest; kept while a
    // part is on its way (its lamps' maps in its frame, task renderer 46 C,
    // drawn again once it rests).
    quint64 contentHash = 0;
    // Its cab's worked controls (levers, switches, handles) where their parts
    // show them, which goes into contentHash (task renderer 46 C: a lever
    // moved redraws the cab's lamps' maps as it moves; needles and clocks
    // never do).
    quint64 cabControlsHash = 0;
    // Its moving parts (task shapes 12): what they show (CarAnimation's
    // groups: doors, pantographs...), set by its consist or a viewer; and
    // how far its train has gone (metres, the simulation's distance
    // travelled; reversed: the train runs with the consist's rear ahead),
    // which turns its wheels and running gear.
    void setAnimated(CarAnimation::Group group, bool on, bool now = false);
    bool isAnimated(CarAnimation::Group group) const;
    void setTravelled(double metres, bool reversed);
    // The simulator's pantograph n (1 or 2) up (CarAnimation::setPantograph).
    void setPantograph(int n, bool up);
    // Its 3D cab's controls' values from its model (task driving 08), one
    // per control of `controls` (DrivenFrame::cabControls), with the stops
    // its script gives them (task maszyna 04); null: none (its cab's parts
    // keep their pose). Shown only while `controls` are its ridden cab's.
    void setCabControls(const std::vector<double> *values, std::shared_ptr<const CabControls> controls = nullptr,
                        std::shared_ptr<const CabStops> stops = nullptr);
    // Its driven cab's light, 0 off to 1 (task maszyna 04): its cab's shape
    // lit whole from inside, its driven end's light class (Cab3D::
    // lightClass) on its own shapes from outside.
    void setCabLight(float level);
    // The controls of the cab ridden (cabViewpoint's end), null for none.
    const CabControls *ridingCabControls() const;
    // Whether the ridden cab's control is dragged along its path (else
    // clicked), and the value a stop of it sends (NaN none); false and NaN
    // until its cab is posed.
    bool cabDragged(int control) const;
    double cabValueAt(int control, float stop) const;
    // What a ray meets in the 3D cab it drew last (task driving 08): the
    // ray's origin and direction in the view's space (the camera's tile, as
    // its placement); an interactive part's control (CabPicker), its parts
    // as posed. The parts' triangles are read on the first call.
    // Only the parts `accept` takes, where given (Eng::pickCabDisplay: the
    // screens').
    CabPicker::Hit pickCab(const float *origin, const float *direction,
                           const std::function<bool(const CabPicker::Part &)> &accept = {});
    // What a ray meets of the ridden cab's displays it drew last (task
    // scripting 07: touch): as pickCab, the nearest square of the cab's
    // displays (Ui::ShapeDisplays::pick): its document (null for none), how
    // far along the ray, the point in the document's pixels.
    struct CabTouch {
        std::shared_ptr<Ui::DisplayDocument> document;
        float distance = 0.0f;
        float x = 0.0f, y = 0.0f;
        // The display's face in the ray's space (task scripting 10: a
        // square's from its matrix, a replaced texture's from the triangle
        // met); `faced` false where it has none.
        bool faced = false;
        DisplayFocus::Face face;
    };
    CabTouch pickCabDisplay(const float *origin, const float *direction);
    // A control's display key (task scripting 07): the document of the
    // ridden cab's display its name gives (`<display>.<key>`, the display
    // by its name) and the key; null for a control without one.
    std::shared_ptr<Ui::DisplayDocument> cabDisplayKey(int control, QString &key) const;
    // A part's display key where it is one of its own (no control uses it,
    // CabPicker::Part::key): as cabDisplayKey, by the cab shape's part.
    std::shared_ptr<Ui::DisplayDocument> cabPartDisplayKey(int part, QString &key) const;
    // A cab's .sd aliases (ESD_TSREControlAlias) resolved: each control's
    // name, by control (`names`, empty none); a `<display>.<key>` alias on a
    // part no control uses, without a control named (task maszyna 08:
    // MaSzyna's screen buttons without an .mmd entry), a key of its own:
    // each of the cab's parts of that name with the alias (`keyParts`); the
    // others told (`problems`, `file` the cab's file name).
    static void resolveCabAliases(const CabControls &controls, const ComplexShape &cab, const QString &file,
                                  std::vector<QString> &names, std::vector<std::pair<int, QString>> &keyParts,
                                  QStringList &problems);
    // A lever's paths for dragging it: where points of one of its cab's
    // parts would be at its control's stops (CabPose::stops: key frames,
    // positions), up to `samples` of them, in the view's space. The points:
    // the one picked (`point`, in the view's space) and the ends of the
    // part's sphere along its axes (one of them far from the axis it turns
    // about). `current`: the stop its control shows now.
    bool cabPartPaths(int control, int part, const float *point, int samples,
                      std::vector<float> &stops, std::vector<std::vector<QVector3D>> &paths, float &current);
    // Each interactive part's middle in the view's space, by control (a
    // test's list of where they are on the screen).
    std::vector<std::pair<int, QVector3D>> cabControlCentres();
    // The view its 3D cab was last drawn in: the projection times the
    // camera, as the scene was gathered; false while no cab is placed. The
    // mouse picks in it, the frame on the screen (the camera may have moved
    // on with the train since).
    bool cabDrawnView(float *viewProjection) const;
    // A discrete sound trigger (its SMS files', Open Rails' numbers) on
    // its sounds (task driving 02).
    void soundEvent(int trigger);
    // A sound event by name (a script's send("sound", "relay")), heard by
    // sounds its definition makes (task maszyna 05); .sms ones take numbers.
    void soundEvent(const QString &name);
    // The 3D cab of it ridden: 1 the one at its model's front, 2 its rear,
    // 0 none (the listener's cab, task maszyna 05).
    int ridingCab() const;
    // The ridden cab's windows for the listener (task sound 03): its cab's
    // (listener.cab: 1 its model's front, 2 its rear) left and right, how
    // far open (its animation's way, else set or not, no faster than open in
    // a second) and where (its window part where it is drawn, else 0.7 m to
    // the driver's left or right of the listener), in the listener's tile.
    void soundWindows(SoundListener &listener);
    // A car of the driven train: its model's sound input (task sound 02),
    // which its sounds read instead of the stand-in's; null for none.
    void setSoundInput(const CarSoundInput *input);
    // A car of a modelled train: its model's exhaust (task driving 05), one
    // output per kind of its definition's emitters; null for none.
    void setExhaust(const CarExhaust *exhaust);
    // A MaSzyna car of the driven train: its cab's say of its lamps (task
    // maszyna 07, maszyna.lights); null for none (the train's rules).
    void setMaszynaCab(const MaszynaLamps::Cab *cab);
    // The train it is in (task scripting 02), given by that train: the
    // simulation's train (its index), whose data its displays show; -1 none
    // (a standing car, the editor's, a viewer's). Its place in it from its
    // front, and for a standing car its standing train's (task scripting
    // 03: its Car displays' car).
    void setTrain(int train, int car = -1, int standing = -1) {
        displayTrain = train;
        displayCar = car;
        displayStanding = standing;
    }
    // What its emitters give out, for the renderer: its model's, else the
    // test state with TSRE_EXHAUST_TEST=1 (testExhaust); null for nothing.
    const CarExhaust *exhaust();
    // Its animation, once its shape has loaded and it has been drawn (null
    // before).
    const CarAnimation *animation() const { return carAnimation; }
    // Where it was last drawn (task humans 06: its doors for people): its
    // body's matrix as placed (the queue's transform at its shape's origin,
    // relative to the camera's tile then), that tile (x, editor z) and when
    // (WorldObj::clock(), ms); false before it has been drawn.
    bool lastDrawn(float *matrix, int *tile, qint64 *when) const;
    // Its body's matrix now, as the next paint places it (task characters
    // 03: a character riding it steps before the paint, which lastDrawn
    // gives a tick late): relative to a tile (x, editor z); false before
    // it is on the track.
    bool placedMatrix(const float *tile, float *matrix);
    // How far a camera in its 3D cab may move from the head's place
    // (metres either way: across, up, along) and a move key's step.
    static constexpr float CabMove[3] = {0.5f, 0.3f, 0.5f};
    static constexpr float CabMoveStep = 0.05f;
    float *getCurrentPositionOnTrack();
    void fillContentHierarchyInfo(QVector<ContentHierarchyInfo*>& list, int parent);
    // The nearest sound region item ahead of (or behind) the car on its
    // way within 8 km: its distance and track type, or -1.
    float soundRegion(bool ahead, int *trackType);
    // Its sounds: the outside .sms, the cab's when it leads (heard riding
    // it), the wheels' for the track type; their values from its motion and
    // the leading car's throttle and brake (0 to 1). cutoff: how far its
    // sounds are heard (the train's length and more).
    void updateSounds(bool lead, int trackType, float speed, float move, float throttle, float brake,
                      float cutoff, float seconds);
    // The train it runs in and a number its sounds pick by (its UiD), given
    // by that train before updateSounds: a car's random picks stay the
    // same at every load (task maszyna 05).
    void setSoundOwner(const void *train, quint32 seed) {
        soundTrain = train;
        soundSeed = seed;
    }
    // The stand-in driver's throttle and brake (the leading car's).
    float soundThrottle() const;
    float soundBrake() const;
    // Its sounds stopped, made again by the next updateSounds (a train
    // gone out of hearing).
    void silenceSounds();
private:
    // The 3D cab's shape (cab3DShapePath) in each shape library, double
    // sided: added when first drawn from inside.
    QHash<long long int, QHash<QString, int>> cab3DShapeIds;
    // The cab's shape seen from a viewpoint (-1: the one ridden) in the
    // current shape library, null without one.
    ComplexShape *cab3DShapeOf(long long int shapeLibId, int viewpoint = -1);
    CarLights *carLights = NULL;
    // Its moving parts posed in a state of its own of the shape drawn
    // (poseShape), made when that shape is first drawn loaded.
    CarAnimation *carAnimation = nullptr;
    // Its model's front for its sounds (updateSounds, the sound's
    // coordinates); its four windows' heard opening (task sound 03).
    bool soundPlaced = false;
    float soundFront[3] = {0.0f, 0.0f, -1.0f};
    float windowsHeard[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    ComplexShape *posedShape = nullptr;
    unsigned int posedState = 0;
    // Its displays (task scripting 02), in its posed state; let go of the
    // state before it goes (dropDisplays).
    std::unique_ptr<Ui::PlacedDisplays> displays;
    int displayTrain = -1;
    int displayCar = -1;
    int displayStanding = -1;
    void dropDisplays();
    // Its ridden 3D cab's displays (task scripting 07), in the cab's posed
    // state, as its body's are; let go of before that state goes
    // (dropCabDisplays).
    std::unique_ptr<Ui::PlacedDisplays> cabDisplays;
    // Its ridden cab's displays from the cab's description (a MaSzyna
    // .mmd's pyscreen lines, CabControls::displays), made as it is posed.
    QVector<ShapeDisplays::Display> cabScreens;
    void dropCabDisplays();
    // Its 3D cab posed in a state of its own (task driving 08): the cab's
    // parts bound to the ridden cab's controls (CabControls::bind), posed
    // from the values its model gives for them (setCabControls) and the
    // stops it gives; the clock's last time (-1: not posed yet).
    unsigned int poseCab(ComplexShape *cab);
    std::vector<double> cabValues;
    // Its ridden cab's control names (task scripting 07): the cab shape's
    // .sd's ESD_TSREControlAlias lines, a name a control (empty none), made
    // as its cab is posed; the problems told once to the cab's author.
    std::vector<QString> cabControlNames;
    // Its parts that are display keys of their own (resolveCabAliases).
    std::vector<std::pair<int, QString>> cabKeyParts;
    // The document and key a `<display>.<key>` name gives (null: none).
    std::shared_ptr<Ui::DisplayDocument> cabDisplayKeyNamed(const QString &name, QString &key) const;
    void nameCabControls(const CabControls &controls, const ComplexShape &cab);
    std::shared_ptr<const CabControls> cabValuesFor;
    std::shared_ptr<const CabStops> cabStops;
    float cabLightLevel = 0.0f;
    ComplexShape *posedCab = nullptr;
    unsigned int posedCabState = 0;
    std::shared_ptr<const CabControls> posedCabControls;
    std::unique_ptr<CabPose> cabPose;
    // The values its sounds last heard of the cab's controls (task maszyna
    // 05), and whose they were.
    std::vector<double> cabValuesSounded;
    const CabControls *cabControlsSounded = nullptr;
    qint64 cabClock = -1;
    // The viewpoint ridden looks back (a rear cab).
    bool cabRear() const;
    // Where its cab was last drawn (the queue's transform) and the view it
    // was drawn in (cabDrawnView), and its parts for the mouse (pickCab):
    // read on a worker when the cab is first posed (some tens of
    // milliseconds, 0.2 s for the EP09's).
    float cabPlacement[16] = {};
    float cabView[16] = {};
    bool cabPlaced = false;
    std::shared_ptr<const CabPicker> cabPicker;
    // Its result taken (get) on the main thread only, whatever ends it, so
    // the shape read for it is let go there (CabPicker::load).
    std::future<CabPicker::Loaded> cabPickerLoad;
    bool animationWanted[CarAnimation::GroupCount] = {};
    // The simulator's pantographs up (setPantograph), -1 not set.
    signed char pantographs[2] = {-1, -1};
    // Metres in its own frame (+ toward its shape's front): gone, and taken
    // by the animation; the train's distance last told.
    double carTravelled = 0.0, carTravelledSeen = 0.0;
    double trainTravelled = 0.0;
    bool trainTravelledKnown = false;
    qint64 animationClock = -1;
    // The last placement on its carriers (placeOnCarriers), for the ends,
    // roll and flip it was for.
    bool placedKnown = false, placedOk = false;
    float placedKey[16];
    // Where it was last drawn (lastDrawn).
    float drawnMatrix[16] = {};
    int drawnTile[2] = {0, 0};
    qint64 drawnWhen = -1;
    float placedEnds[14];
    std::vector<float> placedTurns;
    // The shape's state to draw it with, its parts posed; bogieTurns as
    // CarAnimation::pose takes them.
    unsigned int poseShape(ComplexShape *carShape, const std::vector<float> *bogieTurns);
    // Its shape's lights its ENG lights bind switched in the state (task
    // shapes 14), the queue's light reach widened for them while the shape
    // draws; returns the reach to put back after.
    float switchShapeLights(RenderQueue &queue, ComplexShape &carShape, unsigned int state);
    // A MaSzyna car's model's lamps and smoke sources (task maszyna 07),
    // found once its shape has loaded it; whether they are known.
    bool findMaszynaParts();
    // A MaSzyna car's lights: its model's lamps, lit as its train and its
    // cab say; null before its shape loads or without lamps.
    const EngLights *maszynaLights();
    // Its lamp parts shown or hidden as they are lit, in its state.
    void switchLampParts(ComplexShape *carShape, unsigned int state);
    // On its bogie pivots and axles (CarAnimation::carriers) rather than its
    // ends: the ends of the line the body lies on (as the drawing takes
    // them) and each bogie's turn; false (as it was) before its animation
    // exists or without carriers.
    bool placeOnCarriers(const float *front, const float *rear, float roll, float *placedFront,
                         float *placedRear, std::vector<float> &bogieTurns);
    long long int resolveShapeIds();
    // Drawn between two places on the track (as getDrawPositionOnTrNode
    // gives them: x, y, z, angle, slope, tile x, tile z), its front and rear
    // as the consist lists it, leaning by roll (superelevation), turned when
    // flipped; its footprint for the map between two such places.
    // lift: the car raised with superelevation's track centre (task tracks
    // 16), m.
    void pushRenderItemBetween(RenderQueue &queue, const float *playerT, quint32 selectionId, bool selected,
                               const float *front, const float *rear, float roll, bool flipped,
                               const std::vector<float> *bogieTurns = nullptr, float lift = 0.0f);
    void getMapFeaturesBetween(MapFeatures &features, int tileX, int tileZ, const float *front,
                               const float *rear) const;
    // Its emitters' gas this frame to the smoke and steam (task renderer
    // 41), placed by its car's matrix in the scene; `preview`: the test
    // state's values (the Shape Viewer, without the simulation); `owner`:
    // the source it is (itself if none).
    void emitExhaust(const float *model, bool preview = false, const void *owner = nullptr);
    // A MaSzyna diesel's: out of its model's smoke sources (task maszyna 07).
    void emitMaszynaSmoke(const float *model, bool preview, const void *owner);
    void initBorder();
    bool selected = false;
    OglObj *borderObj = NULL;
    OglObj *borderObj3d = NULL;
    Ruch *ruch1 = NULL;
    Ruch *ruch2 = NULL;
    
    // The cab .sms ("Sound" of the Engine section), heard riding it.
    SoundSource *cabSound = NULL;
    bool cabSoundTried = false;
    TrackSound *trackSound = NULL;
    SoundSource *outsideSound = NULL;
    bool outsideSoundTried = false;
    // Sounds its definition makes in place of the .sms ones (soundsMaker,
    // task maszyna 05), the train it runs in, its seed.
    std::unique_ptr<CarSounds> carSounds;
    const void *soundTrain = nullptr;
    quint32 soundSeed = 0;
    SoundValues *soundData = NULL;
    float curveForceHeard = 0;
    float angleOfAttackHeard = 0;
    float variable2Heard = 0;
    // Its model's sound input (setSoundInput), and whether it has one.
    CarSoundInput soundInput;
    bool hasSoundInput = false;
    // Its model's exhaust (setExhaust), whether it has one, the test state.
    CarExhaust exhaustOutput;
    bool hasExhaust = false;
    std::unique_ptr<CarExhaust> exhaustTest;
    // Its MaSzyna lamps and smoke sources (task maszyna 07): found once its
    // shape loads; the lights of each lit set kept (CarLights holds them by
    // address); its cab's say; the set its parts show and in which state.
    std::shared_ptr<const MaszynaLamps::Lamps> maszynaLamps;
    std::vector<MaszynaSmoke::Source> maszynaSmoke;
    bool maszynaPartsLooked = false;
    std::map<quint64, std::shared_ptr<EngLights>> maszynaLightSets;
    MaszynaLamps::Cab maszynaCab;
    quint64 maszynaPartsLit = ~quint64(0);
    unsigned int maszynaPartsState = ~0u;
    // It plays the cab's sounds (the leading or the driven car).
    bool soundLead = false;
    PlayDriver *driver = NULL;
    float currentSpeed = 0;
    
    TrainNetworkEng* networkEng = NULL;
};

#endif	/* ENG_H */

