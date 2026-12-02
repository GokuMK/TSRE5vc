/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/tests/MaszynaCabTestSuite.h>
#include <tsre/trains/CabPicker.h>
#include <tsre/trains/Eng.h>
#include <tsre/tests/TokenTestSupport.h>
#include <tsre/maszyna/E3dFile.h>
#include <tsre/maszyna/MaszynaCab.h>
#include <tsre/maszyna/MaszynaCabControls.h>
#include <tsre/maszyna/MaszynaVehicle.h>
#include <tsre/shape/E3dShape.h>
#include <tsre/sim/LocoScript.h>
#include <tsre/sim/VehicleModel.h>
#include <tsre/trains/VehicleDefinition.h>
#include <tsre/Game.h>
#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QImage>
#include <QElapsedTimer>
#include <QFile>
#include <QMap>
#include <QSet>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <limits>

namespace {

void writeFile(const QString &path, const QByteArray &bytes) {
    QFile out(path);
    if (out.open(QIODevice::WriteOnly))
        out.write(bytes);
}

bool near(float a, float b) {
    return std::fabs(a - b) <= 1e-6f * std::max(1.0f, std::fabs(b));
}

const MaszynaCab::Control *find(const MaszynaCab::End &end, const char *label) {
    for (const MaszynaCab::Control &c : end.controls)
        if (c.label == QLatin1String(label))
            return &c;
    return nullptr;
}

QString keyValue(const MaszynaCab::Control &c, const char *key) {
    for (const auto &k : c.keys)
        if (k.first == QLatin1String(key))
            return k.second;
    return QStringLiteral("(none)");
}

QStringList labels(const MaszynaCab::End &end) {
    QStringList list;
    for (const MaszynaCab::Control &c : end.controls)
        list << c.label;
    return list;
}

}

namespace {

// A cab model naming its parts' images (a screen's target's).
class ScreensShape : public ComplexShape {
public:
    QString path = "mmd-cab-screens";
    QMap<QString, QString> images;
    // Parts whose texture's file was not found: its written name only.
    QMap<QString, QString> written;
    float bounds[6] = {0, 0, 0, 0, 0, 0};
    const QString &getPathId() const override { return path; }
    bool isLoaded() const override { return true; }
    float getSize() const override { return 1; }
    const float *getBound() const override { return bounds; }
    bool getBoxPoints(QVector<float> &) override { return false; }
    void load() override {}
    void reload() override {}
    unsigned int newState() override { return 1; }
    void setAnimated(unsigned int, bool) override {}
    void updateSim(float, unsigned int) override {}
    void pushRenderItem(RenderQueue &) override {}
    void pushRenderItem(RenderQueue &, quint32, unsigned int) override {}
    void invalidateRenderState(bool) override {}
    QString partImage(const QString &part, QString *file) const override {
        const QString found = images.value(part.toLower());
        if (file != nullptr)
            *file = found;
        return found.isEmpty() ? written.value(part.toLower()) : QFileInfo(found).fileName();
    }
};

// A cab's displays from its .mmd's pyscreen lines (task scripting 07,
// design 2 of task maszyna 08): those with a document in the vehicle's
// DISPLAYS, named after the script, on the target's image at its size,
// redrawn at updatetime (the line's, else pyscreenupdatetime), the
// parameters its params; none for a script without a document or a target
// without an image.
// A screen's part (no control) in front of a control's: the mouse's own
// pick passes over the screen (the control behind its glass still worked),
// a display's pick (screens only) takes it.
void checkScreenPick(TokenTest::Suite &test) {
    const auto square = [](int part, int control, float z) {
        CabPicker::Part p;
        p.part = part;
        p.control = control;
        p.points = {-1, -1, z, 1, -1, z, 1, 1, z, -1, -1, z, 1, 1, z, -1, 1, z};
        p.center[2] = z;
        p.radius = 2.0f;
        return p;
    };
    CabPicker picker;
    picker.add(square(0, -1, 1.0f));
    picker.add(square(1, 3, 1.01f));
    const float origin[3] = {0.0f, 0.0f, 0.0f}, direction[3] = {0.0f, 0.0f, 1.0f};
    const auto identity = [](int, float *m) {
        std::fill(m, m + 16, 0.0f);
        m[0] = m[5] = m[10] = m[15] = 1.0f;
        return true;
    };
    const CabPicker::Hit plain = picker.pick(origin, direction, identity);
    const CabPicker::Hit screen = picker.pick(origin, direction, identity,
                                              [](const CabPicker::Part &p) { return p.control < 0; });
    test.check(plain.control == 3 && plain.part == 1 && screen.control == -1 && screen.part == 0,
               QString("a screen in front of a control: the mouse's pick the control (%1), a display's the screen "
                       "(part %2)").arg(plain.control).arg(screen.part));
    // A display's key of its own (task maszyna 08: no control, the .sd's
    // alias) in front of both: the mouse's pick takes it as a control, a
    // display's passes over it.
    CabPicker::Part key = square(2, -1, 0.99f);
    key.key = true;
    picker.add(key);
    const CabPicker::Hit keyed = picker.pick(origin, direction, identity);
    const CabPicker::Hit behind = picker.pick(origin, direction, identity,
                                              [](const CabPicker::Part &p) { return p.control < 0 && !p.key; });
    test.check(keyed.part == 2 && keyed.control == -1 && behind.part == 0,
               QString("a display's key of its own in front: the mouse's pick the key (part %1), a display's the "
                       "screen behind (part %2)").arg(keyed.part).arg(behind.part));
}

// A cab shape with the .sd alias lines a test gives.
class AliasedCab : public E3dShape {
  public:
    using E3dShape::E3dShape;
    QVector<ShapeControls::Alias> aliases;
    const QVector<ShapeControls::Alias> &controlAliases() const override { return aliases; }
    const QStringList &controlAliasProblems() const override {
        static const QStringList none;
        return none;
    }
};

void checkScreenDisplays(TokenTest::Suite &test) {
    // In a game folder (ShapeDisplays::documentFile: a vehicle's DISPLAYS
    // under TRAINS/TRAINSET), beside another vehicle whose DISPLAYS a
    // dynamic/ line names ([[Trainset]]).
    QTemporaryDir root;
    QDir(root.path()).mkpath("TRAINS/TRAINSET/pkp/v/DISPLAYS");
    QDir(root.path()).mkpath("TRAINS/TRAINSET/pkp/other/DISPLAYS");
    QDir folder(root.filePath("TRAINS/TRAINSET/pkp/v"));
    QFile(folder.filePath("v.fiz")).open(QIODevice::WriteOnly);
    QFile mmd(folder.filePath("v.mmd"));
    mmd.open(QIODevice::WriteOnly);
    mmd.write("cab1definition:\n"
              "-1.2 1.5 7.3 1.2 1.5 8.55\n"
              "pyscreen: { scripts/rozklad_ente target: ekran_ente parameters: tex=\"./a/b\"&tex2=c }\n"
              "pyscreen: { scripts/no_such_screen target: radio updatetime: 100 }\n"
              "pyscreen: ekrany en76ks_renderer\n"
              "pyscreen: brak scripts/brak\n"
              "pyscreen: { dynamic/pkp/other/atm target: radio }\n"
              "pyscreen: { dynamic/pkp/other/en76ks_renderer target: ekran_ente }\n"
              "pyscreen: { scripts/pixel target: pixel }\n"
              "pyscreen: { dynamic/pkp/v/timetable_ep07p target: book }\n"
              "pyscreenupdatetime: 250\n"
              "universal3: tft_up rot -30 0 0\n");
    mmd.close();
    for (const QString &name : {folder.filePath("DISPLAYS/rozklad_ente.rml"), folder.filePath("DISPLAYS/en76ks_renderer.rml"),
                                folder.filePath("DISPLAYS/brak.rml"), root.filePath("TRAINS/TRAINSET/pkp/other/DISPLAYS/atm.rml"),
                                folder.filePath("DISPLAYS/pixel.rml")}) {
        QFile document(name);
        document.open(QIODevice::WriteOnly);
        document.write("<rml><body/></rml>");
    }
    QImage(64, 32, QImage::Format_RGBA8888).save(folder.filePath("ente.png"));
    QImage(128, 64, QImage::Format_RGBA8888).save(folder.filePath("ekrany.png"));
    const std::shared_ptr<const MaszynaVehicle> vehicle = MaszynaVehicle::read(folder.path(), "v");
    if (vehicle == nullptr) {
        test.check(false, "a vehicle with pyscreen lines read");
        return;
    }
    ScreensShape cab;
    cab.images.insert("ekran_ente", folder.filePath("ente.png"));
    cab.images.insert("ekrany", folder.filePath("ekrany.png"));
    cab.images.insert("radio", folder.filePath("ekrany.png"));
    cab.written.insert("pixel", "pixel_tlo");
    cab.images.insert("book", folder.filePath("ekrany.png"));
    const MaszynaCabControls controls(vehicle, 1);
    // A frame key's alias by the model's part: the control's submodel, or
    // its _off or _on part (a model with only those).
    const int up = controls.controlOfPart("TFT_UP", QString());
    test.check(up >= 0 && controls.controlOfPart("tft_up_off", QString()) == up
                       && controls.controlOfPart("tft_up_on", "universal3") == up
                       && controls.controlOfPart("tft_up_off", "universal4") == -1
                       && controls.controlOfPart("tft_upper", QString()) == -1,
               QString("a control by its model's part: its submodel, its _off and _on parts (%1)").arg(up));
    const QVector<ShapeDisplays::Display> displays = controls.displays(cab);
    const auto params = [](const ShapeDisplays::Display &d) {
        QStringList out;
        for (auto it = d.params.cbegin(); it != d.params.cend(); ++it)
            out << it.key() + "=" + it.value();
        return out.join('&');
    };
    QStringList seen;
    for (const ShapeDisplays::Display &d : displays)
        seen << QString("%1 %2 %3 %4x%5 %6 %7").arg(d.name, d.image, d.part).arg(d.resolution[0]).arg(d.resolution[1])
                        .arg(double(d.refreshSeconds)).arg(params(d));
    // A dynamic/ line: the named folder's document (atm), else by its
    // file name the vehicle's own (en76ks_renderer).
    test.check(displays.size() == 6 && displays[2].name == "atm"
                       && QFileInfo(displays[2].document)
                                  == QFileInfo(root.filePath("TRAINS/TRAINSET/pkp/other/DISPLAYS/atm.rml"))
                       && displays[3].name == "en76ks_renderer"
                       && QFileInfo(displays[3].document) == QFileInfo(folder.filePath("DISPLAYS/en76ks_renderer.rml")),
               "a dynamic/ pyscreen line ([[Trainset]]): the named vehicle's DISPLAYS first, else the vehicle's own: "
                       + seen.join(" | "));
    test.check(displays.size() >= 2 && displays[0].name == "rozklad_ente" && displays[0].image == "ente.png"
                       && displays[0].part == "ekran_ente" && displays[0].resolution[0] == 64
                       && displays[0].resolution[1] == 32 && std::abs(displays[0].refreshSeconds - 0.25f) < 1e-6f
                       && displays[0].input == ShapeDisplays::Display::Input::Eng
                       && params(displays[0]) == "tex=./a/b&tex2=c"
                       && QFileInfo(displays[0].document) == QFileInfo(folder.filePath("DISPLAYS/rozklad_ente.rml"))
                       && displays[1].name == "en76ks_renderer" && displays[1].image == "ekrany.png"
                       && displays[1].resolution[0] == 128,
               "a cab's displays from its pyscreen lines: a document's (rozklad_ente, en76ks_renderer), none "
               "without a document here, in the assets or TSRE's (no_such_screen) or a target's image (brak): " + seen.join(" | "));
    // A target whose texture's file was not found (the Pixel XC4's, in
    // MaSzyna's scripts/): its written name, a 512 x 512 canvas.
    test.check(displays.size() == 6 && displays[4].name == "pixel" && displays[4].image == "pixel_tlo"
                       && displays[4].resolution[0] == 512 && displays[4].resolution[1] == 512,
               "a target whose texture's file was not found: its written name, 512 x 512: " + seen.join(" | "));
    // A MaSzyna script a TSRE document stands for (the EP07P's book: TSRE's
    // timetable book), none of its own name.
    test.check(displays.size() == 6 && displays[5].name == "timetable_ep07p"
                       && QFileInfo(displays[5].document).fileName() == "timetable.rml",
               "the EP07P's timetable_ep07p: TSRE's timetable book: " + (displays.size() == 6 ? displays[5].document : QString()));
}

}

