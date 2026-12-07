#include <tsre/sim/SimulationInput.h>
#include <tsre/sim/TrainLines.h>
#include <tsre/maszyna/MaszynaVehicle.h>
#include <tsre/sim/WorkPlanner.h>
#include <tsre/trains/WaitingPoint.h>

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <functional>
#include <unordered_map>
#include <map>
#include <set>
#include <unordered_set>
#include <QSet>
#include <tsre/Game.h>
#include <tsre/fileFunctions/ContentPath.h>
#include <tsre/fileFunctions/FileBuffer.h>
#include <tsre/fileFunctions/ParserX.h>
#include <tsre/fileFunctions/ReadFile.h>
#include <QFile>
#include <memory>
#include <tsre/tdb/TDB.h>
#include <tsre/tdb/SigCfg.h>
#include <tsre/tdb/TRitem.h>
#include <tsre/tdb/TRnode.h>
#include <tsre/trains/ActLib.h>
#include <tsre/trains/Activity.h>
#include <tsre/trains/ActivityEvent.h>
#include <tsre/trains/ActivityObject.h>
#include <tsre/trains/ActivityTimetable.h>
#include <tsre/trains/ActivityTrains.h>
#include <tsre/trains/ConLib.h>
#include <tsre/trains/Consist.h>
#include <tsre/trains/Eng.h>
#include <tsre/trains/EngLib.h>
#include <tsre/trains/OrTimetable.h>
#include <tsre/trains/Path.h>
#include <tsre/trains/Service.h>
#include <tsre/trains/ServiceStops.h>

