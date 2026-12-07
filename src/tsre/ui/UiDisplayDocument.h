/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef UIDISPLAYDOCUMENT_H
#define UIDISPLAYDOCUMENT_H

#include <QDateTime>
#include <QElapsedTimer>
#include <QMap>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVariantHash>
#include <QVector>
#include <algorithm>
#include <memory>

#include <tsre/ui/UiViewSurfaces.h>
#include <tsre/shape/ShapeDisplays.h>
#include <tsre/trains/TrainFields.h>

class Renderer;

namespace Sim {
struct RouteBook;
struct TrackAhead;
}

struct UiDrawList;

namespace Ui {

class Display;
class DeviceStart;

// A message for a display's author (TSRE's Errors and Messages, World), each
// text once; GUI thread only.
void displayMessage(bool error, const QString &text, const QString &action = QString());

// A display's document drawn into a texture (task scripting 02), shared by
// the displays that show the same document with the same inputs at the same
// size (RouteDisplays). It binds the data model `display`: `time` and `date`
// (the clock's), `clock` (seconds after midnight), `hours`, `minutes`,
// `seconds`, `year`, `month` and `day` (numbers), `sun` (the sun's elevation,
// degrees), `station`, `platform`, and `departures` and `arrivals`, lists
// of rows (`time`, `id`: the train's timetable name, `platform`, `delay`:
// the minutes late, empty on time; the train's fields, TrainFields'
// `category` … `destination`, `origin` and `destination` its own where it
// has them, else its first and last stops' stations on the route (none
// where it comes onto the route or leaves it here); `extra`: the train's
// data by key, as `row.extra.kind`, a key it has not empty text); for a
// car's display `train`: its train's `id`, its fields (`origin` and
// `destination` its own, else its first and last stops' stations), its
// `state` (`waiting`, `standing` at a station, `held` elsewhere, `running`,
// `approaching` its next stop, `finished`; empty without a simulation),
// `at` (the station it stands at), `next` (the next stop it reaches),
// `previous` (the station it left last), `platform` (at's, else next's),
// `departs` (booked, from at, or from its first stop while waiting),
// `arrives` (booked, at next), `distance` (m to next, where known),
// `delay`, `stops` (its stops on the route: `station`, `platform`,
// `arrives`, `departs`, `passed`: left already; on an Eng display also
// `km`, `km_text`, `speed`, `speed_text` from its book) and `extra`; an Eng
// display's train has `book` (task explore 09: the driver's timetable of
// its whole path, Sim::RouteBook: its `rows`, `metric`, `at`, `current`;
// see DisplayDocument's ModelBook); for an Eng
// display (a cab's, task scripting 07) also `eng`: the values its vehicle's
// model publishes, by name (`eng.speed`: numbers, flags and text as the
// model gives them; a name it has not 0), each of its train's cars' too
// (`train.cars[1].eng.brakeCylinder`) and, on the driven cab's car,
// `cab`: its cab's controls' values by their labels as the cab's
// description names them (`cab.universal1`; direct access, fit for a display
// made for one vehicle). Every display also has `device` (task scripting
// 08): `on` (its power: an Eng display's vehicle's value, RouteDisplays;
// others always), `on_for` (seconds of simulation time since its power came
// on, 0 while off), `ready` (its start, DeviceStart, done: its app
// shown) and `time` (its own seconds since power on: on_for at the
// template's timescale, so an app's own timings after the start play at
// the start's pace). A display its cab's description gives (a MaSzyna
// pyscreen line) has `params`: its parameters by name, as text (a name it
// has not empty). TSRE's
// functions for its expressions: UiDocumentFunctions. GUI thread only. On
// each draw its document gets a `displayupdate` event (its Lua:
// `ondisplayupdate`), `time` the clock's seconds after midnight. Drawn
// before its pictures loaded (TexLib loads them in the background), it is
// drawn again soon.
class DisplayDocument {
public:
    // A car of a train (task scripting 03): its place from the train's
    // front (from 0), its number and tags, its kind (engine, carriage,
    // freight, tender), its file's name.
    struct Car {
        int index = 0;
        QString number, tags, kind, name;
        // Its values (an Eng display's train's cars, task maszyna 08: a
        // unit's other cars on the cab's screens), as `eng` has its own.
        QVariantHash eng;
        // Its body's length (m; 0 not known) and its doors (task maszyna
        // 08: a cab screen's train drawn from them), each from the car's end
        // that leads (the way its train runs): its middle's distance (m),
        // its width (m), its side as the driver sees it ("left", "right",
        // as the vehicle's doorsLeft and doorsRight). Its shape's doors
        // (its .sd's Door lines, else its door parts, a MaSzyna car's by
        // its .mmd), none made up; none until its shape is read.
        float length = 0.0f;
        struct Door {
            float position = 0.0f, width = 0.0f;
            QString side;
        };
        QVector<Door> doors;
        // Its top speed (m/s; 0 not known): its file's (an ENG's or WAG's
        // MaxVelocity, a MaSzyna car's .fiz Vmax).
        float maxSpeed = 0.0f;
        // It stands turned round in its consist (its front toward the
        // consist's rear; the consist's Flip).
        bool flipped = false;
    };
    // A stop of a train: its station, platform, booked arrival and
    // departure, whether the train has left it.
    struct Stop {
        QString station, platform, arrives, departs;
        bool passed = false;
        // From the train's book (an Eng display's, task explore 09): the
        // stop's km (the route's units; -1 not known) and the line speed
        // from it (m/s; -1 not known), with their texts.
        double km = -1.0;
        float speed = -1.0f;
        QString kmText, speedText;
    };
    // A train at a station or a platform: its time there (a list's: a
    // departure's, an arrival's; a platform's train its next), its booked
    // arrival and departure there (empty where it starts or ends), its
    // stops after this one (to its last on the route), its cars (a
    // platform's next two trains only).
    struct Row {
        QString time, id, platform, delay, arrives, departs;
        TrainFields fields;
        QMap<QString, QString> extra;
        QVector<Stop> stops;
        QVector<Car> cars;
    };
    struct Train {
        QString id, state, at, next, previous, platform, departs, arrives, distance, delay;
        // It runs toward its last car (cars stay listed from its consist's
        // front: an odd number of reversals, a driver at its rear cab).
        bool reversed = false;
        TrainFields fields;
        QVector<Stop> stops;
        QMap<QString, QString> extra;
        QVector<Car> cars;
        // A driven train's track ahead (task explore 07), null for another.
        std::shared_ptr<const Sim::TrackAhead> ahead;
        // Its driver's timetable (task explore 09; an Eng display's train,
        // null for others) and its front's place along it (m from its
        // start; -1 not known).
        std::shared_ptr<const Sim::RouteBook> book;
        double bookAt = -1.0;
    };
    // What a display shows besides the clock: a station's departures and
    // arrivals, a platform's trains in the order they come (task scripting
    // 03: each once).
    struct Data {
        QString station, platform;
        QVector<Row> departures, arrivals, trains;
        Train train;
        // The car the display is on (Car, Eng).
        Car car;
        // Its vehicle's values (Eng): bool, double or QString by name; its
        // cab's controls' values by label (the driven cab's car).
        QVariantHash eng, cab;
        // Its device's power (task scripting 08): on, and since when
        // (seconds of simulation time); on a day by default (a display
        // without a power value: its start long done).
        struct Device {
            bool on = true;
            double onFor = 86400.0;
        };
        Device device;
        // A cab description's display's parameters (task scripting 07: a
        // MaSzyna pyscreen line's), the document's params.<key>.
        QMap<QString, QString> params;
        // The sun's elevation in degrees, negative below the horizon (a
        // day's sun by default).
        double sun = 45.0;
    };

