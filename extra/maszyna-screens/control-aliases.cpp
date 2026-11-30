// What naming a cab's controls in its model's .sd would run into, over every
// vehicle of a MaSzyna game root (task scripting 07, design 4: the
// ESD_TSREControlAlias lines). Reads the .mmd files with TSRE's own reader
// (MaszynaCab, MaszynaText), so it sees what TSRE sees: includes, their
// parameters, comments.
//
// A cab end's controls sit on its model (cab<N>model:), else on the
// vehicle's own (models:). Models used by several vehicles, or by several
// ends of one, are where a name written once can mean different things:
// - by label (option B): a label bound to different parts on one model;
// - by part (option C): a part bound to controls of different meanings on
//   one model (universals mean nothing in themselves: one universal for
//   another is no conflict), and a part serving several controls in one cab
//   end (ambiguous without a label);
// - by part and label (BC): a part bound to universals of different numbers
//   on one model (an entry fits one numbering only).
//
// Build (from this folder; Qt 6 Core):
//   T=../../src; g++ -std=c++20 -O2 -fPIC -I$T $(pkg-config --cflags Qt6Core) control-aliases.cpp \
//     $T/tsre/maszyna/MaszynaCab.cpp $T/tsre/maszyna/MaszynaText.cpp $T/tsre/maszyna/Cp1250.cpp \
//     -o /tmp/control-aliases $(pkg-config --libs Qt6Core)
// Run: /tmp/control-aliases <MaSzyna root> [--list]

#include <tsre/maszyna/MaszynaCab.h>
#include <tsre/maszyna/MaszynaText.h>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QMap>
#include <QSet>
#include <QTextStream>

