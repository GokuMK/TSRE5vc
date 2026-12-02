#include <tsre/tests/SimulationTestSuite.h>
#include <tsre/tests/RouteDatabase.h>

#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QMap>
#include <QRegularExpression>
#include <QScopedValueRollback>
#include <QStringEncoder>
#include <QTemporaryDir>
#include <QTextStream>
#include <algorithm>
#include <tsre/Game.h>
#include <tsre/sim/SimulationCore.h>
#include <tsre/sim/SimulationFrame.h>
#include <tsre/sim/SimulationInput.h>
#include <tsre/sim/SimulationTexts.h>
#include <tsre/sim/TrackGeometry.h>
#include <tsre/sim/TrackNetwork.h>
#include <tsre/tdb/SigCfg.h>
#include <tsre/tdb/TDB.h>
#include <tsre/tdb/TSectionDAT.h>
#include <tsre/tests/TrackLayoutSupport.h>
#include <routeEditor/activity/ActivityCheckWindow.h>
#include <routeEditor/activity/OrTrainProperties.h>
#include <tsre/sim/EventResults.h>
#include <tsre/Undo.h>
#include <QApplication>
#include <QTreeWidget>
#include <tsre/trains/ActLib.h>
#include <tsre/trains/Activity.h>
#include <tsre/trains/ActivityTrains.h>
#include <tsre/trains/Consist.h>
#include <tsre/trains/EngLib.h>
#include <tsre/trains/OrTimetable.h>
#include <tsre/trains/OrTimetableCommands.h>
#include <tsre/trains/Path.h>
#include <tsre/trains/VehicleDefinition.h>
#include <tsre/trains/VehiclePreload.h>
#include <tsre/fileFunctions/ContentPath.h>
#include <tsre/trains/PathTrack.h>

namespace {

// A timetable's text written as a file: UTF-16 with its byte order mark,
// UTF-8 with or without one.
enum class Encoding { Utf16, Utf8Bom, Utf8 };

bool writeFile(const QString &path, const QString &text, Encoding encoding) {
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly))
        return false;
    if (encoding == Encoding::Utf16) {
        out.write("\xFF\xFE");
        QStringEncoder encoder(QStringConverter::Utf16LE);
        out.write(encoder.encode(text));
    } else {
        if (encoding == Encoding::Utf8Bom)
            out.write("\xEF\xBB\xBF");
        out.write(text.toUtf8());
    }
    return true;
}

// A path file (its nodes laid on the test track after), a consist of an
// engine and a carriage of 20 m each (no mass: driven simply), the
// vehicles.
const char *pathText = R"(SIMISA@@@@@@@@@@JINX0P0t______

Serial ( 1 )
TrackPDPs (
	TrackPDP ( 0 0 100 0 0 2 0 )
	TrackPDP ( 0 0 1900 0 0 2 0 )
)
TrackPath (
	TrPathName ( %1 )
	Name ( "%1" )
	TrPathStart ( "A" )
	TrPathEnd ( "B" )
	TrPathNodes ( 2
		TrPathNode ( 00000000 1 4294967295 0 )
		TrPathNode ( 00000000 4294967295 4294967295 1 )
	)
)
)";

const char *consistText = R"(SIMISA@@@@@@@@@@JINX0D0t______

Train (
	TrainCfg ( "Two"
		Name ( "Two" )
		Serial ( 1 )
		MaxVelocity ( 20 0.5 )
		NextWagonUID ( 2 )
		Durability ( 1 )
		Engine (
			UiD ( 0 )
			EngineData ( loco TEST )
		)
		Wagon (
			UiD ( 1 )
			WagonData ( car TEST )
		)
	)
)
)";

// What a timetable says, as one text: its description, stations and
// their commands, every train's cells as read and what they say (a train
// static by its column's head named after its column, which moves: not its
// name).
QString fingerprint(const OrTimetable &t) {
    QStringList out{t.description};
    const auto commands = [](const QVector<OrTimetable::Command> &list) {
        QStringList texts;
        for (const OrTimetable::Command &c : list)
            texts << c.text;
        return texts.join(" | ");
    };
    for (const OrTimetable::Station &station : t.stations)
        out << "station " + station.name + " [" + commands(station.commands) + "]";
    for (const OrTimetable::Train &train : t.trains) {
        out << QString("train %1 static %2 comment %3 path %4 (%5) consist %6 start %7 (%8) [%9] notes [%10] "
                       "dispose [%11] speed %12 (%13) delay %14 briefing %15")
                   .arg(train.header.startsWith('$') ? QString("(static)") : train.name).arg(train.isStatic).arg(train.comment, train.path, train.pathText, train.consist,
                                                             train.start).arg(train.startTime)
                   .arg(commands(train.startCommands), commands(train.notes), commands(train.dispose))
                   .arg(train.speed).arg(train.speedText, train.restartDelay, train.briefing);
        for (int f = 0; f < TrainFields::Count; ++f)
            if (!train.fields[f].isEmpty())
                out << QString("  field %1=%2").arg(TrainFields::key(f), train.fields[f]);
        for (auto it = train.extra.cbegin(); it != train.extra.cend(); ++it)
            out << "  extra " + it.key() + "=" + it.value();
        if (!train.cars.isEmpty())
            out << "  cars " + train.cars;
        for (const OrTimetable::Stop &stop : train.stops)
            out << QString("  stop %1 %2-%3 P%4 %5%6 [%7] %8")
                       .arg(t.stations[stop.station].name).arg(stop.timing.arrival).arg(stop.timing.departure)
                       .arg(stop.timing.passing).arg(stop.timing.early).arg(stop.timing.request)
                       .arg(commands(stop.commands), stop.text);
    }
    return out.join("\n");
}

const char *vehicleText = R"(SIMISA@@@@@@@@@@JINX0D0t______

Wagon ( %1
	Type ( %2 )
	Size ( 3m 4m 20m )
	WagonShape ( missing.s )
)
)";

}

