#include "TextureLoadBenchmark.h"

#include <tsre/texture/AceLib.h>
#include <tsre/texture/DdsLib.h>
#include <tsre/texture/KtxLib.h>
#include <tsre/texture/Texture.h>
#include <QDebug>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>
#include <QThreadPool>
#include <algorithm>
#include <atomic>
#if defined(Q_OS_LINUX)
#include <fcntl.h>
#include <unistd.h>
#endif

namespace {

const char *Log = "[tests:texture-load-benchmark]";

// The file's pages dropped from the cache (a cold read); false where that
// cannot be done.
bool dropFromCache(const QString &path) {
#if defined(Q_OS_LINUX)
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY);
    if (fd < 0)
        return false;
    const int result = ::posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);
    ::close(fd);
    return result == 0;
#else
    Q_UNUSED(path);
    return false;
#endif
}

bool loadOne(const QString &path, int quality, QString &error) {
    Texture texture;
    texture.displayOnly = true;
    const QString type = QFileInfo(path).suffix().toLower();
    if (type == "ktx2") {
        KtxReadOptions options;
        options.quality = quality;
        return KtxLib::load(path, texture, options, error);
    }
    if (type == "dds") {
        DdsReadOptions options;
        options.quality = quality;
        return DdsLib::load(path, texture, options, error);
    }
    AceLoadOptions options;
    options.quality = quality;
    return AceLib::load(path, texture, options, error);
}

} // namespace

int TsreTests::runTextureLoadBenchmark(const QString &casesFile, bool verbose) {
    QFile file(casesFile);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << Log << "needs --test-cases with a JSON file:" << casesFile;
        return 2;
    }
    const QJsonObject cases = QJsonDocument::fromJson(file.readAll()).object();
    const int threads = cases.value("threads").toInt(0) > 0
            ? cases.value("threads").toInt()
            : std::max(2, QThread::idealThreadCount() - 1);
    const bool cold = cases.value("cold").toBool(false);
    const int quality = std::max(1, cases.value("quality").toInt(1));
    int failures = 0;
    for (const QJsonValue &value : cases.value("folders").toArray()) {
        const QString folder = value.toString();
        QStringList paths;
        qint64 bytes = 0;
        QDirIterator it(folder, QDir::Files, QDirIterator::Subdirectories | QDirIterator::FollowSymlinks);
        while (it.hasNext()) {
            const QString path = it.next();
            const QString type = QFileInfo(path).suffix().toLower();
            if (type == "dds" || type == "ktx2" || type == "ace") {
                paths.append(path);
                bytes += QFileInfo(path).size();
            }
        }
        int dropped = 0;
        if (cold)
            for (const QString &path : paths)
                dropped += dropFromCache(path) ? 1 : 0;
        std::atomic<int> failed{0};
        QThreadPool pool;
        pool.setMaxThreadCount(threads);
        QElapsedTimer timer;
        timer.start();
        for (const QString &path : paths)
            pool.start([&, path] {
                QString error;
                if (!loadOne(path, quality, error)) {
                    ++failed;
                    if (verbose)
                        qWarning().noquote() << Log << path << error;
                }
            });
        pool.waitForDone();
        const qint64 ms = std::max<qint64>(1, timer.elapsed());
        failures += failed.load();
        qInfo().noquote() << QString("%1 %2: %3 files, %4 MB, %5 threads, %6 (%7 dropped), quality %8: %9 ms, "
                                     "%10 MB/s of files, %11 failed")
                                 .arg(Log, folder).arg(paths.size()).arg(bytes / 1e6, 0, 'f', 1).arg(threads)
                                 .arg(cold ? "cold" : "warm").arg(dropped).arg(quality).arg(ms)
                                 .arg(bytes / 1e3 / ms, 0, 'f', 1).arg(failed.load());
    }
    return failures == 0 ? 0 : 1;
}