namespace {

bool isUniversal(const QString &label) {
    return label.startsWith(QLatin1String("universal")) && label.size() > 9 && label[9].isDigit();
}

// "a (2: x.mmd#1) / b (1: y.mmd#0)": each value, its users' count and its first.
QString users(const QMap<QString, QStringList> &byValue) {
    QStringList out;
    for (auto i = byValue.cbegin(); i != byValue.cend(); ++i)
        out << QString("%1 (%2: %3)").arg(i.key()).arg(i.value().size()).arg(i.value().first());
    return out.join(" / ");
}

} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTextStream out(stdout);
    if (argc < 2) {
        out << "control-aliases <MaSzyna root> [--list]\n";
        return 1;
    }
    const bool list = argc > 2 && QByteArray(argv[2]) == "--list";
    const QString root = QDir::cleanPath(QString::fromLocal8Bit(argv[1])) + "/dynamic";

    // model -> label -> parts ("a+b") -> users; model -> part -> label -> users
    QMap<QString, QMap<QString, QMap<QString, QStringList>>> byLabel;
    QMap<QString, QMap<QString, QMap<QString, QStringList>>> byPart;
    QMap<QString, QSet<QString>> vehiclesOf;
    QStringList sharedInEnd;
    int vehicles = 0, ends = 0, onOwnModel = 0;

    QDirIterator it(root, {"*.mmd"}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo info(it.next());
        if (!QFileInfo::exists(info.path() + "/" + info.completeBaseName() + ".fiz"))
            continue;
        const MaszynaCab cab = MaszynaCab::read(info.path(), info.fileName());
        if (!cab.hasCab())
            continue;
        ++vehicles;
        const QString vehicle = QDir(root).relativeFilePath(info.filePath());
        for (int n = 0; n < 3; ++n) {
            const MaszynaCab::End &end = cab.ends[n];
            if (!end.defined || end.controls.isEmpty())
                continue;
            ++ends;
            QString model = end.model;
            if (model.isEmpty() || model == "none") {
                ++onOwnModel;
                MaszynaText text(info.path(), info.fileName());
                QByteArrayView token;
                model.clear();
                while (text.next(token))
                    if (MaszynaText::same(token, "models:")) {
                        if (text.next(token))
                            model = MaszynaText::decode(token).toLower();
                        break;
                    }
                if (model.isEmpty())
                    model = "(no model: " + vehicle + ")";
            }
            model = QDir::cleanPath(QDir(root).relativeFilePath(info.path()).toLower() + "/" + model);
            vehiclesOf[model] << vehicle;
            const QString who = vehicle + "#" + QString::number(n);
            QMap<QString, QSet<QString>> partsOf, labelsOf;
            for (const MaszynaCab::Control &c : end.controls) {
                const QString part = c.submodel.toLower();
                if (c.lamp || part.isEmpty() || part == "none")
                    continue;
                partsOf[c.label] << part;
                labelsOf[part] << c.label;
            }
            for (auto i = partsOf.cbegin(); i != partsOf.cend(); ++i) {
                QStringList parts(i.value().cbegin(), i.value().cend());
                parts.sort();
                byLabel[model][i.key()][parts.join("+")] << who;
            }
            for (auto i = labelsOf.cbegin(); i != labelsOf.cend(); ++i) {
                if (i.value().size() > 1) {
                    QStringList labels(i.value().cbegin(), i.value().cend());
                    labels.sort();
                    sharedInEnd << who + ": " + i.key() + " <- " + labels.join(", ");
                }
                for (const QString &label : i.value())
                    byPart[model][i.key()][label] << who;
            }
        }
    }

    int shared = 0;
    for (const QSet<QString> &v : vehiclesOf)
        shared += v.size() > 1;
    out << vehicles << " vehicles with a cab, " << ends << " cab ends with controls (" << onOwnModel
        << " on the vehicle's own model), " << vehiclesOf.size() << " models, " << shared
        << " used by several vehicles\n";

    QStringList lines;
    int bLabels = 0, bUniversals = 0;
    QSet<QString> bModels, bUniversalModels;
    for (auto m = byLabel.cbegin(); m != byLabel.cend(); ++m)
        for (auto l = m.value().cbegin(); l != m.value().cend(); ++l) {
            if (l.value().size() < 2)
                continue;
            ++bLabels;
            bModels << m.key();
            if (isUniversal(l.key())) {
                ++bUniversals;
                bUniversalModels << m.key();
            }
            lines << "B " + m.key() + " | " + l.key() + " -> " + users(l.value());
        }
    int cParts = 0, cUniversals = 0, renumbered = 0;
    QSet<QString> cModels, renumberedModels;
    for (auto m = byPart.cbegin(); m != byPart.cend(); ++m)
        for (auto p = m.value().cbegin(); p != m.value().cend(); ++p) {
            QSet<QString> meanings;
            int universals = 0;
            for (auto l = p.value().cbegin(); l != p.value().cend(); ++l) {
                const bool u = isUniversal(l.key());
                universals += u;
                meanings << (u ? QStringLiteral("universal") : l.key());
            }
            if (meanings.size() > 1) {
                ++cParts;
                cModels << m.key();
                cUniversals += universals > 0;
                lines << "C " + m.key() + " | " + p.key() + " -> " + users(p.value());
            }
            if (universals > 1) {
                ++renumbered;
                renumberedModels << m.key();
                lines << "BC " + m.key() + " | " + p.key() + " -> " + users(p.value());
            }
        }
    out << "B, by label: " << bLabels << " labels on " << bModels.size() << " models bound to different parts ("
        << bUniversals << " universals on " << bUniversalModels.size() << " models)\n";
    out << "C, by part: " << cParts << " parts on " << cModels.size()
        << " models bound to controls of different meanings (" << cUniversals << " with a universal); "
        << sharedInEnd.size() << " cab ends with a part serving several controls\n";
    out << "BC, by part and label: " << renumbered << " parts on " << renumberedModels.size()
        << " models bound to universals of different numbers\n";
    if (list) {
        for (const QString &line : lines)
            out << line << "\n";
        for (const QString &line : sharedInEnd)
            out << "END " << line << "\n";
    }
    return 0;
}
