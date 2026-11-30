#pragma once
#include <deque>
#include <map>
#include <functional>
#include <memory>
#include <vector>
#include <tsre/sim/SimulationInput.h>
#include <tsre/sim/TrackAhead.h>
#include <tsre/sim/VehicleModel.h>

namespace Sim {

struct Driven;
struct Shadow;
class LocoScripts;

// A message a train's vehicle's model sent: the driven train's (task
// driving 02), a heard train's shadow's sound trigger (task sound 02).
struct TrainMessage {
    int train = -1;
    int vehicle = -1;
    Message message;
};

enum class TrainStatus { Waiting, Running, Stopped, Finished };
// Why a train stands. Blocked: at the end of its authority, the track ahead
// held by another train or a standing consist. Event: the player's train at
// an activity's stop-here event (task 06), until it fires. Couple: at the
// standing train it attaches to (task 07), coupling. Created: put on its
// track before its start (an Open Rails timetable's `$create`, a train
// formed of another, task 08), standing until then.
enum class StopKind { None, Station, Wait, Reversal, End, Blocked, Event, Couple, Created };

// What a waiting train waits for: track held by another train (or a
// consist), the single track ahead claimed for an opposing train (task 02,
// section 4), the passing track it would take held.
enum class WaitFor { Track, SingleTrack, PassingTrack, Follow };

// Who holds a section: a train's id, or these.
constexpr int NoHolder = -1;
constexpr int StandingConsist = -2;

// A train's state in the simulation.
struct TrainState {
    TrainStatus status = TrainStatus::Waiting;
    // The part of its route it is on, and its front's route distance there.
    int part = 0;
    double front = 0.0;
    // m/s; its acceleration over its last step (m/s², negative braking).
    float speed = 0.0f;
    float acceleration = 0.0f;
    // The train runs the other way from how its consist lists its vehicles
    // (after an odd number of reversals): the last vehicle leads.
    bool reversed = false;
    // Standing: why, and until when (seconds after midnight; a train at its
    // path's end stands for good).
    StopKind stoppedAt = StopKind::None;
    double until = 0.0;
    // The next station stop and waiting point (indexes in its plan).
    int nextStop = 0;
    int nextWait = 0;
    // Metres travelled.
    double travelled = 0.0;
    // The route distance (on its part) up to which its track is reserved.
    double authority = 0.0;
    // Waiting for track (to start, or at the end of its authority): who
    // holds the section it waits for (a train, StandingConsist), and the
    // section; NoHolder when it does not wait.
    int blockedBy = NoHolder;
    int waitSection = -1;
    WaitFor waitFor = WaitFor::Track;
    // The stop signal it waits at (a signal of the network), -1 none.
    int atSignal = -1;
    // The speed the last stop signal it passed gave it (its aspect's), m/s;
    // negative none.
    float signalSpeed = -1.0f;
    // It is in a deadlock (reported once).
    bool deadlocked = false;
    // The player's train: the stop-here event (task 06) it brakes for or
    // stands at, -1 none.
    int eventStop = -1;
    // Finished by joining a train (task 07): that train, -1 none.
    int joinedTo = -1;
    // The station stop it stands at (an index in its plan), -1 none: an AI
    // train's while it stands there, a driven train's from standing at its
    // platform until it moves off (task humans 06).
    int atStation = -1;
    // Its people (task humans 06) at its last station stop: which (-1 none
    // yet), those waiting for it there (with those other trains left behind
    // there), those getting off; once it has left (`left`), those who got
    // on and those it left behind (who wait for the next train there).
    // Its totals since the run began, for judging the player later.
    struct Passengers {
        int stop = -1;
        int waiting = 0;
        int alighting = 0;
        int boarded = 0;
        int alighted = 0;
        int missed = 0;
        bool left = false;
        // When it arrived, its passenger doors on a side, and a driven
        // train's doors open so far (s): the views pace their people by it.
        double arrived = -1.0;
        int doors = 0;
        double doorsOpenSeconds = 0.0;
        int boardedTotal = 0;
        int alightedTotal = 0;
        int missedTotal = 0;
    };
    Passengers passengers;
};

// Something that happened to a train, for the editor (task simulation 01,
// section 6), or to the activity (task 06).
struct TrainEvent {
    // Blocked: waiting for `index` (a train, StandingConsist) as `waitFor`
    // says, at `signal` (a signal of the network, -1 none); Deadlock: in a
    // ring of trains waiting for each other, waiting for train `index`.
    // EventFired: the activity's event `index` (in the input's list) fired,
    // `train` the train it looked at (-1 none); `signal` is 1 when that was
    // the player's train standing in for a triggering train not yet
    // started. ActivityEnded: `index` 1 success, 0 failure. Restarted: the
    // event `index` restarted the waiting `train`. Task 07: Coupled, the
    // train took the standing train `index` (`signal` its cars); Joined, the
    // train joined the standing train `index` and is gone; Uncoupled, the
    // cars it cut off are the standing train `index` (`signal` their
    // number). With another train `index`: TookCars, it took `signal` of
    // that train's cars; LeftCars, it left that train `signal` of its own;
    // JoinedTrain, it joined that train (and is gone, or carried along
    // after waiting point 60001); Parted, carried along so far, it runs
    // again on its own (that train cut it off). WorkSkipped: the work order
    // of the activity's event `index` is not done by the autopilot (the
    // input's work orders say why). Removed: the cars of the standing
    // train `index` it took stand off the rest of its path (across a
    // junction onto another way): it cannot go on, and is gone as Open
    // Rails removes such a train (the player's train stands there).
    enum Kind { Started, Arrived, Departed, Waiting, Reversed, Horn, Finished, Blocked, Deadlock,
                EventFired, ActivityEnded, Restarted, Coupled, Joined, Uncoupled,
                TookCars, LeftCars, JoinedTrain, Parted, WorkSkipped, Removed,
                // A driven train (task driving 02): driving taken and left;
                // a stop signal passed at danger (its `signal`), its
                // authority's end passed, its path's end reached, run into
                // another train.
                DrivingStarted, DrivingLeft, PassedAtDanger, PassedAuthority, EndOfPath, Collided,
                // Its people at the station stop `index` it left (task
                // humans 06): `signal` got on, `count` were left behind.
                Passengers };
    double time = 0.0;
    int train = 0;
    Kind kind = Started;
    // The station stop or waiting point (index in the train's plan), or -1.
    int index = -1;
    WaitFor waitFor = WaitFor::Track;
    int signal = -1;
    // Metres the train had travelled.
    double travelled = 0.0;
    int count = 0;
};

// An activity event's state in a run (task 06).
struct EventState {
    // Its activation level: looked at while above 0.
    int level = 0;
    // Times fired; a reversible event fired is disabled until its condition
    // no longer holds.
    int fired = 0;
    bool disabled = false;
    // When it last fired (seconds after midnight), -1 never; the train it
    // looked at then (-1 none), and whether that was the player's train
    // standing in for a triggering train not yet started.
    double firedAt = -1.0;
    int firedBy = -1;
    bool standIn = false;
    // Why one did not fire (task 06, section 7): when it was first active
    // (-1 never); a location event: when the train it looks at first came
    // within its radius without firing it (-1 never), and whether it was
    // active then; ReachSpeed: the highest speed the player's train reached
    // while it was active (m/s); AssembleTrainAtLocation: the player's train
    // had an end in the siding while it was active.
    double activeSince = -1.0;
    double passedAt = -1.0;
    bool passedActive = false;
    float bestSpeed = 0.0f;
    bool reachedSiding = false;
};

// How the activity ended: not yet, successfully, or not.
enum class ActivityEnd { None, Success, Failure };

// The simulation's state and its stepping: plain C++, no QObject, nothing
// read but its input, so tests call it directly and the host runs it on its
// own thread.
class SimulationCore {
public:
    // The step: the simulation advances in steps of exactly this; time asked
    // for beyond whole steps waits for the next call (task 06, the fixed
    // step decided 2026-10-17).
    static constexpr double MaxStep = 0.1;
    // A train stops this far short of the end of its authority, and this
    // far short of a stop signal not cleared for it (Open Rails' AI aims
    // 20 m short and brakes fully from 15 m before that), but at a station
    // stop short of either.
    static constexpr double AuthorityMargin = 10.0;
    // The step while a train is driven (task driving 02's decision).
    static constexpr double DrivenStep = 0.01;
    // A driven train's cars' odometer at a run's start (m): 100 000 km, the
    // run's distance added (the user, 2026-11-29; its "odometer" value).
    static constexpr double OdometerStart = 1.0e8;
    // The step while the run plays in real time (the user's decision of
    // 2026-10-23, done 2026-11-03: AI trains as smooth as a driven one;
    // measured: the same waits, stops and ends as at 0.1 s, times within a
    // second). Faster runs (the multipliers, as fast as possible, running
    // to a time, the pre-run) keep the input's step.
    static constexpr double RealTimeStep = 0.01;
    // A driven train keeps the track this far behind its rear (backing up).
    static constexpr double DrivenKeepBehind = 100.0;
    static constexpr double SignalMargin = 30.0;
    // A train waiting for track tries again at least this often (seconds),
    // and whenever what it waits for changes.
    static constexpr double RetryEvery = 5.0;
    // Open Rails' forced red at station stops: a stop's exit signal is the
    // first stop signal beyond the platform on the platform's node, within
    // this distance (or further on when its block has a junction or
    // crossing), the train stopping short of it or mostly at the platform;
    // a train clears it only when standing at the stop with its departure
    // this near (seconds).
    static constexpr double ExitSignalReach = 150.0;
    static constexpr double HoldRelease = 120.0;
    // A train stops this far short of its stop's held exit signal (Open
    // Rails' clearing distance at station stops: 15 m for every AI train,
    // its 10-car rule never applied as its trains are made).
    static constexpr double StationClearing = 15.0;
    // Open Rails' clearing ahead of a signal for a timetable stop with
    // `$closeupsignal` (TTTrain.keepDistanceCloseupSignalM).
    static constexpr double CloseupClearing = 7.0;
    // How near a request stop no one needs a timetable train gives it up
    // (Open Rails' RequestStop.visDistance, 25 m), m.
    static constexpr double RequestSight = 25.0;
    // People at station stops (task humans 06): an AI train's doors open
    // so long after it arrives and close so long before it leaves (Open
    // Rails' AI, as the views open them); people need a margin to reach
    // the doors (they wait beside them as the train stops; the user,
    // 2026-11-12: 2 s, measured with suite simulation-boarding), then so
    // many seconds each through a door (getting off first); an AI train
    // waits for them at most so long past its time, unless the run says
    // not (SimulationInput::boardingHolds).
    static constexpr double DoorsOpenAfter = 4.0;
    static constexpr double DoorsCloseBefore = 10.0;
    static constexpr double BoardingMargin = 2.0;
    static constexpr double SecondsAPerson = 2.5;
    static constexpr double MostBoardingHold = 30.0;
    // Where no signal limits it, a train reserves this far ahead, or as far
    // as two minutes at its top speed (Open Rails' Auto Node).
    static constexpr double AutoNodeDistance = 5000.0;
    static constexpr double AutoNodeTime = 120.0;
    // Physics driving (task 03), as Open Rails' AI: it plans its braking at
    // this share of its deceleration (allowing for the brakes' delay),
    // comes down to the creep speed where it stops at a station, LimitCreep
    // short of a reversal, its path's end or a waiting point, SignalCreep
    // short of a stop signal and AuthorityCreep short of its authority's
    // end (creeping on from there at half the creep speed), and stops from
    // the creep speed at its full deceleration. It is down to a lower limit
    // ahead LimitCreep before it. Short of a station's stop by 1.5 × its top
    // speed² / its deceleration, and short of anything else it stops at or
    // slows for by its braking distance and BrakingZone (Open Rails' AI
    // braking state), it accelerates at full power up to that curve. Braking
    // to stop, it holds its speed between half and one m/s above the curve
    // (its bands): BrakingMargin.
    static constexpr double BrakingShare = 0.22;
    static constexpr double BrakingMargin = 0.75;
    static constexpr double CreepSpeed = 2.5;
    static constexpr double SignalCreep = 50.0;
    static constexpr double AuthorityCreep = 30.0;
    static constexpr double LimitCreep = 10.0;
    static constexpr double BrakingZone = 90.0;
    // A signal cleared for a train at STOP_AND_PROCEED or RESTRICTING (a
    // block another train is in, task 07): it is down to the creep speed
    // this far short of it, then goes on (Open Rails' AI: its restricted
    // signal action, cleared signalApproachDistanceM short).
    static constexpr double SignalApproach = 20.0;

