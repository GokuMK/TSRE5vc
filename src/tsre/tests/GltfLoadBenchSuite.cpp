#include "GltfLoadBenchSuite.h"
#include <tsre/shape/GltfShape.h>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QStringList>
#include <algorithm>
#include <vector>
#ifdef Q_OS_LINUX
#include <fcntl.h>
#include <unistd.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif
#endif

namespace {

// A field of /proc/self/status in kB; -1 where there is none.
qint64 statusKb(const char *field) {
#ifdef Q_OS_LINUX
    QFile status("/proc/self/status");
    if (!status.open(QIODevice::ReadOnly | QIODevice::Text))
        return -1;
    const QByteArray key = QByteArray(field) + ':';
    for (const QByteArray &line : status.readAll().split('\n'))
        if (line.startsWith(key))
            return line.mid(key.size()).trimmed().split(' ').value(0).toLongLong();
#else
    Q_UNUSED(field);
#endif
    return -1;
}

// The peak resident size starts again from the current one.
void resetPeak() {
#ifdef Q_OS_LINUX
    QFile refs("/proc/self/clear_refs");
    if (refs.open(QIODevice::WriteOnly))
        refs.write("5");
#endif
}

// The file out of the page cache; false where that cannot be done.
bool evict(const QString &path) {
#ifdef Q_OS_LINUX
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY);
    if (fd < 0)
        return false;
    const bool done = posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED) == 0;
    ::close(fd);
    return done;
#else
    Q_UNUSED(path);
    return false;
#endif
}

// Freed memory back to the system, so that the next load's peak counts.
void trim() {
#if defined(Q_OS_LINUX) && defined(__GLIBC__)
    malloc_trim(0);
#endif
}

struct Sample {
    double ms = 0.0;
    double decodeMs = 0.0;
    qint64 peakKb = -1;
};

struct File {
    QString path;
    std::vector<Sample> cold, warm;
    GltfShape::LoadStats stats;
    bool loaded = true;
};

Sample loadOnce(File &file) {
    trim();
    const qint64 before = statusKb("VmRSS");
    resetPeak();
    Sample sample;
    QElapsedTimer timer;
    timer.start();
    {
        GltfShape shape(file.path, QFileInfo(file.path).fileName(), QFileInfo(file.path).path());
        shape.load();
        sample.ms = timer.nsecsElapsed() / 1e6;
        const qint64 peak = statusKb("VmHWM");
        sample.peakKb = before >= 0 && peak >= 0 ? peak - before : -1;
        file.loaded = file.loaded && shape.isLoaded();
        file.stats = shape.lastLoadStats();
        sample.decodeMs = file.stats.decodeMs;
    }
    return sample;
}

double median(const std::vector<Sample> &samples, double Sample::*field) {
    std::vector<double> values;
    for (const Sample &s : samples)
        values.push_back(s.*field);
    if (values.empty())
        return -1.0;
    std::sort(values.begin(), values.end());
    const size_t n = values.size();
    return n % 2 ? values[n / 2] : 0.5 * (values[n / 2 - 1] + values[n / 2]);
}

double medianPeak(const std::vector<Sample> &samples) {
    std::vector<Sample> known;
    for (const Sample &s : samples)
        if (s.peakKb >= 0)
            known.push_back({double(s.peakKb), 0.0, s.peakKb});
    return median(known, &Sample::ms);
}

QString mib(double bytes) {
    return bytes < 0 ? QString("-") : QString::number(bytes / (1024.0 * 1024.0), 'f', 2);
}

}

int TsreTests::runGltfLoadBenchSuite(const QString &paths, bool verbose) {
    Q_UNUSED(verbose);
    std::vector<File> files;
    for (const QString &entry : paths.split(';', Qt::SkipEmptyParts)) {
        const QFileInfo info(entry);
        if (info.isDir()) {
            const QDir folder(entry);
            for (const QString &name : folder.entryList({"*.glb", "*.gltf"}, QDir::Files, QDir::Name))
                files.push_back({folder.filePath(name), {}, {}, {}, true});
        } else if (info.isFile()) {
            files.push_back({entry, {}, {}, {}, true});
        }
    }
    if (files.empty()) {
        qInfo() << "[tests:gltf-load] --test-cases: glTF files or folders, separated by ';'";
        return 2;
    }
    const int rounds = qEnvironmentVariableIsSet("TSRE_GLTF_LOAD_ROUNDS")
            ? std::max(1, qEnvironmentVariableIntValue("TSRE_GLTF_LOAD_ROUNDS")) : 5;
    // One load of each first, not counted: what the first load in a process
    // sets up once is not any file's cost.
    for (File &file : files)
        loadOnce(file);
    for (int round = 0; round < rounds; ++round)
        for (size_t k = 0; k < files.size(); ++k) {
            File &file = files[round % 2 ? files.size() - 1 - k : k];
            if (evict(file.path))
                file.cold.push_back(loadOnce(file));
            file.warm.push_back(loadOnce(file));
        }

    bool allLoaded = true;
    qInfo().noquote() << "[tests:gltf-load]" << rounds
                      << "rounds; file | MiB | cold ms | warm ms | decode ms | views | staged MiB | decoded MiB | "
                         "peak MiB cold | peak MiB warm";
    for (const File &file : files) {
        allLoaded = allLoaded && file.loaded;
        const QFileInfo info(file.path);
        const QString name = info.dir().dirName() + "/" + info.fileName();
        qInfo().noquote() << "[tests:gltf-load]"
                          << QString("%1 | %2 | %3 | %4 | %5 | %6 | %7 | %8 | %9 | %10%11")
                                     .arg(name, mib(double(info.size())))
                                     .arg(median(file.cold, &Sample::ms), 0, 'f', 1)
                                     .arg(median(file.warm, &Sample::ms), 0, 'f', 1)
                                     .arg(median(file.warm, &Sample::decodeMs), 0, 'f', 2)
                                     .arg(file.stats.compressedViews)
                                     .arg(mib(double(file.stats.stagingBytes)), mib(double(file.stats.decodedBytes)))
                                     .arg(mib(medianPeak(file.cold) * 1024.0), mib(medianPeak(file.warm) * 1024.0))
                                     .arg(file.loaded ? "" : " (not loaded)");
    }
    return allLoaded ? 0 : 1;
}