    // The document's file, its size in pixels, the seconds between its
    // redraws (0: once) and what it takes besides the clock (the trains for Platform,
    // the departures and arrivals for Station, the train for Train, Car and
    // Eng, the car for Car and Eng, its vehicle's values for Eng).
    DisplayDocument(const QString &path, QSize size, float refreshSeconds, ::ShapeDisplays::Display::Input input);
    // The texture stays: release() it with its renderer first.
    ~DisplayDocument();
    DisplayDocument(const DisplayDocument &) = delete;
    DisplayDocument &operator=(const DisplayDocument &) = delete;

    ::ShapeDisplays::Display::Input input() const { return takes; }
    // It did not load (RmlUi, the file): never drawn.
    bool failed() const { return broken; }
    // The surface its body declares, surface="paper" or "glass" (task
    // maszyna 08: a paper timetable book bound by a .mmd's pyscreen line,
    // which binds screens as glass), else `fallback`; known once it has
    // loaded. An .sd's own Surface comes first (shownSurface).
    ::ShapeDisplays::Display::Surface surface(::ShapeDisplays::Display::Surface fallback) const {
        return ownSurface == 1 ? ::ShapeDisplays::Display::Surface::Paper
               : ownSurface == 0 ? ::ShapeDisplays::Display::Surface::Glass : fallback;
    }
    // A display's surface (the user, 2026-11-29: the .sd's author knows the
    // part): its .sd's Surface where it states one, else what the document
    // declares, else `fallback` (a replaced texture: its display's default,
    // the part's own material for an .sd's, glass for a .mmd's screen; a
    // square: glass).
    ::ShapeDisplays::Display::Surface shownSurface(const ::ShapeDisplays::Display &display,
                                                   ::ShapeDisplays::Display::Surface fallback) const {
        return display.surfaceStated ? display.surface : surface(fallback);
    }
    // To be drawn: never yet, its refresh time passed (wall time, the same
    // at any simulation speed), or its pictures were not all there; its
    // power changed since its last draw (powered), or its device is
    // starting (at least every StartRefresh); not while it stays off.
    bool due() const;
    // Its device's power now (RouteDisplays, each frame, for an Eng display).
    void powered(bool on) { poweredNow = on; }
    // Its texture's rows bottom first (a texture an .e3d model takes, its v
    // up; set before its first draw).
    void setBottomRowFirst(bool bottomFirst) { bottomRows = bottomFirst; }
    // While its device starts it is drawn at least this often (ms).
    static constexpr qint64 StartRefresh = 250;
    // How long it is overdue (ms; 0 when not due); one never drawn longest.
    qint64 waiting() const;
    // Its next draw loads it (its file read and laid out: the costly one).
    bool unloaded() const { return !broken && !display; }
    // Its last draw left out pictures not yet loaded.
    bool waitsForPictures() const { return picturesPending; }
    // A touch from its display (task scripting 07), at a point in its
    // document's pixels: the mouse moved, the button pressed or released (a
    // touch: the left button), the wheel turned (`wheel` steps, down
    // positive, as RmlUi has them), or the mouse gone from it; given to its
    // context as RmlUi's mouse input, its Lua run under the UI's deadline;
    // drawn again first (due). False when it is not loaded yet (never drawn)
    // or failed.
    enum class Touch { Move, Press, Release, Wheel, Leave };
    bool touch(Touch kind, float x, float y, float wheel = 0.0f);
    // A key on its display's frame (task scripting 07): a cab control named
    // `<display>.<key>` pressed or released; its document gets a `cabkey`
    // event (its Lua: `oncabkey`), `key` its name, `pressed` true or false;
    // drawn again first. False when it is not loaded yet or failed.
    bool key(const QString &name, bool pressed);
    // A key of the keyboard while its display is looked at (task scripting
    // 10, the user's: the display looked at gets the keys): to its context
    // as RmlUi's key input, its document focused (so its `onkeydown` gets
    // it) unless something in it has the focus; text typed to a focused
    // text field; drawn again first. Whether the document took it: its
    // handler stopped it, or a text field has the focus. False when it is
    // not loaded yet or failed.
    bool keyboard(bool pressed, int key, Qt::KeyboardModifiers modifiers, const QString &text);
    // Loaded on the first draw (its data model filled first), then its data
    // set to `now` and `data` and drawn into its texture.
    void draw(Renderer &renderer, const QDateTime &now, const Data &data);
    // 0 until drawn.
    unsigned int texture() const;
    // Its document rendered again into its draw list, as its last draw left
    // it (tools: display-render's QRhi pictures); null before it loads.
    UiDrawList *drawList();
    // Its device's start (task scripting 08); null until it loads.
    const DeviceStart *deviceStart() const { return start.get(); }
    // The texture freed by the renderer that made it; the document stays
    // loaded and is due at once (drawn again when seen).
    void release(Renderer &renderer);