    // Trains that started before the activity are run up to its start (the
    // pre-run).
    explicit SimulationCore(std::shared_ptr<const SimulationInput> input);

    const SimulationInput &input() const { return *in; }
    std::shared_ptr<const SimulationInput> inputPointer() const { return in; }
    // Seconds after midnight.
    double time() const { return now; }
    // Time asked for that is not yet a whole step (under MaxStep).
    double pendingTime() const { return pending; }
    // The time not yet a whole step dropped: a run to a time lands on its
    // step exactly.
    void dropPending() { pending = 0.0; }
    // Steps taken since the activity's start (the pre-run not counted).
    unsigned long long steps() const { return stepCount; }
    // Advances the simulation by `seconds`, in whole steps of the run's step
    // (stepLength); the rest is taken with the next call.
    void step(double seconds);
    // A time of day as the simulation reaches it: rounded up to a whole
    // step from now.
    double onStep(double time) const;
    const std::vector<TrainState> &trains() const { return states; }
    // The events since the last call.
    std::vector<TrainEvent> takeEvents();
    // Who holds each section of the network (a train, StandingConsist,
    // NoHolder).
    const std::vector<int> &holders() const { return holder; }
    // Each junction section's switch position (output pin 1 or 2); 0 for
    // other sections.
    const std::vector<int> &switches() const { return switchAt; }
    // Each signal of the network: the train it is cleared for, NoHolder;
    // whether into a block another train is in (BLOCK_OCCUPIED).
    const std::vector<int> &cleared() const { return clearedFor; }
    const std::vector<char> &occupiedBlocks() const { return occupiedBlock; }
    // Single-track stretches (task 02, section 4): track two trains' routes
    // use in opposite directions, between the places where they part and
    // one of them fits clear, as projected section ranges [from, to) of each
    // one's part.
    struct Stretch {
        int train[2] = {-1, -1};
        int part[2] = {0, 0};
        size_t from[2] = {0, 0};
        size_t to[2] = {0, 0};
        // The route distance where each leaves it.
        double leave[2] = {0.0, 0.0};
    };
    const std::vector<Stretch> &stretches() const { return single; }
    // Each stretch's claimant (a train), NoHolder.
    const std::vector<int> &claims() const { return claimedBy; }
    // Each head's aspect (SignalType::Aspect) and draw state, from the
    // built-in rule (no scripts, task 02).
    const std::vector<int> &aspects() const { return headAspect; }
    const std::vector<int> &drawStates() const { return headDraw; }
    // Changes whenever a head's aspect or draw state does.
    unsigned long long drawSerial() const { return drawChanges; }
    // A signal's local variable its script stored (task 11, Open Rails'
    // STORE_LVAR); 0 unset.
    int scriptLocal(int signal, int index) const {
        if (size_t(signal) >= signalLocals.size())
            return 0;
        const auto it = signalLocals[size_t(signal)].find(index);
        return it != signalLocals[size_t(signal)].end() ? it->second : 0;
    }
    // Level crossings (task traffic 01): each of the network's
    // (TrackNetwork::levelCrossings) closed (1) by a train coming, on it or
    // just past it, or by a standing train beside it; else open (0). What
    // changes whenever one does.
    const std::vector<unsigned char> &levelCrossingStates() const { return crossingClosed; }
    unsigned long long levelCrossingSerial() const { return crossingChanges; }
    // A crossing's warning time (s) and minimum distance (m), its world
    // object's LevelCrParameters: these until its object gives others
    // (TSRE's and MSAE's defaults).
    static constexpr float CrossingWarning = 30.0f;
    static constexpr float CrossingMinimum = 20.0f;
    // How often (simulated seconds) the crossings are looked at: Open Rails
    // does every frame; half a second is 20 m at 40 m/s on a reach of
    // hundreds of metres, and a fifth of the cost of every 0.1 s step.
    static constexpr double CrossingEvery = 0.5;
    struct CrossingParameters {
        int item = -1;
        float warning = CrossingWarning;
        float minimum = CrossingMinimum;
    };
    // The values of the crossings of these track items (the main thread's
    // loaded objects); the others keep theirs.
    void setCrossingParameters(const std::vector<CrossingParameters> &list);
    // For the map: each section's holder (a train, a standing consist,
    // NoHolder) and whether it is stood on (under a train or a consist).
    struct SectionUse {
        int holder = NoHolder;
        bool occupied = false;
    };
    std::vector<SectionUse> sectionUses() const;
    // Changes whenever a holder does.
    unsigned long long holdSerial() const { return holdChanges; }
    // How many of the sections a train holds it stands on (they change as
    // its front passes into the next).
    size_t standsOn(int train) const;
    // What it has done (the scaling workloads, task 02 phase 7): authority
    // extensions, sections looked at for their holders, aspect evaluations
    // and the heads they visited.
    struct Work {
        unsigned long long authority = 0;
        unsigned long long sectionChecks = 0;
        unsigned long long aspectRuns = 0;
        unsigned long long aspectHeads = 0;
    };
    const Work &work() const { return workDone; }
    // The two ends of each of a train's vehicles, in the consist's order:
    // the vehicle's front (as the consist lists it) and its rear, their
    // roll looking from the rear to the front. False for a train not on the
    // track (not started, or an AI train gone at its path's end). `ahead`
    // moves the train on by that many metres for drawing, no further than
    // its authority: where it is between steps (SimulationHost).
    bool vehicleEnds(int train, std::vector<TrackPose> &fronts, std::vector<TrackPose> &rears,
                     double ahead = 0.0) const;
    // The same for a standing train (task 07): its vehicles in its list's
    // order along its track, each vehicle's front (as the list has it)
    // toward the track's start. False for one gone.
    bool standingEnds(int standingTrain, std::vector<TrackPose> &fronts, std::vector<TrackPose> &rears) const;
    // Where a route distance of a train's current part is, its roll
    // looking along the route.
    bool pose(int train, double routeDistance, TrackPose &out) const;
    // A train's current route part (its track in the route's order, a
    // driven train's too); null for one not on its route.
    const RouteTrack *routePart(int train) const;
    // A train's vehicles change (task 07): counted (for the editor's copy
    // of its consist); the standing trains change (made, joined, gone).
    unsigned int carsVersion(int train) const { return runtime[size_t(train)].carsVersion; }
    unsigned long long standingSerial() const { return standingChanges; }
    // The next stop signal ahead of a train's front on its route part and
    // its least restrictive NORMAL head's aspect, how far ahead (m); -1
    // none (comparisons with Open Rails, task 05).
    int nextSignalAhead(int train, int *aspect = nullptr, double *distance = nullptr) const;
    // What a train has ahead on its route part (task explore 07: Open
    // Rails' track monitor's data, TrackAhead.h); false for a train not on
    // its route.
    bool trackAhead(int train, TrackAhead &out) const;
    // The activity's events (the input's list): their states, the
    // activity's end and when (seconds after midnight, -1 not yet); the
    // serial changes whenever any of them does.
    const std::vector<EventState> &eventStates() const { return eventState; }
    ActivityEnd activityEnd() const { return ended; }
    double activityEndedAt() const { return endedAt; }
    unsigned long long eventSerial() const { return eventChanges; }
    // Standing trains (task 07): the activity's loose consists and, later,
    // cars cut off trains; gone when a train couples to them. Their track
    // runs from their first vehicle's end to their last's.
    struct Standing {
        QString name;
        // Its place among the activity's objects (a loose consist), -1.
        int object = -1;
        std::vector<Vehicle> vehicles;
        double length = 0.0;
        std::vector<RouteInterval> track;
        bool gone = false;
        // The train that cut it off (-1 none): that train attaches to it
        // only once it has been more than UncoupledApart away (Open Rails'
        // UncoupledFrom).
        int uncoupledFrom = -1;
        // The sections it stands in (holdStanding).
        std::vector<int> sections;
    };
    const std::vector<Standing> &standingTrains() const { return standing; }
    // Coupling (task 07, Open Rails' AI): a train attaching closes on the
    // contact at most at √(distance × its deceleration) / 2, not below the
    // creep speed, and comes in at CouplingSpeed over the last
    // CouplingReach; it does not attach to cars it cut off until more than
    // UncoupledApart away from them; at its path's end with fewer than
    // JoinSections sections left an AI train joins the standing train.
    // To a living train (Open Rails' AI): one at rest (below AtRestSpeed)
    // within AttachReach of it, its front or rear in the
    // last section of this train's path part, or any after waiting point
    // 60001.
    static constexpr double CouplingSpeed = 0.4;
    static constexpr double CouplingReach = 8.0;
    static constexpr double AttachReach = 600.0;
    static constexpr double AtRestSpeed = 0.025;
    static constexpr double UncoupledApart = 5.0;
    static constexpr size_t JoinSections = 5;
    // A train's vehicles now (task 07: they change as it couples and cuts),
    // and its length.
    const std::vector<Vehicle> &vehiclesOf(int train) const { return runtime[size_t(train)].vehicles; }
    double lengthOf(int train) const { return runtime[size_t(train)].length; }
    // Open Rails' limits: standing is at most this speed (a location event
    // on stopping, m/s); PickUpWagons needs the train at most this fast.
    static constexpr double StandingSpeed = 0.032;
    static constexpr double PickUpSpeed = 1.0;
    // The player's train at a stop-here event stands until it fires, at
    // most this long (seconds).
    static constexpr double EventStandLimit = 60.0;
    // Every train has finished its path.
    bool finished() const;