int TsreTests::runTimetableReadSuite(bool verbose) {
    int passed = 0, failed = 0;
    const auto check = [&](bool value, const QString &name) {
        if (value) { ++passed; if (verbose) qInfo().noquote() << "[tests:timetable-read] PASS" << name; }
        else { ++failed; qWarning().noquote() << "[tests:timetable-read] FAIL" << name; }
    };
    QTemporaryDir dir;
    check(dir.isValid(), "a scratch folder");

    // The rows and columns Open Rails knows, in UTF-16 with ';' (as
    // PRUDNIK's): a description, a static train, consists of several parts,
    // start commands with qualifiers, notes, dispose, a speed row in km/h,
    // station commands, every kind of timing, a continuation column and a
    // continuation row.
    const QStringList rows = {
        ";#comment;T1;;$static;T2;T3",
        "#comment;Test timetable;;;;;",
        "#path /binary;;p1;;ps;p2;p3",
        "#consist;;c1 + c2 $reverse;;cs;<a+b>$reverse + c3;c1",
        "#start;;05:00 $create=04:30 /ahead=T2;;;05:10:30;06:00 $next",
        "#note;;$acc=2 $dec=1.5;;;$follow=T1 /maxdelay=5;",
        "#dispose;;$static $triggers=T2;;;$forms=T3 /runround=rr /rrtime=07:00;",
        "#speedkph;;$max=90;;;;",
        "#briefing;;one<br>two;;;;",
        "A $hold $nowaitsignal;;05:10-05:12;$closeupsignal;;05P20;x",
        "B;;05:30;;;05*30;06x40",
        ";;$forcewait;;;;",
        "#bogus;;;;;;",
        "C;;bad;;;12:00;",
    };
    const QString text = rows.join("\r\n") + "\r\n";
    const QString utf16 = dir.filePath("test.timetable-or");
    writeFile(utf16, text, Encoding::Utf16);
    OrTimetable t;
    const bool loaded = t.load(utf16);
    check(loaded && t.separator == ';' && t.description == "Test timetable", "read in UTF-16 with ';': the description");
    check(t.trains.size() == 4 && t.stations.size() == 3, QString("4 trains, 3 stations (%1, %2)").arg(t.trains.size()).arg(t.stations.size()));
    const OrTimetable::Train *t1 = t.trainNamed("t1") >= 0 ? &t.trains[t.trainNamed("t1")] : nullptr;
    check(t1 != nullptr && t1->path == "p1" && t1->consists.size() == 2 && t1->consists[0].name == "c1"
              && !t1->consists[0].reverse && t1->consists[1].name == "c2" && t1->consists[1].reverse,
          "a consist of two parts, the second reversed");
    check(t1 != nullptr && t1->startTime == 5 * 3600 && t1->startCommands.size() == 1 && t1->startCommands[0].name == "create"
              && t1->startCommands[0].values == QStringList({"04:30"}) && t1->startCommands[0].qualifier("ahead") == QStringList({"t2"}),
          "the start time and $create=04:30 /ahead=T2");
    check(t1 != nullptr && t1->notes.size() == 2 && t1->notes[0].name == "acc" && t1->notes[1].values == QStringList({"1.5"}),
          "notes: $acc and $dec with their values");
    check(t1 != nullptr && t1->dispose.size() == 2 && t1->dispose[1].name == "triggers" && t1->dispose[1].values == QStringList({"t2"}),
          "dispose: $static $triggers=T2");
    check(t1 != nullptr && std::fabs(t1->speed - 25.0f) < 1e-3f && t1->briefing == "one\ntwo", "the speed row in km/h (90 = 25 m/s); the briefing's breaks");
    // The continuation column after T1 adds to its cells.
    const OrTimetable::Stop *atA = t1 != nullptr ? t1->stopAt(0) : nullptr;
    check(atA != nullptr && atA->timing.arrival == 5 * 3600 + 600 && atA->timing.departure == 5 * 3600 + 720
              && atA->commands.size() == 1 && atA->commands[0].name == "closeupsignal",
          "a stop's arrival and departure; a continuation column's command added to it");
    check(t.stations.size() == 3 && t.stations[0].name == "A" && t.stations[0].commands.size() == 2
              && t.stations[0].commands[0].name == "hold" && t.stations[0].commands[1].name == "nowaitsignal",
          "a station's commands");
    const OrTimetable::Stop *atB = t1 != nullptr ? t1->stopAt(1) : nullptr;
    check(atB != nullptr && atB->timing.arrival == 5 * 3600 + 1800 && atB->timing.departure == atB->timing.arrival
              && atB->commands.size() == 1 && atB->commands[0].name == "forcewait",
          "one time: arrival and departure; a continuation row's command added to the stop");
    const OrTimetable::Train *s = t.trains.size() > 1 ? &t.trains[1] : nullptr;
    check(s != nullptr && s->isStatic && s->name == "S4" && s->start == "$static" && s->path == "ps",
          QString("a train named $static: static, named after its column (%1)").arg(s != nullptr ? s->name : QString()));
    // Its name stays when TSRE writes the file again in its own layout (T1's
    // continuation column merged): it is named after the column it has
    // there (the user, 2026-11-20). Without station commands that is S3,
    // where the file read has it in column 4.
    {
        QStringList plain = rows;
        plain[9] = "A;;05:10-05:12;$closeupsignal;;05P20;x";
        OrTimetable first, again;
        first.loadText(plain.join("\r\n") + "\r\n");
        again.loadText(first.toText());
        const QString read = first.trains.size() > 1 ? first.trains[1].name : QString();
        const QString reread = again.trains.size() > 1 ? again.trains[1].name : QString();
        check(read == "S3" && reread == "S3" && again.trains.size() == first.trains.size() && first.toText().contains(";$static;"),
              QString("an unnamed static named after its column in TSRE's layout: saved as $static, the same name read "
                      "again (%1, %2)").arg(read, reread));
    }
    const OrTimetable::Train *t2 = t.trainNamed("T2") >= 0 ? &t.trains[t.trainNamed("T2")] : nullptr;
    check(t2 != nullptr && t2->path == "p2" && t2->startTime == 5 * 3600 + 630 && t2->consists.size() == 2
              && t2->consists[0].name == "a+b" && t2->consists[0].reverse && t2->consists[1].name == "c3",
          "a start with seconds; <a+b>$reverse + c3");
    const OrTimetable::Stop *passA = t2 != nullptr ? t2->stopAt(0) : nullptr;
    const OrTimetable::Stop *earlyB = t2 != nullptr ? t2->stopAt(1) : nullptr;
    check(passA != nullptr && passA->timing.passing == 5 * 3600 + 1200 && passA->timing.arrival < 0
              && earlyB != nullptr && earlyB->timing.early && earlyB->timing.arrival == 5 * 3600 + 1800,
          "a passing time (05P20) and may depart early (05*30)");
    const OrTimetable::Train *t3 = t.trainNamed("T3") >= 0 ? &t.trains[t.trainNamed("T3")] : nullptr;
    const OrTimetable::Stop *requestA = t3 != nullptr ? t3->stopAt(0) : nullptr;
    const OrTimetable::Stop *requestB = t3 != nullptr ? t3->stopAt(1) : nullptr;
    check(requestA != nullptr && requestA->timing.request && requestA->timing.arrival < 0 && requestB != nullptr
              && requestB->timing.request && requestB->timing.arrival == 6 * 3600 + 2400
              && t3->startCommands.size() == 1 && t3->startCommands[0].name == "next",
          "request stops (x, 06x40); $next");
    check(t.problems.size() == 2 && t.problems[0].contains("#bogus") && t.problems[1].contains("bad"),
          "an unknown row and a timing that is no time reported: " + t.problems.join("; "));

    // UTF-8 with ',' and with a tab (and its byte order mark).
    {
        const QString comma = dir.filePath("comma.timetable_or");
        writeFile(comma, ",X,Y\n#path,px,py\n#consist,cx,cy\n#start,07:00,08:00\nA,07:10,08:10\n", Encoding::Utf8);
        OrTimetable c;
        const QString tab = dir.filePath("tab.timetable-or");
        writeFile(tab, "\tX\n#path\tpx\n#consist\tcx\n#start\t07:00\nA\t07:10\n", Encoding::Utf8Bom);
        OrTimetable d;
        check(c.load(comma) && c.separator == ',' && c.trains.size() == 2 && c.trains[1].stops.size() == 1
                  && d.load(tab) && d.separator == '\t' && d.trains.size() == 1,
              "UTF-8 with ',', and with a tab after a byte order mark");
        const QString wrong = dir.filePath("wrong.timetable-or");
        writeFile(wrong, "X;Y\n", Encoding::Utf8);
        OrTimetable w;
        const bool read = w.load(wrong);
        check(!read && !w.problems.isEmpty(), "a first cell not empty: not a timetable (" + w.problems.join("; ") + ")");
    }

    // TSRE's rows (displays task scripting 02): #tsre.extra.<key>, its key
    // in lower case (as Open Rails reads a row's first cell) and cut at a
    // '/', a continuation column's cell joined, an empty cell no value; a
    // key that is no key, a key again and another #tsre. row reported;
    // written in their order, read back the same; a copied train's kept.
    // TSRE's fields (step 10): #tsre.<field>, a field again reported, a
    // field's row written back empty too.
    {
        OrTimetable e;
        e.loadText(";;T1;;T2\n#path;;p1;;p2\n#consist;;c1;;c2\n#start;;05:00;;06:00\n"
                   "#TSRE.Category;;IR;;TLK\n#tsre.number;;46140;;\n#tsre.line;;;;\n#tsre.number;;9;;\n"
                   "#tsre.extra.number;;46140;;\n#tsre.extra.Name /x;;SZYNDZIELNIA;bis;Odra\n"
                   "#tsre.extra.speed-limit;;1;;\n#tsre.extra.number;;2;;\n#tsre.colour;;red;;\nA;;05:10;;06:10\n");
        const OrTimetable::Train *e1 = e.trains.size() == 2 ? &e.trains[0] : nullptr;
        const OrTimetable::Train *e2 = e.trains.size() == 2 ? &e.trains[1] : nullptr;
        check(e.extraKeys == QStringList({"number", "name"}) && e1 != nullptr && e1->extra.size() == 2
                  && e1->extra.value("number") == "46140" && e1->extra.value("name") == "SZYNDZIELNIA bis"
                  && e2 != nullptr && e2->extra.size() == 1 && e2->extra.value("name") == "Odra"
                  && e2->stops.size() == 1,
              "#tsre.extra.<key> rows: the keys in lower case, a continuation's cell joined, an empty cell none: "
                  + e.extraKeys.join(" ") + (e1 != nullptr ? " | " + e1->extra.value("name") : QString()));
        check(e1 != nullptr && e2 != nullptr && e1->fields[TrainFields::Category] == "IR"
                  && e1->fields[TrainFields::Number] == "46140" && e1->fields[TrainFields::Line].isEmpty()
                  && e2->fields[TrainFields::Category] == "TLK" && e2->fields[TrainFields::Number].isEmpty()
                  && e.fieldRows[TrainFields::Line] && !e.fieldRows[TrainFields::Name],
              "#tsre.<field> rows: TSRE's fields of each train, the rows read kept");
        check(e.problems.size() == 4 && e.problems[0].contains("#tsre.number") && e.problems[1].contains("speed-limit")
                  && e.problems[2].contains("#tsre.extra.number") && e.problems[3].contains("#tsre.colour"),
              "a field again, a key that is no key, a key again and a #tsre. row TSRE does not know reported: "
                  + e.problems.join("; "));
        const QString written = e.toText();
        OrTimetable back;
        back.loadText(written);
        const bool same = fingerprint(back) == fingerprint(e);
        const int copied = e.cloneTrain(0, "T1b");
        check(back.extraKeys == e.extraKeys && same && back.problems.isEmpty()
                  && written.contains("#tsre.extra.number;;46140;") && written.contains("#tsre.extra.name;;SZYNDZIELNIA bis;Odra")
                  && written.contains("#tsre.category;;IR;TLK") && written.contains("#tsre.line;;;")
                  && written.indexOf("#tsre.line") < written.indexOf("#tsre.extra.number")
                  && copied >= 0 && e.trains[copied].extra == e.trains[0].extra
                  && e.trains[copied].fields == e.trains[0].fields,
              "the rows written in their order and read back the same; a copied train's kept");
    }

    // Cars (task scripting 03): a #tsre.cars cell read, a bracket a
    // vehicle, the first word its number ("-" none, "*" the consist's), the
    // rest tags; written as read; text outside brackets, an empty bracket or
    // one not closed not read. The row read, a train's cell not read
    // reported, written back (empty too), a train's cell typed.
    {
        QVector<TrainCar> cars;
        const bool read = TrainCar::Parse(" [-] [272  A]\t[271 WR] [* B bike wheelchair] ", cars);
        check(read && cars.size() == 4 && cars[0].number.isEmpty() && !cars[0].consistNumber
                  && cars[1].number == "272" && cars[1].tags == "A" && cars[2].tags == "WR"
                  && cars[3].consistNumber && cars[3].tags == "B bike wheelchair"
                  && TrainCar::Text(cars) == "[-] [272 A] [271 WR] [* B bike wheelchair]",
              "#tsre.cars: a bracket a vehicle, its number and tags; written back: " + TrainCar::Text(cars));
        QVector<TrainCar> none;
        const bool empty = TrainCar::Parse("  ", none) && none.isEmpty();
        const bool outside = !TrainCar::Parse("[1 A] 2", none) && none.isEmpty();
        const bool open = !TrainCar::Parse("[1 A] [2", none) && !TrainCar::Parse("[1 [2]", none)
                && !TrainCar::Parse("[1] []", none);
        TrainCar typed;
        typed.number = " 1 2[";
        typed.tags = " A  [bike] ";
        check(empty && outside && open && TrainCar::Text({typed}) == "[12 A bike]",
              "an empty cell no cars; text outside, a bracket not closed, an empty one not read; typed words "
              "without spaces or brackets: " + TrainCar::Text({typed}));

        OrTimetable c;
        c.loadText(";;T1;T2;T3\n#path;;p1;p2;p3\n#consist;;c1;c2;c3\n#start;;05:00;06:00;07:00\n"
                   "#TSRE.Cars;;[-] [1 A] [2 B bike];;[1] 2\nA;;05:10;06:10;07:10\n");
        check(c.carsRow && c.trains.size() == 3 && c.trains[0].cars == "[-] [1 A] [2 B bike]"
                  && c.trains[1].cars.isEmpty() && c.problems.size() == 1 && c.problems[0].contains("T3"),
              "the #tsre.cars row read (its word in any case), a train's cell that does not read reported: "
                  + c.problems.join("; "));
        c.setTrainCars(1, "[-];\t[7 WR]");
        const QString written = c.toText();
        OrTimetable back;
        back.loadText(written);
        OrTimetable plain;
        plain.loadText(";;T1\n#path;;p1\n#consist;;c1\n#start;;05:00\n#tsre.cars;;\nA;;05:10\n");
        check(c.modified && c.trains[1].cars == "[-] [7 WR]" && written.contains("#tsre.cars;;[-] [1 A] [2 B bike];[-] [7 WR];[1] 2")
                  && fingerprint(back) == fingerprint(c) && plain.carsRow && plain.toText().contains("#tsre.cars;;\r\n"),
              "a train's cell typed (the separator and tabs made spaces, simplified), the row written and read back the same, "
              "an empty row kept: " + QString(written).replace("\r\n", " | "));
    }

    // The train data edited (the Timetable window): a field as typed (the
    // separator and tabs made spaces); keys added (not again, not one that is
    // no key), renamed with their values (not to a key there), removed with
    // them; a value cleared, one for no key not kept; the rows written.
    {
        OrTimetable d;
        d.loadText(";;T1;T2\n#path;;p1;p2\n#consist;;c1;c2\n#start;;05:00;06:00\n#tsre.extra.kind;;fast;\n"
                   "A;;05:10;06:10\n");
        d.modified = false;
        d.setTrainField(0, TrainFields::Name, "  SZYNDZIELNIA;\tbis ");
        const bool added = d.addExtraKey("platform") && !d.addExtraKey("kind") && !d.addExtraKey("two words");
        d.setTrainExtra(1, "platform", " 2 ");
        d.setTrainExtra(0, "kind", "");
        d.setTrainExtra(0, "nokey", "x");
        const bool renamed = d.renameExtraKey("platform", "track") && !d.renameExtraKey("track", "kind");
        const QString written = d.toText();
        d.removeExtraKey("kind");
        check(d.modified && added && renamed && d.trains[0].fields[TrainFields::Name] == "SZYNDZIELNIA bis"
                  && d.trains[0].extra.isEmpty() && d.trains[1].extra.value("track") == "2"
                  && d.extraKeys == QStringList{"track"} && written.contains("#tsre.name;;SZYNDZIELNIA bis;\r\n")
                  && written.contains("#tsre.extra.kind;;;\r\n") && written.contains("#tsre.extra.track;;;2\r\n")
                  && !written.contains("nokey") && !written.contains("platform"),
              "the train data edited: a field as typed, keys added, renamed and removed with their values: "
                  + QString(written).replace("\r\n", " | "));
    }

    // The writer (phase 6): written in TSRE's layout and read again, the
    // same timetable; edits written; saving keeps the original once.
    {
        OrTimetable again;
        const QString written = t.toText();
        check(again.loadText(written) && fingerprint(again) == fingerprint(t) && t.trains.size() == 4,
              "written in TSRE's layout and read again: the same timetable");
        OrTimetable edited = t;
        const int t1 = edited.trainNamed("T1");
        edited.setStartTime(t1, 5 * 3600 + 300);
        edited.setStopTimes(t1, 0, 5 * 3600 + 660, 5 * 3600 + 900);
        OrTimetable back;
        back.loadText(edited.toText());
        const int b1 = back.trainNamed("T1");
        check(edited.modified && b1 >= 0 && back.trains[b1].startTime == 5 * 3600 + 300
                  && back.trains[b1].startCommands.size() == 1 && back.trains[b1].stops[0].timing.arrival == 5 * 3600 + 660
                  && back.trains[b1].stops[0].timing.departure == 5 * 3600 + 900 && back.trains[b1].stops[0].commands.size() == 1
                  && back.trains[b1].stops[0].text == "05:11-05:15 $closeupsignal",
              "edits written: T1's start 05:05 ($create kept), its stop at A 05:11-05:15: " + edited.trains[t1].start);
        const QString copy = dir.filePath("copy.timetable-or");
        QFile::copy(utf16, copy);
        QFile original(utf16);
        original.open(QIODevice::ReadOnly);
        const QByteArray bytes = original.readAll();
        OrTimetable saved;
        saved.load(copy);
        saved.setStopTimes(saved.trainNamed("T2"), 0, 5 * 3600 + 1260, 5 * 3600 + 1260);
        QString error;
        const bool first = saved.save(&error);
        saved.save(&error);
        QFile kept(copy + ".original");
        kept.open(QIODevice::ReadOnly);
        OrTimetable reread;
        reread.load(copy);
        check(first && !saved.modified && kept.readAll() == bytes && fingerprint(reread) == fingerprint(saved),
              "saved: the original kept once as .original, the file read again the same " + error);
        // Phase 8: a station's command with a qualifier, in its next column
        // (Open Rails cuts the first cell at a '/'), written there; a
        // request stop and one it may leave early keep their marks when
        // edited (one time, the mark in place of the ':').
        OrTimetable marks;
        marks.loadText(";;T1\n#path;;p1\n#consist;;c1\n#start;;05:00\nA;$keepclear /rear=50;05:10\nB;;05x20\nC;;05*30\n");
        const QString markText = marks.toText();
        OrTimetable marksBack;
        marksBack.loadText(markText);
        const bool qualifierKept = marksBack.stations.size() == 3 && marksBack.stations[0].commands.size() == 1
                && marksBack.stations[0].commands[0].qualifier("rear") == QStringList({"50"})
                && fingerprint(marksBack) == fingerprint(marks) && !markText.split("\r\n").value(5).section(';', 0, 0).contains('/');
        marks.setStopTimes(0, 1, 5 * 3600 + 1500, 5 * 3600 + 1560);
        marks.setStopTimes(0, 2, -1, 5 * 3600 + 2100);
        OrTimetable edits;
        edits.loadText(marks.toText());
        const OrTimetable::Timing request = edits.trains.value(0).stops.value(1).timing;
        const OrTimetable::Timing early = edits.trains.value(0).stops.value(2).timing;
        check(qualifierKept && request.request && request.arrival == 5 * 3600 + 1500 && request.departure == request.arrival
                  && early.early && early.arrival == 5 * 3600 + 2100 && marks.trains[0].stops[1].text == "05x25"
                  && marks.trains[0].stops[2].text == "05*35",
              QString("a station's qualified command written in its column and read back (%1); request and early stops "
                      "edited keep their marks: %2, %3")
                  .arg(qualifierKept).arg(marks.trains[0].stops[1].text, marks.trains[0].stops[2].text));
        // Phase 8: commands edited, as typed (a first one without its '$';
        // a separator made a space), whether TSRE runs them or not: a
        // train's #start (its time kept), #note, #dispose (emptied), speed
        // row, a stop's, a station's; written and read back the same. A
        // train static by its column's head has no start cell to edit.
        OrTimetable typed = t;
        const int c1 = typed.trainNamed("T1");
        typed.setTrainCommands(c1, OrTimetable::TrainCommands::Start, "create=04:40 /ahead=T2");
        typed.setTrainCommands(c1, OrTimetable::TrainCommands::Note, "$acc=3;$wait=T2 /maxdelay=4");
        typed.setTrainCommands(c1, OrTimetable::TrainCommands::Dispose, "  ");
        typed.setTrainCommands(c1, OrTimetable::TrainCommands::Speed, "$max=72 $creep=5");
        typed.setStopCommands(c1, 0, "$hold $keepclear /rear=30");
        typed.setStationCommands(1, "$terminal");
        typed.setTrainCommands(1, OrTimetable::TrainCommands::Start, "$create");
        OrTimetable typedBack;
        typedBack.loadText(typed.toText());
        const int typedT1 = typedBack.trainNamed("T1");
        const OrTimetable::Train *typedTrain = typedT1 >= 0 ? &typedBack.trains[typedT1] : nullptr;
        check(typedTrain != nullptr && typedTrain->start == "05:00 $create=04:40 /ahead=T2" && typedTrain->startTime == 5 * 3600
                  && typedTrain->startCommands.value(0).qualifier("ahead") == QStringList({"t2"}) && typedTrain->notes.size() == 2
                  && typedTrain->notes[0].values == QStringList({"3"}) && typedTrain->notes[1].name == "wait"
                  && typedTrain->notes[1].qualifier("maxdelay") == QStringList({"4"}) && typedTrain->dispose.isEmpty()
                  && std::fabs(typedTrain->speed - 20.0f) < 1e-3f && typedTrain->speedCommands.size() == 2
                  && typedTrain->stops.value(0).commands.size() == 2 && typedTrain->stops[0].commands[1].qualifier("rear") == QStringList({"30"})
                  && typedTrain->stops[0].timing.arrival == 5 * 3600 + 600 && typedBack.stations.value(1).commands.size() == 1
                  && typedBack.stations[1].commands[0].name == "terminal" && typedBack.trains[1].start == "$static"
                  && typed.modified && fingerprint(typedBack) == fingerprint(typed),
              "commands edited (start, note, dispose, speed row, a stop's, a station's) written and read back the same: "
                  + (typedTrain != nullptr ? typedTrain->start + " | " + OrTimetable::CommandsText(typedTrain->notes) + " | "
                                             + typedTrain->speedText + " | " + typedTrain->stops.value(0).text
                                       : QString()));
    }

    // A timetable group: its name and timetables.
    {
        const QString list = dir.filePath("all.timetablelist-or");
        writeFile(list, "#All services\r\none.timetable-or\r\ntwo.timetable-or\r\n", Encoding::Utf8);
        OrTimetableGroup group;
        check(group.load(list) && group.name == "All services"
                  && group.timetables == QStringList({"one.timetable-or", "two.timetable-or"}),
              "a timetable group: its name and two timetables");
    }

    // The check: a path and a consist not there, a command not run yet, a
    // train referred to that is not in it. A path by the route's path names
    // as the simulation finds it (in any case; a cell naming the file, or
    // ending in a '.', is the path: Open Rails adds ".pat" where there is no
    // extension); a consist by its file's name as spelled (C2.con is not
    // c2: another case is for the content-case converter).
    {
        QDir root(dir.path());
        root.mkpath("route/PATHS");
        root.mkpath("TRAINS/CONSISTS");
        writeFile(dir.filePath("route/PATHS/p1.pat"), QString(pathText).arg("p1"), Encoding::Utf16);
        writeFile(dir.filePath("TRAINS/CONSISTS/c1.con"), "x", Encoding::Utf8);
        writeFile(dir.filePath("TRAINS/CONSISTS/C2.con"), "x", Encoding::Utf8);
        const int path = ActLib::AddPath(dir.filePath("route/PATHS"), "p1.pat");
        const QString file = dir.filePath("check.timetable-or");
        writeFile(file,
                  ";T1;T2;T3;T4\n#path;p1;p9;P1.pat;p1.\n#consist;c1;c1 + c9;c1;c2\n#start;05:00;06:00;07:00;08:00\n"
                  "#note;$attach=T1;$follow=T7\n",
                  Encoding::Utf8);
        OrTimetable c;
        c.load(file);
        const QVector<OrTimetableProblem> found
                = CheckTimetable(c, dir.filePath("route"), dir.filePath("TRAINS/CONSISTS"), nullptr);
        QStringList texts;
        for (const OrTimetableProblem &p : found)
            texts << p.train + ": " + p.text;
        // A filesystem that ignores letter case (Windows) finds C2.con for
        // c2 itself: the check holds where it does not (Linux).
        const bool caseIgnored = QFileInfo(dir.filePath("TRAINS/CONSISTS/c2.con")).isFile();
        check(found.size() == 5 && texts.join("\n").contains("path p9") && texts.join("\n").contains("consist c9")
                  && texts.join("\n").contains("T4: consist c2") && texts.join("\n").contains("$attach")
                  && texts.join("\n").contains("t7") && c.trains.size() == 4 && c.trains[2].pathName() == "P1"
                  && c.trains[3].pathName() == "p1",
              "the check (P1.pat and p1. the path p1, consist c2 not C2.con): " + texts.join("; ")
                  + (caseIgnored ? " (this filesystem ignores letter case, as Windows does: it finds C2.con for c2 "
                                   "itself; the check needs a case-sensitive one, as on Linux)"
                                 : ""));
        // Phase 8: what TSRE reads and does not run is reported too: a path
        // cell's command, qualifiers of commands it runs that it does not,
        // passing times, #restartdelay; a station's first cell after a '/'
        // (not read, nor by Open Rails). Request stops, leaving early,
        // `$create /ahead`, `$follow /maxdelay` run (not reported).
        const QString more = dir.filePath("more.timetable-or");
        writeFile(more,
                  ";T1;T2\n#path;p1 $endatlastsignal /reverse;p1\n#consist;c1;c1\n"
                  "#start;05:00 $create=04:30 /ahead=T2;06:00\n#note;$follow=T2 /maxdelay=5;\n"
                  "#dispose;$static /closeup;$triggers=T1 /runround=rr\n#restartdelay;$station /fix=10;\n"
                  "A;05x10;05*20\nB;05P30;06:30\nC /ignored;;\n",
                  Encoding::Utf8);
        OrTimetable m;
        m.load(more);
        QStringList moreTexts;
        for (const OrTimetableProblem &p : CheckTimetable(m, dir.filePath("route"), dir.filePath("TRAINS/CONSISTS"), nullptr))
            moreTexts << QString("%1%2: %3").arg(p.kind == OrTimetableProblem::Unsupported ? "~" : "", p.train, p.text);
        const QString all = moreTexts.join("\n");
        check(moreTexts.size() == 6 && all.contains("~T1: path: $endatlastsignal is not run")
                  && all.contains("~T1: dispose: $static runs, its /closeup")
                  && all.contains("~T2: dispose: $triggers runs, its /runround")
                  && all.contains("~T1: passing times (P) at B") && all.contains("~T1: #restartdelay")
                  && all.contains("'/ignored'") && !all.contains("/ahead") && !all.contains("/maxdelay"),
              "the check reports what TSRE does not run (qualifiers, P, #restartdelay, a path's command) and a "
              "station cell cut at '/': " + moreTexts.join("; "));
        ActLib::Paths[path] = nullptr;
    }

    // A timetable set as an activity (phase 2): its name the timetable's
    // description, its start the first running train's; its trains listed
    // as the editor and the simulation see an activity's, the one chosen
    // the player's.
    {
        const int id = ActLib::AddTimetableSet(dir.path(), "test.timetable-or");
        Activity *set = ActLib::TimetableSets.value(id);
        check(set != nullptr && set->isTimetables() && set->loaded == 1 && set->header != nullptr
                  && set->header->name == "Test timetable" && set->header->startTime[0] == 5
                  && set->header->startTime[1] == 0 && set->timetables.size() == 1 && !set->isUnSaved(),
              "a timetable set as an activity: its name and the first train's start (05:00)");
        if (set != nullptr) {
            set->playerTrain = "t2";
            const QVector<ActivityTrains::Train> trains = ActivityTrains::List(set);
            QStringList listed;
            for (const ActivityTrains::Train &train : trains)
                listed << QString("%1%2%3").arg(train.service, train.kind == ActivityTrains::Player ? "*" : "",
                                                train.staticTrain ? "(s)" : "");
            const ActivityTrains::Train *t1 = nullptr;
            for (const ActivityTrains::Train &train : trains)
                if (train.service == "T1")
                    t1 = &train;
            check(trains.size() == 4 && listed.join(" ") == "S4(s) T1 T2* T3" && t1 != nullptr
                      && t1->firstStop == "A 05:12:00" && t1->lastStop == "B 05:30:00" && t1->path == "p1",
                  "its trains in start order, the static one first, the chosen one the player's: " + listed.join(" "));
            check(t1 != nullptr && !t1->problems.isEmpty() && t1->problems.join(" ").contains("p1"),
                  "a train's problems from the check: " + (t1 != nullptr ? t1->problems.join("; ") : QString()));
            delete set;
            ActLib::TimetableSets.remove(id);
        }
        writeFile(dir.filePath("two.timetable-or"), ";X;Y\n#path;px;py\n#consist;cx;cy\n#start;04:10;04:20\n", Encoding::Utf8);
        writeFile(dir.filePath("both.timetablelist-or"), "#Both\ntest.timetable-or\ntwo.timetable-or\n", Encoding::Utf8);
        const int group = ActLib::AddTimetableSet(dir.path(), "both.timetablelist-or");
        Activity *both = ActLib::TimetableSets.value(group);
        check(both != nullptr && both->header->name == "Both" && both->timetables.size() == 2
                  && ActivityTrains::List(both).size() == 6 && both->header->startTime[0] == 4 && both->header->startTime[1] == 10,
              "a group as an activity: the trains of its two timetables, the first start 04:10");
        delete both;
        ActLib::TimetableSets.remove(group);
    }

    // The user's review: trains added, copied, removed, their path (the
    // cell's commands kept) and consist set, stops added and removed;
    // written and read back the same.
    {
        OrTimetable edited;
        edited.loadText(";#comment;A;$static\n"
                        "#path;;PA $endatlastsignal;PS\n"
                        "#consist;;CA;CS\n"
                        "#start;;06:00;\n"
                        "One;;06:10;\n"
                        "Two;;06:20;\n");
        edited.setTrainPath(0, "PB");
        edited.setTrainConsist(0, "CA + CB $reverse");
        const int fresh = edited.addTrain(0, "N", 7 * 3600);
        const int copy = edited.cloneTrain(2, "SC");
        const int stop = edited.addStop(fresh, 1, 7 * 3600 + 600, 7 * 3600 + 660);
        edited.addStop(0, 1, 6 * 3600 + 1200, -1);
        edited.removeStop(0, 0);
        OrTimetable back;
        back.loadText(edited.toText());
        const int a = back.trainNamed("A"), n = back.trainNamed("N"), sc = back.trainNamed("SC");
        check(fresh == 1 && copy == 3 && stop == 0 && back.trains.size() == 4 && a == 0 && n == 1 && sc == 3
                  && back.trains[a].path == "PB" && back.trains[a].pathText == "PB $endatlastsignal"
                  && back.trains[a].consists.size() == 2 && back.trains[a].consists[1].reverse
                  && back.trains[a].stops.size() == 1 && back.trains[a].stops[0].station == 1
                  && back.trains[n].startTime == 7 * 3600 && back.trains[n].stops.size() == 1
                  && back.trains[n].stops[0].timing.departure == 7 * 3600 + 660 && back.trains[sc].isStatic
                  && back.trains[sc].path == "PS" && back.trains[2].isStatic && back.trains[2].header == "$static",
              "trains added (N), copied (the unnamed static as SC, static), paths and consists set, stops added and "
              "removed: read back the same");
        edited.removeTrain(n);
        check(edited.trains.size() == 3 && edited.trainNamed("N") < 0, "a train removed");
    }

    // The command picker's catalogue: the manual's 48 (44 names: the speed
    // row's $attach and $detach, #dispose's $static and $pool apart), every
    // command TSRE runs there, each described; no name twice at one place;
    // every place has some.
    {
        const QStringList run = {"acc", "dec", "follow", "nowaitsignal", "create", "hold", "nohold", "forcehold",
                                 "static", "triggers", "closeupsignal", "extendplatformtosignal", "forcewait", "max",
                                 "waitsignal", "next", "terminal", "stoptime", "endstop", "restrictplatformtosignal",
                                 "keepclear", "req", "wait", "cruise", "maxdelay", "activate", "activated", "forms",
                                 "creep", "doo"};
        QStringList missing;
        for (const QString &name : run)
            if (!OrTimetableCommandRun(name))
                missing << name + " (not run)";
        QSet<QString> names;
        bool described = true;
        bool once = true;
        for (const OrCommandSpec &spec : OrCommandSpecs()) {
            names.insert(spec.name);
            described = described && !spec.description.isEmpty() && spec.places != 0;
            for (const OrCommandSpec::QualifierSpec &qualifier : spec.qualifiers)
                described = described && !qualifier.description.isEmpty();
            for (const OrCommandSpec &other : OrCommandSpecs())
                once = once && (&other == &spec || other.name != spec.name || (other.places & spec.places) == 0);
        }
        for (const QString &name : run)
            if (!names.contains(name))
                missing << name;
        bool places = true;
        for (int place : {OrCommandSpec::Start, OrCommandSpec::Note, OrCommandSpec::Dispose, OrCommandSpec::SpeedRow,
                          OrCommandSpec::Stop, OrCommandSpec::Station}) {
            int count = 0;
            for (const OrCommandSpec &spec : OrCommandSpecs())
                count += (spec.places & place) != 0;
            places = places && count > 0;
        }
        const OrCommandSpec *speedAttach = OrCommandSpecAt("attach", OrCommandSpec::SpeedRow);
        const OrCommandSpec *stopAttach = OrCommandSpecAt("attach", OrCommandSpec::Stop);
        check(missing.isEmpty() && described && once && places && names.size() == 44 && OrCommandSpecs().size() == 48
                  && speedAttach != nullptr
                  && stopAttach != nullptr && speedAttach->value == OrCommandSpec::Speed
                  && stopAttach->value == OrCommandSpec::Train
                  && OrCommandSpecAt("keepclear", OrCommandSpec::Station) == nullptr,
              QString("the command catalogue: %1 commands (%2 entries), every one TSRE runs, described; missing: %3")
                  .arg(names.size()).arg(OrCommandSpecs().size()).arg(missing.join(", ")));
    }

    // A train offered for Drive (task driving 02): a consist file's Engine
    // entry whose .eng is there, read without loading the consist or its
    // vehicles (Wagon blocks before it skipped).
    {
        const QString trainset = dir.filePath("TRAINSET");
        QDir().mkpath(trainset + "/LOCO");
        const QString header = "SIMISA@@@@@@@@@@JINX0D0t______\r\n\r\n";
        writeFile(trainset + "/LOCO/E1.eng", header + "Wagon ( E1\r\n\tType ( Engine )\r\n)\r\n", Encoding::Utf16);
        const auto consistFile = [&](const QString &name, const QString &vehicles) {
            const QString path = dir.filePath(name + ".con");
            writeFile(path, header + "Train (\r\n\tTrainCfg ( " + name + "\r\n\t\tName ( " + name
                                    + " )\r\n\t\tMaxVelocity ( 33.3 0.1 )\r\n" + vehicles + "\t)\r\n)\r\n",
                      Encoding::Utf16);
            return path;
        };
        const QString wagon = "\t\tWagon (\r\n\t\t\tWagonData ( W1 WAGONS )\r\n\t\t\tUiD ( 1 )\r\n\t\t)\r\n";
        const QString engine = consistFile("engine", wagon
                + "\t\tEngine (\r\n\t\t\tFlip ( )\r\n\t\t\tUiD ( 0 )\r\n\t\t\tEngineData ( E1 LOCO )\r\n\t\t)\r\n");
        const QString wagons = consistFile("wagons", wagon);
        const QString missing = consistFile("missing",
                "\t\tEngine (\r\n\t\t\tUiD ( 0 )\r\n\t\t\tEngineData ( E2 LOCO )\r\n\t\t)\r\n");
        QElapsedTimer timer;
        timer.start();
        const bool hasEngine = Sim::ConsistFileHasEngine(engine, trainset);
        check(hasEngine && !Sim::ConsistFileHasEngine(wagons, trainset)
                  && !Sim::ConsistFileHasEngine(missing, trainset)
                  && !Sim::ConsistFileHasEngine(dir.filePath("none.con"), trainset),
              QString("drivable: an engine whose .eng is there, after a wagon; not wagons alone, an engine missing, "
                      "a consist missing (%1 ms)").arg(timer.elapsed()));

        // A timetable train's cars (task scripting 03): its consists' Engine
        // and Wagon entries, their names and UiDs, a `$reverse`d one the
        // other way round, without loading them; none with a consist
        // missing. The cars given a #tsre.cars cell: numbers and tags, "*"
        // the consist's; another count or a cell not read leaves them.
        {
            const QString root = Game::root;
            Game::root = dir.path();
            QDir().mkpath(dir.filePath("TRAINS/CONSISTS"));
            QFile::copy(engine, dir.filePath("TRAINS/CONSISTS/engine.con"));
            QFile::copy(wagons, dir.filePath("TRAINS/CONSISTS/wagons.con"));
            OrTimetable cars;
            cars.loadText(";;T1;T2\n#path;;p1;p2\n#consist;;engine $reverse + wagons;engine + none\n#start;;05:00;06:00\n"
                          "A;;05:10;06:10\n");
            QVector<Sim::ConsistCar> listed, missingCars;
            const bool found = Sim::TimetableTrainCars(cars.trains[0], listed);
            const bool notFound = !Sim::TimetableTrainCars(cars.trains[1], missingCars) && missingCars.isEmpty();
            Game::root = root;
            QStringList names;
            for (const Sim::ConsistCar &car : listed)
                names << QString("%1:%2").arg(car.name).arg(car.uid);
            check(found && notFound && names.join(" ") == "E1:0 W1:1 W1:1",
                  "a timetable train's cars from its consist files, a reversed one the other way; none with one "
                  "missing: " + names.join(" "));
            std::vector<Sim::Vehicle> vehicles(3);
            for (size_t k = 0; k < vehicles.size(); ++k)
                vehicles[k].number = QString::number(k + 10);
            QString why;
            const bool given = Sim::GiveTrainCars(vehicles, "[-] [* WR] [7 B bike]", &why);
            std::vector<Sim::Vehicle> kept = vehicles;
            QString count, unread, empty;
            const bool other = !Sim::GiveTrainCars(kept, "[1] [2]", &count);
            const bool notRead = !Sim::GiveTrainCars(kept, "[1] [2] 3", &unread);
            const bool nothing = !Sim::GiveTrainCars(kept, "", &empty);
            check(given && why.isEmpty() && vehicles[0].number.isEmpty() && vehicles[1].number == "11"
                      && vehicles[1].tags == "WR" && vehicles[2].number == "7" && vehicles[2].tags == "B bike"
                      && other && count.contains("2 cars") && notRead && !unread.isEmpty() && nothing && empty.isEmpty()
                      && kept[2].number == "7",
                  "cars given numbers and tags, '*' the consist's; another count, a cell not read, an empty one "
                  "leave them: " + QStringList{count, unread}.join("; "));
        }

        // A consist's numbers (task scripting 03): Reverse, Up and Down keep
        // each car's UiD; a number set (the next new car's after it, not
        // below 0 or past 65535), another car's marked; written with its
        // cars and read back by their names.
        {
            Consist con;
            con.conName = "numbered";
            const QStringList names = {"E1", "W1", "W2"};
            const int uids[3] = {1, 10, 2};
            for (int k = 0; k < 3; ++k) {
                Consist::EngItem item;
                item.type = k == 0 ? 1 : 0;
                item.uid = uids[k];
                item.ename = names[k];
                item.epath = k == 0 ? "LOCO" : "WAGONS";
                con.engItems.push_back(item);
            }
            const auto numbers = [&con]() {
                QStringList out;
                for (const Consist::EngItem &item : con.engItems)
                    out << QString("%1:%2").arg(item.ename).arg(item.uid);
                return out.join(" ");
            };
            con.reverse();
            const QString reversed = numbers();
            con.select(1);
            con.moveLeftSelected();
            const QString up = numbers();
            con.moveRightSelected();
            const QString down = numbers();
            con.setNumber(0, 7);
            con.setNumber(1, 70000);
            con.setNumber(2, -1);
            const bool set = numbers() == "W2:7 W1:10 E1:1" && con.nextWagonUID >= 8;
            con.setNumber(1, 1);
            const bool repeated = con.numberRepeated(1) && con.numberRepeated(2) && !con.numberRepeated(0);
            QString text;
            QTextStream out(&text);
            con.save("", &out);
            out.flush();
            const QString root = Game::root;
            Game::root = dir.path();
            writeFile(dir.filePath("TRAINS/CONSISTS/numbered.con"),
                      "SIMISA@@@@@@@@@@JINX0D0t______\r\n\r\nTrain (\r\n" + text + ")\r\n", Encoding::Utf16);
            OrTimetable one;
            one.loadText(";;T1\n#path;;p1\n#consist;;numbered\n#start;;05:00\nA;;05:10\n");
            QVector<Sim::ConsistCar> back;
            Sim::TimetableTrainCars(one.trains[0], back);
            Game::root = root;
            QStringList written;
            for (const Sim::ConsistCar &car : back)
                written << QString("%1:%2").arg(car.name).arg(car.uid);
            check(reversed == "W2:2 W1:10 E1:1" && up == "W1:10 W2:2 E1:1" && down == reversed && set && repeated
                      && written.join(" ") == "W2:7 W1:1 E1:1",
                  "a consist's numbers kept by Reverse, Up and Down, one set, a repeated one marked, written: "
                      + QStringList{reversed, up, down, written.join(" ")}.join(" | "));
            // Renumbered from the front: from 0 (Renumber Cars), from 21
            // (Renumber Cars From...), the next new car's after the last;
            // past 65535 nothing changed.
            con.renumber();
            const QString fromZero = numbers();
            const bool next = con.nextWagonUID == 3;
            con.renumber(21);
            const QString from21 = numbers();
            const bool past = !con.renumber(65534) && numbers() == from21 && con.nextWagonUID == 24;
            check(fromZero == "W2:0 W1:1 E1:2" && next && from21 == "W2:21 W1:22 E1:23" && past,
                  "a consist renumbered from the front, from 0 and from 21; not past 65535: " + fromZero + " | " + from21);
        }

        // Read ahead (VehiclePreload): the consist's engine and wagon files
        // on workers, each taken once as Eng::load takes it, not for the
        // other OPENRAILS setting; one already loaded not read; cancelled,
        // dropped.
        QDir().mkpath(trainset + "/WAGONS");
        writeFile(trainset + "/WAGONS/W1.wag", header + "Wagon ( W1\r\n\tType ( Freight )\r\n)\r\n", Encoding::Utf16);
        VehiclePreload::start(&dir, {engine}, trainset, dir.path(), QString(), false, {});
        VehiclePreload::waitForDone(10000);
        const int held = VehiclePreload::held();
        const bool engineTaken = VehiclePreload::take(trainset + "/LOCO", "E1.eng", false) != nullptr;
        const bool takenOnce = VehiclePreload::take(trainset + "/LOCO", "E1.eng", false) == nullptr;
        const bool otherSetting = VehiclePreload::take(trainset + "/WAGONS", "W1.wag", true) == nullptr;
        VehiclePreload::cancel();
        const bool dropped = VehiclePreload::held() == 0;
        VehiclePreload::start(&dir, {engine}, trainset, dir.path(), QString(), false,
                              {ContentPath::key(trainset + "/LOCO/E1.eng")});
        VehiclePreload::waitForDone(10000);
        const int notLoaded = VehiclePreload::held();
        const bool wagonTaken = VehiclePreload::take(trainset + "/WAGONS", "W1.wag", false) != nullptr;
        VehiclePreload::cancel();
        check(held == 2 && engineTaken && takenOnce && otherSetting && dropped && notLoaded == 1 && wagonTaken,
              QString("read ahead: %1 held, the engine taken once, not for the other setting, dropped when cancelled; "
                      "with the engine loaded %2 held, the wagon taken").arg(held).arg(notLoaded));

        // Many vehicles with Lights read ahead at once: their blocks go into
        // one cache, which the workers inserting together crashed (a timetable
        // chosen, 2026-11-04). Twenty rounds of 300 wagons.
        QString lit;
        for (int i = 0; i < 300; ++i) {
            writeFile(trainset + QString("/WAGONS/L%1.wag").arg(i),
                      header + QString("Wagon ( L%1\r\n\tType ( Freight )\r\n\tLights ( 1\r\n\t\tLight ( Type ( 0 ) "
                                       "States ( 1 State ( LightColour ( ff0000ff ) Radius ( 1 ) ) ) )\r\n\t)\r\n)\r\n")
                                       .arg(i),
                      Encoding::Utf16);
            lit += QString("\t\tWagon (\r\n\t\t\tWagonData ( L%1 WAGONS )\r\n\t\t\tUiD ( %2 )\r\n\t\t)\r\n").arg(i).arg(i + 10);
        }
        const QString litConsist = consistFile("lit", lit);
        int litHeld = 0, litLights = 0;
        for (int round = 0; round < 20; ++round) {
            VehiclePreload::start(&dir, {litConsist}, trainset, dir.path(), QString(), false, {});
            VehiclePreload::waitForDone(30000);
            litHeld = VehiclePreload::held();
            litLights = 0;
            for (int i = 0; i < 300; ++i) {
                const auto read = VehiclePreload::take(trainset + "/WAGONS", QString("L%1.wag").arg(i), false);
                if (read != nullptr && read->lights != nullptr)
                    ++litLights;
            }
            VehiclePreload::cancel();
        }
        check(litHeld == 300 && litLights == 300,
              QString("read ahead with Lights, 300 wagons on workers 20 times: %1 held, %2 with their lights")
                      .arg(litHeld).arg(litLights));
    }

    qInfo().noquote() << QString("timetable-read: %1 passed, %2 failed").arg(passed).arg(failed);
    return failed == 0 ? 0 : 1;
}

