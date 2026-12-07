#pragma once
#include <QHash>
#include <QString>
#include <QStringList>
#include <functional>
#include <memory>
#include <vector>
#include <tsre/sim/SignalScript.h>

class SigCfg;
class TDB;

namespace Sim {

class TrackGeometry;
class RouteTrack;

// What a signal type does (sigcfg.dat's SignalFnType; Open Rails' own
// functions by the MSTS function they declare).
enum class SignalFunction { Normal, Distant, Repeater, Shunting, Info, Speed, Other };

// A signal type as the simulation needs it.
struct SignalKind {
    QString name;
    SignalFunction function = SignalFunction::Normal;
    // Its aspects from the most restrictive: the aspect (SignalType::Aspect),
    // its draw state's index, its speed (m/s; negative none).
    struct Aspect {
        int aspect = 0;
        int drawState = 0;
        float speed = -1.0f;
        bool noSpeedReduction = false;
    };
    std::vector<Aspect> aspects;
    int defaultDrawState = 0;
    // Its draw states' names (lower case) by index, for the lights.
    QHash<int, QString> drawStateNames;
    // How far ahead a train clears from a signal of this type: so many NORMAL
    // heads (Open Rails' legacy mode), or so many signals (Open Rails mode:
    // OpenRails/sigcfg.dat, or the first of two values), where 0 clears
    // nothing beyond it and -1 does not count it.
    int clearAhead = 1;
    bool countsSignals = false;
    // Task 11, Open Rails' additions: its ORTSNormalSubtype (an index in
    // ORTSNormalSubtypes, -1 none); its ApproachControlSettings (metres,
    // metres per second; -1 none).
    int normalSubtype = -1;
    float approachPosition = -1.0f;
    float approachSpeed = -1.0f;
    // How its heads get their aspects (task 05): its script; on a route with
    // scripts but none for it, Open Rails' choice (its least restrictive
    // aspect when its block is clear, else its most restrictive); on a
    // route without scripts, or when its script has problems, task 02's
    // built-in rule.
    enum class Rule : unsigned char { BuiltIn, Basic, Script };
    Rule rule = Rule::BuiltIn;
    int script = -1;
    // Its script's name: Open Rails' ORTSScript, else its own (lower case).
    QString scriptName;
};

// A signal head: a TDB signal item.
struct SignalHead {
    int item = -1;
    int node = -1;
    float distance = 0.0f;
    // It faces trains moving the node's way (increasing distance).
    bool forward = true;
    // In the network's kinds.
    int kind = -1;
    // TrSignalType's flags: bit 0 a junction link; bits 4 to 9 number plate,
    // gradient plate, USER1 to USER4 (sig_feature).
    unsigned int flags = 0;
    // The junction node it is linked to and the output pin its route takes
    // there (route_set); -1 none.
    int junction = -1;
    int junctionPin = -1;
    // The signal it belongs to.
    int signal = -1;
};

// Heads at one place facing one way, as one signal: same node, within
// 0.1 m, the same direction (MSTS's own grouping tolerance).
struct SignalGroup {
    std::vector<int> heads;
    int node = -1;
    float distance = 0.0f;
    bool forward = true;
    // It has a NORMAL head: a block boundary for trains it faces.
    bool normal = false;
};

// A speed post item (mileposts left out).
struct SpeedPost {
    enum Kind { Limit, Warning, Resume };
    int item = -1;
    int node = -1;
    float distance = 0.0f;
    // It faces trains moving the node's way, from its angle against the
    // track's direction there (Open Rails' rule).
    bool forward = true;
    Kind kind = Limit;
    bool passenger = true;
    bool freight = true;
    // m/s.
    float speed = 0.0f;
};

// A milepost item (task explore 07): a speed post item of the milepost
// kind. Its value as the TDB gives it, in the route's milepost units (km or
// miles): whole unless the post shows a decimal point (Open Rails' rule).
// It reads the same from either side.
struct Milepost {
    int item = -1;
    int node = -1;
    float distance = 0.0f;
    float value = 0.0f;
};

// A level crossing's track item (task traffic 01): where a road crosses the
// track. Its world object groups it with others and gives its warning time
// and minimum distance; the network knows only the item.
struct LevelCrossing {
    int item = -1;
    int node = -1;
    float distance = 0.0f;
};

// A piece of track trains occupy and reserve whole: a stretch of a vector
// node between NORMAL signals, crossings and the node's ends; a junction (a
// point: a train holds it while it spans it); a diamond crossing (a point on
// each of its two tracks).
struct TrackSection {
    enum Kind : unsigned char { Track, Junction, Crossing };
    Kind kind = Track;
    // Track: its vector node; Junction: its junction node.
    int node = -1;
    // Track: distances along the node.
    float from = 0.0f;
    float to = 0.0f;
    // Track: the sections at its from and to ends (-1 a track end);
    // Junction: the track sections at its pins (0 the input, 1 and 2 the
    // outputs).
    int link[3] = {-1, -1, -1};
    // Junction: the output pin of its main route; its other route turns
    // right (seen from its input), by the first curve of the switch shape's
    // other path in tsection.dat (Open Rails' TrJunctionNode.GetAngle: a
    // negative angle turns left).
    int mainPin = 1;
    bool divergesRight = true;
    float length() const { return to - from; }
};

// A route's way through the network: the sections it passes, the heads and
// speed posts facing it, with their route distances.
struct ProjectedSection {
    int section = -1;
    // Where it enters and leaves it (equal for a junction or crossing).
    double enter = 0.0;
    double leave = 0.0;
    // Track: it runs the node's way. Junction: the pins it comes in and goes
    // out by.
    bool forward = true;
    int pinIn = -1;
    int pinOut = -1;
};
struct ProjectedItem {
    int index = -1;
    double at = 0.0;
};
// A stop signal facing the route: a signal with NORMAL heads facing it.
struct ProjectedSignal {
    int signal = -1;
    double at = 0.0;
    // Its NORMAL heads facing the train (legacy clearing ahead counts them).
    int normalHeads = 0;
    // The kind of its NORMAL head clearing furthest ahead (how far the
    // signal clears ahead: Open Rails takes its heads' most).
    int kind = -1;
    // The first projected section of its block (past it).
    size_t section = 0;
};
struct Projection {
    std::vector<ProjectedSection> sections;
    std::vector<ProjectedItem> heads;
    std::vector<ProjectedItem> speedPosts;
    // Level crossings on its way, either way (task traffic 01).
    std::vector<ProjectedItem> levelCrossings;
    // Mileposts on its way, either way (task explore 07), each once.
    std::vector<ProjectedItem> mileposts;
    // Where each whole value is exact (task explore 09): a run of posts of
    // one value (hectometre posts carry their km, as CMK's) has it at the
    // run's end next to the lower value; a post alone has its own. Route
    // distance and value, in order.
    std::vector<std::pair<double, float>> milepostMarks;
    // In the order passed.
    std::vector<ProjectedSignal> stopSignals;
};

// The track's topology and its signal data, made from the TDB and
// sigcfg.dat when a simulation starts; immutable after (task simulation 02).
class TrackNetwork {
public:
    // `geometry` gives the vector nodes' lengths and directions (speed posts'
    // facing). `openRailsConfig`: `config` is an OpenRails/sigcfg.dat.
    TrackNetwork(TDB *tdb, const TrackGeometry &geometry, const SigCfg *config, bool openRailsConfig);