    // Driving (task driving 02). The run's step now (chooseStep): the
    // input's, real-time play's RealTimeStep, a driven train's DrivenStep.
    double stepLength() const { return stepSeconds; }
    // The run played in real time (true) or faster: its step RealTimeStep
    // then, else its input's; a driven train's DrivenStep either way.
    void setRealTime(bool realTime);
    bool realTime() const { return playing; }
    // A train driven from now on, besides those driven already (task
    // server 06: several players drive at once), its vehicles' models
    // moving it (false without an engine): taken over from the AI where it
    // is, set up once placed when it is not yet; given back to the AI,
    // which drives on.
    bool drive(int train);
    void leave(int train);
    // The trains driven, in train order.
    const std::vector<int> &drivenTrains() const { return driven; }
    bool isDriven(int train) const;
    // A message for a driven train's vehicle (-1: its cab's). Task 10: the
    // message `shunting` is the core's own: "to <node> <distance>" plans
    // the player's shunting path there and runs it as the train's moves
    // (it standing), "end" (or "cancel") ends it, the train going on along
    // its own route from where it is on it. Answered by a message
    // `shunting` from its cab: "planned <metres> <reversals>", "none <why>",
    // "ended", "off" (ended off its own route: it stays where it is).
    void command(int train, int vehicle, const Message &message);
    // Task 10: it runs a shunting path (its own route kept).
    bool shunting(int train) const {
        return train >= 0 && size_t(train) < runtime.size() && runtime[size_t(train)].ownRoute != nullptr;
    }
    // A driven or heard train's vehicle's last outputs (-1: its cab's), null
    // for none; its cab (consist order), -1 none.
    const VehicleOutputs *outputsOf(int train, int vehicle) const;
    int cabOf(int train) const;
    // The driven train's cab's 3D cab's controls' values (task driving 08),
    // from its model (DrivenFrame::cabControls), for the controls of its
    // driven end, with the stops its script gives them (task maszyna 04);
    // false without them.
    bool cabValues(int train, std::vector<double> &values, std::shared_ptr<const CabControls> *controls = nullptr,
                   std::shared_ptr<const CabStops> *stops = nullptr);
    // The messages a driven train's vehicles sent since last taken, a heard
    // train's sound triggers (vehicle, message).
    std::vector<std::pair<int, Message>> takeMessages(int train);
    // Heard trains (task sound 02): AI trains within earshot run their
    // vehicles' models as shadows, as a driven train's (loco scripts in a Lua
    // state of their own, air brakes, pipes), every ShadowStep. Their levers
    // follow what the AI does; their forces are unused, so the AI moves them
    // as before. None for the driven train, none in the pre-run.
    static constexpr double ShadowStep = 0.1;
    // The trains heard from now on, in any order: the others' shadows go.
    void hear(const std::vector<int> &trains);
    // The trains with a shadow now, in order; what changes each time a
    // train's shadow steps (never the same twice in a run, 0 none).
    std::vector<int> shadowed() const;
    unsigned long long shadowVersion(int train) const;
    // A driven train run into another: the run ends (time < 0: none).
    struct Collision {
        double time = -1.0;
        int train = -1;
        // The other train, or a standing one (standing).
        int other = -1;
        bool standing = false;
        // m/s, together.
        double speed = 0.0;
    };
    const Collision &collision() const { return crash; }
    // Nothing more will happen: every train has finished, stands at its
    // path's end, is in a deadlock or waits for track a standing consist
    // holds (those never move).
    bool settled() const;

private:
    std::shared_ptr<const SimulationInput> in;
    double now = 0.0;
    unsigned long long stepCount = 0;
    // The fixed step: time is `origin` plus `ticks` steps; `pending` the time
    // asked for that is not yet a whole step.
    double origin = 0.0;
    unsigned long long ticks = 0;
    double pending = 0.0;
    // Activity events (task 06): their states; the player's train (-1
    // none); the activity's end; events held until this time by a message
    // staying (ORTSContinue); events are not checked in the pre-run.
    std::vector<EventState> eventState;
    unsigned long long eventChanges = 0;
    int playerTrain = -1;
    // Standing trains (task 07), and per section the standing train holding
    // it (-1 none; the holder is StandingConsist).
    std::vector<Standing> standing;
    std::vector<int> standingAt;
    ActivityEnd ended = ActivityEnd::None;
    double endedAt = -1.0;
    double holdUntil = -1.0;
    bool prerunning = false;
    std::vector<TrainState> states;
    std::vector<TrainEvent> events;
    // Per network section.
    std::vector<int> holder;
    std::vector<int> switchAt;
    // Per signal of the network; whether its block is occupied (cleared
    // for a train into a block another train stands or runs in: Open
    // Rails' BLOCK_OCCUPIED).
    std::vector<int> clearedFor;
    std::vector<char> occupiedBlock;
    // Task 10, Open Rails' approach control: the train a signal's approach
    // control let go for (held until the signal is cleared again; NoHolder
    // none). The signals whose scripts run again each step: approach
    // control asked and told no while cleared (as their trains come up);
    // task 11, a request stop's signal while a train comes (its next stop).
    std::vector<int> approachClearedFor;
    std::vector<int> stepWatch;
    int approachControl(int signal, int metres, int speed, bool forced);
    // Task 11, Open Rails' additions, per signal: its local variables
    // (STORE_LVAR); its timing trigger (the time it was set; the run's
    // start until then); how many signals a train clears ahead from it as
    // its script set it (TypeClearAhead: its type's); THIS_SIG_NOUPDATE
    // called. The signals whose scripts wait for a time (CHECK_TIMING_-
    // TRIGGER told no): run again then.
    std::vector<std::map<int, int>> signalLocals;
    std::vector<double> timingTrigger;
    static constexpr int TypeClearAhead = -1000;
    std::vector<int> clearAheadActive;
    std::vector<char> noUpdate;
    std::vector<std::pair<int, double>> timedWatch;
    // How many signals ahead a train clears from a signal of a kind (its
    // type's value, or its script's in Open Rails mode).
    int clearAheadOf(int signal, const SignalKind &kind) const;
    // The train a signal is for: the one it is cleared for; a signal
    // without NORMAL heads (Open Rails enables those as their track is
    // reserved), the train holding the track it stands on whose way passes
    // it. NoHolder none.
    int trainForSignal(int signal) const;
    // Where a signal (a head of it facing the train) is on the train's way
    // on its present part, from its rear on; -1 not on it.
    double signalOnWay(int train, int signal) const;
    // OPP_SIG_ID(_TRAINPATH): the first signal with heads of `function`
    // facing the other way behind `signal` on the way of the train it is
    // cleared for: back over the track the train holds, or (`wholePath`)
    // to its part's start. -1 none; `section`: the section on the
    // signal's side of the one found (held for the train while it counts).
    int oppositeOnWay(int signal, int function, bool wholePath, int *section) const;
    // TRAIN_REQUIRES_NEXT_SIGNAL, FIND_REQ_NORMAL_SIGNAL, ROUTE_CLEARED_TO_-
    // SIGNAL(_CALLON), TRAIN_HAS_REQUEST_STOP (Open Rails' SignalObject's);
    // `waitSection`: a section whose holder changing changes the answer
    // (-1 none).
    bool requiresNextSignal(int signal, int next, int position) const;
    int findRequiredNormal(int signal, int subtype, int fromHead) const;
    int routeClearedTo(int signal, int to, bool callOn, int &waitSection) const;
    bool requestStop(int signal, int &train) const;
    // Per head; evaluated again after a step that changed reservations or
    // switches.
    std::vector<int> headAspect;
    std::vector<int> headDraw;
    unsigned long long drawChanges = 0;
    unsigned long long holdChanges = 0;
    unsigned long long standingChanges = 0;
    // Level crossings (task traffic 01), per crossing: its warning time and
    // minimum distance, how many trains hold it closed, a standing train
    // beside it, closed. The largest warning time and minimum distance
    // (how far around a train to look); the standing trains' changes last
    // looked at.
    std::vector<float> crossingWarning;
    std::vector<float> crossingMinimum;
    std::vector<int> crossingCount;
    std::vector<unsigned char> crossingStanding;
    std::vector<unsigned char> crossingClosed;
    unsigned long long crossingChanges = 0;
    unsigned long long crossingStandingAt = ~0ull;
    float crossingWarningMost = CrossingWarning;
    float crossingMinimumMost = CrossingMinimum;
    std::vector<int> crossingScratch;
    std::vector<int> crossingTouched;
    // Per train, when to look at its crossings again: once it has
    // travelled so far (-1 every step), or its route part or status changed;
    // whether it holds any. Most trains most steps have no crossing within
    // their reach: they cost a compare.
    struct CrossingCheck {
        double untilTravelled = -1.0;
        int part = -1;
        TrainStatus status = TrainStatus::Waiting;
        bool holding = false;
    };
    std::vector<CrossingCheck> crossingChecks;
    // When the crossings are looked at next (CrossingEvery).
    double crossingNext = -1.0;
    // Each step: the crossings each train holds (Open Rails' rule), then
    // which are closed.
    void stepLevelCrossings();
    // The crossings a train holds closed now, `before` those it held; how
    // far it may travel before any could be (0: none to skip, infinity:
    // until its part or status changes).
    void crossingsHeldBy(int train, const std::vector<int> &before, std::vector<int> &out, double &clear) const;
    // The crossings standing trains close.
    void standingCrossings();
    // A train's allowed speed now: the route's, its own, the limit at its
    // front and its last signal's.
    double allowedSpeedOf(int train) const;
    // Per section, holdChanges when its holder last changed; claims changed.
    std::vector<unsigned long long> heldStamp;
    unsigned long long claimChanges = 0;
    Work workDone;
    // Aspects are evaluated again where something changed: every head the
    // first time; signals cleared or given back; switches set (task 02,
    // phase 7, the scaling workloads).
    bool aspectsAll = true;
    bool aspectsReady = false;
    std::vector<int> dirtyGroups;
    std::vector<int> dirtyJunctions;
    // Task 11: sections whose holder changed that scripts read.
    std::vector<int> dirtySections;
    bool aspectsPending() const {
        return aspectsAll || !dirtyGroups.empty() || !dirtyJunctions.empty() || !dirtySections.empty();
    }
    // Kept from one evaluation to the next: each signal's next stop signal
    // (its NORMAL heads read it), each other head's (-2 not known); per
    // reader (a signal, or head h as -(h + 1); slot: signals, then heads)
    // the facing junctions on the way and the signal it reads; per
    // junction section the readers through it and the heads linked to it;
    // per signal its readers.
    std::vector<int> nextOfGroup;
    std::vector<int> nextOfHead;
    std::vector<std::vector<int>> facingOf;
    std::vector<int> readsFrom;
    std::vector<std::vector<int>> watchers;
    std::vector<std::vector<int>> linkedTo;
    std::vector<std::vector<int>> readers;
    std::vector<char> queued;
    // Signal scripts (task 05): per head, the signals and junction sections
    // its last run read beyond its signal's next stop signal (kept above);
    // per signal and junction section, the heads to run again when it
    // changes.
    std::vector<std::vector<int>> scriptSignals;
    std::vector<std::vector<int>> scriptJunctions;
    std::vector<std::vector<int>> signalScriptReaders;
    std::vector<std::vector<int>> junctionScriptReaders;
    // Task 11: per head, the signals whose state (cleared, local variables)
    // and the sections whose holder its last run read; per signal and
    // section, the heads to run again when that changes.
    std::vector<std::vector<int>> scriptStates;
    std::vector<std::vector<int>> scriptSections;
    std::vector<std::vector<int>> stateScriptReaders;
    std::vector<std::vector<int>> sectionScriptReaders;
    std::vector<Stretch> single;
    std::vector<int> claimedBy;
    // Per train and part: its stretches (stretch, its side) by where it
    // enters them.
    std::vector<std::vector<std::vector<std::pair<int, int>>>> stretchesOf;
    // Per train, what the frames need not see: the sections it holds in its
    // route's order (where it leaves each), and the next projected section
    // it would reserve on its part.
    struct Held {
        int section = -1;
        double enter = 0.0;
        double leave = 0.0;
        // Its way through it (ProjectedSection's forward and pinIn).
        bool forward = true;
        int pinIn = -1;
    };
    // Not yet reported waiting.
    static constexpr int Unreported = -100;
    struct Runtime {
        // Its route as it runs it: the plan's, a part changed where it took
        // a passing path (stops, waits and passing paths further on moved
        // with it).
        std::vector<RouteTrack> parts;
        // Where it reverses on each part short of its end (the plan's,
        // moved with a passing path); -1 the part's end.
        std::vector<double> reversalAt;
        // Where its run ends on its last part (the plan's endAt, moved with
        // a passing path); -1 the part's end.
        double endAt = -1.0;
        // Task 10: where its moves are shunting moves (the plan's, then the
        // player's shunting paths).
        std::vector<TrainPlan::ShuntRange> shunting;
        std::vector<Projection> ways;
        std::vector<std::vector<SpeedLimit>> limits;
        std::vector<StopPlan> stops;
        // Each stop's exit signal: an index in its part's stop signals, -1
        // none; its hold let go (dropHold).
        std::vector<int> exits;
        std::vector<bool> letGo;
        // Each stop's exit signal held or not (task 08: an Open Rails
        // timetable's train waits for it to clear before it leaves), -1
        // none.
        std::vector<int> exitSignals;
        // Its next follow point (`$follow`, task 08) not yet passed or let
        // go.
        size_t nextFollow = 0;
        // When its run ended (it reached its path's end), -1 not yet.
        double endedAt = -1.0;
        // Task 08, phase 8: when another train activated it (`$activated`),
        // -1 not yet; its delay as Open Rails keeps one (TTTrain.Delay: on
        // leaving a stop with times, how late; known once it has).
        double activatedAt = -1.0;
        double delay = 0.0;
        bool delayKnown = false;
        // Phase 9 (`$connect`): when it was put on its track (-1 not yet),
        // when it arrived at each stop (-1 not), and the connections it gave
        // up waiting for (stop, its index there): the other train too late.
        double placedAt = -1.0;
        std::vector<double> arrivedAt;
        std::vector<std::pair<int, int>> connectionsDropped;
        std::vector<WaitPlan> waits;
        std::vector<PassingPlan> passing;
        // Each passing path's own track: its track sections, sorted.
        std::vector<std::vector<int>> passingSections;
        // Each passing path's route part made once (until one is taken).
        struct Side {
            bool made = false;
            RouteTrack route;
            Projection way;
        };
        std::vector<Side> sides;
        std::deque<Held> held;
        size_t next = 0;
        // On its part's stop signals: the next whose block it has not
        // reserved, and the first its front has not passed.
        size_t nextSignal = 0;
        size_t passed = 0;
        // Its authority ends at a stop signal not cleared for it.
        bool endsAtSignal = false;
        // On its part's speed limits: the first its rear has not left.
        size_t limit = 0;
        // Physics: starting away from rest, until near its limit (Open
        // Rails' accelerating state).
        bool startingAway = false;
        // Whom it was last reported waiting for.
        int reported = Unreported;
        // Waiting for track: when it last tried (-1 not), and what the
        // holders and claims were then.
        double triedAt = -1.0;
        unsigned long long triedHold = 0;
        unsigned long long triedClaims = 0;
        // Its consist (task 07): its vehicles and what they make of it (its
        // length, performance, kind, rates, driving), as its plan has them
        // until they change (refreshConsist).
        std::vector<Vehicle> vehicles;
        unsigned int carsVersion = 0;
        double length = 0.0;
        Performance performance;
        bool passenger = false;
        float acceleration = 1.0f;
        float deceleration = 1.0f;
        Driving driving = Driving::Simple;
        // The standing train it attaches to (-1 none), or the living train,
        // and the route distance of the contact on its part.
        int attachTo = -1;
        int attachTrain = -1;
        double contactAt = 0.0;
        // Waiting point 60001 passed: it attaches to the next train
        // standing ahead and joins it; 60002: the stop signal it may pass
        // into an occupied block (a signal of the network, -1 none).
        bool uncondAttach = false;
        int permission = -1;
        // The stop signal at STOP it was let past into an occupied block
        // (permission, work, or phase 9's call-on toward the train it
        // attaches to or picks up): it leaves a stop with that exit signal
        // (-1 none; cleared as it departs or reverses).
        int letPast = -1;
        // The living train it last parted from (took or left cars, was cut
        // off from): a section they both stand in is shared, and it does not
        // attach to that train again until more than UncoupledApart away
        // (Open Rails' UncoupledFrom).
        int partedFrom = -1;
        // The trains put on the track with it one ahead of another (an Open
        // Rails timetable's `$create /ahead` chains, task 08 phase 9: three
        // EMUs stacked on one siding): sections any of them stand in are
        // shared, as with partedFrom.
        std::vector<int> placedWith;
        // Phase 9 (Open Rails' timetable shunting): trains still to attach
        // to it before it may start (`$attach`); the cars it is placed with
        // (`$detach /forms` naming it: their track in the cutting train's
        // way, rear first, and vehicles; who cut them, when), its `$attach`
        // and `$pickup` done, standing at its path's end waiting for the
        // train it attaches to.
        int attachesAwaited = 0;
        std::vector<RouteInterval> detachTrack;
        std::vector<Vehicle> detachVehicles;
        int detachedBy = -1;
        double detachedAt = -1.0;
        bool attached = false;
        bool pickedUp = false;
        bool transferred = false;
        bool awaitsAttach = false;
        // The train that joined it after 60001 and runs again with the cars
        // it next cuts off (Open Rails' incorporated train), -1 none.
        int carries = -1;
        // Cars it parted from (its own cut off, or a train it parted from)
        // standing ahead in a section they share: the route distance of
        // their near end on its part (-1 none), who they are (a train,
        // StandingConsist) and the section. Its authority ends there.
        double barrier = -1.0;
        int barrierBy = NoHolder;
        int barrierSection = -1;
        // Activity events (task 06), for a train location events look at:
        // where their points lie on its parts (the event, the part, the
        // route distance; sorted by event), and in the step being taken the
        // stretches its front covered and where it came to rest (part, from,
        // to).
        bool watched = false;
        struct Spot {
            int event = -1;
            int part = 0;
            double at = 0.0;
        };
        std::vector<Spot> spots;
        // Task 10: its own route, kept while it runs the player's shunting
        // path (null: not shunting): its parts and what hangs on them.
        struct OwnRoute {
            std::vector<RouteTrack> parts;
            std::vector<double> reversalAt;
            double endAt = -1.0;
            std::vector<TrainPlan::ShuntRange> shunting;
            std::vector<Projection> ways;
            std::vector<std::vector<SpeedLimit>> limits;
            std::vector<StopPlan> stops;
            std::vector<WaitPlan> waits;
            std::vector<PassingPlan> passing;
            std::vector<Side> sides;
            std::vector<std::vector<int>> passingSections;
            std::vector<Spot> spots;
            std::vector<double> arrivedAt;
            size_t nextFollow = 0;
            int part = 0;
        };
        std::shared_ptr<OwnRoute> ownRoute;
        struct Covered {
            int part = 0;
            double from = 0.0;
            double to = 0.0;
        };
        std::vector<Covered> swept;
        std::vector<Covered> rests;
        // Driven (task driving 02): its cars, models and outputs; null for
        // a train the AI drives.
        std::shared_ptr<Driven> drivenState;
        // Heard (task sound 02): its shadow; null when not heard.
        std::shared_ptr<Shadow> shadowState;
        // The level crossings it holds closed (task traffic 01).
        std::vector<int> crossingsHeld;
        // Its people at the stop it stands at (task humans 06): when it
        // arrived, its passenger doors on a side; a driven train's doors
        // open so many seconds, and when last looked at.
        double peopleArrived = -1.0;
        int peopleDoors = 0;
        double doorsOpenSeconds = 0.0;
        double doorsClock = -1.0;
    };
    std::vector<Runtime> runtime;
    // Those left behind at each platform (StopPlan::platformKey), waiting
    // for the next train there (task humans 06).
    std::map<int, int> platformWaiting;
    // Driving (task driving 02): the run's step, the driven train, a
    // collision.
    double stepSeconds = MaxStep;
    // The trains driven, in train order (task server 06).
    std::vector<int> driven;
    Collision crash;
    // The run's loco scripts, made on the first takeover of a scripted loco.
    std::shared_ptr<LocoScripts> scripts;
    // Commands for a train to be driven before it is taken over (it is not
    // on the track yet, or the run has not stepped): given to it then; by
    // train.
    std::map<int, std::vector<std::pair<int, Message>>> drivenPending;
    void takeOver(int train);
    // A train's vehicles' models, air brakes and pipes set up as it stands
    // (driven or heard), its scripts' from `scripts`.
    void setUpVehicles(int train, Driven &d, const std::shared_ptr<LocoScripts> &scripts);
    // Its control group from its cab (task driving 10): the vehicles its
    // cab's unit works, joined to it by control lines and of its family
    // (.fiz or ENG), not cut out in the consist; the other locos offline.
    void setUpControl(int train, Driven &d) const;
    // A driven or heard train's vehicles over `dt`: their models, the
    // control line, the air brakes and the pipes, their cars as they are;
    // the forces on each car in `d`.
    void stepVehicles(int train, Driven &d, double dt);
    // Its steam heating (task driving 06) every SteamHeating::Step, its
    // values written then: `air` the outside air (°C).
    void stepHeating(int train, Driven &d, double dt, double air);
    // Heard trains: which (by train), their scripts, the last version given.
    std::vector<char> heard;
    std::shared_ptr<LocoScripts> shadowScripts;
    unsigned long long shadowSerial = 0;
    // The heard trains' shadows made, dropped and stepped at `t`.
    void stepShadows(double t);
    void stepShadow(int train, double t);
    // A heard train passing a horn waiting point (its value) at `t`.
    void shadowHorn(int train, int value, double t);
    // The run's step changed from now on (a train driven: DrivenStep; left:
    // its input's), its whole steps counted from now.
    void setStepLength(double seconds);
    // Played in real time (setRealTime).
    bool playing = false;
    // The step as the run is now: a driven train's DrivenStep, played in
    // real time RealTimeStep, else the input's (none longer than the
    // input's).
    void chooseStep();
    void advanceDriven(int train, double from, double to);
    void drivenStops(int train, double t);
    void drivenReversal(int train, double t);
    // A driven train's part of its track ahead (task explore 07): its
    // projected speed, its reverser's direction, its gradient.
    void drivenAhead(int train, TrackAhead &out) const;
    // Task 10: the player's shunting path (command's `shunting`): planned
    // from where the driven train stands and put in as its moves, its own
    // route kept; ended, back on its own route where it is on it (false:
    // it is not, the train staying on the shunting path's end).
    void shuntingCommand(int train, const Message &message);
    bool startShunting(int train, int node, double distance, QString &why, double &metres, int &reversals);
    bool endShunting(int train);
    void drivenContact(int train, double t);
    bool drivenEnds(int train, std::vector<TrackPose> &fronts, std::vector<TrackPose> &rears) const;
    // Trains another one's `$activate` starts (task 08, phase 8).
    std::vector<int> activated;