int TsreTests::runMmdCabSuite(bool verbose) {
    TokenTest::Suite test{"[tests:mmd-cab]", verbose};
    QTemporaryDir dir;
    writeFile(dir.path() + "/a.mmd",
              "models: body.t3d endmodels\n"
              "internaldata:\n"
              "horn1: { soundset: [ a.wav b.wav ] range: 900 }\n"
              "mainctrl: before rot 1 0 0\n"
              "cab1definition:\n"
              "cablight: 1 1 1 1 1 1 1 1 1\n"
              "-1.2 1.5 7.35 1.2 1.5 8.5\n"
              "driver1angle: 10 -5\n"
              "driver1pos: 0.92 3.35 7.3\n"
              "driver1sitpos: -0.76 3.1 7.71\n"
              "scndctrl: early rot 0.1 0 0\n"
              "cab1model: \\veh/Kabina_A.t3d\n"
              "mainctrl: { Nastawnik rot -0.0197 0.0 0.1 sound0: a.wav sound-1: b.wav soundinc: { soundmain: c.wav }\n"
              "            type: push foo: soundproofing: [ 0.2 1 0.2 0.05 0.0025 0.0025 ] }\n"
              "cab2definition:\n"
              "-1.2 1.5 -8.55 1.2 1.5 -7.3\n"
              "driver2sitpos: 1 2 3\n"
              "driver2pos: 4 5 6\n"
              "cab2model: veh/kabina_b.t3d\n"
              "brakectrl: object01 rotvar 0.073 0.07 0.1 5 0.2\n"
              "pipepress: { strzalka rot 1.0 0 0.5 }\n"
              "i-mainbreaker: wylszybki\n"
              "i-resistors: { oporki soundinc: x.wav }\n"
              "i-doors: 2 drzwi\n"
              "brakes: 1 2 brk rot 0.5 0 0\n"
              "clock: analog\n"
              "dirkey: knob rot 0.08 0.01 0.1sounddec: x.wav\n"
              "pyscreen: timetable scripts/timetable\n"
              "pyscreen: { scripts/sterownik target: ekran updatetime: 100 }\n"
              "pyscreenupdatetime: 50\n"
              "i-edenabled foo\n"
              "unknown_sw: bar rot 1 2 3\n"
              "pydestinationsign: { scripts/led parameters: a=b instance: name }\n"
              "destinationsignbackground: make:scripts/led?dummy=1\n"
              "couplingdisconnect_sw: sprzeg2 mov -0.1 0 0.1 soundinc: cisza.wav sounddec: cisza.wav }\n"
              "i-doors: dvere\n"
              "i-battery: bateria\n"
              "sand_bt: piasek mov -0.007 0 0.2\n"
              "include cab0.inc (p2) end\n"
              "oiltemp: x rot 1 0 0\n");
    writeFile(dir.path() + "/cab0.inc",
              "cab0definition:\n"
              "-1 1 -1 1 2 1\n"
              "driver0pos: 0 2 0\n"
              "cab0model: veh/(p1).t3d\n"
              "oilpress: needle rot 1 0 0\n");

    const MaszynaCab cab = MaszynaCab::read(dir.path(), "a.mmd", {"name", "maszynownia"});
    const MaszynaCab::End &one = cab.ends[1], &two = cab.ends[2], &zero = cab.ends[0];
    test.check(cab.hasCab() && one.defined && two.defined && zero.defined, "three cabs");
    test.check(near(one.box[0], -1.2f) && near(one.box[2], 7.35f) && near(one.box[5], 8.5f),
               "cablight:'s nine numbers passed over, the box after them");
    test.check(one.hasAngle && near(one.angle[0], 10.0f) && near(one.angle[1], -5.0f) && one.hasPosition
                       && near(one.position[0], 0.92f) && near(one.position[2], 7.3f) && one.hasSitting
                       && near(one.sitting[0], -0.76f),
               "angle (yaw, pitch), head and seated head in MaSzyna's order");
    test.check(one.model == "veh/kabina_a.t3d", "the cab's model in lower case, / and no leading one: " + one.model);
    test.check(labels(one)
                       == QStringList({"mainctrl", "brakectrl", "pipepress", "i-mainbreaker", "i-resistors",
                                       "i-doors", "brakes", "clock_seconds", "clock_minutes", "clock_hours",
                                       "dirkey", "couplingdisconnect_sw", "i-doors", "sand_bt"}),
               "cab 1: nothing before its definition, what came before its model cleared, cab 2's section "
               "read too, nothing after cab0definition: " + labels(one).join(' '));
    test.check(labels(two)
                       == QStringList({"brakectrl", "pipepress", "i-mainbreaker", "i-resistors", "i-doors",
                                       "brakes", "clock_seconds", "clock_minutes", "clock_hours", "dirkey",
                                       "couplingdisconnect_sw", "i-doors", "sand_bt"}),
               "cab 2: from its own section: " + labels(two).join(' '));
    test.check(!two.hasAngle && !two.hasPosition && two.hasSitting && near(two.sitting[2], 3.0f)
                       && two.model == "veh/kabina_b.t3d",
               "a head after the seated head is out of order and passed over");
    test.check(labels(zero) == QStringList({"oilpress", "oiltemp"}) && zero.hasPosition
                       && zero.model == "veh/maszynownia.t3d",
               "cab 0 from an include with its (pN), to the end: " + labels(zero).join(' ') + " " + zero.model);

    const MaszynaCab::Control *main = find(one, "mainctrl");
    test.check(main != nullptr && main->submodel == "Nastawnik" && main->animation == MaszynaCab::Animation::Rotate
                       && near(main->scale, -0.0197f) && near(main->offset, 0.0f) && near(main->friction, 0.1f)
                       && main->type == MaszynaCab::Type::Push && !main->lamp,
               "a block: submodel as written, rot, scale, offset, friction, type: push");
    test.check(main != nullptr && keyValue(*main, "sound0") == "a.wav" && keyValue(*main, "sound-1") == "b.wav"
                       && keyValue(*main, "soundinc") == "{ soundmain: c.wav }" && keyValue(*main, "foo") == ""
                       && keyValue(*main, "soundproofing") == "0.2",
               "block keys: sounds by value, a sound block, an unknown key without a value, soundproofing's set");
    const MaszynaCab::Control *brake = find(two, "brakectrl");
    test.check(brake != nullptr && brake->interpolated && brake->animationName == "rotvar"
                       && near(brake->endValue, 5.0f) && near(brake->endScale, 0.2f)
                       && brake->type == MaszynaCab::Type::Toggle,
               "old syntax with rotvar's end value and scale; toggle by default");
    const MaszynaCab::Control *pipe = find(two, "pipepress");
    test.check(pipe != nullptr && near(pipe->scale, 0.1f) && near(pipe->friction, 0.5f),
               "a pressure gauge's scale times 0.1");
    const MaszynaCab::Control *breaker = find(two, "i-mainbreaker");
    const MaszynaCab::Control *resistors = find(two, "i-resistors");
    const MaszynaCab::Control *doors = find(two, "i-doors");
    test.check(breaker != nullptr && breaker->lamp && breaker->submodel == "wylszybki" && resistors != nullptr
                       && resistors->lamp && resistors->submodel == "oporki"
                       && keyValue(*resistors, "soundinc") == "x.wav" && doors != nullptr && doors->lamp
                       && doors->index[0] == 2 && doors->submodel == "drzwi",
               "lamps: a word, a block, i-doors: with its number");
    const MaszynaCab::Control *brakes = find(two, "brakes");
    const MaszynaCab::Control *seconds = find(two, "clock_seconds");
    const MaszynaCab::Control *minutes = find(two, "clock_minutes");
    const MaszynaCab::Control *hours = find(two, "clock_hours");
    const MaszynaCab::Control *dirkey = find(two, "dirkey");
    test.check(brakes != nullptr && brakes->index[0] == 1 && brakes->index[1] == 2 && brakes->submodel == "brk"
                       && near(brakes->scale, 0.05f) && dirkey != nullptr && dirkey->submodel == "knob"
                       && near(dirkey->friction, 0.1f),
               "brakes: i j and a pressure gauge, a number by its leading digits");
    test.check(seconds != nullptr && seconds->word == "analog" && seconds->submodel == "ClockShand"
                       && seconds->animation == MaszynaCab::Animation::Rotate && near(seconds->scale, 1.0f / 60.0f)
                       && seconds->keys.isEmpty() && seconds->soundSubmodel.isEmpty() && minutes != nullptr
                       && minutes->word == "analog" && minutes->submodel == "ClockMhand"
                       && near(minutes->scale, 1.0f / 60.0f) && hours != nullptr && hours->word == "analog"
                       && hours->submodel == "ClockHhand" && near(hours->scale, 1.0f / 12.0f),
               "clock: analog, its three hands (TTrain's clock gauges)");
    test.check(two.screens.size() == 2 && two.screens[0].target == "timetable"
                       && two.screens[0].script == "scripts/timetable" && two.screens[1].target == "ekran"
                       && two.screens[1].script == "scripts/sterownik" && two.screens[1].keys.size() == 1
                       && two.screenUpdateMs == 50,
               "Python screens, old and block; pyscreenupdatetime");
    const MaszynaCab::Control *coupling = find(two, "couplingdisconnect_sw");
    const MaszynaCab::Control *sand = find(two, "sand_bt");
    test.check(coupling != nullptr && coupling->submodel == "sprzeg2" && near(coupling->scale, -0.1f)
                       && coupling->keys.isEmpty() && sand != nullptr && sand->submodel == "piasek"
                       && near(sand->friction, 0.2f),
               "unknown labels passed over with their words: a destination sign, block keys without their block");
    test.check(two.controls.size() > 11 && two.controls[11].label == "i-doors" && two.controls[11].index[0] == 0
                       && two.controls[11].submodel == "i-battery:" && find(two, "i-battery") == nullptr,
               "a known entry takes its words whatever they are: i-doors: without its number eats the next label");
    test.check(cab.problems.size() == 1 && cab.problems[0] == "i-doors: \"dvere\" is no number",
               "a word that is no number is a problem: " + cab.problems.join("; "));
    test.check(!MaszynaCab::read(dir.path(), "missing.mmd").hasCab(), "no file, no cab");

    // The clock's seconds: the gauge clock_seconds: loads (its part, its
    // ticks), turned to ClockShand by clock: analog, the ET22's order; the
    // ST43's has clock: analog before and after it; without clock: analog
    // it is not the clock's.
    writeFile(dir.path() + "/clock.mmd",
              "cab1definition:\n-1 1 -1 1 2 1\ndriver1pos: 0 2 0\ncab1model: k.t3d\n"
              "clock_seconds: {\n ClockMhand rot 0 0 0\n soundinc: { soundmain: tick.wav range: 2.5 }\n"
              " sounddec: { soundmain: tick.wav range: 2.5 }\n}\n"
              "clock: analog\n");
    writeFile(dir.path() + "/clock2.mmd",
              "cab1definition:\n-1 1 -1 1 2 1\ndriver1pos: 0 2 0\ncab1model: k.t3d\n"
              "clock: analog\nclock_seconds: { ClockMhand rot 0 0 0 soundinc: tock.wav }\nclock: analog\n");
    writeFile(dir.path() + "/clock3.mmd",
              "cab1definition:\n-1 1 -1 1 2 1\ndriver1pos: 0 2 0\ncab1model: k.t3d\n"
              "clock_seconds: { ClockMhand rot 0 0 0 soundinc: tock.wav }\n");
    const MaszynaCab::End et22 = MaszynaCab::read(dir.path(), "clock.mmd").ends[1];
    const MaszynaCab::End st43 = MaszynaCab::read(dir.path(), "clock2.mmd").ends[1];
    const MaszynaCab::End none = MaszynaCab::read(dir.path(), "clock3.mmd").ends[1];
    const QStringList hands({"clock_seconds", "clock_minutes", "clock_hours"});
    const MaszynaCab::Control *tick = find(et22, "clock_seconds");
    test.check(labels(et22) == hands && tick != nullptr && tick->submodel == "ClockShand" && tick->word == "analog"
                       && near(tick->scale, 1.0f / 60.0f) && tick->soundSubmodel == "ClockMhand"
                       && keyValue(*tick, "soundinc") == "{ soundmain: tick.wav range: 2.5 }"
                       && keyValue(*tick, "sounddec") == "{ soundmain: tick.wav range: 2.5 }",
               "clock_seconds: then clock: analog: the second hand keeps its ticks, at its first part: "
                       + labels(et22).join(' '));
    const MaszynaCab::Control *tock = find(st43, "clock_seconds");
    test.check(labels(st43) == hands && tock != nullptr && tock->submodel == "ClockShand" && tock->word == "analog"
                       && tock->soundSubmodel == "ClockMhand" && keyValue(*tock, "soundinc") == "tock.wav",
               "clock: analog around clock_seconds:: one of each hand, the ticks loaded between: "
                       + labels(st43).join(' '));
    const MaszynaCab::Control *alone = find(none, "clock_seconds");
    test.check(labels(none) == QStringList({"clock_seconds"}) && alone != nullptr && alone->word.isEmpty()
                       && alone->submodel == "ClockMhand",
               "clock_seconds: without clock: analog: a gauge as written, not the clock's");
    checkScreenDisplays(test);
    checkScreenPick(test);
    return test.finish();
}

