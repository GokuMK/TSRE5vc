#include "AceConverter.h"
#include "AceConverterWindow.h"
#include "KtxPack.h"
#include "TSRE5Version.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImageReader>
#include <QSaveFile>
#include <QTextStream>
#include <memory>

namespace AceConverter {
namespace {
// KTX2 output (docs/tasks/textures/06-ktx2.md): DDS blocks kept, Zstandard.
bool ktx2Options(const QCommandLineParser &parser, KtxPack::Options &options, QString &error) {
    options.writer = QByteArray("TSRE5 v") + TSRE5_VERSION;
    bool ok = true;
    if (parser.isSet("level")) {
        options.zstdLevel = parser.value("level").toInt(&ok);
        if (!ok || options.zstdLevel < 1 || options.zstdLevel > 22) {
            error = "--level takes 1 to 22.";
            return false;
        }
    }
    if (parser.isSet("threads")) {
        options.threads = parser.value("threads").toInt(&ok);
        if (!ok || options.threads < 1) {
            error = "--threads takes a number from 1.";
            return false;
        }
    }
    options.keepSource = parser.isSet("keep-source");
    options.dryRun = parser.isSet("dry-run");
    return true;
}

int convertFolder(const QCommandLineParser &parser, const KtxPack::Options &options) {
    const QString folder = QFileInfo(parser.value("folder")).absoluteFilePath();
    if (!QFileInfo(folder).isDir()) {
        QTextStream(stderr) << "Ace Converter: No such folder: " << folder << '\n';
        return 1;
    }
    QTextStream out(stdout);
    out << (options.dryRun ? "Dry run, DDS to KTX2: " : "DDS to KTX2: ") << QDir::toNativeSeparators(folder) << '\n';
    out.flush();
    QElapsedTimer sinceLine;
    sinceLine.start();
    qint64 before = 0, after = 0;
    int converted = 0, kept = 0, failed = 0;
    const KtxPack::Report report = KtxPack::convertFolder(folder, options,
        [&](const KtxPack::FileResult &file, int done, int total) {
            if (file.outcome == KtxPack::Outcome::Converted) {
                ++converted;
                before += file.bytesBefore;
                after += file.bytesAfter;
            } else if (file.outcome == KtxPack::Outcome::Kept) {
                ++kept;
            } else {
                ++failed;
                QTextStream(stderr) << "Ace Converter: " << QDir::toNativeSeparators(file.dds) << ": "
                                    << file.reason << '\n';
            }
            if (done == total || sinceLine.elapsed() >= 10000) {
                sinceLine.restart();
                out << QString("%1/%2 files: %3 converted (%4 -> %5 GB), %6 kept, %7 failed\n")
                           .arg(done).arg(total).arg(converted)
                           .arg(before / 1e9, 0, 'f', 2).arg(after / 1e9, 0, 'f', 2)
                           .arg(kept).arg(failed);
                out.flush();
            }
        });
    const QString text = report.text();
    out << '\n' << text;
    // The report beside the folder (a dry run's only when asked for).
    QString reportPath = parser.value("report");
    if (reportPath.isEmpty() && !options.dryRun)
        reportPath = QFileInfo(folder).absolutePath() + '/' + QFileInfo(folder).fileName() + "-ktx2-report.txt";
    if (!reportPath.isEmpty()) {
        QSaveFile file(reportPath);
        if (file.open(QIODevice::WriteOnly) && file.write(text.toUtf8()) >= 0 && file.commit())
            out << "\nReport: " << QDir::toNativeSeparators(QFileInfo(reportPath).absoluteFilePath()) << '\n';
        else
            QTextStream(stderr) << "Ace Converter: Cannot write the report " << reportPath << '\n';
    }
    return report.failed() > 0 ? 1 : 0;
}
} // namespace

int run(int argc, char **argv, const std::function<int(const QString &)> &launchGui) {
    QCommandLineParser parser;
    parser.setApplicationDescription("Ace Converter: preview images or convert one file without opening a window.");
    parser.addHelpOption();
    parser.addOption({"aceconv", "Run Ace Converter."});
    parser.addOption({{"i", "file"}, "Input ACE, DDS or image file.", "path"});
    parser.addOption({{"o", "output"}, "Output file; runs a console conversion and exits.", "path"});
    QStringList names;
    for (const auto &entry : encodings()) names << QLatin1String(entry.key);
    parser.addOption({{"f", "ace-format"}, "ACE pixel format: " + names.join(", ") + ". Default: rgba for transparency, otherwise rgb.", "format"});
    parser.addOption({{"m", "mipmaps"}, "Generate ACE mipmaps (square, power-of-two images only)."});
    parser.addOption({{"z", "zlib"}, "Compress the ACE file envelope with zlib."});
    parser.addOption({{"w", "overwrite"}, "Allow a console conversion to replace an existing output file."});
    parser.addOption({"folder", "Convert every .dds under this folder and its subfolders (with --to ktx2); "
                                "each DDS is deleted once its .ktx2 is read back and matches it.", "path"});
    parser.addOption({"to", "The format a folder is converted to: ktx2.", "format"});
    parser.addOption({"keep-source", "Keep each DDS beside its .ktx2 (a folder's conversion)."});
    parser.addOption({"level", "Zstandard level of KTX2 output, 1 to 22. Default: 19.", "n"});
    parser.addOption({"threads", "Threads of a folder's conversion. Default: the CPU's.", "n"});
    parser.addOption({"dry-run", "Say what a folder's conversion would do; nothing is written or deleted."});
    parser.addOption({"report", "Where a folder's report is written. Default: beside the folder, "
                                "<folder>-ktx2-report.txt.", "file"});
    parser.addOption({"profile", "TSRE settings profile for the GUI.", "name"});
    parser.addOption({"settings", "TSRE settings JSON file for the GUI.", "file"});
    parser.addOption({"appdata-profile", "Use the TSRE user-application-data settings profile for the GUI."});
    parser.addOption({"set", "Override a TSRE GUI setting (key=value).", "key=value"});
    parser.addPositionalArgument("input", "Optional input path instead of --file.", "[input]");
    QStringList args;
    for (int i = 0; i < argc; ++i) args << QString::fromLocal8Bit(argv[i]);
    auto usageError = [](const QString &message) {
        QTextStream(stderr) << "Ace Converter: " << message << "\nUse --aceconv --help for usage.\n";
        return 2;
    };
    if (!parser.parse(args)) return usageError(parser.errorText());
    // Help and ordinary raster conversion do not need a GUI platform plugin.
    if (parser.isSet("help")) {
        QCoreApplication app(argc, argv);
        QTextStream(stdout) << parser.helpText();
        return 0;
    }
    const bool folderRun = parser.isSet("folder");
    const bool ktx2Output = parser.isSet("output")
            && QFileInfo(parser.value("output")).suffix().compare("ktx2", Qt::CaseInsensitive) == 0;
    if (!folderRun && (parser.isSet("to") || parser.isSet("keep-source") || parser.isSet("threads")
                       || parser.isSet("dry-run") || parser.isSet("report")))
        return usageError("--to, --keep-source, --threads, --dry-run and --report belong to --folder.");
    if (!folderRun && !ktx2Output && parser.isSet("level"))
        return usageError("--level belongs to KTX2 output (--folder, or an .ktx2 --output).");
    if (folderRun) {
        if (parser.isSet("file") || parser.isSet("output") || !parser.positionalArguments().isEmpty())
            return usageError("--folder converts a folder in place; it takes no --file or --output.");
        if (parser.value("to").compare("ktx2", Qt::CaseInsensitive) != 0)
            return usageError("--folder needs --to ktx2.");
        if (parser.isSet("ace-format") || parser.isSet("mipmaps") || parser.isSet("zlib") || parser.isSet("overwrite"))
            return usageError("ACE export arguments do not apply to --folder.");
        KtxPack::Options options;
        QString error;
        if (!ktx2Options(parser, options, error))
            return usageError(error);
        QCoreApplication app(argc, argv);
        return convertFolder(parser, options);
    }
    const QStringList positional = parser.positionalArguments();
    if (positional.size() > 1 || (parser.isSet("file") && !positional.isEmpty()))
        return usageError("Supply one input path, using --file/-i or a positional argument.");
    const QString input = parser.isSet("file") ? parser.value("file") : positional.value(0);
    if (parser.isSet("file") && input.isEmpty()) return usageError("The input path is empty.");
    const bool console = parser.isSet("output");
    if (!console && (parser.isSet("ace-format") || parser.isSet("mipmaps") || parser.isSet("zlib") || parser.isSet("overwrite")))
        return usageError("Export arguments require --output; choose export settings in the GUI.");
    if (!console) {
        if (launchGui) return launchGui(input);
        QApplication app(argc, argv);
        app.setApplicationName("Ace Converter");
        app.setStyle("Fusion");
        AceConverterWindow window;
        window.show();
        if (!input.isEmpty()) window.loadFile(input);
        return app.exec();
    }
    const QString output = parser.value("output");
    if (parser.isSet("profile") || parser.isSet("settings") || parser.isSet("appdata-profile") || parser.isSet("set"))
        return usageError("TSRE settings arguments apply to GUI launches, not console conversion.");
    if (input.isEmpty() || output.isEmpty()) return usageError("Console conversion requires input and output paths.");
    if (ktx2Output) {
        // One DDS, blocks kept; the DDS stays.
        if (parser.isSet("ace-format") || parser.isSet("mipmaps") || parser.isSet("zlib"))
            return usageError("ACE export arguments require an .ace output file.");
        if (QFileInfo(input).suffix().compare("dds", Qt::CaseInsensitive) != 0)
            return usageError("KTX2 output takes a DDS input (its blocks kept); other images later.");
        KtxPack::Options options;
        QString error;
        if (!ktx2Options(parser, options, error))
            return usageError(error);
        options.keepSource = true;
        QCoreApplication app(argc, argv);
        if (QFileInfo::exists(output) && !parser.isSet("overwrite")) {
            QTextStream(stderr) << "Ace Converter: Output already exists; use --overwrite to replace it.\n";
            return 1;
        }
        const KtxPack::FileResult result = KtxPack::convertFile(input, output, options);
        if (result.outcome != KtxPack::Outcome::Converted) {
            QTextStream(stderr) << "Ace Converter: " << result.reason << '\n';
            return 1;
        }
        QTextStream(stdout) << "Converted " << input << " -> " << output << " (" << result.bytesBefore
                            << " -> " << result.bytesAfter << " bytes)\n";
        return 0;
    }
    const bool ace = QFileInfo(output).suffix().compare("ace", Qt::CaseInsensitive) == 0;
    if (!ace && (parser.isSet("ace-format") || parser.isSet("mipmaps") || parser.isSet("zlib")))
        return usageError("ACE export arguments require an .ace output file.");
    AceWriteOptions options;
    if (parser.isSet("ace-format") && !parseEncoding(parser.value("ace-format"), options.encoding))
        return usageError("Unknown ACE pixel format: " + parser.value("ace-format"));
    options.mipmaps = parser.isSet("mipmaps");
    options.zlib = parser.isSet("zlib");
    auto app = std::make_unique<QCoreApplication>(argc, argv);
    if (QFileInfo::exists(output) && !parser.isSet("overwrite")) {
        QTextStream(stderr) << "Ace Converter: Output already exists; use --overwrite to replace it.\n";
        return 1;
    }
    // Qt's optional SVG reader uses the GUI font database for text. It still
    // requires no window or OpenGL context, but does need a GUI platform.
    if (QImageReader::imageFormat(input).startsWith("svg")) {
        app.reset();
        app = std::make_unique<QGuiApplication>(argc, argv);
    }
    Image image;
    QString error;
    if (!load(input, image, error)) {
        QTextStream(stderr) << "Ace Converter: " << error << '\n';
        return 1;
    }
    if (!parser.isSet("ace-format")) options.encoding = image.transparency ? AceEncoding::Rgba : AceEncoding::Rgb;
    if (!save(image, output, options, error)) {
        QTextStream(stderr) << "Ace Converter: " << error << '\n';
        return 1;
    }
    QTextStream(stdout) << "Converted " << input << " -> " << output << '\n';
    return 0;
}
}