    // All trains from `now` on by one step.
    void stepOnce();
    // A train's consist worked out again from its vehicles (task 07).
    void refreshConsist(int train);
    // Standing trains (task 07): the sections under one (marked standing
    // there, held where free); a section a train gives back (to the
    // standing train under it, else free); whether a train attaches to a
    // standing train ahead `gap` metres away; the contact's route distance
    // on its part (-1 not on it); whether the standing train is on its
    // part behind `rear`.
    void holdStanding(int standingTrain);
    void freeSection(int section, int releasing = -1);
    bool attaches(int train, int standingTrain, double gap);
    double contactOn(int train, int standingTrain) const;
    bool behind(int train, int standingTrain, double rear) const;
    // The standing trains in a section (several may stand in one: cars set
    // out beside others, task 07); the nearest of them ahead of a train on
    // its part (-1 none) and its contact; whether a standing train lies on
    // a train's part beyond route distance `from`.
    std::vector<int> standingIn(int section) const;
    int standingAhead(int train, int section, double *contact = nullptr) const;
    bool onPart(int train, int standingTrain, double from) const;
    // Living trains (task 07): the track a train stands on (its rear to its
    // front, its way); whether a train attaches to the living train `other`
    // `gap` metres ahead (Open Rails' AI); the contact with it on the
    // train's part (-1 none); whether `other` stands in a section (its
    // front's or rear's, or any).
    std::vector<RouteInterval> trackOf(int train) const;
    bool attachesTrain(int train, int other, double gap);
    double contactWith(int train, int other) const;
    bool endIn(int other, int section) const;
    bool holds(int train, int section) const;
    // At the contact with a living train: cars taken or left (both go
    // on), or the train joins it (Open Rails' CoupleAI).
    void coupleTrain(int train, double time);
    // A train's vehicles from its front backwards, and set so.
    std::vector<Vehicle> fromFront(int train) const;
    void setFromFront(int train, std::vector<Vehicle> vehicles);
    // The train's front went past its part's end over `away` (track from
    // `contact` on, its way): the part goes on over it.
    void extendPart(int train, const std::vector<RouteInterval> &away, double contact);
    // The train carried along since 60001 runs again with the cars `from`
    // cut off (their track and vehicles in `from`'s way, rear first),
    // where its own path finds them; false where it does not.
    bool revive(int train, int from, const std::vector<RouteInterval> &track, const std::vector<Vehicle> &vehicles,
                double time);
    // Open Rails' state of a block a train asks a signal for (sections
    // [from, to) of its way): when OCCUPIED (each section another train or
    // a standing train holds is one it stands in, the train there at rest
    // or running the same way, the switches set for this train), the first
    // such section; else -1 (free, or obstructed: reserved for another
    // train, one running the other way, a switch set against it).
    long occupiedFrom(int train, size_t from, size_t to) const;
    // A signal's NORMAL heads: their least restrictive aspect above STOP
    // (a train may go in); it is STOP_AND_PROCEED or RESTRICTING with a
    // speed reduction (OR_NOSPEEDREDUCTION not set).
    bool permissive(int signal) const;
    bool restricted(int signal) const;
    // A signal is no longer cleared (for an occupied block or not).
    void unclear(int signal);
    // At the contact: the standing train's cars taken (the train goes on),
    // or the train joins it (an AI train at its path's end).
    void couple(int train, double time);
    // Cars cut off the train: keeping `keep` cars from its front (in the
    // direction of travel) or from its rear; the others a standing train
    // where they stand. False when the kept part would have no engine.
    bool cut(int train, int keep, bool keepFront, double time, bool needsEngine = true);
    // Phase 9: Open Rails' timetable `$detach` (its portion chosen on the
    // train's cars from the front; the cars standing, or placed as the
    // train they form); its partner for `$attach` or `$pickup` (a train, or
    // StandingConsist for `/static`), -1 none; a standing train's cars
    // gone from the track.
    void detach(int train, const TrainPlan::Detach &what, double time);
    bool shuntsWith(int train, int other) const;
    // How far ahead of the train's front the other train's nearer end is:
    // on its route, or just beyond its route's end on the same track node;
    // -1 not there.
    double gapTo(int train, int other) const;
    // A train put on its track may stand beside `other`, standing at rest
    // in a section it would stand in, the two not overlapping (Open Rails'
    // CanPlaceTrain); then they share the sections both stand in.
    bool placesBeside(int train, int other) const;
    void removeStanding(int standingTrain);
    // The train on its route where both ends of `track` (cars, rear first,
    // in another train's way) lie on one of its parts, from its present
    // part on: its part, front and vehicles set; false where none.
    bool placeOnCars(int train, const std::vector<RouteInterval> &track, const std::vector<Vehicle> &vehicles);
    // The track of a route part between two route distances, in the
    // route's order.
    static std::vector<RouteInterval> slice(const RouteTrack &part, double from, double to);
    // A train's route part again after it changed (projection, limits,
    // stretches, exits, event places).
    void reprojectPart(int train, int part);
    // Activity events (task 06): checked after a step as Open Rails checks
    // them each frame, events firing one after another (each at most once)
    // until none does; whether an event's condition holds now (the train
    // it looked at, and whether the player's stood in for its triggering
    // train); its outcomes (true when the activity ends); a waiting train
    // restarted.
    void checkEvents();
    bool holds(int event, int *by, bool *standIn) const;
    // A train on the track (an AI train gone at its path's end is not).
    bool onTrack(int train) const;
    // The train a location event looks at now (its triggering train once
    // started, else the player's), -1 none; whether that is the player's
    // standing in.
    int lookedAt(const EventPlan &plan, bool *standIn) const;
    // That train's front within the event's radius in this step: at any
    // moment, or standing (brought to rest, or standing at its end).
    bool isNearEvent(int event, int train, bool standing) const;
    // What the events not fired met in this step (EventState's why fields).
    void noteMisses();
    // The event can still fire: active, not fired (or reversible and
    // enabled again), the activity not ended.
    bool wanted(int event) const;
    bool actOn(int event);
    void restart(int train, int event);
    // Where the events a watched train may trigger lie on one of its parts
    // (again when the part changes).
    void findSpots(int train, int part);
    // Its front moved over [from, to] on its current part in this step.
    void sweep(int train, double from, double to);
    // Its front, or its rear, within the siding (the event's).
    bool inSiding(const EventPlan &plan, int train) const;
    bool inSiding(const EventPlan &plan, const Standing &consist) const;
    // One train from `from` to `to` (seconds after midnight, at most
    // MaxStep apart), once it has started.
    void advance(int train, double from, double to);
    // A train due by `to` takes its place: its whole length on track no one
    // else holds, else it waits.
    void start(int train, double from, double to);
    // A single-track stretch it would stand in at its start is claimed for
    // another train, or the other is in it: who.
    bool startClaimed(int train, int *blocker) const;
    // When a train is put on its track: its start, its create time, or when
    // the train it is formed of ended (task 08); never while that one runs.
    double placeTime(int train) const;
    // Task 08, phase 8: trains another one's `$activate` starts (when it
    // starts, arrives at or leaves stop `stop`, or ends: `when`); a train's
    // delay now (Open Rails: the last stop's, or more once its next stop's
    // booked arrival has passed), false not known; its top speed now
    // (`$cruise` while not later than `$maxdelay`); a `$forms` train's
    // vehicles from the train it is formed of; where a `$create /ahead`
    // train's front stands.
    void activate(int train, TrainPlan::Activation when, int stop, double t);
    bool delayOf(int train, double t, double &delay) const;
    float topSpeedOf(int train, double t) const;
    void takeFormingVehicles(int train);
    // Phase 9 (Open Rails' StartFromAITrain): a train formed of another's
    // vehicles (`$forms`) stands where that one stands, its front at that
    // one's front or rear where its first part passes there; else at its
    // own start.
    void placeWhereFormed(int train);
    // Puts the train on part `part` at `front`, its next stop and waiting
    // point the first ones ahead.
    void placeAt(int train, int part, double front);
    bool aheadFront(int train, double &front) const;
    // Its run begins (at its start time, on its track): at its first station
    // when it stands there, else running.
    void beginRun(int train, double t);
    // Its people as it arrives at a station stop (task humans 06): those
    // waiting (with those left there before), getting off; an AI train
    // (`hold`) stands until they are through, at most MostBoardingHold past
    // its time. As it leaves: who got on in the time its doors were open,
    // who is left behind (they wait at the platform for the next train).
    void passengersArrive(int train, int stop, double t, bool hold);
    void passengersLeave(int train, double t);
    // Task 08's `$follow`: the first of projected sections [from, to) the
    // train must not take yet, the train it follows not having passed it
    // (-1 none); follow points it need not wait at are let go.
    long followWait(int train, size_t from, size_t to);
    // Standing at a station: its exit signal is next and shows STOP while
    // it waits for it (task 08).
    bool waitsAtExit(int train) const;
    // Where its run on the part it is on ends: the part's end, or on its
    // last part its path's end short of that (phase 9, endAt).
    double runEnd(int train) const;
    // The train it waits for at its path's end to couple to (`$attach` not
    // done yet), -1 none.
    int awaitedPartner(int train) const;
    // Phase 9: a train standing in the section where a train's path with a
    // `$transfer` naming it ends waits for that transfer (Open Rails'
    // NeedTrainTransfer); not on its track yet, where it would stand.
    bool awaitsTransfer(int train) const;
    // Each train's trains with a `$transfer` naming it.
    std::vector<std::vector<int>> transferers;
    // Standing at its stop `stop` (phase 9, `$connect`): true while it waits
    // for a connecting train on its way; `heldUntil` raised to when it may
    // leave after those that arrived.
    bool connectionWait(int train, int stop, double now, double &heldUntil);
    void record(double time, int train, TrainEvent::Kind kind, int index = -1);
    // Reservation (task 02): the sections under a train standing at its
    // start, all or nothing; the track ahead up to its lookahead, a section
    // (with the junctions before it and the crossings on it) at a time;
    // giving back what its rear has left, or everything.
    bool occupy(int train);
    void extendAuthority(int train);
    void releaseBehind(int train);
    void releaseAll(int train);
    // Reserves projected sections [from, to) for the train: holds them,
    // sets their junctions its way.
    void take(int train, size_t from, size_t to);
    // How many stop signals from `first` on it may clear (Open Rails' legacy
    // and Open Rails modes of SignalNumClearAhead).
    size_t clearable(const Projection &way, size_t first) const;
    // Where a reservation unit from projected section `from` ends (before
    // `stop`): a track section with the junctions before it and the
    // crossings on it.
    size_t chunkEnd(const std::vector<ProjectedSection> &way, size_t from, size_t stop) const;
    // Its stops' exit signals (on their parts as they are now); whether the
    // stop signal at `signal` on its part is one held for a stop ahead.
    void findExits(int train);
    bool heldAtStop(int train, size_t signal) const;
    bool holdDroppable(int train, size_t signal) const;
    bool dropHold(int train, size_t signal);
    // The heads' aspects and draw states (task 02, section 6), where they
    // may have changed.
    void evaluateAspects();
    void clearedChanged(int signal);
    // A section's holder changed: the signals not cleared for a train whose
    // fixed route has it run their scripts again (their block state).
    void blockChanged(int section);
    // A signal not cleared for a train (Open Rails' getBlockState_notRouted):
    // on its fixed route, occupied by a train going its way or standing
    // cars, BLOCK_OCCUPIED; by one coming the other way, JN_OBSTRUCTED;
    // else clear. Without a fixed route (a junction or crossing in its
    // block), JN_OBSTRUCTED.
    int unroutedBlockState(int signal) const;
    // Whether `next` is a signal's next NORMAL signal as Open Rails takes
    // it: for a signal cleared for a train, the one its cleared route ends
    // at (Open Rails' sigfound): on the train's way (its last part) or
    // ending the track section the way ends in; none when the way ends
    // before a junction or track end. Else (a part ending at a reversal,
    // which Open Rails runs on past the reversal point; a signal not
    // cleared) the next along the switches.
    bool nextOnClearedRoute(int signal, int next) const;
    // The last track section of a way ends at a signal facing it (Open
    // Rails' route holds whole track sections, cut at NORMAL heads).
    bool wayEndsAt(const Projection &way, int signal) const;
    // That signal, -1 none (task 11).
    int wayEndSignal(const Projection &way) const;
    // Task 10 (the signal scripts' SHUNTING_PATH()): the signal is cleared
    // for a train and stands in one of that train's shunting ranges on its
    // present part.
    bool shuntingPath(int signal) const;
    bool shuntingAt(int train, int part, double at) const;
    void switchChanged(int junction);
    // The stretches of each pair of trains; those of two trains' parts.
    void findStretches();
    void addStretches(int a, int pa, int b, int pb);
    // The junction section a route reaches within a metre of a route
    // distance, from index `start` (the way's size: none); the way indices
    // of the main route through the loops a train's passing paths on a part
    // go round, where it fits on them.
    size_t junctionNear(const std::vector<ProjectedSection> &way, double at, size_t start) const;
    // `usedByOther`: the other train passes that section (a passing path on
    // its track is no place to pass it).
    void loopsOf(int train, int part, std::vector<char> &marks, const std::function<bool(int)> &usedByOther) const;
    // A train's stretches on its current part again (its route changed),
    // keeping claims on the same track.
    void refreshStretches(int train);
    // Whether the train may go on into projected sections [from, to), as
    // mayEnter, without claiming; who it would wait for.
    bool enterable(int train, size_t from, size_t to, int *blocker) const;
    // Open Rails' path-based passing paths (task 02, section 5): where the
    // unit about to be reserved holds the junction a passing path leaves the
    // route by and the main route through to where it rejoins is claimed for
    // an opposing train or held (a train, a standing consist), the passing
    // path is taken when it is free.
    enum class Passing { None, Taken, Wait };
    Passing choosePassing(int train, size_t from, size_t to);
    void takePassing(int train, size_t index);
    // Whether the train may go on into projected sections [from, to): any
    // stretch it enters there is claimed for it unless the other train is in
    // it or has claimed it (then it waits for that train).
    bool mayEnter(int train, size_t from, size_t to);
    // The other train has left the stretch behind (or has gone).
    bool passed(const Stretch &stretch, int side) const;
    // The speed a stop signal gives a train passing it: its least
    // restrictive NORMAL head's aspect's; negative none.
    float signalSpeedOf(int signal) const;
    // The speed a train may have at the end of a step from `v` over `dt` to
    // come down to `target` within `distance` at deceleration `d` (exact on
    // the braking curve).
    static double brakingSpeed(double v, double dt, double d, double distance, double target);
    // When a train ready to leave a station at `ready` leaves: rounded up
    // to the input's departure step.
    double departureAt(double ready) const;
    // Physics driving: the acceleration at full power at speed `v` (the
    // engines' force, limited by their power, less the train's resistance
    // and the gradient under it), m/s².
    double fullAcceleration(int train, double v) const;
    // Its engines' force at full power at speed `v` (N; 0 not known).
    double fullForce(int train, double v) const;
    // Physics driving: the speed a train may have at the end of a step from
    // `v` over `dt` to stop at a target of kind `kind` `distance` ahead,
    // where its limit is `limit`.
    double stoppingSpeed(int train, double v, double dt, double distance, StopKind kind, double limit) const;
    // A Blocked event, once for each holder it waits for.
    void blocked(int train, double time);
    // Rings of trains each waiting for track the next one holds.
    void findDeadlocks(double time);
    // Its marks: each train's last walk (findDeadlocks follows each chain of
    // waiting trains once a step, without allocating), and the walks so far.
    std::vector<unsigned long long> deadlockMarks;
    unsigned long long deadlockWalks = 0;
};

}
