#pragma once
#include <QMap>
#include <QString>
#include <QStringList>
#include <memory>
#include <vector>
#include <tsre/sim/OutsideAir.h>
#include <tsre/sim/TrackGeometry.h>
#include <tsre/sim/TrackNetwork.h>
#include <tsre/sim/TrainRoute.h>
#include <tsre/trains/OrTimetable.h>
#include <tsre/trains/VehicleDefinition.h>

class Activity;
class Eng;
class TDB;
class Path;

namespace Sim {

// A car the activity's wagon lists cannot name (an AI train's).
constexpr unsigned int NoCar = 0xFFFFFFFFu;

// A car or engine of a train: its file as read and how it is drawn.
struct Vehicle {
    Vehicle() = default;
    // A vehicle `length` metres long of that kind (as Eng's wagonTypeId), as
    // tests make them: with a definition of its own.
    Vehicle(float length, bool flip, int type);
    // Its file as read (task driving 01): shared with the editor's cars,
    // read by the simulation thread, never changed; never null.
    std::shared_ptr<const VehicleDefinition> definition = VehicleDefinition::empty();
    bool flip = false;
    // Its file as its consist names it, under the game root
    // (TRAINS/TRAINSET/<folder>/<name>; a file outside the game root: its
    // whole path): a view finds the Eng that draws it in its own EngLib by
    // it (task server 04: EngLib's numbers are its process's own). Empty
    // for one not found (and the tests' vehicles). The core does not read
    // it.
    QString file;
    // Its id, unique in the run and kept through every split and join (task
    // characters 04, the user's 2026-12-01): its consist's number × 65536 +
    // its UiD in the consist, as the activity's wagon lists name cars (Open
    // Rails' car id): the player's train consist 0, a loose consist its
    // object's id (from 32768), another train its number in the run + 1
    // (CarId; UniqueCarIds gives a repeated one another). NoCar: none (the
    // tests' vehicles).
    unsigned int id = NoCar;
    // Its number as passengers see it and its tags (task scripting 03): its
    // consist's UiD, else a timetable's #tsre.cars; the tags words
    // separated by spaces. They travel with the car.
    QString number;
    QString tags;
    // Its consist's TSRE extension (task driving 10): the lines of its
    // coupling to the next vehicle (Lines bits; -1 its ends' own), and its
    // control cut out (no unit works it; it starts powered off).
    int lines = -1;
    bool controlOff = false;

