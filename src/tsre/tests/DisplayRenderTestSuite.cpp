/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/tests/DisplayRenderTestSuite.h>
#include <tsre/tests/TokenTestSupport.h>
#include <tsre/renderer/OpenGL3Renderer.h>
#include <tsre/renderer/UiDrawList.h>
#include <tsre/renderer/rhi/RhiContext.h>
#include <tsre/renderer/rhi/RhiTextures.h>
#include <tsre/renderer/rhi/RhiUiDrawer.h>
#include <tsre/sim/RouteBook.h>
#include <tsre/sim/TrackAhead.h>
#include <tsre/ui/UiDeviceStart.h>
#include <tsre/ui/UiDisplayDocument.h>
#include <tsre/ui/UiRuntime.h>
#include <tsre/Game.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QThread>
#include <QElapsedTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QScopedValueRollback>
#include <rhi/qrhi.h>
#include <memory>

namespace TsreTests {

namespace {

// A JSON object's values as a document's (`eng`, `cab`): flags, numbers,
// text.
void values(const QJsonObject &from, QVariantHash &into) {
    for (auto it = from.begin(); it != from.end(); ++it) {
        if (it.value().isBool())
            into.insert(it.key(), it.value().toBool());
        else if (it.value().isDouble())
            into.insert(it.key(), it.value().toDouble());
        else
            into.insert(it.key(), it.value().toString());
    }
}

::ShapeDisplays::Display::Input inputOf(const QString &name) {
    const QString n = name.trimmed().toLower();
    using Input = ::ShapeDisplays::Display::Input;
    return n == "clock" ? Input::Clock : n == "platform" ? Input::Platform : n == "station" ? Input::Station
            : n == "train" ? Input::Train : n == "car" ? Input::Car : n == "eng" ? Input::Eng : Input::None;
}

// A document's draw list drawn by QRhi (task scripting 12: `"renderer":
// "rhi"`), as RhiRenderer::drawUiTextures draws one, into a texture with a
// stencil (the renderer's has one once a list holds clip masks), and read
// back. Pictures (TexLib's) are left out.
struct RhiDrawing {
    QRhi *rhi = nullptr;
    unsigned int handle = 0;
    QSize size;
    std::unique_ptr<QRhiRenderBuffer> depthStencil;
    std::unique_ptr<QRhiTextureRenderTarget> target;
    std::unique_ptr<QRhiRenderPassDescriptor> pass;
    std::unique_ptr<RhiUiDrawer> drawer;

    bool make(QRhi *with, const QSize &pixels) {
        rhi = with;
        size = pixels;
        handle = RhiTextures::createTarget(size.width(), size.height());
        QRhiTexture *texture = RhiTextures::texture(handle);
        if (rhi == nullptr || texture == nullptr)
            return false;
        depthStencil.reset(rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, size));
        if (!depthStencil->create())
            return false;
        target.reset(rhi->newTextureRenderTarget(
                QRhiTextureRenderTargetDescription(QRhiColorAttachment(texture), depthStencil.get())));
        pass.reset(target->newCompatibleRenderPassDescriptor());
        target->setRenderPassDescriptor(pass.get());
        drawer = std::make_unique<RhiUiDrawer>(rhi);
        return target->create();
    }
    // The picture, null when it could not be drawn or read; `ms` the time
    // to the frame's end (its drawing done).
    QImage draw(UiDrawList &list, double *ms = nullptr) {
        QElapsedTimer timer;
        timer.start();
        QRhiCommandBuffer *cb = nullptr;
        if (!target || rhi->beginOffscreenFrame(&cb) != QRhi::FrameOpSuccess)
            return QImage();
        if (QRhiResourceUpdateBatch *textures = RhiTextures::takeUpdates())
            cb->resourceUpdate(textures);
        QRhiResourceUpdateBatch *batch = rhi->nextResourceUpdateBatch();
        drawer->prepare(list, batch, pass.get(), size, [](int, bool &) { return nullptr; }, true, true);
        cb->beginPass(target.get(), QColor::fromRgbF(0.0f, 0.0f, 0.0f, 0.0f), {1.0f, 0}, batch);
        drawer->record(cb);
        cb->endPass();
        rhi->endOffscreenFrame();
        if (ms != nullptr)
            *ms = double(timer.nsecsElapsed()) * 1e-6;
        QByteArray rows;
        if (RhiTextures::readBack(handle, rows) != RhiTextures::Contents::Rgba8
                || rows.size() < size.width() * size.height() * 4)
            return QImage();
        return QImage(reinterpret_cast<const uchar *>(rows.constData()), size.width(), size.height(),
                      QImage::Format_RGBA8888).copy();
    }
    ~RhiDrawing() {
        drawer.reset();
        target.reset();
        pass.reset();
        depthStencil.reset();
        if (handle != 0)
            RhiTextures::release(handle);
    }
};

QImage readTexture(QOpenGLExtraFunctions *f, unsigned int texture, int width, int height) {
    GLuint framebuffer = 0;
    GLint previous = 0;
    f->glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous);
    f->glGenFramebuffers(1, &framebuffer);
    f->glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    f->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    QImage image(width, height, QImage::Format_RGBA8888);
    // The texture's first row is the document's top, as an image's.
    f->glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, image.bits());
    f->glBindFramebuffer(GL_FRAMEBUFFER, GLuint(previous));
    f->glDeleteFramebuffers(1, &framebuffer);
    return image;
}

}