    // The frame it was last seen in (RouteDisplays: drawn while seen) and
    // its nearest display then (m from the camera).
    unsigned int seen = 0;
    float distance = 0.0f;
    // Seen in `frame` by a display `metres` from the camera; the cameras its
    // pictures show (view:<name>) shown in that frame (task scripting 11).
    void see(unsigned int frame, float metres) {
        distance = seen == frame ? std::min(distance, metres) : metres;
        seen = frame;
        sighted.start();
        if (!views.isEmpty())
            showViews(frame);
    }
    // Whose cameras its view:<name> pictures show (task scripting 11): a
    // car's (its train's), the cameras found by ViewSurfaces::find.
    void setViewOwner(const ViewSurface::Owner &owner) { viewOwner = owner; }
    // The registry they are found in (ViewSurfaces::instance() by default;
    // the Shape Viewer's own).
    void setViewSurfaces(ViewSurfaces *surfaces) { viewRegistry = surfaces; }
    // Not seen for `ms` or longer (wall time); false before it is seen.
    bool unseenFor(qint64 ms) const { return sighted.isValid() && sighted.elapsed() >= ms; }

private:
    struct Model;
    // Its data model's values as a Lua table (the review of task maszyna
    // 08: no hidden elements for its Lua), kept in the registry; set as the
    // global `display` before its Lua runs (its update, touches, keys: all
    // documents share one Lua state).
    void storeLuaData();
    void useLuaData() const;
    int luaData = -2; // LUA_NOREF
    void showViews(unsigned int frame);
    // A camera it shows has a picture newer than its last draw.
    bool viewsChanged() const;
    ViewSurface::Owner viewOwner;
    ViewSurfaces *viewRegistry = nullptr;
    ViewSurfaces &viewSurfaces() const { return viewRegistry != nullptr ? *viewRegistry : ViewSurfaces::instance(); }
    // The cameras its pictures show, and their pictures' versions at its
    // last draw.
    QStringList views;
    std::vector<quint64> viewVersions;
    QString file;
    QSize pixels;
    float seconds = 0.0f;
    ::ShapeDisplays::Display::Input takes = ::ShapeDisplays::Display::Input::None;
    bool broken = false;
    // Its body's surface: -1 none declared, 0 glass, 1 paper.
    int ownSurface = -1;
    bool drawn = false;
    bool picturesPending = false;
    // Touched since its last draw.
    bool touched = false;
    // Its power now, and as last drawn (on, its start done).
    bool poweredNow = true;
    bool bottomRows = false;
    bool drawnOn = true;
    bool drawnReady = true;
    QElapsedTimer last;
    // Since it was last seen.
    QElapsedTimer sighted;
    std::unique_ptr<Display> display;
    std::unique_ptr<Model> model;
    std::unique_ptr<DeviceStart> start;
    void fill(const QDateTime &now, const Data &data);
};

}

#endif // UIDISPLAYDOCUMENT_H
