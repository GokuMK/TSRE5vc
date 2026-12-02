#pragma once
#include <QElapsedTimer>
#include <QMap>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <memory>
#include <vector>
#include <tsre/environment/WorldClock.h>
#include <tsre/sim/SimulationFrame.h>
#include <tsre/traffic/LevelCrossings.h>
#include <tsre/world/objects/SignalLights.h>

class Activity;
class ActivityEvent;
class Consist;
struct MapLabel;
class GameObj;
class QThread;
class RenderQueue;
struct MapFeatures;

namespace Sim {

class DrivingKeys;
class SimulationLink;
struct RunOptions;

// The simulation's view on the main thread (task simulation 01, sections 6
// and 7; task server 04): it starts and commands a run through its link to
// the session that owns it (SimulationSession: the input, the host on its
// own thread, the run's state), takes the frames and events, and shows the
// trains (3D, map, the Timetable window's states). While a simulation
// exists (from start until Stop; Pause keeps it) the activity's data is not
// edited (ActivityNotifier::editingLocked), the world's clock is the
// simulation's (WorldClock's source), and so are the signals' lights and
// the level crossings' states.
class SimulationController : public QObject, public WorldClock::Source, public SignalLights::StateSource,
                             public LevelCrossings::StateSource {
    Q_OBJECT
public:
    // Speeds offered, simulated seconds a second; 0 as fast as possible.
    static const std::vector<double> &Speeds();

    static SimulationController *instance();
    ~SimulationController() override;

    // The session's side the view uses (task server 05): a server's run's
    // while a client is connected, a local session's otherwise (null); any
    // run shown is stopped first.
    void useLink(std::unique_ptr<SimulationLink> link);
    // This view controls the run (start, play, pause, speed, run to, reset,
    // stop): a local run, not a server's (its console runs it).
    bool controlsRun() const;
    // The link in use (the checks: a server's run's bytes, its options).
    SimulationLink *linkInUse() const { return link.get(); }

    bool exists() const;
    // The run the view shows (its id: a reset or a start makes a new one;
    // the player's characters are of a run, task characters 02).
    unsigned int shownRun() const { return viewRun; }
    // Running or running to a time, as last asked (or as the host ended a
    // run to a time).
    bool runs() const;
    // The activity simulated, or none.
    Activity *activity() const { return current; }
    // A simulation of this activity exists: its trains are drawn where the
    // simulation has them, not at their starts.
    bool shows(const Activity *activity) const { return exists() && activity == current; }

    // A simulation of the activity, its input made from the editor's data
    // now, paused at its start; the world's time of day set to the start.
    // False, with why, when it has no train to run.
    // With `driving`, the player's train driven from its start (task driving
    // 02: Drive beside Play); false, with why, when no engine drives it.
    bool start(Activity *activity, QString *error = nullptr, bool driving = false);
    // The same with the run's options given (task explore 04: a walking
    // run with no trains).
    bool start(Activity *activity, const RunOptions &options, QString *error = nullptr);
    // Runs at the speed (starting a simulation of `activity` when none
    // exists); false when one cannot start.
    bool play(Activity *activity, QString *error = nullptr);
    void pause();
    void setSpeed(double speed);
    double speed() const;
    // As fast as possible up to a time of day (seconds), then paused there;
    // a time before the simulation's is reached again from the start.
    bool runTo(Activity *activity, int timeOfDay, QString *error = nullptr);
    // A run's time as runTo, in seconds with fractions (a capture's step
    // between two frames, task renderer 38); false without a simulation.
    bool runToSeconds(double time, QString *error = nullptr) { return runToTime(time, false, error); }
    // The trains placed as the view's frame has them now (a capture's tick:
    // a camera riding one follows it before the paint).
    void placeViewTrains() const { placeTrains(); }
    // The simulation's time a run to a time of day goes to: the next day's
    // when it is before the run's start (an activity running past midnight).
    double timeOfRunTo(int timeOfDay) const;
    // A new input from the editor's data, back at the start, running on
    // when it ran.
    void reset();
    void stop();
    // Stopped, and what it kept of the route forgotten (its platform sides,
    // by TDB item: a route left, task editor 10).
    void forgetRoute();

    // Driving (task driving 02). Runs the activity with its player's train
    // (a timetable's chosen one) driven from its start (Drive beside Play).
    bool playDriving(Activity *activity, QString *error = nullptr);
    // A train taken over from the AI (Drive beside Follow; one not yet on
    // the track once it is): the run's step 0.01 s, the train coasting on
    // as the AI left it. False, with why, when no engine drives it.
    bool drive(int train, QString *error = nullptr);
    // The driven train given back to the AI (Leave driving).
    void leave();
    // An engine of the train can drive it.
    bool drivable(int train) const;
    // A server's run's crews (task server 06): who drives which train, its
    // cab shared or not; none locally. This player's train's cab shared or
    // not (its crew's first player).
    std::vector<Crew> crews() const;
    void share(bool shared);
    // A train's crew (train -1 for none); its players' names, joined
    // ("jan, ola"), empty for none.
    Crew crewOf(int train) const;
    QString drivers(int train) const;
    // The train driven (the latest frame's), -1 none; its vehicles' values,
    // null before it is on the track.
    int driven() const;
    std::shared_ptr<const DrivenFrame> drivenValues() const;
    // A message to the driven train: its cab's, or a vehicle's.
    void command(const QString &name, const MessageValue &value, int vehicle = -1);
    // This player's character's command (task characters 04), to the run's
    // keeper of characters; and its state there as the frame the view shows
    // has it (false none: before the keeper took it, or a server's run until
    // task server 07).
    void character(const CharacterCommand &command);
    bool characterState(int slot, CharacterState &out) const;
    // The player this view is (its characters' owner in the frames): alone
    // the local player, empty; a server's client its user (task server 07).
    QString player() const;
    // Task 10: the player's shunting path: the driven train (standing) to a
    // place on a vector node, planned and run by the simulation (its answer
    // shown on the map); ended, back on its own route where it is on it.
    // Whether it runs one, as the simulation last answered.
    void shuntTo(int node, double distance);
    void endShunting();
    bool drivenShunting() const { return shuntingNow; }
    // The driven train's messages since the last call (by vehicle); its
    // and the heard trains' sound triggers played on their cars (the views
    // take them each tick).
    std::vector<std::pair<int, Sim::Message>> takeDrivenMessages();
    // The driven train's keys (task driving 07): its consist takes the
    // view's keys with them while the camera rides it.
    DrivingKeys &drivingKeys() const { return *keys; }

    std::shared_ptr<const SimulationInput> input() const { return in; }
    // The latest frame, from the host's mailbox (the views draw it each
    // time); an empty one when none exists.
    std::shared_ptr<const SimulationFrame> frame() const;
    // The frame the views show: the one the view's last tick pinned, so the
    // camera riding a train and the train drawn come from the same frame
    // while the host publishes newer ones; the latest when none is pinned.
    std::shared_ptr<const SimulationFrame> viewFrame() const;
    // Pinned with the time of the view's tick: the trains are drawn moved on
    // to it from the frame's stepped state (placeTrains, drawnAhead).
    void pinViewFrame();
    void unpinViewFrame() { pinnedFrame.reset(); }
    // How far a train is drawn ahead of where the view's frame has it
    // (metres along its way): the time since the frame's stepped state, up
    // to the view's tick, at its speed and acceleration.
    double drawnAhead(int train) const;
    // The metres a train's frame is moved on by at `atNs` (SteadyNs).
    static double aheadAt(const SimulationFrame &frame, const TrainFrame &train, long long atNs);
    // The run's events so far, in order.
    const std::vector<TrainEvent> &events() const { return history; }
    // Milliseconds the input took to make.
    qint64 inputMilliseconds() const;
    // The sequence number of the last command sent.
    unsigned long long lastCommand() const;
    // Waits until the host has taken command `seq` (tests); false after
    // `ms` milliseconds. The frame and events are taken (poll).
    bool waitFor(unsigned long long seq, int ms);
    // Takes the latest frame and the events (a timer does, about ten times a
    // second).
    void poll();

    // The simulated train of an editor train: the player's, or an AI
    // train's place in the activity's traffic; -1 when it is not simulated.
    int trainOf(bool player, int traffic) const;
    // The train chosen in the Timetable window (outlined), and the one the
    // camera follows; -1 none.
    int chosen() const { return chosenTrain; }
    void choose(int train);
    int followed() const { return followedTrain; }
    void follow(int train);
    // Follows a train from when it is put on the track (the user,
    // 2026-10-22): one not there yet, the simulation as fast as possible
    // until the step it is (created, ready to start), then on at the
    // speed; not there FollowWithin after its start time (late, waiting
    // to be formed or activated, its track held), paused there with Follow
    // kept, its state saying why. False when there is no such train or the
    // run cannot be asked.
    bool followFromStart(int train, QString *error = nullptr);
    static constexpr double FollowWithin = 900.0;
    // A train's centre and the way it heads (unit, in the camera's space):
    // tile x, tile z (the camera's), x, y, z; its length; false when not on
    // the track.
    bool trainPlace(int train, int *tile, float *position, float *heading, float *length = nullptr) const;
    // Where a train begins: its first vehicle's front (its last one's rear
    // when it runs reversed), as trainPlace's centre, and that vehicle's
    // place in it; false when not on the track.
    bool trainHead(int train, int *tile, float *position, int *vehicle = nullptr) const;

    // The world's clock while a simulation exists (WorldClock::Source): the
    // simulation's time of day and date (days from the world's date at
    // start) and how fast it runs now (0 paused). A run as fast as possible
    // leaves the world at the time it had until the run pauses. Setting the
    // time runs to it on the day shown (from the start again when it is
    // earlier), running on after when it ran.
    void clockNow(double &hours, QString &date, double &rate) const override;
    // The world's time following a run as fast as possible too (explore
    // mode's wait, task explore 06: a time-lapse, the sun and the light
    // moving): the simulation's time each frame, its speed reported as 0
    // (the clouds do not try to follow). Off by default.
    void setWorldFollowsFastRuns(bool on) { worldFollowsFast = on; }
    bool worldFollowsFastRuns() const { return worldFollowsFast; }
    bool clockRunning() const override { return runs(); }
    double clockSpeed() const override { return speed(); }
    void setClockRunning(bool on) override;
    void setClockSpeed(double secondsPerSecond) override { setSpeed(secondsPerSecond); }
    void setClockTime(double hours) override;
    void setClockDate(const QString &date) override;
    // The heads' draw states for their lights, from the frame taken last.
    unsigned long long stateSerial() const override;
    int drawStateOf(int item) const override;
    // The level crossings' states (task traffic 01), from the frame taken
    // last.
    unsigned long long crossingSerial() const override;
    bool crossingClosed(int trackItem) const override;
    // The seconds cars and crossings move in a view's frame of
    // `viewSeconds` (task traffic 01, decided 2026-11-12): while a
    // simulation exists, as the run goes (none paused, the frame's time at
    // its speed; up to TrafficStepMost running as fast as possible); else
    // the view's.
    double trafficSeconds(double viewSeconds);
    static constexpr double TrafficStepMost = 1.0;

    // What a train is doing ("running 72 km/h", "at Settle until 08:31"),
    // and an event as the Timetable window lists it.
    QString stateText(int train) const;
    QString eventText(const TrainEvent &event) const;
    // The activity's event of the input's event `event`, or null; its
    // message ("" none).
    const ActivityEvent *activityEvent(int event) const;
    QString messageOf(int event) const;
    // Messages of the activity's events that fired (task 06), on the map
    // beside the train that fired them (the player's train for events of no
    // train) for MessageMs, the latest of each train; what tells they have
    // changed (shown or gone).
    static constexpr qint64 MessageMs = 10000;
    void messageLabels(std::vector<MapLabel> &out) const;
    unsigned long long messagesVersion() const;
    // A train as the Timetable window names it ("Local 09:30"); a section's
    // holder (a train, a standing consist).
    QString trainName(int train) const;
    QString holderName(int holder) const;
    // A signal of the network as the editor names it (its TDB item); why a
    // train waits ("at signal 1234: the track beyond is held by ...").
    QString signalName(int signal) const;
    QString waitText(WaitFor waitFor, int signal, int holder) const;
    QString statusText() const;

    // The simulated trains in 3D, with the ids of the trains at their starts
    // (Activity::pushRenderItems), and the standing trains (task 07: drawn
    // in place of the activity's loose consists, not picked); on the map, a
    // train's vehicles (all trains' and the standing trains' for -1).
    void pushRenderItems(RenderQueue &queue, float *playerT, int renderMode);
    void getMapFeatures(MapFeatures &vehicles, int tileX, int tileZ, int train = -1) const;
    // The 3D and map id of a train: SelectionIdCodec::activityService's;
    // the train with an id, -1 none.
    int serviceId(int train) const;
    int trainOfService(int serviceId) const;

    // The trains as the editor's consists: a copy of each train's consist,
    // its vehicles placed where the latest frame has them (the simulation
    // only sends frames; the copies are made and placed here, on the main
    // thread); null for a train not yet on the track. Drawn, picked,
    // shown in the properties and ridden by the camera as consists are;
    // gone at Stop, a reset or a new start (trainsRemoving first).
    Consist *consistOf(int train) const;
    // The standing trains' consists (task 07), null for one gone.
    Consist *standingConsist(int standingTrain) const;
    // What changes whenever a frame's cars do (recordedCars).
    static unsigned long long carsSerial(const SimulationFrame &frame);
    size_t standingCount() const;
    // The train whose consist it is, -1 none.
    int trainOfObject(const GameObj *object) const;
    // The trains near the camera (its tile and place, in the camera's
    // space), each tick, `seconds` passed: within 1,500 m their shadows run
    // (tasks sound 02, driving 05: their sounds and their exhaust), and with
    // sound on their sounds are updated; further away silenced.
    void updateTrainsNear(float seconds, int tileX, int tileZ, const float *position);
    // A train's throttle and brake (0 to 1) for its sounds, from its speed
    // and acceleration, as TSRE's stand-in driver gives them (PlayDriver).
    static void SoundControls(float speed, float acceleration, float maxAcceleration, float maxDeceleration,
                              float &throttle, float &brake);

signals:
    // Started, paused, running, stopped.
    void stateChanged();
    void frameUpdated();
    // Events from `first` on in events().
    void eventsAdded(int first);
    void choiceChanged(int train);
    void followChanged(int train);
    // A train driven or given back (task driving 02); -1 none.
    void drivenChanged(int train);
    // The trains' consists are about to go: the camera, selection and
    // properties let go of them.
    void trainsRemoving();

private:
    SimulationController();
    // The session's side the view sends its commands through and takes the
    // run from (here a session in this process).
    std::unique_ptr<SimulationLink> link;
    Activity *current = nullptr;
    // The run shown (the link's id when the view took it on), its input as
    // the link gives it, the latest frame taken and the run's events.
    unsigned int viewRun = 0;
    std::shared_ptr<const SimulationInput> in;
    std::shared_ptr<const SimulationFrame> latest;
    std::vector<TrainEvent> history;
    QTimer pollTimer;
    int chosenTrain = -1;
    int followedTrain = -1;
    // Task 10: the driven train runs a shunting path (its answers).
    bool shuntingNow = false;
    void shuntingAnswer(int train, const QString &answer);
    // The train driven as last told.
    int drivenTrain = -1;
    // The train this view's last Drive asked for (-1 after Leave): commands
    // go to it until the frames show it driven (task server 06).
    int askedTrain = -1;
    std::unique_ptr<DrivingKeys> keys;
    // The driven train's consist holds the keys, the others none.
    void giveKeys(int train) const;
    // Messages shown on the map: by train, its text and when it came (on
    // messageClock).
    struct Message {
        int train = -1;
        QString text;
        qint64 at = 0;
    };
    std::vector<Message> messages;
    QElapsedTimer messageClock;
    unsigned long long messageChanges = 0;
    // The events' states recorded last (EventResultStore), by run, and the
    // time then; recorded again when they change, and when the run pauses or
    // stops (the reasons read where the trains are then).
    unsigned int recordedRun = 0;
    unsigned long long recordedSerial = 0;
    // The cars as recorded (task 07): the standing trains' serial plus every
    // train's vehicles' version.
    unsigned long long recordedCars = 0;
    double recordedTime = -1.0;
    void recordEvents();
    // The world's date at start, and the simulation's time it shows (kept
    // while a run as fast as possible goes on).
    QString startDate;
    mutable double worldTime = 0.0;
    bool worldFollowsFast = false;

    // The view taken on to the link's run as it is now (a new run: its
    // start, a reset, a run to a time behind): the trains gone, the input,
    // no frame and no events yet. followRun does when the run is another.
    void beginRun();
    bool followRun();
    // The view's part of a start (the run's activity shown, the world's
    // clock, the signals' lights and the crossings the run's) and of a stop.
    void takeOn(Activity *activity);
    void letGo();
    // A run begun elsewhere (a server's) taken on.
    void takeLinkRun();
    // To `target` seconds (after midnight of the start day) as fast as
    // possible, from the start again when it is behind.
    // With `untilOnTrack`: stopped already when that train is on the track.
    bool runToTime(double target, bool thenRun, QString *error, int untilOnTrack = -1);

    // The trains' consists (consistOf), placed from `placedFrame`; whether
    // each was heard last time.
    mutable std::vector<std::unique_ptr<Consist>> consists;
    // Task 07: the vehicles' version each copy has (it is made again from
    // the train's vehicles when the frame's differs); the standing trains'
    // copies, made again whenever the standing trains change.
    mutable std::vector<unsigned int> consistVersions;
    mutable std::vector<std::unique_ptr<Consist>> standingCopies;
    // Doors at station stops (task shapes 12): the stop each train last
    // stood at and when it got there; the sides of the platforms found in
    // the world (by track item: 1 left, 2 right, as the world file's
    // PlatformData has them) and when one was last looked for in vain (ms
    // of a wall clock).
    struct DoorStop {
        int stop = -1;
        double arrived = 0.0;
        // Due, its platform's tile not loaded yet.
        bool pending = false;
    };
    mutable std::vector<DoorStop> doorStops;
    mutable QHash<int, int> platformSides;
    mutable QHash<int, qint64> platformMisses;
    // The train's doors open on its left and right (the way it runs) at
    // this moment of its station stop, as Open Rails opens an AI train's.
    void stationDoors(size_t train, const TrainFrame &frame, double now, bool &left, bool &right) const;
    // Those sides on the train's cars (CarAnimation's doors); a driven
    // train's from its `driver` (left and right, the way it runs; task
    // driving 08), heard on each car as they move.
    void applyDoors(size_t train, const TrainFrame &frame, double now, const bool *driver = nullptr) const;
    // The side bits of the platform with this track item, looked for in the
    // loaded tiles when the doors are due (task shapes 12); -1 while its
    // tile is not loaded.
    int platformSide(int item) const;
    mutable unsigned long long standingPlaced = ~0ull;
    mutable std::shared_ptr<const SimulationFrame> placedFrame;
    std::shared_ptr<const SimulationFrame> pinnedFrame;
    // When the view's tick pinned its frame (SteadyNs), and the time the
    // consists were last placed for; each train's metres drawn ahead then.
    long long pinnedNs = 0;
    mutable long long placedNs = -1;
    mutable std::vector<double> aheadPlaced;
    // Each train's facing junctions on its route part (junction node →
    // branch), made from the frame's path nodes once per part.
    mutable std::vector<std::shared_ptr<const std::vector<int>>> junctionsFrom;
    mutable std::vector<QMap<int, int>> junctionsOf;
    QMap<int, int> *junctionsFor(size_t train, const TrainFrame &frame) const;
    std::vector<bool> heard;
    // The trains heard as the host was last told (task sound 02); each
    // heard train's values' version its cars last took.
    std::vector<int> heardSent;
    mutable std::vector<unsigned long long> heardVersions;
    void sendHeard(const std::vector<int> &trains);
    // The level crossing objects' values as the host was last told
    // (LevelCrossings::version, ~0 none; task traffic 01).
    unsigned long long crossingsSent = ~0ull;
    void sendCrossings();
    // The simulation's time the traffic last moved to (-1 not yet).
    double trafficTime = -1.0;
    // The consists placed where the latest frame has them (once a frame).
    void placeTrains() const;
    // The consists gone (trainsRemoving first).
    void dropTrains();
};

}
