#pragma once
#include <QString>
#include <vector>

namespace Sim {

// What a train has ahead on its way (task explore 07): what Open Rails'
// track monitor shows (Train.GetTrainInfo), made by the simulation for each
// driven train (SimulationCore::trackAhead) and published with its frame
// (DrivenFrame::ahead), for the explore mode's track monitor, the driven
// train's displays and its loco scripts. Distances in metres from the
// train's front, speeds in m/s.

// Open Rails' track monitor lamps (TrackMonitorSignalAspect), from the
// clearest: what a signal shows the train.
enum class MonitorAspect : unsigned char {
    None, Clear2, Clear1, Approach3, Approach2, Approach1, Restricted, StopAndProceed, Stop, Permission
};
// A signal head's aspect (SignalType::Aspect, STOP = 0 to CLEAR_2) as Open
// Rails' lamp; `permission`: the train may pass it at STOP.
MonitorAspect MonitorAspectOf(int aspect, bool permission = false);
// Its name for documents: "clear_2", ..., "stop", "permission", "none".
const char *MonitorAspectName(MonitorAspect aspect);

// Why a train's authority ends where it does (Open Rails' END_AUTHORITY,
// those TSRE has).
enum class AuthorityEnd : unsigned char { None, EndOfPath, TrainAhead, MaxDistance, EndOfAuthority };
const char *AuthorityEndName(AuthorityEnd why);

struct AheadItem {
    enum Kind : unsigned char {
        // A stop signal (NORMAL heads): `aspect`, `speed` its aspect's
        // (-1 none).
        Signal,
        // A head of a SPEED signal: `speed`.
        SpeedSignal,
        // A speed post facing the train for its kind (passenger or
        // freight): `speed`, `speedKind` (a resume post: the route's limit);
        // an activity's restricted speed zone's two ends (ZoneStart its
        // speed, ZoneEnd the limit after it).
        SpeedPost,
        // A milepost: `value`, `text`, `exact`.
        Milepost,
        // The next station stop (the one it stands at while there):
        // `distance` to the platform's far end (negative when that is
        // behind the front), `length` the platform's length back toward
        // the train.
        Station,
        // The end of the train's route part, where it reverses: `enabled`
        // within reach of it (it reverses there standing).
        Reversal,
        // A facing switch whose route diverges: `right`.
        Switch,
        // The end of its authority (no stop signal ends it): `authority`.
        Authority
    };
    enum SpeedKind : unsigned char { Standard, Warning, ZoneStart, ZoneEnd };
    Kind kind = Signal;
    double distance = 0.0;
    float speed = -1.0f;
    MonitorAspect aspect = MonitorAspect::None;
    SpeedKind speedKind = Standard;
    AuthorityEnd authority = AuthorityEnd::None;
    float value = 0.0f;
    QString text;
    double length = 0.0;
    bool enabled = false;
    bool right = true;
    // A milepost's value is exact at it (Projection::milepostMarks): false
    // for a post of a run carrying one value (hectometre posts carrying
    // their km, as CMK's) away from where the value is whole; the track
    // monitor labels exact posts only (task explore 07, the user
    // 2026-12-09).
    bool exact = true;
    // The TDB item it comes from (a signal's first NORMAL head, a post),
    // -1 none: for logs and comparisons.
    int item = -1;
};

struct TrackAhead {
    // m/s along its way (negative backing), Open Rails' projected speed (in
    // 60 s at its acceleration smoothed over 3 s, never through 0), and the
    // speed allowed where it is (SimulationCore::allowedSpeedOf).
    float speed = 0.0f;
    float projected = 0.0f;
    float allowed = 0.0f;
    // % along its way, + uphill.
    float gradient = 0.0f;
    // Its reverser along its way: 1 forward, -1 back, 0 neutral.
    int direction = 0;
    // The driver looks along its way (Open Rails' eye at the top).
    bool cabForward = true;
    // Track behind it to back up on (Open Rails' line under the train,
    // red without).
    bool rearFree = true;
    // A stop signal ends its authority (Open Rails' Auto Signal), else
    // `why` (Auto Node).
    bool signalMode = true;
    AuthorityEnd why = AuthorityEnd::None;
    // The milepost reading at its front (between the posts around it).
    bool hasMilepost = false;
    float milepost = 0.0f;
    // The route's milepost units are kilometres (else miles).
    bool metricRoute = true;
    // Ahead, by distance; behind (a manual layout, later), empty.
    std::vector<AheadItem> items;
    std::vector<AheadItem> behind;

    bool operator==(const TrackAhead &o) const;
    bool operator!=(const TrackAhead &o) const { return !(*this == o); }
};

// How far ahead items are taken (Open Rails' 7000 m), and the reach a
// reversal is enabled within (TSRE's: a driven train standing that near its
// part's end reverses).
constexpr double AheadReach = 7000.0;
constexpr double ReversalEnabledReach = 100.0;
// A milepost of the same value as the one before within this is left out
// (Open Rails: a post on each side of the track).
constexpr double MilepostSameReach = 50.0;

// A milepost's value as text (Open Rails': whole numbers without a point).
QString MilepostText(float value);
// Texts in the route's units (what is on the ground): a distance as Open
// Rails shows it (m under 100 m, else km with one decimal; yd under 0.1 mi,
// else mi), a speed post's number (km/h or mph, whole).
QString AheadDistanceText(double metres, bool metric);
QString AheadSpeedText(double metresPerSecond, bool metric);
// The control row as Open Rails writes it: "Auto Signal", "Node : End
// Path" (translated).
QString AheadControlText(const TrackAhead &ahead);

}
