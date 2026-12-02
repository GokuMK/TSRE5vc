#pragma once
#include <QString>
#include <QStringList>
#include <QVector>
#include <functional>
#include <memory>
#include <tsre/fileFunctions/SimisDocument.h>

class CabControls;
class CabView;
class CarSounds;
class EngLightsBlock;
struct MaszynaVehicle;

// One ENG or WAG file as read (task driving 01): made once, never changed
// after, and shared by const pointer between the editor's cars (Eng) and the
// simulation thread. Its document holds every key of the file and its
// includes (the key catalogue, VehicleKeys, gives their units); the fields
// below are those C++ reads, in SI, read as Open Rails reads them: the last
// value given wins, couplings add. No Game, renderer or editor parts.
struct VehicleDefinition {
    struct Coupling {
        QString type;
        // Spring ( r0 ( ... ) ), metres; its velocity as written.
        float r0[2] = {0.0f, 0.0f};
        float velocity = 0.0f;
    };
    // A freight animation: MSTS's FreightAnim (its shape) or Open Rails'
    // FreightAnimStatic (a shape and its offset, metres).
    struct FreightAnim {
        QString shape;
        // The shape's file (files()).
        QString path;
        float offset[3] = {0.0f, 0.0f, 0.0f};
        // A MaSzyna low-poly interior (`lowpolyinterior:`): inside the car's
        // shell, so from outside its glass lies behind the car's own (Eng
        // sorts it so, RenderQueue::setBlendedBehind).
        bool interior = false;
    };
    // Its Open Rails 3D cab (ORTS3DCab, ORTSAlternate3DCabViewPoints in the
    // Wagon section; the user's 2026-10-23): the shape files named, in
    // order, and the viewpoints: the head's place in the car's shape
    // (metres), where it looks at the start (degrees: down, round from
    // ahead) and how far it may turn from there (degrees; 0 free).
    // A MaSzyna vehicle's (task maszyna 04) from its .mmd: a viewpoint at
    // each end's driver, each with its cab model.
    struct Cab3D {
        struct Viewpoint {
            float position[3] = {0.0f, 0.0f, 0.0f};
            float start[3] = {0.0f, 0.0f, 0.0f};
            float limit[3] = {0.0f, 0.0f, 0.0f};
            // The shape seen from it, a file: a MaSzyna end's cab model;
            // empty: the definition's (cab3DShapePath; Open Rails keeps one).
            QString shape;
            // How far the head moves: within this box (x1 y1 z1 x2 y2 z2, the
            // car's shape space; a MaSzyna cab's), else Eng::CabMove round
            // where it starts.
            bool hasBox = false;
            float box[6] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
            // Parts hidden on the car's own shapes (its body, its extra
            // shapes) while it is ridden from here, by name: what its cab's
            // shape stands in for (a MaSzyna low-poly interior's cab<N>; all
            // three with jointcabs).
            QStringList hiddenParts;
        };
        QStringList shapes;
        QVector<Viewpoint> viewpoints;
        // Positions given in a space mirrored in x from the car's shape
        // space (Open Rails' for an MSTS shape, whose root mirrors x); a
        // MaSzyna model's are its own.
        bool mirrored = true;
        // The controls of its front cab and its rear one (task maszyna 04):
        // an ENG's .cvf serves both (Open Rails keeps one cab view), a
        // MaSzyna vehicle has a cab at each end. Null without.
        std::shared_ptr<const CabControls> controls[2];
        // The class of the car's own shapes its front and its rear cab's
        // light lights (ComplexShape::setClassLight; a MaSzyna low-poly
        // interior's cab1, cab2), seen from outside; empty for none. Its cab's
        // shape is lit whole from inside.
        QString lightClass[2];
    };
    // Where its resistance came from: Open Rails' Davis coefficients,
    // MSTS's Friction converted, Open Rails' default from the mass; none
    // without a mass.
    enum class Resistance { None, Davis, Friction, Default };

