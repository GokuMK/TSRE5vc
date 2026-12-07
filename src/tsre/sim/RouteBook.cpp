#include <tsre/sim/RouteBook.h>

#include <QFileInfo>
#include <QHash>
#include <algorithm>
#include <cmath>
#include <tsre/sim/SimulationInput.h>
#include <tsre/sim/TrackNetwork.h>
#include <tsre/sim/TrainRoute.h>
#include <tsre/tdb/TDB.h>
#include <tsre/tdb/TRitem.h>
#include <tsre/tdb/TRnode.h>
#include <tsre/trains/VehicleDefinition.h>

// Task explore 09: the driver's timetable of a train's whole path.

namespace Sim {

namespace {

constexpr double MetresPerMile = 1609.344;
// A station's platforms of one name on a part, this close, are one
// station; a stop of the plan this close to them is theirs.
constexpr double StationGap = 2000.0;
constexpr double StopNear = 300.0;
// Without stop signals around a station: how far its junctions are looked
// for.
constexpr double StationReach = 3000.0;
// The speed profile's step (the passing times' approximation).
constexpr double ProfileStep = 25.0;

// A pair of platform or siding items: their nodes and places, names.
struct Pair {
    bool siding = false;
    int nodeA = -1, nodeB = -1;
    float atA = 0.0f, atB = 0.0f;
    int itemA = -1, itemB = -1;
    QString station;
    QString name;
    bool marker() const {
        return nodeA > 0 && nodeA == nodeB && std::fabs(double(atA) - double(atB)) <= MarkerLength;
    }
};

std::vector<Pair> itemPairs(TDB &tdb) {
    QHash<int, int> nodeOfItem;
    for (const auto &entry : tdb.trackNodes) {
        const TRnode *node = entry.second;
        if (node == nullptr || node->typ != 1 || node->trItemRef == nullptr)
            continue;
        for (int i = 0; i < node->iTri; ++i)
            nodeOfItem.insert(node->trItemRef[i], entry.first);
    }
    std::vector<Pair> pairs;
    for (const auto &entry : tdb.trackItems) {
        TRitem *item = entry.second;
        if (item == nullptr || item->platformTrItemData == nullptr)
            continue;
        const bool platform = item->type.compare("platformitem", Qt::CaseInsensitive) == 0;
        const bool siding = item->type.compare("sidingitem", Qt::CaseInsensitive) == 0;
        if (!platform && !siding)
            continue;
        const int other = int(item->platformTrItemData[1]);
        if (other <= int(item->trItemId))
            continue;
        const auto found = tdb.trackItems.find(other);
        if (found == tdb.trackItems.end() || found->second == nullptr)
            continue;
        Pair pair;
        pair.siding = siding;
        pair.itemA = int(item->trItemId);
        pair.itemB = other;
        pair.nodeA = nodeOfItem.value(pair.itemA, -1);
        pair.nodeB = nodeOfItem.value(pair.itemB, -1);
        pair.atA = item->getTrackPosition();
        pair.atB = found->second->getTrackPosition();
        pair.station = item->stationName.trimmed();
        pair.name = item->platformName.trimmed();
        pairs.push_back(pair);
    }
    std::sort(pairs.begin(), pairs.end(), [](const Pair &a, const Pair &b) { return a.itemA < b.itemA; });
    return pairs;
}

// A part's line speed at a route distance: its limits' where one holds,
// else the route's.
float speedAt(const std::vector<SpeedLimit> &limits, double at, float route) {
    for (const SpeedLimit &limit : limits)
        if (limit.from <= at && limit.to > at)
            return limit.speed;
    return route;
}

}

double BookDistance(const SimulationInput &in, int train, int part, double at) {
    if (train < 0 || size_t(train) >= in.trains.size())
        return 0.0;
    const TrainPlan &plan = in.trains[size_t(train)];
    double offset = -plan.startFront;
    for (int p = 0; p < part && size_t(p) < plan.route.parts.size(); ++p)
        offset += plan.route.parts[size_t(p)].length();
    return offset + at;
}

RouteBook MakeRouteBook(const SimulationInput &in, int train, TDB &tdb) {
    RouteBook book;
    if (train < 0 || size_t(train) >= in.trains.size() || in.network == nullptr)
        return book;
    const TrainPlan &plan = in.trains[size_t(train)];
    const TrackNetwork &network = *in.network;
    book.train = train;
    book.metricRoute = in.metricRoute;
    const std::vector<Pair> pairs = itemPairs(tdb);
    const float route = in.routeSpeedLimit;

    // The rows on each part.
    for (size_t p = 0; p < plan.route.parts.size(); ++p) {
        const RouteTrack &part = plan.route.parts[p];
        const double length = part.length();
        const double start = p == 0 ? plan.startFront : 0.0;
        const Projection *way = p < plan.projection.size() ? &plan.projection[p] : nullptr;
        static const std::vector<SpeedLimit> none;
        const std::vector<SpeedLimit> &limits = p < plan.limits.size() ? plan.limits[p] : none;
        std::vector<BookRow> rows;
        // Stations: platforms of one name on the part, near each other.
        struct Span {
            QString station;
            QString key;
            double from = 0.0, to = 0.0;
            std::vector<int> items;
        };
        std::vector<Span> spans;
        for (const Pair &pair : pairs) {
            double a = 0.0, b = 0.0;
            if (!part.find(pair.nodeA, pair.atA, a) || !part.find(pair.nodeB, pair.atB, b))
                continue;
            if (pair.marker()) {
                BookRow row;
                row.kind = BookRow::Marker;
                row.part = int(p);
                row.at = (a + b) / 2.0;
                row.length = std::fabs(a - b);
                row.name = pair.siding ? pair.name : (!pair.station.isEmpty() ? pair.station : pair.name);
                // Each name once on a part within a station's reach (a
                // marker on each track of a double line).
                bool again = false;
                for (const BookRow &other : rows)
                    again = again || (other.kind == BookRow::Marker && other.name == row.name
                                      && std::fabs(other.at - row.at) < StopNear);
                if (!again && row.at >= start - 1.0)
                    rows.push_back(row);
                continue;
            }
            if (pair.siding || pair.station.isEmpty())
                continue;
            const QString key = pair.station.toLower();
            const double from = std::min(a, b), to = std::max(a, b);
            Span *into = nullptr;
            for (Span &span : spans)
                if (span.key == key && from <= span.to + StationGap && to >= span.from - StationGap)
                    into = &span;
            if (into == nullptr) {
                spans.push_back(Span{pair.station, key, from, to, {}});
                into = &spans.back();
            }
            into->from = std::min(into->from, from);
            into->to = std::max(into->to, to);
            into->items.push_back(pair.itemA);
            into->items.push_back(pair.itemB);
        }
        for (const Span &span : spans) {
            BookRow row;
            row.part = int(p);
            row.name = span.station;
            row.length = span.to - span.from;
            // Its stop in the plan: by its platform items, else nearby.
            for (size_t k = 0; k < plan.stops.size() && row.stop < 0; ++k) {
                const StopPlan &stop = plan.stops[k];
                if (size_t(stop.part) != p)
                    continue;
                const bool byItem = std::find(span.items.begin(), span.items.end(), stop.platformItem) != span.items.end();
                if (byItem || (stop.front >= span.from - StopNear && stop.front <= span.to + StopNear)) {
                    row.stop = int(k);
                    row.at = stop.front;
                    row.arrival = stop.arrival;
                    row.departure = stop.departure;
                }
            }
            if (row.stop < 0)
                row.at = (span.from + span.to) / 2.0;
            // Behind the train's start: only the station it starts at.
            if (row.at < start - 1.0) {
                if (span.to < start - 1.0)
                    continue;
                row.at = start;
            }
            // A station when the path passes a junction between the stop
            // signals around its platforms.
            double before = std::max(0.0, span.from - StationReach), after = std::min(length, span.to + StationReach);
            if (way != nullptr) {
                for (const ProjectedSignal &signal : way->stopSignals) {
                    if (signal.at <= span.from + 1.0)
                        before = std::max(before, signal.at);
                    if (signal.at >= span.to - 1.0) {
                        after = std::min(after, signal.at);
                        break;
                    }
                }
            }
            bool junction = false;
            if (way != nullptr)
                for (const ProjectedSection &pass : way->sections)
                    junction = junction || (network.sections()[size_t(pass.section)].kind == TrackSection::Junction
                                            && pass.enter >= before && pass.enter <= after);
            row.kind = junction ? BookRow::Station : BookRow::Stop;
            rows.push_back(row);
        }
        // Where the line speed changes.
        std::vector<double> cuts;
        for (const SpeedLimit &limit : limits) {
            cuts.push_back(limit.from);
            cuts.push_back(limit.to);
        }
        std::sort(cuts.begin(), cuts.end());
        cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
        for (double cut : cuts) {
            if (cut <= start + 1.0 || cut >= length - 1.0)
                continue;
            const float was = speedAt(limits, cut - 0.01, route), now = speedAt(limits, cut + 0.01, route);
            if (std::fabs(was - now) < 0.01f)
                continue;
            BookRow row;
            row.kind = BookRow::Speed;
            row.part = int(p);
            row.at = cut;
            rows.push_back(row);
        }
        std::stable_sort(rows.begin(), rows.end(), [](const BookRow &a, const BookRow &b) { return a.at < b.at; });
        // Where the path starts, without a row there.
        if (p == 0 && (rows.empty() || rows.front().at > start + 200.0)) {
            BookRow row;
            row.kind = BookRow::Start;
            row.at = start;
            rows.insert(rows.begin(), row);
        }
        // A speed change at a station's or marker's place is theirs.
        for (size_t k = 0; k < rows.size(); ++k) {
            BookRow &row = rows[k];
            row.speed = speedAt(limits, row.at + 0.01, route);
            if (row.kind == BookRow::Speed)
                row.speedChanges = true;
        }
        for (size_t k = 0; k + 1 < rows.size();) {
            BookRow &a = rows[k];
            BookRow &b = rows[k + 1];
            if (std::fabs(a.at - b.at) < 1.0 && (a.kind == BookRow::Speed) != (b.kind == BookRow::Speed)) {
                BookRow &keep = a.kind == BookRow::Speed ? b : a;
                keep.speedChanges = true;
                rows.erase(rows.begin() + long(a.kind == BookRow::Speed ? k : k + 1));
                continue;
            }
            ++k;
        }
        if (p == 0 && !rows.empty())
            rows.front().speedChanges = true;
        for (BookRow &row : rows) {
            row.fromStart = BookDistance(in, train, int(p), row.at);
            float reading = 0.0f;
            if (way != nullptr && MilepostReading(*way, network, row.at, reading)) {
                row.km = reading;
                row.kmFromPosts = true;
            } else {
                row.km = row.fromStart / (book.metricRoute ? 1000.0 : MetresPerMile);
            }
            book.rows.push_back(row);
        }
    }

    // An Open Rails timetable's passing times, by the station's name.
    for (const TrainPlan::Pass &pass : plan.passes)
        for (BookRow &row : book.rows)
            if (row.stop < 0 && row.passing < 0 && (row.kind == BookRow::Station || row.kind == BookRow::Stop)
                    && row.name.toLower() == pass.station) {
                row.passing = pass.time;
                break;
            }

    // The approximate times: a speed profile along the path (the line speed
    // and the train's top speed, its acceleration and braking, standing at
    // its stops and reversals), its running times fitted between the
    // booked ones.
    struct Sample {
        double g = 0.0;
        double cap = 0.0;
        bool zero = false;
        double v = 0.0;
        double t = 0.0;
    };
    std::vector<Sample> samples;
    const double top = plan.maxSpeed > 0.0f ? plan.maxSpeed : route;
    for (size_t p = 0; p < plan.route.parts.size(); ++p) {
        const double length = plan.route.parts[p].length();
        const double start = p == 0 ? plan.startFront : 0.0;
        static const std::vector<SpeedLimit> none;
        const std::vector<SpeedLimit> &limits = p < plan.limits.size() ? plan.limits[p] : none;
        std::vector<double> points;
        for (double s = start; s < length; s += ProfileStep)
            points.push_back(s);
        points.push_back(length);
        std::vector<double> stops;
        for (const StopPlan &stop : plan.stops)
            if (size_t(stop.part) == p && stop.front >= start)
                stops.push_back(stop.front);
        points.insert(points.end(), stops.begin(), stops.end());
        std::sort(points.begin(), points.end());
        points.erase(std::unique(points.begin(), points.end()), points.end());
        for (double s : points) {
            Sample sample;
            sample.g = BookDistance(in, train, int(p), s);
            sample.cap = std::min(double(speedAt(limits, s + 0.01, route)), top);
            sample.zero = s >= length - 1e-6 || std::find(stops.begin(), stops.end(), s) != stops.end();
            if (!samples.empty() && sample.g <= samples.back().g)
                sample.g = samples.back().g + 1e-3;
            samples.push_back(sample);
        }
    }
    if (!samples.empty()) {
        const double a = std::max(0.1, double(plan.acceleration * plan.accelerationFactor));
        const double d = std::max(0.1, double(plan.deceleration * plan.decelerationFactor));
        samples.front().v = std::min(double(plan.startSpeed), samples.front().cap);
        for (size_t i = 1; i < samples.size(); ++i) {
            const double ds = samples[i].g - samples[i - 1].g;
            samples[i].v = samples[i].zero ? 0.0
                                           : std::min(samples[i].cap, std::sqrt(samples[i - 1].v * samples[i - 1].v + 2.0 * a * ds));
        }
        for (size_t i = samples.size() - 1; i-- > 0;) {
            const double ds = samples[i + 1].g - samples[i].g;
            samples[i].v = std::min(samples[i].v, std::sqrt(samples[i + 1].v * samples[i + 1].v + 2.0 * d * ds));
        }
        for (size_t i = 1; i < samples.size(); ++i) {
            const double ds = samples[i].g - samples[i - 1].g;
            samples[i].t = samples[i - 1].t + ds / std::max(0.3, (samples[i].v + samples[i - 1].v) / 2.0);
        }
    }
    const auto runTime = [&](double g) {
        if (samples.empty())
            return 0.0;
        auto it = std::lower_bound(samples.begin(), samples.end(), g,
                                   [](const Sample &s, double value) { return s.g < value; });
        if (it == samples.begin())
            return it->t;
        if (it == samples.end())
            return samples.back().t;
        const Sample &b = *it, &a = *(it - 1);
        return a.t + (b.t - a.t) * (g - a.g) / std::max(1e-6, b.g - a.g);
    };
    // The booked times along the path: where (g) and when; the train's start
    // first.
    struct Anchor {
        double g;
        double t;
    };
    std::vector<Anchor> anchors{{0.0, double(plan.startTime)}};
    for (const BookRow &row : book.rows) {
        if (row.arrival >= 0)
            anchors.push_back({row.fromStart, double(row.arrival)});
        if (row.departure >= 0)
            anchors.push_back({row.fromStart, double(row.departure)});
        if (row.passing >= 0)
            anchors.push_back({row.fromStart, double(row.passing)});
    }
    std::stable_sort(anchors.begin(), anchors.end(), [](const Anchor &x, const Anchor &y) { return x.g < y.g; });
    const auto estimate = [&](double g) {
        // The last anchor at or before it (its latest time there), the
        // first after it.
        const Anchor *before = nullptr, *after = nullptr;
        for (const Anchor &anchor : anchors) {
            if (anchor.g <= g + 1e-6) {
                if (before == nullptr || anchor.g > before->g + 1e-6 || anchor.t > before->t)
                    before = &anchor;
            } else if (after == nullptr) {
                after = &anchor;
            }
        }
        if (before == nullptr)
            return double(plan.startTime) + runTime(g);
        const double run = runTime(g) - runTime(before->g);
        if (after == nullptr)
            return before->t + run;
        const double span = runTime(after->g) - runTime(before->g);
        return before->t + (span > 1.0 ? run * (after->t - before->t) / span : 0.0);
    };
    for (BookRow &row : book.rows) {
        if (row.stop >= 0) {
            if (row.arrival < 0 && row.departure < 0) {
                row.arrival = int(std::lround(estimate(row.fromStart)));
                row.departure = row.arrival + plan.stops[size_t(row.stop)].boarding;
                row.estimated = true;
            }
            continue;
        }
        if (row.passing < 0) {
            row.passing = int(std::lround(estimate(row.fromStart)));
            row.estimated = true;
        }
    }

    // The header.
    book.number = plan.fields[TrainFields::Number];
    if (book.number.isEmpty())
        book.number = plan.service;
    book.name = plan.fields[TrainFields::Name];
    book.origin = plan.fields[TrainFields::Origin];
    book.destination = plan.fields[TrainFields::Destination];
    for (const BookRow &row : book.rows)
        if (row.kind == BookRow::Station || row.kind == BookRow::Stop) {
            if (book.origin.isEmpty())
                book.origin = row.name;
            if (plan.fields[TrainFields::Destination].isEmpty())
                book.destination = row.name;
        }
    for (const Vehicle &vehicle : plan.vehicles) {
        book.mass += vehicle.definition ? vehicle.mass() : 0.0;
        if (vehicle.definition && vehicle.type() >= 4)
            book.locos << (!vehicle.definition->engName.isEmpty() ? vehicle.definition->engName
                                                                   : QFileInfo(vehicle.file).completeBaseName());
    }
    book.length = plan.length;
    book.topSpeed = float(top);
    return book;
}

}