int TsreTests::runTimetableRouteSuite(bool verbose) {
    const QString routeDirectory = Game::root + "/ROUTES/" + Game::route;
    const QDir sourceRoute(routeDirectory);
    // Its only TDB, else the one its TRK names.
    const QString databaseName = TsreTestRoute::databaseName();
    if (databaseName.isEmpty()) {
        qWarning() << "timetable-route requires a route with one TDB or the one its TRK names (--game-root, --route)";
        return 1;
    }
    int passed = 0, failed = 0;
    const auto check = [&](bool value, const QString &name) {
        if (value) { ++passed; if (verbose) qInfo().noquote() << "[tests:timetable-route] PASS" << name; }
        else { ++failed; qWarning().noquote() << "[tests:timetable-route] FAIL" << name; }
    };
    const QScopedValueRollback<QString> routeName(Game::routeName, databaseName);
    TSectionDAT sections(false, false);
    if (QFileInfo::exists(sourceRoute.filePath("tsection.dat")))
        sections.loadRoute(false);
    TDB database(&sections, false);
    database.loadTdb();
    if (!database.loaded)
        return 1;
    const QString folder = routeDirectory + "/ACTIVITIES/OPENRAILS";
    const QString consists = Game::root + "/TRAINS/CONSISTS";
    // The route's paths, as the editor loads them, for the check.
    const int firstPath = ActLib::jestpath;
    for (const QString &entry : QDir(routeDirectory + "/PATHS").entryList({"*.pat"}, QDir::Files))
        ActLib::AddPath(routeDirectory + "/PATHS", entry);
    QStringList files;
    for (const QString &entry : QDir(folder).entryList(QDir::Files))
        if (entry.endsWith(".timetable-or", Qt::CaseInsensitive) || entry.endsWith(".timetable_or", Qt::CaseInsensitive))
            files << entry;
    const auto forgetPaths = [&] {
        for (int id = firstPath; id < ActLib::jestpath; ++id)
            ActLib::Paths[id] = nullptr;
    };
    if (files.isEmpty()) {
        qInfo().noquote() << "[tests:timetable-route] the route has no Open Rails timetables";
        forgetPaths();
        return 0;
    }
    check(true, QString("%1 timetables in %2").arg(files.size()).arg(folder));
    for (const QString &name : files) {
        QElapsedTimer timer;
        timer.start();
        OrTimetable timetable;
        const bool loaded = timetable.load(folder + "/" + name);
        const qint64 ms = timer.elapsed();
        int statics = 0, stops = 0, speeds = 0;
        for (const OrTimetable::Train &train : timetable.trains) {
            statics += train.isStatic ? 1 : 0;
            stops += int(train.stops.size());
            speeds += train.speed > 0.0f ? 1 : 0;
        }
        check(loaded && !timetable.trains.isEmpty(),
              QString("%1 (%2) read in %3 ms: %4 trains (%5 static, %6 with a top speed), %7 stations, %8 stops; "
                      "%9 problems reading it")
                  .arg(name, timetable.description).arg(ms).arg(timetable.trains.size()).arg(statics).arg(speeds)
                  .arg(timetable.stations.size()).arg(stops).arg(timetable.problems.size()));
        // Written in TSRE's layout (phase 6) and read again: the same
        // timetable. TSRE_TIMETABLE_WRITE=<folder>: also written there (for
        // Open Rails; never into the route).
        {
            OrTimetable again;
            const QString written = timetable.toText();
            check(again.loadText(written) && fingerprint(again) == fingerprint(timetable),
                  QString("%1 written in TSRE's layout and read again: the same timetable (%2 KiB)")
                      .arg(name).arg(written.toUtf8().size() / 1024));
            const QString out = qEnvironmentVariable("TSRE_TIMETABLE_WRITE");
            if (!out.isEmpty() && !QFileInfo(out).absoluteFilePath().startsWith(QFileInfo(routeDirectory).absoluteFilePath())) {
                OrTimetable copy = timetable;
                copy.file = out + "/" + name;
                QString error;
                check(copy.save(&error), "written to " + copy.file + " " + error);
            }
        }
        const QVector<OrTimetableProblem> problems = CheckTimetable(timetable, routeDirectory, consists, &database);
        // What the check found, by kind (the text up to its first name).
        QMap<QString, int> kinds;
        for (const OrTimetableProblem &p : problems) {
            QString kind = p.text;
            kind.replace(QRegularExpression("\\$[a-z_]+ is not run"), "$… is not run");
            kinds[kind.section(' ', 0, 0) + " … " + kind.section(' ', -3)]++;
        }
        qInfo().noquote() << "[timetable]" << name << "|" << problems.size() << "problems";
        for (auto it = kinds.begin(); it != kinds.end(); ++it)
            qInfo().noquote() << "[timetable]   " << it.value() << "×" << it.key();
        if (verbose)
            for (const OrTimetableProblem &p : problems)
                qInfo().noquote() << "[timetable]     " << (p.train.isEmpty() ? QString("-") : p.train) << ":" << p.text;
        // The user's review: what the Timetable window's stops lists show,
        // the trains' stations along their paths: those the timetable does
        // not have, the stops not on a train's path, at no platform.
        {
            const QScopedValueRollback<TDB *> trackDB(Game::trackDB, &database);
            QElapsedTimer along;
            along.start();
            QStringList keys;
            for (const OrTimetable::Station &station : timetable.stations)
                keys << station.key;
            QSet<QString> routeStations;
            for (const auto &entry : database.trackItems)
                if (entry.second != nullptr && entry.second->type == "platformitem")
                    routeStations.insert(entry.second->stationName.trimmed().toLower());
            QMap<QString, int> missing;
            QMap<QString, int> offPath;
            int trains = 0, listed = 0, nowhere = 0;
            for (const OrTimetable::Train &train : timetable.trains) {
                Path *path = ActLib::GetPathByName(train.pathName(), routeDirectory);
                if (path == nullptr)
                    continue;
                ++trains;
                QSet<QString> onPath;
                for (const Sim::PathStation &station : Sim::TimetablePathStations(&database, path, keys)) {
                    onPath.insert(station.key);
                    ++listed;
                    if (!keys.contains(station.key))
                        missing[station.name]++;
                }
                for (const OrTimetable::Stop &stop : train.stops) {
                    const QString key = timetable.stations[stop.station].key;
                    if (!routeStations.contains(key))
                        ++nowhere;
                    else if (!onPath.contains(key))
                        offPath[train.name + " at " + timetable.stations[stop.station].name]++;
                }
            }
            QStringList most;
            for (auto it = missing.begin(); it != missing.end(); ++it)
                most << QString("%1 (%2)").arg(it.key()).arg(it.value());
            qInfo().noquote() << "[timetable] stops lists:" << trains << "trains," << listed
                              << "stations along their paths in" << along.elapsed() << "ms;" << missing.size()
                              << "stations not in the timetable:" << most.join(", ") << ";" << offPath.size()
                              << "stops not on the path:" << QStringList(offPath.keys()).mid(0, 20).join(", ") << ";"
                              << nowhere << "stops at no platform";
        }
    }
    forgetPaths();
    qInfo().noquote() << QString("timetable-route: %1 passed, %2 failed").arg(passed).arg(failed);
    return failed == 0 ? 0 : 1;
}