    // From its definition: its length with its coupler (as the editor lines
    // cars up), its kind (1 carriage, 2 freight, 3 tender, 4 to 6 engines),
    // whether it carries passengers (a carriage, or a power car with a
    // passenger capacity: an EMU's).
    float length() const { return definition->length(); }
    int type() const { return definition->wagonTypeId; }
    bool passengerCapacity() const { return definition->passengerCapacity; }
    // Its share of its train's performance (task 03), summed again when a
    // train's cars change (task 07): its mass (kg; 0 not known), an
    // engine's force (N), power (W) and top speed (m/s; 0 none), its Davis
    // coefficients (the third as any vehicle but the leading one, and as the
    // leading one; 0 without a known mass).
    double mass() const { return definition->massKg; }
    double force() const { return type() >= 4 ? definition->forceN : 0.0; }
    double power() const { return type() >= 4 ? definition->powerW : 0.0; }
    float maxSpeed() const { return type() >= 4 ? float(definition->maxSpeedMps) : 0.0f; }
    double davis(int k) const { return definition->massKg > 0.0 ? definition->resistance[k] : 0.0; }
    double davisLeading() const { return definition->massKg > 0.0 ? definition->resistanceLeading : 0.0; }
};

// How a train is driven by the AI (task simulation 03): Simple, task 01's constant
// acceleration and braking; Physics, as Open Rails' AI drives with its
// force and mass.
enum class Driving { Simple, Physics };

// What the physics driving reads of a train: its mass (kg), its engines'
// force (N) and power (W), its resistance as Davis coefficients summed
// over its vehicles (N, N/(m/s), N/(m/s)²).
struct Performance {
    double mass = 0.0;
    double force = 0.0;
    double power = 0.0;
    double davisA = 0.0;
    double davisB = 0.0;
    double davisC = 0.0;
};

// A station stop on a train's route.
struct StopPlan {
    int part = 0;
    // Route distance where the train's front stands: centred on the
    // platform, as Open Rails stops trains; and the platform's far and near
    // ends.
    double front = 0.0;
    double platformEnd = 0.0;
    double platformStart = 0.0;
    // Booked times, seconds after midnight; -1 for a stop without them.
    int arrival = -1;
    int departure = -1;
    // The least time standing: Open Rails' boarding time, seconds.
    int boarding = 20;
    // The efficiency on the run to this stop.
    float efficiency = 1.0f;
    QString platform;
    // The platform's track item the stop refers to (an activity's
    // PlatformStartID; a timetable's: the item its path leaves it at; task
    // shapes 12: the side its doors open on), -1 for none. Open Rails'
    // timetable trains open no doors; ours do.
    int platformItem = -1;
    // Its row in the train's timetable.
    int entry = -1;
    // The platform's exit signal held until shortly before it departs, as
    // Open Rails' activities hold it; an Open Rails timetable's stop only
    // with `$hold` (task 08).
    bool holdsExit = true;
    // Its exit signal (task 08): the first stop signal beyond the platform
    // on the platform's track node, within ExitSignalReach or with a
    // junction in its block (Open Rails' activities); at any distance (its
    // timetable mode); or wherever it is (`$forcehold`, `$forcewait`).
    enum class Exit : unsigned char { Activity, Timetable, First };
    Exit exit = Exit::Activity;
    // It leaves only once its exit signal, the next ahead, shows more than
    // STOP (Open Rails' timetable trains; not with `$nowaitsignal`).
    bool waitsForSignal = false;
    // How far short of its exit signal its front stops, m (`$closeupsignal`:
    // Open Rails' 7 m); negative: the station clearing.
    double signalClearing = -1.0;
    // The platform's end just short of its exit signal
    // (`$extendplatformtosignal`): the stop centred on that.
    bool extendToSignal = false;
    // Task 08, phase 8 (Open Rails' timetable stops): it may leave once it
    // has stood its boarding time, before its booked departure (`*`, a
    // request stop `x` without a time); a request stop (`x`) it stops at
    // only when someone gets on or off (`needed`, drawn as Open Rails
    // draws it from `$req /pu /pd`), else it passes, giving it up within
    // RequestSight of it as Open Rails' AI does; `$endstop` read (Open
    // Rails' AI and autopilot trains run on past it: only a player driving
    // is told the train terminates, kept for the player's driving); its
    // front where it stands kept there even past the exit signal
    // (`$keepclear /rear /force`).
    bool departsEarly = false;
    bool request = false;
    bool needed = true;
    // Task 11: a request stop someone gets on at (Open Rails' pickupSet,
    // TRAIN_HAS_REQUEST_STOP).
    bool pickUp = false;
    bool endStop = false;
    bool forcePosition = false;
    // What its place was made from (MakeInput): at the platform's end
    // where its route goes no further (`$terminal`), the platform's end
    // short of a signal inside it (`$restrictplatformtosignal`), so much of
    // the platform kept clear ahead of it or behind it (`$keepclear /front
    // /rear`, m, -1 none).
    bool terminal = false;
    bool restrictToSignal = false;
    double keepClearFront = -1.0;
    double keepClearRear = -1.0;
    // Its people (task humans 06, FillPassengers): waiting for this train
    // (the platform's passengers waiting; none at its last stop or for a
    // train without passenger doors) and getting off it; the platform's
    // key (its lower track item, either end giving it), where those left
    // behind wait for the next train.
    int passengers = 0;
    int alighting = 0;
    int platformKey = -1;
    // Task 08, phase 9 (`$connect`, Open Rails' TTTrain.ProcessConnections):
    // the trains it connects with here, each by its own stop at this
    // station (its index in that train's stops). It leaves no earlier than
    // `hold` seconds after such a train arrived there (when it was itself
    // on the track by then); while one runs towards this station, it
    // waits: with `maxDelay` (s, -1 none) only while that train is no later
    // than that, or expected before it leaves.
    struct Connection {
        int train = -1;
        int stop = -1;
        int maxDelay = -1;
        int hold = 0;
    };
    std::vector<Connection> connections;
};

// Where a train's route joins another's again after running apart (task
// 08, `$follow`): the track section (of the network) entered at route
// distance `at` on its route part `part`, and where the other train leaves
// it, on that train's part `otherPart`.
struct FollowPlan {
    int train = -1;
    int section = -1;
    int part = 0;
    double at = 0.0;
    int otherPart = 0;
    double otherLeave = 0.0;
    // Task 08, phase 8 (Open Rails' TTTrain.CheckWaitCondition): it waits
    // only while the other train is less late than `maxDelay` plus its own
    // delay (s, -1 always; `/maxdelay`), only while it is itself `ownDelay`
    // later than the other (s, -1 always; `/owndelay`), and also while the
    // other has not started or runs an earlier part of its route
    // (`/notstarted`; without it the wait is given up then).
    int maxDelay = -1;
    int ownDelay = -1;
    bool notStarted = false;
};

// A speed limit along a route part (route distances), m/s.
struct SpeedLimit {
    double from = 0.0;
    double to = 0.0;
    float speed = 0.0f;
};

// A passing path beside a train's route (Open Rails' path-based rule, task
// 02): on route part `part` the main route leaves it at route distance
// `from` and rejoins it at `to` (its junctions); `track` is the passing
// path between those junctions (route distances from 0).
struct PassingPlan {
    int part = 0;
    double from = 0.0;
    double to = 0.0;
    RouteTrack track;
};

// A waiting point on a train's route, with its value (WaitingPoint).
struct WaitPlan {
    int part = 0;
    double front = 0.0;
    int value = 0;
    // The autopilot's cut there (task 07, part B): the cars kept, counted
    // from the front in the direction of travel (or from the rear); -1
    // none.
    int keep = -1;
    bool keepFront = true;
};

// What a train does in the simulation, made from the activity.
struct TrainPlan {
    int id = 0;
    bool player = false;
    // The editor's train: the player's, or an AI service and its start time
    // and its place in the activity's traffic (Activity::aiTrainService).
    QString service;
    int serviceTime = -1;
    int traffic = -1;
    // An Open Rails timetable's train: named by its column alone (names are
    // unique there; an activity's AI services repeat, their times with them).
    bool timetableTrain = false;
    // TSRE's fields of the train (category, number, …) and the user's data
    // for displays and scripts, by key (a timetable's #tsre.<field> and
    // #tsre.extra.<key> rows; none for an activity's).
    TrainFields fields;
    QMap<QString, QString> extra;
    // The consist file, for drawing the vehicles.
    QString consist;
    std::vector<Vehicle> vehicles;
    float length = 0.0f;
    // Before efficiency, m/s.
    float maxSpeed = 0.0f;
    // After the last stop, and for a train without stops.
    float efficiency = 1.0f;
    // Open Rails' AI targets (m/s²): passenger trains 1.0 (an EMU 1.5) and
    // braking 1.0, 1.5 above 40 m/s, 2.5 above 55 m/s (an EMU 2.0); freight
    // 0.5 both ways.
    float acceleration = 1.0f;
    float deceleration = 1.0f;
    // Factors on those (an Open Rails timetable's `$acc`, `$dec`).
    float accelerationFactor = 1.0f;
    float decelerationFactor = 1.0f;
    // Open Rails' AI efficiency in driving (Physics): the service's, the
    // player's train 0.9.
    float drivingEfficiency = 1.0f;
    // No freight wagon in it (Open Rails): passenger speed limits apply,
    // else freight ones.
    bool passenger = false;
    Driving driving = Driving::Simple;
    Performance performance;
    // Seconds after midnight (more for the next day).
    int startTime = 0;
    // Its service's StartingSpeed (m/s; task driving 02): it is put on its
    // track moving, unless at its first station (Open Rails' InitialSpeed).
    float startSpeed = 0.0f;
    // Open Rails timetables (task 08): put on its track at this time,
    // standing until its start holding only the track it stands on
    // (`$create`), -1 at its start; or when the run of the train it is
    // formed of ends (`$triggers`), -1 none. It stays standing at its
    // path's end (`#dispose $static`).
    int createTime = -1;
    int formedBy = -1;
    bool staysAtEnd = false;
    // Task 08, phase 8: formed of that train's vehicles where its run
    // ended, turned where it starts the other way (`$forms`, not
    // `$triggers`' own consist); put on its track ahead of that train,
    // 2.5 m beyond its front where its route runs on that train's way,
    // after that train is (`$create /ahead`); started only once that train
    // activates it (`$activated`; `activation` the activating train's
    // `$activate`: when it starts, arrives at or leaves its stop
    // `activationStop`, or its run ends), -1 none.
    bool formedOfVehicles = false;
    int createAhead = -1;
    // Task 08, phase 9: Open Rails' timetable shunting (TTTrain). `$detach`:
    // cars cut off at its path's end (`#dispose`, before it forms or goes
    // static; Open Rails runs those last to first), on arriving at a stop,
    // or as it starts (`#note`); a portion chosen by Open Rails' rules on
    // its cars from the front (power: engines and tenders; a unit: a car),
    // standing there (`/static`) or forming train `forms` (`/forms`).
    struct Detach {
        enum class Where : unsigned char { End, Stop, Start };
        enum class Portion : unsigned char { Power, LeadingPower, AllLeadingPower, TrailingPower, AllTrailingPower,
                                             NonPower, Units };
        Where where = Where::End;
        int stop = -1;
        Portion portion = Portion::Power;
        // `/units=n`: n cars from the front, -n from the rear.
        int units = 0;
        int forms = -1;
    };
    std::vector<Detach> detaches;
    // Placed with the cars that train cuts off (`$detach /forms` naming
    // it), -1 none: not by its own start.
    int detachedFrom = -1;
    // `$attach` (`#dispose`): at its path's end it couples to that train,
    // standing there (put on its track and not started), and is gone; that
    // train starts only once all attaching to it have (`attachesAwaited`).
    int attachTo = -1;
    int attachesAwaited = 0;
    // `$pickup` (`#dispose`, before its path's end): it takes that train's
    // cars (one standing at its path's end, `$static`), or with `/static`
    // the first standing cars it meets on its last part, and goes on.
    int pickup = -1;
    bool pickupStatic = false;
    // `$transfer` (`#dispose`): at its path's end, coupled to that train
    // (`transferTo`; -1 with `/static`: the first standing cars or train
    // left static it meets on its last part), it gives (`/give`; `/keep`:
    // all but the portion) or takes (`/take`; `/leave`: all but the portion)
    // a portion of the giving train's units, chosen as `$detach`'s from the
    // end coupled (`/onepower`, `/allpower`, `/nonpower`, `/units`); its run
    // ends there. That train, standing in the section its path ends in,
    // starts only once it has (Open Rails' NeedTrainTransfer).
    struct Transfer {
        enum class Kind : unsigned char { Give, Take, Keep, Leave };
        Kind kind = Kind::Give;
        Detach::Portion portion = Detach::Portion::NonPower;
        int units = 0;
    };
    bool transfers = false;
    Transfer transfer;
    int transferTo = -1;
    enum class Activation : unsigned char { Start, Arrival, Departure, End };
    int activatedBy = -1;
    Activation activation = Activation::Start;
    int activationStop = -1;
    // Its top speed while on time (`$cruise`, m/s, -1 none), up to `$max`
    // (its maxSpeed) once it is later than `cruiseMaxDelay` (s, -1 never;
    // `$maxdelay`).
    float cruiseSpeed = -1.0f;
    int cruiseMaxDelay = -1;
    // Where it waits for other trains to pass (`$follow`), in its route's
    // order.
    std::vector<FollowPlan> follows;
    TrainRoute route;
    // Route distance of the front at the start, on the first part.
    double startFront = 0.0;
    std::vector<StopPlan> stops;
    // An Open Rails timetable's passing times (`P` cells, task explore 09):
    // the station row's key (lower case) and when; no stop, for the
    // driver's timetable alone (not in the digest: the run does not use
    // them).
    struct Pass {
        QString station;
        int time = -1;
    };
    std::vector<Pass> passes;
    std::vector<WaitPlan> waits;
    // Each route part's way through the track network.
    std::vector<Projection> projection;
    // An Open Rails timetable's train (task 08, phase 9): on each part but
    // the last, the route distance its front stands at to reverse, short of
    // the path's reversal point (where its way back leaves the way it came:
    // TimetableReversals); -1 or none: the part's end.
    std::vector<double> reversalAt;
    // Phase 9: a timetable's train that attaches or picks up has its last
    // part go on to the end of the track section its path ends in (Open
    // Rails' route holds whole sections), to reach the train it couples to
    // there; its run ends here, its path's end, when none is (-1: the part's
    // end).
    double endAt = -1.0;
    // Each route part's speed limits from speed posts facing it (for its
    // kind of train) and the activity's speed zones, in order, apart.
    std::vector<std::vector<SpeedLimit>> limits;
    // Its path's passing paths, in the order passed.
    std::vector<PassingPlan> passing;
    // The autopilot's work (task 07, part B): on each part, the route
    // distance from which its moves are the work's (they may pass a stop
    // signal into an occupied block, as with permission), -1 none; and to
    // which (where it comes back to its path), -1 the part's end.
    std::vector<double> workFrom;
    std::vector<double> workTo;
    // Task 10: where its moves are shunting moves (the signal scripts'
    // SHUNTING_PATH()): route distances on its parts, `to` -1 the part's
    // end. Made from its commands (ShuntingRanges) and the autopilot's work.
    struct ShuntRange {
        int part = 0;
        double from = 0.0;
        double to = -1.0;
    };
    std::vector<ShuntRange> shunting;
};

// Open Rails' choices (TTTrain.GetUnitsToDetach) on cars listed from one end
// (the front): how many a `$detach` or `$transfer` portion takes, at that
// end or the other. Power is an engine or a tender; a unit a car; `units`
// from that end, -n from the other. (SimulationCore.cpp; the driver's
// timetable reads it too.)
size_t UnitsOf(const std::vector<Vehicle> &cars, TrainPlan::Detach::Portion portion, int units, bool &atFront);

// Task 10: a train's shunting ranges from its commands. An Open Rails
// timetable's: from its last stop on when its run ends coupling (`$attach`,
// `$pickup`, `$transfer`), up to its first stop when it is formed of cars
// cut off (`$detach /forms`); an activity's AI train's: on a part with an
// extended AI shunting waiting point (60001, 60002, 4NNSS, 5NNSS), from its
// last stop before the point there (else the part's start) on.
void ShuntingRanges(TrainPlan &plan);

// A consist of the activity standing on the track (a loose consist): the
// track it covers, from its first vehicle's end to its last's; a standing
// train of the core (task 07).
struct StaticConsist {
    QString name;
    // Its place among the activity's objects.
    int object = -1;
    float length = 0.0f;
    std::vector<RouteInterval> track;
    // Its vehicles in the consist's order (their ids, Vehicle::id).
    std::vector<Vehicle> vehicles;
};

// A place on a vector node of the track.
struct TrackPlace {
    int node = -1;
    float distance = 0.0f;
};

// An activity event (task simulation 06), as the core checks it: Open
// Rails' rules (Activity.cs).
struct EventPlan {
    enum Kind {
        Time, Location, AllStops, AssembleTrain, AssembleTrainAtLocation, DropOffWagonsAtLocation,
        PickUpWagons, PickUpPassengers, ReachSpeed, Other
    };
    // The activity's id for it, its place in the activity's list, its name.
    int id = 0;
    int index = -1;
    QString name;
    Kind kind = Other;
    // Its activation level as the file has it (looked at while above 0).
    int activation = 0;
    bool reversible = false;
    // It shows a message; ORTSContinue: the seconds its message stays while
    // the game runs (no other event checked meanwhile), below 0 none.
    bool message = false;
    int autoContinue = -1;
    // Time: seconds after the activity's start.
    int time = 0;
    // Location: the places on the track within 2.5 m of its point, the
    // radius (m), and whether the train must stand there.
    std::vector<TrackPlace> places;
    float radius = 0.0f;
    bool onStop = false;
    // Without places: how far its point is from the nearest track (m; -1
    // more than 50 m). When the path of the train it looks at does not pass
    // its places: how far the point is from that path's track (m; -1 more
    // than 30 m), as on the other track of a double line.
    float offTrack = -1.0f;
    float offPath = -1.0f;
    // Location: the train looked at, an AI train of the input, until it
    // starts the player's train (Open Rails); -1 the player's. A triggering
    // train named but not in the activity (the player's train is looked at,
    // as Open Rails does).
    int trigger = -1;
    QString triggerMissing;
    // ReachSpeed: m/s.
    float speed = 0.0f;
    // Wagon events: the listed cars (Vehicle::id), and the siding: a node
    // and the stretch of it between its two items. Without a siding the
    // place always matches (Open Rails).
    std::vector<unsigned int> cars;
    bool siding = false;
    int sidingNode = -1;
    float sidingFrom = 0.0f;
    float sidingTo = 0.0f;
    // Outcomes, as Open Rails acts on them: the events (by place in the
    // input's list) activated, restored to their level in the file, their
    // level decreased and increased; the activity ending; an AI train of
    // the input waiting at a waiting point of value `restartWait` waiting
    // `restartDelay` seconds from now instead.
    std::vector<int> activate;
    std::vector<int> restore;
    std::vector<int> decrease;
    std::vector<int> increase;
    bool success = false;
    bool failure = false;
    int restartTrain = -1;
    int restartWait = 0;
    int restartDelay = 0;
};

// Everything a simulation reads, copied from the editor's data when it
// starts; immutable after.
struct SimulationInput {
    // AI trains wait at station stops for their people to board (task
    // humans 06; the setting core.simulation.boardingHolds): off, Open
    // Rails' stop times (people still counted).
    bool boardingHolds = true;
    // The run's step, seconds, at most SimulationCore::MaxStep: the pre-run's
    // and a run's faster than real time. A driven train's 0.01 s and real
    // time's are the core's (SimulationCore::chooseStep), not set here.
    double step = 0.1;
    // The train driven from the start (Drive beside Play), -1 none.
    int driven = -1;
    // The route's line voltage (TRK MaxLineVoltage), V.
    double lineVoltage = 0.0;
    // The route's milepost units are kilometres, else miles (task explore
    // 07: the track monitor's distances and posts).
    bool metricRoute = true;
    // How far from the nearest track a character may walk (task characters
    // 04: the TRK's TsreCharacterReach, else 100 m), m.
    float characterReach = 100.0f;
    // The outside air (task driving 06): its temperature over the run; its
    // date the run's first day.
    OutsideAir air;
    // TSRE's loco scripts (appdata/<version>/scripts/loco); empty: driven
    // locos get the C++ stand-in.
    QString locoScripts;
    QString activity;
    // Seconds after midnight.
    int startTime = 0;
    float routeSpeedLimit = 44.4444f;
    // The speed in the activity's restricted speed zones (the route's
    // TempRestrictedSpeed; Open Rails takes 25 km/h without one).
    float restrictedSpeed = 25.0f / 3.6f;
    // Departures from stations rounded up to this many seconds, the train
    // waiting for its rounded departure (a timetable's calculation, task
    // 04); 0 none.
    int departureStep = 0;
    unsigned int runId = 0;
    std::shared_ptr<const TrackGeometry> geometry;
    std::shared_ptr<const TrackNetwork> network;
    std::vector<TrainPlan> trains;
    std::vector<StaticConsist> staticConsists;
    // The activity's events, in its order (task 06), and where the player's
    // train stops at its stop-here events: nowhere (decided 2026-10-21: in
    // the local content they mostly catch a player's mistakes), along the
    // platforms of its station stops only (the stop moved there), or
    // everywhere.
    std::vector<EventPlan> events;
    // The activity's restricted speed zones: their two ends on the track.
    struct Zone {
        int node[2] = {-1, -1};
        float distance[2] = {0.0f, 0.0f};
    };
    std::vector<Zone> zones;
    // The player's work orders (task 07, part B): each wagon event's as the
    // autopilot plans it; not planned: why, and whether impractical (the
    // user, 2026-10-21: skipped, the run's log warning of it).
    struct WorkOrder {
        int event = -1;
        bool planned = false;
        bool impractical = false;
        // Active at some point of the event chain as the planner follows it.
        bool active = true;
        QString why;
    };
    std::vector<WorkOrder> workOrders;
    enum class EventStops { None, Platforms, All };
    EventStops eventStops = EventStops::None;
    // Trains not made, and why.
    QStringList warnings;