namespace Sim {

Vehicle::Vehicle(float length, bool flip, int type) : flip(flip) {
    auto own = std::make_shared<VehicleDefinition>();
    own->size[2] = length;
    own->wagonTypeId = type;
    definition = own;
}

int PassengersWaiting(Activity *activity, TDB *tdb, int platformId) {
    if (tdb == nullptr)
        return 0;
    auto found = tdb->trackItems.find(platformId);
    const TRitem *item = found != tdb->trackItems.end() && found->second != nullptr
            && found->second->platformTrItemData != nullptr ? found->second : nullptr;
    const int partner = item != nullptr ? int(item->platformTrItemData[1]) : -1;
    if (activity != nullptr)
        for (const QPair<int, int> &data : activity->platformNumPassengersWaiting)
            if (data.first == platformId || data.first == partner)
                return data.second;
    return item != nullptr ? std::max(0, item->platformNumPassengersWaiting) : 0;
}

int PassengerDoors(const std::vector<Vehicle> &vehicles, bool passengerTrain) {
    int cars = 0;
    for (const Vehicle &vehicle : vehicles)
        cars += vehicle.definition && (vehicle.type() == 1 || vehicle.passengerCapacity()) ? 1 : 0;
    if (cars == 0 && passengerTrain && vehicles.size() >= 2)
        cars = int(vehicles.size());
    return 2 * cars;
}

void FillPassengers(SimulationInput &input, Activity *activity, TDB *tdb) {
    // A repeatable number in [0, 1) from a train and a stop.
    auto unit = [](quint32 a, quint32 b) {
        quint32 x = a * 0x9E3779B9u + b * 0x85EBCA6Bu + 0x5BD1E995u;
        x ^= x >> 16;
        x *= 0x7FEB352Du;
        x ^= x >> 15;
        x *= 0x846CA68Bu;
        x ^= x >> 16;
        return double(x >> 8) / 16777216.0;
    };
    // TSRE_PASSENGERS_SCALE (a developer's test): every platform's figure
    // times this.
    static const double scale = qEnvironmentVariableIsSet("TSRE_PASSENGERS_SCALE")
            ? std::max(0.0, qEnvironmentVariable("TSRE_PASSENGERS_SCALE").toDouble()) : 1.0;
    for (TrainPlan &plan : input.trains) {
        const int doors = PassengerDoors(plan.vehicles, plan.passenger);
        const int cars = doors / 2;
        for (size_t s = 0; s < plan.stops.size(); ++s) {
            StopPlan &stop = plan.stops[s];
            stop.passengers = 0;
            stop.alighting = 0;
            stop.platformKey = stop.platformItem;
            if (tdb != nullptr && stop.platformItem >= 0) {
                auto found = tdb->trackItems.find(stop.platformItem);
                if (found != tdb->trackItems.end() && found->second != nullptr
                        && found->second->platformTrItemData != nullptr)
                    stop.platformKey = std::min(stop.platformItem, int(found->second->platformTrItemData[1]));
            }
            if (doors == 0 || stop.platformItem < 0)
                continue;
            const bool last = s + 1 == plan.stops.size();
            // Its first stop where it starts (its front at the platform):
            // none get off; its last: everybody left, 3 to 8 a car; else 0
            // to 3 a car.
            const bool first = s == 0 && stop.part == 0
                    && plan.startFront >= std::min(stop.platformStart, stop.platformEnd) - 5.0
                    && plan.startFront <= std::max(stop.platformStart, stop.platformEnd) + 5.0;
            const double r = unit(quint32(plan.id) * 7919u + 17u, quint32(s) * 31u + quint32(stop.platformItem));
            stop.alighting = first ? 0 : last ? int(cars * (3.0 + 6.0 * r)) : int(cars * 4.0 * r);
            stop.passengers = last ? 0 : int(std::lround(PassengersWaiting(activity, tdb, stop.platformItem) * scale));
        }
    }
}

QString VehicleFileOf(const QString &path) {
    if (path.isEmpty())
        return QString();
    const QString root = QDir::cleanPath(QDir::current().absoluteFilePath(ContentPath::normalize(Game::root)));
    const QString file = QDir::cleanPath(QDir::current().absoluteFilePath(ContentPath::normalize(path)));
    if (file.size() > root.size() + 1 && file.startsWith(root, Qt::CaseInsensitive) && file[root.size()] == '/')
        return file.mid(root.size() + 1);
    return file;
}

QString VehicleFilePath(const QString &file) {
    if (file.isEmpty() || QDir::isAbsolutePath(file))
        return file;
    return ContentPath::join(Game::root, file);
}

Eng *EngOfFile(const QString &file, int *id) {
    if (id != nullptr)
        *id = -1;
    EngLib *lib = Game::currentEngLib;
    if (lib == nullptr || file.isEmpty())
        return nullptr;
    const QString path = VehicleFilePath(file);
    int found = lib->getEngByPathid(path);
    if (found < 0) {
        const QString key = ContentPath::key(path);
        for (const auto &entry : lib->eng)
            if (entry.second != nullptr && entry.second->hashid == key) {
                found = entry.first;
                break;
            }
    }
    const QFileInfo info(path);
    if (found < 0 && info.isFile())
        found = lib->addEng(info.path(), info.fileName());
    const auto entry = lib->eng.find(found);
    if (entry == lib->eng.end() || entry->second == nullptr)
        return nullptr;
    if (id != nullptr)
        *id = found;
    return entry->second;
}

namespace {

// The digest's words, in order: numbers to a thousandth (what two builds of
// TSRE make of the same files may differ in the last bits), texts as UTF-8
// after their length, lists after their count.
class Digest {
public:
    // With `text`: each word written there too (digestText).
    explicit Digest(QString *text = nullptr) : text(text) {}
    void add(qint64 value) {
        if (text != nullptr)
            *text += ' ' + QString::number(value);
        char bytes[8];
        for (int i = 0; i < 8; ++i)
            bytes[i] = char((quint64(value) >> (8 * i)) & 0xffu);
        hash.addData(QByteArrayView(bytes, 8));
    }
    void add(int value) { add(qint64(value)); }
    void add(unsigned int value) { add(qint64(value)); }
    void add(size_t value) { add(qint64(value)); }
    void add(bool value) { add(qint64(value ? 1 : 0)); }
    void add(double value) {
        add(std::isfinite(value) ? qint64(std::llround(value * 1000.0)) : std::numeric_limits<qint64>::min());
    }
    void add(float value) { add(double(value)); }
    void add(const QString &words) {
        const QByteArray bytes = words.toUtf8();
        add(qint64(bytes.size()));
        if (text != nullptr)
            *text += " '" + words + "'";
        hash.addData(bytes);
    }
    void tag(const char *what) {
        if (text != nullptr)
            *text += '\n';
        add(QString::fromLatin1(what));
    }
    template <typename T>
    void addAll(const std::vector<T> &values) {
        add(values.size());
        for (const T &value : values)
            add(value);
    }
    QByteArray result() const { return hash.result(); }

private:
    QCryptographicHash hash{QCryptographicHash::Sha256};
    QString *text = nullptr;
};

void addVehicles(Digest &d, const std::vector<Vehicle> &vehicles) {
    d.add(vehicles.size());
    for (const Vehicle &v : vehicles) {
        d.add(v.file);
        d.add(v.flip);
        d.add(v.id);
        d.add(v.number);
        d.add(v.tags);
        d.add(v.lines);
        d.add(v.controlOff);
    }
}

void addIntervals(Digest &d, const std::vector<RouteInterval> &intervals) {
    d.add(intervals.size());
    for (const RouteInterval &i : intervals) {
        d.add(i.node);
        d.add(i.from);
        d.add(i.to);
        d.add(i.start);
    }
}

void addStop(Digest &d, const StopPlan &s) {
    d.add(s.part);
    d.add(s.front);
    d.add(s.platformEnd);
    d.add(s.platformStart);
    d.add(s.arrival);
    d.add(s.departure);
    d.add(s.boarding);
    d.add(s.efficiency);
    d.add(s.platform);
    d.add(s.platformItem);
    d.add(s.entry);
    d.add(s.holdsExit);
    d.add(int(s.exit));
    d.add(s.waitsForSignal);
    d.add(s.signalClearing);
    d.add(s.extendToSignal);
    d.add(s.departsEarly);
    d.add(s.request);
    d.add(s.needed);
    d.add(s.pickUp);
    d.add(s.endStop);
    d.add(s.forcePosition);
    d.add(s.terminal);
    d.add(s.restrictToSignal);
    d.add(s.keepClearFront);
    d.add(s.keepClearRear);
    d.add(s.passengers);
    d.add(s.alighting);
    d.add(s.platformKey);
    d.add(s.connections.size());
    for (const StopPlan::Connection &c : s.connections) {
        d.add(c.train);
        d.add(c.stop);
        d.add(c.maxDelay);
        d.add(c.hold);
    }
}

void addTrain(Digest &d, const TrainPlan &t) {
    d.tag("train");
    d.add(t.id);
    d.add(t.player);
    d.add(t.service);
    d.add(t.serviceTime);
    d.add(t.traffic);
    d.add(t.timetableTrain);
    for (const QString &field : t.fields.values)
        d.add(field);
    d.add(qint64(t.extra.size()));
    for (auto it = t.extra.cbegin(); it != t.extra.cend(); ++it) {
        d.add(it.key());
        d.add(it.value());
    }
    d.add(t.consist);
    addVehicles(d, t.vehicles);
    d.add(t.length);
    d.add(t.maxSpeed);
    d.add(t.efficiency);
    d.add(t.acceleration);
    d.add(t.deceleration);
    d.add(t.accelerationFactor);
    d.add(t.decelerationFactor);
    d.add(t.drivingEfficiency);
    d.add(t.passenger);
    d.add(int(t.driving));
    d.add(t.performance.mass);
    d.add(t.performance.force);
    d.add(t.performance.power);
    d.add(t.performance.davisA);
    d.add(t.performance.davisB);
    d.add(t.performance.davisC);
    d.add(t.startTime);
    d.add(t.startSpeed);
    d.add(t.createTime);
    d.add(t.formedBy);
    d.add(t.staysAtEnd);
    d.add(t.formedOfVehicles);
    d.add(t.createAhead);
    d.add(t.activatedBy);
    d.add(int(t.activation));
    d.add(t.activationStop);
    d.add(t.cruiseSpeed);
    d.add(t.cruiseMaxDelay);
    d.add(t.detaches.size());
    for (const TrainPlan::Detach &detach : t.detaches) {
        d.add(int(detach.where));
        d.add(detach.stop);
        d.add(int(detach.portion));
        d.add(detach.units);
        d.add(detach.forms);
    }
    d.add(t.detachedFrom);
    d.add(t.attachTo);
    d.add(t.attachesAwaited);
    d.add(t.pickup);
    d.add(t.pickupStatic);
    d.add(t.transfers);
    d.add(int(t.transfer.kind));
    d.add(int(t.transfer.portion));
    d.add(t.transfer.units);
    d.add(t.transferTo);
    d.add(t.endAt);
    d.add(t.reversalAt.size());
    for (double at : t.reversalAt)
        d.add(at);
    d.add(t.follows.size());
    for (const FollowPlan &f : t.follows) {
        d.add(f.train);
        d.add(f.section);
        d.add(f.part);
        d.add(f.at);
        d.add(f.otherPart);
        d.add(f.otherLeave);
        d.add(f.maxDelay);
        d.add(f.ownDelay);
        d.add(f.notStarted);
    }
    d.add(t.route.parts.size());
    for (const RouteTrack &part : t.route.parts)
        addIntervals(d, part.intervals());
    d.add(t.route.pathStart);
    d.add(t.route.leadInEnded);
    d.addAll(t.route.partPathStart);
    d.add(t.route.broken);
    d.add(t.startFront);
    d.add(t.stops.size());
    for (const StopPlan &stop : t.stops)
        addStop(d, stop);
    d.add(t.waits.size());
    for (const WaitPlan &w : t.waits) {
        d.add(w.part);
        d.add(w.front);
        d.add(w.value);
        d.add(w.keep);
        d.add(w.keepFront);
    }
    d.add(t.limits.size());
    for (const std::vector<SpeedLimit> &limits : t.limits) {
        d.add(limits.size());
        for (const SpeedLimit &limit : limits) {
            d.add(limit.from);
            d.add(limit.to);
            d.add(limit.speed);
        }
    }
    d.add(t.passing.size());
    for (const PassingPlan &p : t.passing) {
        d.add(p.part);
        d.add(p.from);
        d.add(p.to);
        addIntervals(d, p.track.intervals());
    }
    d.addAll(t.workFrom);
    d.addAll(t.workTo);
    d.add(t.shunting.size());
    for (const TrainPlan::ShuntRange &range : t.shunting) {
        d.add(range.part);
        d.add(range.from);
        d.add(range.to);
    }
}

void addEvent(Digest &d, const EventPlan &e) {
    d.tag("event");
    d.add(e.id);
    d.add(e.index);
    d.add(e.name);
    d.add(int(e.kind));
    d.add(e.activation);
    d.add(e.reversible);
    d.add(e.message);
    d.add(e.autoContinue);
    d.add(e.time);
    d.add(e.places.size());
    for (const TrackPlace &place : e.places) {
        d.add(place.node);
        d.add(place.distance);
    }
    d.add(e.radius);
    d.add(e.onStop);
    d.add(e.offTrack);
    d.add(e.offPath);
    d.add(e.trigger);
    d.add(e.triggerMissing);
    d.add(e.speed);
    d.addAll(e.cars);
    d.add(e.siding);
    d.add(e.sidingNode);
    d.add(e.sidingFrom);
    d.add(e.sidingTo);
    d.addAll(e.activate);
    d.addAll(e.restore);
    d.addAll(e.decrease);
    d.addAll(e.increase);
    d.add(e.success);
    d.add(e.failure);
    d.add(e.restartTrain);
    d.add(e.restartWait);
    d.add(e.restartDelay);
}

}

QByteArray SimulationInput::digest() const {
    return digestOf(nullptr);
}

QString SimulationInput::digestText() const {
    QString text;
    digestOf(&text);
    return text;
}

QByteArray SimulationInput::digestOf(QString *text) const {
    Digest d(text);
    d.tag("TSRE simulation input 1");
    d.add(boardingHolds);
    d.add(step);
    d.add(driven);
    d.add(lineVoltage);
    d.add(characterReach);
    // The outside air: its day and place, and its temperature and what falls
    // each hour of the first day (the route's weather, as the run reads it).
    d.add(air.latitude);
    d.add(air.date.toString(Qt::ISODate));
    d.add(air.snow);
    d.add(air.rain);
    d.add(air.weather != nullptr);
    d.add(air.weatherMidnight);
    for (int hour = 0; hour < 24; ++hour) {
        d.add(air.at(hour * 3600.0, 0.0));
        d.add(air.rainAt(hour * 3600.0));
        d.add(air.snowAt(hour * 3600.0));
    }
    d.add(activity);
    d.add(startTime);
    d.add(routeSpeedLimit);
    d.add(restrictedSpeed);
    d.add(departureStep);
    d.add(int(eventStops));
    d.add(trains.size());
    for (const TrainPlan &train : trains)
        addTrain(d, train);
    d.add(staticConsists.size());
    for (const StaticConsist &c : staticConsists) {
        d.tag("standing");
        d.add(c.name);
        d.add(c.object);
        d.add(c.length);
        addIntervals(d, c.track);
        addVehicles(d, c.vehicles);
    }
    d.add(events.size());
    for (const EventPlan &event : events)
        addEvent(d, event);
    d.add(zones.size());
    for (const Zone &zone : zones)
        for (int end = 0; end < 2; ++end) {
            d.add(zone.node[end]);
            d.add(zone.distance[end]);
        }
    d.add(workOrders.size());
    for (const WorkOrder &order : workOrders) {
        d.add(order.event);
        d.add(order.planned);
        d.add(order.impractical);
        d.add(order.active);
    }
    return d.result();
}

std::vector<QByteArray> SimulationInput::trainDigests() const {
    std::vector<QByteArray> digests;
    digests.reserve(trains.size());
    for (const TrainPlan &train : trains) {
        Digest d;
        d.tag("TSRE simulation train 1");
        addTrain(d, train);
        digests.push_back(d.result());
    }
    return digests;
}

namespace {

std::atomic<unsigned int> nextRun{1};

const TRitem *platformItem(TDB *tdb, int id) {
    auto it = tdb->trackItems.find(id);
    if (it == tdb->trackItems.end() || it->second == nullptr || it->second->platformTrItemData == nullptr)
        return nullptr;
    return it->second;
}

int passengersWaiting(Activity *activity, TDB *tdb, int platformId) {
    return PassengersWaiting(activity, tdb, platformId);
}

bool sameName(const QString &a, const QString &b) {
    return a.compare(b, Qt::CaseInsensitive) == 0;
}

Eng *engOf(int engId) {
    if (engId < 0 || Game::currentEngLib == nullptr)
        return nullptr;
    auto e = Game::currentEngLib->eng.find(engId);
    return e != Game::currentEngLib->eng.end() ? e->second : nullptr;
}

// A consist's vehicle as the core sees it: its file's definition, shared.
Vehicle VehicleOf(const Consist::EngItem &item) {
    Vehicle vehicle;
    vehicle.flip = item.flip;
    vehicle.number = QString::number(item.uid);
    if (const Eng *eng = engOf(item.eng)) {
        vehicle.definition = eng->definition;
        vehicle.file = VehicleFileOf(eng->pathid);
    }
    vehicle.lines = item.coupling.isEmpty() ? -1 : ParseLines(item.coupling);
    vehicle.controlOff = item.controlOff;
    return vehicle;
}

// A place of the activity (tile x, tile z, x, z as its files have them) on
// the nearest track, as the editor finds it.
bool placeOnTrack(TDB *tdb, const float *tile, int &node, float &distance) {
    float posT[2] = {tile[0], -tile[1]};
    float pos[3] = {tile[2], 0.0f, -tile[3]};
    float tpos[3] = {0.0f, 0.0f, 0.0f};
    if (tdb->findNearestPositionOnTDB(posT, pos, nullptr, tpos, false) < 0 || tpos[0] < 1.0f)
        return false;
    node = int(tpos[0]);
    distance = tpos[1];
    return true;
}

// The activity's loose consists on the track, placed as the editor places
// them (Consist::initOnTrack): the first vehicle's middle at the object's
// place, the rest behind it.
std::vector<StaticConsist> StaticConsists(Activity *activity, TDB *tdb) {
    std::vector<StaticConsist> consists;
    for (int i = 0; i < activity->activityObjects.size(); ++i) {
        ActivityObject *object = activity->activityObjects[i];
        if (object == nullptr || object->objectTypeId != ActivityObject::WAGONLIST || object->con == nullptr
                || object->con->engItems.isEmpty())
            continue;
        StaticConsist consist;
        consist.name = object->con->showName;
        consist.object = i;
        float first = 0.0f;
        for (int v = 0; v < object->con->engItems.size(); ++v) {
            const Consist::EngItem &item = object->con->engItems[v];
            Vehicle vehicle = VehicleOf(item);
            vehicle.id = unsigned(object->id) * 65536u + unsigned(item.uid);
            if (v == 0)
                first = vehicle.length();
            consist.length += vehicle.length();
            consist.vehicles.push_back(vehicle);
        }
        int node = -1;
        float distance = 0.0f;
        if (consist.length <= 0.0f || !placeOnTrack(tdb, object->tile, node, distance))
            continue;
        const bool forward = object->direction == 0;
        // To the first vehicle's front, then back along the whole consist.
        const QVector<PathTrack::Leg> ahead = PathTrack::follow(tdb, node, distance, forward, first * 0.5f);
        if (ahead.isEmpty())
            continue;
        const PathTrack::Leg &front = ahead.last();
        for (const PathTrack::Leg &leg : PathTrack::follow(tdb, front.track, front.to, !forward, consist.length)) {
            RouteInterval interval;
            interval.node = leg.track;
            interval.from = leg.from;
            interval.to = leg.to;
            consist.track.push_back(interval);
        }
        consists.push_back(consist);
    }
    return consists;
}

// An AI train of the input by its service and start time (-1 any), as Open
// Rails finds a triggering or restarted train; -1 none.
int aiTrainOf(const SimulationInput &input, const QString &service, int time) {
    for (const TrainPlan &train : input.trains)
        if (!train.player && sameName(train.service, service) && (time < 0 || train.serviceTime == time))
            return train.id;
    return -1;
}

EventPlan::Kind kindOf(const ActivityEvent &event) {
    if (event.category == ActivityEvent::CategoryTime)
        return EventPlan::Time;
    if (event.category == ActivityEvent::CategoryLocation)
        return EventPlan::Location;
    switch (event.eventType) {
    case ActivityEvent::EventTypeAllstops: return EventPlan::AllStops;
    case ActivityEvent::EventTypeAssembleTrain: return EventPlan::AssembleTrain;
    case ActivityEvent::EventTypeAssembleTrainAtLocation: return EventPlan::AssembleTrainAtLocation;
    case ActivityEvent::EventTypeDropoffWagonsAtLocation: return EventPlan::DropOffWagonsAtLocation;
    case ActivityEvent::EventTypePickupWagons: return EventPlan::PickUpWagons;
    case ActivityEvent::EventTypePickupPassengers: return EventPlan::PickUpPassengers;
    case ActivityEvent::EventTypeReachSpeed: return EventPlan::ReachSpeed;
    default: return EventPlan::Other;
    }
}

// The activity's events as the core checks them (task 06): a location
// event's point on the track within 2.5 m of it (Open Rails'
// MaximumCenterlineOffset), sidings between their two items, outcomes by
// the events' places in the list.
std::vector<EventPlan> Events(Activity *activity, TDB *tdb, const SimulationInput &input, QStringList &warnings) {
    std::vector<EventPlan> plans;
    const auto byId = [activity](int id) {
        std::vector<int> found;
        for (int k = 0; k < activity->event.size(); ++k)
            if (activity->event[k] != nullptr && activity->event[k]->id == id)
                found.push_back(k);
        return found;
    };
    for (int i = 0; i < activity->event.size(); ++i) {
        const ActivityEvent *event = activity->event[i];
        if (event == nullptr)
            continue;
        EventPlan plan;
        plan.id = event->id;
        plan.index = i;
        plan.name = event->name.isEmpty() ? QString::number(event->id) : event->name;
        plan.kind = kindOf(*event);
        plan.activation = event->activationLevel != -99999 ? event->activationLevel : 0;
        plan.reversible = event->reversableEvent;
        plan.autoContinue = event->ortsContinue != -99999 ? event->ortsContinue : -1;
        plan.time = event->time != -99999 ? event->time : 0;
        plan.speed = event->speed != -99999 ? event->speed : 0.0f;
        const QString &name = plan.name;
        if (plan.kind == EventPlan::Location && event->location != nullptr) {
            plan.radius = event->location[4];
            plan.onStop = event->triggerOnStop == 1;
            float posT[2] = {event->location[0], -event->location[1]};
            float pos[3] = {event->location[2], 0.0f, -event->location[3]};
            QVector<TDB::IntersectionPoint> points;
            tdb->findNearestPositionsOnTDB(posT, pos, points, 2.5f, false);
            for (const TDB::IntersectionPoint &point : points) {
                TrackPlace place{int(point.idx), point.m};
                bool seen = false;
                for (const TrackPlace &other : plan.places)
                    seen = seen || (other.node == place.node && std::fabs(other.distance - place.distance) < 0.5f);
                if (!seen)
                    plan.places.push_back(place);
            }
            if (plan.places.empty()) {
                QVector<TDB::IntersectionPoint> further;
                tdb->findNearestPositionsOnTDB(posT, pos, further, 50.0f, false);
                for (const TDB::IntersectionPoint &point : further)
                    plan.offTrack = plan.offTrack < 0.0f ? point.distance : std::min(plan.offTrack, point.distance);
            }
            if (!event->triggeringService.isEmpty()) {
                plan.trigger = aiTrainOf(input, event->triggeringService, event->triggeringTime);
                if (plan.trigger < 0) {
                    plan.triggerMissing = event->triggeringService;
                    warnings << QString("event %1: its triggering train %2 is not in the activity").arg(name, event->triggeringService);
                }
            }
            // The path of the train it looks at: does it pass the places;
            // else how near its track comes.
            const TrainPlan *looked = nullptr;
            for (const TrainPlan &train : input.trains)
                if (plan.trigger >= 0 ? train.id == plan.trigger : train.player)
                    looked = &train;
            const auto onPath = [looked](int node, float distance) {
                if (looked != nullptr)
                    for (const RouteTrack &part : looked->route.parts)
                        for (const RouteInterval &interval : part.intervals())
                            if (interval.node == node && distance >= std::min(interval.from, interval.to) - 1e-3f
                                    && distance <= std::max(interval.from, interval.to) + 1e-3f)
                                return true;
                return false;
            };
            bool passed = false;
            for (const TrackPlace &place : plan.places)
                passed = passed || onPath(place.node, place.distance);
            if (!passed && looked != nullptr) {
                QVector<TDB::IntersectionPoint> around;
                tdb->findNearestPositionsOnTDB(posT, pos, around, 30.0f, false);
                for (const TDB::IntersectionPoint &point : around)
                    if (onPath(int(point.idx), point.m))
                        plan.offPath = plan.offPath < 0.0f ? point.distance : std::min(plan.offPath, point.distance);
            }
        }
        for (const ActivityEvent::WagonList &wagon : event->wagonList)
            plan.cars.push_back(wagon.uid);
        if ((plan.kind == EventPlan::AssembleTrainAtLocation || plan.kind == EventPlan::DropOffWagonsAtLocation)
                && event->sidingItem >= 0) {
            // A siding item and the one it links to; without them the place
            // always matches (Open Rails).
            auto found = tdb->trackItems.find(event->sidingItem);
            TRitem *a = found != tdb->trackItems.end() ? found->second : nullptr;
            TRitem *b = nullptr;
            if (a != nullptr && a->type == "sidingitem" && a->platformTrItemData != nullptr) {
                auto linked = tdb->trackItems.find(int(a->platformTrItemData[1]));
                b = linked != tdb->trackItems.end() ? linked->second : nullptr;
            }
            if (a != nullptr && b != nullptr) {
                const int nodeA = tdb->findTrItemNodeId(int(a->trItemId)), nodeB = tdb->findTrItemNodeId(int(b->trItemId));
                plan.siding = true;
                if (nodeA >= 0 && nodeA == nodeB) {
                    plan.sidingNode = nodeA;
                    plan.sidingFrom = std::min(a->getTrackPosition(), b->getTrackPosition());
                    plan.sidingTo = std::max(a->getTrackPosition(), b->getTrackPosition());
                } else {
                    warnings << QString("event %1: its siding's two ends are not on one track node").arg(name);
                }
            }
        }
        for (const ActivityEvent::Outcome *outcome : event->outcomes) {
            if (outcome == nullptr)
                continue;
            switch (outcome->type) {
            case ActivityEvent::Outcome::TypeDisplayMessage:
                plan.message = plan.message || !outcome->value.toString().isEmpty();
                break;
            case ActivityEvent::Outcome::TypeActivitySuccess:
                plan.success = true;
                break;
            case ActivityEvent::Outcome::TypeActivityFail:
                plan.failure = true;
                break;
            case ActivityEvent::Outcome::TypeActivateEvent:
                for (int k : byId(outcome->value.toInt()))
                    plan.activate.push_back(k);
                break;
            case ActivityEvent::Outcome::TypeRestorAactLevel:
                for (int k : byId(outcome->value.toInt()))
                    plan.restore.push_back(k);
                break;
            case ActivityEvent::Outcome::TypeDecActLevel:
                for (int k : byId(outcome->value.toInt()))
                    plan.decrease.push_back(k);
                break;
            case ActivityEvent::Outcome::TypeIncActLevel:
                for (int k : byId(outcome->value.toInt()))
                    plan.increase.push_back(k);
                break;
            case ActivityEvent::Outcome::TypeORTSRestartWaitingTrain:
                if (outcome->restartService.isEmpty())
                    break;
                plan.restartTrain = aiTrainOf(input, outcome->restartService, outcome->restartTime);
                plan.restartWait = outcome->restartWaitingPoint;
                plan.restartDelay = outcome->restartDelay;
                if (plan.restartTrain < 0)
                    warnings << QString("event %1: the train to restart, %2, is not in the activity").arg(name, outcome->restartService);
                break;
            default:
                break;
            }
        }
        plans.push_back(plan);
    }
    // Outcomes name events by their place in the activity's list; the core
    // keeps the plans in that order without the missing ones.
    std::vector<int> place(size_t(activity->event.size()), -1);
    for (size_t k = 0; k < plans.size(); ++k)
        place[size_t(plans[k].index)] = int(k);
    for (EventPlan &plan : plans)
        for (std::vector<int> *list : {&plan.activate, &plan.restore, &plan.decrease, &plan.increase})
            for (int &k : *list)
                k = place[size_t(k)];
    return plans;
}

}

size_t SimulationInput::memory(bool withGeometry) const {
    size_t bytes = sizeof(SimulationInput) + trains.capacity() * sizeof(TrainPlan);
    for (const TrainPlan &train : trains) {
        bytes += train.vehicles.capacity() * sizeof(Vehicle) + train.stops.capacity() * sizeof(StopPlan)
                + train.waits.capacity() * sizeof(WaitPlan)
                + train.route.parts.capacity() * sizeof(RouteTrack) + train.route.partPathStart.capacity() * sizeof(double);
        for (const RouteTrack &part : train.route.parts)
            bytes += part.intervals().capacity() * sizeof(RouteInterval);
    }
    if (withGeometry && geometry != nullptr)
        bytes += geometry->memory();
    return bytes;
}

std::vector<SpeedLimit> SpeedLimits(const Projection &way, const TrackNetwork &network, bool passenger,
                                    const std::vector<std::pair<double, double>> &zones, float zoneSpeed,
                                    double partLength, float startSpeed) {
    // Where the posts' limit changes (a negative speed: none).
    std::vector<std::pair<double, float>> changes;
    for (const ProjectedItem &item : way.speedPosts) {
        const SpeedPost &post = network.speedPosts()[size_t(item.index)];
        if (post.kind == SpeedPost::Resume)
            changes.push_back({item.at, -1.0f});
        else if (post.kind == SpeedPost::Limit && (passenger ? post.passenger : post.freight) && post.speed > 0.0f)
            changes.push_back({item.at, post.speed});
    }
    std::vector<double> cuts = {0.0, partLength};
    for (const auto &change : changes)
        cuts.push_back(change.first);
    for (const auto &zone : zones) {
        cuts.push_back(zone.first);
        cuts.push_back(zone.second);
    }
    std::sort(cuts.begin(), cuts.end());
    std::vector<SpeedLimit> limits;
    size_t change = 0;
    // From the part's start, the limit a post behind it set.
    float post = startSpeed;
    for (size_t k = 0; k + 1 < cuts.size(); ++k) {
        const double from = std::max(0.0, cuts[k]), to = std::min(partLength, cuts[k + 1]);
        while (change < changes.size() && changes[change].first <= from + 1e-6)
            post = changes[change++].second;
        if (to - from < 1e-3)
            continue;
        float speed = post;
        for (const auto &zone : zones)
            if (zone.first < to - 1e-6 && zone.second > from + 1e-6)
                speed = speed > 0.0f ? std::min(speed, zoneSpeed) : zoneSpeed;
        if (speed <= 0.0f)
            continue;
        if (!limits.empty() && std::fabs(limits.back().to - from) < 1e-6 && limits.back().speed == speed)
            limits.back().to = to;
        else
            limits.push_back({from, to, speed});
    }
    return limits;
}

Rates RatesOf(const std::vector<Vehicle> &vehicles, float top) {
    Rates rates;
    // A freight wagon makes it a freight train (Open Rails).
    bool freight = false;
    for (const Vehicle &vehicle : vehicles)
        freight = freight || vehicle.type() == 2;
    rates.passenger = !freight;
    if (freight) {
        rates.acceleration = 0.5f;
        rates.deceleration = 0.5f;
        return rates;
    }
    rates.acceleration = 1.0f;
    rates.deceleration = top > 55.0f ? 2.5f : top > 40.0f ? 1.5f : 1.0f;
    // An EMU: electric power cars with passengers at both ends.
    const auto powerCar = [](const Vehicle &vehicle) { return vehicle.type() == 4 && vehicle.passengerCapacity(); };
    if (rates.deceleration == 1.0f && !vehicles.empty() && powerCar(vehicles.front()) && powerCar(vehicles.back())) {
        rates.acceleration = 1.5f;
        rates.deceleration = 2.0f;
    }
    return rates;
}

void SetRates(TrainPlan &train, float topSpeed) {
    const Rates rates = RatesOf(train.vehicles, topSpeed >= 0.0f ? topSpeed : train.maxSpeed);
    train.passenger = rates.passenger;
    train.acceleration = rates.acceleration * train.accelerationFactor;
    train.deceleration = rates.deceleration * train.decelerationFactor;
}

Performance PerformanceOf(const std::vector<Vehicle> &vehicles) {
    Performance p;
    for (size_t i = 0; i < vehicles.size(); ++i) {
        const Vehicle &vehicle = vehicles[i];
        p.mass += vehicle.mass();
        p.force += vehicle.force();
        p.power += vehicle.power();
        p.davisA += vehicle.davis(0);
        p.davisB += vehicle.davis(1);
        p.davisC += i == 0 ? vehicle.davisLeading() : vehicle.davis(2);
    }
    return p;
}

Driving DrivingOf(const std::vector<Vehicle> &vehicles) {
    bool known = !vehicles.empty();
    double force = 0.0, power = 0.0;
    for (const Vehicle &vehicle : vehicles) {
        known = known && vehicle.mass() > 0.0;
        force += vehicle.force();
        power += vehicle.power();
    }
    return known && (force > 0.0 || power > 0.0) ? Driving::Physics : Driving::Simple;
}

namespace {
// A route part's first and last places on the track (a node, a distance,
// the way it runs there); false for a part off the track.
bool partEnd(const RouteTrack &part, bool last, int &node, float &distance, bool &forward) {
    const std::vector<RouteInterval> &intervals = part.intervals();
    for (size_t k = 0; k < intervals.size(); ++k) {
        const RouteInterval &interval = intervals[last ? intervals.size() - 1 - k : k];
        if (interval.node <= 0 || std::fabs(interval.to - interval.from) < 1e-4f)
            continue;
        node = interval.node;
        distance = last ? interval.to : interval.from;
        forward = interval.forward();
        return true;
    }
    return false;
}

// A place on the track within reach of a part's end along the track:
// behind its start (`beyond` false) or past its end.
bool placeNear(const TrackNetwork &network, const RouteTrack &part, bool beyond, int node, float distance) {
    int n = -1;
    float d = 0.0f;
    bool forward = true;
    if (!partEnd(part, beyond, n, d, forward))
        return false;
    bool found = false;
    network.walk(n, d, beyond ? forward : !forward, 20000.0, [&](int at, float from, float to, bool) {
        found = at == node && distance >= std::min(from, to) - 0.05f && distance <= std::max(from, to) + 0.05f;
        return found;
    });
    return found;
}
}

float PartSpeedBehind(const TrackNetwork &network, const RouteTrack &part, bool passenger) {
    int node = -1;
    float distance = 0.0f;
    bool forward = true;
    return partEnd(part, false, node, distance, forward) ? network.speedBehind(node, distance, forward, passenger)
                                                        : -1.0f;
}

void FinishPart(const SimulationInput &input, const TrainPlan &plan, const RouteTrack &part, Projection &way,
                std::vector<SpeedLimit> &limits) {
    way = input.network->project(part);
    // The zones this part passes: both their ends on it; or one, the other
    // behind its start (the train starts in the zone) or past its end (it
    // reverses or ends in it), as Open Rails finds a zone's posts.
    std::vector<std::pair<double, double>> passed;
    for (const SimulationInput::Zone &zone : input.zones) {
        double a = 0.0, b = 0.0;
        const bool first = part.find(zone.node[0], zone.distance[0], a);
        const bool second = part.find(zone.node[1], zone.distance[1], b);
        if (first && second) {
            passed.push_back({std::min(a, b), std::max(a, b)});
        } else if (first != second) {
            const double at = first ? a : b;
            const int other = first ? 1 : 0;
            if (placeNear(*input.network, part, false, zone.node[other], zone.distance[other]))
                passed.push_back({0.0, at});
            else if (placeNear(*input.network, part, true, zone.node[other], zone.distance[other]))
                passed.push_back({at, part.length()});
        }
    }
    limits = SpeedLimits(way, *input.network, plan.passenger, passed, input.restrictedSpeed, part.length(),
                         PartSpeedBehind(*input.network, part, plan.passenger));
}

namespace {

// One consist of a train, the other way round (a timetable's `$reverse`)
// or not.
struct ConsistPart {
    const Consist *consist = nullptr;
    bool reverse = false;
};

// A train's vehicles from its consists in order (one turned: its vehicles
// the other way, each flipped), its length, its performance and driving
// (task 03), its top speed: the consist files' MaxVelocity (as Open Rails
// takes it, the lowest of several), else the slowest engine's. The
// player's train's vehicles are consist 0 of the wagon lists. A train not
// driven (a timetable's static one) gets its vehicles and length only.
void vehiclesOf(SimulationInput &input, TrainPlan &plan, const std::vector<ConsistPart> &parts, bool player,
                const QString &name, bool driven = true) {
    float engineSpeed = 0.0f;
    float fileSpeed = 0.0f;
    QStringList missing;
    for (const ConsistPart &part : parts) {
        std::vector<Vehicle> vehicles;
        QSet<int> uids;
        QStringList repeated;
        for (const Consist::EngItem &item : part.consist->engItems) {
            Vehicle vehicle = VehicleOf(item);
            // Its id (task characters 04, the user's 2026-12-01: every car
            // one, unique in the run, as MSTS makes it of its train and its
            // UiD): the player's train consist 0, as the activity's wagon
            // lists name its cars; another its number in the run + 1 (the
            // activity's objects, its loose consists, are numbered from
            // 32768). A UiD its consist repeats: told, its id made unique
            // by UniqueCarIds.
            vehicle.id = player ? unsigned(item.uid) : CarId(unsigned(plan.id) + 1u, item.uid);
            if (uids.contains(item.uid) && !repeated.contains(QString::number(item.uid)))
                repeated << QString::number(item.uid);
            uids.insert(item.uid);
            if (vehicle.maxSpeed() > 0.0f)
                engineSpeed = engineSpeed > 0.0f ? std::min(engineSpeed, vehicle.maxSpeed()) : vehicle.maxSpeed();
            if (vehicle.mass() <= 0.0) {
                const Eng *eng = engOf(item.eng);
                const QString what = eng != nullptr ? eng->name : QString::number(item.eng);
                if (!missing.contains(what))
                    missing << what;
            }
            vehicles.push_back(vehicle);
        }
        if (!repeated.isEmpty())
            input.warnings << QString("%1: its consist %2 repeats the UiD %3; given other ids")
                                  .arg(name, part.consist->showName.isEmpty() ? part.consist->name : part.consist->showName,
                                       repeated.join(", "));
        if (part.reverse) {
            std::reverse(vehicles.begin(), vehicles.end());
            for (Vehicle &vehicle : vehicles)
                vehicle.flip = !vehicle.flip;
            // Each joint's lines with it: a vehicle's are those to the one
            // behind it in the file, now the one ahead of it.
            for (size_t i = 0; i + 1 < vehicles.size(); ++i)
                vehicles[i].lines = vehicles[i + 1].lines;
            if (!vehicles.empty())
                vehicles.back().lines = -1;
        }
        for (const Vehicle &vehicle : vehicles) {
            plan.length += vehicle.length();
            plan.vehicles.push_back(vehicle);
        }
        if (part.consist->fileMaxVelocity > 0.1f)
            fileSpeed = fileSpeed > 0.0f ? std::min(fileSpeed, part.consist->fileMaxVelocity) : part.consist->fileMaxVelocity;
    }
    if (!driven)
        return;
    // Its performance (task 03), the leading vehicle's air drag its own.
    plan.performance = PerformanceOf(plan.vehicles);
    // Driven with force and mass where every vehicle has its mass and the
    // engines their force or power (task 03), else simply.
    if (missing.isEmpty() && (plan.performance.force > 0.0 || plan.performance.power > 0.0)) {
        plan.driving = Driving::Physics;
    } else {
        plan.driving = Driving::Simple;
        input.warnings << (missing.isEmpty()
                           ? QString("%1: driven simply (its engines have no force or power)").arg(name)
                           : QString("%1: driven simply (no mass for %2)").arg(name, missing.join(", ")));
    }
    plan.maxSpeed = fileSpeed > 0.1f ? fileSpeed : engineSpeed > 0.0f ? engineSpeed : input.routeSpeedLimit;
}

// The train's route on its path: it stands with its rear at the path's
// start, the whole train ahead of it, as Open Rails places trains
// (Simulator.InitializePlayerTrain, AI.cs; task 06). The track behind, the
// train's length, is its route's lead-in: where its first part is shorter
// than the train, it stands back on it.
bool routeOf(SimulationInput &input, TDB *tdb, TrainPlan &plan, Path *path, const QString &name) {
    plan.route = BuildRoute(tdb, path->nodes(), path->legs(), double(plan.length) + 1.0);
    if (plan.route.parts.empty() || plan.route.parts.front().length() <= 0.0) {
        input.warnings << QString("%1: its path has no track").arg(name);
        return false;
    }
    plan.startFront = std::min(plan.route.pathStart + plan.length, plan.route.parts.front().length());
    return true;
}

// The end of a platform its pass does not meet (the path starts or ends
// inside the platform: one item met, at `stop`'s platformStart and
// platformEnd): where the route has it (the lead-in behind the path's
// start), else as far from the one met as the platform is long, behind it
// or ahead up to the route's end (Open Rails takes a platform's ends from
// the platform; for a path not through it, to its last section's end,
// TTTrain.CalculateStationStopPosition). Behind or ahead: along the item's
// node where both items are on one, else by the route end the one met is
// nearer.
void otherPlatformEnd(TDB *tdb, const TrainPlan &plan, int metItem, StopPlan &stop) {
    // (Not platformItem's: getTrackPosition is not const.)
    const auto item = [tdb](int id) -> TRitem * {
        const auto it = tdb->trackItems.find(id);
        return it != tdb->trackItems.end() && it->second != nullptr && it->second->platformTrItemData != nullptr
                ? it->second : nullptr;
    };
    TRitem *met = tdb != nullptr ? item(metItem) : nullptr;
    TRitem *other = met != nullptr ? item(int(met->platformTrItemData[1])) : nullptr;
    if (other == nullptr || size_t(stop.part) >= plan.route.parts.size())
        return;
    const RouteTrack &track = plan.route.parts[size_t(stop.part)];
    const double at = stop.platformEnd;
    const int metNode = tdb->findTrItemNodeId(int(met->trItemId));
    const int otherNode = tdb->findTrItemNodeId(int(other->trItemId));
    double found = 0.0;
    if (otherNode >= 0 && track.find(otherNode, other->getTrackPosition(), found)) {
        stop.platformStart = std::min(at, found);
        stop.platformEnd = std::max(at, found);
        return;
    }
    double length = 0.0;
    bool ahead = false;
    if (metNode >= 0 && metNode == otherNode) {
        const double delta = double(other->getTrackPosition()) - double(met->getTrackPosition());
        length = std::fabs(delta);
        ahead = (delta > 0.0) == track.locate(at).forward;
    } else if (met->trItemRData != nullptr && other->trItemRData != nullptr) {
        const double dx = (double(other->trItemRData[3]) - double(met->trItemRData[3])) * 2048.0
                + double(other->trItemRData[0]) - double(met->trItemRData[0]);
        const double dz = (double(other->trItemRData[4]) - double(met->trItemRData[4])) * 2048.0
                + double(other->trItemRData[2]) - double(met->trItemRData[2]);
        length = std::hypot(dx, dz);
        const double start = stop.part == 0 ? plan.route.pathStart : 0.0;
        ahead = track.length() - at < at - start;
    }
    if (ahead)
        stop.platformEnd = std::min(at + length, track.length());
    else
        stop.platformStart = at - length;
}

// A station stop at a pass of the path by a platform: centred on the
// platform, a longer train overhanging both ends; false beyond the route.
// A pass meeting one of the platform's items: its other end found
// (otherPlatformEnd; the user's report 2026-11-18, PRUDNIK's 1707 at Nysa,
// its path starting inside the platform: centred on the far item alone,
// half the train stood beyond the platform).
bool stopAt(TDB *tdb, const TrainPlan &plan, const Path::PathObject &pass, StopPlan &stop) {
    double nearEnd = 1e12, farEnd = -1e12;
    for (const QPair<int, float> &met : pass.items) {
        nearEnd = std::min(nearEnd, double(met.second));
        farEnd = std::max(farEnd, double(met.second));
    }
    double nearRoute = 0.0;
    int nearPart = 0;
    if (!plan.route.place(farEnd, stop.part, stop.front) || !plan.route.place(nearEnd, nearPart, nearRoute))
        return false;
    if (nearPart != stop.part)
        nearRoute = 0.0;
    stop.platformEnd = stop.front;
    stop.platformStart = nearRoute;
    if (pass.items.size() == 1)
        otherPlatformEnd(tdb, plan, pass.items.first().first, stop);
    stop.front = stop.platformEnd;
    const double platformLength = stop.platformEnd - stop.platformStart;
    stop.front = std::clamp(stop.front - 0.5 * (platformLength - plan.length), 0.0,
                            plan.route.parts[size_t(stop.part)].length());
    return true;
}

// A train starting at its first stop's platform is at that station from
// its start and stands where it is until it leaves (Open Rails'
// CheckInitialStation, by Train.CheckStationPosition's cases): its rear
// inside the platform, its front inside with more than half the train
// behind it on the platform, its front past the platform's end by less
// than a third of the train, or the train spanning the platform. Not the
// player's train (driven, or its autopilot's). The user's report
// 2026-11-18: PRUDNIK's 1707, made just inside Nysa's platform, drove on
// to its middle (its far end before otherPlatformEnd) and its people stood
// behind it.
void standAtStart(TrainPlan &plan) {
    if (plan.player || plan.stops.empty() || plan.stops.front().part != 0)
        return;
    StopPlan &stop = plan.stops.front();
    const double front = plan.startFront, rear = front - double(plan.length);
    const double start = stop.platformStart, end = stop.platformEnd;
    const bool atStation = (rear >= start && rear <= end)
            || (front >= start && front <= end && front - start > 0.5 * double(plan.length))
            || (front > end && front - end < double(plan.length) / 3.0)
            || (rear <= start && front >= end);
    if (atStation)
        stop.front = front;
}

// The route parts' ways and speed limits, and the path's passing paths.
void finishTrain(SimulationInput &input, TDB *tdb, TrainPlan &plan, Path *path) {
    const QVector<PathTrack::Node> &nodes = path->nodes();
    const QVector<PathTrack::Leg> &legs = path->legs();
    for (const RouteTrack &part : plan.route.parts) {
        plan.projection.emplace_back();
        plan.limits.emplace_back();
        FinishPart(input, plan, part, plan.projection.back(), plan.limits.back());
    }
    // Passing paths: each where the main route leaves it and rejoins
    // it, and its own track between.
    {
        QVector<double> nodeDown(nodes.size(), 0.0);
        for (int k = 1; k < nodes.size() && k - 1 < legs.size(); ++k)
            nodeDown[k] = nodeDown[k - 1] + std::fabs(double(legs[k - 1].to) - double(legs[k - 1].from));
        for (const PathSnapshot::Passing &side : path->passingPaths()) {
            if (side.from < 0 || side.to >= nodes.size() || side.from >= side.to)
                continue;
            QVector<PathTrack::Node> around;
            around << nodes[side.from] << side.nodes << nodes[side.to];
            const QVector<PathTrack::Leg> sideLegs = PathTrack::legs(tdb, around);
            bool broken = sideLegs.isEmpty();
            for (const PathTrack::Leg &leg : sideLegs)
                broken = broken || leg.broken;
            PassingPlan passing;
            int partTo = -1;
            if (broken || !plan.route.place(nodeDown[side.from], passing.part, passing.from)
                    || !plan.route.place(nodeDown[side.to], partTo, passing.to) || partTo != passing.part
                    || passing.to <= passing.from)
                continue;
            for (const PathTrack::Leg &leg : sideLegs)
                passing.track.append(leg.track, leg.from, leg.to);
            if (passing.track.length() > 0.0)
                plan.passing.push_back(passing);
        }
        std::sort(plan.passing.begin(), plan.passing.end(), [](const PassingPlan &a, const PassingPlan &b) {
            return a.part != b.part ? a.part < b.part : a.from < b.from;
        });
    }
}

// A platform of station `key` on vector node `track` beyond a path's end
// there (`edge`; `away` +1 or -1, the way along the node from the path): a
// station on the path's route as Open Rails counts one, its route holding
// the whole track section at each end of the path (sections split at
// signals only, Signals.InsertNode). The nearest such platform: an item of
// it and its ends along the node, nearer first; none when there is none or
// a signal is between.
const TRitem *platformBeyond(TDB *tdb, int track, float edge, float away, const QString &key, float &nearEnd,
                             float &farEnd) {
    auto it = tdb->trackNodes.find(track);
    const TRnode *vector = it != tdb->trackNodes.end() ? it->second : nullptr;
    float nearest = 1e30f, signal = 1e30f;
    const TRitem *platform = nullptr;
    for (int i = 0; vector != nullptr && i < vector->iTri; ++i) {
        auto found = tdb->trackItems.find(vector->trItemRef[i]);
        TRitem *item = found != tdb->trackItems.end() ? found->second : nullptr;
        if (item == nullptr)
            continue;
        const float beyond = (item->getTrackPosition() - edge) * away;
        if (beyond <= 0.0f)
            continue;
        if (item->type == "signalitem") {
            signal = std::min(signal, beyond);
            continue;
        }
        if (item->platformTrItemData == nullptr || item->type != "platformitem" || beyond >= nearest
                || item->stationName.trimmed().toLower() != key)
            continue;
        auto partner = tdb->trackItems.find(int(item->platformTrItemData[1]));
        if (partner == tdb->trackItems.end() || partner->second == nullptr
                || tdb->findTrItemNodeId(int(partner->first)) != track)
            continue;
        const float other = (partner->second->getTrackPosition() - edge) * away;
        nearest = std::min(beyond, other);
        nearEnd = edge + away * nearest;
        farEnd = edge + away * std::max(beyond, other);
        platform = item;
    }
    return nearest < signal ? platform : nullptr;
}

// The platform item a pass leaves its platform at: its own (Path::PathObject
// takes the last met), but where the path ends inside the platform (its
// other item not met, on the last leg's track beyond the path's end) that
// other item.
int leavingItem(TDB *tdb, const Path::PathObject &pass, const QVector<PathTrack::Leg> &legs) {
    auto found = tdb->trackItems.find(pass.trItemId);
    const TRitem *item = found != tdb->trackItems.end() ? found->second : nullptr;
    if (item == nullptr || item->platformTrItemData == nullptr || legs.isEmpty() || legs.last().broken)
        return pass.trItemId;
    const int partnerId = int(item->platformTrItemData[1]);
    if (pass.meets(partnerId))
        return pass.trItemId;
    auto partner = tdb->trackItems.find(partnerId);
    const PathTrack::Leg &last = legs.last();
    if (partner == tdb->trackItems.end() || partner->second == nullptr || tdb->findTrItemNodeId(partnerId) != last.track)
        return pass.trItemId;
    const float at = partner->second->getTrackPosition();
    return (last.forward() ? at > last.to : at < last.to) ? partnerId : pass.trItemId;
}

// Each platform of station `key` the path reverses inside: an item of it
// on the leg before a reversal, its other on the same node beyond (task 08,
// phase 7); `take` is given the item and the distances down the path to it
// and to the reversal. The first it takes; none when it takes none.
const TRitem *reversalPlatform(TDB *tdb, const QVector<PathTrack::Leg> &legs, const QString &key,
                               const std::function<bool(const TRitem *, double, double)> &take) {
    double down = 0.0;
    for (int i = 0; i + 1 < legs.size(); ++i) {
        const PathTrack::Leg &leg = legs[i], &next = legs[i + 1];
        const double legStart = down;
        down += std::fabs(double(leg.to) - double(leg.from));
        if (leg.broken || next.track != leg.track || std::fabs(next.from - leg.to) >= PathTrack::SamePlace
                || next.forward() == leg.forward())
            continue;
        auto it = tdb->trackNodes.find(leg.track);
        const TRnode *vector = it != tdb->trackNodes.end() ? it->second : nullptr;
        const float away = leg.forward() ? 1.0f : -1.0f;
        for (int t = 0; vector != nullptr && t < vector->iTri; ++t) {
            auto found = tdb->trackItems.find(vector->trItemRef[t]);
            TRitem *item = found != tdb->trackItems.end() ? found->second : nullptr;
            if (item == nullptr || item->type != "platformitem" || item->platformTrItemData == nullptr
                    || item->stationName.trimmed().toLower() != key)
                continue;
            const float at = item->getTrackPosition();
            if ((at - leg.from) * away < -PathTrack::SamePlace || (at - leg.to) * away > 0.0f)
                continue;
            auto partner = tdb->trackItems.find(int(item->platformTrItemData[1]));
            if (partner == tdb->trackItems.end() || partner->second == nullptr
                    || tdb->findTrItemNodeId(int(partner->first)) != leg.track
                    || (partner->second->getTrackPosition() - leg.to) * away <= 0.0f)
                continue;
            if (take(item, legStart + std::fabs(double(at) - double(leg.from)), down))
                return item;
        }
    }
    return nullptr;
}

// A platform of station `key` the path reverses inside: Open Rails' route
// holds the platform's track section, the stop on the subpath before the
// reversal (TTTrain.CalculateStationStopPosition, the path not through the
// station); `stop` there centred on the platform up to the reversal. The
// first such reversal's; none when there is none.
const TRitem *reversalInside(TDB *tdb, const QVector<PathTrack::Leg> &legs, const QString &key,
                             const TrainPlan &plan, StopPlan &stop) {
    return reversalPlatform(tdb, legs, key, [&plan, &stop](const TRitem *, double itemDown, double reversalDown) {
        int nearPart = 0;
        double nearAt = 0.0;
        if (!plan.route.place(itemDown, nearPart, nearAt) || !plan.route.place(reversalDown - 0.01, stop.part, stop.front)
                || nearPart != stop.part)
            return false;
        stop.platformStart = nearAt;
        stop.platformEnd = stop.front;
        stop.front = std::clamp(stop.front - 0.5 * (stop.front - nearAt - plan.length), 0.0, stop.front);
        return true;
    });
}

// An Open Rails timetable's command of that name among `commands`, the
// last given, or none.
const OrTimetable::Command *commandIn(const QVector<OrTimetable::Command> &commands, const QString &name) {
    const OrTimetable::Command *found = nullptr;
    for (const OrTimetable::Command &command : commands)
        if (command.name == name)
            found = &command;
    return found;
}

// A timetable stop's switches from its station's row and then its own cell
// (task 08; the cell's win, Open Rails): the exit signal held (`$hold`,
// `$nohold`; `$forcehold` the first signal beyond the platform), waited for
// before it leaves (`$nowaitsignal`, `$waitsignal`; `$forcewait` the first
// signal beyond), stopped closer to (`$closeupsignal`), the platform's end
// at it (`$extendplatformtosignal`).
void stopSwitches(StopPlan &stop, const QVector<OrTimetable::Command> &commands) {
    for (const OrTimetable::Command &command : commands) {
        if (command.name == "hold") {
            stop.holdsExit = true;
        } else if (command.name == "nohold") {
            stop.holdsExit = false;
        } else if (command.name == "forcehold") {
            stop.holdsExit = true;
            stop.exit = StopPlan::Exit::First;
        } else if (command.name == "nowaitsignal") {
            stop.waitsForSignal = false;
        } else if (command.name == "waitsignal") {
            stop.waitsForSignal = true;
        } else if (command.name == "forcewait") {
            stop.waitsForSignal = true;
            stop.exit = StopPlan::Exit::First;
        } else if (command.name == "closeupsignal") {
            // Open Rails' TTTrain.keepDistanceCloseupSignalM.
            stop.signalClearing = 7.0;
        } else if (command.name == "extendplatformtosignal") {
            stop.extendToSignal = true;
        }
    }
}

// A number 0 to 99 drawn from a text (FNV-1a): a request stop's need the
// same in every run (Open Rails draws at random).
int drawOf(const QString &text) {
    quint32 hash = 2166136261u;
    for (const QChar c : text) {
        hash = (hash ^ c.unicode()) * 16777619u;
    }
    return int(hash % 100u);
}

// Task 08, phase 8: a timetable stop's commands that make its times and
// place (Open Rails' StopInfo.BuildStopInfo; the station's row's added
// after the cell's): `$stoptime=n` the least time standing (the station's
// last, so it wins), `$terminal` (either), `$restrictplatformtosignal`
// (either), `$keepclear /front /rear /force` and `$endstop` (the cell's).
// A request stop's need (`$req /pu /pd`, the cell's after the station's):
// a pick-up with /pu per cent, a set-down with /pd, 25 each by default
// (RequestStop.SetStopDetails, each "<= p" of 0 to 99), drawn from the
// train's and station's names.
void stopCommands(StopPlan &stop, int &least, const QVector<OrTimetable::Command> &cell,
                  const QVector<OrTimetable::Command> &station, const QString &train) {
    for (const QVector<OrTimetable::Command> *list : {&cell, &station})
        for (const OrTimetable::Command &command : *list) {
            if (command.name == "stoptime" && !command.values.isEmpty()) {
                bool ok = false;
                const int value = command.values.first().toInt(&ok);
                if (ok)
                    least = value;
            } else if (command.name == "terminal") {
                stop.terminal = true;
            } else if (command.name == "restrictplatformtosignal") {
                stop.restrictToSignal = true;
            }
        }
    for (const OrTimetable::Command &command : cell) {
        if (command.name == "endstop") {
            stop.endStop = true;
        } else if (command.name == "keepclear" && !command.qualifiers.isEmpty()) {
            // The first of /front and /rear says which; the value is the
            // first qualifier's (Open Rails reads CommandQualifiers[0]).
            int side = 0;
            for (const OrTimetable::Qualifier &qualifier : command.qualifiers) {
                if (side == 0 && (qualifier.name == "front" || qualifier.name == "rear"))
                    side = qualifier.name == "front" ? 1 : 2;
                if (qualifier.name == "force")
                    stop.forcePosition = true;
            }
            bool ok = false;
            const double value = command.qualifiers.first().values.isEmpty()
                    ? 0.0 : command.qualifiers.first().values.first().toDouble(&ok);
            if (side == 1 && ok)
                stop.keepClearFront = value;
            else if (side == 2 && ok)
                stop.keepClearRear = value;
            if (!ok || side == 0)
                stop.forcePosition = false;
        }
    }
    if (stop.request) {
        int pickUp = 25, setDown = 25;
        for (const QVector<OrTimetable::Command> *list : {&station, &cell})
            for (const OrTimetable::Command &command : *list)
                if (command.name == "req")
                    for (const OrTimetable::Qualifier &qualifier : command.qualifiers) {
                        bool ok = false;
                        const int value = qualifier.values.isEmpty() ? -1 : qualifier.values.first().toInt(&ok);
                        if (ok && qualifier.name == "pu")
                            pickUp = value;
                        else if (ok && qualifier.name == "pd")
                            setDown = value;
                    }
        const QString key = train + "@" + stop.platform;
        stop.pickUp = pickUp > 0 && drawOf(key + "/pu") <= pickUp;
        stop.needed = stop.pickUp || (setDown > 0 && drawOf(key + "/pd") <= setDown);
    }
}

// Task 08, phase 8: where a timetable train's stops stand on its route's
// way (TTTrain.CalculateStationStopPosition): the platform's end 7 m short
// of the last signal inside it where it has none at its end
// (`$restrictplatformtosignal`), the stop centred on that; at the
// platform's start end (its rear 15 m, half Open Rails' 30 m clearing,
// inside it) where its route has no junction before it, else 2.5 m short
// of the end where the route has none after it, else 15 m short
// (`$terminal`); so much kept clear ahead (`$keepclear /front`: no more
// than the train leaves, all of it with /force) or behind (`/rear`: up to
// 30 m and 1 m short of the signal at the platform's end; past it with
// /force).
void placeStops(const SimulationInput &input, TrainPlan &plan) {
    if (input.network == nullptr)
        return;
    const std::vector<TrackSection> &sections = input.network->sections();
    for (StopPlan &stop : plan.stops) {
        if (!stop.terminal && !stop.restrictToSignal && stop.keepClearFront < 0.0 && stop.keepClearRear < 0.0)
            continue;
        if (size_t(stop.part) >= plan.projection.size() || size_t(stop.part) >= plan.route.parts.size())
            continue;
        const Projection &way = plan.projection[size_t(stop.part)];
        const double partLength = plan.route.parts[size_t(stop.part)].length();
        // The signal at the platform's end: one in the section its end is in.
        double sectionEnd = stop.platformEnd;
        for (const ProjectedSection &pass : way.sections)
            if (pass.enter <= stop.platformEnd + 1e-6 && pass.leave >= stop.platformEnd - 1e-6) {
                sectionEnd = pass.leave;
                break;
            }
        double endSignal = -1.0;
        for (const ProjectedSignal &signal : way.stopSignals)
            if (signal.at >= stop.platformEnd - 0.5 && signal.at <= sectionEnd + 0.5) {
                endSignal = signal.at;
                break;
            }
        const double length = plan.length;
        const auto centred = [&] {
            return std::clamp(stop.platformEnd - 0.5 * (stop.platformEnd - stop.platformStart - length), 0.0,
                              stop.platformEnd);
        };
        if (stop.restrictToSignal && endSignal < 0.0) {
            double inside = -1.0;
            for (const ProjectedSignal &signal : way.stopSignals)
                if (signal.at > stop.platformStart + 0.5 && signal.at < stop.platformEnd - 0.5)
                    inside = signal.at;
            if (inside > 0.0) {
                stop.platformEnd = inside - 7.0;
                endSignal = inside;
                stop.front = centred();
            }
        }
        if (stop.terminal) {
            bool junctionBefore = false, junctionAfter = false;
            for (const ProjectedSection &pass : way.sections) {
                const bool junction = sections[size_t(pass.section)].kind == TrackSection::Junction;
                junctionBefore = junctionBefore || (junction && pass.leave <= stop.platformStart + 1e-6);
                junctionAfter = junctionAfter || (junction && pass.enter >= stop.platformEnd - 1e-6);
            }
            stop.front = !junctionBefore ? stop.platformStart + 15.0 + length
                    : !junctionAfter ? stop.platformEnd - 2.5 : stop.platformEnd - 15.0;
        } else if (stop.keepClearFront >= 0.0) {
            const double clear = stop.forcePosition
                    ? stop.keepClearFront
                    : std::min(stop.keepClearFront, stop.platformEnd - length - stop.platformStart);
            if (stop.forcePosition || clear > 0.0)
                stop.front = stop.platformEnd - clear;
            stop.forcePosition = false;
        } else if (stop.keepClearRear >= 0.0) {
            if (stop.forcePosition) {
                stop.front = stop.platformStart + stop.keepClearRear + length;
            } else {
                const double end = endSignal >= 0.0
                        ? endSignal - (stop.signalClearing >= 0.0 ? stop.signalClearing : 30.0) - 1.0
                        : stop.platformEnd;
                stop.front = std::min(stop.platformStart + stop.keepClearRear + length, end);
            }
        }
        stop.front = std::clamp(stop.front, 0.0, partLength);
    }
}

// Where an Open Rails timetable's train reverses (task 08, phase 9; Open
// Rails' Train.TCReversalInfo and TTTrain's reversal check): not at its
// path's reversal point but where its way back leaves the way it came. The
// two parts share the track from the reversal back to where they diverge
// (the walk back not before where the train came onto its part at the
// reversal before); it turns once its rear is on that shared track, past
// the diverging junction, or, where a signal facing the way back stands on
// it and the train fits between that signal and the part's end, once its
// rear has passed that signal (`$forcereversal`: the junction always). A
// station stop on the part comes first (Open Rails turns only with none
// left on the part): it turns at the last one. Not where the two do not
// diverge within the parts (the shared track their whole length).
void TimetableReversals(const SimulationInput &input, TrainPlan &plan, bool force) {
    plan.reversalAt.assign(plan.route.parts.size(), -1.0);
    if (input.network == nullptr || plan.projection.size() != plan.route.parts.size())
        return;
    const std::vector<TrackSection> &sections = input.network->sections();
    // Open Rails' timetable mode: the train comes onto its part where its
    // last reversal diverged; the walk back stops there.
    long previousDiverge = -1;
    // The train's front stands this far past where its rear comes onto the
    // shared track or past the signal (Open Rails' AI brakes for the
    // reversal there).
    constexpr double Beyond = 1.0;
    for (size_t k = 0; k + 1 < plan.projection.size(); ++k) {
        const std::vector<ProjectedSection> &last = plan.projection[k].sections;
        const std::vector<ProjectedSection> &first = plan.projection[k + 1].sections;
        const double partLength = plan.route.parts[k].length();
        // The section they share nearest the end of this part, run the other
        // way back (a track the other way; a junction or crossing always).
        long lastCommon = -1, firstCommon = -1;
        for (long i = long(last.size()) - 1; i >= 0 && lastCommon < 0; --i)
            for (size_t j = 0; j < first.size(); ++j)
                if (first[j].section == last[size_t(i)].section) {
                    lastCommon = i;
                    firstCommon = long(j);
                    break;
                }
        const bool valid = lastCommon >= 0
                && (sections[size_t(last[size_t(lastCommon)].section)].kind != TrackSection::Track
                    || last[size_t(lastCommon)].forward != first[size_t(firstCommon)].forward);
        long lastDiverge = -1, firstDiverge = -1;
        if (valid) {
            const long end = previousDiverge > 0 && previousDiverge < lastCommon ? previousDiverge : 0;
            long i = lastCommon, j = firstCommon;
            while (i >= end && j < long(first.size()) && last[size_t(i)].section == first[size_t(j)].section) {
                lastDiverge = i;
                firstDiverge = j;
                --i;
                ++j;
            }
            if (j >= long(first.size()))
                lastDiverge = end;
        }
        const bool divergePoint = lastDiverge >= 0
                && ((lastDiverge > 0 && firstDiverge < long(first.size()) - 1)
                    || (last.size() == 1 && firstDiverge < long(first.size()) - 1));
        previousDiverge = valid && divergePoint ? firstDiverge : -1;
        if (!divergePoint)
            continue;
        // The signal facing the way back nearest the diverging junction on
        // the shared track: at the far end of a section of the way back (its
        // block begins at the next section).
        long lastSignal = -1;
        for (long j = firstDiverge; j >= 0 && lastSignal < 0 && !force; --j) {
            bool signal = false;
            for (const ProjectedSignal &stop : plan.projection[k + 1].stopSignals)
                signal = signal || long(stop.section) == j + 1;
            if (!signal)
                continue;
            for (long i = lastDiverge; i < long(last.size()); ++i)
                if (last[size_t(i)].section == first[size_t(j)].section) {
                    lastSignal = i;
                    break;
                }
            break;
        }
        const bool signalUsed = lastSignal > 0 && double(plan.length) < partLength - last[size_t(lastSignal)].enter;
        const long rearIn = signalUsed ? lastSignal : lastDiverge;
        double at = last[size_t(rearIn)].enter + double(plan.length) + Beyond;
        for (const StopPlan &stop : plan.stops)
            if (stop.part == int(k))
                at = std::max(at, stop.front);
        if (at < partLength - Beyond)
            plan.reversalAt[k] = at;
    }
}

// Where train `a`'s route, from route distance `at` on its part `part` on,
// joins train `b`'s again after running apart (Open Rails'
// TTTrain.ProcessWaitRequest for `$follow`): the first section of each
// stretch both run the same way after one they do not share; none where
// the first section they share is run the other way. `key` tells a
// section's way: along a track; through a junction or crossing from its
// input or towards it (from either branch: Open Rails' direction). For
// `$wait` (phase 8): sections shared either way (`anyWay`), the first point
// only (`single`).
std::vector<FollowPlan> followPoints(const SimulationInput &input, const TrainPlan &a, int part, double at,
                                     const TrainPlan &b, bool anyWay = false, bool single = false) {
    std::vector<FollowPlan> points;
    if (input.network == nullptr)
        return points;
    const std::vector<TrackSection> &sections = input.network->sections();
    const auto key = [&](const ProjectedSection &pass) {
        return sections[size_t(pass.section)].kind == TrackSection::Track ? (pass.forward ? 1 : 0)
                                                                           : (pass.pinIn == 0 ? 2 : 3);
    };
    struct Theirs {
        int part = 0;
        double leave = 0.0;
        int key = 0;
    };
    std::unordered_map<int, Theirs> theirs;
    for (size_t p = 0; p < b.projection.size(); ++p)
        for (const ProjectedSection &pass : b.projection[p].sections)
            theirs.emplace(pass.section, Theirs{int(p), pass.leave, key(pass)});
    struct Ours {
        int part = 0;
        const ProjectedSection *pass = nullptr;
    };
    std::vector<Ours> ours;
    for (size_t p = size_t(std::max(0, part)); p < a.projection.size(); ++p)
        for (const ProjectedSection &pass : a.projection[p].sections)
            if (int(p) > part || pass.leave > at)
                ours.push_back(Ours{int(p), &pass});
    // The way the first shared section is run decides (Open Rails'
    // sameDirection); `$follow` only the same way.
    size_t i = 0;
    while (i < ours.size() && theirs.find(ours[i].pass->section) == theirs.end())
        ++i;
    if (i >= ours.size())
        return points;
    const bool sameWay = theirs.at(ours[i].pass->section).key == key(*ours[i].pass);
    if (!sameWay && !anyWay)
        return points;
    const auto shared = [&](size_t k) {
        auto it = theirs.find(ours[k].pass->section);
        return it != theirs.end() && (!sameWay || it->second.key == key(*ours[k].pass));
    };
    i = 0;
    while (i < ours.size() && shared(i))
        ++i;
    while (i < ours.size()) {
        while (i < ours.size() && !shared(i))
            ++i;
        if (i >= ours.size())
            break;
        const Theirs &there = theirs.at(ours[i].pass->section);
        FollowPlan point;
        point.train = b.id;
        point.section = ours[i].pass->section;
        point.part = ours[i].part;
        point.at = ours[i].pass->enter;
        point.otherPart = there.part;
        point.otherLeave = there.leave;
        points.push_back(point);
        if (single)
            break;
        while (i < ours.size() && shared(i))
            ++i;
    }
    return points;
}

// The track a train covers standing with its rear at its path's start (a
// timetable's static train, Open Rails' placing): from its front back.
std::vector<RouteInterval> standingTrack(TDB *tdb, Path *path, double length) {
    std::vector<RouteInterval> track;
    const TrainRoute route = BuildRoute(tdb, path->nodes(), path->legs(), 0.0);
    if (route.parts.empty())
        return track;
    const RouteTrack &part = route.parts.front();
    const double from = route.pathStart, to = std::min(route.pathStart + length, part.length());
    for (const RouteInterval &interval : part.intervals()) {
        const double a = std::max(from, interval.start), b = std::min(to, interval.start + interval.length());
        if (b <= a)
            continue;
        const float sign = interval.forward() ? 1.0f : -1.0f;
        RouteInterval piece;
        piece.node = interval.node;
        piece.from = interval.from + sign * float(a - interval.start);
        piece.to = interval.from + sign * float(b - interval.start);
        track.insert(track.begin(), RouteInterval{piece.node, piece.to, piece.from, 0.0});
    }
    return track;
}

}

QVector<PathStation> TimetablePathStations(TDB *tdb, Path *path, const QStringList &keys) {
    QVector<PathStation> out;
    if (tdb == nullptr || path == nullptr)
        return out;
    const QVector<PathTrack::Leg> &legs = path->legs();
    if (legs.isEmpty())
        return out;
    // Each with the distance down the path it is met at.
    QVector<QPair<double, PathStation>> met;
    QSet<QString> passed;
    for (const Path::PathObject *pass : path->pathObjects) {
        if (pass == nullptr || pass->items.isEmpty())
            continue;
        double down = 1e12;
        for (const QPair<int, float> &item : pass->items)
            down = std::min(down, double(item.second));
        const QString name = pass->name.trimmed();
        met.push_back({down, PathStation{name, name.toLower()}});
        passed.insert(name.toLower());
    }
    double length = 0.0;
    for (const PathTrack::Leg &leg : legs)
        length += std::fabs(double(leg.to) - double(leg.from));
    const PathTrack::Leg &first = legs.first(), &last = legs.last();
    for (const QString &key : keys) {
        if (key.isEmpty() || passed.contains(key))
            continue;
        float nearEnd = 0.0f, farEnd = 0.0f;
        const TRitem *platform = first.broken ? nullptr
                : platformBeyond(tdb, first.track, first.from, first.forward() ? -1.0f : 1.0f, key, nearEnd, farEnd);
        double down = -1.0;
        if (platform == nullptr && !last.broken) {
            platform = platformBeyond(tdb, last.track, last.to, last.forward() ? 1.0f : -1.0f, key, nearEnd, farEnd);
            down = length + 1.0;
        }
        if (platform == nullptr)
            platform = reversalPlatform(tdb, legs, key, [&down](const TRitem *, double itemDown, double) {
                down = itemDown;
                return true;
            });
        if (platform != nullptr) {
            met.push_back({down, PathStation{platform->stationName.trimmed(), key}});
            passed.insert(key);
        }
    }
    std::stable_sort(met.begin(), met.end(),
                     [](const QPair<double, PathStation> &a, const QPair<double, PathStation> &b) { return a.first < b.first; });
    QSet<QString> listed;
    for (const QPair<double, PathStation> &one : met)
        if (!one.second.key.isEmpty() && !listed.contains(one.second.key)) {
            listed.insert(one.second.key);
            out.push_back(one.second);
        }
    return out;
}

bool ConsistFileHasEngine(const QString &consistFile, const QString &trainsetDirectory) {
    QFile file(ContentPath::normalize(consistFile));
    if (!file.open(QIODevice::ReadOnly))
        return false;
    std::unique_ptr<FileBuffer> data(ReadFile::read(&file));
    file.close();
    if (data == nullptr)
        return false;
    data->off = 0;
    ParserX::NextLine(data.get());
    // Train ( TrainCfg ( name ... Engine ( ... EngineData ( name folder ) ) ) ),
    // as Consist::load walks it, the other blocks skipped.
    QString sh;
    while (!(sh = ParserX::NextTokenInside(data.get()).toLower()).isEmpty()) {
        if (sh == "train") {
            while (!(sh = ParserX::NextTokenInside(data.get()).toLower()).isEmpty()) {
                if (sh == "traincfg") {
                    ParserX::GetString(data.get());
                    while (!(sh = ParserX::NextTokenInside(data.get()).toLower()).isEmpty()) {
                        if (sh == "engine") {
                            while (!(sh = ParserX::NextTokenInside(data.get()).toLower()).isEmpty()) {
                                if (sh == "enginedata") {
                                    const QString name = ParserX::GetString(data.get());
                                    const QString folder = ParserX::GetString(data.get());
                                    // A MaSzyna row: its type's .mmd is the file there.
                                    const QString file = MaszynaVehicles::isRow(name) ? MaszynaVehicles::typeFile(name) : name + ".eng";
                                    if (ContentPath::readable(trainsetDirectory + "/" + folder + "/" + file))
                                        return true;
                                }
                                ParserX::SkipToken(data.get());
                            }
                        }
                        ParserX::SkipToken(data.get());
                    }
                }
                ParserX::SkipToken(data.get());
            }
        }
        ParserX::SkipToken(data.get());
    }
    return false;
}

namespace {

// A consist file's vehicles: their names and UiDs (TimetableTrainCars).
bool consistFileCars(const QString &consistFile, QVector<ConsistCar> &cars) {
    QFile file(ContentPath::normalize(consistFile));
    if (!file.open(QIODevice::ReadOnly))
        return false;
    std::unique_ptr<FileBuffer> data(ReadFile::read(&file));
    file.close();
    if (data == nullptr)
        return false;
    data->off = 0;
    ParserX::NextLine(data.get());
    // Train ( TrainCfg ( name ... Engine ( UiD ( n ) EngineData ( name
    // folder ) ) Wagon ( ... ) ) ), as ConsistFileHasEngine walks it.
    QString sh;
    while (!(sh = ParserX::NextTokenInside(data.get()).toLower()).isEmpty()) {
        if (sh == "train") {
            while (!(sh = ParserX::NextTokenInside(data.get()).toLower()).isEmpty()) {
                if (sh == "traincfg") {
                    ParserX::GetString(data.get());
                    while (!(sh = ParserX::NextTokenInside(data.get()).toLower()).isEmpty()) {
                        if (sh == "engine" || sh == "wagon") {
                            ConsistCar car;
                            while (!(sh = ParserX::NextTokenInside(data.get()).toLower()).isEmpty()) {
                                if (sh == "uid")
                                    car.uid = int(ParserX::GetNumber(data.get()));
                                else if (sh == "enginedata" || sh == "wagondata")
                                    car.name = ParserX::GetString(data.get());
                                ParserX::SkipToken(data.get());
                            }
                            cars << car;
                        }
                        ParserX::SkipToken(data.get());
                    }
                }
                ParserX::SkipToken(data.get());
            }
        }
        ParserX::SkipToken(data.get());
    }
    return true;
}

}

bool TimetableTrainCars(const OrTimetable::Train &train, QVector<ConsistCar> &cars) {
    cars.clear();
    const QString consists = Game::root + "/TRAINS/CONSISTS";
    for (const OrTimetable::ConsistPart &part : train.consists) {
        QVector<ConsistCar> its;
        if (!consistFileCars(consists + "/" + OrTimetable::ConsistFile(part.name), its)) {
            cars.clear();
            return false;
        }
        if (part.reverse)
            std::reverse(its.begin(), its.end());
        cars += its;
    }
    return !train.consists.isEmpty();
}

bool GiveTrainCars(std::vector<Vehicle> &vehicles, const QString &cell, QString *why) {
    if (why != nullptr)
        why->clear();
    QVector<TrainCar> cars;
    if (!TrainCar::Parse(cell, cars)) {
        if (why != nullptr)
            *why = QString("#tsre.cars '%1' is not a bracket a vehicle").arg(cell);
        return false;
    }
    if (cars.isEmpty())
        return false;
    if (size_t(cars.size()) != vehicles.size()) {
        if (why != nullptr)
            *why = QString("#tsre.cars has %1 cars, the train %2").arg(cars.size()).arg(vehicles.size());
        return false;
    }
    for (size_t k = 0; k < vehicles.size(); ++k) {
        const TrainCar &car = cars[int(k)];
        if (!car.consistNumber)
            vehicles[k].number = car.number;
        vehicles[k].tags = car.tags;
    }
    return true;
}

bool Drivable(const SimulationInput &input, int train) {
    if (train < 0 || size_t(train) >= input.trains.size())
        return false;
    const std::vector<Vehicle> &vehicles = input.trains[size_t(train)].vehicles;
    // MaSzyna's engines too (task maszyna 03): their own scripts, or the C++
    // model where their kind has none yet.
    return std::any_of(vehicles.begin(), vehicles.end(), [](const Vehicle &v) { return v.type() >= 4; });
}

bool TimetableTrainDrivable(const OrTimetable::Train &train) {
    const QString consists = Game::root + "/TRAINS/CONSISTS";
    const QString trainset = Game::root + "/TRAINS/TRAINSET";
    for (const OrTimetable::ConsistPart &part : train.consists)
        if (ConsistFileHasEngine(consists + "/" + OrTimetable::ConsistFile(part.name), trainset))
            return true;
    return false;
}

void TimetableTrains(SimulationInput &input, Activity *set, TDB *tdb) {
    const QString routeDirectory = ActivityTrains::RouteDirectory(set);
    const QString consists = Game::root + "/TRAINS/CONSISTS";
    int traffic = 0;
    // What the trains made name of other trains, for the second pass:
    // `$triggers` and `$forms`, where each `$follow` and `$wait` applies
    // from (with their qualifiers), `$activate` (when), `$create /ahead`.
    struct Follow {
        QString train;
        int part = 0;
        double at = 0.0;
        bool wait = false;
        FollowPlan qualifiers;
    };
    struct Activate {
        QString train;
        TrainPlan::Activation when = TrainPlan::Activation::Start;
        QString station;
    };
    // `$connect` (phase 9): at its stop `stop`, with that train.
    struct Connect {
        int stop = -1;
        QString train;
        int maxDelay = -1;
        int hold = 0;
    };
    struct Made {
        int plan = -1;
        const OrTimetable *timetable = nullptr;
        QString triggers;
        bool forms = false;
        bool activated = false;
        QString ahead;
        std::vector<Follow> follows;
        std::vector<Activate> activates;
        std::vector<Connect> connects;
        // Phase 9: `$detach /forms` (each detach's, empty: static),
        // `$attach`, `$pickup` (empty: `/static` or none).
        std::vector<QString> detachForms;
        QString attach;
        QString pickup;
        // `$transfer`'s train (empty: `/static`).
        QString transfer;
    };
    // A `$detach` command: its portion and where its cars go (`/forms` or
    // `/static`); false without both (Open Rails: invalid).
    const auto detachOf = [](const OrTimetable::Command &command, TrainPlan::Detach &detach, QString &forms) {
        using Portion = TrainPlan::Detach::Portion;
        static const std::pair<const char *, Portion> portions[] = {
            {"power", Portion::Power}, {"leadingpower", Portion::LeadingPower},
            {"allleadingpower", Portion::AllLeadingPower}, {"trailingpower", Portion::TrailingPower},
            {"alltrailingpower", Portion::AllTrailingPower}, {"nonpower", Portion::NonPower}};
        bool portion = false;
        for (const auto &[name, kind] : portions)
            if (!portion && command.has(name)) {
                detach.portion = kind;
                portion = true;
            }
        if (!portion && !command.qualifier("units").isEmpty()) {
            bool ok = false;
            detach.units = command.qualifier("units").first().toInt(&ok);
            detach.portion = Portion::Units;
            portion = ok && detach.units != 0;
        }
        forms = command.qualifier("forms").isEmpty() ? QString() : command.qualifier("forms").first();
        return portion && (!forms.isEmpty() || command.has("static"));
    };
    // A `$follow` or `$wait` command's qualifiers (minutes in the
    // timetable): /maxdelay, /owndelay, /notstarted.
    const auto followOf = [](const OrTimetable::Command &command, const QString &other, int part, double at) {
        Follow follow{other, part, at, command.name == "wait", FollowPlan()};
        bool ok = false;
        if (const QStringList maxDelay = command.qualifier("maxdelay"); !maxDelay.isEmpty()) {
            const int minutes = maxDelay.first().toInt(&ok);
            if (ok)
                follow.qualifiers.maxDelay = minutes * 60;
        }
        if (const QStringList ownDelay = command.qualifier("owndelay"); !ownDelay.isEmpty()) {
            const int minutes = ownDelay.first().toInt(&ok);
            if (ok)
                follow.qualifiers.ownDelay = minutes * 60;
        }
        follow.qualifiers.notStarted = command.has("notstarted");
        return follow;
    };
    std::vector<Made> made;
    for (const std::shared_ptr<OrTimetable> &timetable : set->timetables) {
        for (const OrTimetable::Train &train : timetable->trains) {
            const int index = traffic++;
            const bool player = !train.isStatic && !set->playerTrain.isEmpty()
                    && train.name.compare(set->playerTrain, Qt::CaseInsensitive) == 0;
            const QString name = player ? QString("%1 (player)").arg(train.name) : train.name;
            std::vector<ConsistPart> parts;
            bool whole = !train.consists.isEmpty();
            for (const OrTimetable::ConsistPart &part : train.consists) {
                const int id = ConLib::addCon(consists + "/", OrTimetable::ConsistFile(part.name));
                auto found = ConLib::con.find(id);
                const Consist *consist = found != ConLib::con.end() ? found->second : nullptr;
                if (consist == nullptr || consist->loaded != 1 || consist->engItems.isEmpty()) {
                    input.warnings << QString("%1: no consist %2").arg(name, part.name);
                    whole = false;
                    break;
                }
                parts.push_back(ConsistPart{consist, part.reverse});
            }
            Path *path = ActLib::GetPathByName(train.pathName(), routeDirectory);
            if (!whole || path == nullptr || path->nodes().size() < 2) {
                if (path == nullptr || path->nodes().size() < 2)
                    input.warnings << QString("%1: no path %2").arg(name, train.path);
                continue;
            }
            TrainPlan plan;
            plan.id = int(input.trains.size());
            plan.player = player;
            plan.service = train.name;
            plan.serviceTime = player ? -1 : train.startTime;
            plan.timetableTrain = true;
            plan.fields = train.fields;
            plan.extra = train.extra;
            plan.traffic = player ? -1 : index;
            plan.consist = train.consist;
            vehiclesOf(input, plan, parts, player, name, !train.isStatic);
            // Its cars' numbers and tags (task scripting 03), else its
            // consists' numbers.
            QString why;
            if (!GiveTrainCars(plan.vehicles, train.cars, &why) && !why.isEmpty())
                input.warnings << QString("%1: %2; its consists' numbers are shown").arg(name, why);
            // A static train (Open Rails: from the timetable's start, its
            // rear at its path's start): a standing train of the core.
            if (train.isStatic) {
                StaticConsist standing;
                standing.name = train.name;
                standing.vehicles = plan.vehicles;
                standing.length = float(plan.length);
                standing.track = standingTrack(tdb, path, plan.length);
                if (!standing.track.empty())
                    input.staticConsists.push_back(standing);
                else
                    input.warnings << QString("%1: a static train of no length (its vehicles not read) or off its "
                                              "path's track, not placed").arg(name);
                continue;
            }
            // The timetable's #speed row: a lower top speed; its #note's
            // factors on the rates (`$acc`, `$dec`).
            if (train.speed > 0.0f)
                plan.maxSpeed = std::min(plan.maxSpeed, train.speed);
            plan.efficiency = 1.0f;
            plan.drivingEfficiency = player ? 0.9f : plan.efficiency;
            if (const OrTimetable::Command *acc = commandIn(train.notes, "acc"); acc != nullptr && !acc->values.isEmpty())
                plan.accelerationFactor = std::max(0.01f, acc->values.first().toFloat());
            if (const OrTimetable::Command *dec = commandIn(train.notes, "dec"); dec != nullptr && !dec->values.isEmpty())
                plan.decelerationFactor = std::max(0.01f, dec->values.first().toFloat());
            SetRates(plan, std::min(input.routeSpeedLimit, plan.maxSpeed * plan.efficiency));
            // The speed row's `$cruise` (in its unit, as `$max`) and
            // `$maxdelay` (minutes): its top speed while on time (phase 8).
            const float speedUnit = timetable->speedRow == "#speedmph" ? 0.44704f
                    : timetable->speedRow == "#speedkph" ? 1.0f / 3.6f : 1.0f;
            if (const OrTimetable::Command *cruise = commandIn(train.speedCommands, "cruise");
                    cruise != nullptr && !cruise->values.isEmpty() && cruise->values.first().toFloat() > 0.0f)
                plan.cruiseSpeed = cruise->values.first().toFloat() * speedUnit;
            if (const OrTimetable::Command *maxDelay = commandIn(train.speedCommands, "maxdelay");
                    maxDelay != nullptr && !maxDelay->values.isEmpty())
                plan.cruiseMaxDelay = maxDelay->values.first().toInt() * 60;
            // Times past midnight as Open Rails takes them: the next day's
            // for a train started with `$next`, and a time before 08:00 of a
            // train starting after 16:00 (TTTrain's rule).
            const int nextDay = commandIn(train.startCommands, "next") != nullptr ? 86400 : 0;
            const auto when = [&](int time) {
                if (time < 0)
                    return time;
                if (train.startTime >= 16 * 3600 && time < 8 * 3600)
                    time += 86400;
                return time + nextDay;
            };
            plan.startTime = std::max(0, train.startTime) + nextDay;
            // `$create[=time]`: put on its track standing from then (before
            // the first train's start without a time).
            if (const OrTimetable::Command *create = commandIn(train.startCommands, "create")) {
                const int time = create->values.isEmpty() ? 0 : when(OrTimetable::ParseTime(create->values.first()));
                if (time >= 0 && time < plan.startTime)
                    plan.createTime = time;
            }
            if (!routeOf(input, tdb, plan, path, name))
                continue;
            // #dispose: the last of its forming commands counts (Open Rails):
            // `$static` stays at its path's end, `$triggers` forms that train,
            // `$forms` too, of this one's vehicles (phase 8); `$activate`
            // starts one when its run ends.
            Made one;
            one.timetable = timetable.get();
            for (const OrTimetable::Command &command : train.dispose) {
                if (command.name == "static") {
                    plan.staysAtEnd = true;
                    one.triggers.clear();
                } else if (command.name == "triggers" || command.name == "forms" || command.name == "stable"
                           || command.name == "pool") {
                    plan.staysAtEnd = false;
                    one.forms = command.name == "forms";
                    one.triggers = (command.name == "triggers" || command.name == "forms") && !command.values.isEmpty()
                            ? command.values.first() : QString();
                } else if (command.name == "activate" && !command.values.isEmpty()) {
                    one.activates.push_back(Activate{command.values.first(), TrainPlan::Activation::End, QString()});
                } else if (command.name == "detach") {
                    // Phase 9: at its path's end, before it forms or goes
                    // static.
                    TrainPlan::Detach detach;
                    QString forms;
                    if (detachOf(command, detach, forms)) {
                        plan.detaches.push_back(detach);
                        one.detachForms.push_back(forms);
                    } else {
                        input.warnings << QString("%1: $detach needs a portion and /forms or /static").arg(plan.service);
                    }
                } else if (command.name == "attach" && !command.values.isEmpty()) {
                    one.attach = command.values.first();
                } else if (command.name == "transfer") {
                    // Phase 9 (Open Rails' TransferInfo): a kind and a
                    // portion; a train named, or `/static`.
                    using Kind = TrainPlan::Transfer::Kind;
                    using Portion = TrainPlan::Detach::Portion;
                    TrainPlan::Transfer transfer;
                    bool kind = false, portion = false;
                    static const std::pair<const char *, Kind> kinds[] = {
                        {"give", Kind::Give}, {"take", Kind::Take}, {"keep", Kind::Keep}, {"leave", Kind::Leave}};
                    for (const auto &[name, value] : kinds)
                        if (!kind && command.has(name)) {
                            transfer.kind = value;
                            kind = true;
                        }
                    static const std::pair<const char *, Portion> portions[] = {
                        {"onepower", Portion::LeadingPower}, {"allpower", Portion::AllLeadingPower},
                        {"nonpower", Portion::NonPower}};
                    for (const auto &[name, value] : portions)
                        if (!portion && command.has(name)) {
                            transfer.portion = value;
                            portion = true;
                        }
                    if (!portion && !command.qualifier("units").isEmpty()) {
                        transfer.units = command.qualifier("units").first().toInt();
                        transfer.portion = Portion::Units;
                        portion = transfer.units > 0;
                    }
                    const bool named = !command.values.isEmpty();
                    if (kind && portion && (named || command.has("static"))) {
                        plan.transfers = true;
                        plan.transfer = transfer;
                        one.transfer = named ? command.values.first() : QString();
                    } else {
                        input.warnings << QString("%1: $transfer needs a train (or /static), /give, /take, /keep or "
                                                  "/leave, and a portion").arg(plan.service);
                    }
                } else if (command.name == "pickup") {
                    // A name makes it a named pickup (Open Rails reads
                    // /static only without one).
                    if (!command.values.isEmpty())
                        one.pickup = command.values.first();
                    else
                        plan.pickupStatic = command.has("static");
                }
            }
            // Open Rails carries out its path's end's detaches only where the
            // train forms another or goes static there.
            if (!plan.staysAtEnd && one.triggers.isEmpty() && !plan.detaches.empty()) {
                input.warnings << QString("%1: $detach in #dispose without $forms, $triggers or $static is not "
                                          "carried out (as Open Rails)").arg(plan.service);
                plan.detaches.clear();
                one.detachForms.clear();
            }
            // `$detach` in #note: as it starts (phase 9).
            for (const OrTimetable::Command &command : train.notes)
                if (command.name == "detach") {
                    TrainPlan::Detach detach;
                    QString forms;
                    detach.where = TrainPlan::Detach::Where::Start;
                    if (detachOf(command, detach, forms)) {
                        plan.detaches.push_back(detach);
                        one.detachForms.push_back(forms);
                    }
                }
            // #start's `$activated` (started by another's `$activate`) and
            // `$create /ahead=` (put on its track ahead of that train).
            one.activated = commandIn(train.startCommands, "activated") != nullptr;
            if (const OrTimetable::Command *create = commandIn(train.startCommands, "create"))
                if (const QStringList ahead = create->qualifier("ahead"); !ahead.isEmpty())
                    one.ahead = ahead.first();
            // `$follow` and `$wait` in #note: from its path's start;
            // `$activate` there when it starts.
            for (const OrTimetable::Command &command : train.notes) {
                if (command.name == "follow" || command.name == "wait")
                    for (const QString &other : command.values)
                        one.follows.push_back(followOf(command, other, 0, plan.route.pathStart));
                else if (command.name == "activate" && !command.values.isEmpty())
                    one.activates.push_back(Activate{command.values.first(), TrainPlan::Activation::Start, QString()});
            }
            // Station stops: each timetable stop at the path's first pass by
            // a platform of its station, in the path's order; a passing
            // time is no stop. Standing at least the booked dwell, or the
            // platform's least waiting time without one, and no longer
            // than that least time when late (Open Rails' timetable trains,
            // TTTrain.ComputeTrainBoardingTime).
            std::vector<bool> used(size_t(train.stops.size()), false);
            const auto book = [&](StopPlan &stop, const OrTimetable::Stop &booked, int least) {
                stop.arrival = when(booked.timing.arrival);
                stop.departure = when(booked.timing.departure);
                stop.platform = timetable->stations[booked.station].name;
                // `*` and `x` (phase 8): it may leave before its time; a
                // request stop; the least time standing (`$stoptime`).
                stop.departsEarly = booked.timing.early;
                stop.request = booked.timing.request;
                stopCommands(stop, least, booked.commands, timetable->stations[booked.station].commands, train.name);
                const int dwell = stop.arrival >= 0 && stop.departure >= 0 ? stop.departure - stop.arrival : 0;
                stop.boarding = dwell > 0 ? std::min(dwell, least) : least;
                stop.efficiency = plan.efficiency;
                // Open Rails' timetable mode: an exit signal at any distance
                // on the platform's node, not held, waited for before
                // leaving, unless the station's row or the cell says
                // otherwise.
                stop.exit = StopPlan::Exit::Timetable;
                stop.holdsExit = false;
                stop.waitsForSignal = true;
                stopSwitches(stop, timetable->stations[booked.station].commands);
                stopSwitches(stop, booked.commands);
            };
            for (const Path::PathObject *pass : path->pathObjects) {
                if (pass == nullptr)
                    continue;
                const QString key = pass->name.trimmed().toLower();
                int k = -1;
                for (int s = 0; s < train.stops.size() && k < 0; ++s)
                    if (!used[size_t(s)] && timetable->stations[train.stops[s].station].key == key)
                        k = s;
                if (k < 0)
                    continue;
                used[size_t(k)] = true;
                const OrTimetable::Stop &booked = train.stops[k];
                if (booked.timing.arrival < 0 && booked.timing.departure < 0 && !booked.timing.request
                        && !booked.timing.early) {
                    // A passing time (task explore 09): the driver's
                    // timetable's.
                    if (booked.timing.passing >= 0)
                        plan.passes.push_back({timetable->stations[booked.station].key,
                                               when(booked.timing.passing)});
                    continue;
                }
                StopPlan stop;
                if (!stopAt(tdb, plan, *pass, stop)) {
                    input.warnings << QString("%1: the stop at %2 is beyond its route").arg(name, pass->name);
                    continue;
                }
                const TRitem *item = platformItem(tdb, pass->trItemId);
                book(stop, booked, item != nullptr ? item->platformMinWaitingTime : 0);
                // Its doors open on the platform's side (task shapes 12),
                // the side read from the platform's end the train leaves it
                // at (the end it meets first opened them on the track's
                // side: Prudnik's 0749 at Katowice); Open Rails' timetable
                // trains open none. A path ending inside the platform meets
                // only the end it enters at: the other end, beyond its end,
                // is the one it would leave at (CMK's REG 23800 at Krakow
                // Glowny 3/II opened on the track's side, nobody got off:
                // the user's report, 2026-11-25).
                stop.platformItem = leavingItem(tdb, *pass, path->legs());
                plan.stops.push_back(stop);
            }
            // A station not passed with a platform behind the path's start
            // or beyond its end, in the track section there: on the route
            // in Open Rails. Behind the start the train is at the station
            // from the start (its rear past the platform's end,
            // TTTrain.CheckStationPosition) and stands there until it
            // departs; beyond the end it runs on to the platform and stops;
            // one the path reverses inside, it stops at before reversing.
            const QVector<PathTrack::Leg> &legs = path->legs();
            for (int s = 0; s < train.stops.size(); ++s) {
                const OrTimetable::Stop &booked = train.stops[s];
                if (used[size_t(s)] || (booked.timing.arrival < 0 && booked.timing.departure < 0
                                        && !booked.timing.request && !booked.timing.early))
                    continue;
                const QString key = timetable->stations[booked.station].key;
                float nearEnd = 0.0f, farEnd = 0.0f;
                const PathTrack::Leg &first = legs.first(), &last = legs.last();
                RouteTrack &end = plan.route.parts.back();
                const TRitem *platform = first.broken ? nullptr
                        : platformBeyond(tdb, first.track, first.from, first.forward() ? -1.0f : 1.0f, key, nearEnd, farEnd);
                const bool atStart = platform != nullptr;
                if (!atStart && !plan.route.broken && !last.broken && !end.intervals().empty()
                        && end.intervals().back().node == last.track
                        && std::fabs(end.intervals().back().to - last.to) < PathTrack::SamePlace)
                    platform = platformBeyond(tdb, last.track, last.to, last.forward() ? 1.0f : -1.0f, key, nearEnd, farEnd);
                if (platform == nullptr) {
                    StopPlan stop;
                    if (const TRitem *inside = reversalInside(tdb, legs, key, plan, stop)) {
                        used[size_t(s)] = true;
                        book(stop, booked, inside->platformMinWaitingTime);
                        stop.platformItem = int(inside->trItemId);
                        plan.stops.insert(std::find_if(plan.stops.begin(), plan.stops.end(),
                                                       [&stop](const StopPlan &other) {
                                                           return other.part > stop.part
                                                               || (other.part == stop.part && other.front > stop.front);
                                                       }),
                                          stop);
                        continue;
                    }
                    input.warnings << QString("%1: the stop at %2 is not on its path")
                                          .arg(name, timetable->stations[booked.station].name);
                    continue;
                }
                used[size_t(s)] = true;
                StopPlan stop;
                if (atStart) {
                    stop.part = 0;
                    stop.front = stop.platformEnd = stop.platformStart = plan.startFront;
                } else {
                    stop.part = int(plan.route.parts.size()) - 1;
                    stop.platformStart = end.length() + std::fabs(double(nearEnd) - double(last.to));
                    end.append(last.track, last.to, farEnd);
                    stop.platformEnd = end.length();
                    stop.front = std::clamp(stop.platformEnd - 0.5 * (stop.platformEnd - stop.platformStart - plan.length),
                                            0.0, stop.platformEnd);
                }
                book(stop, booked, platform->platformMinWaitingTime);
                stop.platformItem = int(platform->trItemId);
                plan.stops.insert(atStart ? plan.stops.begin() : plan.stops.end(), stop);
            }
            for (size_t k = 0; k < plan.stops.size(); ++k)
                plan.stops[k].entry = int(k);
            // `$detach` in a station's cell (phase 9): on arriving at its stop
            // there; in a cell without a time, as it starts.
            {
                std::vector<bool> taken(plan.stops.size(), false);
                for (const OrTimetable::Stop &cell : train.stops) {
                    const OrTimetable::Command *command = commandIn(cell.commands, "detach");
                    if (command == nullptr)
                        continue;
                    TrainPlan::Detach detach;
                    QString forms;
                    if (!detachOf(*command, detach, forms))
                        continue;
                    const bool timed = cell.timing.arrival >= 0 || cell.timing.departure >= 0;
                    const QString &name = timetable->stations[cell.station].name;
                    int stop = -1;
                    for (size_t k = 0; k < plan.stops.size() && stop < 0 && timed; ++k)
                        if (!taken[k] && plan.stops[k].platform == name)
                            stop = int(k);
                    if (stop >= 0) {
                        taken[size_t(stop)] = true;
                        detach.where = TrainPlan::Detach::Where::Stop;
                        detach.stop = stop;
                    } else {
                        detach.where = TrainPlan::Detach::Where::Start;
                    }
                    plan.detaches.push_back(detach);
                    one.detachForms.push_back(forms);
                }
            }
            // `$connect` in a station's cell (phase 9): at its stop there
            // (/maxdelay and /hold in minutes, as Open Rails reads them).
            {
                std::vector<bool> taken(plan.stops.size(), false);
                for (const OrTimetable::Stop &cell : train.stops) {
                    const OrTimetable::Command *connect = commandIn(cell.commands, "connect");
                    if (connect == nullptr)
                        continue;
                    const QString &name = timetable->stations[cell.station].name;
                    int stop = -1;
                    for (size_t k = 0; k < plan.stops.size() && stop < 0; ++k)
                        if (!taken[k] && plan.stops[k].platform == name)
                            stop = int(k);
                    if (stop < 0) {
                        input.warnings << QString("%1: $connect at %2, no stop there").arg(plan.service, name);
                        continue;
                    }
                    taken[size_t(stop)] = true;
                    const auto minutes = [&](const QString &qualifier, int none) {
                        bool ok = false;
                        const QStringList values = connect->qualifier(qualifier);
                        const int value = values.isEmpty() ? 0 : values.first().toInt(&ok);
                        return ok ? value * 60 : none;
                    };
                    for (const QString &other : connect->values)
                        one.connects.push_back(Connect{stop, other, minutes("maxdelay", -1), minutes("hold", 0)});
                }
            }
            // `$follow` and `$wait` in a station's cell: from where its path
            // passes the station's platform (its path's start where it does
            // not); `$activate` there when it arrives (`/depart`: leaves).
            for (const OrTimetable::Stop &cell : train.stops) {
                for (const OrTimetable::Command &command : cell.commands)
                    if (command.name == "activate" && !command.values.isEmpty())
                        one.activates.push_back(Activate{command.values.first(),
                                                         command.has("depart") ? TrainPlan::Activation::Departure
                                                                               : TrainPlan::Activation::Arrival,
                                                         timetable->stations[cell.station].name});
                const OrTimetable::Command *follow = commandIn(cell.commands, "follow");
                const OrTimetable::Command *wait = commandIn(cell.commands, "wait");
                if (follow == nullptr && wait == nullptr)
                    continue;
                int part = 0;
                double at = plan.route.pathStart;
                const QString key = timetable->stations[cell.station].key;
                for (const Path::PathObject *pass : path->pathObjects)
                    if (pass != nullptr && pass->name.trimmed().toLower() == key && !pass->items.isEmpty()) {
                        double down = 1e12;
                        for (const QPair<int, float> &met : pass->items)
                            down = std::min(down, double(met.second));
                        if (!plan.route.place(down, part, at)) {
                            part = 0;
                            at = plan.route.pathStart;
                        }
                        break;
                    }
                for (const OrTimetable::Command *command : {follow, wait})
                    if (command != nullptr)
                        for (const QString &other : command->values)
                            one.follows.push_back(followOf(*command, other, part, at));
            }
            finishTrain(input, tdb, plan, path);
            placeStops(input, plan);
            standAtStart(plan);
            // Where it reverses (phase 9; `$forcereversal`: at the diverging
            // junction, not beyond a signal there).
            TimetableReversals(input, plan, commandIn(train.notes, "forcereversal") != nullptr);
            one.plan = plan.id;
            made.push_back(one);
            input.trains.push_back(std::move(plan));
        }
    }
    // The second pass: trains named by others (in the same timetable).
    const auto named = [&](const Made &by, const QString &name) -> int {
        const QString key = name.trimmed();
        for (const Made &other : made)
            if (other.timetable == by.timetable
                    && input.trains[size_t(other.plan)].service.compare(key, Qt::CaseInsensitive) == 0)
                return other.plan;
        return -1;
    };
    for (const Made &one : made) {
        TrainPlan &plan = input.trains[size_t(one.plan)];
        // `$triggers`: that train is formed when this one's run ends;
        // `$forms` of this one's vehicles.
        if (!one.triggers.isEmpty()) {
            const int formed = named(one, one.triggers);
            if (formed >= 0 && input.trains[size_t(formed)].formedBy < 0) {
                input.trains[size_t(formed)].formedBy = plan.id;
                input.trains[size_t(formed)].formedOfVehicles = one.forms;
            } else {
                input.warnings << QString("%1: $%2=%3 forms no train")
                                      .arg(plan.service, one.forms ? "forms" : "triggers", one.triggers);
            }
        }
        // `$follow` and `$wait`: where its route joins that train's again.
        for (const Follow &follow : one.follows) {
            const int other = named(one, follow.train);
            if (other < 0 || other == plan.id) {
                input.warnings << QString("%1: $%2=%3 follows no train")
                                      .arg(plan.service, follow.wait ? "wait" : "follow", follow.train);
                continue;
            }
            for (FollowPlan point : followPoints(input, plan, follow.part, follow.at, input.trains[size_t(other)],
                                                 follow.wait, follow.wait)) {
                point.maxDelay = follow.qualifiers.maxDelay;
                point.ownDelay = follow.qualifiers.ownDelay;
                point.notStarted = follow.qualifiers.notStarted;
                plan.follows.push_back(point);
            }
        }
        // Phase 9: `$detach /forms` (that train placed with the cars cut
        // off, not at its own start), `$attach` (that train waits for it),
        // `$pickup`.
        for (size_t d = 0; d < one.detachForms.size() && d < plan.detaches.size(); ++d) {
            if (one.detachForms[d].isEmpty())
                continue;
            const int other = named(one, one.detachForms[d]);
            if (other < 0 || other == plan.id) {
                input.warnings << QString("%1: $detach /forms=%2 forms no train").arg(plan.service, one.detachForms[d]);
                continue;
            }
            plan.detaches[d].forms = other;
            input.trains[size_t(other)].detachedFrom = plan.id;
        }
        if (!one.attach.isEmpty()) {
            const int other = named(one, one.attach);
            if (other >= 0 && other != plan.id) {
                plan.attachTo = other;
                ++input.trains[size_t(other)].attachesAwaited;
            } else {
                input.warnings << QString("%1: $attach=%2 names no train").arg(plan.service, one.attach);
            }
        }
        if (plan.transfers && !one.transfer.isEmpty()) {
            const int other = named(one, one.transfer);
            if (other >= 0 && other != plan.id) {
                plan.transferTo = other;
            } else {
                plan.transfers = false;
                input.warnings << QString("%1: $transfer=%2 names no train").arg(plan.service, one.transfer);
            }
        }
        if (!one.pickup.isEmpty()) {
            const int other = named(one, one.pickup);
            if (other >= 0 && other != plan.id)
                plan.pickup = other;
            else
                input.warnings << QString("%1: $pickup=%2 names no train").arg(plan.service, one.pickup);
        }
        // `$connect`: that train's stop at the same station (Open Rails'
        // platform name: the station's).
        for (const Connect &connect : one.connects) {
            const int other = named(one, connect.train);
            StopPlan &stop = plan.stops[size_t(connect.stop)];
            int theirs = -1;
            if (other >= 0 && other != plan.id)
                for (size_t k = 0; k < input.trains[size_t(other)].stops.size() && theirs < 0; ++k)
                    if (input.trains[size_t(other)].stops[k].platform == stop.platform)
                        theirs = int(k);
            if (theirs < 0) {
                input.warnings << QString("%1: $connect=%2 at %3, that train does not stop there")
                                      .arg(plan.service, connect.train, stop.platform);
                continue;
            }
            stop.connections.push_back(StopPlan::Connection{other, theirs, connect.maxDelay, connect.hold});
        }
        // `$activate`: that train, `$activated`, starts when this one
        // starts, arrives at or leaves that stop, or ends.
        for (const Activate &activate : one.activates) {
            const int other = named(one, activate.train);
            const auto activated = std::find_if(made.begin(), made.end(),
                                                [other](const Made &m) { return m.plan == other; });
            if (other < 0 || activated == made.end() || !activated->activated) {
                input.warnings << QString("%1: $activate=%2 activates no train ($activated)")
                                      .arg(plan.service, activate.train);
                continue;
            }
            TrainPlan &target = input.trains[size_t(other)];
            if (target.activatedBy >= 0)
                continue;
            int stop = -1;
            for (size_t k = 0; k < plan.stops.size() && stop < 0 && !activate.station.isEmpty(); ++k)
                if (plan.stops[k].platform == activate.station)
                    stop = int(k);
            if (!activate.station.isEmpty() && stop < 0) {
                input.warnings << QString("%1: $activate=%2 at %3, no stop there")
                                      .arg(plan.service, activate.train, activate.station);
                continue;
            }
            target.activatedBy = plan.id;
            target.activation = activate.when;
            target.activationStop = stop;
        }
        // `$create /ahead=`: put on its track ahead of that train.
        if (!one.ahead.isEmpty()) {
            const int other = named(one, one.ahead);
            if (other >= 0 && other != plan.id)
                plan.createAhead = other;
            else
                input.warnings << QString("%1: $create /ahead=%2 names no train").arg(plan.service, one.ahead);
        }
        std::sort(plan.follows.begin(), plan.follows.end(), [](const FollowPlan &a, const FollowPlan &b) {
            return a.part != b.part ? a.part < b.part : a.at < b.at;
        });
    }
    // Phase 9: one attaching or picking up reaches the end of the track
    // section its path ends in (Open Rails' route holds whole sections).
    for (const Made &one : made) {
        TrainPlan &plan = input.trains[size_t(one.plan)];
        if (plan.attachTo < 0 && plan.pickup < 0 && !plan.pickupStatic && !plan.transfers)
            continue;
        if (input.network == nullptr || plan.route.parts.empty() || plan.projection.size() != plan.route.parts.size()
                || plan.limits.size() != plan.route.parts.size())
            continue;
        RouteTrack &part = plan.route.parts.back();
        const Projection &way = plan.projection.back();
        if (way.sections.empty() || part.intervals().empty())
            continue;
        const TrackSection &section = input.network->sections()[size_t(way.sections.back().section)];
        const RouteInterval end = part.intervals().back();
        if (section.kind != TrackSection::Track || section.node != end.node)
            continue;
        const float beyond = end.forward() ? section.to : section.from;
        if ((end.forward() ? beyond - end.to : end.to - beyond) < 1.0f)
            continue;
        const double pathEnd = part.length();
        part.append(end.node, end.to, beyond);
        FinishPart(input, plan, part, plan.projection.back(), plan.limits.back());
        plan.endAt = pathEnd;
    }
    // Task 10: their shunting moves, from their commands.
    for (const Made &one : made)
        ShuntingRanges(input.trains[size_t(one.plan)]);
    // `$activated` and nothing activates it: it starts at its time (Open
    // Rails, with a message).
    for (const Made &one : made)
        if (one.activated && input.trains[size_t(one.plan)].activatedBy < 0)
            input.warnings << QString("%1: $activated, but no train activates it: it starts at its time")
                                  .arg(input.trains[size_t(one.plan)].service);
}

void ShuntingRanges(TrainPlan &plan) {
    plan.shunting.clear();
    const int parts = int(plan.route.parts.size());
    if (parts == 0 || plan.player)
        return;
    const auto range = [&](int part, double from, double to) {
        plan.shunting.push_back(TrainPlan::ShuntRange{part, from, to});
    };
    const auto whole = [&](int from, int to) {
        for (int p = from; p < to; ++p)
            range(p, 0.0, -1.0);
    };
    if (plan.timetableTrain) {
        // Its run to the train or cars it couples to, from its last stop.
        if (plan.attachTo >= 0 || plan.pickup >= 0 || plan.pickupStatic || plan.transfers) {
            if (plan.stops.empty()) {
                whole(0, parts);
            } else {
                const StopPlan &last = plan.stops.back();
                range(last.part, last.front, -1.0);
                whole(last.part + 1, parts);
            }
        }
        // Cars cut off from a train, moved up to their first stop.
        if (plan.detachedFrom >= 0) {
            if (plan.stops.empty()) {
                whole(0, parts);
            } else {
                const StopPlan &first = plan.stops.front();
                whole(0, first.part);
                range(first.part, 0.0, first.front);
            }
        }
        return;
    }
    for (const WaitPlan &wait : plan.waits) {
        const WaitingPoint::Kind kind = WaitingPoint::decode(wait.value).kind;
        if (kind != WaitingPoint::Attach && kind != WaitingPoint::Permission && kind != WaitingPoint::KeepFirst
                && kind != WaitingPoint::KeepLast)
            continue;
        double from = 0.0;
        for (const StopPlan &stop : plan.stops)
            if (stop.part == wait.part && stop.front <= wait.front)
                from = std::max(from, stop.front);
        range(wait.part, from, -1.0);
    }
}

unsigned int CarId(unsigned int consist, int uid) {
    return (consist & 0xFFFFu) * 65536u + (unsigned(uid) & 0xFFFFu);
}

void UniqueCarIds(SimulationInput &input) {
    // The activity's own ids first, as its events name them: the player's
    // train's and the loose consists'. Another train whose consist's number
    // is one of theirs (an activity numbering its objects below 32768) is
    // moved whole to the lowest number nobody has.
    std::set<unsigned int> reserved, used;
    for (const TrainPlan &plan : input.trains)
        for (const Vehicle &vehicle : plan.vehicles)
            if (vehicle.id != NoCar)
                (plan.player ? reserved : used).insert(vehicle.id / 65536u);
    for (const StaticConsist &consist : input.staticConsists)
        for (const Vehicle &vehicle : consist.vehicles)
            if (vehicle.id != NoCar)
                reserved.insert(vehicle.id / 65536u);
    for (TrainPlan &plan : input.trains) {
        if (plan.player)
            continue;
        std::map<unsigned int, unsigned int> moved;
        for (Vehicle &vehicle : plan.vehicles) {
            if (vehicle.id == NoCar || reserved.count(vehicle.id / 65536u) == 0)
                continue;
            const unsigned int from = vehicle.id / 65536u;
            auto to = moved.find(from);
            if (to == moved.end()) {
                unsigned int fresh = 1;
                while (fresh < 65536u && (reserved.count(fresh) != 0 || used.count(fresh) != 0))
                    ++fresh;
                used.insert(fresh);
                to = moved.emplace(from, fresh).first;
            }
            vehicle.id = CarId(to->second, int(vehicle.id % 65536u));
        }
    }
    // Every id there, then each one after its first (the activity's own
    // first) given the lowest number of its consist that no car has.
    std::unordered_map<unsigned int, int> count;
    const auto each = [&input](const std::function<void(Vehicle &, const QString &)> &visit) {
        for (TrainPlan &plan : input.trains)
            if (plan.player)
                for (Vehicle &vehicle : plan.vehicles)
                    visit(vehicle, QString());
        for (StaticConsist &consist : input.staticConsists)
            for (Vehicle &vehicle : consist.vehicles)
                visit(vehicle, consist.name);
        for (TrainPlan &plan : input.trains)
            if (!plan.player)
                for (Vehicle &vehicle : plan.vehicles)
                    visit(vehicle, QString());
    };
    each([&count](Vehicle &vehicle, const QString &) {
        if (vehicle.id != NoCar)
            ++count[vehicle.id];
    });
    std::unordered_set<unsigned int> seen;
    QStringList told;
    each([&](Vehicle &vehicle, const QString &loose) {
        if (vehicle.id == NoCar || seen.insert(vehicle.id).second)
            return;
        // A loose consist is one consist file: a UiD it repeats is told
        // (a train's are told as it is made).
        if (!loose.isEmpty() && !told.contains(loose)) {
            told << loose;
            input.warnings << QString("loose consist %1: a UiD repeated (%2); given another id")
                                  .arg(loose).arg(vehicle.id % 65536u);
        }
        const unsigned int consist = vehicle.id / 65536u;
        unsigned int low = 0;
        while (low <= 0xFFFFu && (count.count(CarId(consist, int(low))) != 0 || seen.count(CarId(consist, int(low))) != 0))
            ++low;
        vehicle.id = low <= 0xFFFFu ? CarId(consist, int(low)) : NoCar;
        if (vehicle.id != NoCar)
            seen.insert(vehicle.id);
    });
}

std::shared_ptr<SimulationInput> MakeInput(Activity *activity, TDB *tdb, float routeSpeedLimit,
                                                 std::shared_ptr<const TrackGeometry> geometry,
                                                 std::shared_ptr<const TrackNetwork> network, float restrictedSpeed,
                                                 bool work) {
    auto input = std::make_shared<SimulationInput>();
    input->runId = nextRun++;
    input->routeSpeedLimit = routeSpeedLimit > 0.0f ? routeSpeedLimit : 44.4444f;
    if (restrictedSpeed > 0.0f)
        input->restrictedSpeed = restrictedSpeed;
    input->geometry = geometry != nullptr ? geometry : std::make_shared<const TrackGeometry>(tdb);
    if (network == nullptr) {
        bool openRails = false;
        const std::shared_ptr<const SigCfg> config = SimulationSigCfg(tdb, &openRails);
        network = std::make_shared<const TrackNetwork>(tdb, *input->geometry, config.get(), openRails);
    }
    input->network = network;
    // The signal scripts' problems (task 05), for the user.
    input->warnings << network->scriptWarnings;
    if (activity == nullptr || tdb == nullptr)
        return input;
    if (activity->header != nullptr) {
        input->activity = activity->header->name;
        input->startTime = activity->header->startTime[0] * 3600 + activity->header->startTime[1] * 60
                + activity->header->startTime[2];
    }
    // An Open Rails timetable set (task 08): its trains, the chosen one the
    // player's (its start the run's); no events, zones or work orders yet.
    if (activity->isTimetables()) {
        TimetableTrains(*input, activity, tdb);
        UniqueCarIds(*input);
        for (const TrainPlan &plan : input->trains)
            if (plan.player)
                input->startTime = plan.startTime;
        return input;
    }
    const QString routePath = ContentPath::parentDirectory(activity->path);
    // The activity's restricted speed zones: their two ends on the track.
    for (ActivityObject *object : activity->restrictedSpeedZone) {
        float start[4], end[4];
        if (object == nullptr || !object->getSpeedZoneEnds(start, end))
            continue;
        SimulationInput::Zone zone;
        if (placeOnTrack(tdb, start, zone.node[0], zone.distance[0])
                && placeOnTrack(tdb, end, zone.node[1], zone.distance[1]))
            input->zones.push_back(zone);
    }
    for (const ActivityTrains::Train &train : ActivityTrains::List(activity)) {
        if (train.kind == ActivityTrains::PatternOnly)
            continue;
        const bool player = train.kind == ActivityTrains::Player;
        const QString name = player ? QString("%1 (player)").arg(train.service)
                                    : QString("%1 %2").arg(train.service).arg(train.time);
        Service *service = ActLib::GetServiceByName(train.service, routePath);
        Path *path = service != nullptr ? ActLib::GetPathByName(service->pathId, routePath) : nullptr;
        if (service == nullptr || path == nullptr || path->nodes().size() < 2) {
            input->warnings << QString("%1: %2").arg(name, service == nullptr ? "no service" : "no path");
            continue;
        }
        const int consistId = ConLib::addCon(Game::root + "/TRAINS/CONSISTS/", service->trainConfig + ".con");
        auto found = ConLib::con.find(consistId);
        const Consist *consist = found != ConLib::con.end() ? found->second : nullptr;
        if (consist == nullptr || consist->loaded != 1 || consist->engItems.isEmpty()) {
            input->warnings << QString("%1: no consist %2").arg(name, service->trainConfig);
            continue;
        }
        TrainPlan plan;
        plan.id = int(input->trains.size());
        plan.player = player;
        plan.service = train.service;
        plan.serviceTime = player ? -1 : train.time;
        plan.traffic = player ? -1 : train.index;
        plan.consist = service->trainConfig;
        vehiclesOf(*input, plan, {ConsistPart{consist, false}}, player, name);
        plan.efficiency = service->efficiency > 0.0f ? service->efficiency : 1.0f;
        plan.drivingEfficiency = player ? 0.9f : plan.efficiency;
        SetRates(plan, std::min(input->routeSpeedLimit, plan.maxSpeed * plan.efficiency));
        ActivityServiceDefinition *definition = ActivityTrains::Definition(activity, train);
        if (definition != nullptr && !definition->efficiency.isEmpty() && definition->efficiency.last() > 0.0f)
            plan.efficiency = definition->efficiency.last();
        plan.startTime = player ? input->startTime : train.time;
        plan.startSpeed = std::max(0.0f, service->startingSpeed);

        if (!routeOf(*input, tdb, plan, path, name))
            continue;

        // Station stops: the timetable's, each at its pass of the platform.
        const ActivityTimetable *timetable = train.timetable;
        if (timetable != nullptr) {
            const int count = std::min({timetable->platformStartID.size(), timetable->arrivalTime.size(),
                                        timetable->departTime.size()});
            QVector<Service::StationStop> stops;
            for (int i = 0; i < count; ++i) {
                Service::StationStop stop;
                stop.platformStartID = timetable->platformStartID[i];
                stop.skipCount = i < timetable->skipCount.size() ? timetable->skipCount[i] : 0;
                stop.distanceDownPath = i < timetable->distanceDownPath.size() ? timetable->distanceDownPath[i] : 0;
                stops.push_back(stop);
            }
            QVector<Path::PathObject> passes;
            for (const Path::PathObject *pass : path->pathObjects)
                if (pass != nullptr)
                    passes.push_back(*pass);
            const QVector<int> passOf = ServiceStops::Passes(stops, passes);
            int passengerCars = 0;
            for (const Vehicle &vehicle : plan.vehicles)
                passengerCars += vehicle.type() == 1 ? 1 : 0;
            for (int i = 0; i < count; ++i) {
                const TRitem *item = platformItem(tdb, stops[i].platformStartID);
                const QString platform = item != nullptr ? item->stationName : QString::number(stops[i].platformStartID);
                if (passOf[i] < 0 || passOf[i] >= passes.size()) {
                    input->warnings << QString("%1: the stop at %2 is not on the path").arg(name, platform);
                    continue;
                }
                StopPlan stop;
                if (!stopAt(tdb, plan, passes[passOf[i]], stop)) {
                    input->warnings << QString("%1: the stop at %2 is beyond its route").arg(name, platform);
                    continue;
                }
                const bool timed = timetable->arrivalTime[i] != 0 || timetable->departTime[i] != 0;
                stop.arrival = timed ? timetable->arrivalTime[i] : -1;
                stop.departure = timed ? timetable->departTime[i] : -1;
                const int passengers = passengersWaiting(activity, tdb, stops[i].platformStartID);
                stop.boarding = passengerCars > 0 ? std::max(20, 10 * passengers / passengerCars) : 20;
                stop.efficiency = definition != nullptr && i < definition->efficiency.size()
                        && definition->efficiency[i] > 0.0f ? definition->efficiency[i] : plan.efficiency;
                stop.platform = platform;
                stop.platformItem = stops[i].platformStartID;
                stop.entry = i;
                plan.stops.push_back(stop);
            }
        }

        // Waiting points: the path's wait nodes, where the front stops.
        const QVector<PathTrack::Node> &nodes = path->nodes();
        const QVector<PathTrack::Leg> &legs = path->legs();
        double down = 0.0;
        for (int k = 1; k < nodes.size() && k - 1 < legs.size(); ++k) {
            down += std::fabs(double(legs[k - 1].to) - double(legs[k - 1].from));
            if (nodes[k].type != PathTrack::NodeType::Wait)
                continue;
            WaitPlan wait;
            wait.value = nodes[k].waitTime;
            if (plan.route.place(down, wait.part, wait.front))
                plan.waits.push_back(wait);
        }
        finishTrain(*input, tdb, plan, path);
        standAtStart(plan);
        ShuntingRanges(plan);
        input->trains.push_back(std::move(plan));
    }
    input->staticConsists = StaticConsists(activity, tdb);
    UniqueCarIds(*input);
    input->events = Events(activity, tdb, *input, input->warnings);
    // The player's work orders, planned and run by the autopilot (task 07,
    // part B).
    if (work)
        ApplyWork(*input);
    return input;
}

}