int TsreTests::runTimetableTrainsSuite(bool verbose) {
    int passed = 0, failed = 0;
    const auto check = [&](bool value, const QString &name) {
        if (value) { ++passed; if (verbose) qInfo().noquote() << "[tests:timetable-trains] PASS" << name; }
        else { ++failed; qWarning().noquote() << "[tests:timetable-trains] FAIL" << name; }
    };

    // Three 2 km lines (tests/TrackLayoutSupport). Line 10: platforms
    // Alpha (100-300 m), Beta (1000-1200), Gamma (1700-1900); T1's path
    // P1 from 350 m to 1950 m, so Alpha is behind its start. Line 30: T2's
    // path P2 from 100 to 800 m, platform Delta beyond its end (1000-1200),
    // the static train's path P4 from 1500 m. Line 50: platform Epsilon
    // (100-300) behind T3's path P3 from 400 m, a signal between at 330 m.
    // Line 70: platform Zeta (1000-1200), T5's path P5 from 400 m reversing
    // inside it at 1100 m, back to 500 m. Line 90: platform Eta (100-300),
    // T6's path P6 from 120 m, inside it. Line 110: platform Theta
    // (1000-1200), T7's path P7 from 400 m ending inside it at 1100 m.
    QTemporaryDir temp;
    const QString routePath = temp.path() + "/ROUTES/R";
    const QString folder = routePath + "/ACTIVITIES/OPENRAILS";
    QDir().mkpath(folder);
    QDir().mkpath(routePath + "/PATHS");
    QDir().mkpath(temp.path() + "/TRAINS/CONSISTS");
    QDir().mkpath(temp.path() + "/TRAINS/TRAINSET/TEST");
    bool written = true;
    for (const QString &name : {"P1", "P2", "P3", "P4", "P5", "P6", "P7"})
        written = written && writeFile(routePath + "/PATHS/" + name + ".pat", QString(pathText).arg(name), Encoding::Utf16);
    written = written && writeFile(temp.path() + "/TRAINS/CONSISTS/Two.con", consistText, Encoding::Utf16)
            && writeFile(temp.path() + "/TRAINS/TRAINSET/TEST/loco.eng", QString(vehicleText).arg("loco", "Engine"),
                         Encoding::Utf16)
            && writeFile(temp.path() + "/TRAINS/TRAINSET/TEST/car.wag", QString(vehicleText).arg("car", "Carriage"),
                         Encoding::Utf16);
    // The path cells name P1 by its file and P2 with a trailing '.' (Open
    // Rails reads both); the stops: Alpha a departure only, Beta booked
    // 2 minutes, Gamma one time.
    written = written && writeFile(folder + "/test.timetable-or",
                                   ";T1;T2;T3;$static;T5;T6;T7\n"
                                   "#path;P1.pat;P2.;P3;P4;P5;P6;P7\n"
                                   "#consist;Two;Two;Two;Two;Two;Two;Two\n"
                                   "#start;08:00;08:00;08:00;;08:00;08:00;08:00\n"
                                   "#tsre.number;46140;;;;;;\n"
                                   "#tsre.extra.kind;aglo;;;;;;\n"
                                   "#tsre.cars;[-] [7 B bike];[1];;;;;\n"
                                   "Alpha;08:05;;;;;;\n"
                                   "Beta;08:10-08:12;;;;;;\n"
                                   "Gamma;08:20;;;;;;\n"
                                   "Delta;;08:06;;;;;\n"
                                   "Epsilon;;;08:01;;;;\n"
                                   "Zeta;;;;;08:04-08:06;;\n"
                                   "Nowhere;;08:30;;;;;\n"
                                   "Eta;;;;;;08:00-08:02;\n"
                                   "Theta;;;;;;;08:05\n",
                                   Encoding::Utf8);
    check(temp.isValid() && written, "write the test route");

    TestTrack::Layout layout;
    for (int k = 0; k < 4; ++k) {
        const int line = 10 + 20 * k;
        layout.end(2 * k + 1, line);
        layout.track(line, 2 * k + 1, 2 * k + 2, 200);
        layout.end(2 * k + 2, line);
    }
    // Lines 90 and 110: their ends 91, 92 and 111, 112 (not the lines' ids).
    for (const int line : {90, 110}) {
        layout.end(line + 1, line);
        layout.track(line, line + 1, line + 2, 200);
        layout.end(line + 2, line);
    }
    TestTrack::platform(layout, 10, 101, 100.0f, 300.0f, "Alpha");
    TestTrack::platform(layout, 10, 103, 1000.0f, 1200.0f, "Beta");
    TestTrack::platform(layout, 10, 105, 1700.0f, 1900.0f, "Gamma");
    // Omega: a platform T1 passes that the timetable does not have.
    TestTrack::platform(layout, 10, 107, 1400.0f, 1500.0f, "Omega");
    TestTrack::platform(layout, 30, 201, 1000.0f, 1200.0f, "Delta");
    TestTrack::platform(layout, 50, 301, 100.0f, 300.0f, "Epsilon");
    TestTrack::platform(layout, 70, 501, 1000.0f, 1200.0f, "Zeta");
    TestTrack::platform(layout, 90, 601, 100.0f, 300.0f, "Eta");
    TestTrack::platform(layout, 110, 701, 1000.0f, 1200.0f, "Theta");
    TestTrack::signalHead(layout, 50, 401, 330.0f, true, "Test");
    const QScopedValueRollback<QString> root(Game::root, temp.path());
    const QScopedValueRollback<QString> routeName(Game::route, "R");
    const QScopedValueRollback<TDB *> trackDB(Game::trackDB, &layout.db);
    EngLib engines;
    const QScopedValueRollback<EngLib *> engineLibrary(Game::currentEngLib, &engines);
    const int firstPath = ActLib::jestpath;
    const std::pair<const char *, std::pair<PathTrack::TrackPoint, PathTrack::TrackPoint>> laid[] = {
        {"P1.pat", {{10, 350.0f}, {10, 1950.0f}}}, {"P2.pat", {{30, 100.0f}, {30, 800.0f}}},
        {"P3.pat", {{50, 400.0f}, {50, 1500.0f}}}, {"P4.pat", {{30, 1500.0f}, {30, 1700.0f}}},
        {"P6.pat", {{90, 120.0f}, {90, 1500.0f}}}, {"P7.pat", {{110, 400.0f}, {110, 1100.0f}}}};
    for (const auto &[file, ends] : laid) {
        Path *path = ActLib::Paths.value(ActLib::AddPath(routePath + "/PATHS", file));
        if (path == nullptr)
            continue;
        PathTrack::Result made = PathTrack::startAt(&layout.db, ends.first);
        made = PathTrack::endAt(&layout.db, made.nodes, ends.second);
        path->apply(made.nodes);
    }
    if (Path *path = ActLib::Paths.value(ActLib::AddPath(routePath + "/PATHS", "P5.pat"))) {
        PathTrack::Result made = PathTrack::startAt(&layout.db, {70, 400.0f});
        made = PathTrack::reverseAt(&layout.db, made.nodes, {70, 1100.0f});
        made = PathTrack::endAt(&layout.db, made.nodes, {70, 500.0f});
        path->apply(made.nodes);
    }

    const int id = ActLib::AddTimetableSet(folder, "test.timetable-or");
    Activity *set = ActLib::TimetableSets.value(id);
    const auto geometry = std::make_shared<const Sim::TrackGeometry>(&layout.db);
    const auto network = std::make_shared<const Sim::TrackNetwork>(&layout.db, *geometry, nullptr, false);
    const std::shared_ptr<Sim::SimulationInput> input
            = set != nullptr ? Sim::MakeInput(set, &layout.db, 30.0f, geometry, network) : nullptr;
    const auto trainNamed = [&](const QString &name) -> const Sim::TrainPlan * {
        for (const Sim::TrainPlan &plan : input->trains)
            if (plan.service == name)
                return &plan;
        return nullptr;
    };
    check(input != nullptr && input->trains.size() == 6 && input->startTime == 8 * 3600,
          QString("the running trains made, the run from the first one's start (08:00): %1 trains; warnings: %2")
              .arg(input != nullptr ? int(input->trains.size()) : -1)
              .arg(input != nullptr ? input->warnings.join("; ") : QString()));
    if (input == nullptr || input->trains.size() != 6) {
        qInfo().noquote() << QString("timetable-trains: %1 passed, %2 failed").arg(passed).arg(failed);
        return 1;
    }
    const Sim::TrainPlan *t1 = trainNamed("T1");
    const Sim::TrainPlan *t2 = trainNamed("T2");
    const Sim::TrainPlan *t3 = trainNamed("T3");
    const Sim::TrainPlan *t5 = trainNamed("T5");
    const Sim::TrainPlan *t6 = trainNamed("T6");
    const Sim::TrainPlan *t7 = trainNamed("T7");
    check(t1 != nullptr && t2 != nullptr && t3 != nullptr && std::fabs(t1->length - 40.0) < 0.01
              && t1->startTime == 8 * 3600 && t1->traffic >= 0 && !t1->player,
          "each an AI train of the consist (40 m), from its start time");
    // The user's review: a timetable's trains named by their columns alone
    // (unique there), without the start time an activity's AI service takes.
    check(t1 != nullptr && t1->timetableTrain && Sim::TrainName(*input, t1->id) == "T1",
          "a timetable's train named by its column alone: " + (t1 != nullptr ? Sim::TrainName(*input, t1->id) : QString()));
    check(t1 != nullptr && t2 != nullptr && t1->fields[TrainFields::Number] == "46140" && t1->extra.value("kind") == "aglo"
              && t1->extra.size() == 1 && t2->fields.isEmpty() && t2->extra.isEmpty(),
          "a train's #tsre.<field> fields and #tsre.extra.<key> data in its plan (displays task scripting 02)");
    // Its cars (task scripting 03): T1's numbers and tags from #tsre.cars,
    // T2's cell for one car of two: its consist's UiDs, a warning.
    const auto carsOf = [](const Sim::TrainPlan *plan) {
        QStringList cars;
        if (plan != nullptr)
            for (const Sim::Vehicle &vehicle : plan->vehicles)
                cars << "[" + vehicle.number + (vehicle.tags.isEmpty() ? QString() : " " + vehicle.tags) + "]";
        return cars.join(" ");
    };
    check(carsOf(t1) == "[] [7 B bike]" && carsOf(t2) == "[0] [1]" && carsOf(t3) == "[0] [1]"
              && input->warnings.join("\n").contains("T2: #tsre.cars has 1 cars, the train 2"),
          "the cars' numbers and tags from #tsre.cars, else the consist's UiDs (task scripting 03): " + carsOf(t1) + "; "
              + carsOf(t2));
    // T1: Alpha behind its path's start, in the same track section: the
    // train is at that station from its start (Open Rails); Beta's booked
    // dwell under the platform's least waiting time (180 s); Gamma's one
    // time, the least waiting time. No stop holds its exit signal (Open
    // Rails' timetable mode, without `$hold`).
    QStringList stops;
    if (t1 != nullptr)
        for (const Sim::StopPlan &stop : t1->stops)
            stops << QString("%1 %2-%3 %4s").arg(stop.platform).arg(stop.arrival).arg(stop.departure).arg(stop.boarding);
    check(t1 != nullptr && t1->stops.size() == 3 && t1->stops[0].platform == "Alpha" && t1->stops[0].part == 0
              && std::fabs(t1->stops[0].front - t1->startFront) < 0.01 && t1->stops[0].departure == 8 * 3600 + 300
              && t1->stops[1].platform == "Beta" && t1->stops[1].boarding == 120 && t1->stops[2].platform == "Gamma"
              && t1->stops[2].boarding == 180
              && std::none_of(t1->stops.begin(), t1->stops.end(), [](const Sim::StopPlan &stop) { return stop.holdsExit; }),
          "T1: at Alpha (behind its start) from its start, then Beta and Gamma: " + stops.join(", "));
    // T2: Delta beyond its path's end: it runs on to the platform's far
    // end and stops on it.
    check(t2 != nullptr && t2->stops.size() == 1 && t2->stops[0].platform == "Delta" && t2->route.parts.size() == 1
              && std::fabs(t2->route.parts.back().length() - t2->stops[0].platformEnd) < 0.01
              && std::fabs(t2->stops[0].platformEnd - t2->stops[0].platformStart - 200.0) < 0.01
              && std::fabs(t2->stops[0].front - (t2->stops[0].platformEnd - 80.0)) < 0.01,
          QString("T2 (path P2.): on to Delta beyond its path's end, centred on it (route %1 m, front %2)")
              .arg(t2 != nullptr ? t2->route.parts.back().length() : -1.0, 0, 'f', 1)
              .arg(t2 != nullptr && !t2->stops.empty() ? t2->stops[0].front : -1.0, 0, 'f', 1));
    // Their doors (task shapes 12): each stop refers to an item of its
    // platform, as an activity's stop does (Open Rails' timetable trains
    // open none; ours on the platform's side).
    const auto platformOf = [&layout](int id) -> QString {
        const auto it = layout.db.trackItems.find(id);
        return it != layout.db.trackItems.end() && it->second != nullptr && it->second->platformTrItemData != nullptr
                ? it->second->stationName : QString();
    };
    bool doors = t1 != nullptr && t2 != nullptr;
    QStringList doorItems;
    for (const Sim::TrainPlan *plan : {t1, t2})
        if (plan != nullptr)
            for (const Sim::StopPlan &stop : plan->stops) {
                doors = doors && platformOf(stop.platformItem).compare(stop.platform, Qt::CaseInsensitive) == 0;
                doorItems << QString("%1 %2").arg(stop.platform).arg(stop.platformItem);
            }
    check(doors, "T1's and T2's stops refer to their platforms' items, for the doors: " + doorItems.join(", "));
    // T3: Epsilon behind its start with a signal between: another track
    // section, not on its route.
    check(t3 != nullptr && t3->stops.empty() && input->warnings.join("\n").contains("T3: the stop at Epsilon is not on its path"),
          "T3: Epsilon behind a signal, not on its route: " + input->warnings.join("; "));
    // T5: Zeta, the platform its path reverses inside (one item before the
    // reversal, the other beyond): its stop before the reversal, centred on
    // the platform up to it (600-700 m along the path from its start, the
    // train 40 m).
    check(t5 != nullptr && t5->stops.size() == 1 && t5->stops[0].platform == "Zeta" && t5->stops[0].part == 0
              && t5->route.parts.size() == 2 && std::fabs(t5->stops[0].platformStart - t5->route.pathStart - 600.0) < 0.5
              && std::fabs(t5->stops[0].platformEnd - t5->route.pathStart - 700.0) < 0.5
              && std::fabs(t5->stops[0].front - t5->route.pathStart - 670.0) < 0.5,
          QString("T5: at Zeta, reversing inside it, on the part before the reversal (%1 to %2 m, front %3; "
                  "the path from %4 m, %5 parts)")
              .arg(t5 != nullptr && !t5->stops.empty() ? t5->stops[0].platformStart : -1.0, 0, 'f', 1)
              .arg(t5 != nullptr && !t5->stops.empty() ? t5->stops[0].platformEnd : -1.0, 0, 'f', 1)
              .arg(t5 != nullptr && !t5->stops.empty() ? t5->stops[0].front : -1.0, 0, 'f', 1)
              .arg(t5 != nullptr ? t5->route.pathStart : -1.0, 0, 'f', 1)
              .arg(t5 != nullptr ? int(t5->route.parts.size()) : -1));
    // T6: its path starts inside Eta (the pass meets only its far item,
    // the near one in the lead-in): the platform from 100 to 300 m, and
    // the train, its rear inside it, at Eta from its start (Open Rails'
    // CheckInitialStation; the user's report 2026-11-18, PRUDNIK's 1707 at
    // Nysa: centred on the far item alone, half the train stood beyond).
    check(t6 != nullptr && t6->stops.size() == 1 && t6->stops[0].platform == "Eta" && t6->stops[0].part == 0
              && std::fabs(t6->stops[0].platformStart - (t6->route.pathStart - 20.0)) < 0.5
              && std::fabs(t6->stops[0].platformEnd - (t6->route.pathStart + 180.0)) < 0.5
              && std::fabs(t6->stops[0].front - t6->startFront) < 0.01,
          QString("T6: at Eta from its start, its path starting inside it (%1 to %2 m, front %3, starting at %4)")
              .arg(t6 != nullptr && !t6->stops.empty() ? t6->stops[0].platformStart : -1.0, 0, 'f', 1)
              .arg(t6 != nullptr && !t6->stops.empty() ? t6->stops[0].platformEnd : -1.0, 0, 'f', 1)
              .arg(t6 != nullptr && !t6->stops.empty() ? t6->stops[0].front : -1.0, 0, 'f', 1)
              .arg(t6 != nullptr ? t6->startFront : -1.0, 0, 'f', 1));
    // T7: its path ends inside Theta (only its near item met): the
    // platform up to the route's end (Open Rails: the path not through the
    // station, to its last section's end), the stop centred on that.
    check(t7 != nullptr && t7->stops.size() == 1 && t7->stops[0].platform == "Theta"
              && std::fabs(t7->stops[0].platformStart - (t7->route.pathStart + 600.0)) < 0.5
              && std::fabs(t7->stops[0].platformEnd - t7->route.parts.back().length()) < 0.01
              && std::fabs(t7->stops[0].front - (t7->route.pathStart + 670.0)) < 0.5,
          QString("T7: at Theta, its path ending inside it (%1 to %2 m, front %3; the path from %4 m)")
              .arg(t7 != nullptr && !t7->stops.empty() ? t7->stops[0].platformStart : -1.0, 0, 'f', 1)
              .arg(t7 != nullptr && !t7->stops.empty() ? t7->stops[0].platformEnd : -1.0, 0, 'f', 1)
              .arg(t7 != nullptr && !t7->stops.empty() ? t7->stops[0].front : -1.0, 0, 'f', 1)
              .arg(t7 != nullptr ? t7->route.pathStart : -1.0, 0, 'f', 1));
    // The item each stop leaves its platform at, whose side the doors take
    // (task shapes 12): T1's Beta and Gamma passed through (104, 106); T6's
    // Eta, its path starting inside it (602, the item it meets); T7's
    // Theta, its path ending inside it (702, beyond its end, not 701 where
    // it enters: CMK's REG 23800 at Krakow Glowny opened its doors on the
    // track's side, the user's report 2026-11-25).
    const auto itemAt = [](const Sim::TrainPlan *plan, const QString &platform) {
        if (plan != nullptr)
            for (const Sim::StopPlan &stop : plan->stops)
                if (stop.platform == platform)
                    return stop.platformItem;
        return -1;
    };
    check(itemAt(t1, "Beta") == 104 && itemAt(t1, "Gamma") == 106 && itemAt(t6, "Eta") == 602
              && itemAt(t7, "Theta") == 702,
          QString("each stop at the item it leaves its platform at: Beta %1, Gamma %2, Eta %3, Theta %4 (path ending inside)")
              .arg(itemAt(t1, "Beta")).arg(itemAt(t1, "Gamma")).arg(itemAt(t6, "Eta")).arg(itemAt(t7, "Theta")));
    // The static train: a standing consist from its path's start.
    double from = 1e9, to = -1e9;
    for (const Sim::StaticConsist &standing : input->staticConsists)
        for (const Sim::RouteInterval &piece : standing.track) {
            from = std::min({from, double(piece.from), double(piece.to)});
            to = std::max({to, double(piece.from), double(piece.to)});
        }
    // Named after its column in TSRE's layout (a #comment column first):
    // S5, where this file, without one, has it in column 4.
    check(input->staticConsists.size() == 1 && input->staticConsists[0].name == "S5"
              && std::fabs(from - 1500.0) < 0.01 && std::fabs(to - 1540.0) < 0.01,
          QString("the static train stands from its path's start: %1 to %2 m").arg(from).arg(to));

    // The run: T1 leaves Alpha at its booked 08:05, stands at Beta to
    // 08:12; T2 stops at Delta.
    Sim::SimulationCore core(input);
    std::vector<Sim::TrainEvent> events;
    for (int k = 0; k < 25 * 60 * 10 && core.time() < 8 * 3600 + 25 * 60; ++k) {
        core.step(Sim::SimulationCore::MaxStep);
        for (const Sim::TrainEvent &e : core.takeEvents())
            events.push_back(e);
    }
    const auto at = [&](const Sim::TrainPlan *plan, Sim::TrainEvent::Kind kind, int index) {
        for (const Sim::TrainEvent &e : events)
            if (plan != nullptr && e.train == plan->id && e.kind == kind && e.index == index)
                return e.time;
        return -1.0;
    };
    const double leftAlpha = at(t1, Sim::TrainEvent::Departed, 0);
    const double atBeta = at(t1, Sim::TrainEvent::Arrived, 1), leftBeta = at(t1, Sim::TrainEvent::Departed, 1);
    check(at(t1, Sim::TrainEvent::Arrived, 0) >= 0.0 && std::fabs(leftAlpha - (8 * 3600 + 300)) <= 1.0 && atBeta > leftAlpha
              && std::fabs(leftBeta - (8 * 3600 + 720)) <= 1.0,
          QString("T1 leaves Alpha at %1 s and Beta at %2 s (booked 29100, 29520)").arg(leftAlpha).arg(leftBeta));
    bool t2Finished = false;
    for (const Sim::TrainEvent &e : events)
        t2Finished = t2Finished || (t2 != nullptr && e.train == t2->id && e.kind == Sim::TrainEvent::Finished);
    check(at(t2, Sim::TrainEvent::Arrived, 0) > 8 * 3600 && t2Finished,
          QString("T2 stops at Delta (%1 s) and ends there").arg(at(t2, Sim::TrainEvent::Arrived, 0)));
    bool t5Finished = false;
    for (const Sim::TrainEvent &e : events)
        t5Finished = t5Finished || (t5 != nullptr && e.train == t5->id && e.kind == Sim::TrainEvent::Finished);
    const double leftZeta = at(t5, Sim::TrainEvent::Departed, 0);
    check(at(t5, Sim::TrainEvent::Arrived, 0) > 8 * 3600 && std::fabs(leftZeta - (8 * 3600 + 360)) <= 1.0 && t5Finished,
          QString("T5 stops at Zeta, leaves at %1 s (booked 29160), reverses and ends").arg(leftZeta));

    // T6 stands at Eta from its start to its booked 08:02, without moving.
    const double atEta = at(t6, Sim::TrainEvent::Arrived, 0), leftEta = at(t6, Sim::TrainEvent::Departed, 0);
    check(atEta >= 8 * 3600 && atEta <= 8 * 3600 + 1.0 && std::fabs(leftEta - (8 * 3600 + 120)) <= 1.0,
          QString("T6 at Eta from %1 s, leaves at %2 s (booked 28920)").arg(atEta).arg(leftEta));
    check(at(t7, Sim::TrainEvent::Arrived, 0) > 8 * 3600,
          QString("T7 stops at Theta (%1 s)").arg(at(t7, Sim::TrainEvent::Arrived, 0)));

    // The user's review: the Timetable window's trains numbered as the
    // simulation numbers them (Follow and Jump To find the simulated
    // train so); the static train's consist made to stand at its path's
    // start, as loose consists are drawn.
    {
        QStringList wrong;
        const QVector<ActivityTrains::Train> listed = ActivityTrains::List(set);
        for (const Sim::TrainPlan &plan : input->trains)
            for (const ActivityTrains::Train &train : listed)
                if (train.service == plan.service && train.index != plan.traffic)
                    wrong << QString("%1 %2/%3").arg(train.service).arg(train.index).arg(plan.traffic);
        const std::vector<std::shared_ptr<Consist>> &statics = set->timetableStatics();
        check(wrong.isEmpty() && statics.size() == 1 && statics[0]->engItems.size() == 2
                  && statics[0]->displayName == "S5",
              "the listed trains numbered as simulated (" + wrong.join(", ") + "); the static S5's consist made");
    }

    // The user's review: what the run could not make is listed by Check
    // Activity as the last run's (the panel only counts it), a timetable
    // set's too.
    {
        Sim::EventResultStore::instance()->recordInput(set, input->warnings);
        ActivityCheckWindow window(nullptr);
        window.check(set);
        QTreeWidget *rows = window.findChild<QTreeWidget *>();
        QStringList listed;
        for (int i = 0; rows != nullptr && i < rows->topLevelItemCount(); ++i)
            if (rows->topLevelItem(i)->text(0) == "Last run"
                    && (rows->topLevelItem(i)->text(1).contains("Epsilon") || rows->topLevelItem(i)->text(1).contains("Nowhere")))
                listed << rows->topLevelItem(i)->text(1);
        check(listed.size() == 2, "Check Activity lists what the run could not make: " + listed.join("; "));
        Sim::EventResultStore::instance()->forgetAll();
    }

    // The user's review: a train's stations along its path, as its stops
    // are found (Alpha behind T1's start, Omega passed, not in the
    // timetable; Delta beyond T2's end; none for T3, Epsilon behind a
    // signal; Zeta, T5 reversing inside it).
    QStringList keys;
    for (const OrTimetable::Station &station : set->timetables[0]->stations)
        keys << station.key;
    const auto alongPath = [&](const QString &name) {
        QStringList out;
        for (const Sim::PathStation &station : Sim::TimetablePathStations(&layout.db, ActLib::GetPathByName(name, routePath), keys))
            out << station.name;
        return out.join(", ");
    };
    check(alongPath("P1") == "Alpha, Beta, Omega, Gamma" && alongPath("P2") == "Delta" && alongPath("P3").isEmpty()
              && alongPath("P5") == "Zeta",
          QString("the stations along the paths: P1 %1; P2 %2; P3 %3; P5 %4")
              .arg(alongPath("P1"), alongPath("P2"), alongPath("P3"), alongPath("P5")));
    // The Timetable window's stops list: T1's path's stations, Omega not
    // in the timetable (a time typed there adds it after Beta and the
    // stop); T3's Epsilon not on its path; T2's Nowhere at no platform.
    {
        OrTrainProperties panel;
        QTreeWidget *rows = panel.findChild<QTreeWidget *>("orTrainStops");
        OrTimetable &tt = *set->timetables[0];
        const auto shown = [&](const QString &train) {
            panel.showTrain(set, 0, tt.trainNamed(train), {});
            QStringList out;
            for (int i = 0; rows != nullptr && i < rows->topLevelItemCount(); ++i) {
                QTreeWidgetItem *item = rows->topLevelItem(i);
                const QColor tint = item->background(0).color();
                out << item->text(0) + (item->text(1).isEmpty() ? QString(" -") : QString())
                        + (item->font(0).italic() ? QString(" (new)") : QString())
                        + (item->background(0).style() == Qt::NoBrush ? QString()
                           : tint.green() > 100 ? QString(" (yellow)") : QString(" (red)"));
            }
            return out.join(", ");
        };
        const QString t1Rows = shown("T1"), t3Rows = shown("T3"), t2Rows = shown("T2");
        check(t1Rows == "Alpha, Beta, Omega - (new), Gamma" && t3Rows == "Epsilon (yellow)"
                  && t2Rows == "Delta, Nowhere (red)",
              QString("the stops lists: T1 %1; T3 %2; T2 %3").arg(t1Rows, t3Rows, t2Rows));
        // TSRE_ACTIVITY_UI_SHOTS: T1 with a stop off its path and one at
        // no platform as well, for a look.
        if (qEnvironmentVariableIsSet("TSRE_ACTIVITY_UI_SHOTS")) {
            const int t1Index = tt.trainNamed("T1");
            const int epsilon = tt.addStop(t1Index, 4, 8 * 3600 + 1500, -1);
            const int nowhere = tt.addStop(t1Index, 6, 8 * 3600 + 1800, -1);
            shown("T1");
            panel.resize(640, 640);
            rows->grab().save(qEnvironmentVariable("TSRE_ACTIVITY_UI_SHOTS") + "/timetable-or-path-stations.png");
            tt.removeStop(t1Index, nowhere);
            tt.removeStop(t1Index, epsilon);
            tt.modified = false;
        }
        shown("T1");
        for (int i = 0; rows != nullptr && i < rows->topLevelItemCount(); ++i)
            if (rows->topLevelItem(i)->text(0) == "Omega")
                rows->topLevelItem(i)->setText(1, "08:15");
        QApplication::processEvents();
        const int omega = tt.stations.size() > 2 ? 2 : -1;
        const OrTimetable::Train &one = tt.trains[tt.trainNamed("T1")];
        const OrTimetable::Train &two = tt.trains[tt.trainNamed("T2")];
        check(omega == 2 && tt.stations[2].name == "Omega" && tt.stations[3].name == "Gamma" && one.stops.size() == 4
                  && one.stops[2].station == 2 && one.stops[2].timing.arrival == 8 * 3600 + 900
                  && one.stops[3].station == 3 && two.stops[0].station == 4 && tt.stations[4].name == "Delta"
                  && shown("T1") == "Alpha, Beta, Omega, Gamma",
              "a time typed at Omega: the station added after Beta, T1 stops there, the other stops kept");
        Undo::UndoLast();
        check(set->timetables[0]->stations.size() == 9 && set->timetables[0]->stations[2].name == "Gamma",
              "undo: Omega not in the timetable again");
    }

    delete set;
    ActLib::TimetableSets.remove(id);
    for (int path = firstPath; path < ActLib::jestpath; ++path)
        ActLib::Paths[path] = nullptr;
    qInfo().noquote() << QString("timetable-trains: %1 passed, %2 failed").arg(passed).arg(failed);
    return failed == 0 ? 0 : 1;
}

