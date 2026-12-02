#include <tsre/tests/SimulationTestSuite.h>

#include <QDebug>
#include <QElapsedTimer>
#include <QScopedValueRollback>
#include <QThread>
#include <cmath>
#include <functional>
#include <tsre/Game.h>
#include <tsre/sim/SimulationCharacters.h>
#include <tsre/sim/SimulationCore.h>
#include <tsre/sim/SimulationFrame.h>
#include <tsre/sim/SimulationHost.h>
#include <tsre/sim/SimulationInput.h>
#include <tsre/sim/TrackGeometry.h>
#include <tsre/sim/TrackNetwork.h>
#include <tsre/sim/TrainRoute.h>
#include <tsre/tdb/TDB.h>
#include <tsre/tests/TrackLayoutSupport.h>
#include <tsre/trains/PathTrack.h>

namespace {

using FramePointer = std::shared_ptr<const Sim::SimulationFrame>;
using Kind = Sim::CharacterCommand::Kind;

Sim::Vehicle vehicle(float length, bool engine, unsigned int id) {
    Sim::Vehicle v{length, false, engine ? 4 : 2};
    v.id = id;
    return v;
}

FramePointer waitFor(const std::function<FramePointer()> &frame, const std::function<bool(const Sim::SimulationFrame &)> &ready,
                     int ms) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms) {
        FramePointer now = frame();
        if (now != nullptr && ready(*now))
            return now;
        QThread::msleep(1);
    }
    return nullptr;
}

// A place on the ground `aside` metres to the side of a car's middle.
Sim::CharacterPlace besideCar(const Sim::SimulationFrame &frame, int train, int car, float aside, float along = 0.0f) {
    Sim::CharacterPlace place;
    float at[3];
    Sim::CarMiddle(frame, train, car, place.tile, at);
    const Sim::TrackPose &a = frame.trains[size_t(train)].fronts[size_t(car)];
    const Sim::TrackPose &b = frame.trains[size_t(train)].rears[size_t(car)];
    // The poses' z MSTS's: the editor's turned.
    float dx = a.x - b.x + float(a.tileX - b.tileX) * 2048.0f, dz = -(a.z - b.z + float(a.tileZ - b.tileZ) * 2048.0f);
    const float length = std::hypot(dx, dz);
    dx /= length;
    dz /= length;
    place.feet[0] = at[0] - dz * aside + dx * along;
    place.feet[1] = at[1];
    place.feet[2] = at[2] + dx * aside + dz * along;
    return place;
}

Sim::CharacterPlace inCar(const Sim::SimulationFrame &frame, int train, int car, float x, float y, float z) {
    Sim::CharacterPlace place;
    place.train = train;
    place.car = (*frame.trains[size_t(train)].vehicles)[size_t(car)].id;
    place.inCar[0] = x;
    place.inCar[1] = y;
    place.inCar[2] = z;
    return place;
}

Sim::CharacterCommand command(Kind kind, const Sim::CharacterPlace &place, double clock, int index = -1, int slot = 0) {
    Sim::CharacterCommand c;
    c.kind = kind;
    c.slot = slot;
    c.place = place;
    c.clock = clock;
    c.index = index;
    c.human = "man.glb";
    return c;
}

}

