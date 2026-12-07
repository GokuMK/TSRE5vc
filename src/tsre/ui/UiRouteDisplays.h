/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef UIROUTEDISPLAYS_H
#define UIROUTEDISPLAYS_H

#include <QHash>
#include <QSize>
#include <QString>
#include <QVector>
#include <memory>
#include <vector>
#include <tsre/camera/DisplayFocus.h>

#include <tsre/shape/ShapeDisplays.h>
#include <tsre/tdb/StationPlatforms.h>
#include <tsre/ui/UiDisplayDocument.h>
#include <tsre/renderer/ViewRequest.h>

class ComplexShape;
class RenderQueue;
class Renderer;
class TDB;

namespace Sim {
struct Vehicle;
struct SimulationInput;
struct SimulationFrame;
struct TrainPlan;
struct TrainState;
}

namespace Ui {

class ShapeDisplays;
struct PlacedDisplays;

// The route's displays (task scripting 02): the placed objects' displays,
// each bound on its first drawn frame to the platform line nearest it (a
// square: a few metres in front of it, where its readers stand), nothing
// stored; and the trains' cars' displays, bound to the train each car's
// train gives it. Their documents are shared by all the displays showing
// the same document with the same inputs at the same size (a train's cars
// one), and drawn when due while at least one of them is in view, a few a
// frame (redraws()), at the world clock's time (the simulation's), with the
// simulation's trains' departures and arrivals, or a train's data. GUI
// thread only.
class RouteDisplays {
public:
    static RouteDisplays &instance();

    // A placed object drawn, after its shape's own submission (the same
    // transform; `matrix` its own, on its tile), `distance` metres from the
    // camera: its displays made once its shape has loaded, bound again when
    // it moves, changes its shape or its state, then pushed. The object
    // keeps `placed` (null for one without displays). Its tile as world
    // objects keep it (y: minus MSTS's tile z); its UiD (task scripting 14:
    // Share ( Object )).
    void push(std::unique_ptr<PlacedDisplays> &placed, RenderQueue &queue, ComplexShape &shape,
              unsigned int stateId, int tileX, int tileY, const float *matrix, quint32 selectionId,
              float distance, int uid = -1);
    // A placed object or a car about to be drawn, before its shape's own
    // submission: the state's textures as its documents' are now
    // (ShapeDisplays::overrideTextures; nothing before its displays are
    // made or after it changes its shape or state: push binds them again).
    void overrideTextures(const std::unique_ptr<PlacedDisplays> &placed, ComplexShape &shape,
                          unsigned int stateId);
    // A car drawn, after its shape's own submission in its state: the same
    // for its displays, bound again when its train (the simulation's, as its
    // train gives it; -1 none), its place in it (task scripting 03: `car`
    // from its front, in the train or in standing train `standing`), shape
    // or state change.
    // A cab's displays from its description (`described`, task scripting
    // 07: a MaSzyna .mmd's pyscreen lines) besides its shape's own, an
    // .sd's display on the same image winning.
    void pushCar(std::unique_ptr<PlacedDisplays> &placed, RenderQueue &queue, ComplexShape &shape,
                 unsigned int stateId, int train, int car, int standing, quint32 selectionId, float distance,
                 const QVector<::ShapeDisplays::Display> *described = nullptr);

    // A frame of the view, before its scene is gathered: the documents seen
    // in the frame before drawn when due, at most the frame's budget
    // (core.rendering.displayRedraws); those no display holds any more
    // freed; the textures of those not seen for a while freed
    // (core.rendering.displayKeepUnseen, seconds), their documents kept
    // loaded and drawn again first when seen.
    void frame(Renderer &renderer);
    // The views of the cameras and mirrors (task scripting 11) due after
    // this frame's scene is gathered, from `eye` (submission space): for
    // the renderer (Renderer::drawViews), then given back (viewsDrawn).
    std::vector<ViewRequest> views(const Renderer &renderer, const float *eye);
    void viewsDrawn(const std::vector<ViewRequest> &requests);
    // A document due: how long it is overdue (ms; DisplayDocument::waiting),
    // how far its nearest display is (m) and whether its draw loads it.
    struct Due {
        qint64 waiting = 0;
        float distance = 0.0f;
        bool loads = false;
    };
    // Which of them a frame draws (their indices): at most `budget`, one of
    // them loaded (a load costs tens of times a redraw), the longest overdue
    // first, one never drawn before any, a farther one as if it became due
    // later (10 ms a metre). None is left out for good: one waiting grows
    // past those drawn again.
    static std::vector<int> redraws(const std::vector<Due> &due, int budget);
    // Every document's texture freed (its renderer goes); drawn again when
    // seen.
    void release(Renderer &renderer);
    // Released, and every document and platform line forgotten (a route
    // left, task editor 10: they are kept by platform item, station, train).
    void clear(Renderer &renderer);

