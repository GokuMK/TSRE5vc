#include <contentCase/ContentCaseExecution.h>
#include <contentCase/ContentCaseDocument.h>
#include <tsre/fileFunctions/TS.h>
#include <QTemporaryDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QCoreApplication>
#include <QProcess>
#include <QSet>
#include <QDateTime>
#include <QtEndian>
#include <stdexcept>
namespace {
void check(bool ok, const QString &message) {
    if (!ok)
        throw std::runtime_error(message.toStdString());
}
void put(const QString &path, const QByteArray &bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    check(f.open(QIODevice::WriteOnly), "write fixture " + path);
    check(f.write(bytes) == bytes.size(), "fixture bytes");
}
QByteArray get(const QString &path) {
    QFile f(path);
    check(f.open(QIODevice::ReadOnly), "read fixture " + path);
    return f.readAll();
}
QByteArray word(quint32 n) {
    QByteArray b(4, Qt::Uninitialized);
    qToLittleEndian(n, b.data());
    return b;
}
QByteArray wide(const QString &s) {
    QByteArray b;
    for (auto c : s) {
        char v[2];
        qToLittleEndian<quint16>(c.unicode(), v);
        b.append(v, 2);
    }
    return b;
}
QByteArray string(const QString &s) {
    QByteArray b(2, Qt::Uninitialized);
    qToLittleEndian<quint16>(s.size(), b.data());
    return b + wide(s);
}
QByteArray block(TS::TokenId id, QByteArray payload) {
    payload.prepend(char(0));
    return word(id) + word(payload.size()) + payload;
}
QByteArray binary(QByteArray body) { return QByteArray("SIMISA@@@@@@@@@@JINX0s1b________") + body; }
QByteArray zip(const QByteArray &plain) {
    return QByteArray("SIMISA@F") + word(plain.size() - 16) + "@@@@" +
           qCompress(plain.mid(16)).mid(4);
}
QMap<QString, QByteArray> snapshot(const QString &root) {
    QMap<QString, QByteArray> result;
    QDirIterator it(root, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const auto f = it.fileInfo();
        result[QDir(root).relativeFilePath(f.filePath()) + (f.isDir() ? "/" : "")] =
            f.isDir() ? QByteArray() : get(f.filePath());
    }
    return result;
}
const QByteArray shape =
    binary(block(TS::shape, block(TS::images, word(1) + block(TS::image, string("Bark.ace")))));
int command(const QStringList &args) {
    QProcess p;
    p.start(QCoreApplication::applicationFilePath(), QStringList{"--command"} + args);
    check(p.waitForFinished(30000), "execution CLI timeout");
    return p.exitCode();
}
void fixture(const QString &root, const QString &route = "RouteOne") {
    const auto base = root + "/routes/" + route;
    put(base + '/' + route + ".trk", "Tr_RouteFile ( Name ( RouteOne ) )");
    put(base + "/world/test.w", "Tr_WorldFile ( Static ( FileName ( Tree.s ) ) )\r\n");
    put(base + "/shapes/TREE.s", shape);
    put(base + "/textures/bark.ace", "opaque ACE bytes\0unchanged");
}
// exactPath, the spelling check behind every move: lookups where they prove the
// spelling, the folder's listing elsewhere; the answers must be the listing's.
void exactPathTests() {
    QTemporaryDir tmp;
    check(tmp.isValid(), "exactPath temporary directory");
    const QString root = tmp.path();
    const QString polish = QString::fromUtf8("Dir/\xc5\x81\xc3\xb3\x64\xc5\xba.ace"); // Łódź.ace
    for (const QString &name : {QString("Dir/File.s"), QString("Dir/.hidden"),
                                QString("Dir/123_4"), polish})
        put(root + '/' + name, "x");
    for (const QString &name : {QString("Dir"), QString("Dir/File.s"), QString("Dir/.hidden"),
                                QString("Dir/123_4"), polish})
        check(ContentCase::exactPath(root, name), "exact: " + name);
    for (const QString &name :
         {QString("dir/File.s"), QString("Dir/file.s"), QString("Dir/FILE.S"), QString("DIR"),
          QString("Dir/Missing.s"), QString("Dir/File.s/x"), QString("Dir/F*"),
          QString("Dir/File.?"), QString(), QString("Dir/"), QString("./Dir"),
          QString("Dir//File.s"), QString("../Dir"), QString("Dir/../Dir/File.s"),
          QString::fromUtf8("Dir/\xc5\x82\xc3\xb3\x64\xc5\xba.ace"), root + "/Dir"})
        check(!ContentCase::exactPath(root, name), "not exact: " + name);
    // A name and its case-swapped twin, where the filesystem keeps both.
    put(root + "/Pair/Mixed.s", "first");
    if (!QFileInfo::exists(root + "/Pair/mIXED.S")) {
        put(root + "/Pair/mIXED.S", "twin");
        check(ContentCase::exactPath(root, "Pair/Mixed.s") &&
                  ContentCase::exactPath(root, "Pair/mIXED.S") &&
                  !ContentCase::exactPath(root, "Pair/MIXED.s"),
              "case-swapped twins: each spelling exact");
    }
#ifndef Q_OS_WIN
    check(QFile::link(root + "/Dir/Nowhere", root + "/Dir/Broken"), "broken link fixture");
    check(ContentCase::exactPath(root, "Dir/Broken") && !ContentCase::exactPath(root, "Dir/broken"),
          "a broken link is an entry");
#endif
    // Past MAX_PATH, where Windows uses the listing.
    QString deep = "Dir";
    while (deep.size() < 300)
        deep += "/Deep_Folder_Name";
    put(root + '/' + deep + "/Leaf.s", "x");
    check(ContentCase::exactPath(root, deep + "/Leaf.s"), "exact long path");
    check(!ContentCase::exactPath(root, deep + "/leaf.s") &&
              !ContentCase::exactPath(root, deep.left(deep.lastIndexOf('/')) +
                                                "/deep_folder_name/Leaf.s"),
          "long path with another spelling");
}
} // namespace
void runExecutionTests() {
    exactPathTests();
    QString error;
    QByteArray output;
    const QByteArray plain = "SIMISA@@@@@@@@@@JINX0w1t______\r\nTr_WorldFile ( comment ( untouched "
                             ") Static ( FileName ( \"tree.s\" ) ) )\r\n";
    const QByteArray expected = QByteArray(plain).replace("tree.s", "LargeTree.s");
    auto le = QByteArray("\xff\xfe", 2) + wide(QString::fromUtf8(plain));
    auto be = le;
    for (int i = 0; i < be.size(); i += 2)
        std::swap(be[i], be[i + 1]);
    auto bom = QByteArray("\xef\xbb\xbf", 3) + plain;
    auto latin = plain;
    latin.replace("untouched", QByteArray("caf\xe9", 4));
    const auto wideZip = QByteArray("\xff\xfe", 2) + wide("SIMISA@F") + word(le.size() - 34) +
                         wide("@@@@@@") + qCompress(le.mid(34)).mid(4);
    for (const auto &bytes : {plain, zip(plain), le, be, bom, latin, wideZip}) {
        const auto doc = ContentCase::inspectDocument(bytes, "w");
        check(doc.valid && doc.fields.size() == 1, "patch fixture parsed");
        const bool patched = ContentCase::patchDocument(
            bytes, "w", {{0, 0, "tree.s", "LargeTree.s"}}, output, error);
        check(patched, "text patch (" + QString::fromLatin1(bytes.left(5).toHex()) + ", " +
                           doc.encoding + ", compressed=" + QString::number(doc.compressed) +
                           "): " + error);
        const auto result = ContentCase::inspectDocument(output, "w");
        check(result.fields[0].values[0].text == "LargeTree.s", "edited text scalar");
        check(result.compressed == doc.compressed && result.encoding == doc.encoding,
              "text encoding/compression preserved");
        if (bytes == plain)
            check(output == expected, "all unrelated plain text bytes preserved");
        if (bytes == latin)
            check(output == QByteArray(latin).replace("tree.s", "LargeTree.s"),
                  "legacy bytes preserved");
        if (bytes == bom)
            check(output == QByteArray(bom).replace("tree.s", "LargeTree.s"), "UTF8 BOM preserved");
    }
    const auto originalBinary =
        binary(block(TS::shape, block(TS::shape_header, word(2) + word(3) + word(0x12345678)) +
                                    block(TS::images, word(2) + block(TS::image, string("A.ace")) +
                                                          block(TS::image, string("B.ace")))));
    const auto expectedBinary = binary(
        block(TS::shape, block(TS::shape_header, word(2) + word(3) + word(0x12345678)) +
                             block(TS::images, word(2) + block(TS::image, string("LongerA.ace")) +
                                                   block(TS::image, string("b.ace")))));
    for (const auto &bytes : {originalBinary, zip(originalBinary)}) {
        check(ContentCase::patchDocument(bytes, "s",
                                         {{0, 0, "A.ace", "LongerA.ace"}, {1, 0, "B.ace", "b.ace"}},
                                         output, error),
              "binary patch: " + error);
        if (bytes == originalBinary)
            check(output == expectedBinary,
                  "binary ancestors resized; every unrelated payload byte preserved");
        if (bytes != originalBinary) {
            QByteArray size(4, Qt::Uninitialized);
            qToBigEndian<quint32>(qFromLittleEndian<quint32>(output.constData() + 8), size.data());
            check(qUncompress(size + output.mid(16)) == expectedBinary.mid(16),
                  "compressed binary exact payload");
        }
    }
    check(!ContentCase::patchDocument(plain, "w", {{0, 0, "WRONG.s", "Tree.s"}}, output, error),
          "stale scalar rejected");
    const auto sd = QByteArray("SIMISA@@@@@@@@@@JINX0t1b________") +
                    block(TS::shape, string("Tree.s") + block(TS::ESD_Detail_Level, word(3)));
    const auto editedSd =
        QByteArray("SIMISA@@@@@@@@@@JINX0t1b________") +
        block(TS::shape, string("LongerTree.s") + block(TS::ESD_Detail_Level, word(3)));
    check(ContentCase::patchDocument(sd, "sd", {{0, 0, "Tree.s", "LongerTree.s"}}, output, error) &&
              output == editedSd,
          "SD root string patch preserves metadata and updates block length");

    QTemporaryDir tmp;
    check(tmp.isValid(), "execution temporary directory");

    // Fixed runtime directories are normalized and merged before the content
    // graph is analyzed. Exact canonical spellings win; no colliding bytes are
    // discarded, and the whole operation remains rollback-safe.
    const auto bootstrapRoot = tmp.path() + "/Bootstrap";
    put(bootstrapRoot + "/TRAINS/Trainset/Product/Same.ace", "same bytes");
    put(bootstrapRoot + "/TRAINS/Trainset/Product/Different.ace", "canonical bytes");
    put(bootstrapRoot + "/TRAINS/Trainset/Product/OnlyUpper.ace", "upper only");
    put(bootstrapRoot + "/Trains/Trainset/Product/Same.ace", "same bytes");
    put(bootstrapRoot + "/Trains/Trainset/Product/Different.ace", "alternate bytes");
    put(bootstrapRoot + "/Trains/Trainset/Product/OnlyMixed.ace", "mixed only");
    put(bootstrapRoot + "/Trains/Consists/Example.con", "Train ( TrainCfg ( Example ) )");
    put(bootstrapRoot + "/routes/Route/activities/openrails/marker.bin", "nested OR activity");
    const auto bootstrapInitial = snapshot(bootstrapRoot);
    const auto rootSpellings = QDir(bootstrapRoot).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    const bool separateCoreVariants =
        rootSpellings.contains("TRAINS") && rootSpellings.contains("Trains");
    const auto bootstrapped = ContentCase::execute(
        bootstrapRoot, {}, tmp.path() + "/BootstrapJournal", error);
    check(!bootstrapped.isEmpty() &&
              (!separateCoreVariants || bootstrapped["status"] == "partial"),
          "core directory bootstrap: " + error +
              QString::fromUtf8(QJsonDocument(bootstrapped).toJson()));
    const auto canonicalRootSpellings =
        QDir(bootstrapRoot).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    const auto canonicalTrainSpellings =
        QDir(bootstrapRoot + "/TRAINS").entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    check(QFileInfo::exists(bootstrapRoot + "/TRAINS/TRAINSET/Product/OnlyUpper.ace") &&
              QFileInfo::exists(bootstrapRoot + "/TRAINS/TRAINSET/Product/OnlyMixed.ace") &&
              QFileInfo::exists(bootstrapRoot + "/TRAINS/CONSISTS/Example.con") &&
              QFileInfo::exists(
                  bootstrapRoot + "/ROUTES/Route/ACTIVITIES/OPENRAILS/marker.bin") &&
              canonicalRootSpellings.contains("TRAINS") &&
              !canonicalRootSpellings.contains("Trains") &&
              canonicalTrainSpellings.contains("TRAINSET") &&
              !canonicalTrainSpellings.contains("Trainset"),
          "core directory variants are merged into canonical runtime paths");
    if (separateCoreVariants) {
        check(get(bootstrapRoot + "/TRAINS/TRAINSET/Product/Different.ace") ==
                  "canonical bytes" &&
                  bootstrapped["bootstrap"].toObject()["identicalEntriesVaulted"].toInt() == 1 &&
                  bootstrapped["bootstrapConflicts"].toArray().size() == 1,
              "canonical collision wins while identical and different alternates are retained");
        const auto bootstrapConflict =
            bootstrapped["bootstrapConflicts"].toArray().first().toObject();
        const auto bootstrapJournalDirectory =
            QFileInfo(bootstrapped["journal"].toString()).absolutePath();
        check(bootstrapConflict["kept"] ==
                  "TRAINS/TRAINSET/Product/Different.ace" &&
                  get(bootstrapJournalDirectory + '/' + bootstrapConflict["vault"].toString()) ==
                      "alternate bytes",
              "conflicting alternate bytes remain in the recovery vault");
    }
    check(ContentCase::rollback(bootstrapRoot, bootstrapped["journal"].toString(), error),
          "core bootstrap rollback: " + error);
    check(snapshot(bootstrapRoot) == bootstrapInitial,
          "core bootstrap rollback restores every original path and byte");

    // A clean update tree is overlaid by case-insensitive path. Existing target
    // spelling is retained, update bytes win, new files are added, and the
    // complete overlay plus subsequent case repair has one rollback journal.
    const auto overlayRoot = tmp.path() + "/Overlay";
    put(overlayRoot + "/TRAINS/TRAINSET/Product/Same.ace", "same bytes");
    put(overlayRoot + "/TRAINS/TRAINSET/Product/Changed.ace", "old bytes");
    put(overlayRoot + "/TRAINS/TRAINSET/Product/CASE.ace", "old case bytes");
    put(overlayRoot + "/TRAINS/TRAINSET/common.cab/Cab/NIGHT/Panel.ace", "panel bytes");
    put(overlayRoot + "/TRAINS/CONSISTS/Update.con", "Train ( TrainCfg ( Old ) )");
    const auto updateRoot = tmp.path() + "/Update";
    put(updateRoot + "/Trains/Trainset/Product/Same.ace", "same bytes");
    put(updateRoot + "/Trains/Trainset/Product/Changed.ace", "update bytes");
    put(updateRoot + "/Trains/Trainset/Product/case.ace", "update case bytes");
    put(updateRoot + "/Trains/Trainset/common.cab/Cab/Night/Panel.ace", "panel bytes");
    put(updateRoot + "/Trains/Trainset/NewPack/Only.ace", "new bytes");
    put(updateRoot + "/Trains/Consists/Update.con", "Train ( TrainCfg ( Updated ) )");
    const auto overlayInitial = snapshot(overlayRoot), updateInitial = snapshot(updateRoot);
    const auto overlaid = ContentCase::executeUpdate(
        overlayRoot, updateRoot, tmp.path() + "/OverlayJournal", error);
    check(!overlaid.isEmpty(),
          "transactional update overlay: " + error +
              QString::fromUtf8(QJsonDocument(overlaid).toJson()));
    const auto overlaySummary = overlaid["overlay"].toObject();
    check(overlaySummary["sourceFiles"].toInt() == 6 &&
              overlaySummary["identicalFiles"].toInt() == 2 &&
              overlaySummary["filesReplaced"].toInt() == 3 &&
              overlaySummary["filesAdded"].toInt() == 1 &&
              overlaySummary["directoriesCreated"].toInt() == 1,
          "overlay summary separates identical, replacement, and added content");
    check(get(overlayRoot + "/TRAINS/TRAINSET/Product/Changed.ace") == "update bytes" &&
              get(overlayRoot + "/TRAINS/TRAINSET/Product/CASE.ace") ==
                  "update case bytes" &&
              get(overlayRoot + "/TRAINS/TRAINSET/NewPack/Only.ace") == "new bytes" &&
              get(overlayRoot + "/TRAINS/CONSISTS/Update.con") ==
                  "Train ( TrainCfg ( Updated ) )",
          "update contents win for matching and new files");
    const auto productNames = QDir(overlayRoot + "/TRAINS/TRAINSET/Product")
                                  .entryList(QDir::Files | QDir::NoDotAndDotDot);
    const auto cabNames = QDir(overlayRoot + "/TRAINS/TRAINSET/common.cab/Cab")
                              .entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    check(productNames.contains("CASE.ace") && !productNames.contains("case.ace") &&
              cabNames.contains("NIGHT") && !cabNames.contains("Night"),
          "case-insensitive overlay retains one existing destination spelling");
    check(snapshot(updateRoot) == updateInitial, "overlay source remains read-only");
    const auto overlayJournal =
        QJsonDocument::fromJson(get(overlaid["journal"].toString())).object();
    check(overlayJournal["schema"] == "tsre-content-case-journal-v2" &&
              overlayJournal["updateRoot"] == QFileInfo(updateRoot).canonicalFilePath(),
          "overlay journal records its source and extended transaction schema");
    check(ContentCase::rollback(overlayRoot, overlaid["journal"].toString(), error),
          "overlay rollback: " + error);
    check(snapshot(overlayRoot) == overlayInitial && snapshot(updateRoot) == updateInitial,
          "overlay rollback restores the target exactly and never changes the update source");

    const auto interruptedOverlayRoot = tmp.path() + "/InterruptedOverlay";
    const auto interruptedUpdateRoot = tmp.path() + "/InterruptedUpdate";
    put(interruptedOverlayRoot + "/TRAINS/TRAINSET/Product/Base.ace", "base");
    put(interruptedUpdateRoot + "/Trains/Trainset/NewProduct/New.ace", "new");
    const auto interruptedOverlayInitial = snapshot(interruptedOverlayRoot);
    const auto interruptedOverlay = ContentCase::executeUpdate(
        interruptedOverlayRoot, interruptedUpdateRoot,
        tmp.path() + "/InterruptedOverlayJournal", error, {},
        [](int completed) { return completed < 2; });
    check(interruptedOverlay["status"] == "interrupted",
          "overlay interruption leaves a recoverable journal: " + error);
    check(ContentCase::rollback(interruptedOverlayRoot,
                                interruptedOverlay["journal"].toString(), error) &&
              snapshot(interruptedOverlayRoot) == interruptedOverlayInitial,
          "interrupted overlay additions roll back exactly: " + error);

    const auto ambiguousRoot = tmp.path() + "/AmbiguousOverlay";
    const auto ambiguousUpdate = tmp.path() + "/AmbiguousUpdate";
    put(ambiguousRoot + "/TRAINS/TRAINSET/Product/Base.ace", "base");
    put(ambiguousUpdate + "/Trains/Trainset/Product/A.ace", "one");
    const bool separateUpdateVariants =
        !QFileInfo::exists(ambiguousUpdate + "/Trains/Trainset/Product/a.ace");
    if (separateUpdateVariants) {
        put(ambiguousUpdate + "/Trains/Trainset/Product/a.ace", "two");
        const auto ambiguousInitial = snapshot(ambiguousRoot);
        check(ContentCase::executeUpdate(ambiguousRoot, ambiguousUpdate,
                                         tmp.path() + "/AmbiguousOverlayJournal", error)
                  .isEmpty() &&
                  error.contains("case-only sibling") &&
                  snapshot(ambiguousRoot) == ambiguousInitial,
              "ambiguous update case variants are refused before target mutation");
    }

    const auto renamedMergeRoot = tmp.path() + "/RenamedMerge";
    put(renamedMergeRoot + "/trains/trainset/Product/First.ace", "first tree");
    put(renamedMergeRoot + "/Trains/trainset/Product/Second.ace", "second tree");
    const auto renamedMergeInitial = snapshot(renamedMergeRoot);
    const auto renamedMerge = ContentCase::execute(
        renamedMergeRoot, {}, tmp.path() + "/RenamedMergeJournal", error);
    check(!renamedMerge.isEmpty() &&
              QFileInfo::exists(renamedMergeRoot + "/TRAINS/TRAINSET/Product/First.ace") &&
              QFileInfo::exists(renamedMergeRoot + "/TRAINS/TRAINSET/Product/Second.ace"),
          "a merged winner can itself be renamed after receiving unique entries: " + error);
    check(ContentCase::rollback(renamedMergeRoot, renamedMerge["journal"].toString(), error) &&
              snapshot(renamedMergeRoot) == renamedMergeInitial,
          "renamed merged winner rollback: " + error);

    // A TRK scalar expands into several independent companion references.
    const auto companionRoot = tmp.path() + "/Companions";
    fixture(companionRoot);
    fixture(companionRoot, "Tutorial Route");
    const auto companionBase = companionRoot + "/routes/Tutorial Route";
    put(companionBase + "/Tutorial Route.trk",
        "Tr_RouteFile ( FileName ( \"Tutorial Route\" ) )");
    for (const auto &suffix : {".tdb", ".rdb", ".tit", ".rit", ".ref"})
        put(companionBase + "/Tutorial Route" + suffix, "SIMISA@@@@@@@@@@JINX0t1t______\n");
    put(companionBase + "/Tutorial Route.ref", "Static ( FileName ( Tree.s ) )");
    put(companionBase + "/world/opaque.custom", "opaque bytes retained");
    put(companionBase + "/SigScr.DAT", "signal script bytes retained without parsing");
    put(companionBase + "/ttype.dat", "TrackType ( Rail.sms )");
    put(companionBase + "/ssource.dat", "SoundSource ( FileName ( Rail.sms ) )");
    put(companionBase + "/sigcfg.dat", "SignalShapes ( _SignalShape ( Tree.s ) )");
    put(companionBase + "/speedpost.dat", "SpeedSignShape ( Tree.s )");
    put(companionBase + "/telepole.dat", "TPoleConfig ( FileName ( Tree.s ) )");
    put(companionBase + "/sound/rail.sms", "Tr_SMS ( )");
    const auto companionInitial = snapshot(companionRoot);
    const auto companionPlan = ContentCase::scan(companionRoot, error);
    check(ContentCase::verifyReferences(companionPlan, companionPlan, {}, error),
          "unchanged route companion references verify independently: " + error);
    int databaseCount = 0;
    for (const auto &value : companionPlan["files"].toArray()) {
        const auto file = value.toObject();
        const auto ext = QFileInfo(file["path"].toString()).suffix();
        if (QStringList{"tdb", "rdb", "tit", "rit"}.contains(ext)) {
            ++databaseCount;
            check(file["coverage"] == "non-reference-data",
                  "route databases are explicitly classified as non-reference data");
        }
    }
    check(databaseCount == 4, "all route database formats covered");
    bool signalScriptCovered = false;
    for (const auto &value : companionPlan["files"].toArray()) {
        const auto file = value.toObject();
        if (file["path"].toString().endsWith("/sigscr.dat", Qt::CaseInsensitive))
            signalScriptCovered = file["coverage"] == "non-reference-data";
    }
    check(signalScriptCovered, "signal scripts are explicitly classified as non-reference data");

    int catalogCount = 0;
    for (const auto &value : companionPlan["files"].toArray()) {
        const auto file = value.toObject();
        const auto name = QFileInfo(file["path"].toString()).fileName();
        if (!QStringList{"ttype.dat", "ssource.dat", "sigcfg.dat", "speedpost.dat", "telepole.dat"}.contains(name))
            continue;
        ++catalogCount;
        bool found = false;
        for (const auto &edge : companionPlan["references"].toArray())
            found |= edge.toObject()["sourceFileId"] == file["id"];
        check(file["coverage"] == "reference-subset" && found,
              "reference-bearing DAT catalog still scanned: " + name);
    }
    check(catalogCount == 5, "all explicitly reference-bearing catalogs covered");
    int companionCount = 0;
    const auto companionRefs = companionPlan["references"].toArray();
    for (int i = 0; i < companionRefs.size(); ++i) {
        auto ref = companionRefs[i].toObject();
        if (ref["kind"] != "route-companion-stem")
            continue;
        ++companionCount;
        check(ref["targetFileId"].toInt(-1) >= 0, "companion fixture resolves");
        auto damaged = companionPlan;
        auto refs = companionRefs;
        ref["targetFileId"] = -1;
        refs[i] = ref;
        damaged["references"] = refs;
        check(!ContentCase::verifyReferences(companionPlan, damaged, {}, error),
              "lost companion target still fails verification: " + ref["suffix"].toString());
    }
    check(companionCount == 4, "all four route companion suffixes covered");
    auto duplicateCompanionPlan = companionPlan;
    auto duplicateCompanionRefs = duplicateCompanionPlan["references"].toArray();
    for (const auto &value : companionRefs) {
        auto ref = value.toObject();
        if (ref["targetFileId"].toInt(-1) < 0 || ref["status"] != "exact")
            continue;
        ref["status"] = "case-mismatch";
        duplicateCompanionRefs.append(ref);
        break;
    }
    duplicateCompanionPlan["references"] = duplicateCompanionRefs;
    check(ContentCase::verifyReferences(companionPlan, duplicateCompanionPlan, {}, error),
          "one duplicate mismatched edge does not hide an equivalent exact edge: " + error);
    const auto companionResult = ContentCase::execute(
        companionRoot, {}, tmp.path() + "/CompanionJournal", error);
    check(!companionResult.isEmpty() && companionResult["status"] == "complete",
          "conversion with route companions passes postverification: " + error +
              QString::fromUtf8(QJsonDocument(companionResult).toJson()));
    check(QFileInfo::exists(companionRoot + "/ROUTES/TUTORIAL ROUTE/WORLD/test.w") &&
              QFileInfo::exists(companionRoot + "/ROUTES/TUTORIAL ROUTE/SHAPES/Tree.s") &&
              get(companionRoot + "/ROUTES/TUTORIAL ROUTE/WORLD/opaque.custom") ==
                  "opaque bytes retained",
          "opaque route companions and custom files do not block runtime directories");
    check(get(companionRoot + "/ROUTES/TUTORIAL ROUTE/sigscr.dat") ==
              "signal script bytes retained without parsing",
          "direct-access signal script name repaired without rewriting bytes");
    check(ContentCase::rollback(companionRoot, companionResult["journal"].toString(), error),
          "route companion rollback: " + error);
    check(snapshot(companionRoot) == companionInitial, "route companion rollback exact");

    const auto blockedCompanionRoot = tmp.path() + "/BlockedCompanion";
    const auto blockedCompanionBase = blockedCompanionRoot + "/ROUTES/R";
    put(blockedCompanionBase + "/R.trk", "Tr_RouteFile ( Name ( R ) )");
    put(blockedCompanionBase + "/R.ref",
        "Static ( FileName ( PTR_bi2.s ) ) Static ( FileName ( ptr_bi2.s ) ) )");
    put(blockedCompanionBase + "/SHAPES/PTR_bi2.s", shape);
    put(blockedCompanionBase + "/SHAPES/PTR_bi2.sd", "Shape ( PTR_bi2.s )");
    const auto blockedCompanion = ContentCase::execute(
        blockedCompanionRoot, {}, tmp.path() + "/BlockedCompanionJournal", error);
    check(!blockedCompanion.isEmpty() &&
              blockedCompanion["verificationErrors"].toArray().isEmpty(),
          "blocked shape rename keeps its implicit companion exact: " + error +
              QString::fromUtf8(QJsonDocument(blockedCompanion).toJson()));
    check(QFileInfo::exists(blockedCompanionRoot + "/ROUTES/R/SHAPES/PTR_bi2.s") &&
              QFileInfo::exists(blockedCompanionRoot + "/ROUTES/R/SHAPES/PTR_bi2.sd"),
          "blocked shape and SD companion retain one matching stem");

    const auto seasonalOnlyRoot = tmp.path() + "/SeasonalOnly";
    put(seasonalOnlyRoot + "/ROUTES/R/R.trk", "Tr_RouteFile ( Name ( R ) )");
    put(seasonalOnlyRoot + "/ROUTES/R/SHAPES/Season.s",
        "shape ( images ( 1 image ( seasonal.ace ) ) )");
    put(seasonalOnlyRoot + "/ROUTES/R/SHAPES/Vote1.s",
        "shape ( images ( 1 image ( WINTER/Seasonal.ace ) ) )");
    put(seasonalOnlyRoot + "/ROUTES/R/SHAPES/Vote2.s",
        "shape ( images ( 1 image ( WINTER/Seasonal.ace ) ) )");
    put(seasonalOnlyRoot + "/ROUTES/R/TEXTURES/WINTER/seasonal.ace", "winter R");
    const auto seasonalOnlyPlan = ContentCase::scan(seasonalOnlyRoot, error);
    bool seasonalRenamePlanned = false;
    for (const auto &value : seasonalOnlyPlan["operations"].toArray()) {
        const auto op = value.toObject();
        seasonalRenamePlanned |=
            op["from"] == "ROUTES/R/TEXTURES/WINTER/seasonal.ace" &&
            op["to"].toString().endsWith("/Seasonal.ace");
    }
    check(seasonalRenamePlanned,
          "cross-route naming vote exercises an exact seasonal-only target rename");
    const auto seasonalOnly = ContentCase::execute(
        seasonalOnlyRoot, {}, tmp.path() + "/SeasonalOnlyJournal", error);
    check(!seasonalOnly.isEmpty() && seasonalOnly["verificationErrors"].toArray().isEmpty(),
          "seasonal-only exact spelling survives execution selection: " + error +
              QString::fromUtf8(QJsonDocument(seasonalOnly).toJson()));
    check(QFileInfo::exists(
              seasonalOnlyRoot + "/ROUTES/R/TEXTURES/WINTER/seasonal.ace"),
          "seasonal-only target rename is withheld when its primary texture is missing");
    const auto root = tmp.path() + "/Pure";
    fixture(root);
    const auto initial = snapshot(root);
    const auto before = ContentCase::scan(root, error);
    const auto result = ContentCase::execute(root, before, tmp.path() + "/PureJournal", error);
    check(!result.isEmpty(), "pure execution: " + error);
    check(result["status"] == "complete",
          "pure repair complete: " + QString::fromUtf8(QJsonDocument(result).toJson()));
    check(get(root + "/ROUTES/ROUTEONE/SHAPES/Tree.s") == shape, "pure rename does not rewrite S");
    check(get(root + "/ROUTES/ROUTEONE/WORLD/test.w") == initial["routes/RouteOne/world/test.w"],
          "pure rename does not rewrite W");
    check(ContentCase::scan(root, error)["operations"].toArray().isEmpty(),
          "second plan is idempotent");
    check(ContentCase::rollback(root, result["journal"].toString(), error),
          "pure rollback: " + error);
    check(snapshot(root) == initial, "rollback exact original names and bytes");
    check(ContentCase::rollback(root, result["journal"].toString(), error), "rollback idempotent");
    const auto editedRoot = tmp.path() + "/Edited";
    fixture(editedRoot);
    put(editedRoot + "/routes/RouteOne/shapes/TREE.sd",
        "SIMISA@@@@@@@@@@JINX0t1t______\nShape ( tReE.s ESD_Detail_Level ( 0 ) )\n");
    const auto editedInitial = snapshot(editedRoot);
    const auto edited = ContentCase::execute(editedRoot, {}, tmp.path() + "/EditJournal", error);
    check(!edited.isEmpty() && edited["status"] == "complete",
          "conflicting incoming spellings: " + error +
              QString::fromUtf8(QJsonDocument(edited).toJson()));
    const auto journal = QJsonDocument::fromJson(get(edited["journal"].toString())).object();
    int replacements = 0;
    for (const auto &v : journal["actions"].toArray())
        replacements += v.toObject()["kind"] == "replace";
    check(replacements > 0, "conflicting spellings require a preservation edit");
    QMap<QString, qint64> modifiedTimes;
    QDirIterator modifiedFiles(editedRoot, QDir::Files, QDirIterator::Subdirectories);
    while (modifiedFiles.hasNext()) {
        modifiedFiles.next();
        modifiedTimes[QDir(editedRoot).relativeFilePath(modifiedFiles.filePath()).toLower()] =
            modifiedFiles.fileInfo().lastModified().toMSecsSinceEpoch();
    }
    for (const auto &v : journal["actions"].toArray()) {
        const auto action = v.toObject();
        if (action["kind"] == "replace")
            check(modifiedTimes.value(action["from"].toString().toLower()) ==
                      action["modifiedMs"].toVariant().toLongLong(),
                  "edited file retains original millisecond modification time");
    }
    check(ContentCase::rollback(editedRoot, edited["journal"].toString(), error),
          "edited rollback: " + error);
    check(snapshot(editedRoot) == editedInitial, "edited files restored byte for byte");
    const auto trainRoot = tmp.path() + "/Train";
    put(trainRoot + "/trains/consists/Test.con",
        "Train ( TrainCfg ( Test Engine ( EngineData ( Loco PRODUCT ) ) ) )");
    put(trainRoot + "/trains/trainset/Product/Loco.eng", "Wagon ( Loco )");
    const auto trains = ContentCase::execute(trainRoot, {}, tmp.path() + "/TrainJournal", error);
    check(!trains.isEmpty() && trains["status"] == "complete",
          "two-scalar vehicle reference: " + error);
    const auto trainDoc =
        ContentCase::inspectDocument(get(trainRoot + "/TRAINS/CONSISTS/Test.con"), "con");
    check(trainDoc.fields[0].values[0].text == "Loco" &&
              trainDoc.fields[0].values[1].text == "Product",
          "vehicle name and folder edited independently");
    const auto staleRoot = tmp.path() + "/Stale";
    fixture(staleRoot);
    const auto stale = ContentCase::scan(staleRoot, error);
    put(staleRoot + "/routes/RouteOne/shapes/TREE.s", QByteArray(shape) + ' ');
    const auto changed = snapshot(staleRoot);
    check(ContentCase::execute(staleRoot, stale, tmp.path() + "/StaleJournal", error).isEmpty(),
          "stale plan refused");
    check(snapshot(staleRoot) == changed, "stale refusal changes no source");
    int fixtureContentActions = 0;
    const auto pureJournal = QJsonDocument::fromJson(get(result["journal"].toString())).object();
    for (const auto &value : pureJournal["actions"].toArray())
        fixtureContentActions += value.toObject()["kind"] != "bootstrap-move";
    const QSet<int> interruptionStops{1, 2, fixtureContentActions};
    for (int stop : interruptionStops) {
        const auto interruptedRoot = tmp.path() + "/Interrupted" + QString::number(stop);
        fixture(interruptedRoot);
        const auto saved = snapshot(interruptedRoot);
        const auto interrupted = ContentCase::execute(
            interruptedRoot, {}, tmp.path() + "/InterruptedJournal" + QString::number(stop), error,
            {}, [&](int step) { return step < stop; });
        check(interrupted["status"] == "interrupted", "interruption fixture: " + error);
        check(ContentCase::execute(interruptedRoot, {},
                                   tmp.path() + "/ForbiddenJournal" + QString::number(stop), error)
                  .isEmpty(),
              "unfinished transaction prevents another conversion");
        check(ContentCase::rollback(interruptedRoot, interrupted["journal"].toString(), error),
              "interrupted rollback: " + error);
        check(snapshot(interruptedRoot) == saved, "interrupted move recovery exact");
    }

    const auto tornRoot = tmp.path() + "/TornLog";
    fixture(tornRoot);
    const auto tornInitial = snapshot(tornRoot);
    const auto torn = ContentCase::execute(tornRoot, {}, tmp.path() + "/TornJournal", error, {},
                                           [](int) { return false; });
    check(torn["status"] == "interrupted", "torn journal fixture");
    const auto eventsPath = QFileInfo(torn["journal"].toString()).absolutePath() + "/events.jsonl";
    QByteArray startedOnly;
    for (const auto &line : get(eventsPath).split('\n'))
        if (line.contains("\"phase\":\"started\""))
            startedOnly += line + '\n';
    put(eventsPath, startedOnly + "{\"step\":");
    check(ContentCase::rollback(tornRoot, torn["journal"].toString(), error),
          "recover completed move without durable done event: " + error);
    check(snapshot(tornRoot) == tornInitial,
          "torn event tail safely discarded; started move reversed");
    // Extra files after interruption must be reported, never deleted as an
    // assumed writer temporary. Removing the obstruction allows retry.
    const auto extraRoot = tmp.path() + "/ExtraEntry";
    fixture(extraRoot);
    const auto extra = ContentCase::execute(extraRoot, {}, tmp.path() + "/ExtraJournal", error, {},
                                            [](int) { return false; });
    check(extra["status"] == "interrupted", "extra-entry interruption");
    put(extraRoot + "/unexpected.tmp", "might belong to the user");
    check(!ContentCase::rollback(extraRoot, extra["journal"].toString(), error),
          "unexpected recovery entry reported");
    check(get(extraRoot + "/unexpected.tmp") == "might belong to the user",
          "unknown entry is never removed by recovery");
    check(QFile::remove(extraRoot + "/unexpected.tmp"), "remove own fixture obstruction");
    check(ContentCase::rollback(extraRoot, extra["journal"].toString(), error),
          "retry recovery after obstruction removal");
    const auto racingRoot = tmp.path() + "/Racing";
    fixture(racingRoot);
    auto racingExpected = snapshot(racingRoot);
    racingExpected["routes/RouteOne/textures/bark.ace"] = "user change during conversion";
    const auto racing = ContentCase::execute(
        racingRoot, {}, tmp.path() + "/RacingJournal", error, {}, [&](int step) {
            if (step == 1)
                put(racingRoot + "/ROUTES/RouteOne/TEXTURES/bark.ace",
                    "user change during conversion");
            return true;
        });
    check(racing.isEmpty(), "concurrent change aborts conversion");
    const auto racingActual = snapshot(racingRoot);
    QStringList racingDifferences;
    for (auto it = racingExpected.cbegin(); it != racingExpected.cend(); ++it)
        if (!racingActual.contains(it.key()) || racingActual[it.key()] != it.value())
            racingDifferences << "expected " + it.key();
    for (auto it = racingActual.cbegin(); it != racingActual.cend(); ++it)
        if (!racingExpected.contains(it.key()))
            racingDifferences << "unexpected " + it.key();
    check(racingActual == racingExpected,
          "automatic rollback preserves concurrent change to an unstarted file: " + error +
              "; " + racingDifferences.join(", "));

    // Once every journal action has completed, a final verification problem is
    // an iterative partial result. Keep the completed repairs and the external
    // change so a fresh run can rescan them instead of undoing the whole root.
    const auto iterativeRoot = tmp.path() + "/Iterative";
    fixture(iterativeRoot);
    const auto iterativeWorld = iterativeRoot + "/ROUTES/RouteOne/WORLD/test.w";
    const auto iterativeWorldBeforeBootstrap = iterativeRoot + "/routes/RouteOne/world/test.w";
    put(iterativeWorldBeforeBootstrap, "Tr_WorldFile ( Static ( FileName ( TREE.s ) ) )\r\n");
    const auto iterative = ContentCase::execute(
        iterativeRoot, {}, tmp.path() + "/IterativeJournal", error, {}, [&](int step) {
            if (step == 1)
                put(iterativeWorld, "user change after completed replacement");
            return true;
        });
    check(!iterative.isEmpty() && iterative["status"] == "partial" &&
              !iterative["verificationErrors"].toArray().isEmpty(),
          "postverification failure keeps an iterative partial result: " + error);
    check(get(iterativeRoot + "/ROUTES/ROUTEONE/WORLD/test.w") ==
              "user change after completed replacement",
          "postverification failure keeps completed repairs and concurrent content");
    check(QDir(tmp.path())
              .entryList(QStringList{".tsre-case-*.json"}, QDir::Files | QDir::Hidden)
              .isEmpty(),
          "iterative partial result clears the active transaction marker");

    const auto readOnlyRoot = tmp.path() + "/ReadOnly";
    fixture(readOnlyRoot);
    const auto readOnlySource = readOnlyRoot + "/routes/RouteOne/shapes/TREE.sd";
    put(readOnlySource,
        "SIMISA@@@@@@@@@@JINX0t1t______\nShape ( tReE.s ESD_Detail_Level ( 0 ) )\n");
    check(QFile::setPermissions(readOnlySource, QFileDevice::ReadOwner | QFileDevice::ReadGroup |
                                                   QFileDevice::ReadOther),
          "make reference source read-only");
    const auto readOnly =
        ContentCase::execute(readOnlyRoot, {}, tmp.path() + "/ReadOnlyJournal", error);
    check(!readOnly.isEmpty() && readOnly["status"] == "partial" &&
              !readOnly["writerErrors"].toArray().isEmpty(),
          "read-only reference source is withheld before execution: " + error);
    const QString readOnlyFinalSource =
        readOnlyRoot + "/ROUTES/ROUTEONE/SHAPES/" +
        (QFileInfo::exists(readOnlyRoot + "/ROUTES/ROUTEONE/SHAPES/Tree.sd") ? "Tree.sd"
                                                                            : "TREE.sd");
    check(QFile::setPermissions(readOnlyFinalSource,
                                QFileDevice::ReadOwner | QFileDevice::WriteOwner),
          "restore fixture write permission");
    const auto sharedRoot = tmp.path() + "/Shared";
    put(sharedRoot + "/global/shapes/GLOBALTREE.s", shape);
    for (const auto &route : {QString("A"), QString("B")}) {
        const auto base = sharedRoot + "/routes/" + route;
        put(base + '/' + route + ".trk", "Tr_RouteFile ( Name ( Route ) )");
        put(base + "/world/tile.w", "Tr_WorldFile ( TrackObj ( FileName ( GlobalTree.s ) ) )");
        put(base + "/textures/" + (route == "A" ? "BARK.ace" : "bark.ace"),
            "different texture content: " + route.toUtf8());
        put(base + "/textures/winter/bARK.ace", "seasonal ACE: " + route.toUtf8());
        put(base + "/textures/winter/BaRk.dds", "seasonal DDS: " + route.toUtf8());
    }
    const auto sharedInitial = snapshot(sharedRoot);
    const auto shared = ContentCase::execute(sharedRoot, {}, tmp.path() + "/SharedJournal", error);
    check(!shared.isEmpty() && shared["status"] == "complete",
          "shared shape and seasonal/DDS coordination: " + error +
              QString::fromUtf8(QJsonDocument(shared).toJson()));
    check(ContentCase::scan(sharedRoot, error)["operations"].toArray().isEmpty(),
          "shared routes reach a stable exact-case plan");
    check(ContentCase::rollback(sharedRoot, shared["journal"].toString(), error),
          "shared graph rollback");
    check(snapshot(sharedRoot) == sharedInitial, "shared route asset versions preserved");
    // MaSzyna's shared folders in the root (the user, 2026-11-17): TEXTURES
    // and SOUNDS take the fixed spelling, the names in them stay as written.
    const auto maszynaRoot = tmp.path() + "/Maszyna";
    put(maszynaRoot + "/textures/tabor/cien.dds", "texture");
    put(maszynaRoot + "/sounds/9]horn.ogg", "sound");
    const auto maszyna =
        ContentCase::execute(maszynaRoot, {}, tmp.path() + "/MaszynaJournal", error);
    check(!maszyna.isEmpty() && QFileInfo::exists(maszynaRoot + "/TEXTURES/tabor/cien.dds") &&
              QFileInfo::exists(maszynaRoot + "/SOUNDS/9]horn.ogg"),
          "root textures/ and sounds/ become TEXTURES and SOUNDS, their files as written: " +
              error);
    const auto modifiedRoot = tmp.path() + "/Modified";
    fixture(modifiedRoot);
    const auto converted =
        ContentCase::execute(modifiedRoot, {}, tmp.path() + "/ModifiedJournal", error);
    check(!converted.isEmpty(), "modified fixture converted: " + error);
    put(modifiedRoot + "/ROUTES/ROUTEONE/TEXTURES/Bark.ace", "user edited texture");
    const auto modified = snapshot(modifiedRoot);
    check(!ContentCase::rollback(modifiedRoot, converted["journal"].toString(), error),
          "rollback refuses later user edit");
    check(snapshot(modifiedRoot) == modified, "failed rollback does not overwrite user edit");

    const auto cliRoot = tmp.path() + "/Cli";
    fixture(cliRoot);
    const auto cliInitial = snapshot(cliRoot);
    const auto planPath = tmp.path() + "/cli-plan.json", cliJournal = tmp.path() + "/CliJournal";
    check(command({"--contentcase", cliRoot, "--verify"}) == 1,
          "CLI verification detects spelling repairs needed");
    check(command({"--contentcase", cliRoot, "--plan", planPath}) == 0, "CLI dry-run exports plan");
    check(snapshot(cliRoot) == cliInitial, "CLI dry-run is still read-only");
    check(command({"--contentcase", cliRoot, "--apply", planPath, "--journal", cliJournal}) == 0,
          "CLI saved-plan apply");
    const auto cliApplied = snapshot(cliRoot);
    check(command({"--contentcase", cliRoot, "--verify"}) == 0,
          "CLI strict verification after conversion");
    check(command({"--contentcase", cliRoot, "--rollback", cliJournal + "/journal.json"}) == 0,
          "CLI rollback");
    check(snapshot(cliRoot) == cliInitial, "CLI rollback exact bytes and names");
    check(command({"--contentcase", cliRoot, "--journal", tmp.path() + "/DirectJournal"}) == 0,
          "CLI direct repair needs no exported plan");
    check(snapshot(cliRoot) == cliApplied,
          "direct and saved-plan execution produce identical output");
    const auto cliOverlayRoot = tmp.path() + "/CliOverlay";
    const auto cliUpdateRoot = tmp.path() + "/CliUpdate";
    const auto cliOverlayJournal = tmp.path() + "/CliOverlayJournal";
    put(cliOverlayRoot + "/TRAINS/TRAINSET/Product/Asset.ace", "base asset");
    put(cliUpdateRoot + "/Trains/Trainset/Product/asset.ace", "updated asset");
    const auto cliOverlayInitial = snapshot(cliOverlayRoot);
    const auto cliUpdateInitial = snapshot(cliUpdateRoot);
    check(command({"--contentcase", cliOverlayRoot, "--overlay-update", cliUpdateRoot,
                   "--report", cliUpdateRoot + "/overlay-report.md"}) == 2,
          "CLI refuses to write its report into the read-only update source");
    check(snapshot(cliOverlayRoot) == cliOverlayInitial &&
              snapshot(cliUpdateRoot) == cliUpdateInitial,
          "rejected source-local report leaves source and target unchanged");
    check(command({"--contentcase", cliOverlayRoot, "--overlay-update", cliUpdateRoot,
                   "--journal", cliOverlayJournal}) == 0,
          "CLI transactional update overlay");
    check(get(cliOverlayRoot + "/TRAINS/TRAINSET/Product/Asset.ace") == "updated asset" &&
              QDir(cliOverlayRoot + "/TRAINS/TRAINSET/Product")
                      .entryList(QDir::Files | QDir::NoDotAndDotDot) ==
                  QStringList{"Asset.ace"},
          "CLI overlay updates bytes without adding a case-only duplicate");
    check(command({"--contentcase", cliOverlayRoot, "--rollback",
                   cliOverlayJournal + "/journal.json"}) == 0 &&
              snapshot(cliOverlayRoot) == cliOverlayInitial,
          "CLI overlay journal rolls back exactly");
    const auto frozenRoot = tmp.path() + "/Frozen";
    fixture(frozenRoot);
    const auto frozenEnv = QByteArray("world ( terrain_texslot ( Sky.ace ) ) )");
    put(frozenRoot + "/routes/RouteOne/envfiles/Test.env", frozenEnv);
    put(frozenRoot + "/routes/RouteOne/envfiles/textures/SKY.ace", "sky texture");
    const auto frozenInitial = snapshot(frozenRoot);
    const auto frozen = ContentCase::execute(frozenRoot, {}, tmp.path() + "/FrozenJournal", error);
    check(!frozen.isEmpty() && frozen["status"] == "complete",
          "recovered noneditable reference permits target-only repairs: " + error +
              QString::fromUtf8(QJsonDocument(frozen).toJson()));
    check(get(frozenRoot + "/ROUTES/ROUTEONE/ENVFILES/Test.env") == frozenEnv &&
              get(frozenRoot + "/ROUTES/ROUTEONE/ENVFILES/TEXTURES/Sky.ace") == "sky texture",
          "frozen source bytes preserved while runtime directories and target spelling change");
    check(ContentCase::rollback(frozenRoot, frozen["journal"].toString(), error) &&
              snapshot(frozenRoot) == frozenInitial, "frozen-source rollback");

    // Case-sensitive filesystems can contain both spellings: retain both and
    // report the collision, while still repairing independent directory names.
    const auto collisionRoot = tmp.path() + "/Collision";
    fixture(collisionRoot);
    const auto collisionDir = collisionRoot + "/routes/RouteOne/shapes/";
    if (!QFileInfo::exists(collisionDir + "Tree.s")) {
        put(collisionDir + "Tree.s", "different shape bytes");
        const auto collisionInitial = snapshot(collisionRoot);
        const auto collision = ContentCase::execute(
            collisionRoot, {}, tmp.path() + "/CollisionJournal", error);
        check(!collision.isEmpty() && collision["status"] == "partial",
              "collision isolated without global abort: " + error);
        check(get(collisionRoot + "/ROUTES/ROUTEONE/SHAPES/TREE.s") == shape &&
                  get(collisionRoot + "/ROUTES/ROUTEONE/SHAPES/Tree.s") == "different shape bytes",
              "colliding files are never merged or overwritten");
        check(ContentCase::rollback(collisionRoot, collision["journal"].toString(), error) &&
                  snapshot(collisionRoot) == collisionInitial, "collision rollback exact");
    }

    const auto partialRoot = tmp.path() + "/Partial";
    fixture(partialRoot);
    fixture(partialRoot, "Broken");
    put(partialRoot + "/global/shapes/GLOBALTREE.s", shape);
    for (const auto &route : {QString("RouteOne"), QString("Broken")})
        put(partialRoot + "/routes/" + route + "/world/shared.w",
            "Tr_WorldFile ( TrackObj ( FileName ( GlobalTree.s ) ) )");
    put(partialRoot + "/routes/Broken/shapes/TREE.s", "broken shape");
    const auto partialInitial = snapshot(partialRoot);
    const auto broken = get(partialRoot + "/routes/Broken/shapes/TREE.s");
    const auto partial =
        ContentCase::execute(partialRoot, {}, tmp.path() + "/PartialJournal", error);
    check(!partial.isEmpty() && partial["status"] == "partial",
          "broken source isolation: " + error);
    check(get(partialRoot + "/ROUTES/BROKEN/SHAPES/Tree.s") == broken,
          "broken source bytes retained while its referenced filename is repaired");
    check(QFileInfo::exists(partialRoot + "/ROUTES/ROUTEONE/SHAPES/Tree.s") &&
              QFileInfo::exists(partialRoot + "/ROUTES/BROKEN/WORLD/shared.w") &&
              QFileInfo::exists(partialRoot + "/GLOBAL/SHAPES/GlobalTree.s"),
          "shared assets and both routes repaired despite isolated error");
    check(partial["remainingOperations"].toInt() == 0 &&
              partial["summary"].toObject()["failedCases"].toInt() == 1 &&
              partial["skippedOperations"].toArray().isEmpty(),
          "unreadable shape stays an error without withholding valid repairs");
    check(ContentCase::rollback(partialRoot, partial["journal"].toString(), error),
          "partial conversion rollback: " + error);
    check(snapshot(partialRoot) == partialInitial, "partial rollback restores broken file and paths");
}
