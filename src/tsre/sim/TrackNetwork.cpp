#include <tsre/sim/TrackNetwork.h>

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <tsre/Game.h>
#include <tsre/fileFunctions/RouteFiles.h>
#include <tsre/sim/TrackGeometry.h>
#include <tsre/sim/TrainRoute.h>
#include <tsre/tdb/SigCfg.h>
#include <tsre/tdb/SignalType.h>
#include <tsre/tdb/TDB.h>
#include <tsre/tdb/TRitem.h>
#include <tsre/tdb/TRnode.h>
#include <tsre/tdb/TSection.h>
#include <tsre/tdb/TSectionDAT.h>
#include <tsre/tdb/TrackShape.h>
#include <tsre/tdb/TrackSpeedPosts.h>
#include <tsre/trains/PathTrack.h>

namespace Sim {

namespace {

// Closer than this, two places on a node are one.
constexpr float Same = 0.05f;
// Heads within this of each other (on one node, one way) are one signal.
constexpr float OneSignal = 0.1f;

SignalFunction functionOf(const QString &name, const SigCfg *config) {
    QString function = name.toUpper();
    if (config != nullptr) {
        // Open Rails' functions declare the MSTS function they act as.
        auto declared = config->signalFunctions.constFind(function.toLower());
        if (declared == config->signalFunctions.constEnd())
            declared = config->signalFunctions.constFind(function);
        if (declared != config->signalFunctions.constEnd())
            function = declared.value().toUpper();
    }
    if (function == "NORMAL") return SignalFunction::Normal;
    // MSTS's own files spell it DISTANCE.
    if (function == "DISTANT" || function == "DISTANCE") return SignalFunction::Distant;
    if (function == "REPEATER") return SignalFunction::Repeater;
    if (function == "SHUNTING") return SignalFunction::Shunting;
    if (function == "INFO") return SignalFunction::Info;
    if (function == "SPEED") return SignalFunction::Speed;
    return SignalFunction::Other;
}

SignalKind kindOf(const SignalType &type, const SigCfg *config, bool openRailsConfig) {
    SignalKind kind;
    kind.name = type.name;
    kind.function = functionOf(type.function, config);
    for (const SignalType::AspectEntry &entry : type.aspects) {
        SignalKind::Aspect aspect;
        aspect.aspect = int(entry.aspect);
        const SignalType::DrawState *state = type.drawState(entry.drawState);
        aspect.drawState = state != nullptr ? state->index : 0;
        aspect.speed = entry.speedMpS;
        aspect.noSpeedReduction = entry.noSpeedReduction;
        kind.aspects.push_back(aspect);
    }
    std::stable_sort(kind.aspects.begin(), kind.aspects.end(),
                     [](const SignalKind::Aspect &a, const SignalKind::Aspect &b) { return a.aspect < b.aspect; });
    for (const SignalType::DrawState &state : type.drawStates)
        if (!kind.drawStateNames.contains(state.index))
            kind.drawStateNames.insert(state.index, state.name);
    const SignalType::DrawState *fallback = type.defaultDrawState();
    kind.defaultDrawState = fallback != nullptr ? fallback->index : 0;
    // Open Rails: one value in the route root's file counts NORMAL heads; in
    // OpenRails/sigcfg.dat, or the first of two values, it counts signals.
    if (!type.numClearAhead.isEmpty())
        kind.clearAhead = type.numClearAhead.first();
    kind.countsSignals = openRailsConfig || type.numClearAhead.size() >= 2;
    if (config != nullptr && !type.normalSubtype.isEmpty())
        kind.normalSubtype = int(config->normalSubtypes.indexOf(type.normalSubtype));
    kind.approachPosition = type.approachControlPositionM;
    kind.approachSpeed = type.approachControlSpeedMpS;
    kind.scriptName = type.script.isEmpty() ? type.name.toLower() : type.script.toLower();
    return kind;
}

// A file in a folder by its name as spelled; empty for none (content in
// another letter case is for the content-case converter).
QString fileIn(const QString &folder, const QString &name) {
    const QString path = folder + "/" + name;
    // Through the route's files: a server client's are its server's.
    return RouteFiles::exists(path) ? path : QString();
}

// A junction's other route turns right, seen from its input (task explore
// 07): the first curve of the switch shape's paths other than its main
// route, Open Rails' TrJunctionNode.GetAngle (the last such path's; no
// curve found: right, as Open Rails takes an angle of 0).
bool DivergesRight(TDB *tdb, const TRnode *junction) {
    if (tdb == nullptr || tdb->tsection == nullptr || junction == nullptr)
        return true;
    auto shape = tdb->tsection->shape.find(int(junction->junction.shapeIndex));
    if (shape == tdb->tsection->shape.end() || shape->second == nullptr || shape->second->path == nullptr)
        return true;
    const TrackShape &track = *shape->second;
    float angle = 0.0f;
    for (int p = 0; p < track.numpaths; ++p) {
        if (p == track.mainroute)
            continue;
        const TrackShape::SectionIdx &path = track.path[p];
        for (int k = 0; k < path.n && k < TrackShape::MaxSectionIdxCount; ++k) {
            auto section = tdb->tsection->sekcja.find(int(path.sect[k]));
            if (section != tdb->tsection->sekcja.end() && section->second != nullptr && section->second->type == 1) {
                angle = section->second->angle;
                break;
            }
        }
    }
    return angle >= 0.0f;
}
}

TrackNetwork::TrackNetwork(TDB *tdb, const TrackGeometry &geometry, const SigCfg *config, bool openRailsConfig) {
    if (tdb == nullptr)
        return;
    // Signal types.
    QHash<QString, int> kindByName;
    if (config != nullptr)
        for (auto it = config->signalType.constBegin(); it != config->signalType.constEnd(); ++it) {
            if (it.value() == nullptr)
                continue;
            kindByName.insert(it.key().toLower(), int(types.size()));
            types.push_back(kindOf(*it.value(), config, openRailsConfig));
        }

    // The nodes by id: everything numbered here (sections, heads, posts,
    // crossings) the same wherever the network is made, whatever order the
    // database's hash keeps them in (a client's and its server's differ).
    std::vector<std::pair<int, const TRnode *>> byId;
    byId.reserve(tdb->trackNodes.size());
    for (const auto &entry : tdb->trackNodes)
        byId.emplace_back(entry.first, entry.second);
    std::sort(byId.begin(), byId.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    const int maxNode = byId.empty() ? 0 : std::max(0, byId.back().first);
    nodes.resize(size_t(maxNode) + 1);
    headsOnNode.resize(nodes.size());
    postsOnNode.resize(nodes.size());
    milepostsOnNode.resize(nodes.size());
    crossingsOnNode.resize(nodes.size());
    levelCrossingsOnNode.resize(nodes.size());
    junctions.assign(nodes.size(), -1);

    // Items on vector nodes: heads, speed posts, crossings.
    std::unordered_map<int, int> crossingOfItem;
    for (const auto &entry : byId) {
        const int id = entry.first;
        const TRnode *n = entry.second;
        if (n == nullptr || n->typ != 1 || id <= 0)
            continue;
        nodes[size_t(id)].length = geometry.length(id);
        for (int i = 0; i < n->iTri; ++i) {
            auto found = tdb->trackItems.find(n->trItemRef[i]);
            if (found == tdb->trackItems.end() || found->second == nullptr)
                continue;
            TRitem *item = found->second;
            const float distance = item->getTrackPosition();
            if (item->type == "signalitem") {
                SignalHead head;
                head.item = int(item->trItemId);
                head.node = id;
                head.distance = distance;
                head.forward = item->trSignalType2 == 0;
                head.flags = item->trSignalType1;
                head.kind = kindByName.value(item->trSignalType4.toLower(), -1);
                if (head.kind < 0)
                    warnings << QString("signal item %1: no signal type %2 in sigcfg.dat").arg(head.item).arg(item->trSignalType4);
                if (item->trSignalDirs > 0 && item->trSignalDir != nullptr) {
                    head.junction = item->trSignalDir[0];
                    head.junctionPin = 1 + std::clamp(item->trSignalDir[2], 0, 1);
                }
                headsOnNode[size_t(id)].push_back({distance, int(signalHeads.size())});
                headItems.push_back({head.item, int(signalHeads.size())});
                signalHeads.push_back(head);
            } else if (item->type == "speedpostitem" && item->speedpostTrItemData != nullptr
                       && item->getSpeedpostType() == TRitem::MILEPOST) {
                // A milepost (task explore 07): its value the item's number
                // before its angle, whole unless it shows a decimal point
                // (flag bit 9),
                // as Open Rails reads it (SpeedPostItem.SpeedInd).
                Milepost post;
                post.item = int(item->trItemId);
                post.node = id;
                post.distance = distance;
                const float value = item->getSpeedpostNumber();
                post.value = ((int(item->speedpostTrItemData[0]) >> 9) & 1) ? value : std::trunc(value);
                milepostsOnNode[size_t(id)].push_back({distance, int(milepostItems.size())});
                milepostItems.push_back(post);
            } else if (item->type == "speedpostitem" && item->speedpostTrItemData != nullptr) {
                // As Open Rails reads it (TrackSpeedPosts, shared with the
                // superelevation): warning posts come before their limits
                // the way they face on the stock routes. Without the
                // track's pose there it faces the node's way.
                TrackPose pose;
                const bool posed = geometry.pose(id, distance, pose);
                TrackSpeedPosts::Post read;
                if (!TrackSpeedPosts::read(*item, posed ? pose.yaw : 0.0f, read))
                    continue;
                SpeedPost post;
                post.item = int(item->trItemId);
                post.node = id;
                post.distance = distance;
                post.kind = read.kind == TrackSpeedPosts::Post::Resume ? SpeedPost::Resume
                          : read.kind == TrackSpeedPosts::Post::Warning ? SpeedPost::Warning : SpeedPost::Limit;
                post.passenger = read.passenger;
                post.freight = read.freight;
                post.speed = read.speed;
                post.forward = posed ? read.forward : true;
                postsOnNode[size_t(id)].push_back({distance, int(posts.size())});
                posts.push_back(post);
            } else if (item->type == "crossoveritem" && item->crossoverTrItemData != nullptr) {
                // One crossing for the pair of items, a point on each track.
                const int other = item->crossoverTrItemData[0];
                int crossing = -1;
                auto known = crossingOfItem.find(other);
                if (known != crossingOfItem.end()) {
                    crossing = known->second;
                } else {
                    TrackSection section;
                    section.kind = TrackSection::Crossing;
                    crossing = int(all.size());
                    all.push_back(section);
                }
                crossingOfItem[int(item->trItemId)] = crossing;
                crossingsOnNode[size_t(id)].push_back({distance, crossing});
            } else if (item->type == "levelcritem") {
                // A level crossing's track item (task traffic 01).
                LevelCrossing crossing;
                crossing.item = int(item->trItemId);
                crossing.node = id;
                crossing.distance = distance;
                levelCrossingsOnNode[size_t(id)].push_back({distance, int(crossingItems.size())});
                levelCrossingItems.push_back({crossing.item, int(crossingItems.size())});
                crossingItems.push_back(crossing);
            }
        }
    }
    auto byDistance = [](const OnNode &a, const OnNode &b) {
        return a.distance < b.distance || (a.distance == b.distance && a.index < b.index);
    };
    for (size_t i = 0; i < nodes.size(); ++i) {
        std::sort(headsOnNode[i].begin(), headsOnNode[i].end(), byDistance);
        std::sort(postsOnNode[i].begin(), postsOnNode[i].end(), byDistance);
        std::sort(milepostsOnNode[i].begin(), milepostsOnNode[i].end(), byDistance);
        std::sort(crossingsOnNode[i].begin(), crossingsOnNode[i].end(), byDistance);
        std::sort(levelCrossingsOnNode[i].begin(), levelCrossingsOnNode[i].end(), byDistance);
    }
    std::sort(headItems.begin(), headItems.end());
    std::sort(levelCrossingItems.begin(), levelCrossingItems.end());

    // Track sections: each vector node cut at its NORMAL heads.
    for (size_t id = 0; id < nodes.size(); ++id) {
        Node &node = nodes[id];
        if (node.length <= 0.0f)
            continue;
        std::vector<float> cuts;
        for (const OnNode &on : headsOnNode[id]) {
            const SignalHead &head = signalHeads[size_t(on.index)];
            if (head.kind >= 0 && types[size_t(head.kind)].function == SignalFunction::Normal
                    && on.distance > Same && on.distance < node.length - Same
                    && (cuts.empty() || on.distance - cuts.back() > Same))
                cuts.push_back(on.distance);
        }
        node.first = int(all.size());
        float from = 0.0f;
        for (size_t c = 0; c <= cuts.size(); ++c) {
            TrackSection section;
            section.node = int(id);
            section.from = from;
            section.to = c < cuts.size() ? cuts[c] : node.length;
            all.push_back(section);
            from = section.to;
        }
        node.count = int(all.size()) - node.first;
        for (int s = 0; s < node.count; ++s) {
            TrackSection &section = all[size_t(node.first + s)];
            section.link[0] = s > 0 ? node.first + s - 1 : -1;
            section.link[1] = s + 1 < node.count ? node.first + s + 1 : -1;
        }
    }

    // Junctions: a section each, linked to the track sections at its pins.
    for (const auto &entry : byId) {
        const int id = entry.first;
        const TRnode *n = entry.second;
        if (n == nullptr || n->typ != 2 || id <= 0 || size_t(id) >= nodes.size())
            continue;
        TrackSection section;
        section.kind = TrackSection::Junction;
        section.node = id;
        section.mainPin = std::max(1, PathTrack::junctionMainPin(tdb, n));
        section.divergesRight = DivergesRight(tdb, n);
        junctions[size_t(id)] = int(all.size());
        all.push_back(section);
    }
    for (const auto &entry : byId) {
        const int id = entry.first;
        const TRnode *n = entry.second;
        if (n == nullptr || n->typ != 1 || id <= 0)
            continue;
        Node &node = nodes[size_t(id)];
        if (node.count == 0)
            continue;
        for (int end = 0; end < 2; ++end) {
            const int at = n->pins[end].link;
            auto other = tdb->trackNodes.find(at);
            if (at <= 0 || size_t(at) >= nodes.size() || other == tdb->trackNodes.end() || other->second == nullptr
                    || other->second->typ != 2)
                continue;
            const int pin = PathTrack::junctionPin(other->second, id, end);
            const int junction = junctions[size_t(at)];
            if (pin < 0 || pin > 2 || junction < 0)
                continue;
            node.end[end] = junction;
            node.pin[end] = pin;
            const int track = end == 0 ? node.first : node.first + node.count - 1;
            all[size_t(track)].link[end] = junction;
            all[size_t(junction)].link[pin] = track;
        }
    }

    // Signals: heads at one place facing one way.
    std::vector<int> order(signalHeads.size());
    for (size_t i = 0; i < order.size(); ++i)
        order[i] = int(i);
    std::sort(order.begin(), order.end(), [this](int a, int b) {
        const SignalHead &x = signalHeads[size_t(a)], &y = signalHeads[size_t(b)];
        if (x.node != y.node) return x.node < y.node;
        if (x.forward != y.forward) return x.forward < y.forward;
        if (x.distance != y.distance) return x.distance < y.distance;
        return a < b;
    });
    for (int index : order) {
        SignalHead &head = signalHeads[size_t(index)];
        SignalGroup *last = groups.empty() ? nullptr : &groups.back();
        if (last == nullptr || last->node != head.node || last->forward != head.forward
                || std::fabs(head.distance - last->distance) > OneSignal) {
            SignalGroup group;
            group.node = head.node;
            group.distance = head.distance;
            group.forward = head.forward;
            groups.push_back(group);
            last = &groups.back();
        }
        head.signal = int(groups.size()) - 1;
        last->heads.push_back(index);
        last->normal = last->normal
                || (head.kind >= 0 && types[size_t(head.kind)].function == SignalFunction::Normal);
    }
    findFixedRoutes();
    readScripts(config);
}

void TrackNetwork::findFixedRoutes() {
    fixedRoutes.assign(groups.size(), {});
    fixedOf.assign(all.size(), {});
    for (size_t g = 0; g < groups.size(); ++g) {
        const SignalGroup &group = groups[g];
        if (!group.normal)
            continue;
        std::vector<std::pair<int, bool>> route;
        int node = group.node;
        float from = group.distance;
        bool forward = group.forward;
        bool fixed = false;
        for (int hops = 0; hops < 256; ++hops) {
            if (node <= 0 || size_t(node) >= nodes.size() || nodes[size_t(node)].length < 0.0f)
                break;
            // The next NORMAL signal facing this way on the node.
            bool found = false;
            float stop = forward ? nodes[size_t(node)].length + 1.0f : -1.0f;
            const std::vector<OnNode> &on = headsOnNode[size_t(node)];
            for (size_t i = 0; i < on.size() && !found; ++i) {
                const OnNode &o = forward ? on[i] : on[on.size() - 1 - i];
                const SignalHead &head = signalHeads[size_t(o.index)];
                if (head.forward == forward && head.signal != int(g) && isNormal(head)
                        && (forward ? o.distance > from + Same : o.distance < from - Same)) {
                    stop = o.distance;
                    found = true;
                }
            }
            // Its sections up to there; none a crossing.
            bool crossing = false;
            const Node &n = nodes[size_t(node)];
            for (int i = 0; i < n.count; ++i) {
                const int k = forward ? n.first + i : n.first + n.count - 1 - i;
                const TrackSection &section = all[size_t(k)];
                const float low = std::min(from, stop), high = std::max(from, stop);
                if (section.to <= low + Same || section.from >= high - Same)
                    continue;
                if (section.kind != TrackSection::Track) {
                    crossing = true;
                    break;
                }
                route.push_back({k, forward});
            }
            if (crossing)
                break;
            if (found) {
                fixed = true;
                break;
            }
            // A track end; a junction: none.
            fixed = n.end[forward ? 1 : 0] < 0;
            break;
        }
        if (!fixed)
            continue;
        for (const auto &[section, way] : route)
            fixedOf[size_t(section)].push_back(int(g));
        fixedRoutes[g] = std::move(route);
    }
}

void TrackNetwork::readScripts(const SigCfg *config) {
    if (config == nullptr || config->scriptFiles.isEmpty())
        return;
    // The files sigcfg.dat lists: beside it, else in the route's folder.
    const QString beside = QFileInfo(config->path).absolutePath();
    const QString route = Game::root + "/ROUTES/" + Game::route;
    QStringList problems;
    QHash<QString, int> byName;
    for (const QString &name : config->scriptFiles) {
        QString path = config->path.isEmpty() ? QString() : fileIn(beside, name);
        if (path.isEmpty())
            path = fileIn(route, name);
        QString text;
        if (path.isEmpty() || !ReadSignalScriptText(path, text)) {
            problems << QString("%1: not found").arg(name);
            continue;
        }
        hasScripts = true;
        for (SignalScript &script : ReadSignalScripts(text, QFileInfo(path).fileName(), &problems,
                                                      config->normalSubtypes)) {
            if (byName.contains(script.name)) {
                problems << QString("%1 line %2: a second script %3, not used").arg(script.file).arg(script.line)
                                .arg(script.name);
                continue;
            }
            byName.insert(script.name, int(scripts.size()));
            scripts.push_back(std::move(script));
        }
    }
    if (!hasScripts) {
        scriptWarnings << problems;
        return;
    }
    // Each type's rule; problems told for the types heads have.
    std::vector<bool> used(types.size(), false);
    for (const SignalHead &head : signalHeads)
        if (head.kind >= 0)
            used[size_t(head.kind)] = true;
    QStringList without;
    for (size_t k = 0; k < types.size(); ++k) {
        SignalKind &kind = types[k];
        const auto found = byName.constFind(kind.scriptName);
        if (found == byName.constEnd()) {
            kind.rule = SignalKind::Rule::Basic;
            if (used[k])
                without << kind.name;
            continue;
        }
        const SignalScript &script = scripts[size_t(found.value())];
        if (script.usable()) {
            kind.rule = SignalKind::Rule::Script;
            kind.script = found.value();
            continue;
        }
        kind.rule = SignalKind::Rule::BuiltIn;
        if (!used[k])
            continue;
        for (const QString &problem : script.problems)
            problems << problem;
        if (!script.openRails.isEmpty())
            problems << QString("%1 line %2: script %3 calls Open Rails' %4, not run yet")
                            .arg(script.file).arg(script.line).arg(script.name, script.openRails.join(", "));
        problems << QString("signal type %1: the built-in aspects instead of its script").arg(kind.name);
    }
    problems.removeDuplicates();
    scriptWarnings << problems;
    if (!without.isEmpty())
        scriptWarnings << QString("signal types without a script, clear or stop as in Open Rails: %1")
                              .arg(without.join(", "));
}

int TrackNetwork::headOfItem(int item) const {
    auto it = std::lower_bound(headItems.begin(), headItems.end(), std::make_pair(item, -1));
    return it != headItems.end() && it->first == item ? it->second : -1;
}

std::pair<int, int> TrackNetwork::nodeSections(int node) const {
    if (node <= 0 || size_t(node) >= nodes.size())
        return {0, 0};
    return {nodes[size_t(node)].first, nodes[size_t(node)].count};
}

int TrackNetwork::sectionAt(int node, float distance, bool forward) const {
    const auto [first, count] = nodeSections(node);
    if (count == 0)
        return -1;
    // On a boundary: the section a train going that way enters.
    if (forward) {
        for (int s = 0; s < count; ++s)
            if (distance < all[size_t(first + s)].to - Same)
                return first + s;
        return first + count - 1;
    }
    for (int s = count - 1; s >= 0; --s)
        if (distance > all[size_t(first + s)].from + Same)
            return first + s;
    return first;
}

int TrackNetwork::levelCrossingOfItem(int item) const {
    auto found = std::lower_bound(levelCrossingItems.begin(), levelCrossingItems.end(), std::make_pair(item, -1));
    return found != levelCrossingItems.end() && found->first == item ? found->second : -1;
}

void TrackNetwork::levelCrossingsOn(int node, float from, float to, std::vector<int> &out) const {
    if (node <= 0 || size_t(node) >= levelCrossingsOnNode.size())
        return;
    const float low = std::min(from, to), high = std::max(from, to);
    for (const OnNode &on : levelCrossingsOnNode[size_t(node)])
        if (on.distance >= low && on.distance <= high)
            out.push_back(on.index);
}

void TrackNetwork::headsOn(int node, float from, float to, std::vector<int> &out) const {
    if (node <= 0 || size_t(node) >= headsOnNode.size())
        return;
    const float low = std::min(from, to), high = std::max(from, to);
    for (const OnNode &on : headsOnNode[size_t(node)])
        if (on.distance >= low && on.distance <= high)
            out.push_back(on.index);
}

int TrackNetwork::firstFacingJunction(int node, bool forward) const {
    for (int hops = 0; hops < 256; ++hops) {
        if (node <= 0 || size_t(node) >= nodes.size() || nodes[size_t(node)].length < 0.0f)
            return -1;
        const int end = forward ? 1 : 0;
        const int junction = nodes[size_t(node)].end[end];
        if (junction < 0)
            return -1;
        const int in = nodes[size_t(node)].pin[end];
        if (in == 0)
            return junction;
        // Trailing: on from its input.
        const int track = all[size_t(junction)].link[0];
        if (track < 0)
            return -1;
        const TrackSection &next = all[size_t(track)];
        node = next.node;
        forward = next.link[0] == junction && track == nodes[size_t(node)].first;
    }
    return -1;
}

int TrackNetwork::junctionSection(int junctionNode) const {
    if (junctionNode <= 0 || size_t(junctionNode) >= junctions.size())
        return -1;
    return junctions[size_t(junctionNode)];
}

int TrackNetwork::endSection(int node, int end) const {
    if (node <= 0 || size_t(node) >= nodes.size() || end < 0 || end > 1)
        return -1;
    return nodes[size_t(node)].end[end];
}

int TrackNetwork::endPin(int node, int end) const {
    if (node <= 0 || size_t(node) >= nodes.size() || end < 0 || end > 1)
        return -1;
    return nodes[size_t(node)].pin[end];
}

Projection TrackNetwork::project(const RouteTrack &route) const {
    Projection projection;
    std::vector<int> seenHeads, seenPosts, seenMileposts;
    const std::vector<RouteInterval> &intervals = route.intervals();
    const RouteInterval *previous = nullptr;
    // The route's first and last intervals on the track: level crossings
    // just beyond its ends count too (a train standing at its path's end or
    // a reversal next to one, as Open Rails looks along the track).
    const RouteInterval *firstOnTrack = nullptr, *lastOnTrack = nullptr;
    for (const RouteInterval &interval : intervals)
        if (interval.node > 0 && size_t(interval.node) < nodes.size()
                && std::fabs(interval.to - interval.from) >= 1e-4f) {
            if (firstOnTrack == nullptr)
                firstOnTrack = &interval;
            lastOnTrack = &interval;
        }
    for (const RouteInterval &interval : intervals) {
        if (interval.node <= 0 || size_t(interval.node) >= nodes.size())
            continue;
        const bool forward = interval.forward();
        const float low = std::min(interval.from, interval.to), high = std::max(interval.from, interval.to);
        auto routeAt = [&](float distance) { return interval.start + std::fabs(double(distance) - interval.from); };
        std::vector<ProjectedSection> here;
        // The junction between the previous interval and this one.
        if (previous != nullptr && previous->node != interval.node) {
            const int exitEnd = previous->forward() ? 1 : 0;
            const int junction = endSection(previous->node, exitEnd);
            if (junction >= 0 && all[size_t(junction)].kind == TrackSection::Junction) {
                ProjectedSection pass;
                pass.section = junction;
                pass.enter = pass.leave = interval.start;
                pass.pinIn = endPin(previous->node, exitEnd);
                pass.pinOut = endPin(interval.node, forward ? 0 : 1);
                here.push_back(pass);
            }
        }
        previous = &interval;
        if (high - low < 1e-4f)
            continue;
        // Its track sections, in the order passed.
        const auto [first, count] = nodeSections(interval.node);
        for (int k = 0; k < count; ++k) {
            const int s = forward ? first + k : first + count - 1 - k;
            const TrackSection &section = all[size_t(s)];
            if (section.to <= low + 1e-4f || section.from >= high - 1e-4f)
                continue;
            const float in = forward ? std::max(section.from, low) : std::min(section.to, high);
            const float out = forward ? std::min(section.to, high) : std::max(section.from, low);
            ProjectedSection pass;
            pass.section = s;
            pass.enter = routeAt(in);
            pass.leave = routeAt(out);
            pass.forward = forward;
            here.push_back(pass);
        }
        // Crossings on it.
        for (const OnNode &on : crossingsOnNode[size_t(interval.node)])
            if (on.distance >= low && on.distance <= high) {
                ProjectedSection pass;
                pass.section = on.index;
                pass.enter = pass.leave = routeAt(on.distance);
                pass.forward = forward;
                here.push_back(pass);
            }
        std::stable_sort(here.begin(), here.end(),
                         [](const ProjectedSection &a, const ProjectedSection &b) { return a.enter < b.enter; });
        for (const ProjectedSection &pass : here) {
            ProjectedSection *last = projection.sections.empty() ? nullptr : &projection.sections.back();
            // The same section going on (an interval cut where nothing is).
            if (last != nullptr && last->section == pass.section && all[size_t(pass.section)].kind == TrackSection::Track)
                last->leave = pass.leave;
            else
                projection.sections.push_back(pass);
        }
        // Heads and speed posts facing the train.
        for (const OnNode &on : headsOnNode[size_t(interval.node)])
            if (signalHeads[size_t(on.index)].forward == forward && on.distance >= low - Same && on.distance <= high + Same
                    && std::find(seenHeads.begin(), seenHeads.end(), on.index) == seenHeads.end()) {
                seenHeads.push_back(on.index);
                projection.heads.push_back({on.index, routeAt(on.distance)});
            }
        for (const OnNode &on : postsOnNode[size_t(interval.node)])
            if (posts[size_t(on.index)].forward == forward && on.distance >= low - Same && on.distance <= high + Same
                    && std::find(seenPosts.begin(), seenPosts.end(), on.index) == seenPosts.end()) {
                seenPosts.push_back(on.index);
                projection.speedPosts.push_back({on.index, routeAt(on.distance)});
            }
        for (const OnNode &on : milepostsOnNode[size_t(interval.node)])
            if (on.distance >= low - Same && on.distance <= high + Same
                    && std::find(seenMileposts.begin(), seenMileposts.end(), on.index) == seenMileposts.end()) {
                seenMileposts.push_back(on.index);
                projection.mileposts.push_back({on.index, routeAt(on.distance)});
            }
        // Level crossings, whichever way the train passes them: once each
        // time the route passes (an interval cut where nothing is gives the
        // same place twice); beyond the route's ends, before its start or
        // past its end along the same node.
        // (An interval starts at `from` and ends at `to`.)
        float crossingLow = low, crossingHigh = high;
        if (&interval == firstOnTrack) {
            if (forward)
                crossingLow -= CrossingBeyond;
            else
                crossingHigh += CrossingBeyond;
        }
        if (&interval == lastOnTrack) {
            if (forward)
                crossingHigh += CrossingBeyond;
            else
                crossingLow -= CrossingBeyond;
        }
        for (const OnNode &on : levelCrossingsOnNode[size_t(interval.node)])
            if (on.distance >= crossingLow - Same && on.distance <= crossingHigh + Same) {
                const double along = forward ? double(on.distance) - interval.from : double(interval.from) - on.distance;
                const double at = interval.start + along;
                const bool again = !projection.levelCrossings.empty() && projection.levelCrossings.back().index == on.index
                        && std::fabs(projection.levelCrossings.back().at - at) < 1.0;
                if (!again)
                    projection.levelCrossings.push_back({on.index, at});
            }
    }
    auto byAt = [](const ProjectedItem &a, const ProjectedItem &b) { return a.at < b.at; };
    std::stable_sort(projection.heads.begin(), projection.heads.end(), byAt);
    std::stable_sort(projection.speedPosts.begin(), projection.speedPosts.end(), byAt);
    std::stable_sort(projection.mileposts.begin(), projection.mileposts.end(), byAt);
    // Each value's exact place: a run of one value has it at its end next
    // to the lower value (a post alone: its own).
    {
        const std::vector<ProjectedItem> &posts = projection.mileposts;
        const auto valueOf = [&](size_t k) { return milepostItems[size_t(posts[k].index)].value; };
        size_t start = 0;
        while (start < posts.size()) {
            size_t end = start;
            while (end + 1 < posts.size() && valueOf(end + 1) == valueOf(start))
                ++end;
            const float value = valueOf(start);
            size_t mark = start;
            if (end != start) {
                if (start > 0 && valueOf(start - 1) < value)
                    mark = start;
                else if (end + 1 < posts.size() && valueOf(end + 1) < value)
                    mark = end;
            }
            projection.milepostMarks.push_back({posts[mark].at, value});
            start = end + 1;
        }
    }
    std::stable_sort(projection.levelCrossings.begin(), projection.levelCrossings.end(), byAt);
    // Stop signals: the facing heads' signals with NORMAL heads, each with
    // the first section of its block.
    for (const ProjectedItem &item : projection.heads) {
        const SignalHead &head = signalHeads[size_t(item.index)];
        if (head.kind < 0 || types[size_t(head.kind)].function != SignalFunction::Normal)
            continue;
        if (!projection.stopSignals.empty() && projection.stopSignals.back().signal == head.signal) {
            ProjectedSignal &signal = projection.stopSignals.back();
            ++signal.normalHeads;
            // It clears as far ahead as its heads' most (Open Rails).
            if (types[size_t(head.kind)].clearAhead > types[size_t(signal.kind)].clearAhead)
                signal.kind = head.kind;
            continue;
        }
        ProjectedSignal signal;
        signal.signal = head.signal;
        signal.at = item.at;
        signal.normalHeads = 1;
        signal.kind = head.kind;
        signal.section = projection.sections.size();
        for (size_t k = 0; k < projection.sections.size(); ++k)
            if (projection.sections[k].enter >= item.at - Same) {
                signal.section = k;
                break;
            }
        projection.stopSignals.push_back(signal);
    }
    return projection;
}

int TrackNetwork::nextStopSignal(int node, float distance, bool forward, const std::vector<int> &switches,
                                 double reach, std::vector<int> *facing, int self) const {
    return nextSignalWhere(node, distance, forward, switches, reach, facing,
                           [this](const SignalHead &head) { return isNormal(head); }, false, self);
}

int TrackNetwork::nextSignalWhere(int node, float distance, bool forward, const std::vector<int> &switches,
                                  double reach, std::vector<int> *facing,
                                  const std::function<bool(const SignalHead &)> &wanted, bool opposite,
                                  int self) const {
    double travelled = 0.0;
    float from = distance;
    for (int hops = 0; hops < 256 && travelled <= reach; ++hops) {
        if (node <= 0 || size_t(node) >= nodes.size() || nodes[size_t(node)].length < 0.0f)
            return -1;
        const std::vector<OnNode> &on = headsOnNode[size_t(node)];
        if (forward) {
            for (const OnNode &o : on)
                if (o.distance > from + Same && signalHeads[size_t(o.index)].forward != opposite
                        && signalHeads[size_t(o.index)].signal != self && wanted(signalHeads[size_t(o.index)]))
                    return signalHeads[size_t(o.index)].signal;
        } else {
            for (auto o = on.rbegin(); o != on.rend(); ++o)
                if (o->distance < from - Same && signalHeads[size_t(o->index)].forward == opposite
                        && signalHeads[size_t(o->index)].signal != self && wanted(signalHeads[size_t(o->index)]))
                    return signalHeads[size_t(o->index)].signal;
        }
        const float length = nodes[size_t(node)].length;
        travelled += forward ? length - std::max(0.0f, from) : std::min(length, from);
        // Through the junction at the node's end, as it is set (a facing
        // junction by its switch, a trailing one to its input).
        const int end = forward ? 1 : 0;
        const int junction = nodes[size_t(node)].end[end];
        if (junction < 0)
            return -1;
        const int in = nodes[size_t(node)].pin[end];
        const TrackSection &j = all[size_t(junction)];
        if (in == 0 && facing != nullptr)
            facing->push_back(junction);
        const int out = in == 0 ? (size_t(junction) < switches.size() && switches[size_t(junction)] > 0
                                       ? switches[size_t(junction)] : j.mainPin)
                                : 0;
        const int track = out >= 0 && out <= 2 ? j.link[out] : -1;
        if (track < 0)
            return -1;
        const TrackSection &next = all[size_t(track)];
        node = next.node;
        forward = next.link[0] == junction && track == nodes[size_t(node)].first;
        from = forward ? -1.0f : nodes[size_t(node)].length + 1.0f;
    }
    return -1;
}

void TrackNetwork::walk(int node, float distance, bool forward, double reach,
                       const std::function<bool(int, float, float, bool)> &visit) const {
    double travelled = 0.0;
    float from = distance;
    for (int hops = 0; hops < 256 && travelled <= reach; ++hops) {
        if (node <= 0 || size_t(node) >= nodes.size() || nodes[size_t(node)].length < 0.0f)
            return;
        const float length = nodes[size_t(node)].length;
        if (visit(node, from, forward ? length : 0.0f, forward))
            return;
        travelled += forward ? length - std::max(0.0f, from) : std::min(length, from);
        // Through the junction at the node's end (as nextSignalWhere).
        const int end = forward ? 1 : 0;
        const int junction = nodes[size_t(node)].end[end];
        if (junction < 0)
            return;
        const int in = nodes[size_t(node)].pin[end];
        const TrackSection &j = all[size_t(junction)];
        const int out = in == 0 ? j.mainPin : 0;
        const int track = out >= 0 && out <= 2 ? j.link[out] : -1;
        if (track < 0)
            return;
        const TrackSection &next = all[size_t(track)];
        node = next.node;
        forward = next.link[0] == junction && track == nodes[size_t(node)].first;
        from = forward ? -1.0f : nodes[size_t(node)].length + 1.0f;
    }
}

float TrackNetwork::speedBehind(int node, float distance, bool forward, bool passenger, double reach) const {
    float found = -1.0f;
    // Walking back: against the train's way; a post faces the train when
    // it faces against the walk.
    walk(node, distance, !forward, reach, [&](int n, float from, float to, bool walking) {
        const std::vector<OnNode> &on = postsOnNode[size_t(n)];
        const auto take = [&](const OnNode &o) {
            const SpeedPost &post = posts[size_t(o.index)];
            if (post.forward == walking || !(passenger ? post.passenger : post.freight))
                return false;
            if (post.kind == SpeedPost::Resume) {
                found = -1.0f;
                return true;
            }
            if (post.kind == SpeedPost::Limit && post.speed > 0.0f) {
                found = post.speed;
                return true;
            }
            return false;
        };
        if (walking) {
            for (const OnNode &o : on)
                if (o.distance > from + Same && o.distance <= to + Same && take(o))
                    return true;
        } else {
            for (auto o = on.rbegin(); o != on.rend(); ++o)
                if (o->distance < from - Same && o->distance >= to - Same && take(*o))
                    return true;
        }
        return false;
    });
    return found;
}

size_t TrackNetwork::memory() const {
    size_t bytes = nodes.capacity() * sizeof(Node) + all.capacity() * sizeof(TrackSection)
            + junctions.capacity() * sizeof(int) + signalHeads.capacity() * sizeof(SignalHead)
            + posts.capacity() * sizeof(SpeedPost) + headItems.capacity() * sizeof(std::pair<int, int>)
            + milepostItems.capacity() * sizeof(Milepost)
            + crossingItems.capacity() * sizeof(LevelCrossing) + levelCrossingItems.capacity() * sizeof(std::pair<int, int>);
    for (const SignalGroup &group : groups)
        bytes += sizeof(SignalGroup) + group.heads.capacity() * sizeof(int);
    for (const SignalKind &kind : types)
        bytes += sizeof(SignalKind) + kind.aspects.capacity() * sizeof(SignalKind::Aspect);
    for (const auto *list : {&headsOnNode, &postsOnNode, &milepostsOnNode, &crossingsOnNode, &levelCrossingsOnNode}) {
        bytes += list->capacity() * sizeof(std::vector<OnNode>);
        for (const std::vector<OnNode> &on : *list)
            bytes += on.capacity() * sizeof(OnNode);
    }
    return bytes;
}

bool MilepostReading(const Projection &way, const TrackNetwork &network, double at, float &value) {
    (void)network;
    const std::vector<ProjectedItem> &posts = way.mileposts;
    const std::vector<std::pair<double, float>> &marks = way.milepostMarks;
    if (posts.empty() || marks.empty() || at < posts.front().at - MilepostBeyond
            || at > posts.back().at + MilepostBeyond)
        return false;
    if (marks.size() == 1) {
        value = marks.front().second;
        return true;
    }
    // The two marks around it, else the nearest two.
    auto after = std::lower_bound(marks.begin(), marks.end(), at,
                                  [](const std::pair<double, float> &m, double d) { return m.first < d; });
    if (after == marks.begin())
        ++after;
    if (after == marks.end())
        --after;
    const auto &a = *(after - 1);
    const auto &b = *after;
    const double span = b.first - a.first;
    value = span > Same ? float(a.second + (b.second - a.second) * (at - a.first) / span) : a.second;
    return true;
}

std::shared_ptr<const SigCfg> SimulationSigCfg(TDB *tdb, bool *openRails) {
    if (openRails != nullptr)
        *openRails = false;
    // The route's OPENRAILS/sigcfg.dat first (by its fixed names: content in
    // another letter case is for the content-case converter).
    const QString orConfig = Game::root + "/ROUTES/" + Game::route + "/OPENRAILS/sigcfg.dat";
    if (RouteFiles::exists(orConfig)) {
        auto config = std::make_shared<const SigCfg>(orConfig);
        if (config->loaded) {
            if (openRails != nullptr)
                *openRails = true;
            return config;
        }
    }
    if (tdb != nullptr && tdb->sigCfg != nullptr)
        return std::shared_ptr<const SigCfg>(tdb->sigCfg, [](const SigCfg *) {});
    return nullptr;
}

}