int runDisplayRenderSuite(const QString &casesFile, bool verbose) {
    TokenTest::Suite test{"[tests:display-render]", verbose};
    QFile file(casesFile);
    if (!file.open(QIODevice::ReadOnly)) {
        test.check(false, "the cases file opens: " + casesFile);
        return test.finish();
    }
    const QJsonObject cases = QJsonDocument::fromJson(file.readAll()).object();
    const QDir base = QFileInfo(casesFile).absoluteDir();
    const QString out = base.absoluteFilePath(cases.value("out").toString("."));
    QDir().mkpath(out);
    const QString folder = QDir::current().filePath(QString("appdata/") + Game::AppDataVersion + "/ui");
    if (!Ui::Runtime::start(folder)) {
        test.check(false, "RmlUi starts with TSRE's UI folder");
        return test.finish();
    }
    // QRhi's pictures too (`"renderer": "rhi"`, task scripting 12): on
    // OpenGL (core.rendering.rhiApi=opengl) QRhi takes TSRE's GLSL 330
    // shaders only from a core profile context (as the displays suite).
    const bool withRhi = cases.value("renderer").toString() == QLatin1String("rhi");
    QRhi *rhi = nullptr;
    if (withRhi) {
        QSurfaceFormat core = QSurfaceFormat::defaultFormat();
        core.setVersion(3, 3);
        core.setProfile(QSurfaceFormat::CoreProfile);
        QSurfaceFormat::setDefaultFormat(core);
        RhiContext *rhiContext = RhiContext::instance();
        rhi = rhiContext != nullptr ? rhiContext->rhi() : nullptr;
        test.check(rhi != nullptr && rhi->backend() != QRhi::Null,
                   QString("QRhi to draw with: ") + (rhi != nullptr ? rhi->backendName() : "none"));
    }
    QOpenGLContext context;
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CompatibilityProfile);
    context.setFormat(format);
    QOffscreenSurface surface;
    const bool gl = context.create();
    if (gl) {
        surface.setFormat(context.format());
        surface.create();
    }
    if (!gl || !context.makeCurrent(&surface)) {
        test.check(false, "OpenGL: an offscreen context");
        Ui::Runtime::stop();
        return test.finish();
    }
    QOpenGLExtraFunctions *f = context.extraFunctions();
    {
        // Pictures uploaded for OpenGL, which draws here (a QRhi profile's
        // would go to QRhi).
        const QScopedValueRollback<QString> backend(Game::renderBackend, QString("opengl"));
        OpenGL3Renderer renderer;
        for (const QJsonValue &entry : cases.value("documents").toArray()) {
            const QJsonObject d = entry.toObject();
            const QString path = base.absoluteFilePath(d.value("file").toString());
            const QJsonArray size = d.value("size").toArray();
            const QSize pixels(size.size() == 2 ? size[0].toInt() : 640, size.size() == 2 ? size[1].toInt() : 480);
            Ui::DisplayDocument document(path, pixels, float(d.value("refresh").toDouble(0.25)),
                                         inputOf(d.value("input").toString("Eng")));
            RhiDrawing drawnByRhi;
            if (rhi != nullptr) {
                test.check(drawnByRhi.make(rhi, pixels), "QRhi: a target with a stencil for " + path);
                context.makeCurrent(&surface);
            }
            QDateTime now = QDateTime::fromString(d.value("time").toString("2026-11-28T12:00:00"), Qt::ISODate);
            Ui::DisplayDocument::Data data;
            values(d.value("eng").toObject(), data.eng);
            values(d.value("cab").toObject(), data.cab);
            data.sun = d.value("sun").toDouble(45.0);
            const QJsonObject params = d.value("params").toObject();
            for (auto it = params.begin(); it != params.end(); ++it)
                data.params.insert(it.key(), it.value().isString() ? it.value().toString()
                                                                    : QString::number(it.value().toDouble()));
            const QJsonObject car = d.value("car").toObject();
            data.car.index = car.value("index").toInt();
            data.car.number = car.value("number").toString();
            data.car.kind = car.value("kind").toString("engine");
            data.car.name = car.value("name").toString();
            const QJsonObject train = d.value("train").toObject();
            data.train.id = train.value("id").toString();
            data.train.state = train.value("state").toString();
            data.train.at = train.value("at").toString();
            data.train.next = train.value("next").toString();
            data.train.previous = train.value("previous").toString();
            data.train.fields[TrainFields::Number] = train.value("number").toString();
            data.train.fields[TrainFields::Name] = train.value("name").toString();
            data.train.fields[TrainFields::Category] = train.value("category").toString();
            data.train.fields[TrainFields::Origin] = train.value("origin").toString();
            data.train.fields[TrainFields::Destination] = train.value("destination").toString();
            data.train.departs = train.value("departs").toString();
            data.train.arrives = train.value("arrives").toString();
            data.train.delay = train.value("delay").toString();
            data.train.platform = train.value("platform").toString();
            // Its cars: a count (engines, numbered from 1), their numbers, or
            // each one's number, name and kind, its length and doors
            // (`position`, `width`, `side`, as RouteDisplays gives them), its
            // top speed (`maxSpeed`, m/s), whether it stands turned round
            // (`flipped`).
            data.train.reversed = train.value("reversed").toBool();
            if (train.value("cars").isArray()) {
                const QJsonArray cars = train.value("cars").toArray();
                for (int i = 0; i < cars.size(); ++i) {
                    const QJsonObject c = cars[i].toObject();
                    if (cars[i].isObject()) {
                        data.train.cars.push_back({i, c.value("number").toString(), c.value("tags").toString(),
                                                   c.value("kind").toString("engine"), c.value("name").toString()});
                        data.train.cars.back().length = float(c.value("length").toDouble());
                        data.train.cars.back().maxSpeed = float(c.value("maxSpeed").toDouble());
                        data.train.cars.back().flipped = c.value("flipped").toBool();
                        for (const QJsonValue &doorValue : c.value("doors").toArray()) {
                            const QJsonObject door = doorValue.toObject();
                            data.train.cars.back().doors.push_back({float(door.value("position").toDouble()),
                                                                    float(door.value("width").toDouble()),
                                                                    door.value("side").toString()});
                        }
                    } else
                        data.train.cars.push_back({i, cars[i].toString(), QString(), "engine", QString()});
                }
            } else {
                for (int i = 0; i < train.value("cars").toInt(); ++i)
                    data.train.cars.push_back({i, QString::number(i + 1), QString(), "engine", QString()});
            }
            // The display's car's length, doors and top speed: its own where
            // given (`maxSpeed`, m/s), else its train's car's (an Eng display's
            // car is its train's, RouteDisplays).
            if (data.car.index >= 0 && data.car.index < data.train.cars.size()) {
                const Ui::DisplayDocument::Car &own = data.train.cars[data.car.index];
                data.car.length = own.length;
                data.car.doors = own.doors;
                data.car.maxSpeed = own.maxSpeed;
                data.car.flipped = own.flipped;
            }
            if (car.contains("maxSpeed"))
                data.car.maxSpeed = float(car.value("maxSpeed").toDouble());
            // Its stops: station, platform, arrives, departs, passed.
            for (const QJsonValue &stopValue : train.value("stops").toArray()) {
                const QJsonObject stop = stopValue.toObject();
                data.train.stops.push_back({stop.value("station").toString(), stop.value("platform").toString(),
                                            stop.value("arrives").toString(), stop.value("departs").toString(),
                                            stop.value("passed").toBool()});
            }
            // Its driver's timetable (task explore 09): `book` with `metric`,
            // `at` (the train's front, m from its start) and `rows`: each
            // with `kind` (start, station, stop, marker, speed, train),
            // `name`, `distance` (m from the start), `km`, `posts` (the km
            // from mileposts), `speed` (km/h, mph where not metric) and
            // `speed_changes`, `stop` (its stop's place from 0; -1 none),
            // `arrival`, `departure`, `passing` ("HH:MM:SS"), `estimated`;
            // a train row's `locos` (names), `mass` (t), `length` (m),
            // `top_speed`. The stops get their km and line speed from it.
            const QJsonObject bookJson = train.value("book").toObject();
            if (!bookJson.isEmpty()) {
                auto book = std::make_shared<Sim::RouteBook>();
                book->train = 0;
                book->metricRoute = bookJson.value("metric").toBool(true);
                const double unit = book->metricRoute ? 1.0 / 3.6 : 1609.344 / 3600.0;
                const auto seconds = [](const QJsonValue &v) {
                    const QStringList p = v.toString().split(':');
                    return p.size() >= 2 ? p[0].toInt() * 3600 + p[1].toInt() * 60 + (p.size() > 2 ? p[2].toInt() : 0)
                                         : -1;
                };
                static const QStringList kinds = {"start", "station", "stop", "marker", "speed", "train"};
                for (const QJsonValue &rowValue : bookJson.value("rows").toArray()) {
                    const QJsonObject r = rowValue.toObject();
                    Sim::BookRow row;
                    row.kind = Sim::BookRow::Kind(std::max(0, int(kinds.indexOf(r.value("kind").toString("station")))));
                    row.name = r.value("name").toString();
                    row.fromStart = r.value("distance").toDouble();
                    row.km = r.value("km").toDouble();
                    row.kmFromPosts = r.value("posts").toBool(true);
                    row.speed = float(r.value("speed").toDouble() * unit);
                    row.speedChanges = r.value("speed_changes").toBool();
                    row.stop = r.value("stop").toInt(-1);
                    row.arrival = seconds(r.value("arrival"));
                    row.departure = seconds(r.value("departure"));
                    row.passing = seconds(r.value("passing"));
                    row.estimated = r.value("estimated").toBool();
                    for (const QJsonValue &loco : r.value("locos").toArray())
                        row.consist.locos << loco.toString();
                    row.consist.mass = r.value("mass").toDouble() * 1000.0;
                    row.consist.length = r.value("length").toDouble();
                    row.consist.topSpeed = float(r.value("top_speed").toDouble() * unit);
                    if (row.stop >= 0 && row.stop < data.train.stops.size()) {
                        Ui::DisplayDocument::Stop &stop = data.train.stops[row.stop];
                        stop.km = row.km;
                        stop.kmText = QString::number(row.km, 'f', 3);
                        stop.speed = row.speed;
                        stop.speedText = Sim::AheadSpeedText(row.speed, book->metricRoute);
                    }
                    book->rows.push_back(row);
                }
                data.train.book = book;
                data.train.bookAt = bookJson.value("at").toDouble(-1.0);
            }
            const QString stem = QFileInfo(path).completeBaseName();
            bool loaded = true;
            int index = 0;
            for (const QJsonValue &frameValue : d.value("frames").toArray()) {
                const QJsonObject frame = frameValue.toObject();
                Ui::DisplayDocument::Data shown = data;
                values(frame.value("eng").toObject(), shown.eng);
                values(frame.value("cab").toObject(), shown.cab);
                // The train's cars' values (train.cars[i].eng), the first
                // the display's own car's `eng` where not given.
                const QJsonArray carValues = frame.contains("cars") ? frame.value("cars").toArray()
                                                                    : d.value("cars").toArray();
                for (int i = 0; i < shown.train.cars.size(); ++i) {
                    if (i < carValues.size())
                        values(carValues[i].toObject(), shown.train.cars[i].eng);
                    else if (i == 0)
                        shown.train.cars[i].eng = shown.eng;
                }
                shown.device.on = frame.value("on").toBool(true);
                shown.sun = frame.value("sun").toDouble(data.sun);
                if (frame.contains("book_at"))
                    shown.train.bookAt = frame.value("book_at").toDouble();
                if (frame.contains("seconds"))
                    now = now.addMSecs(qint64(frame.value("seconds").toDouble() * 1000.0));
                // Loaded first (its keys and touches need it).
                if (document.texture() == 0 && document.deviceStart() == nullptr)
                    document.draw(renderer, now, shown);
                if (document.failed()) {
                    loaded = false;
                    break;
                }
                const double scale = document.deviceStart() != nullptr ? document.deviceStart()->scale() : 1.0;
                shown.device.onFor = frame.contains("at") ? frame.value("at").toDouble() * scale
                        : frame.value("onFor").toDouble(86400.0);
                document.powered(shown.device.on);
                for (const QJsonValue &key : frame.value("keys").toArray()) {
                    document.key(key.toString(), true);
                    document.key(key.toString(), false);
                }
                for (const QJsonValue &touch : frame.value("touches").toArray()) {
                    const QJsonArray p = touch.toArray();
                    const float x = float(p[0].toDouble()), y = float(p[1].toDouble());
                    document.touch(Ui::DisplayDocument::Touch::Press, x, y);
                    document.touch(Ui::DisplayDocument::Touch::Release, x, y);
                }
                // A frame's `repeat` redraws, the clock `step` seconds on at
                // each (a document's cost: TSRE_DISPLAY_LOG), each timed with
                // OpenGL's finish; none of them saved.
                for (int r = 0; r < frame.value("repeat").toInt(0); ++r) {
                    now = now.addMSecs(qint64(frame.value("step").toDouble(0.05) * 1000.0));
                    QElapsedTimer timer;
                    timer.start();
                    document.draw(renderer, now, shown);
                    const double drawMs = double(timer.nsecsElapsed()) * 1e-6;
                    timer.restart();
                    f->glFinish();
                    const double finishMs = double(timer.nsecsElapsed()) * 1e-6;
                    // QRhi's drawing of the same list, to its frame's end.
                    double rhiMs = 0.0;
                    if (rhi != nullptr) {
                        if (UiDrawList *list = document.drawList())
                            drawnByRhi.draw(*list, &rhiMs);
                        context.makeCurrent(&surface);
                    }
                    qInfo().noquote() << QString("display-render repeat draw %1 finish %2 rhi %3 ms")
                                                 .arg(drawMs, 0, 'f', 3).arg(finishMs, 0, 'f', 3).arg(rhiMs, 0, 'f', 3);
                }
                // Drawn again while its pictures load (TexLib, in the
                // background), and once more: a layout a touch or a key
                // changed settles.
                document.draw(renderer, now, shown);
                for (int tries = 0; tries < 100 && document.waitsForPictures(); ++tries) {
                    QThread::msleep(50);
                    QCoreApplication::processEvents();
                    document.draw(renderer, now, shown);
                }
                document.draw(renderer, now, shown);
                if (document.waitsForPictures())
                    qWarning().noquote() << "[tests:display-render] pictures still not loaded after 5 s:" << path;
                const QString name = frame.value("name").toString(QString::number(index));
                const QString png = QDir(out).filePath(stem + "-" + name + ".png");
                const bool saved = document.texture() != 0
                        && readTexture(f, document.texture(), pixels.width(), pixels.height()).save(png);
                if (rhi != nullptr) {
                    // The same document drawn by QRhi: <document>-<frame>-rhi.png.
                    UiDrawList *list = document.drawList();
                    const QImage picture = list != nullptr ? drawnByRhi.draw(*list) : QImage();
                    context.makeCurrent(&surface);
                    const QString rhiPng = QDir(out).filePath(stem + "-" + name + "-rhi.png");
                    test.check(!picture.isNull() && picture.save(rhiPng), QString("%1 %2: %3 (QRhi)").arg(stem, name, rhiPng));
                }
                test.check(saved, QString("%1 %2: %3 (on %4, %5 s on, timescale %6)").arg(stem, name, png)
                                          .arg(shown.device.on).arg(shown.device.onFor).arg(scale));
                ++index;
            }
            test.check(loaded, "the document loads: " + path);
            document.release(renderer);
        }
    }
    context.doneCurrent();
    Ui::Runtime::stop();
    return test.finish();
}

}