    // Reads `name` in `folder` (the vehicle's folder, MSTS's), its copy in
    // folder/OPENRAILS when `openRails` and there is one. `game` is the game
    // folder: the roots and the folder check (SimisDocument); `route` the
    // route's folder for [[Route]] (Game::routeFolder), empty for none.
    static std::shared_ptr<const VehicleDefinition> read(const QString &folder, const QString &name,
                                                         const QString &game, bool openRails,
                                                         const QString &route = QString());

    // An empty definition: a car's before its file is read.
    static const std::shared_ptr<const VehicleDefinition> &empty();

    // A MaSzyna vehicle's (task maszyna 02; `name` is <type>|<skin>.mmd):
    // what its files say, null for MSTS content, and its livery. Such a
    // definition has no document.
    std::shared_ptr<const MaszynaVehicle> maszyna;
    QString skin;
    // Open Rails' default from the mass, into the resistance fields.
    static void fillDefaultResistance(VehicleDefinition &def);

    // The file read and the vehicle's folder ([[Vehicle]]).
    QString path;
    QString folder;
    // The route's folder its [[Route]] meant; empty for none.
    QString route;
    // Every key, through its includes.
    std::shared_ptr<const SimisDocument> document;
    bool ok() const { return maszyna != nullptr || (document && document->ok()); }
    // The file read and every file its includes read.
    QStringList files() const;