namespace {

// A sigcfg.dat of one NORMAL signal type, STOP or CLEAR_2 (no script: the
// built-in rule, clear when cleared for a train into a clear block).
const char *commandSigCfg = R"(SIMISA@@@@@@@@@@JINX0G0t______

LightTextures ( 1
	LightTex ( "ltex" "SigLight.ace" 0 0 1 1 )
)
LightsTab ( 2
	LightsTabEntry ( "Red Light" colour ( 255 255 40 40 ) )
	LightsTabEntry ( "Green Light" colour ( 255 40 255 40 ) )
)
SignalTypes ( 2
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
	SignalType ( "Single"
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
		SignalNumClearAhead ( 1 )
	)
)
SignalShapes ( 0 )
ScriptFiles ( 0 )
)";

// Where a timetable's train reverses (task 08, phase 9). Line A (track 500,
// 400 m) to junction J, its stub S beyond (track 501, 500 m) with a signal
// 200 m in facing the way back, line B (track 502) the junction's other
// branch. RV and RF run from A's 100 m into S, reverse (the path at S's
// 450 m) and end on B's 300 m. RV reverses once its rear has passed the
// signal (it fits between the signal and the reversal point); RF
// (`$forcereversal`, an hour later) once its rear is past the junction.
void checkTimetableReversals(const std::function<void(bool, const QString &)> &check) {
    QTemporaryDir temp;
    const QString routePath = temp.path() + "/ROUTES/R";
    const QString folder = routePath + "/ACTIVITIES/OPENRAILS";
    QDir().mkpath(folder);
    QDir().mkpath(routePath + "/PATHS");
    QDir().mkpath(temp.path() + "/TRAINS/CONSISTS");
    QDir().mkpath(temp.path() + "/TRAINS/TRAINSET/TEST");
    bool written = writeFile(temp.path() + "/TRAINS/CONSISTS/Two.con", consistText, Encoding::Utf16)
            && writeFile(temp.path() + "/TRAINS/TRAINSET/TEST/loco.eng", QString(vehicleText).arg("loco", "Engine"),
                         Encoding::Utf16)
            && writeFile(temp.path() + "/TRAINS/TRAINSET/TEST/car.wag", QString(vehicleText).arg("car", "Carriage"),
                         Encoding::Utf16)
            && writeFile(temp.path() + "/sigcfg.dat", commandSigCfg, Encoding::Utf16);
    for (const QString &name : {"pRV", "pRF"})
        written = written && writeFile(routePath + "/PATHS/" + name + ".pat", QString(pathText).arg(name), Encoding::Utf16);
    written = written && writeFile(folder + "/reversals.timetable-or",
                                   ";RV;RF\n"
                                   "#path;pRV;pRF\n"
                                   "#consist;Two;Two\n"
                                   "#start;08:00;09:00\n"
                                   "#note;;$forcereversal\n",
                                   Encoding::Utf8);
    check(temp.isValid() && written, "reversals: write the test route");

    TestTrack::Layout layout;
    layout.end(5001, 500);
    layout.track(500, 5001, 5002, 40);
    layout.junction(5002, 501, 500, 502);
    layout.track(501, 5002, 5003, 50);
    layout.end(5003, 501);
    layout.track(502, 5002, 5004, 40);
    layout.end(5004, 502);
    TestTrack::signalHead(layout, 501, 6001, 200.0f, false, "Home");
    const QScopedValueRollback<QString> root(Game::root, temp.path());
    const QScopedValueRollback<QString> routeName(Game::route, "R");
    const QScopedValueRollback<TDB *> trackDB(Game::trackDB, &layout.db);
    EngLib engines;
    const QScopedValueRollback<EngLib *> engineLibrary(Game::currentEngLib, &engines);
    const int firstPath = ActLib::jestpath;
    bool laidOk = true;
    for (const QString &name : {"pRV", "pRF"}) {
        Path *made = ActLib::Paths.value(ActLib::AddPath(routePath + "/PATHS", name + ".pat"));
        if (made == nullptr) {
            laidOk = false;
            continue;
        }
        PathTrack::Result laid = PathTrack::startAt(&layout.db, {500, 100.0f});
        laid = PathTrack::reverseAt(&layout.db, laid.nodes, {501, 450.0f});
        laid = PathTrack::endAt(&layout.db, laid.nodes, {502, 300.0f});
        laidOk = laidOk && laid.ok;
        made->apply(laid.nodes);
    }
    check(laidOk, "reversals: the paths laid (A, the stub's 450 m, B)");
    const int id = ActLib::AddTimetableSet(folder, "reversals.timetable-or");
    Activity *set = ActLib::TimetableSets.value(id);
    const SigCfg signalConfig(temp.path() + "/sigcfg.dat");
    const auto geometry = std::make_shared<const Sim::TrackGeometry>(&layout.db);
    const auto network = std::make_shared<const Sim::TrackNetwork>(&layout.db, *geometry, &signalConfig, false);
    const std::shared_ptr<Sim::SimulationInput> input
            = set != nullptr ? Sim::MakeInput(set, &layout.db, 30.0f, geometry, network) : nullptr;
    const auto cleanUp = [&] {
        delete set;
        ActLib::TimetableSets.remove(id);
        for (int pathId = firstPath; pathId < ActLib::jestpath; ++pathId)
            ActLib::Paths[pathId] = nullptr;
    };
    if (input == nullptr || input->trains.size() != 2 || input->trains[0].route.parts.size() != 2
            || input->trains[1].route.parts.size() != 2) {
        check(false, QString("reversals: two trains of two parts each; warnings: %1")
                         .arg(input != nullptr ? input->warnings.join("; ") : QString()));
        cleanUp();
        return;
    }
    const Sim::TrainPlan &rv = input->trains[0].service == "RV" ? input->trains[0] : input->trains[1];
    const Sim::TrainPlan &rf = input->trains[0].service == "RF" ? input->trains[0] : input->trains[1];
    // The junction 300 m along the route from the path's start (A's 100 m to
    // its 400 m), the signal 200 m into the stub beyond.
    const double junction = rv.route.pathStart + 300.0;
    const double length = double(rv.length);
    const double signalAt = rv.reversalAt.empty() ? -1.0 : rv.reversalAt[0];
    const double junctionAt = rf.reversalAt.empty() ? -1.0 : rf.reversalAt[0];
    check(std::fabs(signalAt - (junction + 200.0 + length + 1.0)) < 0.5
              && std::fabs(junctionAt - (junction + length + 1.0)) < 0.5,
          QString("reversals: RV turns with its rear past the stub's signal (front %1 m past the junction, the path's "
                  "reversal point at 450 m), RF ($forcereversal) with its rear past the junction (%2 m)")
              .arg(signalAt - junction, 0, 'f', 1).arg(junctionAt - junction, 0, 'f', 1));
    // Run: each reverses there and ends on B.
    Sim::SimulationCore core(input);
    std::map<int, double> reversedAfter;
    std::map<int, bool> finished;
    while (core.time() < 10 * 3600 && !core.settled()) {
        core.step(Sim::SimulationCore::MaxStep);
        for (const Sim::TrainEvent &e : core.takeEvents()) {
            if (e.kind == Sim::TrainEvent::Reversed && !reversedAfter.count(e.train))
                reversedAfter[e.train] = e.travelled;
            if (e.kind == Sim::TrainEvent::Finished)
                finished[e.train] = true;
        }
    }
    const double rvTurned = reversedAfter.count(rv.id) ? rv.startFront + reversedAfter[rv.id] : -1.0;
    const double rfTurned = reversedAfter.count(rf.id) ? rf.startFront + reversedAfter[rf.id] : -1.0;
    check(std::fabs(rvTurned - signalAt) < 1.0 && std::fabs(rfTurned - junctionAt) < 1.0 && finished[rv.id]
              && finished[rf.id],
          QString("reversals: RV turns %1 m past the junction, RF %2 m; both end on B")
              .arg(rvTurned - junction, 0, 'f', 1).arg(rfTurned - junction, 0, 'f', 1));
    check(OrTimetableCommandRun("forcereversal"), "reversals: $forcereversal no longer reported as not run");
    cleanUp();
}

// `$connect` (task 08, phase 9). Three lines, each with a platform of
// station Sta from 1000 to 1200 m. A runs slowly ($max=10 km/h), booked at
// Sta at 08:01, there some five minutes late. B, booked to leave Sta at
// 08:03, connects with A for two minutes (`/hold=2`): it waits for A and
// leaves two minutes after A came. C connects with A only while A is no
// more than a minute late (`/maxdelay=1`): at 08:03 A is two minutes late
// and C leaves on time.
void checkTimetableConnections(const std::function<void(bool, const QString &)> &check) {
    QTemporaryDir temp;
    const QString routePath = temp.path() + "/ROUTES/R";
    const QString folder = routePath + "/ACTIVITIES/OPENRAILS";
    QDir().mkpath(folder);
    QDir().mkpath(routePath + "/PATHS");
    QDir().mkpath(temp.path() + "/TRAINS/CONSISTS");
    QDir().mkpath(temp.path() + "/TRAINS/TRAINSET/TEST");
    bool written = writeFile(temp.path() + "/TRAINS/CONSISTS/Two.con", consistText, Encoding::Utf16)
            && writeFile(temp.path() + "/TRAINS/TRAINSET/TEST/loco.eng", QString(vehicleText).arg("loco", "Engine"),
                         Encoding::Utf16)
            && writeFile(temp.path() + "/TRAINS/TRAINSET/TEST/car.wag", QString(vehicleText).arg("car", "Carriage"),
                         Encoding::Utf16)
            && writeFile(temp.path() + "/sigcfg.dat", commandSigCfg, Encoding::Utf16);
    for (const QString &name : {"pA", "pB", "pC"})
        written = written && writeFile(routePath + "/PATHS/" + name + ".pat", QString(pathText).arg(name), Encoding::Utf16);
    written = written && writeFile(folder + "/connect.timetable-or",
                                   ";A;B;C\n"
                                   "#path;pA;pB;pC\n"
                                   "#consist;Two;Two;Two\n"
                                   "#start;08:00;08:00;08:00\n"
                                   "#speedkph;$max=10;;\n"
                                   "Sta;08:01-08:02;08:01-08:03 $connect=A /hold=2;08:01-08:03 $connect=A /maxdelay=1\n",
                                   Encoding::Utf8);
    check(temp.isValid() && written, "connect: write the test route");

    TestTrack::Layout layout;
    for (int k = 0; k < 3; ++k) {
        const int track = 700 + k;
        layout.end(7001 + 2 * k, track);
        layout.track(track, 7001 + 2 * k, 7002 + 2 * k, 200);
        layout.end(7002 + 2 * k, track);
        TestTrack::platform(layout, track, 7101 + 2 * k, 1000.0f, 1200.0f, "Sta");
    }
    const QScopedValueRollback<QString> root(Game::root, temp.path());
    const QScopedValueRollback<QString> routeName(Game::route, "R");
    const QScopedValueRollback<TDB *> trackDB(Game::trackDB, &layout.db);
    EngLib engines;
    const QScopedValueRollback<EngLib *> engineLibrary(Game::currentEngLib, &engines);
    const int firstPath = ActLib::jestpath;
    const std::pair<QString, std::pair<int, float>> laidFrom[] = {{"pA", {700, 100.0f}}, {"pB", {701, 900.0f}},
                                                                  {"pC", {702, 900.0f}}};
    for (const auto &[name, from] : laidFrom) {
        Path *made = ActLib::Paths.value(ActLib::AddPath(routePath + "/PATHS", name + ".pat"));
        if (made == nullptr)
            continue;
        PathTrack::Result laid = PathTrack::startAt(&layout.db, {from.first, from.second});
        laid = PathTrack::endAt(&layout.db, laid.nodes, {from.first, 1900.0f});
        made->apply(laid.nodes);
    }
    const int id = ActLib::AddTimetableSet(folder, "connect.timetable-or");
    Activity *set = ActLib::TimetableSets.value(id);
    const SigCfg signalConfig(temp.path() + "/sigcfg.dat");
    const auto geometry = std::make_shared<const Sim::TrackGeometry>(&layout.db);
    const auto network = std::make_shared<const Sim::TrackNetwork>(&layout.db, *geometry, &signalConfig, false);
    const std::shared_ptr<Sim::SimulationInput> input
            = set != nullptr ? Sim::MakeInput(set, &layout.db, 30.0f, geometry, network) : nullptr;
    const auto cleanUp = [&] {
        delete set;
        ActLib::TimetableSets.remove(id);
        for (int pathId = firstPath; pathId < ActLib::jestpath; ++pathId)
            ActLib::Paths[pathId] = nullptr;
    };
    QMap<QString, const Sim::TrainPlan *> t;
    if (input != nullptr)
        for (const Sim::TrainPlan &plan : input->trains)
            t[plan.service] = &plan;
    if (t.size() != 3 || t["B"]->stops.size() != 1 || t["C"]->stops.size() != 1 || t["A"]->stops.size() != 1) {
        check(false, QString("connect: three trains, a stop each; warnings: %1")
                         .arg(input != nullptr ? input->warnings.join("; ") : QString()));
        cleanUp();
        return;
    }
    const std::vector<Sim::StopPlan::Connection> &b = t["B"]->stops[0].connections;
    const std::vector<Sim::StopPlan::Connection> &c = t["C"]->stops[0].connections;
    check(b.size() == 1 && b[0].train == t["A"]->id && b[0].stop == 0 && b[0].hold == 120 && b[0].maxDelay < 0
              && c.size() == 1 && c[0].maxDelay == 60 && c[0].hold == 0,
          "connect: B with A at Sta holding 120 s; C with A, at most 60 s late");
    Sim::SimulationCore core(input);
    std::map<std::pair<int, int>, double> at;
    while (core.time() < 9 * 3600 && !core.settled()) {
        core.step(Sim::SimulationCore::MaxStep);
        for (const Sim::TrainEvent &e : core.takeEvents())
            if ((e.kind == Sim::TrainEvent::Arrived || e.kind == Sim::TrainEvent::Departed)
                    && !at.count({e.train, int(e.kind)}))
                at[{e.train, int(e.kind)}] = e.time;
    }
    const auto when = [&](const QString &train, Sim::TrainEvent::Kind kind) {
        const auto found = at.find({t[train]->id, int(kind)});
        return found != at.end() ? found->second : -1.0;
    };
    const double came = when("A", Sim::TrainEvent::Arrived);
    const double leftB = when("B", Sim::TrainEvent::Departed), leftC = when("C", Sim::TrainEvent::Departed);
    check(came > 8 * 3600 + 240 && std::fabs(leftB - (came + 120.0)) < 1.0 && std::fabs(leftC - (8 * 3600 + 180)) < 1.0,
          QString("connect: A at Sta at %1 s past 08:00; B leaves %2 s after (the hold 120), C at %3 s past 08:00 (on "
                  "time: A too late)")
              .arg(came - 8 * 3600, 0, 'f', 1).arg(leftB - came, 0, 'f', 1).arg(leftC - 8 * 3600, 0, 'f', 1));
    cleanUp();
}