    // A platform line: the TDB's two platform items, its station and its
    // name (trimmed); start -1 for none.
    struct Platform {
        int start = -1;
        int end = -1;
        QString station;
        QString name;
    };
    // The platform line of `tdb` nearest a point within 300 m (x and z,
    // MSTS's: a tile × 2048 + its position), along its track.
    Platform nearestPlatform(TDB &tdb, double x, double z);
    // The key displays pool their document by (displays with one key show
    // one document): its file, size, refresh rate and input, the identity
    // of what its input names (a platform line, a station, a train, a car),
    // its power and parameters, bottom-up; then its Share's part (task
    // scripting 14), which only splits: `object` a placed object's own
    // ("tile x y UiD"; empty for a car, whose own is its train, car and
    // standing).
    static QString documentKey(const ::ShapeDisplays::Display &d, const QString &path, QSize size,
                               const Platform &platform, int train, int car, int standing,
                               const QString &object, bool bottomUp);
    // What a display bound to `platform` shows at `now` (seconds after
    // midnight, the plans' clock): its station's name, its platform's (not
    // for Station); for Platform, the stops at its line; for Station, at its
    // station's. Departures (not a train's last stop, unless a timetable
    // books it to leave there: two times, it runs on beyond the route) and
    // arrivals (not where it starts), booked times, by time; a stop passed is left out (by
    // the train's state in `frame`; without one, by its booked time), and so
    // is a train finished. A row's origin: the station of the train's first
    // stop, its destination: of its last (none where that is this stop: it
    // comes onto the route or leaves it here). The delay: minutes, the
    // train's now (leaving late where it stands, past its next stop's
    // arrival, past its start). Its extras: the train's (a timetable's
    // #tsre.extra.<key> rows). For Platform, its trains instead (task
    // scripting 03): each once, by its next time there (its arrival until
    // it arrives, then its departure), the first PlatformTrainsWithCars with
    // their cars; each row has its booked arrival and departure.
    static DisplayDocument::Data data(::ShapeDisplays::Display::Input input, const Platform &platform,
                                      const TDB &tdb, const Sim::SimulationInput *in,
                                      const Sim::SimulationFrame *frame, double now);
    // What a car's display shows of its train (Train): its name, its first
    // and last stops' stations, where it is on its way by its state in
    // `frame` (DisplayDocument's `train`: its state, the stop it stands at,
    // its next and its previous, their booked times, the metres to the next
    // where its route has them; approaching within ApproachDistance; without
    // a state, no state and its first stop next), its delay as the boards
    // have it, its extras, its cars as they are in `frame` (else its plan's;
    // task scripting 03). Nothing for no train.
    static DisplayDocument::Data trainData(int train, const TDB &tdb, const Sim::SimulationInput *in,
                                           const Sim::SimulationFrame *frame, double now);
    // An Eng display's train's driver's timetable (task explore 09): its
    // book (Sim::SharedRouteBook, made once), its front's place along it by
    // `frame`, its stops' km and line speed from the book's rows.
    static void addBook(DisplayDocument::Train &shows, int train, const TDB &tdb, const Sim::SimulationInput *in,
                        const Sim::SimulationFrame *frame);
    // A Car display's: its train's (trainData) and its car, `car` from the
    // train's front; a standing train's car (`standing` its place in the
    // frame's, `train` -1): its car only.
    static DisplayDocument::Data carData(int train, int car, int standing, const TDB &tdb,
                                         const Sim::SimulationInput *in, const Sim::SimulationFrame *frame,
                                         double now);
    // A vehicle as documents have it (`index` its place from the train's
    // front, `reversed` its train running toward its last car); a standing
    // train's car in `frame` (none when not there).
    static DisplayDocument::Car carOf(const Sim::Vehicle &vehicle, int index, bool reversed = false);
    // A car's doors as documents have them (task maszyna 08), from doors in
    // its shape's frame (`z` along it, +z its front; `x` across, + its
    // left): each from the car's end that leads, its side as the driver
    // sees it. `facing` 1 when the car's front leads, -1 when it trails (it
    // is turned round in its train, or its train runs reversed).
    static QVector<DisplayDocument::Car::Door> doorsOnCar(const std::vector<float> &z, const std::vector<float> &x,
                                                          const std::vector<float> &width, float length, int facing);
    // A train's cars as they are in `frame` (else its plan's).
    static QVector<DisplayDocument::Car> carsOf(int train, const Sim::SimulationInput *in,
                                                const Sim::SimulationFrame *frame);
    // A platform's first trains given their cars (task scripting 03).
    static constexpr int PlatformTrainsWithCars = 2;
    // Where a train is on its plan, by its state (null: not known): the
    // stop it stands at or runs to (-1 none), standing there, and how late
    // it is now in seconds (leaving late where it stands, past its next
    // stop's arrival, past its start; 0 early or past 12 hours). The boards
    // show its whole minutes; the explore mode's wait (task explore 06)
    // counts with it.
    struct Progress {
        int at = -1;
        bool standing = false;
        double late = 0.0;
    };
    static Progress progress(const Sim::TrainPlan &plan, const Sim::TrainState *state, double now);
    static DisplayDocument::Car standingCar(const Sim::SimulationFrame *frame, int standing, int car);
    // An Eng display's values (task scripting 07): its car's, `car` from its
    // train's front, as its model publishes them in `frame` (a driven
    // train's, a heard one's), with its train's `speed` (m/s, either way)
    // and `distance` (m travelled) as the HUD has them and its car's
    // `latitude` and `longitude` (degrees, by the route's projection, where
    // it has one); none for another train.
    static QVariantHash engValues(const Sim::SimulationFrame *frame, int train, int car);
    // Its cab's controls' values by label (task scripting 07: direct
    // access): the driven train's cab's, on its car; none elsewhere.
    static QVariantHash cabValues(const Sim::SimulationFrame *frame, int train, int car);
    // An Eng display's device's power (task scripting 08): its vehicle's
    // value named by its Power, else this one (published by TSRE's and
    // MaSzyna's loco scripts: the cab's low voltage, its battery or
    // converter, and its key).
    static constexpr const char *DefaultPower = "cabPower";
    // The power value `name` of a car (as engValues finds its values): 1 on
    // (a flag up, a number not 0, text not empty), 0 off, -1 a vehicle
    // without values (none published, not simulated), -2 one without that
    // value (both count as on).
    static int powerOf(const Sim::SimulationFrame *frame, int train, int car, const QString &name);
    static constexpr double ApproachDistance = 500.0;
    // A display's square the view's ray meets within `reach` (in the
    // direction's lengths: metres for a unit direction; task scripting 10,
    // the walking character looking at it): of the squares drawn in the last
    // whole frame (on placed objects and cars), in the view's space (the
    // world's around the camera's tile, as the queue places them); the
    // nearest, from either side. Its document null: none met.
    struct Looked {
        std::shared_ptr<DisplayDocument> document;
        float distance = 0.0f;
        DisplayFocus::Face face;
    };
    Looked lookedAt(const float *origin, const float *direction, float reach) const;
    // Where a ray meets the document's squares drawn in the last whole frame
    // (the nearest): its pixel (task scripting 13: the mouse on a route
    // display looked at).
    bool touchedAt(const std::shared_ptr<DisplayDocument> &document, const float *origin, const float *direction,
                   float &x, float &y) const;

private:
    RouteDisplays() = default;
    // A placed object's displays (`matrix` its own) or a car's (`matrix`
    // null, `train`, `car` and `standing` its, as pushCar has them).
    std::unique_ptr<ShapeDisplays> bind(ComplexShape &shape, unsigned int stateId, int tileX, int tileY,
                                        const float *matrix, int train, int car = -1, int standing = -1,
                                        const QVector<::ShapeDisplays::Display> *described = nullptr,
                                        const QString &objectId = QString());
    // A document and what it shows.
    struct Entry {
        std::shared_ptr<DisplayDocument> document;
        ::ShapeDisplays::Display::Input input = ::ShapeDisplays::Display::Input::None;
        Platform platform;
        int train = -1;
        // A Car display's car (task scripting 03), in its train or in a
        // standing train.
        int car = -1;
        int standing = -1;
        // An Eng display's power value's name (task scripting 08), whether
        // its power was seen, on, and since when (simulation seconds; on
        // when first seen: from a day before, its start long done).
        QString power;
        // A cab description's display's parameters (params.<key>).
        QMap<QString, QString> params;
        bool powerSeen = false;
        bool powerOn = true;
        double powerSince = 0.0;
    };
    QHash<QString, Entry> documents;
    // Each Eng display's power followed (every frame, seen or not).
    void followPower(Entry &entry, const Sim::SimulationFrame *frame, double seconds);
    // The frame counted (DisplayDocument::seen).
    unsigned int serial = 1;
    // The squares drawn (lookedAt): those of the last whole frame, those
    // gathered in this one; each placed in the view's space.
    struct Square {
        std::weak_ptr<DisplayDocument> document;
        QSize size;
        float matrix[16];
    };
    std::vector<Square> squaresDrawn, squaresGathered;
    void gatherSquares(ShapeDisplays &displays, ComplexShape &shape, unsigned int stateId, const float *transform);
    // The TDB's platform lines: their two ends (x, z), their track's
    // length and, once looked at, their track every few metres.
    struct Line {
        Platform platform;
        double ends[2][2] = {{0, 0}, {0, 0}};
        double length = 0.0;
        bool sampled = false;
        QVector<double> points;
        // As the track database has it (StationPlatforms, shared with the
        // walk areas, task humans 04).
        StationPlatforms::Platform source;
    };
    const TDB *linesOf = nullptr;
    int linesItems = -1;
    std::vector<Line> lines;
    void readLines(TDB &tdb);
    static void sample(TDB &tdb, Line &line);
};

// A placed object's or a car's displays, as it keeps them
// (RouteDisplays::push, pushCar): what they were bound for.
struct PlacedDisplays {
    PlacedDisplays();
    ~PlacedDisplays();
    std::unique_ptr<ShapeDisplays> displays;
    ComplexShape *shape = nullptr;
    unsigned int state = 0;
    int tile[2] = {0, 0};
    float matrix[16] = {};
    int train = -1;
    int car = -1;
    int standing = -1;
    // The state's overrides cleared, the squares retired: before the state
    // goes (a car's posed state released).
    void release();
};

}

#endif // UIROUTEDISPLAYS_H