int TsreTests::runMmdCabCorpusSuite(bool verbose) {
    TokenTest::Suite test{"[tests:mmd-cab-corpus]", verbose};
    const QString root = QDir::cleanPath(Game::root) + "/dynamic";
    if (!QFileInfo(root).isDir()) {
        qInfo() << "[tests:mmd-cab-corpus] SKIP: no dynamic/ in the game root" << Game::root;
        return 0;
    }
    QElapsedTimer timer;
    timer.start();
    int files = 0, withCab = 0, drivable = 0, controls = 0;
    int doorsWithoutNumber = 0, shortEntries = 0, baseFiles = 0;
    QSet<QString> cabModels;
    QMap<QString, int> animations;
    QStringList problems;
    QDirIterator it(root, {"*.mmd"}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo info(it.next());
        if (!QFileInfo::exists(info.path() + "/" + info.completeBaseName() + ".fiz"))
            continue;
        const MaszynaCab cab = MaszynaCab::read(info.path(), info.fileName());
        ++files;
        if (!cab.problems.isEmpty()) {
            // The pack's own: i-doors: without its number, entries short of
            // a number, base files in cfg/ whose includes are beside the
            // vehicles including them.
            const QString all = cab.problems.join(", ");
            if (all.startsWith("i-doors: ") && cab.problems.size() == 1)
                ++doorsWithoutNumber;
            else if (all.contains("is no number"))
                ++shortEntries;
            else if (info.path().endsWith("/cfg"))
                ++baseFiles;
            else if (problems.size() < 8)
                problems << QDir(root).relativeFilePath(info.filePath()) + ": " + all;
        }
        if (!cab.hasCab())
            continue;
        ++withCab;
        bool drives = false;
        for (int n = 1; n <= 2; ++n)
            for (const MaszynaCab::Control &c : cab.ends[n].controls)
                drives = drives || c.label == "mainctrl" || c.label == "jointctrl" || c.label == "brakectrl"
                         || c.label == "dirkey";
        for (const MaszynaCab::End &end : cab.ends)
            for (const MaszynaCab::Control &c : end.controls) {
                ++controls;
                if (!c.lamp)
                    ++animations[c.animationName.isEmpty() ? QStringLiteral("(none)") : c.animationName];
            }
        if (drives) {
            ++drivable;
            const QString model = !cab.ends[1].model.isEmpty() ? cab.ends[1].model : cab.ends[2].model;
            cabModels.insert(QDir::cleanPath(info.path().toLower() + "/" + model));
        }
    }
    const qint64 ms = timer.elapsed();
    QStringList summary;
    for (auto i = animations.cbegin(); i != animations.cend(); ++i)
        summary << QString("%1 %2").arg(i.key()).arg(i.value());
    qInfo().noquote() << "[tests:mmd-cab-corpus]" << files << "vehicles in" << ms << "ms;" << withCab << "with a cab,"
                      << drivable << "drivable," << cabModels.size() << "cab models;" << controls
                      << "controls in all cabs;" << summary.join(", ");
    test.check(problems.isEmpty() && doorsWithoutNumber == 77 && shortEntries == 3 && baseFiles == 2,
               QString("only the pack's own errors: %1 i-doors: without its number, %2 entries short of a number, "
                       "%3 base files; others: %4")
                       .arg(doorsWithoutNumber)
                       .arg(shortEntries)
                       .arg(baseFiles)
                       .arg(problems.join("; ")));
    // The review's counts (reports/mmd-cab-controls.md, 2026-11-10), with
    // the 8 EN57 units (pkp/en57km_v1/*czoper*) its script missed: their
    // .mmd starts with a UTF-8 byte order mark before its include, which
    // MaSzyna's parser skips.
    test.check(files == 1453, QString("the review's 1453 vehicles (%1)").arg(files));
    test.check(withCab == 1117, QString("1117 with a cab (%1)").arg(withCab));
    test.check(drivable == 666, QString("666 drivable (%1)").arg(drivable));
    test.check(cabModels.size() == 291, QString("the review's 291 cab models (%1)").arg(cabModels.size()));

    // The cabs' windows and side doors (task sound 04, rule R5): over every
    // distinct cab end with controls (its model, end and universals), against
    // the content review's hand-made truth with side doors counted
    // (reports/mmd-cab-windows.md, 2026-11-16). Its 406 cab ends are 408
    // here: the EN57 AKM 2013's four, whose `(p1)` model names its script
    // could not read, without openings; less the ST44 12xx cargo cabs'
    // two, counted twice there (their book cover universal0 or universal1).
    {
        QElapsedTimer windowsTimer;
        windowsTimer.start();
        QSet<QString> seen;
        int ends = 0, withOpenings = 0, openings = 0, left = 0, right = 0, mains = 0, inverted = 0;
        // Some cabs' openings, "label submodel side[ main][ inverted]", by
        // their model (relative to dynamic/) and end.
        QHash<QString, QStringList> some;
        const QStringList watched = {"pkp/et22_v3/201e/kabina_a.e3d 1", "pkp/et22_v3/201e/kabina_b.e3d 2",
                                     "pkp/303e_v1/303e-409/303e_4]kabina_a.e3d 1",
                                     "pkp/st44_v2/st44_a.e3d 1", "pkp/4e_v1/4e-grey/102e_2]kabina_a.e3d 1",
                                     "pkp/en57akl_v1/components/szafa_akl.e3d 1",
                                     "pkp/vectron_v1/cab/kabina1_niska.e3d 1", "pkp/wmb10_v1/kabina_b.e3d 2"};
        QDirIterator vehicles(root, {"*.mmd"}, QDir::Files, QDirIterator::Subdirectories);
        while (vehicles.hasNext()) {
            const QFileInfo info(vehicles.next());
            if (!QFileInfo::exists(info.path() + "/" + info.completeBaseName() + ".fiz"))
                continue;
            const std::shared_ptr<const MaszynaVehicle> vehicle = MaszynaVehicle::read(info.path(), info.completeBaseName());
            if (vehicle == nullptr)
                continue;
            for (int n = 1; n <= 2; ++n) {
                const MaszynaCab::End &end = vehicle->cab().ends[n];
                const bool controlled = std::any_of(end.controls.begin(), end.controls.end(),
                                                    [](const MaszynaCab::Control &c) { return !c.lamp; });
                if (end.model.isEmpty() || !controlled)
                    continue;
                const QString path = MaszynaVehicle::modelPath(info.path(), end.model, QString());
                if (!QFileInfo(path).isFile())
                    continue;
                const QString model = QDir(root).relativeFilePath(path);
                QStringList signature{model.toLower(), QString::number(n)};
                for (const MaszynaCab::Control &c : end.controls)
                    if (!c.lamp && c.label.startsWith(QLatin1String("universal")))
                        signature << QString("%1 %2 %3 %4 %5 %6")
                                             .arg(c.label, c.submodel.toLower(), c.animationName)
                                             .arg(double(c.scale), 0, 'f', 4)
                                             .arg(double(c.offset), 0, 'f', 4)
                                             .arg(int(c.type));
                const QString key = signature.join('|');
                if (seen.contains(key))
                    continue;
                seen.insert(key);
                QString error;
                const std::shared_ptr<const E3dModel> e3d = E3dFile::read(path, &error, true);
                if (e3d == nullptr)
                    continue;
                ++ends;
                const std::vector<CabOpening> found = MaszynaCabControls::findOpenings(end, n, *e3d, vehicle->width);
                withOpenings += found.empty() ? 0 : 1;
                QStringList listed;
                for (const CabOpening &o : found) {
                    ++openings;
                    ++(o.side < 0 ? left : right);
                    mains += o.main ? 1 : 0;
                    inverted += o.inverted ? 1 : 0;
                    const MaszynaCab::Control &c = end.controls[o.control];
                    listed << QString("%1 %2 %3%4%5")
                                      .arg(c.label, c.submodel, o.side < 0 ? "left" : "right",
                                           o.main ? QStringLiteral(" main") : QString(),
                                           o.inverted ? QStringLiteral(" inverted") : QString());
                }
                const QString which = model + " " + QString::number(n);
                if (watched.contains(which) && !some.contains(which))
                    some.insert(which, listed);
            }
        }
        qInfo().noquote() << "[tests:mmd-cab-corpus] openings:" << ends << "distinct cab ends in"
                          << windowsTimer.elapsed() << "ms;" << withOpenings << "with openings," << openings
                          << "openings (" << left << "left," << right << "right)," << mains << "main," << inverted
                          << "inverted";
        test.check(ends == 408 && withOpenings == 214 && openings == 382 && left == 165 && right == 217
                           && mains == 368 && inverted == 9,
                   QString("the review's openings: 408 distinct cab ends (%1), 214 with openings (%2), its 324 "
                           "windows and 58 side doors (%3), 165 left (%4), 217 right (%5), 368 sides (%6), the 9 "
                           "inverted drop windows of the 4e grey and EP08 (%7)")
                           .arg(ends).arg(withOpenings).arg(openings).arg(left).arg(right).arg(mains).arg(inverted));
        const auto openingsOf = [&](const char *which) { return some.value(QString::fromLatin1(which)).join(", "); };
        test.check(openingsOf("pkp/et22_v3/201e/kabina_a.e3d 1")
                                   == "universal3 szyba_mechu right main, universal4 plane19 left main"
                           && openingsOf("pkp/et22_v3/201e/kabina_b.e3d 2")
                                      == "universal3 szyba_mechu right main, universal4 plane19 left main",
                   "ET22: the driver's window on the right, the other on the left, in both cabs: "
                           + openingsOf("pkp/et22_v3/201e/kabina_a.e3d 1") + "; "
                           + openingsOf("pkp/et22_v3/201e/kabina_b.e3d 2"));
        test.check(openingsOf("pkp/303e_v1/303e-409/303e_4]kabina_a.e3d 1")
                           == "universal1 box09 right main, universal2 drzwi left main",
                   "303e: a window on the right, the door on the left: "
                           + openingsOf("pkp/303e_v1/303e-409/303e_4]kabina_a.e3d 1"));
        test.check(openingsOf("pkp/st44_v2/st44_a.e3d 1")
                           == "universal2 okno_odchyl right, universal1 OKNO_MECHANIK right main",
                   "ST44: the sliding window main, the vent pane beside it not: "
                           + openingsOf("pkp/st44_v2/st44_a.e3d 1"));
        test.check(openingsOf("pkp/4e_v1/4e-grey/102e_2]kabina_a.e3d 1").contains("universal1 box09 right main inverted"),
                   "4e grey: its drop window inverted: " + openingsOf("pkp/4e_v1/4e-grey/102e_2]kabina_a.e3d 1"));
        test.check(some.contains("pkp/en57akl_v1/components/szafa_akl.e3d 1")
                           && openingsOf("pkp/en57akl_v1/components/szafa_akl.e3d 1").isEmpty(),
                   "EN57 AKL: the locker's doors no openings (the vehicle's width)");
        test.check(openingsOf("pkp/vectron_v1/cab/kabina1_niska.e3d 1")
                           == "universal2 okno_lewe left main, universal4 okno_prawe right main",
                   "Vectron: two windows, their latches not: " + openingsOf("pkp/vectron_v1/cab/kabina1_niska.e3d 1"));
        test.check(openingsOf("pkp/wmb10_v1/kabina_b.e3d 2").contains("ramie_drzwi_l right main"),
                   "WMB10: the door main over its small panes: " + openingsOf("pkp/wmb10_v1/kabina_b.e3d 2"));
    }

    // ET22 (pkp/et22_v3/201e.mmd:139-238, cab0.mmd).
    const QString et22 = root + "/pkp/et22_v3";
    if (QFileInfo::exists(et22 + "/201e.mmd")) {
        const MaszynaCab cab = MaszynaCab::read(et22, "201e.mmd");
        const MaszynaCab::End &one = cab.ends[1], &two = cab.ends[2];
        test.check(one.model == "201e/kabina_a.t3d" && two.model == "201e/kabina_b.t3d" && cab.ends[0].defined,
                   "ET22: kabina_a, kabina_b, the engine room from its include");
        test.check(near(one.position[0], 0.92f) && near(one.position[1], 3.35f) && near(one.position[2], 7.3f)
                           && near(one.sitting[0], -0.76f) && near(two.position[2], -7.3f)
                           && near(two.sitting[0], 0.76f) && near(one.box[2], 7.35f) && near(two.box[2], -8.55f),
                   "ET22: heads, seated heads and boxes as written");
        test.check(labels(one) == labels(two) && one.controls.size() > 50,
                   QString("ET22: both cabs the same %1 controls, written once after cab 2").arg(one.controls.size()));
        const MaszynaCab::Control *main = find(one, "mainctrl");
        test.check(main != nullptr && main->submodel == "nastawnik" && near(main->scale, -0.0197f)
                           && near(main->friction, 0.1f) && keyValue(*main, "sound48") != "(none)",
                   "ET22: the main controller, 48 notches' sounds");
        const MaszynaCab::Control *breaker = find(one, "i-mainbreaker");
        test.check(breaker != nullptr && breaker->lamp && breaker->submodel == "wylszybki", "ET22: a lamp");
    }
    return test.finish();
}