// Shunting (task 08, phase 9): four lines (tracks 800 to 803, 2 km), the
// consists Two (an engine leading a carriage, 20 m each) and Loco. Line 0:
// D runs in and at its path's end its engine forms DL, which runs on, its
// carriage standing (`$static $detach /power /forms=DL`). Line 1: X put on
// its track at 07:55, rear at 1000 m, starting at 08:10; A runs into it and
// joins it (`$attach=X`); X leaves with all four. Line 2: A2 stands at its
// path's end 5 m short of where X2 is put at 08:30 and joins it then. Line
// 3: SD ends standing at 1000 m (`$static`); P picks it up (`$pickup
// /static`) and stands at its own end with all four.
void checkTimetableShunting(const std::function<void(bool, const QString &)> &check) {
    QTemporaryDir temp;
    const QString routePath = temp.path() + "/ROUTES/R";
    const QString folder = routePath + "/ACTIVITIES/OPENRAILS";
    QDir().mkpath(folder);
    QDir().mkpath(routePath + "/PATHS");
    QDir().mkpath(temp.path() + "/TRAINS/CONSISTS");
    QDir().mkpath(temp.path() + "/TRAINS/TRAINSET/TEST");
    const QString loco = QString(consistText).replace("\"Two\"", "\"Loco\"")
            .replace(QRegularExpression("\\s*Wagon \\(\\s*UiD \\( 1 \\)\\s*WagonData \\( car TEST \\)\\s*\\)"), "");
    bool written = writeFile(temp.path() + "/TRAINS/CONSISTS/Two.con", consistText, Encoding::Utf16)
            && writeFile(temp.path() + "/TRAINS/CONSISTS/Loco.con", loco, Encoding::Utf16)
            && writeFile(temp.path() + "/TRAINS/TRAINSET/TEST/loco.eng", QString(vehicleText).arg("loco", "Engine"),
                         Encoding::Utf16)
            && writeFile(temp.path() + "/TRAINS/TRAINSET/TEST/car.wag", QString(vehicleText).arg("car", "Carriage"),
                         Encoding::Utf16)
            && writeFile(temp.path() + "/sigcfg.dat", commandSigCfg, Encoding::Utf16);
    struct Line {
        QString train;
        int k;
        float from, to;
        QString consist, start, dispose;
    };
    const QVector<Line> lines = {
        {"D", 0, 100, 1000, "Two", "08:00", "$static $detach /power /forms=DL"},
        {"DL", 0, 990, 1900, "Loco", "08:00", ""},
        {"X", 1, 1000, 1900, "Two", "08:10 $create=07:55", ""},
        {"A", 1, 100, 1020, "Two", "08:00", "$attach=X"},
        {"X2", 2, 1000, 1900, "Two", "08:35 $create=08:30", ""},
        {"A2", 2, 100, 995, "Two", "08:00", "$attach=X2"},
        {"SD", 3, 100, 1000, "Two", "08:00", "$static"},
        {"P", 3, 100, 1100, "Two", "08:05", "$static $pickup /static"},
        // `$transfer`: G gives R its carriage; TK takes the unit at S2's
        // end it meets (S2 left static); TS takes the carriage SC cut off
        // (its engine forming SL, gone on).
        {"R", 4, 1000, 1900, "Loco", "08:30 $create=08:00", ""},
        {"G", 4, 100, 1020, "Two", "08:00", "$transfer=R /give /nonpower"},
        {"S2", 5, 100, 1000, "Two", "08:00", "$static"},
        {"TK", 5, 100, 1100, "Loco", "08:05", "$static $transfer /static /take /units=1"},
        {"SC", 6, 100, 1000, "Two", "08:00", "$forms=SL $detach /nonpower /static"},
        {"SL", 6, 990, 1900, "Loco", "08:00", ""},
        {"TS", 6, 100, 1100, "Loco", "08:05", "$static $transfer /static /take /units=1"},
    };
    QStringList head{""}, path{"#path"}, consist{"#consist"}, start{"#start"}, dispose{"#dispose"};
    for (const Line &line : lines) {
        head << line.train;
        path << "p" + line.train;
        consist << line.consist;
        start << line.start;
        dispose << line.dispose;
        written = written && writeFile(routePath + "/PATHS/p" + line.train + ".pat", QString(pathText).arg("p" + line.train),
                                       Encoding::Utf16);
    }
    written = written && writeFile(folder + "/shunting.timetable-or",
                                   QStringList{head.join(';'), path.join(';'), consist.join(';'), start.join(';'),
                                               dispose.join(';')}.join("\n") + "\n",
                                   Encoding::Utf8);
    check(temp.isValid() && written, "shunting: write the test route");

    TestTrack::Layout layout;
    for (int k = 0; k < 7; ++k) {
        const int track = 800 + k;
        layout.end(8001 + 2 * k, track);
        layout.track(track, 8001 + 2 * k, 8002 + 2 * k, 200);
        layout.end(8002 + 2 * k, track);
        // A signal at 500 m: the trains start in the section before it.
        TestTrack::signalHead(layout, track, 8101 + k, 500.0f, true, "Home");
    }
    const QScopedValueRollback<QString> root(Game::root, temp.path());
    const QScopedValueRollback<QString> routeName(Game::route, "R");
    const QScopedValueRollback<TDB *> trackDB(Game::trackDB, &layout.db);
    EngLib engines;
    const QScopedValueRollback<EngLib *> engineLibrary(Game::currentEngLib, &engines);
    const int firstPath = ActLib::jestpath;
    for (const Line &line : lines) {
        Path *made = ActLib::Paths.value(ActLib::AddPath(routePath + "/PATHS", "p" + line.train + ".pat"));
        if (made == nullptr)
            continue;
        PathTrack::Result laid = PathTrack::startAt(&layout.db, {800 + line.k, line.from});
        laid = PathTrack::endAt(&layout.db, laid.nodes, {800 + line.k, line.to});
        made->apply(laid.nodes);
    }
    const int id = ActLib::AddTimetableSet(folder, "shunting.timetable-or");
    Activity *set = ActLib::TimetableSets.value(id);
    const SigCfg signalConfig(temp.path() + "/sigcfg.dat");
    const auto geometry = std::make_shared<const Sim::TrackGeometry>(&layout.db);
    const auto network = std::make_shared<const Sim::TrackNetwork>(&layout.db, *geometry, &signalConfig, false);
    const std::shared_ptr<Sim::SimulationInput> input
            = set != nullptr ? Sim::MakeInput(set, &layout.db, 30.0f, geometry, network) : nullptr;
    const auto cleanUp = [&] {
        delete set;
        ActLib::TimetableSets.remove(id);
        for (int pathId = firstPath; pathId < ActLib::jestpath; ++pathId)
            ActLib::Paths[pathId] = nullptr;
    };
    QMap<QString, const Sim::TrainPlan *> t;
    if (input != nullptr)
        for (const Sim::TrainPlan &plan : input->trains)
            t[plan.service] = &plan;
    if (t.size() != lines.size()) {
        check(false, QString("shunting: %1 trains of %2; warnings: %3").arg(t.size()).arg(lines.size())
                         .arg(input != nullptr ? input->warnings.join("; ") : QString()));
        cleanUp();
        return;
    }
    check(t["D"]->detaches.size() == 1 && t["D"]->detaches[0].forms == t["DL"]->id && t["DL"]->detachedFrom == t["D"]->id
              && t["A"]->attachTo == t["X"]->id && t["X"]->attachesAwaited == 1 && t["A2"]->attachTo == t["X2"]->id
              && t["P"]->pickupStatic && t["P"]->pickup < 0 && t["G"]->transfers && t["G"]->transferTo == t["R"]->id
              && t["G"]->transfer.kind == Sim::TrainPlan::Transfer::Kind::Give
              && t["G"]->transfer.portion == Sim::TrainPlan::Detach::Portion::NonPower && t["TK"]->transfers
              && t["TK"]->transferTo < 0 && t["TK"]->transfer.kind == Sim::TrainPlan::Transfer::Kind::Take
              && t["TK"]->transfer.units == 1 && t["R"]->attachesAwaited == 0,
          "shunting: the commands read (D's detach forming DL, A attaching to X, A2 to X2, P picking up /static, G "
          "giving R its non-power units, TK taking a unit /static); warnings: " + input->warnings.join("; "));
    // Task 10: their shunting moves from their commands (the signal
    // scripts' SHUNTING_PATH()): the runs ending coupling (A, A2 attaching,
    // P picking up, G and TK transferring) to their path's end, the
    // engine cut off (DL) up to its first stop; none for the others.
    const auto toEnd = [&](const Sim::TrainPlan *plan) {
        return !plan->shunting.empty() && plan->shunting.back().to < 0.0
                && plan->shunting.back().part + 1 == int(plan->route.parts.size());
    };
    QStringList shuntingNames;
    for (auto it = t.cbegin(); it != t.cend(); ++it)
        if (!it.value()->shunting.empty())
            shuntingNames << it.key();
    check(toEnd(t["A"]) && toEnd(t["A2"]) && toEnd(t["P"]) && toEnd(t["G"]) && toEnd(t["TK"]) && !t["DL"]->shunting.empty()
              && t["D"]->shunting.empty() && t["X"]->shunting.empty() && t["SD"]->shunting.empty()
              && t["R"]->shunting.empty(),
          "shunting moves from the commands (task 10): the runs ending coupling or transferring and the engine cut off "
          "(trains with shunting ranges: " + shuntingNames.join(", ") + ")");
    // Task characters 04: every car an id of its train's number + 1 and its
    // UiD, none repeated, none missing.
    std::set<unsigned int> allIds;
    bool idsAsMade = true;
    for (const Sim::TrainPlan &plan : input->trains)
        for (size_t k = 0; k < plan.vehicles.size(); ++k) {
            const unsigned int id = plan.vehicles[k].id;
            allIds.insert(id);
            const int uid = plan.consist == "Loco" ? 0 : int(k);
            idsAsMade = idsAsMade && id == Sim::CarId(unsigned(plan.id) + 1u, uid);
        }
    size_t carCount = 0;
    for (const Sim::TrainPlan &plan : input->trains)
        carCount += plan.vehicles.size();
    check(idsAsMade && allIds.size() == carCount && !allIds.count(Sim::NoCar),
          QString("car ids: each car its train's number + 1 and its UiD, %1 ids for %2 cars").arg(allIds.size()).arg(carCount));
    const auto idsOf = [&](const QString &train) {
        std::set<unsigned int> ids;
        for (const Sim::Vehicle &v : t[train]->vehicles)
            ids.insert(v.id);
        return ids;
    };
    const auto joined = [](std::set<unsigned int> a, const std::set<unsigned int> &b) {
        a.insert(b.begin(), b.end());
        return a;
    };
    const auto firstId = [&](const QString &train) { return t[train]->vehicles.front().id; };
    const auto lastId = [&](const QString &train) { return t[train]->vehicles.back().id; };
    Sim::SimulationCore core(input);
    std::map<std::pair<int, int>, double> first;
    while (core.time() < 9 * 3600 && !core.settled()) {
        core.step(Sim::SimulationCore::MaxStep);
        for (const Sim::TrainEvent &e : core.takeEvents())
            if (!first.count({e.train, int(e.kind)}))
                first[{e.train, int(e.kind)}] = e.time;
    }
    {
        const auto idsNow = [&](const QString &train) {
            std::set<unsigned int> ids;
            for (const Sim::Vehicle &v : core.vehiclesOf(t[train]->id))
                ids.insert(v.id);
            return ids;
        };
        // The cars on the track: each id once (a train gone off it, joined
        // to another, keeps its last list).
        std::set<unsigned int> after;
        size_t carsAfter = 0;
        const std::shared_ptr<const Sim::SimulationFrame> frame = Sim::MakeFrame(core);
        for (const Sim::TrainFrame &train : frame->trains)
            if (train.vehicles != nullptr && !train.fronts.empty()) {
                carsAfter += train.vehicles->size();
                for (const Sim::Vehicle &v : *train.vehicles)
                    after.insert(v.id);
            }
        if (frame->standing != nullptr)
            for (const Sim::StandingFrame &standing : *frame->standing)
                if (!standing.gone) {
                    carsAfter += standing.vehicles.size();
                    for (const Sim::Vehicle &v : standing.vehicles)
                        after.insert(v.id);
                }
        QStringList moves;
        for (const QString &name : {"D", "DL", "X", "X2", "P", "G", "R", "TK", "S2", "TS", "SL"}) {
            QStringList ids;
            for (unsigned int id : idsNow(name))
                ids << QString("%1:%2").arg(id / 65536u).arg(id % 65536u);
            moves << name + "=" + ids.join(",");
        }
        check(idsNow("DL") == std::set<unsigned int>{firstId("D")} && idsNow("D") == std::set<unsigned int>{lastId("D")}
                  && idsNow("X") == joined(idsOf("X"), idsOf("A")) && idsNow("X2") == joined(idsOf("X2"), idsOf("A2"))
                  && idsNow("P") == joined(idsOf("P"), idsOf("SD"))
                  && idsNow("G") == std::set<unsigned int>{firstId("G")}
                  && idsNow("R") == joined(idsOf("R"), std::set<unsigned int>{lastId("G")})
                  && idsNow("TK") == joined(idsOf("TK"), std::set<unsigned int>{lastId("S2")})
                  && idsNow("S2") == std::set<unsigned int>{firstId("S2")}
                  && idsNow("TS") == joined(idsOf("TS"), std::set<unsigned int>{lastId("SC")})
                  && idsNow("SL") == std::set<unsigned int>{firstId("SC")} && after.size() == carsAfter,
              QString("car ids kept through the run's shunting: $detach (D's engine in DL), $attach (A's in X, A2's in "
                      "X2), $pickup (SD's in P), $transfer (G's carriage in R, S2's in TK, SC's in TS); %1 ids for the %2 "
                      "cars on the track (%3)")
                  .arg(after.size()).arg(carsAfter).arg(moves.join(" ")));
    }
    const auto when = [&](const QString &train, Sim::TrainEvent::Kind kind) {
        const auto found = first.find({t[train]->id, int(kind)});
        return found != first.end() ? found->second : -1.0;
    };
    const auto cars = [&](const QString &train) { return core.vehiclesOf(t[train]->id); };
    const auto status = [&](const QString &train) { return core.trains()[size_t(t[train]->id)].status; };
    const double dEnd = when("D", Sim::TrainEvent::Finished), dlStart = when("DL", Sim::TrainEvent::Started);
    check(dEnd > 0 && std::fabs(dlStart - dEnd) < 0.5 && cars("DL").size() == 1 && cars("DL")[0].type() >= 4
              && cars("D").size() == 1 && cars("D")[0].type() < 3 && when("DL", Sim::TrainEvent::Finished) > dlStart,
          QString("shunting: D's engine forms DL as D's run ends (%1, DL on its track at %2) and runs on to its end; "
                  "D's carriage stands (D %3 vehicle(s), DL %4)")
              .arg(dEnd).arg(dlStart).arg(cars("D").size()).arg(cars("DL").size()));
    check(status("A") == Sim::TrainStatus::Finished && core.trains()[size_t(t["A"]->id)].joinedTo == t["X"]->id
              && cars("X").size() == 4 && when("X", Sim::TrainEvent::Finished) > 8 * 3600 + 600,
          QString("shunting: A joins X ($attach); X, four vehicles, runs from its 08:10 to its end (%1)")
              .arg(when("X", Sim::TrainEvent::Finished)));
    const double a2Blocked = when("A2", Sim::TrainEvent::Blocked);
    check(a2Blocked > 0 && a2Blocked < 8 * 3600 + 1800 && core.trains()[size_t(t["A2"]->id)].joinedTo == t["X2"]->id
              && cars("X2").size() == 4 && when("X2", Sim::TrainEvent::Finished) > 8 * 3600 + 2100,
          QString("shunting: A2 waits at its path's end from %1 for X2 (put on its track at 08:30), joins it; X2 runs from "
                  "08:35 with four vehicles").arg(a2Blocked));
    check(status("SD") == Sim::TrainStatus::Finished && cars("P").size() == 4 && when("P", Sim::TrainEvent::Finished) > 0
              && status("P") != Sim::TrainStatus::Finished,
          QString("shunting: P picks up SD standing at its end ($pickup /static) and stands at its own with four "
                  "vehicles (%1)").arg(cars("P").size()));
    const double gLeft = when("G", Sim::TrainEvent::LeftCars);
    check(gLeft > 0 && cars("G").size() == 1 && cars("G")[0].type() >= 4 && cars("R").size() == 2
              && when("R", Sim::TrainEvent::Finished) > 8 * 3600 + 1800 && status("G") == Sim::TrainStatus::Finished,
          QString("shunting: G gives R (standing, put on its track at 08:00) its carriage at %1 ($transfer /give "
                  "/nonpower), its run ending there; R runs from 08:30 with two vehicles (G %2, R %3)")
              .arg(gLeft).arg(cars("G").size()).arg(cars("R").size()));
    check(when("TK", Sim::TrainEvent::TookCars) > 0 && cars("TK").size() == 2 && cars("S2").size() == 1
              && cars("S2")[0].type() >= 4 && status("TK") != Sim::TrainStatus::Finished,
          QString("shunting: TK takes the carriage at S2's end it meets (S2 left static; $transfer /static /take "
                  "/units=1) and stands with two vehicles (TK %1, S2 %2)").arg(cars("TK").size()).arg(cars("S2").size()));
    check(cars("TS").size() == 2 && cars("SL").size() == 1 && when("TS", Sim::TrainEvent::Coupled) > 0
              && when("SL", Sim::TrainEvent::Finished) > 0,
          QString("shunting: TS takes the carriage SC cut off and left standing ($transfer /static /take /units=1: all "
                  "of them; TS %1 vehicles at %2), SC's engine gone on as SL (%3)").arg(cars("TS").size())
              .arg(when("TS", Sim::TrainEvent::Coupled)).arg(cars("SL").size()));
    cleanUp();
}

}

