#pragma once

#include <QString>
#include <map>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>
#include <tsre/sim/SimulationInput.h>

namespace Sim {

struct SimulationFrame;

// What a character does (task characters 04).
enum class CharacterDoing : unsigned char { Stand, Walk, Run, Crouch, Fall, Board, StepOff, Sit, Drive };

// Where a character is: on the ground, its tile and its feet in it (the
// editor's space, as the camera's: a train's poses are MSTS's, its z
// turned, CarMiddle); or in a car, its train, its car's id (Vehicle::id)
// and its feet in the car's frame.
struct CharacterPlace {
    int tile[2] = {0, 0};
    float feet[3] = {0.0f, 0.0f, 0.0f};
    int train = -1;
    unsigned int car = NoCar;
    float inCar[3] = {0.0f, 0.0f, 0.0f};
    bool inTrain() const { return car != NoCar; }
    bool operator==(const CharacterPlace &other) const;
};

// A clip a character plays as its owner's view plays it (task server 07:
// others play the same): its name in the shared clips file (without the
// file's " (...)"), its time (s) and weight.
struct CharacterPlay {
    QString clip;
    float time = 0.0f;
    float weight = 1.0f;
    bool operator==(const CharacterPlay &other) const {
        return clip == other.clip && time == other.time && weight == other.weight;
    }
};

// A character as the simulation keeps it (task characters 04): plain
// values, the same on every side (a server's frames carry them in task
// server 07).
struct CharacterState {
    // The keeper's number, kept for the run, never used again.
    int id = -1;
    // Whose it is: a player's name (alone, the local player: empty); later
    // an activity's. Its owner's own number for it (0: one a player now).
    QString owner;
    int slot = 0;
    // Moved by its owner now (walking); else left as it is (Fly, a
    // disconnect): standing, seated, riding, holding its cab.
    bool controlled = false;
    // Its body: a human's namespace and file (task server 07: on a server
    // the server's choice, "appdata" the only namespace now; alone the
    // player's, empty namespace: the route's humans set).
    QString humanSpace;
    QString human;
    CharacterPlace place;
    // Its way (radians, as the camera's yaw) and its velocity over its
    // floor (x, z m/s), in its frame.
    float heading = 0.0f;
    float velocity[2] = {0.0f, 0.0f};
    CharacterDoing doing = CharacterDoing::Stand;
    // The clips it plays (task server 07), as its last pose said.
    std::vector<CharacterPlay> plays;
    // Its seat in its car (-1 none); the cab's viewpoint it sits at
    // driving (-1 none).
    int seat = -1;
    int viewpoint = -1;
    // Its car gone (its train's run ended, joined to standing cars): put on
    // the ground where the car last was, its owner's next pose taken as
    // its place.
    bool carGone = false;
    // Put at a place the keeper allowed (a Place refused leaves a new one
    // without: its owner's next pose tries again).
    bool placed = false;
    // Changed with every change of it.
    unsigned long long serial = 0;
    // Refusals of its owner's commands so far and the last one's reason (an
    // English text for the log; the owner's view puts it back where the
    // keeper has it).
    unsigned int refusals = 0;
    QString why;
};

// A command for a character, from its owner's view (the owner is given by
// who sends it: on a server its login, never the client's say).
struct CharacterCommand {
    enum class Kind : unsigned char {
        // Put at a place (Walk, Here, Explore's start; back on the ground
        // after its car is gone); made when its owner has none in the slot.
        Place,
        // Where it is and what it does (moving or turning 15 a second,
        // still once a second).
        Pose,
        // Through a door of a car (`index`; -1 the cab's door) into it or
        // out of it, as the steps begin; then poses in the car's frame or
        // on the ground.
        Board,
        StepOff,
        // A seat of its car (`index`); up from it.
        Sit,
        StandUp,
        // At its car's driver's place (`index`: the cab's viewpoint), or
        // standing in the cab (-1).
        Cab,
        // Left by its owner (Fly): as it is, not controlled. Slot -1: all
        // its owner's (its player gone, task server 07).
        LetGo,
    };
    Kind kind = Kind::Pose;
    int slot = 0;
    CharacterPlace place;
    float heading = 0.0f;
    float velocity[2] = {0.0f, 0.0f};
    CharacterDoing doing = CharacterDoing::Stand;
    // The clips it plays (Place and Pose: task server 07).
    std::vector<CharacterPlay> plays;
    int index = -1;
    // The view's own clock (s): the time between two poses.
    double clock = 0.0;
    // Its body (a server sets it: its choice for the player).
    QString humanSpace;
    QString human;
};

// The characters of a run (task characters 04), kept beside its core on
// the simulation's thread: made with each core, reading the trains it
// publishes, never writing into it (characters move in real time, the core
// in the run's; its frames stay as they were). Checks simply that a
// character may be where its owner puts it; refused, it stays where the
// keeper has it.
class SimulationCharacters {
public:
    // Not faster than this (m/s) between two poses, plus Slack (m); a
    // fall unlimited.
    static constexpr float MostSpeed = 8.0f;
    static constexpr float Slack = 0.5f;
    // The poses' clock may not run more than this ahead of real time (s).
    static constexpr double ClockAhead = 1.0;
    // On the ground within the route's reach of a track, plus this (m).
    static constexpr float ReachSlack = 2.0f;
    // Into or out of a car: the ground within this of its car's sides and
    // ends (m).
    static constexpr float DoorReach = 5.0f;
    // In a car's frame: its feet within its length (half of it each way
    // from its middle) and this much more, this far from its middle across
    // (outside its doors on their steps too: the views board in the car's
    // frame), and between these heights over the rail (m).
    static constexpr float CarEnds = 1.0f;
    static constexpr float CarSide = 4.0f;
    static constexpr float CarBelow = -2.5f;
    static constexpr float CarAbove = 6.0f;
    // A train standing for its doors: slower than this (m/s); for stepping
    // onto or off its floor without a door (its frame's lag allowed): this.
    static constexpr float Standing = 0.05f;
    static constexpr float SteppingSpeed = 0.5f;

