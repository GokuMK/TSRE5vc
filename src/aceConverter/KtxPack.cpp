#include "KtxPack.h"
#include <tsre/texture/DdsDocument.h>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QTextStream>
#include <QThread>
#include <QThreadPool>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <vector>

namespace KtxPack {

namespace {

// The image types a texture name's lookup finds before a .ktx2: TSRE's for
// MSTS and Open Rails names (.ace), MaSzyna's list.
const char *const Shadowing[] = {"ace", "tga", "ktx", "png", "bmp", "jpg", "tex"};

// The names in a folder, lower-cased to as spelt, read once a folder by a
// run.
QMutex listedMutex;
QHash<QString, QHash<QString, QString>> listed;

QHash<QString, QString> namesIn(const QString &folder) {
    {
        QMutexLocker lock(&listedMutex);
        const auto found = listed.constFind(folder);
        if (found != listed.constEnd())
            return found.value();
    }
    QHash<QString, QString> names;
    QDirIterator it(folder, QDir::Files | QDir::Hidden | QDir::System);
    while (it.hasNext()) {
        it.next();
        names.insert(it.fileName().toLower(), it.fileName());
    }
    QMutexLocker lock(&listedMutex);
    listed.insert(folder, names);
    return names;
}

QString formatName(KtxDocument::Format format) {
    KtxDocument doc;
    doc.format = format;
    return doc.encoding();
}

QString gigabytes(qint64 bytes) {
    return QString::number(bytes / 1e9, 'f', 2) + " GB";
}

// The written file read back and compared with what it was made from.
bool sameAsSource(const QString &ktx2, const DdsDocument &dds, const KtxDocument &made, QString &reason) {
    KtxDocument back;
    if (!KtxDocument::read(ktx2, back, reason))
        return false;
    if (back.format != made.format || back.width != dds.width || back.height != dds.height ||
        back.levels.size() != dds.levels.size()) {
        reason = "The written file does not read back as its DDS.";
        return false;
    }
    for (int i = 0; i < back.levels.size(); ++i) {
        const QByteArray &expected = made.levels[i].data;
        if (back.levels[i].width != dds.levels[i].width || back.levels[i].height != dds.levels[i].height ||
            back.levels[i].data != expected) {
            reason = QString("Level %1 does not read back as its DDS.").arg(i);
            return false;
        }
    }
    // Blocks also compared with the DDS's own bytes.
    if (made.blocks())
        for (int i = 0; i < back.levels.size(); ++i)
            if (back.levels[i].data != dds.levels[i].data) {
                reason = QString("Level %1's blocks differ from the DDS's.").arg(i);
                return false;
            }
    return true;
}

} // namespace

QString shadowingFile(const QString &dds) {
    const QFileInfo info(dds);
    const QHash<QString, QString> names = namesIn(info.absolutePath());
    const QString stem = info.completeBaseName().toLower();
    for (const char *extension : Shadowing) {
        const auto found = names.constFind(stem + '.' + QLatin1String(extension));
        if (found != names.constEnd())
            return found.value();
    }
    return QString();
}

FileResult convertFile(const QString &dds, const QString &ktx2, const Options &options) {
    FileResult result;
    result.dds = dds;
    result.ktx2 = ktx2;
    result.bytesBefore = QFileInfo(dds).size();
    DdsDocument source;
    if (!DdsDocument::read(dds, source, result.reason)) {
        result.outcome = Outcome::Kept;
        return result;
    }
    KtxDocument made;
    if (!KtxDocument::fromDds(source, made, result.reason)) {
        result.outcome = Outcome::Kept;
        return result;
    }
    result.format = made.format;
    if (options.dryRun) {
        result.outcome = Outcome::Converted;
        result.reason = "Dry run: not written.";
        return result;
    }
    KtxDocument::WriteOptions write;
    write.supercompression = KtxDocument::Zstandard;
    write.zstdLevel = options.zstdLevel;
    write.writer = options.writer;
    if (!made.write(ktx2, result.reason, write)) {
        result.outcome = Outcome::Failed;
        return result;
    }
    if (!sameAsSource(ktx2, source, made, result.reason)) {
        QFile::remove(ktx2);
        result.outcome = Outcome::Failed;
        return result;
    }
    result.bytesAfter = QFileInfo(ktx2).size();
    result.outcome = Outcome::Converted;
    if (!options.keepSource) {
        if (QFile::remove(dds)) {
            result.deleted = true;
        } else {
            result.outcome = Outcome::Failed;
            result.reason = "Written and checked, but the DDS could not be deleted.";
        }
    }
    return result;
}

int Report::converted() const {
    return int(std::count_if(files.begin(), files.end(), [](const FileResult &f) { return f.outcome == Outcome::Converted; }));
}
int Report::kept() const {
    return int(std::count_if(files.begin(), files.end(), [](const FileResult &f) { return f.outcome == Outcome::Kept; }));
}
int Report::failed() const {
    return int(std::count_if(files.begin(), files.end(), [](const FileResult &f) { return f.outcome == Outcome::Failed; }));
}

QString Report::text() const {
    QString out;
    QTextStream s(&out);
    qint64 before = 0, after = 0, keptBytes = 0;
    QHash<QString, int> formats;
    QHash<QString, int> reasons;
    for (const FileResult &f : files) {
        if (f.outcome == Outcome::Converted) {
            before += f.bytesBefore;
            after += f.bytesAfter;
            ++formats[formatName(f.format)];
        } else {
            if (f.outcome == Outcome::Kept)
                keptBytes += f.bytesBefore;
            // Grouped by the reason without its reader's prefix and the
            // file's own details (a level count, a FourCC, a name).
            QString reason = f.reason;
            for (const char *prefix : {"DDS: ", "KTX2: "})
                if (reason.startsWith(QLatin1String(prefix)))
                    reason.remove(0, int(strlen(prefix)));
            reason.replace(QRegularExpression("0x[0-9a-fA-F]+|[0-9]+"), "#");
            reason.replace(QRegularExpression("name, [^,]+, would"), "name, #, would");
            ++reasons[reason.left(100)];
        }
    }
    s << "DDS to KTX2: " << QDir::toNativeSeparators(folder) << '\n';
    s << "When: " << QDateTime::currentDateTime().toString(Qt::ISODate) << ", by " << options.writer << '\n';
    s << "Options: Zstandard level " << options.zstdLevel << ", "
      << (options.dryRun ? "dry run" : options.keepSource ? "DDS kept" : "DDS deleted after the check") << '\n';
    s << "Time: " << QString::number(milliseconds / 1000.0, 'f', 1) << " s\n\n";
    s << "DDS files: " << files.size() << '\n';
    s << "Converted: " << converted();
    if (!options.dryRun)
        s << ", " << gigabytes(before) << " -> " << gigabytes(after)
          << (before > 0 ? QString(" (%1%)").arg(100.0 * after / before, 0, 'f', 1) : QString());
    s << '\n';
    QStringList formatLines;
    for (auto it = formats.constBegin(); it != formats.constEnd(); ++it)
        formatLines << QString("  %1: %2").arg(it.key()).arg(it.value());
    formatLines.sort();
    for (const QString &line : formatLines)
        s << line << '\n';
    s << "Kept as DDS: " << kept() << " (" << gigabytes(keptBytes) << ")\n";
    s << "Failed: " << failed() << "\n";
    if (!reasons.isEmpty()) {
        s << "\nWhy files stay DDS (count):\n";
        QStringList reasonLines;
        for (auto it = reasons.constBegin(); it != reasons.constEnd(); ++it)
            reasonLines << QString("  %1: %2").arg(it.value(), 6).arg(it.key());
        reasonLines.sort();
        for (const QString &line : reasonLines)
            s << line << '\n';
        s << "\nFiles kept or failed:\n";
        for (const FileResult &f : files)
            if (f.outcome != Outcome::Converted)
                s << (f.outcome == Outcome::Failed ? "  FAILED " : "  kept   ")
                  << QDir::toNativeSeparators(f.dds) << ": " << f.reason << '\n';
    }
    return out;
}

Report convertFolder(const QString &folder, const Options &options,
                     const std::function<void(const FileResult &, int done, int total)> &progress) {
    Report report;
    report.folder = QFileInfo(folder).absoluteFilePath();
    report.options = options;
    {
        QMutexLocker lock(&listedMutex);
        listed.clear();
    }
    QElapsedTimer timer;
    timer.start();
    QStringList sources;
    QDirIterator it(report.folder, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        if (path.endsWith(QLatin1String(".dds"), Qt::CaseInsensitive))
            sources.append(path);
    }
    sources.sort();
    // Each worker writes its own element only.
    std::vector<FileResult> results(size_t(sources.size()));
    QThreadPool pool;
    pool.setMaxThreadCount(options.threads > 0 ? options.threads : std::max(1, QThread::idealThreadCount()));
    QMutex progressMutex;
    std::atomic<int> done{0};
    for (int i = 0; i < sources.size(); ++i) {
        pool.start([&, i] {
            const QString dds = sources[i];
            FileResult result;
            const QString shadow = shadowingFile(dds);
            if (!shadow.isEmpty()) {
                result.dds = dds;
                result.bytesBefore = QFileInfo(dds).size();
                result.outcome = Outcome::Kept;
                result.reason = "Another file of its name, " + shadow + ", would load in place of the .ktx2.";
            } else {
                result = convertFile(dds, QFileInfo(dds).path() + '/' + QFileInfo(dds).completeBaseName() + ".ktx2",
                                     options);
            }
            results[size_t(i)] = result;
            const int count = ++done;
            if (progress) {
                QMutexLocker lock(&progressMutex);
                progress(result, count, int(sources.size()));
            }
        });
    }
    pool.waitForDone();
    report.files.reserve(qsizetype(results.size()));
    for (FileResult &result : results)
        report.files.append(std::move(result));
    report.milliseconds = timer.elapsed();
    return report;
}

} // namespace KtxPack
