#include <tsre/sim/SimulationCharacters.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <tsre/sim/SimulationFrame.h>
#include <tsre/sim/TrackGeometry.h>

namespace Sim {

namespace {

constexpr double TileSize = 2048.0;
// The track's lines: a point every this many metres along each node.
constexpr float LineStep = 4.0f;
// Cells of the ground for them (m).
constexpr double CellSize = 64.0;

double globalX(const int *tile, const float *at) {
    return double(tile[0]) * TileSize + double(at[0]);
}

double globalZ(const int *tile, const float *at) {
    return double(tile[1]) * TileSize + double(at[2]);
}

double numberOf(const MessageValue &value) {
    if (const double *number = std::get_if<double>(&value))
        return *number;
    if (const bool *flag = std::get_if<bool>(&value))
        return *flag ? 1.0 : 0.0;
    return 0.0;
}

// A point's distance from a segment, on the ground.
double segmentDistance(double x, double z, double ax, double az, double bx, double bz) {
    const double dx = bx - ax, dz = bz - az;
    const double length2 = dx * dx + dz * dz;
    double t = length2 > 0.0 ? ((x - ax) * dx + (z - az) * dz) / length2 : 0.0;
    t = std::clamp(t, 0.0, 1.0);
    return std::hypot(x - (ax + t * dx), z - (az + t * dz));
}

// A train's doors open to people: a driven train's as its cab's values say
// (doorsLeft, doorsRight); another standing at a station stop until shortly
// before it leaves (as the views open them, SimulationController::
// stationDoors; the side is the view's).
bool doorsOpen(const SimulationFrame &frame, int train) {
    const TrainFrame &t = frame.trains[size_t(train)];
    if (frame.isDriven(train)) {
        for (const std::shared_ptr<const DrivenFrame> &d : frame.drivenValues)
            if (d != nullptr && d->train == train && d->cab >= 0 && size_t(d->cab) < d->values.size()) {
                const QHash<QString, MessageValue> &values = d->values[size_t(d->cab)];
                const auto left = values.constFind(QStringLiteral("doorsLeft"));
                const auto right = values.constFind(QStringLiteral("doorsRight"));
                return (left != values.cend() && numberOf(*left) > 0.0)
                        || (right != values.cend() && numberOf(*right) > 0.0);
            }
        return false;
    }
    return t.state.stoppedAt == StopKind::Station && frame.time < t.state.until - 3.0;
}

bool standing(const SimulationFrame &frame, int train) {
    return std::fabs(frame.trains[size_t(train)].state.speed) < SimulationCharacters::Standing;
}

}

bool CharacterPlace::operator==(const CharacterPlace &other) const {
    return tile[0] == other.tile[0] && tile[1] == other.tile[1] && feet[0] == other.feet[0]
            && feet[1] == other.feet[1] && feet[2] == other.feet[2] && train == other.train && car == other.car
            && inCar[0] == other.inCar[0] && inCar[1] == other.inCar[1] && inCar[2] == other.inCar[2];
}

bool FindCar(const SimulationFrame &frame, unsigned int car, int &train, int &index, int hint) {
    if (car == NoCar)
        return false;
    const auto look = [&frame, car, &train, &index](int t) {
        const std::shared_ptr<const std::vector<Vehicle>> &vehicles = frame.trains[size_t(t)].vehicles;
        if (vehicles == nullptr || frame.trains[size_t(t)].fronts.size() != vehicles->size())
            return false;
        for (size_t k = 0; k < vehicles->size(); ++k)
            if ((*vehicles)[k].id == car) {
                train = t;
                index = int(k);
                return true;
            }
        return false;
    };
    if (hint >= 0 && size_t(hint) < frame.trains.size() && look(hint))
        return true;
    for (size_t t = 0; t < frame.trains.size(); ++t)
        if (int(t) != hint && look(int(t)))
            return true;
    return false;
}

bool CarMiddle(const SimulationFrame &frame, int train, int index, int *tile, float *at) {
    if (train < 0 || size_t(train) >= frame.trains.size())
        return false;
    const TrainFrame &t = frame.trains[size_t(train)];
    if (index < 0 || size_t(index) >= t.fronts.size() || size_t(index) >= t.rears.size())
        return false;
    const TrackPose &a = t.fronts[size_t(index)];
    const TrackPose &b = t.rears[size_t(index)];
    if (a.node < 0 || b.node < 0)
        return false;
    // The poses are MSTS's (a tile and its z north); the editor's space
    // turns z (CarPlacement::placeCar): in the front's tile.
    tile[0] = a.tileX;
    tile[1] = -a.tileZ;
    at[0] = (a.x + b.x + float(double(b.tileX - a.tileX) * TileSize)) * 0.5f;
    at[1] = (a.y + b.y) * 0.5f;
    at[2] = -(a.z + b.z + float(double(b.tileZ - a.tileZ) * TileSize)) * 0.5f;
    return true;
}

struct SimulationCharacters::Lines {
    // Each cell's segments: a, b (x, z, global).
    std::unordered_map<long long, std::vector<double>> cells;
    static long long key(long long cx, long long cz) { return (cx << 32) ^ (cz & 0xFFFFFFFFLL); }
};

SimulationCharacters::SimulationCharacters(std::shared_ptr<const SimulationInput> input)
    : input(std::move(input)), published(std::make_shared<const std::vector<CharacterState>>()) {}

SimulationCharacters::~SimulationCharacters() = default;

float SimulationCharacters::reach() const {
    return input != nullptr && input->characterReach > 0.0f ? input->characterReach : 100.0f;
}

void SimulationCharacters::makeLines() const {
    lines = std::make_unique<Lines>();
    const TrackGeometry *geometry = input != nullptr ? input->geometry.get() : nullptr;
    if (geometry == nullptr)
        return;
    const auto put = [this](double ax, double az, double bx, double bz) {
        const long long x0 = (long long)std::floor(std::min(ax, bx) / CellSize);
        const long long x1 = (long long)std::floor(std::max(ax, bx) / CellSize);
        const long long z0 = (long long)std::floor(std::min(az, bz) / CellSize);
        const long long z1 = (long long)std::floor(std::max(az, bz) / CellSize);
        for (long long cx = x0; cx <= x1; ++cx)
            for (long long cz = z0; cz <= z1; ++cz) {
                std::vector<double> &cell = lines->cells[Lines::key(cx, cz)];
                cell.insert(cell.end(), {ax, az, bx, bz});
            }
    };
    for (int node = 0; node < geometry->nodeSlots(); ++node) {
        const float length = geometry->length(node);
        if (length <= 0.0f)
            continue;
        TrackPose pose;
        bool have = false;
        double px = 0.0, pz = 0.0;
        for (float d = 0.0f;; d = std::min(length, d + LineStep)) {
            if (geometry->pose(node, std::min(d, length - 0.001f), pose)) {
                // In the editor's space (its z MSTS's turned).
                const double x = double(pose.tileX) * TileSize + double(pose.x);
                const double z = -double(pose.tileZ) * TileSize - double(pose.z);
                if (have)
                    put(px, pz, x, z);
                px = x;
                pz = z;
                have = true;
            }
            if (d >= length)
                break;
        }
    }
}

float SimulationCharacters::trackDistance(const int *tile, const float *feet) const {
    if (lines == nullptr)
        makeLines();
    const double x = globalX(tile, feet), z = globalZ(tile, feet);
    const double range = double(reach() + ReachSlack);
    const long long cx = (long long)std::floor(x / CellSize), cz = (long long)std::floor(z / CellSize);
    const long long cells = (long long)std::ceil(range / CellSize);
    double best = std::numeric_limits<double>::max();
    for (long long i = cx - cells; i <= cx + cells; ++i)
        for (long long j = cz - cells; j <= cz + cells; ++j) {
            const auto found = lines->cells.find(Lines::key(i, j));
            if (found == lines->cells.end())
                continue;
            const std::vector<double> &s = found->second;
            for (size_t k = 0; k + 3 < s.size(); k += 4)
                best = std::min(best, segmentDistance(x, z, s[k], s[k + 1], s[k + 2], s[k + 3]));
        }
    return best < double(std::numeric_limits<float>::max()) ? float(best) : std::numeric_limits<float>::max();
}

SimulationCharacters::Kept *SimulationCharacters::find(const QString &owner, int slot) {
    for (Kept &k : kept)
        if (k.state.owner == owner && k.state.slot == slot)
            return &k;
    return nullptr;
}

void SimulationCharacters::changed(Kept &k) {
    k.state.serial = ++changes;
}

bool SimulationCharacters::refuse(Kept &k, const QString &why) {
    ++k.state.refusals;
    k.state.why = why;
    changed(k);
    publish();
    return false;
}

void SimulationCharacters::publish() {
    auto list = std::make_shared<std::vector<CharacterState>>();
    list->reserve(kept.size());
    for (const Kept &k : kept)
        list->push_back(k.state);
    published = std::move(list);
}

double SimulationCharacters::since(Kept &k, double clock, double now, bool keep) {
    // Its clock held to real time: no more than ClockAhead ahead of the
    // keeper's since its place.
    const double held = std::min(clock, k.clockStart + (now - k.wallStart) + ClockAhead);
    const double dt = std::max(0.0, held - k.lastClock);
    if (keep)
        k.lastClock = std::max(k.lastClock, held);
    return dt;
}

QString SimulationCharacters::placeAllowed(const CharacterPlace &place, const SimulationFrame &frame) const {
    if (!place.inTrain()) {
        const float away = trackDistance(place.tile, place.feet);
        if (away > reach() + ReachSlack)
            return QString("beyond the route's reach of a track (%1 m, the reach %2 m)")
                    .arg(double(std::min(away, 99999.0f)), 0, 'f', 1).arg(double(reach()), 0, 'f', 0);
        return QString();
    }
    int train = -1, index = -1;
    if (!FindCar(frame, place.car, train, index, place.train))
        return QString("no such car on the track");
    const Vehicle &vehicle = (*frame.trains[size_t(train)].vehicles)[size_t(index)];
    const float half = vehicle.length() * 0.5f + CarEnds;
    if (std::fabs(place.inCar[2]) > half || std::fabs(place.inCar[0]) > CarSide || place.inCar[1] < CarBelow
            || place.inCar[1] > CarAbove)
        return QString("outside its car (%1, %2, %3; its length %4 m)")
                .arg(double(place.inCar[0]), 0, 'f', 1).arg(double(place.inCar[1]), 0, 'f', 1)
                .arg(double(place.inCar[2]), 0, 'f', 1).arg(double(vehicle.length()), 0, 'f', 1);
    return QString();
}

bool SimulationCharacters::apply(const QString &owner, const CharacterCommand &command, const SimulationFrame &frame,
                                 double now) {
    using Kind = CharacterCommand::Kind;
    // Every character of its owner let go (its player gone).
    if (command.kind == Kind::LetGo && command.slot < 0) {
        bool any = false;
        for (Kept &k : kept)
            if (k.state.owner == owner && k.state.controlled) {
                k.state.controlled = false;
                k.state.velocity[0] = k.state.velocity[1] = 0.0f;
                changed(k);
                any = true;
            }
        if (any)
            publish();
        return any;
    }
    Kept *found = find(owner, command.slot);
    // Its car's train as the frame has it.
    CharacterPlace place = command.place;
    if (place.inTrain()) {
        int train = -1, index = -1;
        if (FindCar(frame, place.car, train, index, place.train))
            place.train = train;
    } else {
        place.train = -1;
    }

    if (command.kind == Kind::Place) {
        if (found == nullptr) {
            Kept k;
            k.state.id = nextId++;
            k.state.owner = owner;
            k.state.slot = command.slot;
            kept.push_back(k);
            found = &kept.back();
        }
        Kept &k = *found;
        if (!command.human.isEmpty()) {
            k.state.humanSpace = command.humanSpace;
            k.state.human = command.human;
        }
        const QString why = placeAllowed(place, frame);
        if (!why.isEmpty())
            return refuse(k, why);
        k.state.place = place;
        k.state.heading = command.heading;
        k.state.velocity[0] = k.state.velocity[1] = 0.0f;
        k.state.doing = CharacterDoing::Stand;
        k.state.plays = command.plays;
        k.state.seat = -1;
        k.state.viewpoint = -1;
        k.state.carGone = false;
        k.state.controlled = true;
        k.state.placed = true;
        k.clockStart = command.clock;
        k.wallStart = now;
        k.lastClock = command.clock;
        k.boarding = k.steppingOff = NoCar;
        changed(k);
        publish();
        return true;
    }
    if (found == nullptr)
        return false;
    Kept &k = *found;
    CharacterState &s = k.state;
    if (!s.placed && command.kind != Kind::Pose && command.kind != Kind::LetGo)
        return refuse(k, "not placed");

    switch (command.kind) {
    case Kind::Pose: {
        const CharacterPlace &was = s.place;
        // Not placed yet (its Place refused), or its car gone (on the ground
        // where the keeper last saw the car; its owner's view saw it last
        // elsewhere, frames apart in a fast run): taken as a place.
        if (!s.placed || s.carGone) {
            // Still in its gone car: its owner's view a frame behind; it steps
            // out there next.
            if (s.carGone && place.inTrain() && place.car == k.goneCar)
                return false;
            const QString why = placeAllowed(place, frame);
            if (!why.isEmpty())
                return refuse(k, why);
            k.clockStart = command.clock;
            k.wallStart = now;
            k.lastClock = command.clock;
        } else {
            // Its owner's clock started again (a new connection, a view made
            // anew): from this pose on, its moves still checked.
            if (command.clock < k.lastClock) {
                k.clockStart = k.lastClock = command.clock;
                k.wallStart = now;
            }
            const double dt = since(k, command.clock, now, false);
            const double most = double(MostSpeed) * dt + double(Slack);
            QString why;
            if (place.inTrain() && was.inTrain() && place.car != was.car) {
                // Between cars (task characters 05): the next car of its
                // train.
                int t0 = -1, i0 = -1, t1 = -1, i1 = -1;
                if (!FindCar(frame, was.car, t0, i0, was.train) || !FindCar(frame, place.car, t1, i1, place.train)
                        || t0 != t1 || std::abs(i0 - i1) != 1)
                    why = "not the next car of its train";
            } else if (place.inTrain() != was.inTrain()) {
                // Onto or off a car's floor: through its door (Board, StepOff),
                // or its train standing; beside the car.
                const bool onto = place.inTrain();
                const unsigned int car = onto ? place.car : was.car;
                const bool asked = onto ? k.boarding == car : k.steppingOff == car;
                int t = -1, i = -1;
                if (!FindCar(frame, car, t, i, onto ? place.train : was.train)) {
                    why = "no such car on the track";
                } else if (!asked && std::fabs(frame.trains[size_t(t)].state.speed) > SteppingSpeed) {
                    why = onto ? "onto a moving train" : "off a moving train";
                } else {
                    int tile[2];
                    float at[3];
                    const CharacterPlace &ground = onto ? was : place;
                    if (CarMiddle(frame, t, i, tile, at)) {
                        const Vehicle &v = (*frame.trains[size_t(t)].vehicles)[size_t(i)];
                        const double away = std::hypot(globalX(ground.tile, ground.feet) - globalX(tile, at),
                                                       globalZ(ground.tile, ground.feet) - globalZ(tile, at));
                        if (away > double(v.length()) * 0.5 + double(DoorReach))
                            why = QString("too far from its car (%1 m)").arg(away, 0, 'f', 1);
                    }
                }
            } else if (place.inTrain()) {
                const double moved = std::hypot(double(place.inCar[0] - was.inCar[0]),
                                                double(place.inCar[2] - was.inCar[2]));
                const double up = double(place.inCar[1] - was.inCar[1]);
                if (moved > most || up > most)
                    why = QString("too fast (%1 m in %2 s)").arg(std::max(moved, up), 0, 'f', 2).arg(dt, 0, 'f', 2);
            } else {
                const double moved = std::hypot(globalX(place.tile, place.feet) - globalX(was.tile, was.feet),
                                                globalZ(place.tile, place.feet) - globalZ(was.tile, was.feet));
                const double up = double(place.feet[1] - was.feet[1]);
                if (moved > most || up > most)
                    why = QString("too fast (%1 m in %2 s)").arg(std::max(moved, up), 0, 'f', 2).arg(dt, 0, 'f', 2);
            }
            if (why.isEmpty())
                why = placeAllowed(place, frame);
            if (!why.isEmpty())
                return refuse(k, why);
            since(k, command.clock, now, true);
        }
        if (place.inTrain())
            k.boarding = NoCar;
        else
            k.steppingOff = NoCar;
        if (place.inTrain() != s.place.inTrain() || place.car != s.place.car) {
            s.seat = -1;
            s.viewpoint = -1;
        }
        s.place = place;
        s.heading = command.heading;
        s.velocity[0] = command.velocity[0];
        s.velocity[1] = command.velocity[1];
        s.doing = command.doing;
        s.plays = command.plays;
        if (!command.human.isEmpty()) {
            s.humanSpace = command.humanSpace;
            s.human = command.human;
        }
        s.controlled = true;
        s.carGone = false;
        s.placed = true;
        changed(k);
        publish();
        return true;
    }
    case Kind::Board:
    case Kind::StepOff: {
        const bool in = command.kind == Kind::Board;
        // The car: the one boarded, or its own.
        const unsigned int car = in ? place.car : s.place.car;
        int t = -1, i = -1;
        if ((in && s.place.inTrain()) || (!in && !s.place.inTrain()))
            return refuse(k, in ? "boarding from a car" : "stepping off while not in a car");
        if (!FindCar(frame, car, t, i, in ? place.train : s.place.train))
            return refuse(k, "no such car on the track");
        if (!standing(frame, t))
            return refuse(k, "its train moving");
        // A passenger door open (the cab's door: the train standing only).
        if (command.index >= 0 && !doorsOpen(frame, t))
            return refuse(k, "the doors are shut");
        if (in) {
            int tile[2];
            float at[3];
            if (CarMiddle(frame, t, i, tile, at)) {
                const Vehicle &v = (*frame.trains[size_t(t)].vehicles)[size_t(i)];
                const double away = std::hypot(globalX(s.place.tile, s.place.feet) - globalX(tile, at),
                                               globalZ(s.place.tile, s.place.feet) - globalZ(tile, at));
                if (away > double(v.length()) * 0.5 + double(DoorReach))
                    return refuse(k, QString("too far from the car (%1 m)").arg(away, 0, 'f', 1));
            }
            k.boarding = car;
        } else {
            k.steppingOff = car;
        }
        s.doing = in ? CharacterDoing::Board : CharacterDoing::StepOff;
        s.seat = -1;
        s.viewpoint = -1;
        changed(k);
        publish();
        return true;
    }
    case Kind::Sit: {
        if (!s.place.inTrain() || command.index < 0)
            return refuse(k, "no seat there");
        for (const Kept &other : kept)
            if (&other != &k && other.state.place.car == s.place.car && other.state.seat == command.index)
                return refuse(k, "the seat taken");
        s.seat = command.index;
        s.doing = CharacterDoing::Sit;
        changed(k);
        publish();
        return true;
    }
    case Kind::StandUp:
        s.seat = -1;
        s.viewpoint = -1;
        s.doing = CharacterDoing::Stand;
        changed(k);
        publish();
        return true;
    case Kind::Cab: {
        int t = -1, i = -1;
        if (!s.place.inTrain() || !FindCar(frame, s.place.car, t, i, s.place.train))
            return refuse(k, "not in a car");
        s.viewpoint = command.index;
        s.seat = -1;
        s.doing = command.index >= 0 ? CharacterDoing::Drive : CharacterDoing::Stand;
        changed(k);
        publish();
        return true;
    }
    case Kind::LetGo:
        s.controlled = false;
        s.velocity[0] = s.velocity[1] = 0.0f;
        if (s.doing == CharacterDoing::Walk || s.doing == CharacterDoing::Run || s.doing == CharacterDoing::Crouch)
            s.doing = CharacterDoing::Stand;
        changed(k);
        publish();
        return true;
    case Kind::Place:
        break;
    }
    return false;
}

void SimulationCharacters::follow(const SimulationFrame &frame) {
    bool any = false;
    for (Kept &k : kept) {
        CharacterState &s = k.state;
        if (!s.place.inTrain())
            continue;
        int t = -1, i = -1;
        if (FindCar(frame, s.place.car, t, i, s.place.train)) {
            if (t != s.place.train) {
                // Split or joined: with its car.
                s.place.train = t;
                changed(k);
                any = true;
            }
            // Its car's middle kept as its place on the ground (where it is
            // put down when its car goes).
            int tile[2];
            float at[3];
            if (CarMiddle(frame, t, i, tile, at)) {
                s.place.tile[0] = tile[0];
                s.place.tile[1] = tile[1];
                std::copy(at, at + 3, s.place.feet);
            }
            continue;
        }
        // Its car gone: on the ground where the car last was, for its owner
        // to place it.
        k.goneCar = s.place.car;
        s.place.train = -1;
        s.place.car = NoCar;
        s.seat = -1;
        s.viewpoint = -1;
        s.doing = CharacterDoing::Stand;
        s.carGone = true;
        k.boarding = k.steppingOff = NoCar;
        changed(k);
        any = true;
    }
    if (any)
        publish();
}

}