    explicit SimulationCharacters(std::shared_ptr<const SimulationInput> input);
    ~SimulationCharacters();

    // A command from `owner` at real time `now` (s), against the trains in
    // `frame`: false refused (the character's refusals and why say), or
    // for no character.
    bool apply(const QString &owner, const CharacterCommand &command, const SimulationFrame &frame, double now);
    // The trains moved on (each frame): characters with their cars through
    // splits and joins; a car gone puts its characters on the ground.
    void follow(const SimulationFrame &frame);
    // The characters now (shared while none changed), and a serial changed
    // with them.
    std::shared_ptr<const std::vector<CharacterState>> list() const { return published; }
    unsigned long long serial() const { return changes; }
    // How far a place on the ground is from the nearest track (m), the
    // run's track network's (its lines every 4 m); a large number for
    // none near. The reach: the route's, else 100 m.
    float trackDistance(const int *tile, const float *feet) const;
    float reach() const;

private:
    struct Kept {
        CharacterState state;
        // Its poses' clock: at its place (its first and the keeper's real
        // time then) and its last accepted pose's.
        double clockStart = 0.0;
        double wallStart = 0.0;
        double lastClock = 0.0;
        // Through a door: the car (its id) it may now be in, or leave.
        unsigned int boarding = NoCar;
        unsigned int steppingOff = NoCar;
        // Its car gone (carGone): its id, poses in it waited out (the view a
        // frame behind the keeper still rides it).
        unsigned int goneCar = NoCar;
    };
    std::shared_ptr<const SimulationInput> input;
    std::vector<Kept> kept;
    int nextId = 0;
    std::shared_ptr<const std::vector<CharacterState>> published;
    unsigned long long changes = 0;
    // The track's lines in cells of the ground, made when first needed.
    struct Lines;
    mutable std::unique_ptr<Lines> lines;
    void makeLines() const;

    Kept *find(const QString &owner, int slot);
    bool refuse(Kept &k, const QString &why);
    void changed(Kept &k);
    void publish();
    // The poses' time since its last accepted one (s), its clock held to
    // real time.
    double since(Kept &k, double clock, double now, bool keep);
    // Checks of a place: on the ground, within the reach; in a car, the
    // car in a train and the feet in its box. Empty: allowed; else why not.
    QString placeAllowed(const CharacterPlace &place, const SimulationFrame &frame) const;
};

// A car of a frame by its id: its train and its place in it; false none.
bool FindCar(const SimulationFrame &frame, unsigned int car, int &train, int &index, int hint = -1);
// A car's middle on the ground (its tile and place in the editor's space),
// from its two ends' poses in the frame; false for one not on the track.
bool CarMiddle(const SimulationFrame &frame, int train, int index, int *tile, float *at);

}