int TsreTests::runMmdCabScriptSuite(bool verbose) {
    TokenTest::Suite test{"[tests:mmd-cab-script]", verbose};
    const QString folder = QDir::cleanPath(Game::root) + "/dynamic/pkp/et22_v3";
    if (!QFileInfo(folder).isDir()) {
        qInfo() << "[tests:mmd-cab-script] SKIP: no dynamic/pkp/et22_v3 in the game root" << Game::root;
        return 0;
    }
    const auto et22 = MaszynaVehicles::definition(folder, "201e|201e-037.mmd");
    const std::shared_ptr<const VehicleDefinition::Cab3D> cab = et22 ? et22->cab3DOf() : nullptr;
    test.check(cab != nullptr && cab->viewpoints.size() == 4 && !cab->mirrored,
               "ET22: a 3D cab at each end, standing and seated");
    if (cab == nullptr || cab->viewpoints.size() != 4)
        return test.finish();
    const auto &front = cab->viewpoints[0], &rear = cab->viewpoints[2], &seated = cab->viewpoints[1];
    test.check(near(seated.position[0], -0.76f) && near(seated.position[2], 7.71f) && near(seated.start[1], 0.0f)
                       && seated.shape == front.shape && near(cab->viewpoints[3].position[0], 0.76f),
               "the seated place after the standing one, in the same cab");
    test.check(front.hiddenParts == QStringList({"cab1"}) && seated.hiddenParts == QStringList({"cab1"})
                       && rear.hiddenParts == QStringList({"cab2"}) && cab->lightClass[0] == "cab1"
                       && cab->lightClass[1] == "cab2",
               "its low-poly interior's cab<N> hidden from cab N, and lit by its light");
    test.check(front.shape.endsWith("201e/kabina_a.e3d") && rear.shape.endsWith("201e/kabina_b.e3d")
                       && QFileInfo(front.shape).isFile() && QFileInfo(rear.shape).isFile(),
               "its cab models' files, .e3d for .t3d: " + front.shape);
    test.check(near(front.position[0], 0.92f) && near(front.position[2], 7.3f) && near(front.start[1], 0.0f)
                       && near(rear.position[2], -7.3f) && near(rear.start[1], 180.0f),
               "the heads at driver1pos and driver2pos, looking toward their ends");
    test.check(front.hasBox && near(front.box[1], 2.0f) && near(front.box[4], 3.3f) && near(front.box[2], 7.35f)
                       && near(front.box[5], 8.5f),
               "the box: the head 0.5 to 1.8 m over the cab's floor");
    const std::shared_ptr<const CabControls> controls = et22->cab3DControlsAt(false);
    test.check(controls != nullptr && et22->cab3DControlsAt(true) != nullptr && controls != et22->cab3DControlsAt(true)
                       && controls->drawsBody() && controls->module() == "maszyna.cab" && controls->count() > 50,
               "controls for each end, drawn on top of the body, read by maszyna.cab");
    if (controls == nullptr)
        return test.finish();
    const auto &end = static_cast<const MaszynaCabControls &>(*controls).end();
    const auto index = [&](const char *label) {
        for (int i = 0; i < end.controls.size(); ++i)
            if (end.controls[i].label == QLatin1String(label))
                return i;
        return -1;
    };
    // A control by the part it uses (task scripting 07: the .sd's
    // ESD_TSREControlAlias): any case, its label a check; a part serving
    // two worked controls only with a label; none for a part no control
    // uses or a label that does not use it.
    {
        int universal = -1, shared = -1, sharedOther = -1;
        for (int i = 0; i < end.controls.size() && universal < 0; ++i)
            if (end.controls[i].label.startsWith("universal") && !end.controls[i].submodel.isEmpty())
                universal = i;
        for (int i = 0; i < end.controls.size() && shared < 0; ++i)
            for (int k = i + 1; k < end.controls.size(); ++k) {
                const MaszynaCab::Control &a = end.controls[i], &b = end.controls[k];
                if (!a.lamp && !b.lamp && MaszynaCabControls::worked(a.label) && MaszynaCabControls::worked(b.label)
                        && a.label != b.label && !a.submodel.isEmpty()
                        && a.submodel.compare(b.submodel, Qt::CaseInsensitive) == 0) {
                    shared = i;
                    sharedOther = k;
                    break;
                }
            }
        const bool byPart = universal >= 0
                && controls->controlOfPart(end.controls[universal].submodel.toUpper(), QString()) == universal
                && controls->controlOfPart(end.controls[universal].submodel, end.controls[universal].label) == universal
                && controls->controlOfPart(end.controls[universal].submodel, "mainctrl") == -1
                && controls->controlOfPart("no_such_part", QString()) == -1
                && controls->label(universal) == end.controls[universal].label;
        const bool several = shared < 0
                || (controls->controlOfPart(end.controls[shared].submodel, QString()) == -2
                    && controls->controlOfPart(end.controls[shared].submodel, end.controls[sharedOther].label)
                            == sharedOther);
        test.check(byPart && several, QString("a control by its part (%1), a shared part (%2) by its label too")
                                              .arg(universal >= 0 ? end.controls[universal].label : QString("none"),
                                                   shared >= 0 ? end.controls[shared].submodel : QString("none")));
    }
    // The cab model bound: its parts for the mouse from the file read again.
    {
        const QFileInfo model(front.shape);
        E3dShape shape(model.filePath(), model.fileName(), model.path());
        shape.load();
        const std::unique_ptr<CabPose> pose = shape.isLoaded() ? controls->bind(shape, front.shape) : nullptr;
        const CabPicker::Loaded loaded = pose ? pose->pickerJob()() : CabPicker::Loaded();
        QSet<int> picked;
        if (loaded.picker)
            for (const CabPicker::Part &part : loaded.picker->parts())
                picked.insert(part.control);
        test.check(shape.isLoaded() && loaded.picker != nullptr && picked.size() > 30,
                   QString("the mouse's parts: %1 controls").arg(picked.size()));
    }
    // A cab's .sd aliases resolved (task maszyna 08, the user, 2026-12-02):
    // a `<display>.<key>` on a part no control uses a key of its own
    // (MaSzyna's screen buttons without an .mmd entry: the EN57AL's al-km
    // cabs, the 34WE), taken by the mouse's parts; one on a control's part
    // the control's name; one on a missing part, or not a display's key, or
    // naming a control, told.
    {
        const QFileInfo model(front.shape);
        AliasedCab shape(model.filePath(), model.fileName(), model.path());
        shape.load();
        const std::unique_ptr<CabPose> pose = shape.isLoaded() ? controls->bind(shape, front.shape) : nullptr;
        // A part no control uses, with triangles: of those the mouse's parts
        // take as keys, the first.
        std::vector<int> bareParts;
        for (int part = 0; part < shape.partCount(); ++part)
            if (!shape.partName(part).isEmpty() && controls->controlOfPart(shape.partName(part), QString()) == -1)
                bareParts.push_back(part);
        int bare = -1;
        const CabPicker::Loaded all = pose ? pose->pickerJob(bareParts)() : CabPicker::Loaded();
        if (all.picker)
            for (const CabPicker::Part &part : all.picker->parts())
                if (bare < 0 && part.key && part.control == -1 && !part.points.empty())
                    bare = part.part;
        int universal = -1;
        for (int i = 0; i < end.controls.size() && universal < 0; ++i)
            if (end.controls[i].label.startsWith("universal") && !end.controls[i].submodel.isEmpty()
                    && controls->controlOfPart(end.controls[i].submodel, QString()) == i)
                universal = i;
        bool resolved = false, picked = false;
        QStringList problems;
        if (pose && bare >= 0 && universal >= 0) {
            const QString bareName = shape.partName(bare);
            shape.aliases = {{"screen.key1", bareName.toUpper(), QString()},
                             {"screen.key2", end.controls[universal].submodel, QString()},
                             {"screen.key3", "no_such_part", QString()},
                             {"notakey", bareName, QString()},
                             {"screen.key4", bareName, "mainctrl"}};
            std::vector<QString> names;
            std::vector<std::pair<int, QString>> keyParts;
            Eng::resolveCabAliases(*controls, shape, model.fileName(), names, keyParts, problems);
            bool allBare = !keyParts.empty();
            for (const auto &[part, name] : keyParts)
                allBare = allBare && name == "screen.key1"
                          && shape.partName(part).compare(bareName, Qt::CaseInsensitive) == 0;
            resolved = allBare && size_t(universal) < names.size() && names[size_t(universal)] == "screen.key2"
                    && problems.size() == 3;
            std::vector<int> parts;
            for (const auto &[part, name] : keyParts)
                parts.push_back(part);
            const CabPicker::Loaded loaded = pose->pickerJob(parts)();
            if (loaded.picker)
                for (const CabPicker::Part &part : loaded.picker->parts())
                    picked = picked || (part.key && part.control == -1 && part.part == bare && !part.points.empty());
        }
        test.check(resolved && picked,
                   QString("a display's key on a part no control uses (%1): its own key %2, the mouse's part %3; a "
                           "control's part its name; %4 problems told (a missing part, not a key, a control named)")
                           .arg(bare >= 0 ? shape.partName(bare) : QString("none")).arg(resolved).arg(picked)
                           .arg(problems.size()));
    }
    test.check(MaszynaCabControls::worked("mainctrl") && MaszynaCabControls::worked("compressor_sw")
                       && MaszynaCabControls::worked("universal3") && !MaszynaCabControls::worked("pipepress")
                       && !MaszynaCabControls::worked("i-mainbreaker"),
               "the mouse works levers, switches, buttons and universals; not needles and lamps");

    const QString locoFolder = QDir::current().filePath(QString("appdata/") + Game::AppDataVersion + "/scripts/loco");
    Sim::LocoScripts scripts(locoFolder);
    std::unique_ptr<Sim::VehicleModel> model = scripts.make(et22);
    test.check(model != nullptr, "ET22 gets its script");
    if (!model)
        return test.finish();
    Sim::VehicleInputs in;
    in.dt = 0.01;
    in.cab = true;
    in.lineVoltage = 3000.0;
    in.brakePipe = 500000.0;
    in.brakePipeVolume = 0.0169;
    in.speed = 10.0;
    Sim::VehicleOutputs out;
    const auto step = [&](int steps) {
        for (int i = 0; i < steps; ++i) {
            out.events.clear();
            model->step(in, out);
        }
    };
    const auto cabCommand = [&](const char *label, const Sim::MessageValue &value) {
        model->command({QString("cab.%1").arg(index(label)), value});
    };
    std::vector<double> values;
    std::shared_ptr<const CabStops> stops;
    const auto valueOf = [&](const char *label) {
        values.clear();
        model->cabValues(*controls, in.speed, values, &stops);
        const int i = index(label);
        return i >= 0 && size_t(i) < values.size() ? values[size_t(i)] : std::numeric_limits<double>::quiet_NaN();
    };
    step(1);
    valueOf("mainctrl");
    const auto stopsOf = [&](const char *label) {
        const int i = index(label);
        return stops != nullptr && i >= 0 && size_t(i) < stops->size() ? (*stops)[size_t(i)] : std::vector<double>();
    };
    const std::vector<double> main = stopsOf("mainctrl"), brake = stopsOf("brakectrl"), dir = stopsOf("dirkey");
    test.check(main.size() == 49 && main.front() == 0.0 && main.back() == 48.0 && dir == std::vector<double>({-1, 0, 1})
                       && stopsOf("localbrake").size() == 11 && stopsOf("compressor_sw").empty(),
               QString("stops: the main controller 0 to 48, the direction key -1 to 1, the local brake 0 to 10, "
                       "a switch none (main %1)").arg(main.size()));
    QStringList brakeText;
    for (double p : brake)
        brakeText << QString::number(p);
    test.check(brake.size() >= 4 && std::is_sorted(brake.begin(), brake.end()),
               "the train brake handle's stops, its .fiz positions in order: " + brakeText.join(' '));

    test.check(std::fabs(valueOf("tachometer") - 36.0) < 1e-6 && std::fabs(valueOf("pipepress") - 5.0) < 1e-6,
               QString("gauges: km/h (%1), bar (%2)").arg(valueOf("tachometer")).arg(valueOf("pipepress")));
    // Its clock (clock_seconds: then clock: analog) at 13:25:42.7 of the
    // run's second day.
    in.time = 86400.0 + 13 * 3600.0 + 25 * 60.0 + 42.7;
    step(1);
    const int secondHand = index("clock_seconds");
    test.check(secondHand >= 0 && end.controls[secondHand].soundSubmodel == "ClockMhand"
                       && !end.controls[secondHand].keys.isEmpty() && valueOf("clock_seconds") == 42.0
                       && valueOf("clock_minutes") == 25.0
                       && std::fabs(valueOf("clock_hours") - (13.0 + 25.0 / 60.0)) < 1e-9,
               QString("the clock's hands: whole seconds (%1), whole minutes (%2), the hour and its minutes (%3)")
                       .arg(valueOf("clock_seconds")).arg(valueOf("clock_minutes")).arg(valueOf("clock_hours")));
    cabCommand("mainctrl", 6.0);
    step(5);
    test.check(valueOf("mainctrl") == 6.0, QString("the main controller dragged to 6 shows 6 (%1)").arg(valueOf("mainctrl")));
    cabCommand("mainctrl", QString("-"));
    step(5);
    test.check(valueOf("mainctrl") == 5.0, "the wheel steps it back to 5");
    if (brake.size() >= 4) {
        cabCommand("brakectrl", brake[2]);
        step(5);
        test.check(valueOf("brakectrl") == brake[2],
                   QString("the train brake handle set to position %1 shows it (%2)").arg(brake[2]).arg(valueOf("brakectrl")));
    }
    cabCommand("dirkey", 1.0);
    step(5);
    test.check(valueOf("dirkey") == 1.0, "the direction key forward");
    const double before = valueOf("brakeprofile_sw");
    cabCommand("brakeprofile_sw", QString("press"));
    cabCommand("brakeprofile_sw", QString("release"));
    step(1);
    test.check(before == 0.0 && valueOf("brakeprofile_sw") == 1.0, "a switch TSRE models nothing of still turns");
    // The switches maszyna.auxiliaries works (2026-11-13): the compressor's
    // and the heating's, on and off at a hot start, turned; their lamps; the
    // low voltage the converter's 110 V; with the controller at 5 (one
    // branch of motors) the second and third ammeters 0.
    const double compressorBefore = valueOf("compressor_sw");
    cabCommand("compressor_sw", QString("press"));
    cabCommand("compressor_sw", QString("release"));
    cabCommand("trainheating_sw", QString("press"));
    cabCommand("trainheating_sw", QString("release"));
    step(1);
    test.check(compressorBefore == 1.0 && valueOf("compressor_sw") == 0.0 && valueOf("trainheating_sw") == 1.0
                       && valueOf("i-trainheating") == 1.0 && valueOf("lvoltage") == 110.0
                       && valueOf("hvcurrent2") == 0.0 && valueOf("hvcurrent3") == 0.0 && valueOf("hvcurrent1") >= 0.0,
               QString("the compressor's switch turned off (from %1 to %2), the heating's on (%3, its lamp %4), the "
                       "low voltage %5 V, the ammeters %6 %7 %8")
                       .arg(compressorBefore).arg(valueOf("compressor_sw")).arg(valueOf("trainheating_sw"))
                       .arg(valueOf("i-trainheating")).arg(valueOf("lvoltage")).arg(valueOf("hvcurrent1"))
                       .arg(valueOf("hvcurrent2")).arg(valueOf("hvcurrent3")));
    cabCommand("main_on_bt", QString("press"));
    step(1);
    const double held = valueOf("main_on_bt");
    cabCommand("main_on_bt", QString("release"));
    step(1);
    test.check(held == 1.0 && valueOf("main_on_bt") == 0.0, "a button held while pressed");
    test.check(!std::isnan(valueOf("i-mainbreaker")) && !std::isnan(valueOf("i-resistors")),
               QString("lamps given (the breaker's %1)").arg(valueOf("i-mainbreaker")));

    // Its windows (task sound 04): universal3 the driver's window on the
    // right, universal4 the left, each the loco's window there: a click on
    // the glass opens it as the window keys do, the keys move the glass.
    {
        QStringList listed;
        for (const CabOpening &o : controls->openings())
            listed << QString("%1 %2%3").arg(end.controls[o.control].label, o.side < 0 ? "left" : "right",
                                              o.main ? QStringLiteral(" main") : QString());
        const auto loco = [&](const char *name) { return Sim::Message{QString(), out.values.value(name)}.flag(); };
        const bool shut = valueOf("universal3") == 0.0 && valueOf("universal4") == 0.0 && !loco("windowRight");
        cabCommand("universal3", QString("press"));
        cabCommand("universal3", QString("release"));
        step(1);
        const bool clicked = valueOf("universal3") == 1.0 && loco("windowRight") && loco("windowRightFront")
                             && !loco("windowLeft");
        model->command({QStringLiteral("windowLeft"), QStringLiteral("toggle")});
        step(1);
        const bool keyed = valueOf("universal4") == 1.0 && loco("windowLeft") && loco("windowLeftFront");
        cabCommand("universal3", QString("press"));
        cabCommand("universal3", QString("release"));
        model->command({QStringLiteral("windowLeft"), QStringLiteral("toggle")});
        step(1);
        const bool closed = valueOf("universal3") == 0.0 && valueOf("universal4") == 0.0 && !loco("windowRight")
                            && !loco("windowLeft");
        test.check(listed.join(", ") == "universal3 right main, universal4 left main" && shut && clicked && keyed
                           && closed,
                   QString("ET22's windows (%1): shut at the start %2; a click on the right glass opens the loco's "
                           "right window %3; Ctrl+Q opens the left and moves its glass %4; both shut again %5")
                           .arg(listed.join(", ")).arg(shut).arg(clicked).arg(keyed).arg(closed));
    }

    // ST44's cab: a switch without an entry sent to the loco by its label
    // (maszyna.auxiliaries takes fuelpump_sw) and shown at its value; its
    // start button (main_on_bt, circuitBreaker "close") MaSzyna's main
    // switch, starting the engine only with the fuel pump on; "open" (a stop
    // button's) stopping it.
    const QString st44Folder = QDir::cleanPath(Game::root) + "/dynamic/pkp/st44_v2";
    if (QFileInfo(st44Folder).isDir()) {
        const auto st44 = MaszynaVehicles::definition(st44Folder, "st44-1030|st44-1030.mmd");
        const std::shared_ptr<const CabControls> st44Controls = st44 ? st44->cab3DControlsAt(false) : nullptr;
        std::unique_ptr<Sim::VehicleModel> loco = st44Controls ? scripts.make(st44) : nullptr;
        test.check(loco != nullptr, "ST44 gets its script and its cab's controls");
        if (!loco)
            return test.finish();
        const auto &st44End = static_cast<const MaszynaCabControls &>(*st44Controls).end();
        const auto at = [&](const char *label) {
            for (int i = 0; i < st44End.controls.size(); ++i)
                if (st44End.controls[i].label == QLatin1String(label))
                    return i;
            return -1;
        };
        Sim::VehicleOutputs st44Out;
        in.speed = 0.0;
        const auto run = [&](double seconds) {
            for (int i = 0; i < int(seconds / in.dt); ++i) {
                st44Out.events.clear();
                loco->step(in, st44Out);
            }
        };
        const auto click = [&](const char *label) {
            loco->command({QString("cab.%1").arg(at(label)), QString("press")});
            loco->command({QString("cab.%1").arg(at(label)), QString("release")});
        };
        const auto shown = [&](const char *label) {
            std::vector<double> v;
            loco->cabValues(*st44Controls, in.speed, v, nullptr);
            const int i = at(label);
            return i >= 0 && size_t(i) < v.size() ? v[size_t(i)] : std::numeric_limits<double>::quiet_NaN();
        };
        const auto state = [&] { return Sim::Message{QString(), st44Out.values.value("engineState")}.text(); };
        run(1.0);
        const bool hot = shown("fuelpump_sw") == 1.0 && state() == "running";
        click("fuelpump_sw");
        run(90.0);
        const bool starved = shown("fuelpump_sw") == 0.0 && state() == "stopped";
        click("main_on_bt");
        run(20.0);
        const bool noFuel = state() == "stopped";
        click("fuelpump_sw");
        click("main_on_bt");
        run(45.0);
        const bool started = shown("fuelpump_sw") == 1.0 && state() == "running";
        // Its cab model has no stop button: main_off_bt's command.
        loco->command({QStringLiteral("circuitBreaker"), QString("open")});
        run(90.0);
        const bool stopped = state() == "stopped";
        // Its vent pane (task sound 04): beside the window on the right, not
        // its side's main opening, still a switch of its own.
        {
            const auto flag = [&](const char *name) { return Sim::Message{QString(), st44Out.values.value(name)}.flag(); };
            click("universal2");
            run(0.1);
            const bool vent = shown("universal2") == 1.0 && shown("universal1") == 0.0 && !flag("windowRight");
            click("universal1");
            run(0.1);
            const bool window = shown("universal1") == 1.0 && flag("windowRight");
            test.check(vent && window, QString("ST44's vent pane its own switch %1, its window the loco's right window %2")
                                               .arg(vent).arg(window));
        }
        test.check(at("fuelpump_sw") >= 0 && hot && starved && noFuel && started && stopped,
                   QString("ST44's cab: its fuel pump switch on at a hot start %1; turned off, the engine stops %2; "
                           "its start button without fuel does nothing %3, with it starts the engine %4; the main "
                           "switch off stops it %5")
                           .arg(hot).arg(starved).arg(noFuel).arg(started).arg(stopped));
    }
    // The Elf 22WE's inverter switches (task maszyna 08): invertertoggle1_bt,
    // a turned switch, at its inverter's state; a click turns it and the
    // inverter off, another back on.
    const QString elfFolder = QDir::cleanPath(Game::root) + "/dynamic/pkp/elf_v1";
    const QString elfRow = MaszynaVehicles::firstRow(elfFolder, "22we-a");
    if (!elfRow.isEmpty()) {
        const auto elf = MaszynaVehicles::definition(elfFolder, elfRow);
        const std::shared_ptr<const CabControls> elfControls = elf ? elf->cab3DControlsAt(false) : nullptr;
        std::unique_ptr<Sim::VehicleModel> loco = elfControls ? scripts.make(elf) : nullptr;
        test.check(loco != nullptr, "the Elf gets its script and its cab's controls");
        if (!loco)
            return test.finish();
        const auto &elfEnd = static_cast<const MaszynaCabControls &>(*elfControls).end();
        int toggle = -1;
        for (int i = 0; i < elfEnd.controls.size(); ++i)
            if (elfEnd.controls[i].label == QLatin1String("invertertoggle1_bt"))
                toggle = i;
        Sim::VehicleOutputs elfOut;
        in.speed = 0.0;
        in.place = 0;
        const auto run = [&](double seconds) {
            for (int i = 0; i < int(seconds / in.dt); ++i) {
                elfOut.events.clear();
                loco->step(in, elfOut);
            }
        };
        const auto shown = [&] {
            std::vector<double> v;
            loco->cabValues(*elfControls, in.speed, v, nullptr);
            return toggle >= 0 && size_t(toggle) < v.size() ? v[size_t(toggle)] : std::numeric_limits<double>::quiet_NaN();
        };
        const auto active = [&] { return Sim::Message{QString(), elfOut.values.value("inverter1Active", -1.0)}.number(); };
        const auto click = [&] {
            loco->command({QString("cab.%1").arg(toggle), QString("press")});
            loco->command({QString("cab.%1").arg(toggle), QString("release")});
        };
        run(1.0);
        const double shownOn = shown(), activeOn = active();
        click();
        run(0.1);
        const double shownOff = shown(), activeOff = active();
        click();
        run(0.1);
        const double shownBack = shown(), activeBack = active();
        // Its radio (task maszyna 08, the Koliber): the channel and volume
        // buttons do nothing with the radio off; on, they step the channel
        // (1 to 10) and the volume (eighths).
        const auto at = [&](const char *label) {
            for (int i = 0; i < elfEnd.controls.size(); ++i)
                if (elfEnd.controls[i].label == QLatin1String(label))
                    return i;
            return -1;
        };
        const auto press = [&](const char *label) {
            loco->command({QString("cab.%1").arg(at(label)), QString("press")});
            loco->command({QString("cab.%1").arg(at(label)), QString("release")});
            run(0.1);
        };
        const auto number = [&](const char *name) { return Sim::Message{QString(), elfOut.values.value(name, -1.0)}.number(); };
        press("radiochannelnext_sw");
        const double channelOff = number("radioChannel");
        press("radio_sw");
        press("radiochannelnext_sw");
        press("radiochannelnext_sw");
        press("radiovolumeprev_sw");
        const double channelOn = number("radioChannel"), volume = number("radioVolume");
        for (int i = 0; i < 12; ++i)
            press("radiochannelnext_sw");
        const double channelTop = number("radioChannel");
        test.check(at("radiochannelnext_sw") >= 0 && channelOff == 1.0 && channelOn == 3.0
                           && std::fabs(volume - 0.625) < 1e-9 && channelTop == 10.0,
                   QString("the Elf's radio: its channel button with the radio off does nothing (%1); on, two "
                           "presses to channel %2, volume down to %3, the channel at most 10 (%4)")
                           .arg(channelOff).arg(channelOn).arg(volume).arg(channelTop));
        in.place = -1;
        test.check(toggle >= 0 && shownOn == 1.0 && activeOn == 1.0 && shownOff == 0.0 && activeOff == 0.0
                           && shownBack == 1.0 && activeBack == 1.0,
                   QString("the Elf's inverter switch: on with its inverter (%1 %2), a click turns both off (%3 %4), "
                           "another back on (%5 %6)")
                           .arg(shownOn).arg(activeOn).arg(shownOff).arg(activeOff).arg(shownBack).arg(activeBack));
    }
    // 4e grey (task sound 04): its drop window written the other way (0
    // open), shut at the start at 1, unlike MaSzyna, where it starts open.
    const QString greyFolder = QDir::cleanPath(Game::root) + "/dynamic/pkp/4e_v1";
    const QString greyRow = MaszynaVehicles::firstRow(greyFolder, "4e-ep-zez_grey");
    if (!greyRow.isEmpty()) {
        const auto grey = MaszynaVehicles::definition(greyFolder, greyRow);
        const std::shared_ptr<const CabControls> greyControls = grey ? grey->cab3DControlsAt(false) : nullptr;
        std::unique_ptr<Sim::VehicleModel> loco = greyControls ? scripts.make(grey) : nullptr;
        if (loco) {
            int window = -1;
            for (const CabOpening &o : greyControls->openings())
                if (o.inverted && o.side > 0)
                    window = o.control;
            Sim::VehicleOutputs greyOut;
            const auto shown = [&] {
                greyOut.events.clear();
                loco->step(in, greyOut);
                std::vector<double> v;
                loco->cabValues(*greyControls, in.speed, v, nullptr);
                return window >= 0 && size_t(window) < v.size() ? v[size_t(window)] : -1.0;
            };
            const double start = shown();
            loco->command({QStringLiteral("windowRight"), QStringLiteral("toggle")});
            const double opened = shown();
            test.check(window >= 0 && start == 1.0 && opened == 0.0,
                       QString("4e grey: its inverted window shut at the start (%1), Ctrl+Shift+Q opens it (%2)")
                               .arg(start).arg(opened));
        } else {
            test.check(false, "4e grey gets its script and its cab's controls (" + greyRow + ")");
        }
    }
    return test.finish();
}
