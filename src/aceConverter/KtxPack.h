#ifndef TSRE_KTX_PACK_H
#define TSRE_KTX_PACK_H

#include <tsre/texture/KtxDocument.h>
#include <QString>
#include <QStringList>
#include <QVector>
#include <functional>

// DDS textures to KTX2 without loss (docs/tasks/textures/06-ktx2.md): the
// texture converter's console, one file or every .dds under a folder. Each
// .ktx2 is written whole or not at all, read back and compared with its DDS
// block for block (pixel for pixel), and only then the DDS is deleted.
namespace KtxPack {

struct Options {
    int zstdLevel = 19;
    // Keep each DDS beside its .ktx2 (a folder's run; one file's is always
    // kept).
    bool keepSource = false;
    // Say what would be done; nothing written or deleted.
    bool dryRun = false;
    int threads = 0; // 0: the CPU's threads
    QByteArray writer = "TSRE5";
};

enum class Outcome { Converted, Kept, Failed };

struct FileResult {
    QString dds, ktx2;
    Outcome outcome = Outcome::Kept;
    QString reason;
    qint64 bytesBefore = 0, bytesAfter = 0;
    KtxDocument::Format format = KtxDocument::Format::Unknown;
    bool deleted = false;
};

// Another file of the DDS's name beside it (an .ace, .tga, .ktx, .png, .bmp,
// .jpg or .tex, in any case) that would load in place of the .ktx2 once the
// DDS is gone; empty for none.
QString shadowingFile(const QString &dds);

// One DDS to the .ktx2 given (replaced if there), the DDS deleted after the
// check unless options.keepSource.
FileResult convertFile(const QString &dds, const QString &ktx2, const Options &options);

struct Report {
    QString folder;
    Options options;
    QVector<FileResult> files;
    qint64 milliseconds = 0;
    int converted() const;
    int kept() const;
    int failed() const;
    QString text() const;
};

// Every .dds under the folder (its subfolders too), each to the .ktx2 of
// its name beside it; progress after each file.
Report convertFolder(const QString &folder, const Options &options,
                     const std::function<void(const FileResult &, int done, int total)> &progress = {});

} // namespace KtxPack

#endif
