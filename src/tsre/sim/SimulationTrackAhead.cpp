#include <tsre/sim/SimulationCore.h>

#include <QCoreApplication>
#include <QLocale>

#include <algorithm>
#include <cmath>
#include <limits>
#include <tsre/sim/TrackNetwork.h>
#include <tsre/tdb/SignalType.h>

// What a train has ahead (task explore 07): Open Rails' track monitor's data
// (Train.GetTrainInfoAuto, UpdatePlayerTrainData) from the train's own way.

namespace Sim {

MonitorAspect MonitorAspectOf(int aspect, bool permission) {
    switch (aspect) {
    case SignalType::STOP: return permission ? MonitorAspect::Permission : MonitorAspect::Stop;
    case SignalType::STOP_AND_PROCEED: return MonitorAspect::StopAndProceed;
    case SignalType::RESTRICTING: return MonitorAspect::Restricted;
    case SignalType::APPROACH_1: return MonitorAspect::Approach1;
    case SignalType::APPROACH_2: return MonitorAspect::Approach2;
    case SignalType::APPROACH_3: return MonitorAspect::Approach3;
    case SignalType::CLEAR_1: return MonitorAspect::Clear1;
    case SignalType::CLEAR_2: return MonitorAspect::Clear2;
    default: return MonitorAspect::None;
    }
}

const char *MonitorAspectName(MonitorAspect aspect) {
    switch (aspect) {
    case MonitorAspect::Clear2: return "clear_2";
    case MonitorAspect::Clear1: return "clear_1";
    case MonitorAspect::Approach3: return "approach_3";
    case MonitorAspect::Approach2: return "approach_2";
    case MonitorAspect::Approach1: return "approach_1";
    case MonitorAspect::Restricted: return "restricted";
    case MonitorAspect::StopAndProceed: return "stop_and_proceed";
    case MonitorAspect::Stop: return "stop";
    case MonitorAspect::Permission: return "permission";
    case MonitorAspect::None: break;
    }
    return "none";
}

const char *AuthorityEndName(AuthorityEnd why) {
    switch (why) {
    case AuthorityEnd::EndOfPath: return "end_of_path";
    case AuthorityEnd::TrainAhead: return "train_ahead";
    case AuthorityEnd::MaxDistance: return "max_distance";
    case AuthorityEnd::EndOfAuthority: return "end_of_authority";
    case AuthorityEnd::None: break;
    }
    return "none";
}

namespace {
constexpr double MetresPerMile = 1609.344;
constexpr double MetresPerYard = 0.9144;
constexpr double MetresPerSecondMph = 0.44704;
}

QString AheadDistanceText(double metres, bool metric) {
    const QLocale locale;
    if (metric) {
        if (std::fabs(metres) < 100.0)
            return locale.toString(std::round(metres), 'f', 0) + " m";
        return locale.toString(metres / 1000.0, 'f', 1) + " km";
    }
    if (std::fabs(metres) < 0.1 * MetresPerMile)
        return locale.toString(std::round(metres / MetresPerYard), 'f', 0) + " yd";
    return locale.toString(metres / MetresPerMile, 'f', 1) + " mi";
}

QString AheadSpeedText(double metresPerSecond, bool metric) {
    const double shown = metric ? metresPerSecond * 3.6 : metresPerSecond / MetresPerSecondMph;
    return QLocale().toString(std::round(shown), 'f', 0);
}

QString AheadControlText(const TrackAhead &ahead) {
    if (ahead.signalMode)
        //% "Auto Signal"
        return qtTrId("ui.explore.monitor.auto.signal");
    QString why;
    switch (ahead.why) {
    case AuthorityEnd::EndOfPath:
        //% "End Path"
        why = qtTrId("ui.explore.monitor.end.path");
        break;
    case AuthorityEnd::TrainAhead:
        //% "TrainAhd"
        why = qtTrId("ui.explore.monitor.train.ahead");
        break;
    case AuthorityEnd::MaxDistance:
        //% "Max Dist"
        why = qtTrId("ui.explore.monitor.max.distance");
        break;
    case AuthorityEnd::EndOfAuthority:
        //% "End Auth"
        why = qtTrId("ui.explore.monitor.end.authority");
        break;
    case AuthorityEnd::None:
        break;
    }
    //% "Node"
    const QString node = qtTrId("ui.explore.monitor.node");
    return why.isEmpty() ? node : node + " : " + why;
}

QString MilepostText(float value) {
    return QString::number(double(value), 'g', 7);
}

bool TrackAhead::operator==(const TrackAhead &o) const {
    if (speed != o.speed || projected != o.projected || allowed != o.allowed || gradient != o.gradient
            || direction != o.direction || cabForward != o.cabForward || rearFree != o.rearFree
            || signalMode != o.signalMode || why != o.why || hasMilepost != o.hasMilepost || milepost != o.milepost
            || metricRoute != o.metricRoute || items.size() != o.items.size() || behind.size() != o.behind.size())
        return false;
    auto same = [](const AheadItem &a, const AheadItem &b) {
        return a.kind == b.kind && a.distance == b.distance && a.speed == b.speed && a.aspect == b.aspect
                && a.speedKind == b.speedKind && a.authority == b.authority && a.value == b.value && a.text == b.text
                && a.length == b.length && a.enabled == b.enabled && a.right == b.right && a.exact == b.exact
                && a.item == b.item;
    };
    for (size_t k = 0; k < items.size(); ++k)
        if (!same(items[k], o.items[k]))
            return false;
    for (size_t k = 0; k < behind.size(); ++k)
        if (!same(behind[k], o.behind[k]))
            return false;
    return true;
}

namespace {
// A way's items from the first at or past `from` (they are in route
// distance order).
template <typename Item, typename At>
auto firstFrom(const std::vector<Item> &items, double from, At at) {
    return std::lower_bound(items.begin(), items.end(), from,
                            [&at](const Item &item, double d) { return at(item) < d; });
}
const auto itemAt = [](const ProjectedItem &item) { return item.at; };
}

bool SimulationCore::trackAhead(int train, TrackAhead &out) const {
    out = TrackAhead();
    if (train < 0 || size_t(train) >= states.size() || in->network == nullptr)
        return false;
    const TrainState &s = states[size_t(train)];
    const Runtime &rt = runtime[size_t(train)];
    if (s.status == TrainStatus::Waiting || s.status == TrainStatus::Finished || s.part < 0
            || size_t(s.part) >= rt.ways.size() || size_t(s.part) >= rt.parts.size())
        return false;
    const TrackNetwork &network = *in->network;
    const Projection &way = rt.ways[size_t(s.part)];
    const double front = s.front;
    const double reach = front + AheadReach;
    const double partLength = rt.parts[size_t(s.part)].length();

    out.speed = s.speed;
    out.projected = s.speed;
    out.allowed = float(allowedSpeedOf(train));
    out.metricRoute = in->metricRoute;
    out.rearFree = front - rt.length > 1.0;
    out.hasMilepost = MilepostReading(way, network, front, out.milepost);
    {
        // Its gradient over its first 20 m (+ rising toward its front).
        const double span = std::min(20.0, std::max(1.0, rt.length));
        TrackPose ahead, behind;
        if (pose(train, front, ahead) && pose(train, front - span, behind))
            out.gradient = float(std::clamp(double(ahead.y - behind.y) / span, -0.2, 0.2) * 100.0);
    }
    if (rt.drivenState)
        drivenAhead(train, out);

    std::vector<AheadItem> &items = out.items;
    // Stop signals: every one up to the reach, and the first beyond it on
    // the part (Open Rails draws it at the monitor's top edge); none past
    // the first showing STOP, and no speed signals or posts past it either
    // (Open Rails' SignalObjectItems end there: what lies beyond a red
    // signal is not known yet).
    double signalled = std::numeric_limits<double>::infinity();
    for (size_t k = std::min(rt.passed, way.stopSignals.size()); k < way.stopSignals.size(); ++k) {
        const ProjectedSignal &signal = way.stopSignals[k];
        if (signal.at < front)
            continue;
        AheadItem item;
        item.kind = AheadItem::Signal;
        item.distance = signal.at - front;
        int shown = 0;
        for (int head : network.signalGroups()[size_t(signal.signal)].heads)
            if (network.isNormal(network.heads()[size_t(head)])) {
                shown = std::max(shown, headAspect[size_t(head)]);
                if (item.item < 0)
                    item.item = network.heads()[size_t(head)].item;
            }
        item.aspect = MonitorAspectOf(shown, rt.permission == signal.signal);
        item.speed = signalSpeedOf(signal.signal);
        items.push_back(item);
        if (signal.at > reach)
            break;
        if (shown == SignalType::STOP) {
            signalled = signal.at;
            break;
        }
    }
    const double postsReach = std::min(reach, signalled);
    // Heads of SPEED signals, with a speed for the aspect they show.
    for (auto it = firstFrom(way.heads, front, itemAt); it != way.heads.end() && it->at <= postsReach; ++it) {
        const ProjectedItem &on = *it;
        const SignalHead &head = network.heads()[size_t(on.index)];
        if (head.kind < 0 || network.kinds()[size_t(head.kind)].function != SignalFunction::Speed)
            continue;
        float speed = -1.0f;
        for (const SignalKind::Aspect &aspect : network.kinds()[size_t(head.kind)].aspects)
            if (aspect.aspect == headAspect[size_t(on.index)])
                speed = aspect.speed;
        if (speed <= 0.0f)
            continue;
        AheadItem item;
        item.kind = AheadItem::SpeedSignal;
        item.distance = on.at - front;
        item.speed = speed;
        item.aspect = MonitorAspectOf(headAspect[size_t(on.index)]);
        item.item = head.item;
        items.push_back(item);
    }
    // Speed posts for its kind of train; a resume post gives the route's
    // limit (Open Rails' 999 in activities).
    for (auto it = firstFrom(way.speedPosts, front, itemAt); it != way.speedPosts.end() && it->at <= postsReach;
         ++it) {
        const ProjectedItem &on = *it;
        const SpeedPost &post = network.speedPosts()[size_t(on.index)];
        if (!(rt.passenger ? post.passenger : post.freight) && post.kind != SpeedPost::Resume)
            continue;
        AheadItem item;
        item.kind = AheadItem::SpeedPost;
        item.distance = on.at - front;
        item.speed = post.kind == SpeedPost::Resume ? in->routeSpeedLimit : post.speed;
        item.speedKind = post.kind == SpeedPost::Warning ? AheadItem::Warning : AheadItem::Standard;
        item.item = post.item;
        if (item.speed > 0.0f)
            items.push_back(item);
    }
    // The activity's restricted speed zones on the part: their start at the
    // zone's speed, their end at the limit after it.
    for (const SimulationInput::Zone &zone : in->zones) {
        double a = 0.0, b = 0.0;
        if (!rt.parts[size_t(s.part)].find(zone.node[0], zone.distance[0], a)
                || !rt.parts[size_t(s.part)].find(zone.node[1], zone.distance[1], b))
            continue;
        if (a > b)
            std::swap(a, b);
        if (a >= front && a <= postsReach) {
            AheadItem item;
            item.kind = AheadItem::SpeedPost;
            item.distance = a - front;
            item.speed = in->restrictedSpeed;
            item.speedKind = AheadItem::ZoneStart;
            items.push_back(item);
        }
        if (b >= front && b <= postsReach) {
            float after = in->routeSpeedLimit;
            if (size_t(s.part) < rt.limits.size())
                for (const SpeedLimit &limit : rt.limits[size_t(s.part)])
                    if (limit.from <= b + 1.0 && limit.to > b + 1.0)
                        after = limit.speed;
            AheadItem item;
            item.kind = AheadItem::SpeedPost;
            item.distance = b - front;
            item.speed = after;
            item.speedKind = AheadItem::ZoneEnd;
            items.push_back(item);
        }
    }
    // Mileposts, one of a value within MilepostSameReach (Open Rails); each
    // exact where its value is (Projection::milepostMarks), the one kept of
    // a pair also where the other was.
    {
        const std::vector<std::pair<double, float>> &marks = way.milepostMarks;
        const auto exactAt = [&](double at) {
            const auto mark = std::lower_bound(marks.begin(), marks.end(), at - 0.01,
                                               [](const std::pair<double, float> &m, double a) { return m.first < a; });
            return mark != marks.end() && mark->first <= at + 0.01;
        };
        double lastAt = -1e9;
        float lastValue = -1e9f;
        size_t last = items.size();
        for (auto it = firstFrom(way.mileposts, front, itemAt); it != way.mileposts.end() && it->at <= reach; ++it) {
            const ProjectedItem &on = *it;
            if (on.at <= front)
                continue;
            const Milepost &post = network.mileposts()[size_t(on.index)];
            if (on.at - lastAt < MilepostSameReach && post.value == lastValue) {
                if (last < items.size() && exactAt(on.at))
                    items[last].exact = true;
                continue;
            }
            lastAt = on.at;
            lastValue = post.value;
            AheadItem item;
            item.kind = AheadItem::Milepost;
            item.distance = on.at - front;
            item.value = post.value;
            item.text = MilepostText(post.value);
            item.exact = exactAt(on.at);
            item.item = post.item;
            last = items.size();
            items.push_back(item);
        }
    }
    // The next station stop on this part, by its platform, at any distance
    // (Open Rails' StationStops[0]; the monitor draws it within its reach).
    // Standing at a stop: that one, until it moves off (Open Rails keeps
    // it first in StationStops until the train departs).
    const int stopIndex = s.atStation >= 0 ? s.atStation : s.nextStop;
    if (stopIndex >= 0 && size_t(stopIndex) < rt.stops.size()) {
        const StopPlan &stop = rt.stops[size_t(stopIndex)];
        const double farEnd = std::max(stop.platformEnd, stop.platformStart);
        const double nearEnd = std::min(stop.platformEnd, stop.platformStart);
        // Standing there, kept with its far end behind the front (a stop
        // point past the platform's end): Open Rails draws it beside the
        // train then.
        if (stop.part == s.part && (farEnd > front || stopIndex == s.atStation)) {
            AheadItem item;
            item.kind = AheadItem::Station;
            item.distance = farEnd - front;
            item.length = std::max(0.0, farEnd - nearEnd);
            item.item = stop.platformItem;
            items.push_back(item);
        }
    }
    // The reversal at the part's end, when another part follows, at any
    // distance (Open Rails' AddTrainReversalInfo).
    if (size_t(s.part) + 1 < rt.parts.size()) {
        const double at = size_t(s.part) < rt.reversalAt.size() && rt.reversalAt[size_t(s.part)] >= 0.0
                ? rt.reversalAt[size_t(s.part)] : partLength;
        if (at >= front - 1.0) {
            AheadItem item;
            item.kind = AheadItem::Reversal;
            item.distance = std::max(0.0, at - front);
            item.enabled = at - front <= ReversalEnabledReach;
            items.push_back(item);
        }
    }
    // Facing switches whose route diverges (it goes out by the pin of its
    // other route), Open Rails' FACING_SWITCH.
    for (auto it = firstFrom(way.sections, front, [](const ProjectedSection &p) { return p.enter; });
         it != way.sections.end() && it->enter <= reach; ++it) {
        const ProjectedSection &pass = *it;
        const TrackSection &section = network.sections()[size_t(pass.section)];
        if (section.kind != TrackSection::Junction || pass.pinIn != 0 || pass.pinOut == section.mainPin)
            continue;
        AheadItem item;
        item.kind = AheadItem::Switch;
        item.distance = pass.enter - front;
        item.right = section.divergesRight;
        item.item = section.node;
        items.push_back(item);
    }
    // Its authority: a stop signal not cleared for it ends it (Auto
    // Signal: the core says so, or a stop signal stands where it ends, as
    // at a station whose exit signal is held), else why it ends where it
    // does (Auto Node).
    out.signalMode = rt.endsAtSignal;
    for (size_t k = std::min(rt.passed, way.stopSignals.size()); !out.signalMode && k < way.stopSignals.size(); ++k) {
        const double at = way.stopSignals[k].at;
        if (at > s.authority + 1.0)
            break;
        out.signalMode = at >= front && std::fabs(at - s.authority) <= 1.0;
    }
    if (!out.signalMode) {
        if (s.authority < front - 1.0)
            out.why = AuthorityEnd::EndOfAuthority;
        else if (s.authority >= partLength - 1.0)
            out.why = AuthorityEnd::EndOfPath;
        else if (s.blockedBy != NoHolder)
            out.why = AuthorityEnd::TrainAhead;
        else
            out.why = AuthorityEnd::MaxDistance;
        if (out.why != AuthorityEnd::EndOfAuthority && s.authority >= front && s.authority <= reach) {
            AheadItem item;
            item.kind = AheadItem::Authority;
            item.distance = s.authority - front;
            item.authority = out.why;
            items.push_back(item);
        }
    }
    std::stable_sort(items.begin(), items.end(),
                     [](const AheadItem &a, const AheadItem &b) { return a.distance < b.distance; });
    return true;
}

}