    // Names: the first Wagon block's, the one shown (the last Name given,
    // in any section), TSRE's search keywords.
    QString engName;
    QString displayName;
    QString searchKeywords;
    // Wagon ( Type ), Engine ( Type ), both as "Type-EngineType"; the
    // editors' kind: 1 carriage, 2 freight, 3 tender, 4 electric, 5 diesel,
    // 6 steam, 0 other.
    QString type;
    QString engType;
    QString typeHash;
    int wagonTypeId = 0;
    QString brakeSystemType;
    // Its brake system as the simulation takes it: brakeSystemType, or a
    // MaSzyna vehicle's from its .fiz on first use (task maszyna 03).
    QString brakeSystem() const;
    // Its shape and freight animations, as written, and the shape's file.
    QString shape;
    QString shapePath;
    QVector<FreightAnim> freightAnims;
    // Its length with its coupler (the first's r0), as the editor lines
    // cars up and the simulation measures trains.
    float length() const { return (couplings.isEmpty() ? 0.0f : couplings[0].r0[0]) + size[2]; }
    // Metres: width, height, length; kg; the wheels' radii (the Engine
    // section's are the driving wheels).
    float size[3] = {0.0f, 0.0f, 0.0f};
    double massKg = 0.0;
    float wheelRadius = 0.0f;
    float driverWheelRadius = 0.0f;
    QVector<Coupling> couplings;
    // An engine's force (N), power (W), top speed (m/s), current (A).
    double forceN = 0.0;
    double powerW = 0.0;
    double maxSpeedMps = 0.0;
    double maxCurrent = 0.0;
    // As written: Open Rails' Davis A, B, C (N, N/(m/s), N/(m/s)²) where
    // given, MSTS's Friction (C1, E1, V2, C2, E2).
    double davis[3] = {0.0, 0.0, 0.0};
    bool hasDavis = false;
    double friction[5] = {0.0, 0.0, -1.0, 0.0, 0.0};
    bool hasFriction = false;
    // Its resistance worked out as Davis coefficients (the third for any
    // vehicle but the leading one, and for the leading one), and from what.
    double resistance[3] = {0.0, 0.0, 0.0};
    double resistanceLeading = 0.0;
    Resistance resistanceFrom = Resistance::None;
    // It carries passengers (PassengerCapacity, an EMU's power car too).
    bool passengerCapacity = false;
    // The outside .sms (Wagon) and the cab's (Engine), as written, and their
    // files (empty where none is there).
    QString soundFile;
    QString cabSoundFile;
    QString soundPath;
    QString cabSoundPath;
    // Engine ( CabView ): the 2D cab's .cvf as written, and its file.
    QString cabViewFile;
    QString cabViewPath;
    // Null without one; the shape drawn for it: the last named that is
    // there (Open Rails keeps one shape for its cabs), empty for none.
    std::shared_ptr<const Cab3D> cab3D;
    QString cab3DShapePath;
    // The 3D cab's .cvf (task driving 08), found as Open Rails finds it:
    // beside the cab's shape by its name, else the CabView file in
    // CABVIEW3D, else in CABVIEW (the 2D cab's); none without the shape or
    // a file there.
    QString cab3DViewPath;
    std::shared_ptr<const CabView> cab3DView;
    // Its 3D cab: its ENG's (cab3D), else what cab3DMaker makes, on first
    // use (task maszyna 04; from any thread: the scan of the trainsets makes
    // none); null without one.
    std::shared_ptr<const Cab3D> cab3DOf() const;
    // Its front or rear cab's controls (Cab3D::controls), null for none.
    std::shared_ptr<const CabControls> cab3DControlsAt(bool rear) const;
    // Makes its 3D cab when first asked, where its file says it later (a
    // MaSzyna vehicle's from its .mmd); empty for none.
    std::function<std::shared_ptr<const Cab3D>(const VehicleDefinition &)> cab3DMaker;
    // Sounds a car of it plays in place of the .sms ones (MaSzyna's .mmd,
    // task maszyna 05), made when the car is first heard; seed: a number
    // its random picks go by (its UiD). Empty: the .sms ones.
    std::function<std::unique_ptr<CarSounds>(quint32 seed)> soundsMaker;
    mutable std::shared_ptr<const Cab3D> cab3DMade;
    mutable bool cab3DMakerRan = false;
    // Its combined handle's split (Engine ( EngineControllers (
    // Combined_Control ( min max split ... ) ) ), a share of the handle's
    // travel as Open Rails reads it; -1 without one. Its 3D cab's handle
    // shows the split's frame only there (task driving 08).
    float combinedSplit = -1.0f;
    // Its Lights block (task renderer 34) as its text, read on first use
    // (on the main thread); null without one.
    std::shared_ptr<EngLightsBlock> lights;
    // Its effects' emitters (task driving 05), as Open Rails reads them:
    // Wagon ( Effects ( SpecialEffects ( … ) ) ) for any vehicle, Engine
    // ( Effects ( DieselSpecialEffects ( … ) ) ) for a diesel and
    // SteamSpecialEffects for a steam engine, each `name ( x y z  dx dy dz
    // diameter )`, every block's added in file order. The name as written
    // and its kind (exhaustKind), its place in the car's shape and its
    // direction (a unit vector; up where none is given), MSTS's axes as
    // written, metres.
    struct Emitter {
        QString name;
        QString kind;
        float position[3] = {0.0f, 0.0f, 0.0f};
        float direction[3] = {0.0f, 1.0f, 0.0f};
        float diameter = 0.0f;
    };
    QVector<Emitter> emitters;
    // Its emitters' kinds, each once, in the order first met (CarExhaust's).
    QStringList exhaustKinds;
    // A number of its file at a path ("wagon(maxbrakeforce"), the value at
    // `index` of the last such block, in SI by the key catalogue (its
    // quantity and default unit); `otherwise` where the file has none.
    double number(QAnyStringView path, int index = 0, double otherwise = 0.0) const;
    // A text of its file at a path ("wagon(brakeequipmenttype"), the value
    // at `index` of the last such block; empty where it has none.
    QString text(QAnyStringView path, int index = 0) const;
    // Problems found in its fields (the document has the file's own).
    QVector<SimisDocument::Problem> problems;

    // A file named in it (`written` in `holder`, a file of its document),
    // as all of TSRE finds it (the user's, 2026-10-28): with a root at its
    // start, where the root says (SimisDocument::resolve), told among the
    // problems when it cannot be; without one, the first of `folders`
    // holding it (Open Rails' places for such a file), else in the first.
    QString file(const QString &written, const QString &holder, const QStringList &folders,
                 const QString &game);
};
