// Task explore 07: the track monitor.

#include "TrackMonitorTestSuite.h"
#include "TokenTestSupport.h"
#include "TrackLayoutSupport.h"

#include <explore/ExploreMonitor.h>
#include <explore/ExplorePanel.h>
#include <tsre/Game.h>
#include <tsre/script/ScriptState.h>
#include <tsre/sim/RouteBook.h>
#include <tsre/sim/SimulationCore.h>
#include <tsre/sim/SimulationFrame.h>
#include <tsre/sim/SimulationInput.h>
#include <tsre/sim/TrackAhead.h>
#include <tsre/sim/TrackGeometry.h>
#include <tsre/sim/TrackNetwork.h>
#include <tsre/sim/TrainRoute.h>
#include <tsre/tdb/SigCfg.h>
#include <tsre/trains/PathTrack.h>
#include <tsre/trains/VehicleDefinition.h>
#include <tsre/ui/UiRouteDisplays.h>
#include <tsre/ui/UiRuntime.h>
#include <tsre/ui/UiScreen.h>
#include <tsre/units/Units.h>

#include <RmlUi/Core.h>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QScopedValueRollback>
#include <QStringEncoder>
#include <QTemporaryDir>
#include <cmath>
#include <memory>

namespace {

// Home signals, red or green (as the driving suite's).
const char *HomeSignals = R"(SIMISA@@@@@@@@@@JINX0G0t______

LightTextures ( 1
	LightTex ( "ltex" "SigLight.ace" 0 0 1 1 )
)
LightsTab ( 2
	LightsTabEntry ( "Red Light" colour ( 255 255 40 40 ) )
	LightsTabEntry ( "Green Light" colour ( 255 40 255 40 ) )
)
SignalTypes ( 1
	SignalType ( "Home"
		SignalFnType ( NORMAL )
		SignalLightTex ( "ltex" )
		SignalLights ( 2
			SignalLight ( 0 "Red Light" Position ( 0 0 0 ) Radius ( 0.1 ) )
			SignalLight ( 1 "Green Light" Position ( 0 0.3 0 ) Radius ( 0.1 ) )
		)
		SignalDrawStates ( 2
			SignalDrawState ( 0 "Red" DrawLights ( 1 DrawLight ( 0 ) ) )
			SignalDrawState ( 1 "Green" DrawLights ( 1 DrawLight ( 1 ) ) )
		)
		SignalAspects ( 2
			SignalAspect ( STOP "Red" )
			SignalAspect ( CLEAR_2 "Green" )
		)
		SignalNumClearAhead ( 2 )
	)
)
)";

bool writeUtf16(const QString &path, const QString &text) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    QStringEncoder encoder(QStringEncoder::Utf16LE);
    return file.write("\xff\xfe" + QByteArray(encoder(text))) > 0;
}

bool near(double a, double b, double within = 1.0) {
    return std::fabs(a - b) <= within;
}

// A speed post item of a kind: a warning (km/h), a resume, a milepost.
TRitem *post(TestTrack::Layout &l, int track, int id, float distance, TRitem::SType type, float value,
             bool forward = true) {
    TRitem *item = TRitem::newSpeedPostItem(id, distance, type);
    if (type == TRitem::WARNING)
        item->speedpostTrItemData[1] = value;
    if (type == TRitem::MILEPOST)
        item->speedpostTrItemData[1] = value;
    float place[7];
    l.db.getDrawPositionOnTrNode(place, track, distance);
    item->setSpeedpostRot(place[3] - float(M_PI) / 2.0f + (forward ? float(M_PI) : 0.0f));
    TestTrack::addItem(l, track, item);
    return item;
}

const Sim::AheadItem *find(const Sim::TrackAhead &ahead, Sim::AheadItem::Kind kind, int nth = 0) {
    for (const Sim::AheadItem &item : ahead.items)
        if (item.kind == kind && nth-- == 0)
            return &item;
    return nullptr;
}

int count(const Sim::TrackAhead &ahead, Sim::AheadItem::Kind kind) {
    int n = 0;
    for (const Sim::AheadItem &item : ahead.items)
        n += item.kind == kind ? 1 : 0;
    return n;
}

// RmlUi's renderer, drawing nothing.
class NullRender : public Rml::RenderInterface {
public:
    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex>, Rml::Span<const int>) override {
        return ++next;
    }
    void RenderGeometry(Rml::CompiledGeometryHandle, Rml::Vector2f, Rml::TextureHandle) override {}
    void ReleaseGeometry(Rml::CompiledGeometryHandle) override {}
    Rml::TextureHandle LoadTexture(Rml::Vector2i &size, const Rml::String &) override {
        size = Rml::Vector2i(1, 1);
        return ++next;
    }
    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte>, Rml::Vector2i) override { return ++next; }
    void ReleaseTexture(Rml::TextureHandle) override {}
    void EnableScissorRegion(bool) override {}
    void SetScissorRegion(Rml::Rectanglei) override {}

private:
    uintptr_t next = 0;
};

int elementCount(Rml::ElementDocument *document, const char *selector) {
    Rml::ElementList found;
    document->QuerySelectorAll(found, selector);
    int shown = 0;
    for (Rml::Element *element : found)
        shown += element->IsVisible() ? 1 : 0;
    return shown;
}

} // namespace