    // Bytes held: the trains' plans, and the geometry's when asked.
    size_t memory(bool withGeometry = true) const;

    // What a session and a view must agree on (task server 04, SHA-256):
    // the trains, their vehicles (by file and flip), routes, stops, waits
    // and limits, their times, the events, the standing consists, the work
    // orders and the people, the outside air, the run's options. Numbers to
    // a thousandth (two builds may differ in the last bits); never EngLib's
    // numbers, pointers, paths on this machine, translated texts or the
    // run's id: the same files on another machine give the same digest. A
    // view elsewhere refuses a run whose input it makes with another (task
    // server 05).
    QByteArray digest() const;
    // What it hashes, as text (TSRE_SIM_INPUT_DUMP: two inputs whose
    // digests differ compared line by line).
    QString digestText() const;
    QByteArray digestOf(QString *text) const;
    // Each train's part of it (task server 05), in the trains' order: a
    // view whose digest differs names the trains that differ.
    std::vector<QByteArray> trainDigests() const;
};

// Open Rails' AI rates (m/s²): passenger trains 1.0, braking 1.5 above
// 40 m/s and 2.5 above 55 m/s of `topSpeed` (its top speed × its service's
// efficiency within the route's limit, Open Rails' TrainMaxSpeedMpS; its
// maxSpeed when negative); freight 0.5 both.
void SetRates(TrainPlan &train, float topSpeed = -1.0f);
// The same for a train's vehicles (task 07: again when they change): no
// freight wagon makes a passenger train; its acceleration and deceleration.
struct Rates {
    bool passenger = false;
    float acceleration = 1.0f;
    float deceleration = 1.0f;
};
Rates RatesOf(const std::vector<Vehicle> &vehicles, float topSpeed);
// A train's performance from its vehicles (task 03): their masses, the
// engines' force and power, their resistance, the first vehicle's air drag
// as the leading one's; and whether it is driven with it (every vehicle's
// mass known, force or power).
Performance PerformanceOf(const std::vector<Vehicle> &vehicles);
Driving DrivingOf(const std::vector<Vehicle> &vehicles);

// A vehicle's file as frames name it (Vehicle::file) from its Eng's path,
// and the path on this machine of a file so named.
QString VehicleFileOf(const QString &path);
QString VehicleFilePath(const QString &file);
// The Eng that draws a vehicle of that file in the editor's EngLib
// (Game::currentEngLib; task server 04): one read well, else one a consist
// has that was not (as the consist draws it), else read now (a run made in
// another process); its number there in `id`; null for none.
Eng *EngOfFile(const QString &file, int *id = nullptr);

// A car's id: its consist's number and its UiD (Vehicle::id).
unsigned int CarId(unsigned int consist, int uid);
// Every car's id made unique (task characters 04), the activity's own (the
// player's train's, the loose consists') kept as its events name them: a
// train whose consist's number is one of theirs moved whole to the lowest
// number nobody has; a car after the first with an id given the lowest of
// its consist's numbers no car has; a loose consist's repeated UiD told in
// the warnings. MakeInput does it.
void UniqueCarIds(SimulationInput &input);

// The input for an activity, made on the main thread from the editor's data
// (the activity's player and AI trains, their services, paths, consists and
// timetables, loose consists) and `tdb`, which must be Game::trackDB.
// `geometry` and `network` may be ones made earlier from the same database.
// `work`: the player's work orders planned and run by the autopilot (task
// 07, part B: ApplyWork); without, the caller may plan them before sharing
// the input (PlanWorkOrders).
std::shared_ptr<SimulationInput> MakeInput(Activity *activity, TDB *tdb, float routeSpeedLimit,
                                                 std::shared_ptr<const TrackGeometry> geometry = nullptr,
                                                 std::shared_ptr<const TrackNetwork> network = nullptr,
                                                 float restrictedSpeed = -1.0f, bool work = true);

// An Open Rails timetable set's trains into the input (task simulation 08):
// each running train with its consist (the parts, turned ones turned), its
// path (the rear at its start), its top speed (the #speed row's lower one),
// its start time, its stops at its stations' platforms with their booked
// times; static trains standing trains; the set's chosen train the
// player's. MakeInput uses it for a set.
void TimetableTrains(SimulationInput &input, Activity *set, TDB *tdb);
// An engine can drive an Open Rails timetable train (task driving 02: the
// player's train offered for Drive): one of its consists has an engine
// whose .eng file is there. Reads only the consist files' Engine entries,
// loading no consist and no vehicle: showing a timetable set had every
// train's consist and vehicle files loaded on the UI thread (Prudnik's
// PSK_2026, 294 trains: about 3 s).
bool TimetableTrainDrivable(const OrTimetable::Train &train);
// Whether an engine drives a train of the input (MaSzyna's too).
bool Drivable(const SimulationInput &input, int train);
// A consist file's first Engine entry whose .eng is in its folder under
// trainsetDirectory.
bool ConsistFileHasEngine(const QString &consistFile, const QString &trainsetDirectory);

// Passenger doors on one side of a train (task humans 06): two a car that
// carries people (a carriage, or one with a passenger capacity); a
// passenger train without such cars (`passengerTrain`: no freight wagon) of
// two cars or more, a multiple unit: two a car. 0 for none.
int PassengerDoors(const std::vector<Vehicle> &vehicles, bool passengerTrain);
// Each train stop's people (StopPlan::passengers, alighting, platformKey),
// for a run (the simulation controller's input): repeatable, drawn from
// the train and the stop.
void FillPassengers(SimulationInput &input, Activity *activity, TDB *tdb);

// Passengers waiting at a platform (its track item, either end): the
// activity's figure (PlatformNumPassengersWaiting), else the platform item's;
// 0 for none. Boarding times (Open Rails' rule) and the people waiting for a
// train (task humans 05) take it.
int PassengersWaiting(Activity *activity, TDB *tdb, int platformItem);
// The vehicles of an Open Rails timetable train as its consists list them
// (task scripting 03: the Timetable window's cars), in the train's order (a
// `$reverse`d consist the other way round): each one's file name and UiD.
// Reads only the consist files' Engine and Wagon entries; false (none) when
// one of its consists is not there.
struct ConsistCar {
    QString name;
    int uid = 0;
};
bool TimetableTrainCars(const OrTimetable::Train &train, QVector<ConsistCar> &cars);
// A train's vehicles given a #tsre.cars cell's numbers and tags (task
// scripting 03; the vehicles in its order): false, the vehicles as they
// were, for a cell that does not read or whose count is not theirs, why in
// `why` (empty for an empty cell, nothing to give).
bool GiveTrainCars(std::vector<Vehicle> &vehicles, const QString &cell, QString *why);

// An Open Rails timetable train's stations along its path, as
// TimetableTrains finds its stops (the Timetable window lists them, the
// user's review of task 08): the stations of the platforms it passes, and
// of `keys` (the timetable's stations, in lower case) one with a platform
// behind its start or beyond its end in the track section there, or one it
// reverses inside; in the order it meets them, each once. The name as the
// platform has it.
struct PathStation {
    QString name;
    QString key;
};
QVector<PathStation> TimetablePathStations(TDB *tdb, Path *path, const QStringList &keys);

// A route part's way and speed limits (the zones it passes at the input's
// restricted speed), as MakeInput makes them.
void FinishPart(const SimulationInput &input, const TrainPlan &plan, const RouteTrack &part, Projection &way,
                std::vector<SpeedLimit> &limits);

// A route part's speed limits: the speed posts facing it that apply to its
// kind of train (a limit from its post to the next limit or resume post),
// and zones (route distances from, to) at `zoneSpeed`; the lowest where
// they overlap. `startSpeed`: the limit in force where the part starts,
// from a post behind it (PartSpeedBehind), -1 none.
std::vector<SpeedLimit> SpeedLimits(const Projection &way, const TrackNetwork &network, bool passenger,
                                    const std::vector<std::pair<double, double>> &zones, float zoneSpeed,
                                    double partLength, float startSpeed = -1.0f);
// The speed limit in force where a route part starts, from the posts
// behind it (TrackNetwork::speedBehind; Open Rails' rule for a train put
// on the track): m/s, -1 none.
float PartSpeedBehind(const TrackNetwork &network, const RouteTrack &part, bool passenger);

}
