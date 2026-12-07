#pragma once
#include <QString>
#include <QStringList>
#include <memory>
#include <vector>

class TDB;

namespace Sim {

struct SimulationInput;

// A train's driver's timetable over its whole path (task explore 09: the
// Polish wewnętrzny rozkład jazdy, the track monitor's second mode, then
// the timetable displays): rows in the order the path passes them, top to
// bottom, made once from the input, the network and the track database's
// names (main thread). Speeds in m/s, times in seconds after the run's
// first midnight, distances in metres.
// The train as it runs from a Train row on: its locos (their names from
// the front, a name repeated in a row once with its count), mass (kg),
// length (m), top speed (m/s).
struct BookTrain {
    QStringList locos;
    double mass = 0.0;
    double length = 0.0;
    float topSpeed = 0.0f;
};

struct BookRow {
    enum Kind : unsigned char {
        // Where the path starts, when no station or marker is there.
        Start,
        // A station (the path passes a junction between the stop signals
        // around its platforms) or a stop (it does not), by its platforms'
        // station name.
        Station,
        Stop,
        // A named point: a platform or siding item pair at most
        // MarkerLength long (TSRE places 2 m), named as written.
        Marker,
        // Where the line speed changes, alone.
        Speed,
        // The train's details (`consist`): where its run starts, and after
        // a stop where its timetable cuts cars off (`$detach`). No km,
        // speed or times of its own.
        Train
    };
    Kind kind = Station;
    // Where: the route part and its route distance; the distance travelled
    // from the train's start to it.
    int part = 0;
    double at = 0.0;
    double fromStart = 0.0;
    // Its km: the milepost reading there (the route's units, km or miles),
    // else the distance from the start in those units (`kmFromPosts`
    // false).
    double km = 0.0;
    bool kmFromPosts = false;
    QString name;
    // The line speed in force from here on (the train's limits, the
    // route's where none), and whether it changes here.
    float speed = 0.0f;
    bool speedChanges = false;
    // The plan's stop here (-1 none: the train runs through) and its
    // booked times (-1 none); the time it passes (a passing time from the
    // timetable, else worked out: `estimated`).
    int stop = -1;
    int arrival = -1;
    int departure = -1;
    int passing = -1;
    bool estimated = false;
    // A station's platforms' length on the path (its span), a marker's.
    double length = 0.0;
    // A Train row's.
    BookTrain consist;
};

struct RouteBook {
    int train = -1;
    std::vector<BookRow> rows;
    bool metricRoute = true;
    // The header: the train's number (its fields', else its service),
    // name, origin and destination (its fields', else its first and last
    // stations). Its details are its Train rows'.
    QString number;
    QString name;
    QString origin;
    QString destination;
    bool valid() const { return train >= 0; }
};

// A pair of items at most this far apart is a marker (TSRE's editor places
// a new pair 1 m either side of its place, 2 m; and a little more).
constexpr double MarkerLength = 2.1;

// The book of input train `train`; empty (!valid()) for none.
RouteBook MakeRouteBook(const SimulationInput &in, int train, const TDB &tdb);

// The same, made once and kept while `in` and `tdb` are the run's (the
// track monitor's and the displays' one copy; main thread). Null for no
// such train.
std::shared_ptr<const RouteBook> SharedRouteBook(const SimulationInput &in, int train, const TDB &tdb);

// The route position (part, route distance) as the distance travelled from
// the train's start, as the book counts it.
double BookDistance(const SimulationInput &in, int train, int part, double at);

}
