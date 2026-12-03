/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/shape/ShapeDisplays.h>
#include <tsre/Game.h>
#include <tsre/fileFunctions/ContentPath.h>
#include <tsre/fileFunctions/FileBuffer.h>
#include <tsre/fileFunctions/ParserX.h>
#include <tsre/fileFunctions/ReadFile.h>
#include <tsre/fileFunctions/RouteFiles.h>
#include <tsre/renderer/RenderItem.h>
#include <tsre/shape/MstsMaterials.h>
#include <tsre/shape/ShapeAxes.h>
#include <tsre/shape/SFileDocument.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <vector>
#include <utility>
#include <algorithm>

namespace ShapeDisplays {

namespace {

// A field's values in turn: from a token stream (ParserX's) or a parsed
// .sd's node.
struct Tokens {
    FileBuffer *data;
    QString string() { return ParserX::GetString(data); }
    float number() { return ParserX::GetNumber(data); }
    // The numbers left inside the value's brackets.
    QVector<float> rest() {
        QVector<float> out;
        bool ok = true;
        for (float v = ParserX::GetNumberInside(data, &ok); ok; v = ParserX::GetNumberInside(data, &ok))
            out << v;
        return out;
    }
};
struct Scalars {
    const SFileDetail::Node &node;
    int next = 0;
    QString string() { return node.scalar(next++); }
    float number() { return float(node.number(next++)); }
    QVector<float> rest() {
        QVector<float> out;
        for (; next < node.scalarCount(); ++next)
            out << float(node.number(next));
        return out;
    }
};

template <class Values>
void numbers(Values &values, float *out, int count) {
    for (int i = 0; i < count; ++i)
        out[i] = values.number();
}

// A block's field, its name read (lower case).
template <class Values>
void field(Display &display, const QString &name, Values &values) {
    if (name == "document") {
        display.document = values.string().trimmed();
    } else if (name == "view") {
        display.view = values.string().trimmed();
    } else if (name == "fov") {
        display.fov = values.number();
    } else if (name == "far") {
        display.farthest = values.number();
    } else if (name == "outline") {
        display.outline = values.rest();
    } else if (name == "aim") {
        numbers(values, display.aim, 2);
    } else if (name == "name") {
        display.name = values.string().trimmed();
    } else if (name == "image") {
        display.image = values.string().trimmed();
    } else if (name == "shapehierarchy") {
        display.hierarchy = values.string().trimmed();
    } else if (name == "position") {
        numbers(values, display.position, 3);
        display.square = true;
    } else if (name == "rotation") {
        numbers(values, display.rotation, 3);
    } else if (name == "size") {
        numbers(values, display.size, 3);
    } else if (name == "resolution") {
        display.resolution[0] = int(values.number());
        display.resolution[1] = int(values.number());
    } else if (name == "surface") {
        const QString surface = values.string().trimmed();
        display.surface = surface.compare("paper", Qt::CaseInsensitive) == 0 ? Display::Surface::Paper
                : surface.compare("glass", Qt::CaseInsensitive) == 0 ? Display::Surface::Glass
                : Display::Surface::Shape;
        display.surfaceStated = true;
    } else if (name == "refreshrate") {
        display.refreshSeconds = values.number();
    } else if (name == "share") {
        using Share = Display::Share;
        const QString share = values.string().trimmed().toLower();
        display.share = share == "object" ? Share::Object : share == "station" ? Share::Station
                : share == "platform" ? Share::Platform : share == "train" ? Share::Train
                : share == "car" ? Share::Car : share == "route" ? Share::Route : Share::Default;
    } else if (name == "power") {
        display.power = values.string().trimmed();
    } else if (name == "input") {
        const QString input = values.string().trimmed().toLower();
        display.input = input == "clock" ? Display::Input::Clock
                : input == "platform" ? Display::Input::Platform
                : input == "station" ? Display::Input::Station
                : input == "train" ? Display::Input::Train
                : input == "car" ? Display::Input::Car
                : input == "eng" ? Display::Input::Eng : Display::Input::None;
    }
}

// A square needs its size; a texture its image. Whether it is a display.
// A display block with a View and no Document shows a camera's picture
// (task scripting 11). A camera needs its name and its place (a Position:
// its square, sized one metre, is its place and look); a mirror its name
// and its glass (a square).
bool finish(Display &display, Display::Kind kind) {
    if (kind == Display::Kind::Camera) {
        display.kind = kind;
        if (display.square)
            for (float &s : display.size)
                s = 1.0f;
        display.image.clear();
        return !display.name.isEmpty() && display.square;
    }
    display.kind = kind == Display::Kind::Mirror ? kind
            : display.document.isEmpty() && !display.view.isEmpty() ? Display::Kind::View : Display::Kind::Document;
    display.square = display.square && display.image.isEmpty() && display.size[0] > 0.0f && display.size[1] > 0.0f;
    if (display.kind == Display::Kind::Mirror) {
        // An outline of three points or more, else the square.
        if (display.outline.size() < 6 || display.outline.size() % 2 != 0)
            display.outline.clear();
        return !display.name.isEmpty() && display.square;
    }
    display.outline.clear();
    if (display.kind == Display::Kind::View)
        return display.square || !display.image.isEmpty();
    return !display.document.isEmpty() && (display.square || !display.image.isEmpty());
}

}

QString leftOut(const Display &display) {
    if ((display.kind == Display::Kind::Camera || display.kind == Display::Kind::Mirror) && display.name.isEmpty())
        //% "no Name"
        return qtTrId("displays.block.no.name");
    if (display.kind == Display::Kind::Camera)
        //% "no Position"
        return qtTrId("displays.block.no.position");
    if (display.kind == Display::Kind::Mirror)
        //% "no Position and Size"
        return qtTrId("displays.block.no.square");
    if (display.document.isEmpty() && display.kind != Display::Kind::View)
        //% "no Document"
        return qtTrId("displays.block.no.document");
    //% "neither an Image nor a Position and a Size"
    return qtTrId("displays.block.no.place");
}

bool readBlock(FileBuffer *data, Display &display, Display::Kind kind) {
    display = Display();
    Tokens tokens{data};
    QString sh;
    while (!((sh = ParserX::NextTokenInside(data).toLower()) == "")) {
        field(display, sh, tokens);
        ParserX::SkipToken(data);
    }
    return finish(display, kind);
}

QVector<float> triangulate(const QVector<float> &outline) {
    QVector<float> out;
    const int n = int(outline.size() / 2);
    if (n < 3)
        return out;
    const auto x = [&outline](int i) { return double(outline[2 * i]); };
    const auto y = [&outline](int i) { return double(outline[2 * i + 1]); };
    double twice = 0.0;
    for (int i = 0; i < n; ++i)
        twice += x(i) * y((i + 1) % n) - x((i + 1) % n) * y(i);
    const double turn = twice >= 0.0 ? 1.0 : -1.0;
    const auto cross = [&](int a, int b, int c) {
        return (x(b) - x(a)) * (y(c) - y(a)) - (y(b) - y(a)) * (x(c) - x(a));
    };
    // Inside or on its edges (a reflex corner on a diagonal blocks it too),
    // not one of its corners.
    const auto inside = [&](int p, int a, int b, int c) {
        const auto same = [&](int q) { return x(p) == x(q) && y(p) == y(q); };
        return !same(a) && !same(b) && !same(c) && turn * cross(a, b, p) >= 0.0 && turn * cross(b, c, p) >= 0.0
                && turn * cross(c, a, p) >= 0.0;
    };
    // Each triangle counter-clockwise (x right, y up), as the square's.
    const auto add = [&](int a, int b, int c) {
        if (turn < 0.0)
            std::swap(b, c);
        out << float(x(a)) << float(y(a)) << float(x(b)) << float(y(b)) << float(x(c)) << float(y(c));
    };
    // Ear clipping: a convex corner with no other corner in its triangle.
    std::vector<int> left(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i)
        left[size_t(i)] = i;
    while (left.size() > 3) {
        bool clipped = false;
        for (size_t i = 0; i < left.size() && !clipped; ++i) {
            const int a = left[(i + left.size() - 1) % left.size()], b = left[i], c = left[(i + 1) % left.size()];
            if (turn * cross(a, b, c) <= 1e-12)
                continue;
            bool empty = true;
            for (int p : left)
                if (p != a && p != b && p != c && inside(p, a, b, c)) {
                    empty = false;
                    break;
                }
            if (!empty)
                continue;
            add(a, b, c);
            left.erase(left.begin() + std::ptrdiff_t(i));
            clipped = true;
        }
        // Not simple (crossing edges, points in a line): the rest as a fan.
        if (!clipped) {
            for (size_t i = 1; i + 1 < left.size(); ++i)
                add(left[0], left[i], left[i + 1]);
            return out;
        }
    }
    add(left[0], left[1], left[2]);
    return out;
}

bool blockKind(const QString &name, Display::Kind &kind) {
    if (name == QLatin1String("esd_tsredisplay"))
        kind = Display::Kind::Document;
    else if (name == QLatin1String("esd_tsrecamera"))
        kind = Display::Kind::Camera;
    else if (name == QLatin1String("esd_tsremirror"))
        kind = Display::Kind::Mirror;
    else
        return false;
    return true;
}

void mirror(Display &display) {
    ShapeAxes::mirrorPoint(display.position);
    ShapeAxes::mirrorRotation(display.rotation);
    // A turn as the Rotation's (about x, then y).
    float aim[3] = {display.aim[0], display.aim[1], 0.0f};
    ShapeAxes::mirrorRotation(aim);
    display.aim[0] = aim[0];
    display.aim[1] = aim[1];
}

QVector<Display> read(const SFileDetail::Node &shape, QStringList *problems) {
    QVector<Display> displays;
    // In the file's order (task scripting 11: cameras and mirrors besides).
    for (const SFileDetail::Node block : shape.children()) {
        Display::Kind kind;
        if (!blockKind(block.name().toLower(), kind))
            continue;
        Display display;
        for (const SFileDetail::Node value : block.children()) {
            Scalars scalars{value};
            field(display, value.name().toLower(), scalars);
        }
        if (finish(display, kind))
            displays.push_back(display);
        else if (problems != nullptr)
            *problems << leftOut(display);
    }
    return displays;
}

void applySurface(RenderItem &item, Display::Surface surface) {
    if (surface == Display::Surface::Shape)
        return;
    const bool glass = surface == Display::Surface::Glass;
    if (!item.pbr.enabled) {
        MstsMaterials::applyLight(item, glass ? -8 : -5);
        return;
    }
    const RenderItem::Pbr &own = item.pbr;
    const int base = RenderItem::Pbr::MAP_BASE_COLOR;
    RenderItem::Pbr preset;
    preset.enabled = true;
    // As painted (KHR_materials_unlit: auto exposure undone).
    preset.unlit = glass;
    preset.metallic = 0.0f;
    preset.roughness = 1.0f;
    preset.alphaCutoff = own.alphaCutoff;
    preset.blend = own.blend;
    preset.texCoords[base] = own.texCoords[base];
    preset.uvTransforms[base] = own.uvTransforms[base];
    preset.wrap[base][0] = own.wrap[base][0];
    preset.wrap[base][1] = own.wrap[base][1];
    item.pbr = preset;
}

QVector<Display> read(const QString &shapePath) {
    QVector<Display> displays;
    QFile file(ContentPath::withExtension(shapePath, "sd"));
    if (!file.open(QIODevice::ReadOnly))
        return displays;
    FileBuffer *data = ReadFile::read(&file);
    file.close();
    data->toUtf16();
    data->skipBOM();
    QString sh;
    QString axes;
    // As SFileLegacy::loadSd: the header passes, the shape's block is read.
    while (!((sh = ParserX::NextTokenInside(data).toLower()) == "")) {
        if (sh != "shape")
            continue;
        ParserX::GetString(data);
        while (!((sh = ParserX::NextTokenInside(data).toLower()) == "")) {
            Display display;
            Display::Kind kind;
            if (blockKind(sh, kind)) {
                if (readBlock(data, display, kind))
                    displays.push_back(display);
            } else if (sh == "esd_tsreaxes")
                axes = ParserX::GetString(data);
            ParserX::SkipToken(data);
        }
        ParserX::SkipToken(data);
    }
    delete data;
    // In the model's own axes (task shapes 20).
    if (ShapeAxes::mirrors(ShapeAxes::fromName(axes), ShapeAxes::ofModel(shapePath)))
        for (Display &display : displays)
            mirror(display);
    return displays;
}

// The vehicle's folder of a path under TRAINS/TRAINSET (`trainset` the index
// of TRAINSET in its parts): the nearest folder holding a vehicle's file,
// walking up from the path, else the first folder under TRAINSET.
QString vehicleFolder(const QStringList &parts, int trainset) {
    for (int last = int(parts.size()) - 2; last > trainset; --last) {
        const QString folder = QStringList(parts.mid(0, last + 1)).join(QLatin1Char('/'));
        if (!QDir(folder).entryList(QStringList() << "*.eng" << "*.wag" << "*.mmd", QDir::Files).isEmpty())
            return folder;
    }
    return QStringList(parts.mid(0, trainset + 2)).join(QLatin1Char('/'));
}

QString displayName(const Display &display) {
    if (!display.name.isEmpty())
        return display.name;
    return display.document.section(QLatin1Char('/'), -1).section(QLatin1Char('\\'), -1).section(QLatin1Char('.'), 0, -2);
}

QString documentsFolder(const QString &shapePath) {
    const QStringList parts = QString(shapePath).replace(QLatin1Char('\\'), QLatin1Char('/')).split(QLatin1Char('/'));
    for (int i = 0; i + 2 < parts.size(); ++i) {
        // ROUTES/<route>/... and TRAINS/TRAINSET/<dir>/...
        if (parts[i].compare("ROUTES", Qt::CaseInsensitive) == 0)
            return QStringList(parts.mid(0, i + 2)).join(QLatin1Char('/')) + "/DISPLAYS";
        if (parts[i].compare("TRAINS", Qt::CaseInsensitive) == 0
                && parts[i + 1].compare("TRAINSET", Qt::CaseInsensitive) == 0 && i + 3 < parts.size())
            return vehicleFolder(parts, i + 1) + "/DISPLAYS";
    }
    return QString();
}

QStringList sharedFolders() {
    return {QStringLiteral("assets/displays"), QString("appdata/") + Game::AppDataVersion + "/ui/displays"};
}

QString sharedDocument(const QString &name, const QStringList &folders) {
    if (name.isEmpty() || name.startsWith(QLatin1Char('.')) || name.contains(QLatin1Char('/'))
            || name.contains(QLatin1Char('\\')))
        return QString();
    for (const QString &folder : folders) {
        const QFileInfo file(folder + "/" + name + ".rml");
        if (file.isFile())
            return file.absoluteFilePath();
    }
    return QString();
}

bool isShared(const QString &documentPath, const QStringList &folders) {
    // The folder itself too (RmlUi's base for a document's pictures); as
    // written, and with links followed (a linked assets folder).
    return std::any_of(folders.cbegin(), folders.cend(),
                       [&documentPath](const QString &folder) { return ContentPath::within(documentPath, folder); });
}

SimisDocument::Roots roots(const QString &path) {
    SimisDocument::Roots found;
    found.route = Game::routeFolder();
    if (isShared(path)) {
        found.game = Game::root;
        return found;
    }
    const QStringList parts = QString(path).replace(QLatin1Char('\\'), QLatin1Char('/')).split(QLatin1Char('/'));
    for (int i = 0; i + 1 < parts.size(); ++i) {
        if (parts[i].compare("ROUTES", Qt::CaseInsensitive) == 0) {
            found.game = QStringList(parts.mid(0, i)).join(QLatin1Char('/'));
            break;
        }
        if (parts[i].compare("TRAINS", Qt::CaseInsensitive) == 0) {
            found.game = QStringList(parts.mid(0, i)).join(QLatin1Char('/'));
            if (parts[i + 1].compare("TRAINSET", Qt::CaseInsensitive) == 0 && i + 3 < parts.size())
                found.vehicle = vehicleFolder(parts, i + 1);
            break;
        }
    }
    return found;
}

QString documentFile(const QString &shapePath, const QString &document, QString *problem) {
    const QString folder = documentsFolder(shapePath);
    // A plain name: a shared one where the shape's folder has none.
    const QString written = document.trimmed();
    const QString shared = written.endsWith(QLatin1String(".rml"), Qt::CaseInsensitive)
            ? sharedDocument(written.chopped(4)) : QString();
    if (folder.isEmpty()) {
        if (!shared.isEmpty())
            return shared;
        if (problem)
            *problem = "the shape is in no route's or trainset's folder, so it has no DISPLAYS folder";
        return QString();
    }
    // As written by a file in that folder: no root and [[Here]] mean it.
    const QString own = SimisDocument::resolve(document, folder + "/.sd", roots(shapePath), problem,
                                               SimisDocument::Rule::Documents);
    return !shared.isEmpty() && !own.isEmpty() && !RouteFiles::exists(own) ? shared : own;
}

QString picturesFolder(const QString &documentPath) {
    const QStringList parts =
            QString(documentPath).replace(QLatin1Char('\\'), QLatin1Char('/')).split(QLatin1Char('/'));
    for (int i = 0; i + 2 < parts.size(); ++i) {
        if (parts[i].compare("ROUTES", Qt::CaseInsensitive) == 0
                && parts[i + 2].compare("DISPLAYS", Qt::CaseInsensitive) == 0)
            return QStringList(parts.mid(0, i + 2)).join(QLatin1Char('/')) + "/TEXTURES";
        if (parts[i].compare("TRAINS", Qt::CaseInsensitive) == 0
                && parts[i + 1].compare("TRAINSET", Qt::CaseInsensitive) == 0 && i + 3 < parts.size())
            for (int d = i + 3; d < parts.size(); ++d)
                if (parts[d].compare("DISPLAYS", Qt::CaseInsensitive) == 0)
                    return QStringList(parts.mid(0, d)).join(QLatin1Char('/'));
    }
    return QString();
}

bool isPicture(const QString &path) {
    static const QStringList kinds = {"ace", "dds", "ktx2", "png", "jpg", "jpeg", "bmp", "tga", "gif", "webp"};
    return kinds.contains(QFileInfo(path).suffix().toLower());
}

}