// Phase 9 fixes found on CMK (2026-11-26). Line 900: two signals 21 m apart,
// each clearing only itself (CMK's Grodzisk KM shunting signal and marker):
// C, standing 30 m short of the second before the first, asks for the
// second too (Open Rails' TTTrain.UpdateStoppedState) and runs on. Line
// 901: F1 forms F2 ($forms), F2's path starting 30 m short of where F1
// ends: F2 is put where F1 stands (Open Rails' StartFromAITrain).
void checkTimetableCloseSignals(const std::function<void(bool, const QString &)> &check) {
    QTemporaryDir temp;
    const QString routePath = temp.path() + "/ROUTES/R";
    const QString folder = routePath + "/ACTIVITIES/OPENRAILS";
    QDir().mkpath(folder);
    QDir().mkpath(routePath + "/PATHS");
    QDir().mkpath(temp.path() + "/TRAINS/CONSISTS");
    QDir().mkpath(temp.path() + "/TRAINS/TRAINSET/TEST");
    bool written = writeFile(temp.path() + "/TRAINS/CONSISTS/Two.con", consistText, Encoding::Utf16)
            && writeFile(temp.path() + "/TRAINS/TRAINSET/TEST/loco.eng", QString(vehicleText).arg("loco", "Engine"),
                         Encoding::Utf16)
            && writeFile(temp.path() + "/TRAINS/TRAINSET/TEST/car.wag", QString(vehicleText).arg("car", "Carriage"),
                         Encoding::Utf16)
            && writeFile(temp.path() + "/sigcfg.dat", commandSigCfg, Encoding::Utf16);
    struct Line {
        QString train;
        int k;
        float from, to;
        QString start, dispose;
    };
    const QVector<Line> lines = {
        {"C", 0, 300, 1900, "08:00", ""},
        {"F1", 1, 100, 1000, "08:00", "$forms=F2"},
        {"F2", 1, 970, 1900, "08:30", ""},
    };
    QStringList head{""}, path{"#path"}, consist{"#consist"}, start{"#start"}, dispose{"#dispose"};
    for (const Line &line : lines) {
        head << line.train;
        path << "p" + line.train;
        consist << "Two";
        start << line.start;
        dispose << line.dispose;
        written = written && writeFile(routePath + "/PATHS/p" + line.train + ".pat", QString(pathText).arg("p" + line.train),
                                       Encoding::Utf16);
    }
    written = written && writeFile(folder + "/close.timetable-or",
                                   QStringList{head.join(';'), path.join(';'), consist.join(';'), start.join(';'),
                                               dispose.join(';')}.join("\n") + "\n",
                                   Encoding::Utf8);
    check(temp.isValid() && written, "close signals: write the test route");

    TestTrack::Layout layout;
    for (int k = 0; k < 2; ++k) {
        const int track = 900 + k;
        layout.end(9001 + 2 * k, track);
        layout.track(track, 9001 + 2 * k, 9002 + 2 * k, 200);
        layout.end(9002 + 2 * k, track);
    }
    TestTrack::signalHead(layout, 900, 9101, 500.0f, true, "Single");
    TestTrack::signalHead(layout, 900, 9102, 521.0f, true, "Single");
    const QScopedValueRollback<QString> root(Game::root, temp.path());
    const QScopedValueRollback<QString> routeName(Game::route, "R");
    const QScopedValueRollback<TDB *> trackDB(Game::trackDB, &layout.db);
    EngLib engines;
    const QScopedValueRollback<EngLib *> engineLibrary(Game::currentEngLib, &engines);
    const int firstPath = ActLib::jestpath;
    for (const Line &line : lines) {
        Path *made = ActLib::Paths.value(ActLib::AddPath(routePath + "/PATHS", "p" + line.train + ".pat"));
        if (made == nullptr)
            continue;
        PathTrack::Result laid = PathTrack::startAt(&layout.db, {900 + line.k, line.from});
        laid = PathTrack::endAt(&layout.db, laid.nodes, {900 + line.k, line.to});
        made->apply(laid.nodes);
    }
    const int id = ActLib::AddTimetableSet(folder, "close.timetable-or");
    Activity *set = ActLib::TimetableSets.value(id);
    const SigCfg signalConfig(temp.path() + "/sigcfg.dat");
    const auto geometry = std::make_shared<const Sim::TrackGeometry>(&layout.db);
    const auto network = std::make_shared<const Sim::TrackNetwork>(&layout.db, *geometry, &signalConfig, false);
    const std::shared_ptr<Sim::SimulationInput> input
            = set != nullptr ? Sim::MakeInput(set, &layout.db, 30.0f, geometry, network) : nullptr;
    const auto cleanUp = [&] {
        delete set;
        ActLib::TimetableSets.remove(id);
        for (int pathId = firstPath; pathId < ActLib::jestpath; ++pathId)
            ActLib::Paths[pathId] = nullptr;
    };
    QMap<QString, const Sim::TrainPlan *> t;
    if (input != nullptr)
        for (const Sim::TrainPlan &plan : input->trains)
            t[plan.service] = &plan;
    if (t.size() != lines.size()) {
        check(false, QString("close signals: %1 trains of %2; warnings: %3").arg(t.size()).arg(lines.size())
                         .arg(input != nullptr ? input->warnings.join("; ") : QString()));
        cleanUp();
        return;
    }
    Sim::SimulationCore core(input);
    double f2Front = -1.0;
    while (core.time() < 10 * 3600 && !core.settled()) {
        core.step(Sim::SimulationCore::MaxStep);
        for (const Sim::TrainEvent &e : core.takeEvents())
            if (e.train == t["F2"]->id && e.kind == Sim::TrainEvent::Started)
                f2Front = core.trains()[size_t(e.train)].front;
    }
    check(core.trains()[size_t(t["C"]->id)].status == Sim::TrainStatus::Finished,
          QString("close signals: C, standing short of two signals 21 m apart each clearing only itself, asks for the "
                  "second too and runs to its end (%1)")
              .arg(Sim::StateText(*input, core.trains()[size_t(t["C"]->id)], core.time(), t["C"]->id)));
    double f1End = -1.0;
    const bool onRoute = !t["F2"]->route.parts.empty() && t["F2"]->route.parts.front().find(901, 1000.0f, f1End);
    check(onRoute && std::fabs(f2Front - f1End) < 1.0
              && core.trains()[size_t(t["F2"]->id)].status == Sim::TrainStatus::Finished,
          QString("close signals: F2, formed of F1 ($forms), is put where F1 stands (front %1, F1's end %2 on F2's route; "
                  "its own start %3) and runs to its end").arg(f2Front).arg(f1End).arg(t["F2"]->startFront));
    cleanUp();
}

int TsreTests::runTimetableCommandsSuite(bool verbose) {
    int passed = 0, failed = 0;
    const auto check = [&](bool value, const QString &name) {
        if (value) { ++passed; if (verbose) qInfo().noquote() << "[tests:timetable-commands] PASS" << name; }
        else { ++failed; qWarning().noquote() << "[tests:timetable-commands] FAIL" << name; }
    };

    // Six 2 km lines (track 10 + 20k, k = 0..5) and a passing loop: on
    // lines 0 to 3 a platform from 500 to 700 m and a signal at 750 m;
    // standing trains beyond the signals of lines 2 and 3 (their blocks
    // never clear). Line 0: H holds its exit signal (`$hold`); line 1: G
    // does not (the default); line 2: W waits for its signal (the
    // default); line 3: N does not (`$nowaitsignal`); line 4: C is put on
    // its track at 08:00 and starts at 08:10 (`$create`), staying at its
    // path's end (`#dispose $static`); line 5: T1 forms T2 when its run
    // ends (`$triggers`). The loop: A, on its branch, follows B coming
    // along the main line (`$follow`). M starts before midnight and stops
    // after it; X starts after midnight with `$next`.
    QTemporaryDir temp;
    const QString routePath = temp.path() + "/ROUTES/R";
    const QString folder = routePath + "/ACTIVITIES/OPENRAILS";
    QDir().mkpath(folder);
    QDir().mkpath(routePath + "/PATHS");
    QDir().mkpath(temp.path() + "/TRAINS/CONSISTS");
    QDir().mkpath(temp.path() + "/TRAINS/TRAINSET/TEST");
    const QStringList pathNames = {"L0", "L1", "L2", "L3", "L4", "L5a", "L5b", "LA", "LB", "S2", "S3"};
    bool written = true;
    for (const QString &name : pathNames)
        written = written && writeFile(routePath + "/PATHS/" + name + ".pat", QString(pathText).arg(name), Encoding::Utf16);
    written = written && writeFile(temp.path() + "/TRAINS/CONSISTS/Two.con", consistText, Encoding::Utf16)
            && writeFile(temp.path() + "/TRAINS/TRAINSET/TEST/loco.eng", QString(vehicleText).arg("loco", "Engine"),
                         Encoding::Utf16)
            && writeFile(temp.path() + "/TRAINS/TRAINSET/TEST/car.wag", QString(vehicleText).arg("car", "Carriage"),
                         Encoding::Utf16)
            && writeFile(temp.path() + "/sigcfg.dat", commandSigCfg, Encoding::Utf16);
    written = written && writeFile(folder + "/commands.timetable-or",
                                   ";H;G;W;N;C;T1;T2;A;B;M;X;$static;$static\n"
                                   "#path;L0;L1;L2;L3;L4;L5a;L5b;LA;LB;L1;L0;S2;S3\n"
                                   "#consist;Two;Two;Two;Two;Two;Two;Two;Two;Two;Two;Two;Two;Two\n"
                                   "#start;08:00;08:00;08:00;08:00;08:10 $create=08:00;08:00;08:00;08:00;08:00;23:50;00:30 $next;;\n"
                                   "#note;$acc=2 $dec=3;;;;;;;$follow=B;;;;;\n"
                                   "#dispose;;;;;$static;$triggers=T2;;;;;;;\n"
                                   "Holdton;08:05-08:10 $hold;;;;;;;;;;;;\n"
                                   "Freeton;;08:05-08:10;;;;;;;;00:10;;;\n"
                                   "Waitton;;;08:05-08:06;;;;;;;;;;\n"
                                   "Nowaiton;;;;08:05-08:06 $nowaitsignal;;;;;;;;;\n",
                                   Encoding::Utf8);
    check(temp.isValid() && written, "write the test route");

    TestTrack::Layout layout;
    for (int k = 0; k < 6; ++k) {
        const int line = 10 + 20 * k;
        layout.end(1001 + 2 * k, line);
        layout.track(line, 1001 + 2 * k, 1002 + 2 * k, 200);
        layout.end(1002 + 2 * k, line);
    }
    layout.end(201, 120);
    layout.track(120, 201, 202, 30);
    layout.junction(202, 120, 121, 122);
    layout.track(121, 202, 203, 20);
    layout.track(122, 202, 203, 22);
    layout.junction(203, 123, 121, 122);
    layout.track(123, 203, 204, 30);
    layout.end(204, 123);
    const QStringList stations = {"Holdton", "Freeton", "Waitton", "Nowaiton"};
    for (int k = 0; k < 4; ++k) {
        TestTrack::platform(layout, 10 + 20 * k, 301 + 2 * k, 500.0f, 700.0f, stations[k]);
        TestTrack::signalHead(layout, 10 + 20 * k, 501 + k, 750.0f, true, "Home");
    }
    const QScopedValueRollback<QString> root(Game::root, temp.path());
    const QScopedValueRollback<QString> routeName(Game::route, "R");
    const QScopedValueRollback<TDB *> trackDB(Game::trackDB, &layout.db);
    EngLib engines;
    const QScopedValueRollback<EngLib *> engineLibrary(Game::currentEngLib, &engines);
    const int firstPath = ActLib::jestpath;
    const std::pair<const char *, std::pair<PathTrack::TrackPoint, PathTrack::TrackPoint>> laid[] = {
        {"L0.pat", {{10, 100.0f}, {10, 1900.0f}}},   {"L1.pat", {{30, 100.0f}, {30, 1900.0f}}},
        {"L2.pat", {{50, 100.0f}, {50, 1900.0f}}},   {"L3.pat", {{70, 100.0f}, {70, 1900.0f}}},
        {"L4.pat", {{90, 100.0f}, {90, 1500.0f}}},   {"L5a.pat", {{110, 100.0f}, {110, 800.0f}}},
        {"L5b.pat", {{110, 800.0f}, {110, 1800.0f}}}, {"LA.pat", {{122, 150.0f}, {123, 250.0f}}},
        {"LB.pat", {{120, 50.0f}, {123, 280.0f}}},    {"S2.pat", {{50, 1000.0f}, {50, 1100.0f}}},
        {"S3.pat", {{70, 1000.0f}, {70, 1100.0f}}}};
    for (const auto &[file, ends] : laid) {
        Path *path = ActLib::Paths.value(ActLib::AddPath(routePath + "/PATHS", file));
        if (path == nullptr)
            continue;
        PathTrack::Result made = PathTrack::startAt(&layout.db, ends.first);
        made = PathTrack::endAt(&layout.db, made.nodes, ends.second);
        path->apply(made.nodes);
    }

    const int id = ActLib::AddTimetableSet(folder, "commands.timetable-or");
    Activity *set = ActLib::TimetableSets.value(id);
    const SigCfg signalConfig(temp.path() + "/sigcfg.dat");
    const auto geometry = std::make_shared<const Sim::TrackGeometry>(&layout.db);
    const auto network = std::make_shared<const Sim::TrackNetwork>(&layout.db, *geometry, &signalConfig, false);
    const std::shared_ptr<Sim::SimulationInput> input
            = set != nullptr ? Sim::MakeInput(set, &layout.db, 30.0f, geometry, network) : nullptr;
    const auto trainNamed = [&](const QString &name) -> const Sim::TrainPlan * {
        for (const Sim::TrainPlan &plan : input->trains)
            if (plan.service == name)
                return &plan;
        return nullptr;
    };
    check(input != nullptr && input->trains.size() == 11 && input->staticConsists.size() == 2,
          QString("the trains made: %1 and %2 static; warnings: %3")
              .arg(input != nullptr ? int(input->trains.size()) : -1)
              .arg(input != nullptr ? int(input->staticConsists.size()) : -1)
              .arg(input != nullptr ? input->warnings.join("; ") : QString()));
    if (input == nullptr || input->trains.size() != 11) {
        qInfo().noquote() << QString("timetable-commands: %1 passed, %2 failed").arg(passed).arg(failed);
        return 1;
    }
    const Sim::TrainPlan *h = trainNamed("H"), *g = trainNamed("G"), *w = trainNamed("W"), *n = trainNamed("N");
    const Sim::TrainPlan *c = trainNamed("C"), *t1 = trainNamed("T1"), *t2 = trainNamed("T2");
    const Sim::TrainPlan *a = trainNamed("A"), *b = trainNamed("B"), *m = trainNamed("M"), *x = trainNamed("X");
    check(h && g && w && n && c && t1 && t2 && a && b && m && x, "every train by its name");
    if (!(h && g && w && n && c && t1 && t2 && a && b && m && x)) {
        qInfo().noquote() << QString("timetable-commands: %1 passed, %2 failed").arg(passed).arg(failed);
        return 1;
    }
    check(h->accelerationFactor == 2.0f && h->decelerationFactor == 3.0f
              && std::fabs(h->acceleration - 2.0f * g->acceleration) < 1e-4f
              && std::fabs(h->deceleration - 3.0f * g->deceleration) < 1e-4f,
          "$acc=2 $dec=3: the rates times 2 and 3");
    check(h->stops.size() == 1 && h->stops[0].holdsExit && h->stops[0].waitsForSignal && g->stops.size() == 1
              && !g->stops[0].holdsExit && g->stops[0].waitsForSignal && n->stops.size() == 1
              && !n->stops[0].waitsForSignal && g->stops[0].exit == Sim::StopPlan::Exit::Timetable,
          "stops: $hold holds the exit signal, none by default; waiting for it by default, not with $nowaitsignal");
    check(c->createTime == 8 * 3600 && c->startTime == 8 * 3600 + 600 && c->staysAtEnd && t2->formedBy == t1->id
              && t1->formedBy < 0 && !a->follows.empty() && a->follows.front().train == b->id && b->follows.empty(),
          QString("$create=08:00, #dispose $static, $triggers=T2, $follow=B (%1 follow points)").arg(a->follows.size()));
    check(m->startTime == 23 * 3600 + 50 * 60 && m->stops.size() == 1 && m->stops[0].arrival == 86400 + 600
              && x->startTime == 86400 + 30 * 60,
          QString("midnight: M's 00:10 the next day (%1), X's $next start (%2)")
              .arg(m->stops.empty() ? -1 : m->stops[0].arrival).arg(x->startTime));

    Sim::SimulationCore core(input);
    std::vector<Sim::TrainEvent> events;
    const auto runTo = [&](int time) {
        while (core.time() < time - 1e-6) {
            core.step(Sim::SimulationCore::MaxStep);
            for (const Sim::TrainEvent &e : core.takeEvents())
                events.push_back(e);
        }
    };
    const auto signalOf = [&](int item) {
        const int head = network->headOfItem(item);
        return head >= 0 ? network->heads()[size_t(head)].signal : -1;
    };
    const auto eventOf = [&](const Sim::TrainPlan *plan, Sim::TrainEvent::Kind kind) -> const Sim::TrainEvent * {
        for (const Sim::TrainEvent &e : events)
            if (e.train == plan->id && e.kind == kind)
                return &e;
        return nullptr;
    };
    runTo(8 * 3600 + 5);
    const Sim::TrainState &created = core.trains()[size_t(c->id)];
    check(created.status == Sim::TrainStatus::Stopped && created.stoppedAt == Sim::StopKind::Created
              && eventOf(c, Sim::TrainEvent::Started) != nullptr
              && std::fabs(eventOf(c, Sim::TrainEvent::Started)->time - 8 * 3600) < 0.2,
          "$create: on its track from 08:00, standing until its start");
    runTo(8 * 3600 + 6 * 60);
    check(core.cleared()[size_t(signalOf(501))] != h->id && core.cleared()[size_t(signalOf(502))] == g->id,
          "at 08:06 H's held exit signal is not cleared for it; G's (not held) is");
    runTo(8 * 3600 + 9 * 60);
    check(core.cleared()[size_t(signalOf(501))] == h->id, "two minutes before its 08:10 departure H's signal clears");
    const double frontW = core.trains()[size_t(w->id)].front;
    check(std::fabs(core.trains()[size_t(c->id)].front - c->startFront) < 0.01, "C stands until 08:10");
    runTo(8 * 3600 + 20 * 60);
    check(core.trains()[size_t(w->id)].stoppedAt == Sim::StopKind::Station
              && std::fabs(core.trains()[size_t(w->id)].front - frontW) < 0.01
              && core.trains()[size_t(n->id)].front > frontW + 10.0 && eventOf(n, Sim::TrainEvent::Departed) != nullptr
              && eventOf(w, Sim::TrainEvent::Departed) == nullptr,
          QString("its signal at STOP, W waits at Waitton; N ($nowaitsignal) leaves and draws up to it (%1 m on)")
              .arg(core.trains()[size_t(n->id)].front - frontW, 0, 'f', 1));
    check(core.trains()[size_t(c->id)].status == Sim::TrainStatus::Stopped
              && core.trains()[size_t(c->id)].stoppedAt == Sim::StopKind::End
              && eventOf(c, Sim::TrainEvent::Finished) != nullptr,
          "C ran from 08:10 and stays at its path's end ($static)");
    const Sim::TrainEvent *ended = eventOf(t1, Sim::TrainEvent::Finished), *formed = eventOf(t2, Sim::TrainEvent::Started);
    check(ended != nullptr && formed != nullptr && formed->time >= ended->time - 1e-6,
          QString("T2 is put on its track when T1's run ends (%1, %2)")
              .arg(ended ? ended->time : -1.0, 0, 'f', 1).arg(formed ? formed->time : -1.0, 0, 'f', 1));
    bool followed = false;
    for (const Sim::TrainEvent &e : events)
        followed = followed || (e.train == a->id && e.kind == Sim::TrainEvent::Blocked && e.waitFor == Sim::WaitFor::Follow
                                && e.index == b->id);
    const Sim::TrainEvent *endA = eventOf(a, Sim::TrainEvent::Finished), *endB = eventOf(b, Sim::TrainEvent::Finished);
    check(followed && endA != nullptr && endB != nullptr && endB->time < endA->time,
          QString("A waits where its route joins B's until B has passed, then runs (B ends %1, A %2)")
              .arg(endB ? endB->time : -1.0, 0, 'f', 1).arg(endA ? endA->time : -1.0, 0, 'f', 1));

    delete set;
    ActLib::TimetableSets.remove(id);
    for (int path = firstPath; path < ActLib::jestpath; ++path)
        ActLib::Paths[path] = nullptr;
    qInfo().noquote() << QString("timetable-commands: %1 passed, %2 failed").arg(passed).arg(failed);
    return failed == 0 ? 0 : 1;
}