int TsreTests::runTrackMonitorSuite(bool verbose) {
    TokenTest::Suite test{"[tests:track-monitor]", verbose};
    QLocale::setDefault(QLocale::c());
    const Units::Choice unitsWere = Units::choice();
    Units::setChoice(Units::Choice::Metric);

    // ---- The core's track ahead on hand-made track. ----
    // Track 10, 6000 m (100 m pieces) from track end 1 to junction 2; its
    // main output track 11 to end 3, its other (left) output track 12,
    // 3000 m, to end 4. Home signals at 5500 m on track 10 and 2500 m on
    // track 12; a 60 km/h post at 900 m facing the train, one facing the
    // other way at 950 m; a 50 km/h warning at 2000 m; a resume at 3000 m; a
    // restricted zone from 2500 to 2700 m; mileposts 11 at 100 m, 12 at 500
    // m and again at 520 m, 13 at 1500 m; a platform from 1600 to 1800 m.
    {
        QTemporaryDir folder;
        writeUtf16(folder.path() + "/sigcfg.dat", HomeSignals);
        const SigCfg signalConfig(folder.path() + "/sigcfg.dat");
        TestTrack::Layout l;
        // The junction's shape: its other path curving left (a negative
        // angle, Open Rails' left switch).
        TSection curve(900020, 1, -0.05f, 500.0f);
        TrackShape leftShape(900021);
        leftShape.numpaths = 2;
        leftShape.mainroute = 0;
        leftShape.path = new TrackShape::SectionIdx[2];
        leftShape.path[0].n = 1;
        leftShape.path[0].sect[0] = TestTrack::SectionId;
        leftShape.path[1].n = 1;
        leftShape.path[1].sect[0] = 900020;
        l.sections.sekcja[900020] = &curve;
        l.sections.shape[900021] = &leftShape;
        struct Unhook {
            TestTrack::Layout &l;
            ~Unhook() {
                l.sections.sekcja.erase(900020);
                l.sections.shape.erase(900021);
            }
        } unhook{l};
        l.end(1, 10);
        l.track(10, 1, 2, 60, true);
        l.junction(2, 10, 11, 12);
        l.db.trackNodes[2]->junction.shapeIndex = 900021;
        l.track(11, 2, 3, 10);
        l.end(3, 11);
        l.track(12, 2, 4, 30, true);
        l.end(4, 12);
        TestTrack::signalHead(l, 10, 801, 5500.0f, true, "Home");
        TestTrack::signalHead(l, 12, 802, 2500.0f, true, "Home");
        TestTrack::speedLimit(l, 10, 810, 900.0f, true, 60.0f);
        TestTrack::speedLimit(l, 10, 811, 950.0f, false, 40.0f);
        post(l, 10, 812, 2000.0f, TRitem::WARNING, 50.0f);
        post(l, 10, 813, 3000.0f, TRitem::RESUME, 0.0f);
        post(l, 10, 820, 100.0f, TRitem::MILEPOST, 11.0f);
        post(l, 10, 821, 500.0f, TRitem::MILEPOST, 12.0f);
        post(l, 10, 822, 520.0f, TRitem::MILEPOST, 12.0f, false);
        post(l, 10, 823, 1500.0f, TRitem::MILEPOST, 13.0f);
        TestTrack::platform(l, 10, 830, 1600.0f, 1800.0f, "Halt");
        TDB *db = &l.db;
        QScopedValueRollback<TDB *> restoreTrack(Game::trackDB, db);
        const auto geometry = std::make_shared<const Sim::TrackGeometry>(db);
        const PathTrack::Result path = PathTrack::endAt(db, PathTrack::startAt(db, {10, 100.0f}).nodes, {12, 2900.0f});
        const Sim::TrainRoute route = Sim::BuildRoute(db, path.nodes, PathTrack::legs(db, path.nodes), 41.0);
        const int t0 = 8 * 3600;
        auto made = std::make_shared<Sim::SimulationInput>();
        made->startTime = t0;
        made->geometry = geometry;
        made->network = std::make_shared<const Sim::TrackNetwork>(db, *geometry, &signalConfig, false);
        made->routeSpeedLimit = 30.0f;
        made->restrictedSpeed = 25.0f / 3.6f;
        Sim::SimulationInput::Zone zone;
        zone.node[0] = zone.node[1] = 10;
        zone.distance[0] = 2500.0f;
        zone.distance[1] = 2700.0f;
        made->zones.push_back(zone);
        Sim::TrainPlan plan;
        plan.vehicles = {Sim::Vehicle{20.0f, false, 4}, Sim::Vehicle{20.0f, false, 1}};
        plan.length = 40.0f;
        plan.maxSpeed = 30.0f;
        plan.passenger = true;
        Sim::SetRates(plan);
        plan.startTime = t0;
        plan.route = route;
        plan.startFront = route.pathStart + 50.0;
        plan.player = true;
        for (const Sim::RouteTrack &part : route.parts) {
            Sim::Projection way;
            std::vector<Sim::SpeedLimit> limits;
            Sim::FinishPart(*made, plan, part, way, limits);
            plan.projection.push_back(way);
            plan.limits.push_back(limits);
        }
        double platformStart = 0.0, platformEnd = 0.0;
        route.parts[0].find(10, 1600.0f, platformStart);
        route.parts[0].find(10, 1800.0f, platformEnd);
        Sim::StopPlan stop;
        stop.part = 0;
        stop.platformStart = platformStart;
        stop.platformEnd = platformEnd;
        stop.front = (platformStart + platformEnd) / 2.0;
        stop.platformItem = 830;
        stop.platform = "Halt";
        plan.stops.push_back(stop);
        made->trains.push_back(plan);
        Sim::SimulationCore core(made);
        core.step(1.0);
        Sim::TrackAhead ahead;
        const bool got = core.trackAhead(0, ahead);
        const double front = core.trains()[0].front;
        // The front's place on track 10 (the route runs its way from 100 m).
        const double onNode = front - route.pathStart + 100.0;
        test.check(got && !ahead.items.empty(), QString("a running train has its track ahead: %1 items, front at %2 m")
                                                       .arg(ahead.items.size()).arg(onNode, 0, 'f', 1));
        bool sorted = true;
        for (size_t k = 1; k < ahead.items.size(); ++k)
            sorted = sorted && ahead.items[k - 1].distance <= ahead.items[k].distance;
        test.check(sorted, "its items by distance");
        if (verbose)
            for (const Sim::AheadItem &item : ahead.items)
                qInfo().noquote() << "   " << int(item.kind) << item.distance << item.speed
                                  << Sim::MonitorAspectName(item.aspect) << item.text << item.length << item.right;
        const Sim::AheadItem *first = find(ahead, Sim::AheadItem::Signal, 0);
        const Sim::AheadItem *far = find(ahead, Sim::AheadItem::Signal, 1);
        test.check(first != nullptr && near(first->distance, 5500.0 - onNode) && first->item == 801
                           && (first->aspect == Sim::MonitorAspect::Clear2 || first->aspect == Sim::MonitorAspect::Stop),
                   QString("the home signal at 5500 m, %1 m ahead, its aspect %2")
                           .arg(first ? first->distance : -1.0).arg(first ? Sim::MonitorAspectName(first->aspect) : ""));
        // Past a signal at STOP nothing of signals (Open Rails' list ends
        // there); else the first beyond the reach.
        const bool stopped = first != nullptr && first->aspect == Sim::MonitorAspect::Stop;
        test.check(stopped ? far == nullptr
                           : far != nullptr && near(far->distance, 6000.0 + 2500.0 - onNode, 2.0) && far->distance > Sim::AheadReach,
                   stopped ? QString("past the signal at STOP no other signal")
                           : QString("the first signal beyond the reach (7000 m): track 12's, %1 m ahead")
                                     .arg(far ? far->distance : -1.0));
        const Sim::AheadItem *limit = find(ahead, Sim::AheadItem::SpeedPost, 0);
        test.check(limit != nullptr && near(limit->distance, 900.0 - onNode) && near(limit->speed * 3.6, 60.0, 0.1)
                           && limit->speedKind == Sim::AheadItem::Standard,
                   "the 60 km/h post at 900 m; the one facing the other way left out");
        const Sim::AheadItem *warning = find(ahead, Sim::AheadItem::SpeedPost, 1);
        test.check(warning != nullptr && near(warning->distance, 2000.0 - onNode)
                           && warning->speedKind == Sim::AheadItem::Warning && near(warning->speed * 3.6, 50.0, 0.1),
                   "the 50 km/h warning post at 2000 m");
        const Sim::AheadItem *zoneStart = find(ahead, Sim::AheadItem::SpeedPost, 2);
        const Sim::AheadItem *zoneEnd = find(ahead, Sim::AheadItem::SpeedPost, 3);
        test.check(zoneStart != nullptr && zoneStart->speedKind == Sim::AheadItem::ZoneStart
                           && near(zoneStart->distance, 2500.0 - onNode) && near(zoneStart->speed * 3.6, 25.0, 0.1)
                           && zoneEnd != nullptr && zoneEnd->speedKind == Sim::AheadItem::ZoneEnd
                           && near(zoneEnd->distance, 2700.0 - onNode),
                   "the restricted zone's start (25 km/h) and end");
        const Sim::AheadItem *resume = find(ahead, Sim::AheadItem::SpeedPost, 4);
        test.check(resume != nullptr && near(resume->distance, 3000.0 - onNode) && near(resume->speed, 30.0, 0.01),
                   "the resume post at 3000 m gives the route's limit");
        const Sim::AheadItem *mile12 = find(ahead, Sim::AheadItem::Milepost, 0);
        const Sim::AheadItem *mile13 = find(ahead, Sim::AheadItem::Milepost, 1);
        test.check(count(ahead, Sim::AheadItem::Milepost) == 2 && mile12 != nullptr && mile12->text == "12"
                           && near(mile12->distance, 500.0 - onNode) && mile13 != nullptr && mile13->text == "13",
                   "mileposts 12 and 13; the second 12, 20 m on, left out (Open Rails)");
        test.check(mile12 != nullptr && mile12->exact && mile13 != nullptr && mile13->exact,
                   "posts of values rising one by one: each exact");
        test.check(ahead.hasMilepost && near(ahead.milepost, 11.0 + (onNode - 100.0) / 400.0, 0.01),
                   QString("the milepost reading at the front: %1").arg(ahead.milepost));
        const Sim::AheadItem *station = find(ahead, Sim::AheadItem::Station);
        test.check(station != nullptr && near(station->distance, 1800.0 - onNode) && near(station->length, 200.0),
                   "the next stop's platform: its far end and its length");
        const Sim::AheadItem *junction = find(ahead, Sim::AheadItem::Switch);
        test.check(count(ahead, Sim::AheadItem::Switch) == 1 && junction != nullptr
                           && near(junction->distance, 6000.0 - onNode) && !junction->right,
                   "the facing switch at 6000 m, taken to its other route, on the left");
        test.check(count(ahead, Sim::AheadItem::Reversal) == 0, "no reversal on a path of one part");
        test.check(near(ahead.allowed, 30.0, 0.01) && ahead.metricRoute && ahead.rearFree,
                   "the speed allowed (the route's limit before the first post), metric, track behind");
        test.check(ahead.signalMode || ahead.why != Sim::AuthorityEnd::None,
                   QString("its authority: %1").arg(ahead.signalMode ? QString("Auto Signal")
                                                                     : QString(Sim::AuthorityEndName(ahead.why))));
        Sim::TrackAhead again;
        core.trackAhead(0, again);
        test.check(again == ahead && !(again != ahead), "the same twice: equal (frames share it while the same)");
        // The displays' train data carries a driven train's track ahead.
        Sim::SimulationFrame frame;
        frame.trains.resize(1);
        frame.trains[0].state = core.trains()[0];
        frame.driven = {0};
        auto driven = std::make_shared<Sim::DrivenFrame>();
        driven->train = 0;
        driven->ahead = std::make_shared<const Sim::TrackAhead>(ahead);
        frame.drivenValues.push_back(driven);
        const Ui::DisplayDocument::Data shown = Ui::RouteDisplays::trainData(0, *db, made.get(), &frame, t0 + 1.0);
        Sim::SimulationFrame plain;
        plain.trains.resize(1);
        plain.trains[0].state = core.trains()[0];
        const Ui::DisplayDocument::Data other = Ui::RouteDisplays::trainData(0, *db, made.get(), &plain, t0 + 1.0);
        test.check(shown.train.ahead != nullptr && shown.train.ahead->items.size() == ahead.items.size()
                           && other.train.ahead == nullptr,
                   "a driven train's displays get its track ahead (train.ahead); another's none");
    }

    // ---- Hectometre posts carrying their km (CMK's). ----
    // Track 10, 3000 m from end 1 to end 2; mileposts 15 at 400, 500, 600
    // and 610 (the other side), 14 at 700 and 800: the values fall along
    // the path (100 m to 2900 m), so 15 is exact at the run's end next to
    // 14 (the post at 610, left out as the pair of 600's), 14 at its run's
    // first (nothing lower after it).
    {
        QTemporaryDir folder;
        writeUtf16(folder.path() + "/sigcfg.dat", HomeSignals);
        const SigCfg signalConfig(folder.path() + "/sigcfg.dat");
        TestTrack::Layout l;
        l.end(1, 10);
        l.track(10, 1, 2, 30, true);
        l.end(2, 10);
        post(l, 10, 760, 400.0f, TRitem::MILEPOST, 15.0f);
        post(l, 10, 761, 500.0f, TRitem::MILEPOST, 15.0f);
        post(l, 10, 762, 600.0f, TRitem::MILEPOST, 15.0f);
        post(l, 10, 763, 610.0f, TRitem::MILEPOST, 15.0f, false);
        post(l, 10, 764, 700.0f, TRitem::MILEPOST, 14.0f);
        post(l, 10, 765, 800.0f, TRitem::MILEPOST, 14.0f);
        TDB *db = &l.db;
        QScopedValueRollback<TDB *> restoreTrack(Game::trackDB, db);
        const auto geometry = std::make_shared<const Sim::TrackGeometry>(db);
        const PathTrack::Result path = PathTrack::endAt(db, PathTrack::startAt(db, {10, 100.0f}).nodes, {10, 2900.0f});
        const Sim::TrainRoute route = Sim::BuildRoute(db, path.nodes, PathTrack::legs(db, path.nodes), 41.0);
        auto made = std::make_shared<Sim::SimulationInput>();
        made->startTime = 8 * 3600;
        made->geometry = geometry;
        made->network = std::make_shared<const Sim::TrackNetwork>(db, *geometry, &signalConfig, false);
        made->routeSpeedLimit = 30.0f;
        Sim::TrainPlan plan;
        plan.vehicles = {Sim::Vehicle{20.0f, false, 4}};
        plan.length = 20.0f;
        plan.maxSpeed = 30.0f;
        Sim::SetRates(plan);
        plan.startTime = made->startTime;
        plan.route = route;
        plan.startFront = route.pathStart;
        plan.player = true;
        for (const Sim::RouteTrack &part : route.parts) {
            Sim::Projection way;
            std::vector<Sim::SpeedLimit> limits;
            Sim::FinishPart(*made, plan, part, way, limits);
            plan.projection.push_back(way);
            plan.limits.push_back(limits);
        }
        made->trains.push_back(plan);
        Sim::SimulationCore core(made);
        core.step(1.0);
        Sim::TrackAhead ahead;
        core.trackAhead(0, ahead);
        const double onNode = core.trains()[0].front - route.pathStart + 100.0;
        QStringList posts;
        for (const Sim::AheadItem &item : ahead.items)
            if (item.kind == Sim::AheadItem::Milepost)
                posts << QString("%1@%2%3").arg(item.text).arg(item.distance + onNode, 0, 'f', 0).arg(item.exact ? "!" : "");
        test.check(posts.join(" ") == "15@400 15@500 15@600! 14@700! 14@800",
                   "hectometre posts: exact where the value is whole (600 for its pair at 610), the others not: "
                           + posts.join(" "));
        const Explore::MonitorLayout shown = Explore::MonitorLayout::make(ahead, false, false);
        QStringList labels;
        for (const Explore::MonitorLayout::Mark &m : shown.mileposts)
            labels << m.text;
        test.check(labels.join(" ") == "15 14", "the monitor labels the exact posts only: " + labels.join(" "));
    }

    // ---- The limit where a train starts (the speed post behind it). ----
    // Track 20 (1000 m) from track end 1 to junction 3's main output, its
    // other output track 22 (1000 m) to end 5, its input track 10 (3000 m)
    // to end 4. A 60 km/h post at 300 m on track 20 facing trains toward
    // the junction, a 30 km/h one on track 22, a 40 km/h one facing the
    // other way at 200 m on track 10. A train put on track 10 with its
    // front at 540 m (its route's lead-in 41 m behind its path's start at
    // 500 m), Open Rails' rule: the first post behind it, through the
    // junction by its main route.
    {
        QTemporaryDir folder;
        writeUtf16(folder.path() + "/sigcfg.dat", HomeSignals);
        const SigCfg signalConfig(folder.path() + "/sigcfg.dat");
        // resume: a resume post at 600 m on track 20 (nearer than the 60);
        // zone: a restricted zone from 800 m on track 20 to 1000 m on track
        // 10; higher: a 100 km/h post at 520 m on track 10, the front past
        // it; front: where the front starts on track 10.
        const auto startAt = [&](bool resume, bool zone, bool higher, double front) {
            TestTrack::Layout l;
            l.end(1, 20);
            l.track(20, 1, 3, 10, true);
            l.junction(3, 10, 20, 22);
            l.track(22, 3, 5, 10, true);
            l.end(5, 22);
            l.track(10, 3, 4, 30, true);
            l.end(4, 10);
            TestTrack::speedLimit(l, 20, 901, 300.0f, true, 60.0f);
            TestTrack::speedLimit(l, 22, 902, 300.0f, true, 30.0f);
            TestTrack::speedLimit(l, 10, 903, 200.0f, false, 40.0f);
            if (resume)
                post(l, 20, 904, 600.0f, TRitem::RESUME, 0.0f);
            if (higher)
                TestTrack::speedLimit(l, 10, 905, 520.0f, true, 100.0f);
            TDB *db = &l.db;
            QScopedValueRollback<TDB *> restoreTrack(Game::trackDB, db);
            const auto geometry = std::make_shared<const Sim::TrackGeometry>(db);
            const PathTrack::Result path = PathTrack::endAt(db, PathTrack::startAt(db, {10, 500.0f}).nodes, {10, 2900.0f});
            const Sim::TrainRoute route = Sim::BuildRoute(db, path.nodes, PathTrack::legs(db, path.nodes), 41.0);
            auto made = std::make_shared<Sim::SimulationInput>();
            made->startTime = 8 * 3600;
            made->geometry = geometry;
            made->network = std::make_shared<const Sim::TrackNetwork>(db, *geometry, &signalConfig, false);
            made->routeSpeedLimit = 30.0f;
            made->restrictedSpeed = 25.0f / 3.6f;
            if (zone) {
                Sim::SimulationInput::Zone z;
                z.node[0] = 20;
                z.distance[0] = 800.0f;
                z.node[1] = 10;
                z.distance[1] = 1000.0f;
                made->zones.push_back(z);
            }
            Sim::TrainPlan plan;
            plan.vehicles = {Sim::Vehicle{20.0f, false, 4}, Sim::Vehicle{20.0f, false, 1}};
            plan.length = 40.0f;
            plan.maxSpeed = 30.0f;
            plan.passenger = true;
            Sim::SetRates(plan);
            plan.startTime = made->startTime;
            plan.route = route;
            plan.startFront = route.pathStart + (front - 500.0);
            for (const Sim::RouteTrack &part : route.parts) {
                Sim::Projection way;
                std::vector<Sim::SpeedLimit> limits;
                Sim::FinishPart(*made, plan, part, way, limits);
                plan.projection.push_back(way);
                plan.limits.push_back(limits);
            }
            made->trains.push_back(plan);
            Sim::SimulationCore core(made);
            core.step(0.1);
            Sim::TrackAhead ahead;
            core.trackAhead(0, ahead);
            return double(ahead.allowed);
        };
        const double kmh = 3.6;
        const double plain = startAt(false, false, false, 540.0);
        test.check(near(plain * kmh, 60.0, 0.1),
                   QString("put on the track past a 60 km/h post (behind it, through a trailing junction's main route): "
                           "%1 km/h from the start, not the route's 108")
                           .arg(plain * kmh, 0, 'f', 1));
        const double resumed = startAt(true, false, false, 540.0);
        test.check(near(resumed * kmh, 108.0, 0.1),
                   QString("a resume post nearer behind it: the route's limit, %1 km/h").arg(resumed * kmh, 0, 'f', 1));
        const double zoned = startAt(false, true, false, 540.0);
        test.check(near(zoned * kmh, 25.0, 0.1),
                   QString("put on the track in a restricted zone begun behind it: %1 km/h").arg(zoned * kmh, 0, 'f', 1));
        const double beside = startAt(false, false, true, 540.0);
        const double past = startAt(false, false, true, 600.0);
        test.check(near(beside * kmh, 60.0, 0.1) && near(past * kmh, 100.0, 0.1),
                   QString("a higher post beside the train applies once its rear has passed it: %1, then %2 km/h")
                           .arg(beside * kmh, 0, 'f', 1).arg(past * kmh, 0, 'f', 1));
    }

    // ---- The driver's timetable (task explore 09): the route book. ----
    // Track 10 (3000 m) from end 1 to junction 2, its main output track 11
    // (3000 m) to end 3, its other output track 12 to end 4. Home signals at
    // 2400 m on track 10 and 200, 1000 and 2000 m on track 11. Platforms:
    // Alpha at 2600-2800 on track 10 (a junction between its signals: a
    // station), Beta at 1500-1650 on track 11 (none: a stop), Delta Post
    // 1.5 m at 1000 on track 10 (a marker platform); sidings: podg Gamma
    // 2 m at 2500 on track 11 (a marker, TSRE's own length), Real siding
    // 20 m at 2700 (no row). Posts: 80 km/h at 500 on track 10, 60 at 1200
    // on track 11; mileposts 10, 11, 12 at 0, 1000, 2000 on track 11. The
    // path from 100 m on track 10 to 2900 on track 11; a stop at Alpha,
    // leaving at 08:00, where its timetable cuts off its two wagons at the
    // rear (`$detach /units=-2`). The train: two SM42 (15 m, 72 t), two
    // wagons (20 m, 30 t).
    {
        QTemporaryDir folder;
        writeUtf16(folder.path() + "/sigcfg.dat", HomeSignals);
        const SigCfg signalConfig(folder.path() + "/sigcfg.dat");
        TestTrack::Layout l;
        l.end(1, 10);
        l.track(10, 1, 2, 30, true);
        l.junction(2, 10, 11, 12);
        l.track(11, 2, 3, 30, true);
        l.end(3, 11);
        l.track(12, 2, 4, 5, true);
        l.end(4, 12);
        TestTrack::signalHead(l, 10, 701, 2400.0f, true, "Home");
        TestTrack::signalHead(l, 11, 702, 200.0f, true, "Home");
        TestTrack::signalHead(l, 11, 703, 1000.0f, true, "Home");
        TestTrack::signalHead(l, 11, 704, 2000.0f, true, "Home");
        TestTrack::platform(l, 10, 710, 2600.0f, 2800.0f, "Alpha");
        TestTrack::platform(l, 11, 712, 1500.0f, 1650.0f, "Beta");
        TestTrack::platform(l, 10, 714, 1000.0f, 1001.5f, "Delta Post");
        const auto siding = [&](int track, int id, float from, float to, const QString &name) {
            TRitem *a = TRitem::newSidingItem(id, from);
            TRitem *b = TRitem::newSidingItem(id + 1, to);
            a->platformTrItemData[1] = unsigned(id + 1);
            b->platformTrItemData[1] = unsigned(id);
            a->platformName = b->platformName = name;
            TestTrack::addItem(l, track, a);
            TestTrack::addItem(l, track, b);
        };
        siding(11, 720, 2500.0f, 2502.0f, "podg Gamma");
        siding(11, 722, 2700.0f, 2720.0f, "Real siding");
        TestTrack::speedLimit(l, 10, 730, 500.0f, true, 80.0f);
        TestTrack::speedLimit(l, 11, 731, 1200.0f, true, 60.0f);
        post(l, 11, 740, 0.0f, TRitem::MILEPOST, 10.0f);
        post(l, 11, 741, 1000.0f, TRitem::MILEPOST, 11.0f);
        post(l, 11, 742, 2000.0f, TRitem::MILEPOST, 12.0f);
        TDB *db = &l.db;
        QScopedValueRollback<TDB *> restoreTrack(Game::trackDB, db);
        const auto geometry = std::make_shared<const Sim::TrackGeometry>(db);
        const PathTrack::Result path = PathTrack::endAt(db, PathTrack::startAt(db, {10, 100.0f}).nodes, {11, 2900.0f});
        const Sim::TrainRoute route = Sim::BuildRoute(db, path.nodes, PathTrack::legs(db, path.nodes), 41.0);
        auto made = std::make_shared<Sim::SimulationInput>();
        made->startTime = 7 * 3600 + 50 * 60;
        made->geometry = geometry;
        made->network = std::make_shared<const Sim::TrackNetwork>(db, *geometry, &signalConfig, false);
        made->routeSpeedLimit = 30.0f;
        Sim::TrainPlan plan;
        const auto car = [](float length, int type, double mass, const QString &name) {
            auto own = std::make_shared<VehicleDefinition>();
            own->size[2] = length;
            own->wagonTypeId = type;
            own->massKg = mass;
            own->engName = name;
            Sim::Vehicle vehicle;
            vehicle.definition = own;
            return vehicle;
        };
        plan.vehicles = {car(15.0f, 4, 72000.0, "SM42"), car(15.0f, 4, 72000.0, "SM42"),
                         car(20.0f, 1, 30000.0, QString()), car(20.0f, 1, 30000.0, QString())};
        plan.length = 70.0f;
        plan.maxSpeed = 30.0f;
        plan.passenger = true;
        Sim::SetRates(plan);
        plan.startTime = made->startTime;
        plan.route = route;
        plan.startFront = route.pathStart;
        plan.service = "TEST 1";
        for (const Sim::RouteTrack &part : route.parts) {
            Sim::Projection way;
            std::vector<Sim::SpeedLimit> limits;
            Sim::FinishPart(*made, plan, part, way, limits);
            plan.projection.push_back(way);
            plan.limits.push_back(limits);
        }
        double alphaFrom = 0.0, alphaTo = 0.0;
        route.parts[0].find(10, 2600.0f, alphaFrom);
        route.parts[0].find(10, 2800.0f, alphaTo);
        Sim::StopPlan stop;
        stop.part = 0;
        stop.platformStart = alphaFrom;
        stop.platformEnd = alphaTo;
        stop.front = (alphaFrom + alphaTo) / 2.0;
        stop.platformItem = 710;
        stop.departure = 8 * 3600;
        stop.platform = "Alpha";
        plan.stops.push_back(stop);
        Sim::TrainPlan::Detach cutOff;
        cutOff.where = Sim::TrainPlan::Detach::Where::Stop;
        cutOff.stop = 0;
        cutOff.portion = Sim::TrainPlan::Detach::Portion::Units;
        cutOff.units = -2;
        plan.detaches.push_back(cutOff);
        made->trains.push_back(plan);
        const Sim::RouteBook book = Sim::MakeRouteBook(*made, 0, *db);
        QStringList kinds;
        static const char *names[] = {"start", "station", "stop", "marker", "speed", "train"};
        for (const Sim::BookRow &row : book.rows)
            kinds << QString(names[int(row.kind)]) + (row.name.isEmpty() ? QString() : ":" + row.name);
        test.check(kinds.join(", ")
                           == "train, start, speed, marker:Delta Post, station:Alpha, train, speed, stop:Beta, marker:podg Gamma",
                   "the book's rows in the path's order (the 20 m siding none; the train's details at its start and "
                   "after Alpha's cut): " + kinds.join(", "));
        const auto rowNamed = [&](const QString &name) -> const Sim::BookRow * {
            for (const Sim::BookRow &row : book.rows)
                if (row.name == name)
                    return &row;
            return nullptr;
        };
        const Sim::BookRow *alpha = rowNamed("Alpha"), *beta = rowNamed("Beta"), *gamma = rowNamed("podg Gamma"),
                           *delta = rowNamed("Delta Post");
        test.check(beta != nullptr && beta->kmFromPosts && near(beta->km, 11.575, 0.01) && delta != nullptr
                           && !delta->kmFromPosts && near(delta->km, 0.9, 0.01),
                   QString("km from the mileposts (Beta %1), else from the start (Delta Post %2 km)")
                           .arg(beta ? beta->km : -1.0).arg(delta ? delta->km : -1.0));
        test.check(beta != nullptr && near(beta->speed * 3.6, 60.0, 0.1) && alpha != nullptr && near(alpha->speed * 3.6, 80.0, 0.1),
                   "the line speed in force at each row");
        test.check(alpha != nullptr && alpha->stop == 0 && alpha->departure == 8 * 3600 && !alpha->estimated
                           && beta != nullptr && beta->stop < 0 && beta->estimated && beta->passing > 8 * 3600
                           && gamma != nullptr && gamma->passing > beta->passing,
                   QString("the booked departure at Alpha; passing times worked out after it (Beta %1 s, Gamma %2 s after)")
                           .arg(beta ? beta->passing - 8 * 3600 : -1).arg(gamma ? gamma->passing - 8 * 3600 : -1));
        test.check(book.number == "TEST 1" && book.origin == "Alpha" && book.destination == "Beta",
                   "the header: its service, its first and last stations");
        std::vector<const Sim::BookRow *> trains;
        for (const Sim::BookRow &row : book.rows)
            if (row.kind == Sim::BookRow::Train)
                trains.push_back(&row);
        const auto consistText = [](const Sim::BookRow *row) {
            return row->consist.locos.join(", ") + QString(" %1 t %2 m %3 km/h")
                    .arg(row->consist.mass / 1000.0).arg(row->consist.length).arg(double(row->consist.topSpeed) * 3.6);
        };
        test.check(trains.size() == 2 && consistText(trains[0]) == QString("SM42 ") + QChar(0x00D7) + "2 204 t 70 m 108 km/h"
                           && consistText(trains[1]) == QString("SM42 ") + QChar(0x00D7) + "2 144 t 30 m 108 km/h"
                           && alpha != nullptr && near(trains[1]->fromStart, alpha->fromStart, 0.01),
                   "the train's details at its start, then after Alpha without the two wagons cut off: "
                           + (trains.size() == 2 ? consistText(trains[0]) + " | " + consistText(trains[1]) : QString()));
        // An Eng display's train (task explore 09): the book made once
        // (shared with the monitor), the stops' km and line speed from it.
        {
            const std::shared_ptr<const Sim::RouteBook> once = Sim::SharedRouteBook(*made, 0, *db);
            Ui::DisplayDocument::Data shown = Ui::RouteDisplays::trainData(0, *db, made.get(), nullptr, 7 * 3600.0);
            Ui::RouteDisplays::addBook(shown.train, 0, *db, made.get(), nullptr);
            const QVector<Ui::DisplayDocument::Stop> &stops = shown.train.stops;
            test.check(once && shown.train.book == once && once->rows.size() == book.rows.size() && stops.size() == 1
                               && alpha != nullptr && stops[0].kmText == QString::number(alpha->km, 'f', 3)
                               && stops[0].speedText == "80" && shown.train.bookAt < 0.0,
                       QString("an Eng display's train gets the book (made once) and its stops their km and line "
                               "speed: Alpha %1 km, %2 km/h")
                               .arg(stops.isEmpty() ? QString() : stops[0].kmText)
                               .arg(stops.isEmpty() ? QString() : stops[0].speedText));
        }
        // The monitor's book mode on it: rows in the window, the train's
        // place.
        const QString uiFolder = QDir::current().filePath(QString("appdata/") + Game::AppDataVersion + "/ui");
        if (Ui::Runtime::start(uiFolder)) {
            QTemporaryDir profile;
            Explore::Panel::setRememberedFile(profile.filePath("explore.json"));
            NullRender render;
            Rml::Context *context = Rml::CreateContext("book-test", Rml::Vector2i(1920, 1080), &render);
            Rml::ElementDocument *document = nullptr;
            {
                Explore::Monitor monitor(*context);
                {
                    Script::State::Deadline deadline(Ui::Runtime::get()->lua());
                    document = context->LoadDocument((uiFolder + "/explore-monitor-book.rml").toStdString());
                }
                monitor.setDocuments({nullptr, document});
                monitor.showBook(&book, (alpha != nullptr ? alpha->fromStart : 0.0) + 50.0);
                monitor.cycle();
                monitor.frame(true);
                context->Update();
                const QString rows = monitor.value("book");
                test.check(document != nullptr && monitor.mode() == 1 && monitor.shown() && rows.contains("station:")
                                   && rows.contains("Alpha") && rows.contains("podg Gamma") && elementCount(document, ".bk-row") >= 5,
                           QString("F4 to the book mode: %1 rows drawn; the train past Alpha (marker at %2 dp)")
                                   .arg(elementCount(document, ".bk-row")).arg(monitor.value("book_marker")));
                test.check(elementCount(document, ".bk-row.passed") >= 3 && elementCount(document, ".bk-row.station") == 1,
                           QString("rows passed greyed: %1").arg(elementCount(document, ".bk-row.passed")));
                test.check(elementCount(document, ".bk-row.train") == 2 && elementCount(document, ".bk-row.train.passed") == 1
                                   && elementCount(document, ".bk-figures") == 2 && elementCount(document, "#book-train") == 0
                                   && rows.contains(QString("SM42 ") + QChar(0x00D7) + "2://:144 t " + QChar(0x00B7) + " 30 m"),
                           "the train's details across their rows (the header has none), the start's passed once "
                           "Alpha's are in force: " + rows.section(" | ", 5, 5));
                monitor.showBook(nullptr, 0.0);
            }
            if (document != nullptr)
                document->Close();
            context->Update();
            Rml::RemoveContext("book-test");
            Explore::Panel::setRememberedFile(QString());
            Ui::Runtime::stop();
        }
    }

    // ---- Open Rails' layout. ----
    using Layout = Explore::MonitorLayout;
    const auto markText = [](const std::vector<Layout::Mark> &marks) {
        QStringList out;
        for (const Layout::Mark &m : marks)
            out << m.text + "@" + QString::number(m.y, 'f', 0);
        return out.join(" ");
    };
    {
        Sim::TrackAhead a;
        a.allowed = 22.0f;
        const auto rails = [&](float speed) {
            a.speed = speed;
            return Layout::make(a, false, false).rails;
        };
        test.check(rails(20.0f) == "green" && rails(21.5f) == "pale" && rails(25.0f) == "orange"
                           && rails(28.0f) == "red" && rails(-20.0f) == "green",
                   "the rails: green below the limit less 1 m/s, pale below it, orange to 5 m/s over, red");
        a.speed = 10.0f;
        const Layout metric = Layout::make(a, false, false);
        test.check(markText(metric.markers) == "1.0 km@152 2.0 km@115 3.0 km@79 4.0 km@42",
                   "four markers every km (Open Rails' rounding of each): " + markText(metric.markers));
        a.metricRoute = false;
        const Layout imperial = Layout::make(a, false, false);
        test.check(imperial.markers.size() == 3 && imperial.markers[0].text == "1.0 mi",
                   "on a route in miles three markers, every mile: " + markText(imperial.markers));
        a.metricRoute = true;
        a.direction = -1;
        a.rearFree = false;
        const Layout back = Layout::make(a, false, false);
        test.check(back.arrow == "down" && back.rearRed && metric.arrow.isEmpty() && !metric.rearRed,
                   "the reverser's arrow, the line under the train red without track behind");

        // A stop signal at 300 m, a 60 km/h post at 320 m, a milepost at 330
        // m, a switch at 400 m on the right, a signal at 2 km showing clear
        // with 80 km/h.
        a.direction = 1;
        a.rearFree = true;
        auto item = [](Sim::AheadItem::Kind kind, double distance) {
            Sim::AheadItem i;
            i.kind = kind;
            i.distance = distance;
            return i;
        };
        Sim::AheadItem stopSignal = item(Sim::AheadItem::Signal, 300.0);
        stopSignal.aspect = Sim::MonitorAspect::Stop;
        stopSignal.speed = 10.0f;
        Sim::AheadItem post60 = item(Sim::AheadItem::SpeedPost, 320.0);
        post60.speed = 60.0f / 3.6f;
        Sim::AheadItem mile = item(Sim::AheadItem::Milepost, 330.0);
        mile.text = "12";
        Sim::AheadItem points = item(Sim::AheadItem::Switch, 400.0);
        points.right = true;
        Sim::AheadItem clear = item(Sim::AheadItem::Signal, 2000.0);
        clear.aspect = Sim::MonitorAspect::Clear2;
        clear.speed = 80.0f / 3.6f;
        a.items = {stopSignal, post60, mile, points, clear};
        const Layout near300 = Layout::make(a, false, false);
        test.check(markText(near300.distances) == "0.3 km@178",
                   "only the first item nearer than the first marker shows its distance: " + markText(near300.distances));
        test.check(markText(near300.speeds) == "60@177 80@115",
                   "no speed beside a signal at Stop; the post's speed; the clear signal's: " + markText(near300.speeds));
        test.check(markText(near300.mileposts) == "12@167",
                   "the milepost's label kept 10 units above the post's: " + markText(near300.mileposts));
        test.check(near300.lamps.size() == 2 && near300.lamps[0].cls == "clear_2" && near300.lamps[1].cls == "stop"
                           && near(near300.lamps[1].y, 200.0 - 11.0 - 16.0, 0.01),
                   "the lamps from the farthest, Stop red at its place");
        bool switchRight = false;
        for (const Layout::Mark &m : near300.icons)
            switchRight = switchRight || (m.cls == "switch-right" && near(m.y, 200.0 - 15.0 - 14.0, 0.01));
        test.check(switchRight, "the switch's arrow on the right");
        const Layout still = Layout::make(a, true, false);
        bool anySwitch = false;
        for (const Layout::Mark &m : still.icons)
            anySwitch = anySwitch || m.cls.startsWith("switch");
        test.check(still.lamps.size() == 2 && still.lamps[0].cls == "none" && still.lamps[1].cls == "none"
                           && markText(still.speeds) == "60@177" && !anySwitch,
                   "Static only: gray lamps, no speeds at signals, no switches");
        // Only a signal beyond the reach: at the top edge with its distance.
        Sim::AheadItem far = item(Sim::AheadItem::Signal, 6200.0);
        far.aspect = Sim::MonitorAspect::Approach1;
        far.speed = 40.0f / 3.6f;
        a.items = {far};
        const Layout edge = Layout::make(a, false, false);
        test.check(edge.lamps.size() == 1 && near(edge.lamps[0].y, 0.0, 0.01) && edge.lamps[0].cls == "approach_1"
                           && markText(edge.distances) == "6.2 km@5" && markText(edge.speeds) == "40@5",
                   "a signal past the reach at the top edge, its distance and speed beside it");
        // A station: two bars down from its far end by its length.
        Sim::AheadItem platform = item(Sim::AheadItem::Station, 1000.0);
        platform.length = 250.0;
        Sim::AheadItem reverse = item(Sim::AheadItem::Reversal, 80.0);
        reverse.enabled = true;
        a.items = {reverse, platform};
        const Layout stationAhead = Layout::make(a, false, true);
        bool bars = false, reversal = false;
        for (const Layout::Mark &m : stationAhead.icons) {
            bars = bars || (m.cls == "station" && near(m.y, 163.0, 0.01) && near(m.h, 9.2, 0.01 + 3.0));
            reversal = reversal || m.cls == "reversal on";
        }
        test.check(bars && reversal && stationAhead.distances.empty(),
                   "a station's bars as long as its platform (at least 12 units); a reversal enabled; a timetable "
                   "train's reversal without its distance");
        // Posts too close for their labels: each pushes the next up, none
        // above the track (Open Rails draws them over the texts above).
        a.items.clear();
        for (int k = 0; k < 30; ++k) {
            Sim::AheadItem crowded = item(k % 2 == 0 ? Sim::AheadItem::Milepost : Sim::AheadItem::SpeedPost,
                                          100.0 + 150.0 * k);
            crowded.text = QString::number(k);
            crowded.speed = 40.0f / 3.6f;
            a.items.push_back(crowded);
        }
        Sim::AheadItem repeat = item(Sim::AheadItem::Milepost, 120.0);
        repeat.text = "R";
        repeat.exact = false;
        a.items.insert(a.items.begin() + 1, repeat);
        const Layout crowded = Layout::make(a, false, false);
        double highest = 1e9;
        bool repeated = false;
        for (const std::vector<Layout::Mark> *marks : {&crowded.mileposts, &crowded.speeds})
            for (const Layout::Mark &m : *marks) {
                highest = std::min(highest, m.y);
                repeated = repeated || m.text == "R";
            }
        test.check(!crowded.mileposts.empty() && crowded.mileposts.size() + crowded.speeds.size() < 30
                           && highest >= 5.0 - 0.01 && !repeated,
                   QString("crowded labels stop at the track's top (highest %1 units, %2 of 30 drawn); a post not "
                           "exact unlabelled")
                           .arg(highest, 0, 'f', 1)
                           .arg(crowded.mileposts.size() + crowded.speeds.size()));
    }

    // ---- The document, the modes and Static only remembered. ----
    {
        const QString folder = QDir::current().filePath(QString("appdata/") + Game::AppDataVersion + "/ui");
        const bool started = Ui::Runtime::start(folder);
        test.check(started, "RmlUi starts with TSRE's UI folder");
        QTemporaryDir profile;
        const QString remembered = profile.filePath("explore.json");
        {
            QFile file(remembered);
            if (file.open(QIODevice::WriteOnly))
                file.write(QJsonDocument(QJsonObject{{"route", "KEEP"}}).toJson());
        }
        Explore::Panel::setRememberedFile(remembered);
        NullRender render;
        Rml::Context *context = started ? Rml::CreateContext("track-monitor-test", Rml::Vector2i(1920, 1080), &render)
                                        : nullptr;
        if (context != nullptr) {
            Rml::ElementDocument *document = nullptr;
            {
                auto monitor = std::make_unique<Explore::Monitor>(*context);
                test.check(monitor->usable() && monitor->mode() == -1 && !monitor->staticOnly(),
                           "the monitor's model; off at first");
                {
                    Script::State::Deadline deadline(Ui::Runtime::get()->lua());
                    document = context->LoadDocument((folder + "/explore-monitor-orts.rml").toStdString());
                }
                test.check(document != nullptr, "explore-monitor-orts.rml loads");
                monitor->setDocuments({document});
                Sim::TrackAhead a;
                a.speed = 20.0f;
                a.projected = 21.0f;
                a.allowed = 25.0f;
                a.gradient = -0.5f;
                a.direction = 1;
                Sim::AheadItem signal;
                signal.kind = Sim::AheadItem::Signal;
                signal.distance = 500.0;
                signal.aspect = Sim::MonitorAspect::Approach2;
                signal.speed = 40.0f / 3.6f;
                Sim::AheadItem station;
                station.kind = Sim::AheadItem::Station;
                station.distance = 1500.0;
                station.length = 200.0;
                a.items = {signal, station};
                monitor->showAhead(&a);
                monitor->frame(true);
                test.check(!monitor->shown(), "hidden while off");
                monitor->cycle();
                context->Update();
                test.check(monitor->mode() == 0 && monitor->shown(), "F4: the ORTS mode shown");
                const QString speed = monitor->text("monitor-speed");
                test.check(speed == Units::format(20.0, Units::Quantity::Speed, 1)
                                   && monitor->text("monitor-limit") == Units::format(25.0, Units::Quantity::Speed, 0),
                           "its rows: " + speed + ", " + monitor->text("monitor-limit"));
                test.check(monitor->value("control") == "Auto Signal" && monitor->value("gradient") == "-0.5%"
                                   && monitor->value("gradient_class") == "downhill",
                           "the control row and a gradient going down: " + monitor->value("control") + " "
                                   + monitor->value("gradient"));
                test.check(elementCount(document, ".tm-lamp") == 1 && elementCount(document, ".tm-lamp.approach_2") == 1
                                   && elementCount(document, ".tm-icon.station") == 1
                                   && elementCount(document, ".tm-distance") == 5 && elementCount(document, ".tm-arrow.up") == 1,
                           QString("drawn: %1 lamp, %2 station, %3 distances (4 markers and the signal's), %4 arrow")
                                   .arg(elementCount(document, ".tm-lamp")).arg(elementCount(document, ".tm-icon.station"))
                                   .arg(elementCount(document, ".tm-distance")).arg(elementCount(document, ".tm-arrow")));
                monitor->toggleStatic();
                context->Update();
                test.check(monitor->staticOnly() && elementCount(document, ".tm-lamp.none") == 1
                                   && elementCount(document, ".tm-speed") == 0,
                           "Shift+F4: Static only, the lamp gray, no speed beside it");
                monitor->frame(false);
                context->Update();
                test.check(!monitor->shown(), "walking: hidden");
                monitor->frame(true);
                test.check(monitor->shown(), "driving again: shown in its mode");
                monitor->cycle();
                test.check(monitor->mode() == -1 && !monitor->shown(), "F4 again: off (one mode)");
                monitor->cycle();
                monitor->showAhead(nullptr);
            }
            QFile file(remembered);
            const QJsonObject saved = file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object()
                                                                     : QJsonObject();
            const QJsonObject own = saved.value("monitor").toObject();
            test.check(own.value("mode").toString() == "orts" && own.value("static").toBool()
                               && saved.value("route").toString() == "KEEP",
                       "remembered in explore.json (its own key, the others kept)");
            {
                Explore::Monitor again(*context);
                test.check(again.mode() == 0 && again.staticOnly(), "read back by the next run's monitor");
            }
            if (document != nullptr)
                document->Close();
            context->Update();
            Rml::RemoveContext("track-monitor-test");
        }
        Explore::Panel::setRememberedFile(QString());
        // The panels' places: saved on a drag's end, placed again when the
        // document loads.
        const QString places = profile.filePath("ui-places.json");
        const QString panelPath = profile.filePath("panel.rml");
        {
            QFile file(panelPath);
            if (file.open(QIODevice::WriteOnly))
                file.write("<rml><head><style>body { width: 100%; height: 100%; font-family: \"Noto Sans\"; }</style></head><body>"
                           "<div id=\"box\" style=\"position: absolute; left: 0px; top: 0px; width: 200px; height: 100px;\">"
                           "<handle id=\"grip\" move_target=\"#parent\" style=\"display: block; height: 20px;\">x</handle>"
                           "</div></body></rml>");
        }
        if (started) {
            Ui::Runtime::get()->loadsFrom(panelPath);
            Ui::Screen::setPlacesFile(places);
            auto screen = std::make_unique<Ui::Screen>();
            if (screen->ready(1280, 720, 1.0f, 1.0f) && screen->context() != nullptr) {
                Rml::Context *c = screen->context();
                Rml::ElementDocument *panel = c->LoadDocument(panelPath.toStdString());
                if (panel != nullptr)
                    panel->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
                screen->update();
                Rml::Element *box = panel != nullptr ? panel->GetElementById("box") : nullptr;
                if (box != nullptr) {
                    box->SetProperty(Rml::PropertyId::Left, Rml::Property(540.0f, Rml::Unit::PX));
                    box->SetProperty(Rml::PropertyId::Top, Rml::Property(310.0f, Rml::Unit::PX));
                    c->Update();
                    panel->GetElementById("grip")->DispatchEvent(Rml::EventId::Dragend, Rml::Dictionary());
                    if (verbose)
                        qInfo().noquote() << "    box at" << box->GetOffsetLeft() << box->GetOffsetTop() << "place"
                                          << QString::fromStdString(box->GetAttribute<Rml::String>("data-place", "-"))
                                          << "parent" << (box->GetOffsetParent() ? QString::fromStdString(box->GetOffsetParent()->GetAddress()) : QString("none"));
                }
                QFile file(places);
                const QJsonObject saved = file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object()
                                                                         : QJsonObject();
                const QJsonArray place = saved.value("panel.rml#box").toArray();
                test.check(place.size() == 2 && near(place[0].toDouble(), 0.5, 0.01) && near(place[1].toDouble(), 0.5, 0.01),
                           QString("a dragged panel's place saved as shares of the room around it: %1")
                                   .arg(QString::fromUtf8(QJsonDocument(saved).toJson(QJsonDocument::Compact))));
                if (panel != nullptr)
                    panel->Close();
                screen->update();
                Rml::ElementDocument *reopened = c->LoadDocument(panelPath.toStdString());
                if (reopened != nullptr)
                    reopened->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
                screen->update();
                Rml::Element *placed = reopened != nullptr ? reopened->GetElementById("box") : nullptr;
                test.check(placed != nullptr && near(placed->GetOffsetLeft(), 540.0, 1.0)
                                   && near(placed->GetOffsetTop(), 310.0, 1.0),
                           QString("placed there again when its document loads: %1, %2")
                                   .arg(placed ? placed->GetOffsetLeft() : -1.0f).arg(placed ? placed->GetOffsetTop() : -1.0f));
                if (reopened != nullptr)
                    reopened->Close();
                screen->update();
            } else {
                test.check(false, "a UI screen for the panels' places");
            }
            screen.reset();
            Ui::Screen::setPlacesFile(QString());
        }
        if (started)
            Ui::Runtime::stop();
    }
    Units::setChoice(unitsWere);
    QLocale::setDefault(QLocale::system());
    return test.finish();
}