int TsreTests::runSimulationCharactersSuite(bool verbose) {
    int passed = 0, failed = 0;
    const auto check = [&](bool value, const QString &name) {
        if (value) { ++passed; if (verbose) qInfo().noquote() << "[tests:simulation-characters] PASS" << name; }
        else { ++failed; qWarning().noquote() << "[tests:simulation-characters] FAIL" << name; }
    };

    // The passing loop (as simulation-coupling's): a train of an engine and
    // two carriages standing on track 10, a second train put on later.
    TestTrack::Layout loop;
    TestTrack::passingLoop(loop);
    TDB *db = &loop.db;
    const QScopedValueRollback<TDB *> live(Game::trackDB, db);
    const auto geometry = std::make_shared<const Sim::TrackGeometry>(db);
    const auto network = std::make_shared<const Sim::TrackNetwork>(db, *geometry, nullptr, false);
    const int t0 = 8 * 3600;
    const auto east = [&] {
        PathTrack::Result made = PathTrack::startAt(db, {10, 20.0f});
        made = PathTrack::endAt(db, made.nodes, {13, 90.0f});
        return Sim::BuildRoute(db, made.nodes, PathTrack::legs(db, made.nodes), 80.0);
    }();
    const auto trainOn = [&](std::vector<Sim::Vehicle> vehicles, int start) {
        Sim::TrainPlan p;
        p.service = "Train";
        p.vehicles = std::move(vehicles);
        for (const Sim::Vehicle &v : p.vehicles)
            p.length += v.length();
        p.maxSpeed = 10.0f;
        Sim::SetRates(p);
        p.startTime = start;
        p.route = east;
        p.startFront = std::min(east.pathStart + p.length, east.parts.front().length());
        for (const Sim::RouteTrack &part : east.parts) {
            p.projection.push_back(network->project(part));
            p.limits.push_back({});
        }
        return p;
    };
    auto made = std::make_shared<Sim::SimulationInput>();
    made->startTime = t0;
    made->geometry = geometry;
    made->network = network;
    made->characterReach = 100.0f;
    made->trains.push_back(trainOn({vehicle(16.0f, true, Sim::CarId(1, 0)), vehicle(20.0f, false, Sim::CarId(1, 1)),
                                    vehicle(20.0f, false, Sim::CarId(1, 2))}, t0 + 30));
    made->trains.push_back(trainOn({vehicle(16.0f, true, Sim::CarId(2, 0))}, t0 + 7200));
    // The first put on its track at the run's start, standing until its own
    // (`$create`).
    made->trains[0].createTime = t0;
    for (size_t i = 0; i < made->trains.size(); ++i)
        made->trains[i].id = int(i);
    const std::shared_ptr<const Sim::SimulationInput> input = made;

    // Car ids made unique, the activity's first: a loose consist numbered 2
    // (an object below 32768) and an AI train made consist 2 too (its number
    // in the run 1 + 1): the train moved whole to consist 1; a UiD the AI
    // train repeats given a free one; the loose consist's own repeat told.
    {
        Sim::SimulationInput ids;
        Sim::TrainPlan player, ai;
        player.player = true;
        player.vehicles = {vehicle(10.0f, true, Sim::CarId(0, 0)), vehicle(10.0f, false, Sim::CarId(0, 1))};
        ai.vehicles = {vehicle(10.0f, true, Sim::CarId(2, 0)), vehicle(10.0f, false, Sim::CarId(2, 1)),
                       vehicle(10.0f, false, Sim::CarId(2, 1))};
        ids.trains = {player, ai};
        Sim::StaticConsist loose;
        loose.name = "Loose";
        loose.vehicles = {vehicle(10.0f, false, Sim::CarId(2, 0)), vehicle(10.0f, false, Sim::CarId(2, 5)),
                          vehicle(10.0f, false, Sim::CarId(2, 5))};
        ids.staticConsists = {loose};
        Sim::UniqueCarIds(ids);
        const auto &a = ids.trains[1].vehicles;
        const auto &l = ids.staticConsists[0].vehicles;
        check(ids.trains[0].vehicles[0].id == Sim::CarId(0, 0) && ids.trains[0].vehicles[1].id == Sim::CarId(0, 1)
                  && l[0].id == Sim::CarId(2, 0) && l[1].id == Sim::CarId(2, 5) && l[2].id == Sim::CarId(2, 1)
                  && a[0].id == Sim::CarId(1, 0) && a[1].id == Sim::CarId(1, 1) && a[2].id == Sim::CarId(1, 2)
                  && ids.warnings.size() == 1 && ids.warnings.first().contains("Loose"),
              QString("car ids unique, the activity's kept: the player's and the loose consist's as named, the AI train "
                      "moved to consist 1 (%1 %2 %3), repeats given free numbers; warnings: %4")
                  .arg(a[0].id).arg(a[1].id).arg(a[2].id).arg(ids.warnings.join("; ")));
    }

    Sim::SimulationCore core(input);
    while (core.time() < t0 + 1.0)
        core.step(Sim::SimulationCore::MaxStep);
    const FramePointer f = Sim::MakeFrame(core);
    check(f->trains.size() == 2 && f->trains[0].fronts.size() == 3 && f->trains[1].fronts.empty()
              && std::fabs(f->trains[0].state.speed) < 0.01f,
          "the test train stands on its track, three cars; the second not on the track yet");
    if (f->trains[0].fronts.size() != 3) {
        qInfo().noquote() << QString("[tests:simulation-characters] %1 passed, %2 failed").arg(passed).arg(failed + 1);
        return 1;
    }

    Sim::SimulationCharacters keeper(input);
    const auto state = [&keeper](const QString &owner, int slot) -> const Sim::CharacterState * {
        for (const Sim::CharacterState &c : *keeper.list())
            if (c.owner == owner && c.slot == slot)
                return &c;
        return nullptr;
    };
    const Sim::CharacterPlace beside = besideCar(*f, 0, 1, 3.0f);
    // The test layout's sections each start 10 m on, lying along z: the
    // track zigzags across 10 m (the distances on real routes are checked by
    // simulation-session's content runs).
    const Sim::CharacterPlace middle = besideCar(*f, 0, 1, 0.0f);
    check(keeper.trackDistance(middle.tile, middle.feet) < 5.0f && keeper.trackDistance(beside.tile, beside.feet) < 10.0f
              && keeper.trackDistance(besideCar(*f, 0, 1, 150.0f).tile, besideCar(*f, 0, 1, 150.0f).feet) > 140.0f,
          QString("the reach over the run's track network: the car's middle %1 m from it, 150 m aside %2 m")
              .arg(double(keeper.trackDistance(middle.tile, middle.feet)), 0, 'f', 2)
              .arg(double(keeper.trackDistance(besideCar(*f, 0, 1, 150.0f).tile, besideCar(*f, 0, 1, 150.0f).feet)), 0, 'f', 2));

    // Placed: the local player's (owner empty), slot 0.
    double now = 0.0, clock = 100.0;
    check(keeper.apply(QString(), command(Kind::Place, beside, clock), *f, now) && keeper.list()->size() == 1
              && state("", 0) != nullptr && state("", 0)->placed && state("", 0)->controlled && state("", 0)->id == 0
              && state("", 0)->human == "man.glb" && keeper.serial() > 0,
          "placed beside the track: the local player's character, slot 0, controlled, its body kept");
    // Beyond the reach: refused, a new one not placed; its next pose tried as
    // its place.
    check(!keeper.apply(QString(), command(Kind::Place, besideCar(*f, 0, 1, 150.0f), clock, -1, 1), *f, now)
              && state("", 1) != nullptr && !state("", 1)->placed && state("", 1)->refusals == 1
              && state("", 1)->why.contains("reach"),
          "placed 150 m from the track: refused (" + (state("", 1) ? state("", 1)->why : QString()) + ")");
    check(keeper.apply(QString(), command(Kind::Pose, besideCar(*f, 0, 1, 4.0f), clock, -1, 1), *f, now)
              && state("", 1)->placed,
          "its next pose near the track: taken as its place");

    // Walking: 0.14 m in 0.1 s taken; 5 m in 0.1 s refused, its place kept.
    now += 0.1;
    clock += 0.1;
    check(keeper.apply(QString(), command(Kind::Pose, besideCar(*f, 0, 1, 3.0f, 0.14f), clock), *f, now),
          "walking 1.4 m/s: taken");
    now += 0.1;
    clock += 0.1;
    const unsigned long long before = state("", 0)->serial;
    check(!keeper.apply(QString(), command(Kind::Pose, besideCar(*f, 0, 1, 3.0f, 5.14f), clock), *f, now)
              && state("", 0)->refusals == 1 && state("", 0)->why.contains("too fast")
              && std::fabs(state("", 0)->place.feet[0] - besideCar(*f, 0, 1, 3.0f, 0.14f).feet[0]) < 1e-3f
              && state("", 0)->serial > before,
          "5 m in 0.1 s: refused, too fast, its place kept, told by its serial (" + state("", 0)->why + ")");
    // Its clock running ahead of real time: held to it.
    check(!keeper.apply(QString(), command(Kind::Pose, besideCar(*f, 0, 1, 3.0f, 20.14f), clock + 10.0), *f, now + 0.1),
          "20 m in a claimed 10 s that took 0.1: refused (the clock held to real time)");
    now += 10.0;
    clock += 10.0;
    check(keeper.apply(QString(), command(Kind::Pose, besideCar(*f, 0, 1, 3.0f, 20.14f), clock), *f, now),
          "20 m in 10 s: taken");
    check(keeper.apply(QString(), command(Kind::Pose, besideCar(*f, 0, 1, 3.0f), clock + 3.0), *f, now + 3.0),
          "back by the carriage in 3 s: taken");
    now += 3.0;
    clock += 3.0;

    // Boarding: a passenger door of a train not at a station refused; the
    // cab's door (the train standing) taken, then in the car's frame.
    check(!keeper.apply(QString(), command(Kind::Board, inCar(*f, 0, 1, 2.0f, 0.5f, 0.0f), clock, 0), *f, now)
              && state("", 0)->why.contains("doors"),
          "a passenger door of a train standing away from a station: refused (" + state("", 0)->why + ")");
    check(keeper.apply(QString(), command(Kind::Board, inCar(*f, 0, 1, 2.0f, 0.5f, 0.0f), clock, -1), *f, now)
              && state("", 0)->doing == Sim::CharacterDoing::Board,
          "by its cab's door, the train standing: taken");
    now += 0.1;
    clock += 0.1;
    check(keeper.apply(QString(), command(Kind::Pose, inCar(*f, 0, 1, 1.0f, 1.2f, 0.0f), clock), *f, now)
              && state("", 0)->place.inTrain() && state("", 0)->place.car == Sim::CarId(1, 1)
              && state("", 0)->place.train == 0,
          "then in the carriage's frame: in car id 65537 of train 0");
    now += 0.1;
    clock += 0.1;
    check(!keeper.apply(QString(), command(Kind::Pose, inCar(*f, 0, 1, 0.0f, 1.2f, 30.0f), clock + 10.0), *f, now + 10.0)
              && state("", 0)->why.contains("outside"),
          "30 m along a 20 m carriage: refused (" + state("", 0)->why + ")");
    // Onto another car's floor from the ground without a door, the train
    // standing: taken (as the view walks onto a car's floor).
    check(keeper.apply(QString(), command(Kind::Place, besideCar(*f, 0, 2, 3.0f), clock, -1, 1), *f, now)
              && keeper.apply(QString(), command(Kind::Pose, inCar(*f, 0, 2, 1.0f, 1.2f, 0.0f), clock, -1, 1), *f, now)
              && state("", 1)->place.car == Sim::CarId(1, 2),
          "onto the second carriage's floor from beside it, the train standing: taken (" + state("", 1)->why + ")");

    // Seats: the first character's seat 2 taken; another player's refused.
    check(keeper.apply(QString(), command(Kind::Sit, inCar(*f, 0, 1, 1.0f, 1.2f, 0.0f), clock, 2), *f, now)
              && state("", 0)->seat == 2 && state("", 0)->doing == Sim::CharacterDoing::Sit,
          "sitting on seat 2 of its carriage");
    check(keeper.apply("kim", command(Kind::Place, inCar(*f, 0, 1, -1.0f, 1.2f, 2.0f), clock), *f, now)
              && keeper.list()->size() == 3 && state("kim", 0) != nullptr && state("kim", 0)->id == 2,
          "another player's character placed in the carriage: its own id");
    check(!keeper.apply("kim", command(Kind::Sit, inCar(*f, 0, 1, -1.0f, 1.2f, 2.0f), clock, 2), *f, now)
              && state("kim", 0)->why.contains("seat") && keeper.apply("kim", command(Kind::Sit, inCar(*f, 0, 1, -1.0f, 1.2f, 2.0f), clock, 3), *f, now),
          "seat 2 taken: refused to the other; seat 3 free: taken");
    check(keeper.apply("kim", command(Kind::StandUp, inCar(*f, 0, 1, -1.0f, 1.2f, 2.0f), clock), *f, now)
              && state("kim", 0)->seat == -1,
          "standing up: the seat free");

    // Between cars: the next car taken, one further refused.
    now += 0.5;
    clock += 0.5;
    check(keeper.apply("kim", command(Kind::Pose, inCar(*f, 0, 0, 0.0f, 1.2f, -7.0f), clock), *f, now)
              && state("kim", 0)->place.car == Sim::CarId(1, 0),
          "through to the next car (the engine): taken");
    now += 0.5;
    clock += 0.5;
    check(!keeper.apply("kim", command(Kind::Pose, inCar(*f, 0, 2, 0.0f, 1.2f, 7.0f), clock), *f, now)
              && state("kim", 0)->why.contains("next car"),
          "to a car two away: refused (" + state("kim", 0)->why + ")");
    // The cab: at the driver's place.
    check(keeper.apply("kim", command(Kind::Cab, inCar(*f, 0, 0, 0.0f, 1.2f, -7.0f), clock, 0), *f, now)
              && state("kim", 0)->doing == Sim::CharacterDoing::Drive && state("kim", 0)->viewpoint == 0,
          "at the engine's driver's place");
    // Let go (Fly): kept as it is, not controlled.
    check(keeper.apply("kim", command(Kind::LetGo, Sim::CharacterPlace(), clock), *f, now) && !state("kim", 0)->controlled
              && state("kim", 0)->place.car == Sim::CarId(1, 0) && state("kim", 0)->doing == Sim::CharacterDoing::Drive,
          "let go: kept where it was, not controlled");

    // A split: its car in another train, it goes with it; its car gone: on
    // the ground where it was, its owner's next place there.
    {
        Sim::SimulationFrame split = *f;
        Sim::TrainFrame &from = split.trains[0];
        Sim::TrainFrame &to = split.trains[1];
        auto kept = std::make_shared<std::vector<Sim::Vehicle>>(*from.vehicles);
        auto moved = std::make_shared<std::vector<Sim::Vehicle>>();
        moved->push_back(kept->back());
        kept->pop_back();
        to.fronts = {from.fronts.back()};
        to.rears = {from.rears.back()};
        from.fronts.pop_back();
        from.rears.pop_back();
        from.vehicles = kept;
        to.vehicles = moved;
        keeper.follow(split);
        check(state("", 1)->place.train == 1 && state("", 1)->place.car == Sim::CarId(1, 2) && !state("", 1)->carGone,
              "its carriage cut off into train 1: the character with it (train 1)");
        Sim::SimulationFrame gone = split;
        gone.trains[1].vehicles = std::make_shared<std::vector<Sim::Vehicle>>();
        gone.trains[1].fronts.clear();
        gone.trains[1].rears.clear();
        keeper.follow(gone);
        const Sim::CharacterPlace there = besideCar(*f, 0, 2, 0.0f);
        check(state("", 1)->carGone && !state("", 1)->place.inTrain()
                  && std::fabs(state("", 1)->place.feet[0] - there.feet[0]) < 0.01f
                  && std::fabs(state("", 1)->place.feet[2] - there.feet[2]) < 0.01f,
              "its car gone: on the ground where the car was, marked");
        // A pose still in the gone car (its owner's view a frame behind):
        // waited out, not refused.
        const unsigned int refusalsBefore = state("", 1)->refusals;
        check(!keeper.apply(QString(), command(Kind::Pose, inCar(split, 1, 0, 0.0f, 1.2f, 0.0f), clock, -1, 1), gone, now)
                  && state("", 1)->refusals == refusalsBefore && state("", 1)->carGone,
              "a pose still in its gone car: waited out, not refused");
        // Its owner's next pose taken as its place (its view saw the car last
        // elsewhere, frames apart in a fast run), within the reach.
        check(!keeper.apply(QString(), command(Kind::Pose, besideCar(*f, 0, 2, 150.0f), clock, -1, 1), gone, now)
                  && state("", 1)->carGone
                  && keeper.apply(QString(), command(Kind::Pose, besideCar(*f, 0, 2, 30.0f, 60.0f), clock, -1, 1), gone, now)
                  && !state("", 1)->carGone,
              "its owner's next pose beyond the reach refused, 60 m along and 30 m aside taken as its place");
    }

    // The train moving: off it without a door refused, stepping off refused.
    Sim::SimulationCore moving(input);
    while (moving.time() < t0 + 60.0)
        moving.step(Sim::SimulationCore::MaxStep);
    const FramePointer m = Sim::MakeFrame(moving);
    check(m->trains[0].fronts.size() == 3 && std::fabs(m->trains[0].state.speed) > 0.5f,
          QString("the train moving at 60 s (%1 m/s)").arg(double(m->trains[0].state.speed), 0, 'f', 2));
    if (m->trains[0].fronts.size() == 3) {
        now += 1.0;
        clock += 1.0;
        check(!keeper.apply(QString(), command(Kind::Pose, besideCar(*m, 0, 1, 3.0f), clock), *m, now)
                  && state("", 0)->why.contains("moving"),
              "off its moving train without a door: refused (" + state("", 0)->why + ")");
        check(!keeper.apply(QString(), command(Kind::StepOff, inCar(*m, 0, 1, 1.0f, 1.2f, 0.0f), clock, -1), *m, now)
                  && state("", 0)->why.contains("moving"),
              "stepping off a moving train by its door: refused");
        keeper.follow(*m);
        check(state("", 0)->place.inTrain() && state("", 0)->place.train == 0,
              "riding on: still in its car as the train moves");
    }

    // The host: a character's command published at once, paused; a new run
    // with none.
    {
        QThread thread;
        Sim::SimulationHost *host = new Sim::SimulationHost();
        host->moveToThread(&thread);
        thread.start();
        unsigned long long seq = 0;
        const auto send = [&](const std::function<void(Sim::SimulationHost *, unsigned long long)> &c) {
            const unsigned long long s = ++seq;
            QMetaObject::invokeMethod(host, [host, c, s] { c(host, s); }, Qt::QueuedConnection);
            return s;
        };
        const auto latest = [&] { return host->frame(); };
        unsigned long long s = send([&](Sim::SimulationHost *h, unsigned long long n) { h->start(input, n); });
        FramePointer started = waitFor(latest, [s](const Sim::SimulationFrame &x) { return x.acknowledged >= s; }, 5000);
        check(started && started->characters != nullptr && started->characters->empty(),
              "a run's first frame: no characters");
        s = send([&](Sim::SimulationHost *h, unsigned long long n) { h->runTo(t0 + 1.0, n); });
        waitFor(latest, [s](const Sim::SimulationFrame &x) { return x.acknowledged >= s && x.mode == Sim::RunMode::Paused; }, 5000);
        FramePointer placed = nullptr;
        {
            const FramePointer at = host->frame();
            const Sim::CharacterPlace near = besideCar(*at, 0, 1, 3.0f);
            s = send([near](Sim::SimulationHost *h, unsigned long long n) {
                h->character(QString(), command(Kind::Place, near, 1.0), n);
            });
            placed = waitFor(latest, [s](const Sim::SimulationFrame &x) { return x.acknowledged >= s; }, 5000);
        }
        check(placed && placed->mode == Sim::RunMode::Paused && placed->characters != nullptr
                  && placed->characters->size() == 1 && placed->characterOf(QString(), 0) != nullptr
                  && placed->characterOf(QString(), 0)->placed,
              "paused: a character placed, in the next frame");
        s = send([&](Sim::SimulationHost *h, unsigned long long n) { h->start(input, n); });
        FramePointer again = waitFor(latest, [s](const Sim::SimulationFrame &x) { return x.acknowledged >= s; }, 5000);
        check(again && again->characters != nullptr && again->characters->empty(), "a new run (reset): none");
        QThread *mainThread = QThread::currentThread();
        send([mainThread](Sim::SimulationHost *h, unsigned long long n) { h->stop(n, mainThread); });
        thread.wait(5000);
        delete host;
    }

    qInfo().noquote() << QString("[tests:simulation-characters] %1 passed, %2 failed").arg(passed).arg(failed);
    return failed == 0 ? 0 : 1;
}