// Task 08, phase 8: the commands added from the catalogue, each on a line of
// its own (2 km, track 10 + 20k), run in the core: `$stoptime` (the
// station's row's winning), `$terminal`, `$keepclear /front /rear`,
// `$restrictplatformtosignal`, leaving early (`*`), request stops (`x`,
// `$req /pu /pd`), `$endstop` (read; run past as Open Rails' AI does),
// `$cruise` and `$maxdelay`, `$activate`
// (start, arrival, departure, end) and `$activated`, `$forms`, `$wait`
// with `/notstarted`, `/maxdelay`, `/owndelay`, `$create /ahead`.
int TsreTests::runTimetableMoreCommandsSuite(bool verbose) {
    int passed = 0, failed = 0;
    const auto check = [&](bool value, const QString &name) {
        if (value) { ++passed; if (verbose) qInfo().noquote() << "[tests:timetable-commands-more] PASS" << name; }
        else { ++failed; qWarning().noquote() << "[tests:timetable-commands-more] FAIL" << name; }
    };
    const auto done = [&] {
        qInfo().noquote() << QString("timetable-commands-more: %1 passed, %2 failed").arg(passed).arg(failed);
        return failed == 0 ? 0 : 1;
    };

    // The trains (columns) and their lines, paths (from, to on the line),
    // starts, notes, dispose, speed row; the stations (rows) with one
    // train's cell each, their platforms (line, from, to).
    struct Line {
        QString train;
        int k;
        float from, to;
        QString start, note, dispose, speed;
    };
    const QVector<Line> lines = {
        {"ST", 0, 100, 1900, "08:00", "", "", ""},
        {"ST2", 1, 100, 1900, "08:00", "", "", ""},
        {"TE", 2, 100, 1900, "08:00", "", "", ""},
        {"KC", 3, 100, 1900, "08:00", "", "", ""},
        {"RS", 4, 100, 1900, "08:00", "", "", ""},
        {"EA", 5, 100, 1900, "08:00", "", "", ""},
        {"RQ", 6, 100, 1900, "08:00", "", "", ""},
        {"ES", 7, 100, 1900, "08:00", "", "", ""},
        {"CR", 8, 100, 1900, "08:00", "", "", "$max=72 $cruise=36"},
        {"CD", 9, 100, 1900, "08:00", "", "", "$max=72 $cruise=36 $maxdelay=1"},
        {"TR", 10, 100, 1900, "08:00", "$activate=AS", "$activate=AD $activate=FD", ""},
        {"AV", 11, 100, 1900, "08:00 $activated", "", "", ""},
        {"AD", 12, 100, 1900, "08:00 $activated", "", "", ""},
        {"FA", 13, 100, 900, "08:00", "", "$forms=FB", ""},
        {"FB", 13, 900, 100, "08:00", "", "", ""},
        {"WA", 14, 100, 1900, "08:00", "$wait=WB", "", ""},
        {"WB", 14, 600, 1900, "08:00", "", "", ""},
        {"WC", 15, 100, 1900, "08:00", "$wait=WD /notstarted", "", ""},
        {"WD", 15, 600, 1900, "08:03", "", "", ""},
        {"CA", 16, 100, 1900, "08:20 $create=07:59 /ahead=CB", "", "", ""},
        {"CB", 16, 100, 1900, "08:20 $create=07:58", "", "", ""},
        {"AW", 17, 100, 1900, "08:00 $activated", "", "", ""},
        {"AS", 18, 100, 1900, "07:50 $activated", "", "", ""},
        {"WM", 19, 100, 1900, "08:00", "$wait=WN /maxdelay=1", "", ""},
        {"WN", 19, 600, 1900, "08:00", "", "", ""},
        {"WQ", 20, 100, 1900, "08:00", "$wait=WR /owndelay=10", "", ""},
        {"WR", 20, 600, 1900, "08:03", "", "", ""},
        {"FC", 21, 100, 900, "08:00", "", "$triggers=FD", ""},
        {"FD", 21, 900, 1900, "08:01 $activated", "", "", ""},
    };
    struct Station {
        QString row, train, cell;
        int k;
        float from, to;
    };
    const QVector<Station> stations = {
        {"Sto $stoptime=60", "ST", "08:01 $stoptime=40", 0, 500, 700},
        {"Sto2", "ST2", "08:01 $stoptime=40", 1, 500, 700},
        {"Ter", "TE", "08:02 $terminal", 2, 1000, 1200},
        {"Kc1", "KC", "08:02 $keepclear /front=100", 3, 500, 900},
        {"Kc2", "KC", "08:06 $keepclear /rear=50", 3, 1300, 1700},
        {"Rs", "RS", "08:02 $restrictplatformtosignal", 4, 500, 900},
        {"Ea", "EA", "08*10", 5, 500, 700},
        {"Rq1", "RQ", "08x02 $req /pu=99", 6, 500, 700},
        {"Rq2", "RQ", "08x05 $req /pu=0 /pd=0", 6, 1100, 1300},
        {"Es", "ES", "08:02 $endstop", 7, 500, 700},
        {"Cd", "CD", "08:00:30", 9, 1500, 1700},
        {"Tr", "TR", "08:02 $activate=AV $activate=AW /depart", 10, 500, 700},
        {"Wn", "WN", "07:59", 19, 1500, 1700},
        {"Wq", "WQ", "08:00:05", 20, 200, 300},
    };
    // Signals splitting a line (k, at): Rs's inside its platform; at 400 m
    // where two trains share a line.
    const QVector<QPair<int, float>> signalsAt = {{4, 700}, {14, 400}, {15, 400}, {19, 400}, {20, 400}};

    QTemporaryDir temp;
    const QString routePath = temp.path() + "/ROUTES/R";
    const QString folder = routePath + "/ACTIVITIES/OPENRAILS";
    QDir().mkpath(folder);
    QDir().mkpath(routePath + "/PATHS");
    QDir().mkpath(temp.path() + "/TRAINS/CONSISTS");
    QDir().mkpath(temp.path() + "/TRAINS/TRAINSET/TEST");
    bool written = writeFile(temp.path() + "/TRAINS/CONSISTS/Two.con", consistText, Encoding::Utf16)
            && writeFile(temp.path() + "/TRAINS/TRAINSET/TEST/loco.eng", QString(vehicleText).arg("loco", "Engine"),
                         Encoding::Utf16)
            && writeFile(temp.path() + "/TRAINS/TRAINSET/TEST/car.wag", QString(vehicleText).arg("car", "Carriage"),
                         Encoding::Utf16)
            && writeFile(temp.path() + "/sigcfg.dat", commandSigCfg, Encoding::Utf16);
    QStringList head{""}, path{"#path"}, consist{"#consist"}, start{"#start"}, note{"#note"}, dispose{"#dispose"},
            speed{"#speedkph"};
    for (const Line &line : lines) {
        head << line.train;
        path << "p" + line.train;
        consist << "Two";
        start << line.start;
        note << line.note;
        dispose << line.dispose;
        speed << line.speed;
        written = written && writeFile(routePath + "/PATHS/p" + line.train + ".pat", QString(pathText).arg("p" + line.train),
                                       Encoding::Utf16);
    }
    QStringList rows{head.join(';'), path.join(';'), consist.join(';'), start.join(';'), note.join(';'),
                     dispose.join(';'), speed.join(';')};
    for (const Station &station : stations) {
        QStringList row{station.row};
        for (const Line &line : lines)
            row << (line.train == station.train ? station.cell : QString());
        rows << row.join(';');
    }
    written = written && writeFile(folder + "/more.timetable-or", rows.join("\n") + "\n", Encoding::Utf8);
    check(temp.isValid() && written, "write the test route");

    TestTrack::Layout layout;
    for (int k = 0; k <= 21; ++k) {
        const int track = 10 + 20 * k;
        layout.end(1001 + 2 * k, track);
        layout.track(track, 1001 + 2 * k, 1002 + 2 * k, 200);
        layout.end(1002 + 2 * k, track);
    }
    for (int s = 0; s < stations.size(); ++s)
        TestTrack::platform(layout, 10 + 20 * stations[s].k, 3001 + 2 * s, stations[s].from, stations[s].to,
                            stations[s].row.section(' ', 0, 0));
    for (int s = 0; s < signalsAt.size(); ++s)
        TestTrack::signalHead(layout, 10 + 20 * signalsAt[s].first, 4001 + s, signalsAt[s].second, true, "Home");
    const QScopedValueRollback<QString> root(Game::root, temp.path());
    const QScopedValueRollback<QString> routeName(Game::route, "R");
    const QScopedValueRollback<TDB *> trackDB(Game::trackDB, &layout.db);
    EngLib engines;
    const QScopedValueRollback<EngLib *> engineLibrary(Game::currentEngLib, &engines);
    const int firstPath = ActLib::jestpath;
    for (const Line &line : lines) {
        Path *made = ActLib::Paths.value(ActLib::AddPath(routePath + "/PATHS", "p" + line.train + ".pat"));
        if (made == nullptr)
            continue;
        PathTrack::Result laid = PathTrack::startAt(&layout.db, {10 + 20 * line.k, line.from});
        if (line.from > line.to)
            laid = PathTrack::turnStart(&layout.db, laid.nodes);
        laid = PathTrack::endAt(&layout.db, laid.nodes, {10 + 20 * line.k, line.to});
        made->apply(laid.nodes);
    }
    const int id = ActLib::AddTimetableSet(folder, "more.timetable-or");
    Activity *set = ActLib::TimetableSets.value(id);
    const SigCfg signalConfig(temp.path() + "/sigcfg.dat");
    const auto geometry = std::make_shared<const Sim::TrackGeometry>(&layout.db);
    const auto network = std::make_shared<const Sim::TrackNetwork>(&layout.db, *geometry, &signalConfig, false);
    const std::shared_ptr<Sim::SimulationInput> input
            = set != nullptr ? Sim::MakeInput(set, &layout.db, 30.0f, geometry, network) : nullptr;
    check(input != nullptr && input->trains.size() == size_t(lines.size()),
          QString("the trains made: %1 of %2; warnings: %3")
              .arg(input != nullptr ? int(input->trains.size()) : -1).arg(lines.size())
              .arg(input != nullptr ? input->warnings.join("; ") : QString()));
    if (input == nullptr || input->trains.size() != size_t(lines.size()))
        return done();
    QMap<QString, const Sim::TrainPlan *> t;
    for (const Sim::TrainPlan &plan : input->trains)
        t[plan.service] = &plan;
    for (const Line &line : lines)
        if (!t.contains(line.train)) {
            check(false, "train " + line.train + " made");
            return done();
        }

    // The plans.
    const Sim::StopPlan *st = t["ST"]->stops.empty() ? nullptr : &t["ST"]->stops[0];
    const Sim::StopPlan *st2 = t["ST2"]->stops.empty() ? nullptr : &t["ST2"]->stops[0];
    check(st && st2 && st->boarding == 60 && st2->boarding == 40,
          QString("$stoptime: the least time standing (the station's 60 winning, the cell's 40): %1, %2")
              .arg(st ? st->boarding : -1).arg(st2 ? st2->boarding : -1));
    const Sim::StopPlan *te = t["TE"]->stops.empty() ? nullptr : &t["TE"]->stops[0];
    check(te && te->terminal && std::fabs(te->front - (te->platformStart + 15.0 + 40.0)) < 0.01,
          QString("$terminal, no junction before the platform: its rear 15 m inside the platform's start (front %1 "
                  "m past it)").arg(te ? te->front - te->platformStart : -1.0, 0, 'f', 1));
    const std::vector<Sim::StopPlan> &kc = t["KC"]->stops;
    check(kc.size() == 2 && std::fabs(kc[0].front - (kc[0].platformEnd - 100.0)) < 0.01
              && std::fabs(kc[1].front - (kc[1].platformStart + 50.0 + 40.0)) < 0.01,
          "$keepclear /front=100: 100 m of the platform clear ahead; /rear=50: 50 m behind");
    const Sim::TrainPlan *rs = t["RS"];
    const double inside = rs->projection.empty() || rs->projection[0].stopSignals.empty()
            ? -1.0 : rs->projection[0].stopSignals[0].at;
    check(rs->stops.size() == 1 && inside > 0.0 && std::fabs(rs->stops[0].platformEnd - (inside - 7.0)) < 0.01,
          "$restrictplatformtosignal: the platform's end 7 m short of the signal inside it");
    check(t["EA"]->stops.size() == 1 && t["EA"]->stops[0].departsEarly && t["RQ"]->stops.size() == 2
              && t["RQ"]->stops[0].request && t["RQ"]->stops[0].needed && t["RQ"]->stops[1].request
              && !t["RQ"]->stops[1].needed && t["ES"]->stops.size() == 1 && t["ES"]->stops[0].endStop,
          "08*10 may leave early; 08x02 with /pu=99 needed, 08x05 with /pu=0 /pd=0 not; $endstop");
    check(std::fabs(t["CR"]->cruiseSpeed - 10.0f) < 1e-3f && t["CR"]->cruiseMaxDelay < 0
              && t["CD"]->cruiseMaxDelay == 60 && std::fabs(t["CD"]->maxSpeed - 20.0f) < 1e-3f,
          "$cruise=36 km/h (10 m/s), $maxdelay=1 minute");
    const Sim::TrainPlan *tr = t["TR"];
    check(t["AV"]->activatedBy == tr->id && t["AV"]->activation == Sim::TrainPlan::Activation::Arrival
              && t["AV"]->activationStop == 0 && t["AW"]->activatedBy == tr->id
              && t["AW"]->activation == Sim::TrainPlan::Activation::Departure && t["AD"]->activatedBy == tr->id
              && t["AD"]->activation == Sim::TrainPlan::Activation::End && t["FD"]->activatedBy == tr->id
              && t["FD"]->formedBy == t["FC"]->id && t["AS"]->activatedBy == tr->id
              && t["AS"]->activation == Sim::TrainPlan::Activation::Start,
          "$activate at Tr (arriving; /depart: leaving), in #dispose (its end), in #note (its start)");
    check(t["FB"]->formedBy == t["FA"]->id && t["FB"]->formedOfVehicles && t["CA"]->createAhead == t["CB"]->id,
          "$forms=FB: formed of FA's vehicles; $create /ahead=CB");
    check(t["WA"]->follows.size() == 1 && t["WA"]->follows[0].train == t["WB"]->id && t["WC"]->follows.size() == 1
              && t["WC"]->follows[0].notStarted && t["WM"]->follows.size() == 1 && t["WM"]->follows[0].maxDelay == 60
              && t["WQ"]->follows.size() == 1 && t["WQ"]->follows[0].ownDelay == 600,
          QString("$wait: one point where the routes join (%1); /notstarted, /maxdelay=1, /owndelay=10")
              .arg(t["WA"]->follows.size()));

    // The run, 07:50 to 08:40: what happened when, the fastest each ran, the
    // ways each waited.
    Sim::SimulationCore core(input);
    std::vector<Sim::TrainEvent> events;
    QMap<int, double> fastest;
    QMap<int, double> fastestAfter;
    double frontsAhead = -1.0, frontAt0801WC = -1.0, frontAt0801WA = -1.0;
    bool fdStanding = false;
    const auto runTo = [&](double time) {
        while (core.time() < time - 1e-6) {
            core.step(Sim::SimulationCore::MaxStep);
            for (const Sim::TrainEvent &e : core.takeEvents())
                events.push_back(e);
            for (size_t i = 0; i < core.trains().size(); ++i) {
                const double v = core.trains()[i].speed;
                fastest[int(i)] = std::max(fastest.value(int(i)), v);
                if (core.time() > 8 * 3600 + 100)
                    fastestAfter[int(i)] = std::max(fastestAfter.value(int(i)), v);
            }
        }
    };
    const auto when = [&](const QString &train, Sim::TrainEvent::Kind kind, int index = -2) {
        for (const Sim::TrainEvent &e : events)
            if (e.train == t[train]->id && e.kind == kind && (index == -2 || e.index == index))
                return e.time;
        return -1.0;
    };
    const auto waitedFor = [&](const QString &train, Sim::WaitFor how) {
        for (const Sim::TrainEvent &e : events)
            if (e.train == t[train]->id && e.kind == Sim::TrainEvent::Blocked && e.waitFor == how)
                return true;
        return false;
    };
    runTo(7 * 3600 + 59 * 60 + 30);
    frontsAhead = core.trains()[size_t(t["CA"]->id)].front - core.trains()[size_t(t["CB"]->id)].front;
    check(std::fabs(frontsAhead - 42.5) < 0.01 && core.trains()[size_t(t["CA"]->id)].status == Sim::TrainStatus::Stopped,
          QString("$create /ahead=CB: CA put on its track 2.5 m ahead of CB's front (%1 m between the fronts)")
              .arg(frontsAhead, 0, 'f', 1));
    runTo(8 * 3600 + 60);
    frontAt0801WC = core.trains()[size_t(t["WC"]->id)].front;
    frontAt0801WA = core.trains()[size_t(t["WA"]->id)].front;
    runTo(8 * 3600 + 4 * 60);
    fdStanding = core.trains()[size_t(t["FD"]->id)].status == Sim::TrainStatus::Stopped
            && core.trains()[size_t(t["FD"]->id)].stoppedAt == Sim::StopKind::Created;
    runTo(8 * 3600 + 40 * 60);

    const double arrivedST = when("ST", Sim::TrainEvent::Arrived, 0), leftST = when("ST", Sim::TrainEvent::Departed, 0);
    const double arrivedST2 = when("ST2", Sim::TrainEvent::Arrived, 0), leftST2 = when("ST2", Sim::TrainEvent::Departed, 0);
    check(arrivedST > 0 && std::fabs(leftST - std::max(arrivedST + 60.0, 8 * 3600 + 60.0)) < 0.2 && arrivedST2 > 0
              && std::fabs(leftST2 - std::max(arrivedST2 + 40.0, 8 * 3600 + 60.0)) < 0.2,
          QString("$stoptime: ST stands 60 s (%1 to %2), ST2 40 s (%3 to %4), and leaves no earlier than 08:01")
              .arg(arrivedST).arg(leftST).arg(arrivedST2).arg(leftST2));
    const double arrivedEA = when("EA", Sim::TrainEvent::Arrived, 0), leftEA = when("EA", Sim::TrainEvent::Departed, 0);
    check(arrivedEA > 0 && std::fabs(leftEA - (arrivedEA + 180.0)) < 0.2 && leftEA < 8 * 3600 + 600,
          QString("08*10: EA leaves once it has stood its boarding time (180 s, at %1), before 08:10").arg(leftEA));
    check(when("RQ", Sim::TrainEvent::Arrived, 0) > 0 && when("RQ", Sim::TrainEvent::Arrived, 1) < 0
              && when("RQ", Sim::TrainEvent::Finished) > 0,
          "request stops: RQ stops where needed (Rq1), passes where no one is (Rq2) and ends");
    const double leftES = when("ES", Sim::TrainEvent::Departed, 0), endES = when("ES", Sim::TrainEvent::Finished);
    check(leftES > 0 && endES > leftES + 30.0,
          QString("$endstop: as Open Rails' AI, ES runs on past Es (left %1) to its path's end (%2)").arg(leftES).arg(endES));
    check(fastest.value(t["CR"]->id) <= 10.0 + 1e-3 && fastest.value(t["CR"]->id) > 9.0
              && fastestAfter.value(t["CD"]->id) > 15.0,
          QString("$cruise: CR runs at 10 m/s at most (%1); CD, late more than $maxdelay=1 minute, up to $max (%2 m/s)")
              .arg(fastest.value(t["CR"]->id), 0, 'f', 2).arg(fastestAfter.value(t["CD"]->id), 0, 'f', 2));
    const double startedAS = when("AS", Sim::TrainEvent::Started), startedTR = when("TR", Sim::TrainEvent::Started);
    const double atTr = when("TR", Sim::TrainEvent::Arrived, 0), leftTr = when("TR", Sim::TrainEvent::Departed, 0);
    const double endTR = when("TR", Sim::TrainEvent::Finished);
    check(startedTR > 0 && std::fabs(startedAS - startedTR) < 0.2 && std::fabs(when("AV", Sim::TrainEvent::Started) - atTr) < 0.2
              && std::fabs(when("AW", Sim::TrainEvent::Started) - leftTr) < 0.2
              && std::fabs(when("AD", Sim::TrainEvent::Started) - endTR) < 0.2 && atTr > 8 * 3600,
          QString("$activated trains start as TR starts (AS, not at its 07:50: %1), arrives at Tr (AV, %2), leaves it "
                  "(AW, %3), ends (AD, %4)")
              .arg(startedAS).arg(when("AV", Sim::TrainEvent::Started)).arg(when("AW", Sim::TrainEvent::Started))
              .arg(when("AD", Sim::TrainEvent::Started)));
    const std::vector<Sim::Vehicle> &fb = core.vehiclesOf(t["FB"]->id);
    const std::vector<Sim::Vehicle> &fa = t["FA"]->vehicles;
    check(when("FB", Sim::TrainEvent::Started) >= when("FA", Sim::TrainEvent::Finished) - 1e-6 && fb.size() == 2
              && fa.size() == 2 && fb[0].type() == fa[1].type() && fb[0].flip != fa[1].flip && fb[1].type() == fa[0].type(),
          "$forms=FB: FB formed when FA's run ends, of FA's vehicles turned (it starts back the other way)");
    check(std::fabs(frontAt0801WA - t["WA"]->startFront) > 1.0 && waitedFor("WA", Sim::WaitFor::Follow)
              && when("WA", Sim::TrainEvent::Finished) > when("WB", Sim::TrainEvent::Finished),
          "$wait=WB: WA waits where its route joins WB's until WB has passed");
    check(waitedFor("WC", Sim::WaitFor::Follow) && when("WC", Sim::TrainEvent::Finished) > when("WD", Sim::TrainEvent::Finished)
              && frontAt0801WC < 400.0 - 69.0,
          "$wait=WD /notstarted: WC waits for WD before WD has started (08:03), and after");
    check(!waitedFor("WM", Sim::WaitFor::Follow) && waitedFor("WM", Sim::WaitFor::Track)
              && when("WM", Sim::TrainEvent::Finished) > when("WN", Sim::TrainEvent::Finished),
          "$wait=WN /maxdelay=1: WN more than a minute late (booked at Wn 07:59), WM does not wait for it, only for "
          "the track it holds");
    check(fdStanding && std::fabs(when("FD", Sim::TrainEvent::Started) - when("FC", Sim::TrainEvent::Finished)) < 0.2
              && when("FD", Sim::TrainEvent::Finished) > when("TR", Sim::TrainEvent::Finished) + 10.0,
          QString("FD, formed of FC ($triggers) and $activated: on its track from FC's end (%1), standing past its "
                  "08:01 start until TR ends (%2)")
              .arg(when("FD", Sim::TrainEvent::Started)).arg(when("TR", Sim::TrainEvent::Finished)));
    check(when("CA", Sim::TrainEvent::Finished) > 0 && when("CB", Sim::TrainEvent::Finished) > 0
              && when("CA", Sim::TrainEvent::Finished) < when("CB", Sim::TrainEvent::Finished),
          "CA (ahead) and CB run from 08:20 in that order and end");
    check(!waitedFor("WQ", Sim::WaitFor::Follow) && when("WQ", Sim::TrainEvent::Departed, 0) > 0,
          "$wait=WR /owndelay=10: WQ, 200 s late, does not wait for WR");

    delete set;
    ActLib::TimetableSets.remove(id);
    for (int pathId = firstPath; pathId < ActLib::jestpath; ++pathId)
        ActLib::Paths[pathId] = nullptr;
    checkTimetableReversals(check);
    checkTimetableConnections(check);
    checkTimetableShunting(check);
    checkTimetableCloseSignals(check);
    return done();
}
