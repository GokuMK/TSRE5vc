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
#include <tsre/ui/UiDeviceStart.h>
#include <tsre/ui/UiDisplayDocument.h>
#include <tsre/ui/UiRuntime.h>
#include <tsre/Game.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QThread>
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