    const std::vector<TrackSection> &sections() const { return all; }
    const std::vector<SignalKind> &kinds() const { return types; }
    const std::vector<SignalHead> &heads() const { return signalHeads; }
    const std::vector<SignalGroup> &signalGroups() const { return groups; }
    const std::vector<SpeedPost> &speedPosts() const { return posts; }
    // The mileposts (task explore 07).
    const std::vector<Milepost> &mileposts() const { return milepostItems; }
    // The head of a TDB item, -1 none.
    int headOfItem(int item) const;
    // The level crossings' track items (task traffic 01), and the one of a
    // TDB item, -1 none.
    const std::vector<LevelCrossing> &levelCrossings() const { return crossingItems; }
    int levelCrossingOfItem(int item) const;
    // The level crossings on a vector node within [from, to], in distance
    // order.
    void levelCrossingsOn(int node, float from, float to, std::vector<int> &out) const;
    // The signal heads on a vector node within [from, to], in distance
    // order (task 11).
    void headsOn(int node, float from, float to, std::vector<int> &out) const;
    // The first junction a train going along a vector node meets facing
    // (from its input), past trailing ones (to their inputs): its section,
    // -1 none (task 11, Open Rails' switchstand).
    int firstFacingJunction(int node, bool forward) const;
    // How far beyond a route's ends (along their nodes) its projection
    // lists level crossings.
    static constexpr float CrossingBeyond = 100.0f;
    // The track sections of a vector node, in distance order: first, count.
    std::pair<int, int> nodeSections(int node) const;
    // The track section of a node at a distance, the one after it for a
    // train going `forward` when it is on a boundary; -1 none.
    int sectionAt(int node, float distance, bool forward) const;
    // The junction section of a junction node, -1 none.
    int junctionSection(int junctionNode) const;
    // The section at a vector node's end (0 at distance 0, 1 the far one): a
    // junction section, or -1 a track end; and the junction pin there.
    int endSection(int node, int end) const;
    int endPin(int node, int end) const;
    // A route part's way through the network.
    Projection project(const RouteTrack &route) const;
    // The next stop signal facing a train going from a place on a vector
    // node, along the switches as set (`switches` by section; the main route
    // where empty), within `reach` metres; -1 none. `facing`: the facing
    // junctions passed (whose switches it depends on). From a signal's own
    // place, `self`: its heads not counted (a group spans OneSignal).
    int nextStopSignal(int node, float distance, bool forward, const std::vector<int> &switches, double reach,
                       std::vector<int> *facing = nullptr, int self = -1) const;
    // The same for the next signal with a head `wanted` takes, facing the
    // train (or, `opposite`, facing the other way: task 05's opp_sig).
    int nextSignalWhere(int node, float distance, bool forward, const std::vector<int> &switches, double reach,
                        std::vector<int> *facing, const std::function<bool(const SignalHead &)> &wanted,
                        bool opposite = false, int self = -1) const;
    // Walks the track from a place on a vector node, the node's way when
    // `forward`, through junctions as nextSignalWhere goes (a facing one
    // by its main route, a trailing one to its input), within `reach`
    // metres: `visit` gets each node's stretch passed (the node, from, to,
    // the way walked) and ends the walk by returning true. On the nodes
    // after the first, `from` lies just beyond the node's end, so items at
    // the very end count.
    void walk(int node, float distance, bool forward, double reach,
              const std::function<bool(int node, float from, float to, bool forward)> &visit) const;
    // The speed limit a train running at a place (`forward`: the node's
    // way) has from the posts behind it (Open Rails' InitializeSignals,
    // which scans back from a train's rear): the first speed post facing
    // the train found walking back, within `reach`; a limit for its kind
    // (m/s), or none (-1) for a resume post or no post. Warning posts are
    // left out (Open Rails counts them too: they are no limit).
    float speedBehind(int node, float distance, bool forward, bool passenger, double reach = 50000.0) const;
    // Open Rails' fixed route of a signal with a NORMAL head
    // (SignalObject.setSignalDefaultNextSignal): the track sections from it
    // to the next NORMAL signal facing its way, or to a track end, each with
    // its way (true: the node's), when no junction or crossing comes
    // between; empty for none. A signal not cleared for a train reads its
    // block state there (getBlockState_notRouted's fixed route).
    const std::vector<std::pair<int, bool>> &fixedRoute(int signal) const {
        static const std::vector<std::pair<int, bool>> none;
        return size_t(signal) < fixedRoutes.size() ? fixedRoutes[size_t(signal)] : none;
    }
    // The signals whose fixed route has a section.
    const std::vector<int> &fixedRouteSignals(int section) const {
        static const std::vector<int> none;
        return size_t(section) < fixedOf.size() ? fixedOf[size_t(section)] : none;
    }
    bool isNormal(const SignalHead &head) const {
        return head.kind >= 0 && types[size_t(head.kind)].function == SignalFunction::Normal;
    }
    QStringList warnings;
    // The route's signal scripts (task 05), from the files sigcfg.dat
    // lists; whether there were any; their problems and the types of heads
    // without one, for the user.
    std::vector<SignalScript> scripts;
    bool hasScripts = false;
    QStringList scriptWarnings;
    size_t memory() const;

private:
    // The signal scripts sigcfg.dat lists, each type's rule (task 05).
    void readScripts(const SigCfg *config);
    void findFixedRoutes();
    std::vector<std::vector<std::pair<int, bool>>> fixedRoutes;
    std::vector<std::vector<int>> fixedOf;
    struct Node {
        int first = 0;
        int count = 0;
        float length = -1.0f;
        int end[2] = {-1, -1};
        int pin[2] = {-1, -1};
    };
    std::vector<Node> nodes;
    std::vector<TrackSection> all;
    std::vector<int> junctions;
    std::vector<SignalKind> types;
    std::vector<SignalHead> signalHeads;
    std::vector<SignalGroup> groups;
    std::vector<SpeedPost> posts;
    // Per vector node: heads, speed posts and crossings on it, by distance.
    struct OnNode {
        float distance;
        int index;
    };
    std::vector<std::vector<OnNode>> headsOnNode;
    std::vector<std::vector<OnNode>> postsOnNode;
    std::vector<Milepost> milepostItems;
    std::vector<std::vector<OnNode>> milepostsOnNode;
    std::vector<std::vector<OnNode>> crossingsOnNode;
    std::vector<std::pair<int, int>> headItems;
    std::vector<LevelCrossing> crossingItems;
    std::vector<std::vector<OnNode>> levelCrossingsOnNode;
    std::vector<std::pair<int, int>> levelCrossingItems;
};

// The milepost reading at route distance `at` on a way (task explore 07):
// between the two marks around it (Projection::milepostMarks), in
// proportion to the distance; beyond the first or last mark, on as the
// nearest two go, up to MilepostBeyond past the way's first or last
// milepost; false further.
bool MilepostReading(const Projection &way, const TrackNetwork &network, double at, float &value);
constexpr double MilepostBeyond = 1000.0;

// The sigcfg.dat the simulation reads for the current route: the route's
// OpenRails/sigcfg.dat when there is one (as Open Rails does), else the
// TDB's. `openRails` tells which.
std::shared_ptr<const SigCfg> SimulationSigCfg(TDB *tdb, bool *openRails);

}
