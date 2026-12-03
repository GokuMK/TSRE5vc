#include "RmlUiTestSuite.h"
#include "TokenTestSupport.h"
#include <QDir>
#include <QElapsedTimer>
#include <QRegularExpression>
#include <QFile>
#include <QTemporaryDir>
#include <RmlUi/Core.h>
#include <RmlUi/Debugger.h>
#include <cmath>
#include <map>
#include <tsre/Game.h>
#include <tsre/script/LuaApi.h>
#include <tsre/script/ScriptState.h>
#include <tsre/ui/RmlQtFonts.h>
#include <tsre/ui/UiRuntime.h>
#include <tsre/ui/UiRenderInterface.h>
#include <tsre/ui/UiScreen.h>
#include <tsre/ui/UiLocoControls.h>
#include <tsre/ui/UiHud.h>
#include <tsre/units/Units.h>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <tsre/texture/AceDocument.h>
#include <tsre/texture/TexLib.h>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QRawFont>
#include <QThread>

namespace {

// What RmlUi asks a renderer to do, kept.
class Recorder : public Rml::RenderInterface {
public:
    struct Geometry {
        std::vector<Rml::Vertex> vertices;
        std::vector<int> indices;
    };
    struct Draw {
        Rml::CompiledGeometryHandle geometry;
        Rml::Vector2f translation;
        Rml::TextureHandle texture;
    };
    struct Texture {
        Rml::Vector2i size;
        std::vector<Rml::byte> data;
    };
    std::map<Rml::CompiledGeometryHandle, Geometry> geometries;
    std::map<Rml::TextureHandle, Texture> textures;
    std::vector<Draw> draws;
    uintptr_t next = 1;

    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                                Rml::Span<const int> indices) override {
        Geometry &geometry = geometries[next];
        geometry.vertices.assign(vertices.begin(), vertices.end());
        geometry.indices.assign(indices.begin(), indices.end());
        return next++;
    }
    void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
                        Rml::TextureHandle texture) override {
        draws.push_back({geometry, translation, texture});
    }
    void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override { geometries.erase(geometry); }
    Rml::TextureHandle LoadTexture(Rml::Vector2i &size, const Rml::String &) override {
        size = {4, 4};
        textures[next].size = size;
        return next++;
    }
    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> data, Rml::Vector2i size) override {
        Texture &texture = textures[next];
        texture.size = size;
        texture.data.assign(data.begin(), data.end());
        return next++;
    }
    void ReleaseTexture(Rml::TextureHandle texture) override { textures.erase(texture); }
    void EnableScissorRegion(bool) override {}
    void SetScissorRegion(Rml::Rectanglei) override {}
};

const char *Document = R"rml(<rml>
<head>
<style>
body { font-family: "Noto Sans"; font-size: 20px; color: #ffffff; }
div, p { display: block; }
.w { display: inline-block; }
.mono { font-family: "Noto Sans Mono"; }
#box { width: 200px; height: 50px; background-color: #ff0000; }
#button, #spin { width: 100px; height: 40px; }
</style>
<script>
function clicked(event)
  event.current_element.inner_rml = "clicked " .. tostring(io) .. " " .. tostring(os.date ~= nil)
end
</script>
</head>
<body>
<div id="box"></div>
<span id="wide" class="w">WWWW</span>
<span id="narrow" class="w">iiii</span>
<span id="small" class="w" style="font-size: 10px;">WWWW</span>
<span id="polish" class="w">ąęłńóśźż</span>
<span id="latin" class="w">aelnoszz</span>
<span id="missing" class="w">&#x4E00;&#x4E00;&#x4E00;&#x4E00;&#x4E00;&#x4E00;&#x4E00;&#x4E00;</span>
<span id="monoWide" class="w mono">WWWW</span>
<span id="monoNarrow" class="w mono">iiii</span>
<span id="monoPolish" class="w mono">ąęłńóśźż</span>
<span id="monoTime" class="w mono" style="font-size: 53px;">13:48</span>
<span id="kerned" class="w" style="font-size: 40px;">AVAVAVAV</span>
<span id="unkerned" class="w" style="font-size: 40px; font-kerning: none;">AVAVAVAV</span>
<span id="libKerned" class="w" style="font-family: 'Liberation Sans'; font-size: 40px;">AVAVAVAV</span>
<span id="libUnkerned" class="w" style="font-family: 'Liberation Sans'; font-size: 40px; font-kerning: none;">AVAVAVAV</span>
<span id="legacyKerned" class="w" style="font-family: 'Legacy Kern Test'; font-size: 40px;">AVAVAVAV</span>
<span id="upright" class="w">Opóźnienie</span>
<span id="italic" class="w" style="font-style: italic;">Opóźnienie</span>
<span id="monoItalic" class="w mono" style="font-style: italic;">WWWW</span>
<span id="libItalic" class="w" style="font-family: 'Liberation Sans'; font-style: italic;">Opóźnienie</span>
<span id="libUpright" class="w" style="font-family: 'Liberation Sans';">Opóźnienie</span>
<span id="arrows" class="w" style="font-size: 60px;">&#x2190;&#x2191;&#x2192;&#x2193;</span>
<span id="dejavuArrows" class="w" style="font-family: 'DejaVu Sans'; font-size: 60px;">&#x2190;&#x2191;&#x2192;&#x2193;</span>
<span id="missingBig" class="w" style="font-size: 60px;">&#x4E00;&#x4E00;&#x4E00;&#x4E00;</span>
<span id="bike" class="w" style="font-size: 60px;">&#x1F6B2;</span>
<span id="emojiBike" class="w" style="font-family: 'Noto Emoji'; font-size: 60px;">&#x1F6B2;</span>
<p id="translated">route.editor.about.window.button.browse</p>
<p id="plain">Speed 10</p>
<div id="button" onclick="clicked(event)">press</div>
<div id="spin" onclick="while true do end">spin</div>
<div data-model="sim"><span id="bound">{{speed}}</span></div>
</body>
</rml>
)rml";

float widthOf(Rml::ElementDocument *document, const char *id) {
    Rml::Element *element = document->GetElementById(id);
    return element != nullptr ? element->GetOffsetWidth() : -1.0f;
}

QString innerOf(Rml::ElementDocument *document, const char *id) {
    Rml::Element *element = document->GetElementById(id);
    return element != nullptr ? QString::fromStdString(element->GetInnerRML()) : QString("(none)");
}

// A click in the middle of the element, its handlers under one deadline.
void click(Rml::Context *context, Rml::ElementDocument *document, const char *id, int milliseconds) {
    Rml::Element *element = document->GetElementById(id);
    if (element == nullptr)
        return;
    const Rml::Vector2f at = element->GetAbsoluteOffset(Rml::BoxArea::Border)
                             + Rml::Vector2f(element->GetOffsetWidth(), element->GetOffsetHeight()) * 0.5f;
    Script::State::Deadline deadline(Ui::Runtime::get()->lua(), milliseconds);
    context->ProcessMouseMove(int(at.x), int(at.y), 0);
    context->ProcessMouseButtonDown(0, 0);
    context->ProcessMouseButtonUp(0, 0);
    context->Update();
}

}

int TsreTests::runRmlUiSuite(bool verbose) {
    TokenTest::Suite test{"[tests:rmlui]", verbose};
    const QString folder = QDir::current().filePath(QString("appdata/") + Game::AppDataVersion + "/ui");
    const bool started = Ui::Runtime::start(folder);
    test.check(started, "RmlUi starts with TSRE's UI folder");
    if (!started)
        return test.finish();

    // Liberation Sans with its GPOS table's tag changed (`GPOX`, the same
    // place in the sorted directory): kerned by its legacy 'kern' table only
    // (task scripting 16).
    QByteArray legacyFont;
    bool renamed = false;
    {
        QFile file(folder + "/fonts/LiberationSans-Regular.ttf");
        if (file.open(QIODevice::ReadOnly))
            legacyFont = file.readAll();
        const auto u16 = [&legacyFont](int at) {
            return at + 2 <= legacyFont.size() ? (uchar(legacyFont[at]) << 8) | uchar(legacyFont[at + 1]) : 0;
        };
        for (int i = 0, tables = u16(4); i < tables; ++i)
            if (legacyFont.mid(12 + i * 16, 4) == "GPOS") {
                legacyFont[12 + i * 16 + 3] = 'X';
                renamed = true;
            }
    }
    const bool legacyLoaded = renamed && Rml::LoadFontFace(
            Rml::Span<const Rml::byte>(reinterpret_cast<const Rml::byte *>(legacyFont.constData()),
                                       size_t(legacyFont.size())),
            "Legacy Kern Test", Rml::Style::FontStyle::Normal, Rml::Style::FontWeight::Normal);

    QTemporaryDir temporary;
    const QString documentPath = temporary.filePath("test.rml");
    {
        QFile file(documentPath);
        if (file.open(QIODevice::WriteOnly))
            file.write(Document);
    }
    // Documents read only where TSRE loads them from (task scripting 02's
    // file access): this folder, as a display's own.
    Ui::Runtime::get()->loadsFrom(documentPath);

    Recorder recorder;
    Rml::Context *context = Rml::CreateContext("tests", Rml::Vector2i(400, 300), &recorder);
    Rml::String speed = "72 km/h";
    Rml::DataModelHandle model;
    if (Rml::DataModelConstructor constructor = context->CreateDataModel("sim")) {
        constructor.Bind("speed", &speed);
        model = constructor.GetModelHandle();
    }
    Rml::ElementDocument *document = nullptr;
    {
        Script::State::Deadline deadline(Ui::Runtime::get()->lua());
        document = context->LoadDocument(documentPath.toStdString());
        if (document != nullptr)
            document->Show();
        context->Update();
    }
    test.check(document != nullptr, "a document with style, script, handlers and a data binding loads");
    if (document == nullptr) {
        Rml::RemoveContext("tests");
        Ui::Runtime::stop();
        return test.finish();
    }
    context->Render();

    // Layout and drawing.
    Rml::Element *box = document->GetElementById("box");
    const Rml::Vector2f boxAt = box->GetAbsoluteOffset(Rml::BoxArea::Border);
    bool red = false;
    for (const Recorder::Draw &draw : recorder.draws) {
        const auto found = recorder.geometries.find(draw.geometry);
        if (found == recorder.geometries.end() || found->second.vertices.empty())
            continue;
        float left = 1e9f, top = 1e9f, right = -1e9f, bottom = -1e9f;
        bool allRed = true;
        for (const Rml::Vertex &v : found->second.vertices) {
            left = std::min(left, v.position.x + draw.translation.x);
            right = std::max(right, v.position.x + draw.translation.x);
            top = std::min(top, v.position.y + draw.translation.y);
            bottom = std::max(bottom, v.position.y + draw.translation.y);
            allRed = allRed && v.colour.red == 255 && v.colour.green == 0 && v.colour.alpha == 255;
        }
        if (allRed && std::fabs(left - boxAt.x) < 0.5f && std::fabs(right - left - 200) < 0.5f
                && std::fabs(top - boxAt.y) < 0.5f && std::fabs(bottom - top - 50) < 0.5f)
            red = true;
    }
    test.check(box->GetOffsetWidth() == 200 && box->GetOffsetHeight() == 50 && red,
               "a 200 x 50 box laid out and drawn red where it is");

    // Text through Qt's fonts.
    const float wide = widthOf(document, "wide"), narrow = widthOf(document, "narrow"),
                small = widthOf(document, "small"), polish = widthOf(document, "polish"),
                latin = widthOf(document, "latin"), missing = widthOf(document, "missing");
    if (verbose)
        qInfo().noquote() << "[tests:rmlui] widths: WWWW" << wide << "iiii" << narrow << "WWWW at 10 px" << small
                          << "Polish" << polish << "plain" << latin << "missing" << missing;
    // Whole-pixel advances: up to a pixel a glyph apart.
    test.check(wide > 2 * narrow && narrow > 0 && std::fabs(small * 2 - wide) <= 4,
               "text measured by Noto Sans' glyphs: widths by letter and by size");
    test.check(std::fabs(polish - latin) <= 0.15f * latin && std::fabs(polish - missing) > 2,
               "Polish letters drawn from the font, not as missing boxes");
    // Noto Sans Mono: every glyph 0.6 em, whole pixels (12 at 20 px; 32 at
    // 53 px: five a light board's 160 px module).
    const float monoWide = widthOf(document, "monoWide"), monoNarrow = widthOf(document, "monoNarrow"),
                monoPolish = widthOf(document, "monoPolish"), monoTime = widthOf(document, "monoTime");
    if (verbose)
        qInfo().noquote() << "[tests:rmlui] Noto Sans Mono widths: WWWW" << monoWide << "iiii" << monoNarrow
                          << "Polish" << monoPolish << "13:48 at 53 px" << monoTime;
    test.check(monoWide == 48 && monoNarrow == 48 && monoPolish == 96 && monoTime == 160,
               QString("Noto Sans Mono loaded, its glyphs one width: %1 %2 %3 %4")
                       .arg(monoWide).arg(monoNarrow).arg(monoPolish).arg(monoTime));

    // TSRE's fonts (task scripting 16). Kerning: Noto Sans' pairs from its
    // GPOS table; Liberation Sans has both tables, kerned once, as by its
    // legacy table alone.
    const float kerned = widthOf(document, "kerned"), unkerned = widthOf(document, "unkerned"),
                libKerned = widthOf(document, "libKerned"), libUnkerned = widthOf(document, "libUnkerned"),
                legacyKerned = widthOf(document, "legacyKerned");
    test.check(kerned > 0 && unkerned - kerned >= 7,
               QString("Noto Sans kerned from GPOS: AVAVAVAV at 40 px %1, unkerned %2").arg(kerned).arg(unkerned));
    test.check(legacyLoaded && libKerned > 0 && libUnkerned - libKerned >= 7 && std::fabs(libKerned - legacyKerned) <= 2,
               QString("kerned once, GPOS first: Liberation Sans %1, its legacy table alone %2, unkerned %3")
                       .arg(libKerned).arg(legacyKerned).arg(libUnkerned));
    // Italic: Noto Sans' own; a family without one (Noto Sans Mono,
    // Liberation Sans) gets its upright faces slanted: the same advances.
    const float upright = widthOf(document, "upright"), italic = widthOf(document, "italic"),
                monoItalic = widthOf(document, "monoItalic"), libItalic = widthOf(document, "libItalic"),
                libUpright = widthOf(document, "libUpright");
    test.check(italic > 0 && italic != upright && monoItalic == monoWide && libItalic > 0 && libItalic == libUpright,
               QString("italic text drawn: Noto Sans' italic %1 (upright %2), slanted Noto Sans Mono %3, Liberation "
                       "Sans %4 (upright %5)").arg(italic).arg(upright).arg(monoItalic).arg(libItalic).arg(libUpright));
    // Fallback faces: Noto Sans has no arrows and no pictograms.
    const float arrows = widthOf(document, "arrows"), dejavuArrows = widthOf(document, "dejavuArrows"),
                missingBig = widthOf(document, "missingBig"), bike = widthOf(document, "bike"),
                emojiBike = widthOf(document, "emojiBike");
    test.check(arrows > 0 && arrows == dejavuArrows && arrows != missingBig && bike > 0 && bike == emojiBike,
               QString("characters Noto Sans lacks from the fallback faces: arrows %1 (DejaVu Sans' %2, missing "
                       "boxes %3), a bicycle %4 (Noto Emoji's %5)")
                       .arg(arrows).arg(dejavuArrows).arg(missingBig).arg(bike).arg(emojiBike));
    // Glyphs filled by the nonzero rule: DINish Bold's Ŧ is a T and a bar
    // overlapping, holed where they cross when filled even-odd (as are Å in
    // Noto Sans and Liberation, Noto Emoji's pictograms). Slanted: leaning
    // right, wider.
    {
        const QRawFont noto(folder + "/fonts/NotoSans-Regular.ttf", 48, QFont::PreferNoHinting);
        const QRawFont dinish(folder + "/fonts/DINish-Bold.ttf", 48, QFont::PreferNoHinting);
        const quint32 barredT = dinish.glyphIndexesForString(QString(QChar(0x0166))).value(0);
        const quint32 ell = noto.glyphIndexesForString("l").value(0);
        const auto coverage = [](const QImage &image) {
            qint64 sum = 0;
            for (int y = 0; y < image.height(); ++y)
                for (int x = 0; x < image.width(); ++x)
                    sum += qAlpha(image.pixel(x, y));
            return sum;
        };
        QPoint at, slantedAt;
        const QImage drawn = Rml::QtFonts::glyphImage(dinish, barredT, false, at);
        QPainterPath path = dinish.pathForGlyph(barredT);
        path.setFillRule(Qt::OddEvenFill);
        QImage evenOdd(drawn.size(), QImage::Format_ARGB32_Premultiplied);
        evenOdd.fill(Qt::transparent);
        {
            QPainter painter(&evenOdd);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.translate(-at.x(), -at.y());
            painter.fillPath(path, Qt::white);
        }
        const QImage plainEll = Rml::QtFonts::glyphImage(noto, ell, false, at);
        const QImage slantedEll = Rml::QtFonts::glyphImage(noto, ell, true, slantedAt);
        test.check(!drawn.isNull() && coverage(drawn) > coverage(evenOdd) * 105 / 100
                           && slantedEll.width() > plainEll.width() + 5,
                   QString("glyphs filled by the nonzero rule (DINish Bold's Ŧ %1, even-odd %2); slanted ones "
                           "lean (l %3 px wide, slanted %4)")
                           .arg(coverage(drawn)).arg(coverage(evenOdd)).arg(plainEll.width()).arg(slantedEll.width()));
        // A damaged GPOS table: no kerning, no crash.
        Rml::QtFonts::GposKerning damaged;
        const QByteArray gpos = noto.fontTable("GPOS");
        bool safe = !damaged.load(QByteArray(12, '\xff'));
        for (int cut : {10, 64, 1000, int(gpos.size() / 2)})
            if (damaged.load(gpos.left(cut)))
                safe = safe && damaged.value(36, 57) == damaged.value(36, 57);
        // A file that is no font: refused as it opens.
        const QByteArray notFont("not a font, only text");
        safe = safe && !Rml::LoadFontFace(Rml::Span<const Rml::byte>(reinterpret_cast<const Rml::byte *>(
                                                                    notFont.constData()), size_t(notFont.size())),
                                          "Not A Font", Rml::Style::FontStyle::Normal, Rml::Style::FontWeight::Normal);
        Rml::QtFonts::GposKerning whole;
        const quint32 a = noto.glyphIndexesForString("A").value(0), v = noto.glyphIndexesForString("V").value(0);
        test.check(safe && whole.load(gpos) && whole.value(quint16(a), quint16(v)) < 0,
                   "a GPOS table read safely when cut short, a file that is no font refused; Noto Sans' A V "
                   "kerned closer");
    }
    int atlasCoverage = 0;
    bool textDrawn = false;
    for (const auto &texture : recorder.textures)
        for (Rml::byte b : texture.second.data)
            atlasCoverage = std::max(atlasCoverage, int(b));
    for (const Recorder::Draw &draw : recorder.draws)
        textDrawn = textDrawn || draw.texture != 0;
    test.check(atlasCoverage > 200 && textDrawn, "glyphs filled into a texture and drawn from it");

    // TSRE's translations.
    const QString close = qtTrId("route.editor.about.window.button.browse");
    test.check(innerOf(document, "translated") == close && close != "route.editor.about.window.button.browse"
                   && innerOf(document, "plain") == "Speed 10",
               QString("a translation id shows its translation (%1), other text as written").arg(close));

    // Lua handlers in the UI's state.
    click(context, document, "button", 100);
    test.check(innerOf(document, "button") == "clicked nil true",
               "a click runs the document's Lua handler, sandboxed (no io, the UI's os)");
    QElapsedTimer timer;
    timer.start();
    click(context, document, "spin", 50);
    const qint64 spun = timer.elapsed();
    document->GetElementById("button")->SetInnerRML("press");
    click(context, document, "button", 100);
    test.check(spun < 1000 && innerOf(document, "button") == "clicked nil true",
               QString("an endless handler stopped by its deadline (%1 ms); handlers run on").arg(spun));

    // Data binding.
    const bool first = innerOf(document, "bound") == "72 km/h";
    speed = "80 km/h";
    model.DirtyVariable("speed");
    context->Update();
    test.check(first && innerOf(document, "bound") == "80 km/h", "a data binding follows its value");

    // Compiled Lua never reaches Lua.
    const QString compiled = temporary.filePath("compiled.luac");
    {
        QFile file(compiled);
        if (file.open(QIODevice::WriteOnly))
            file.write(QByteArray("\x1bLuaU\0\x19\x93", 8));
    }
    Rml::FileHandle handle = Rml::GetFileInterface()->Open(compiled.toStdString());
    test.check(handle == 0, "compiled Lua is not served to documents");
    if (handle != 0)
        Rml::GetFileInterface()->Close(handle);

    // TSRE's HUD document: its labels' ids translated, its data, its Lua.
    {
        Rml::String hudSpeed = "0", hudUnit = "km/h", hudDistance = "0.0 km";
        int hudThrottle = 0, hudBrake = 0;
        Rml::Context *hud = Rml::CreateContext("hud-test", Rml::Vector2i(800, 600), &recorder);
        Rml::DataModelHandle hudModel;
        if (Rml::DataModelConstructor constructor = hud->CreateDataModel("train")) {
            constructor.Bind("speed", &hudSpeed);
            constructor.Bind("speedUnit", &hudUnit);
            constructor.Bind("distance", &hudDistance);
            constructor.Bind("throttle", &hudThrottle);
            constructor.Bind("brake", &hudBrake);
            hudModel = constructor.GetModelHandle();
        }
        Rml::ElementDocument *hudDocument = nullptr;
        {
            Script::State::Deadline deadline(Ui::Runtime::get()->lua());
            hudDocument = hud->LoadDocument((folder + "/hud.rml").toStdString());
            if (hudDocument != nullptr)
                hudDocument->Show();
            hud->Update();
        }
        auto send = [&](double speed, double time) {
            Script::State::Deadline deadline(Ui::Runtime::get()->lua());
            Rml::Dictionary parameters;
            parameters["speed"] = speed;
            parameters["distance"] = 0.0;
            parameters["throttle"] = 0.5;
            parameters["brake"] = 0.0;
            parameters["time"] = time;
            hudDocument->DispatchEvent("trainupdate", parameters);
            hud->Update();
        };
        bool rising = false, falling = false;
        QString label;
        if (hudDocument != nullptr) {
            label = QString::fromStdString(hudDocument->QuerySelector(".label")->GetInnerRML());
            send(10.0, 0.0);
            send(12.0, 1.0);
            Rml::Element *value = hudDocument->GetElementById("speedValue");
            rising = value->IsClassSet("rising") && !value->IsClassSet("falling");
            send(9.0, 2.0);
            falling = value->IsClassSet("falling") && !value->IsClassSet("rising");
        }
        test.check(hudDocument != nullptr && label == qtTrId("ui.hud.speed") && label != "ui.hud.speed",
                   QString("the HUD document loads, its labels translated (%1)").arg(label));
        test.check(rising && falling, "the HUD's Lua colours the speed by its trend from trainupdate");

        // Its CPU time a frame, every value changing every frame (the worst
        // case: its texts laid out again each frame).
        if (hudDocument != nullptr) {
            const int frames = 300;
            qint64 eventNs = 0, updateNs = 0, renderNs = 0;
            QElapsedTimer timer;
            for (int i = 0; i < frames; ++i) {
                hudSpeed = std::to_string(40 + i % 60);
                hudDistance = std::to_string(i) + ".5 km";
                hudThrottle = i % 100;
                hudBrake = (i * 7) % 100;
                for (const char *name : {"speed", "distance", "throttle", "brake"})
                    hudModel.DirtyVariable(name);
                timer.start();
                {
                    Script::State::Deadline deadline(Ui::Runtime::get()->lua());
                    Rml::Dictionary parameters;
                    parameters["speed"] = 10.0 + i % 7;
                    parameters["time"] = 10.0 + i * 0.3;
                    hudDocument->DispatchEvent("trainupdate", parameters);
                }
                eventNs += timer.nsecsElapsed();
                timer.start();
                {
                    Script::State::Deadline deadline(Ui::Runtime::get()->lua());
                    hud->Update();
                }
                updateNs += timer.nsecsElapsed();
                timer.start();
                recorder.draws.clear();
                hud->Render();
                renderNs += timer.nsecsElapsed();
            }
            const double event = eventNs / 1e3 / frames, update = updateNs / 1e3 / frames,
                         render = renderNs / 1e3 / frames;
            qInfo().noquote() << QString("[tests:rmlui] HUD CPU a frame, every value changing: event and Lua %1 us, "
                                         "update %2 us, render %3 us, all %4 us; %5 draws")
                                     .arg(event, 0, 'f', 1).arg(update, 0, 'f', 1).arg(render, 0, 'f', 1)
                                     .arg(event + update + render, 0, 'f', 1).arg(recorder.draws.size());
            test.check(event + update + render < 5000, "the HUD costs under 5 ms of CPU a frame");
        }
        Rml::RemoveContext("hud-test");

        // Every translation id TSRE's documents use is in the catalogues.
        QStringList missing;
        const QRegularExpression textId(">\\s*([a-z0-9]+(?:\\.[a-z0-9]+)+)\\s*<");
        for (const QString &name : QDir(folder).entryList({"*.rml"}, QDir::Files)) {
            QFile file(QDir(folder).filePath(name));
            if (!file.open(QIODevice::ReadOnly))
                continue;
            const QString text = QString::fromUtf8(file.readAll());
            for (auto match = textId.globalMatch(text); match.hasNext();) {
                const QString id = match.next().captured(1);
                if (qtTrId(id.toUtf8().constData()) == id)
                    missing << name + ": " + id;
            }
        }
        test.check(missing.isEmpty(), "translation ids of TSRE's documents in the catalogues" +
                                          (missing.isEmpty() ? QString() : " (missing: " + missing.join(", ") + ")"));
    }

    // Images through TexLib: ACE (plain and compressed) and PNG, their size
    // read from the header, their pixels loaded on TexLib's thread.
    {
        const int width = 48, height = 32;
        std::vector<unsigned char> pixels(size_t(width) * height * 4);
        for (size_t i = 0; i < pixels.size(); i += 4) {
            pixels[i] = 200;
            pixels[i + 1] = 40;
            pixels[i + 2] = 40;
            pixels[i + 3] = (i / 4) % 2 ? 255 : 128;
        }
        AceWriteOptions options;
        options.encoding = AceEncoding::Rgba;
        AceDocument ace;
        QString error;
        const bool written = AceDocument::fromPixels(pixels.data(), qsizetype(pixels.size()), width, height, 4,
                                                     options, ace, error)
                && ace.write(temporary.filePath("plain.ace"), false, error)
                && ace.write(temporary.filePath("packed.ace"), true, error);
        QImage png(20, 10, QImage::Format_RGBA8888);
        png.fill(Qt::blue);
        png.save(temporary.filePath("image.png"));
        test.check(written && TexLib::imageSize(temporary.filePath("plain.ace")) == QSize(width, height)
                       && TexLib::imageSize(temporary.filePath("packed.ace")) == QSize(width, height)
                       && TexLib::imageSize(temporary.filePath("image.png")) == QSize(20, 10),
                   "image sizes read from their headers: ACE plain and compressed, PNG");

        const QString imagesPath = temporary.filePath("images.rml");
        {
            QFile file(imagesPath);
            if (file.open(QIODevice::WriteOnly))
                file.write(QString(R"(<rml><head></head><body><img id="ace" src="packed.ace"/><img id="png" src="image.png"/>)"
                                   R"(<img id="absolute" src="%1"/></body></rml>)")
                               .arg(temporary.filePath("plain.ace")).toUtf8());
        }
        Ui::RenderInterface drawing;
        Rml::Context *images = Rml::CreateContext("images-test", Rml::Vector2i(200, 100), &drawing);
        Rml::ElementDocument *imagesDocument = images->LoadDocument(imagesPath.toStdString());
        bool laidOut = false;
        size_t imageDraws = 0;
        std::vector<int> loading;
        if (imagesDocument != nullptr) {
            imagesDocument->Show();
            images->Update();
            drawing.beginFrame(200, 100);
            images->Render();
            laidOut = imagesDocument->GetElementById("ace")->GetOffsetWidth() == width
                      && imagesDocument->GetElementById("ace")->GetOffsetHeight() == height
                      && imagesDocument->GetElementById("png")->GetOffsetWidth() == 20
                      && imagesDocument->GetElementById("absolute")->GetOffsetWidth() == width;
            const UiDrawList &list = drawing.list();
            for (const UiDrawList::Draw &draw : list.draws)
                if (list.libraryTextures.count(draw.texture) != 0)
                    ++imageDraws;
            for (const auto &entry : list.libraryTextures)
                loading.push_back(entry.second);
        }
        test.check(laidOut && imageDraws == 3 && loading.size() == 3,
                   "a document's images (relative and absolute paths) laid out at their size at once and drawn "
                   "from TexLib's textures");
        // TexLib loads them on a thread of its own.
        QElapsedTimer waited;
        waited.start();
        bool loaded = false;
        while (!loaded && waited.elapsed() < 5000) {
            loaded = !loading.empty();
            for (int id : loading) {
                const auto found = TexLib::mtex.find(id);
                loaded = loaded && found != TexLib::mtex.end() && found->second->loaded;
            }
            if (!loaded)
                QThread::msleep(5);
        }
        test.check(loaded, QString("TexLib loads the images on its own thread (%1 ms)").arg(waited.elapsed()));
        // Its render interface goes with this block: RmlUi lets go of it
        // first.
        Rml::RemoveContext("images-test");
        Rml::ReleaseRenderManagers();
    }

    // Input: the router between the UI and the view.
    {
        const QString base = folder + "/base.rcss";
        const QString inputPath = temporary.filePath("input.rml");
        const QString menuPath = temporary.filePath("menu.rml");
        auto write = [](const QString &path, const QString &text) {
            QFile file(path);
            if (file.open(QIODevice::WriteOnly))
                file.write(text.toUtf8());
        };
        write(inputPath, QString(R"rml(<rml><head><link type="text/rcss" href="%1"/><style>
#panel { position: absolute; left: 100px; top: 100px; width: 200px; height: 100px; background-color: #333333; }
#bar { position: absolute; left: 0; top: 0; width: 100%; height: 20px; }
#go { position: absolute; left: 20px; top: 50px; width: 80px; height: 30px; }
#scroll { position: absolute; left: 400px; top: 100px; width: 100px; height: 60px; overflow: auto; pointer-events: auto; }
#field { position: absolute; left: 400px; top: 300px; width: 150px; height: 24px; }
</style><script>function pressed(element) element.inner_rml = "pressed" end</script></head><body>
<div id="panel"><handle id="bar" move_target="#parent"></handle><button id="go" onclick="pressed(element)">go</button></div>
<div id="scroll"><div style="height: 400px;">tall</div></div>
<input id="field" type="text"/>
</body></rml>)rml").arg(base));
        write(menuPath, QString(R"rml(<rml><head><link type="text/rcss" href="%1"/><style>
button { display: block; width: 100px; height: 30px; }
</style><script>function chose(element) element.inner_rml = "chosen" end</script></head><body>
<button id="first" onclick="chose(element)">first</button><button id="second" onclick="chose(element)">second</button>
</body></rml>)rml").arg(base));

        Ui::Screen screen;
        int taken = 0;
        screen.setKeysTaken([&] { ++taken; });
        const bool ready = screen.ready(800, 600, 1.0f, 1.0f);
        Rml::ElementDocument *page = ready ? screen.context()->LoadDocument(inputPath.toStdString()) : nullptr;
        Rml::ElementDocument *menu = ready ? screen.context()->LoadDocument(menuPath.toStdString()) : nullptr;
        test.check(ready && page != nullptr && menu != nullptr, "a screen over a view with a page and a menu");
        if (page != nullptr && menu != nullptr) {
            page->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
            screen.update();
            auto mouse = [&](QEvent::Type type, int x, int y, Qt::MouseButton button = Qt::LeftButton) {
                const Qt::MouseButtons held = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::MouseButtons(button);
                QMouseEvent event(type, QPointF(x, y), QPointF(x, y), type == QEvent::MouseMove ? Qt::NoButton : button,
                                  held, Qt::NoModifier);
                const bool took = type == QEvent::MouseButtonPress ? screen.mousePress(&event)
                                  : type == QEvent::MouseButtonRelease ? screen.mouseRelease(&event)
                                                                       : screen.mouseMove(&event);
                screen.update();
                return took;
            };
            auto key = [&](int code, const QString &text = QString(), Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
                QKeyEvent press(QEvent::KeyPress, code, modifiers, text);
                QKeyEvent release(QEvent::KeyRelease, code, modifiers, text);
                const bool took = screen.keyPress(&press);
                screen.keyRelease(&release);
                screen.update();
                return took;
            };
            auto wheel = [&](int x, int y) {
                QWheelEvent event(QPointF(x, y), QPointF(x, y), QPoint(), QPoint(0, -240), Qt::NoButton, Qt::NoModifier,
                                  Qt::NoScrollPhase, false);
                const bool took = screen.wheel(&event);
                screen.update();
                return took;
            };
            Rml::Element *panel = page->GetElementById("panel");

            // The mouse: the view's where nothing takes it.
            const bool viewPress = !mouse(QEvent::MouseButtonPress, 50, 50);
            const bool viewDragOver = !mouse(QEvent::MouseMove, 150, 110) && !mouse(QEvent::MouseMove, 160, 160);
            const bool viewRelease = !mouse(QEvent::MouseButtonRelease, 160, 160);
            test.check(viewPress && viewDragOver && viewRelease,
                       "a press where the document has nothing is the view's, its drag too, over a widget");
            // A widget dragged by its bar.
            const bool barPress = mouse(QEvent::MouseButtonPress, 150, 110);
            const bool barDrag = mouse(QEvent::MouseMove, 200, 140) && mouse(QEvent::MouseMove, 250, 160);
            const bool barRelease = mouse(QEvent::MouseButtonRelease, 250, 160);
            test.check(barPress && barDrag && barRelease && std::fabs(panel->GetAbsoluteOffset().x - 200) < 0.5f
                           && std::fabs(panel->GetAbsoluteOffset().y - 150) < 0.5f,
                       QString("a widget dragged by its handle, the drag the UI's (moved to %1, %2)")
                           .arg(panel->GetAbsoluteOffset().x).arg(panel->GetAbsoluteOffset().y));
            // A button clicked; the keys stay the view's.
            mouse(QEvent::MouseMove, 250, 215);
            const bool buttonPress = mouse(QEvent::MouseButtonPress, 250, 215);
            mouse(QEvent::MouseButtonRelease, 250, 215);
            test.check(buttonPress && innerOf(page, "go") == "pressed" && screen.keys() == Ui::Screen::Keys::View
                           && !key(Qt::Key_W) && taken == 0,
                       "a widget's button clicked, the keys still the view's");
            // The wheel: the UI's over what it scrolls.
            Rml::Element *scroll = page->GetElementById("scroll");
            const bool scrolled = wheel(450, 130) && scroll->GetScrollTop() > 0;
            test.check(scrolled && !wheel(50, 50), "the wheel scrolls a document's part, elsewhere it is the view's");

            // A text field: typing until Esc.
            mouse(QEvent::MouseButtonPress, 450, 310);
            mouse(QEvent::MouseButtonRelease, 450, 310);
            const bool typing = screen.keys() == Ui::Screen::Keys::Text && taken == 1;
            key(Qt::Key_A, "a");
            key(Qt::Key_B, "b");
            const QString typed = QString::fromStdString(page->GetElementById("field")->GetAttribute<Rml::String>("value", ""));
            key(Qt::Key_Escape);
            test.check(typing && typed == "ab" && screen.keys() == Ui::Screen::Keys::View,
                       QString("a text field clicked takes the keys for typing (\"%1\"), Esc gives them back").arg(typed));

            // A menu: every key the UI's, navigated by keys and actions.
            screen.showMenu(menu);
            const bool menuKeys = screen.keys() == Ui::Screen::Keys::Menu && taken == 2 && key(Qt::Key_W);
            const bool modalMouse = mouse(QEvent::MouseButtonPress, 700, 500);
            mouse(QEvent::MouseButtonRelease, 700, 500);
            Rml::Element *focus = screen.context()->GetFocusElement();
            const bool firstFocused = focus != nullptr && focus->GetId() == "first";
            key(Qt::Key_Down);
            focus = screen.context()->GetFocusElement();
            const bool secondFocused = focus != nullptr && focus->GetId() == "second";
            key(Qt::Key_Return);
            const bool chosen = innerOf(menu, "second") == "chosen";
            screen.action(Ui::Screen::Action::Up);
            screen.action(Ui::Screen::Action::Accept);
            const bool actions = innerOf(menu, "first") == "chosen";
            test.check(menuKeys && modalMouse, "a menu shown has every key and the mouse, the camera let go");
            test.check(firstFocused && secondFocused && chosen && actions,
                       "a menu navigated by keys (Down, Enter) and by actions (Up, Accept), as a gamepad will");
            key(Qt::Key_Escape);
            test.check(!menu->IsVisible() && screen.keys() == Ui::Screen::Keys::View, "Esc closes the menu: the keys the view's");

            // Esc with the view's keys: the game menu, when there is one.
            const bool viewEscape = !key(Qt::Key_Escape);
            bool asked = false;
            screen.setMenuHandler([&] {
                asked = true;
                screen.showMenu(menu);
                return true;
            });
            const bool gameMenu = key(Qt::Key_Escape) && asked && screen.keys() == Ui::Screen::Keys::Menu;
            key(Qt::Key_Escape);
            test.check(viewEscape && gameMenu && screen.keys() == Ui::Screen::Keys::View,
                       "Esc with the view's keys: the view's, or the game menu once there is one");

            // The view resized: a virtual pixel its height over 1080, and the
            // widget moved by its handle (to 200, 150 in 800 x 600: a third of
            // the room across, three tenths down) at the same parts of the
            // room, inside the view.
            const float before = screen.context()->GetDensityIndependentPixelRatio();
            screen.ready(500, 400, 1.0f, 1.0f);
            screen.update();
            const Rml::Vector2f smaller = panel->GetAbsoluteOffset();
            const float after = screen.context()->GetDensityIndependentPixelRatio();
            screen.ready(1200, 900, 1.0f, 2.0f);
            screen.update();
            const Rml::Vector2f larger = panel->GetAbsoluteOffset();
            qInfo().noquote() << "[tests:rmlui] resized: dp" << before << after
                              << screen.context()->GetDensityIndependentPixelRatio() << "panel at" << smaller.x
                              << smaller.y << "then" << larger.x << larger.y;
            test.check(std::fabs(before - 600.0f / 1080.0f) < 1e-4f && std::fabs(after - 400.0f / 1080.0f) < 1e-4f
                           && std::fabs(screen.context()->GetDensityIndependentPixelRatio() - 2.0f * 900.0f / 1080.0f) < 1e-4f,
                       "a virtual pixel: the view's height over 1080, times the scale");
            test.check(std::fabs(smaller.x - 100) < 1.0f && std::fabs(smaller.y - 90) < 1.0f
                           && std::fabs(larger.x - 333) < 1.0f && std::fabs(larger.y - 240) < 1.0f,
                       "a moved widget keeps its place in the view resized, inside it");
        }
    }

    // The debugger, for documents' authors.
    const size_t before = recorder.draws.size();
    recorder.draws.clear();
    context->Render();
    const size_t plain = recorder.draws.size();
    const bool debugger = Rml::Debugger::Initialise(context);
    Rml::Debugger::SetVisible(true);
    context->Update();
    recorder.draws.clear();
    context->Render();
    test.check(before > 0 && debugger && recorder.draws.size() > plain, "the debugger shows over the documents");

    // The driven loco's controls (task driving 02): its buttons send the
    // cab's commands (held ones pressed and released), Leave gives the train
    // back; its readouts in the user's units, its bars, every value on
    // demand, the messages its models send.
    {
        Ui::Screen screen;
        const bool ready = screen.ready(1280, 1080, 1.0f, 1.0f);
        Ui::LocoControls controls(screen);
        QStringList sent;
        bool left = false;
        controls.setSink({[&](const QString &name, const Sim::MessageValue &value) {
                              sent << Sim::Message{name, value}.toText();
                          },
                          [&] { left = true; }});
        QHash<QString, Sim::MessageValue> values{{"throttle", 0.5}, {"trainBrake", 0.0},
                                                 {"brakePipe", 500000.0}, {"circuitBreaker", QString("closed")},
                                                 {"pantographs", QString("up")},
                                                 {"BATTERY_CHARGE", 44.0}, {"direction", 1.0}};
        const bool shown = ready && controls.update(values, 10.0, 28100.0, {{0, {"CAB_AMBIENT_LIGHT", QString("disable")}}});
        screen.update();
        Rml::ElementDocument *loco = nullptr;
        for (int i = 0; ready && i < screen.context()->GetNumDocuments(); ++i)
            if (screen.context()->GetDocument(i)->GetTitle() == "Loco controls")
                loco = screen.context()->GetDocument(i);
        if (loco != nullptr) {
            for (const char *id : {"pantograph1Down", "throttleUp", "breakerClose", "forward", "leave", "allValues"})
                click(screen.context(), loco, id, 1000);
            controls.update(values, 10.0, 28100.0, {});
            screen.update();
        }
        const QString pipe = loco ? innerOf(loco, "readout_brakePipe") : QString();
        const QString all = loco ? innerOf(loco, "all") : QString();
        const QString bar = loco && loco->GetElementById("throttleBar")
                ? QString::fromStdString(loco->GetElementById("throttleBar")->GetProperty("width")->ToString())
                : QString();
        test.check(shown && loco != nullptr && controls.visible()
                           // Released once more as the mouse leaves it for the next button.
                           && sent == QStringList{"pantograph1 = down", "throttle = +", "circuitBreaker = close",
                                                  "circuitBreaker = released", "circuitBreaker = released",
                                                  "direction = 1"}
                           && left,
                   "loco controls: its buttons send " + sent.join(", ") + (left ? ", Leave" : ""));
        const QString speedShown = loco ? innerOf(loco, "speedValue") + " " + innerOf(loco, "speedUnit") : QString();
        const QString distanceShown = loco ? innerOf(loco, "distance") : QString();
        test.check(speedShown == Units::format(10.0, Units::Quantity::Speed, 0)
                           && distanceShown == Units::format(28100.0, Units::Quantity::Distance, 1),
                   QString("loco controls: the speed %1 and distance %2, as the simple HUD shows them")
                           .arg(speedShown, distanceShown));
        test.check(pipe == Units::format(500000.0, Units::Quantity::Pressure) && all.contains("BATTERY_CHARGE")
                           && all.contains("44") && bar.startsWith("50")
                           && (loco ? innerOf(loco, "messages") : QString()).contains("CAB_AMBIENT_LIGHT = disable"),
                   QString("loco controls: the brake pipe %1, the throttle's bar %2, every value and the messages "
                           "listed").arg(pipe, bar));
        // MaSzyna's second controller (task maszyna 06): its row's label by
        // what the loco says it is, the field shunting's otherwise.
        QString speedLabel, fieldLabel;
        if (loco != nullptr) {
            QHash<QString, Sim::MessageValue> second = values;
            second.insert("shuntField", 0.0);
            second.insert("secondController", QString("speed"));
            controls.update(second, 10.0, 28100.0, {});
            screen.update();
            speedLabel = innerOf(loco, "shuntFieldLabel");
            second.remove("secondController");
            controls.update(second, 10.0, 28100.0, {});
            screen.update();
            fieldLabel = innerOf(loco, "shuntFieldLabel");
        }
        test.check(speedLabel == qtTrId("ui.loco.speed.control") && speedLabel != "ui.loco.speed.control"
                           && fieldLabel == qtTrId("ui.loco.shunt.field"),
                   QString("loco controls: the second controller's label %1 for speed control, %2 otherwise")
                           .arg(speedLabel, fieldLabel));
        // A diesel's (task driving 03): its engine and relay rows, not the
        // pantographs' and breaker's; its buttons send its commands; its
        // readouts.
        QHash<QString, Sim::MessageValue> diesel{{"throttle", 0.0}, {"engineState", QString("running")},
                                                 {"tractionCutOffRelay", QString("closed")}, {"engineRpm", 600.0},
                                                 {"fuel", 2.5}, {"mainPower", true}};
        sent.clear();
        controls.update(diesel, 0.0, 0.0, {});
        screen.update();
        const auto showing = [&](const char *id) {
            Rml::Element *e = loco ? loco->GetElementById(id) : nullptr;
            return e != nullptr && e->IsVisible();
        };
        const bool rows = showing("engineRow") && showing("relayRow") && !showing("pantographRow")
                && !showing("breakerRow") && showing("readoutRow_engineRpm") && !showing("readoutRow_lineVoltage");
        if (loco != nullptr)
            for (const char *id : {"engineOff", "relayClose", "helpersOn", "allValues"})
                click(screen.context(), loco, id, 1000);
        const QString state = loco ? innerOf(loco, "engineState") : QString();
        test.check(rows && state == "running"
                           && sent == QStringList{"engine = off", "tractionCutOffRelay = close",
                                                  "tractionCutOffRelay = released", "tractionCutOffRelay = released",
                                                  "helperEngines = on"},
                   QString("loco controls, a diesel: its rows%1, the engine %2; its buttons send %3")
                           .arg(rows ? "" : " not as they should be", state, sent.join(", ")));
        // A loco fitted for the train's steam heating (task driving 06): its
        // valve's row and buttons, the heating's readouts in the user's
        // units; a loco without it shows neither.
        const bool heatHidden = !showing("steamHeatRow") && !showing("readoutRow_heatingEnd");
        QHash<QString, Sim::MessageValue> heated{{"throttle", 0.0}, {"steamHeat", 0.6},
                                                 {"steamHeatPressure", 400000.0}, {"heatingEnd", 120000.0},
                                                 {"coldestCompartment", 17.5}, {"airTemperature", -5.0}};
        sent.clear();
        controls.update(heated, 0.0, 0.0, {{1, {"carTooCold", 2.0}}});
        screen.update();
        if (loco != nullptr)
            for (const char *id : {"steamHeatUp", "steamHeatDown"})
                click(screen.context(), loco, id, 1000);
        const QString heatEnd = loco ? innerOf(loco, "readout_heatingEnd") : QString();
        const QString coldest = loco ? innerOf(loco, "readout_coldestCompartment") : QString();
        const QString outside = loco ? innerOf(loco, "readout_airTemperature") : QString();
        const QString heatBar = loco && loco->GetElementById("steamHeatBar")
                ? QString::fromStdString(loco->GetElementById("steamHeatBar")->GetProperty("width")->ToString())
                : QString();
        test.check(heatHidden && showing("steamHeatRow") && heatBar.startsWith("60")
                           && heatEnd == Units::format(120000.0, Units::Quantity::Pressure)
                           && coldest == Units::format(17.5, Units::Quantity::Temperature)
                           && outside == Units::format(-5.0, Units::Quantity::Temperature)
                           && sent == QStringList{"steamHeat = +", "steamHeat = -"}
                           && (loco ? innerOf(loco, "messages") : QString()).contains("carTooCold = 2"),
                   QString("loco controls, the steam heating: the valve's bar %1, at the last car %2, the coldest %3, "
                           "outside %4; its buttons send %5")
                           .arg(heatBar, heatEnd, coldest, outside, sent.join(", ")));
        // The Keys list (task driving 07): the driven train's keys for the
        // parts the loco has, an electric's pantographs and no firing, a
        // steam loco's firing and no pantographs.
        QHash<QString, Sim::MessageValue> electricValues{{"throttle", 0.0}, {"pantographs", QString("up")},
                                                         {"circuitBreaker", QString("closed")}};
        if (loco != nullptr)
            click(screen.context(), loco, "keysShown", 1000);
        controls.update(electricValues, 0.0, 0.0, {});
        screen.update();
        const QString electricKeys = loco ? innerOf(loco, "keys") : QString();
        controls.update({{"throttle", 0.0}, {"cutoff", 0.3}}, 0.0, 0.0, {});
        screen.update();
        const QString steamKeys = loco ? innerOf(loco, "keys") : QString();
        test.check(electricKeys.contains("D / A / Ctrl+A") && electricKeys.contains("P / Shift+P / Ctrl+P / Ctrl+Shift+P")
                           && electricKeys.contains("O / I / Shift+O") && !electricKeys.contains("Shift+R")
                           && steamKeys.contains("R / Shift+R / Ctrl+R") && steamKeys.contains("K / Shift+K / I")
                           && !steamKeys.contains("Shift+P"),
                   "loco controls, the Keys list: an electric's and a steam loco's parts' keys"
                           + (verbose ? "\n" + electricKeys + "\n" + steamKeys : QString()));
        // The cost of a frame's values to the panel (the UI's "event" time)
        // with 60 of them, as many as a steam loco publishes: the whole, and
        // without loco.lua's update (its `locoUpdate` made empty), which
        // leaves what takes the values to the UI's Lua (the tables, the texts
        // in the user's units, the events).
        {
            QHash<QString, Sim::MessageValue> many = values;
            for (const char *name : {"lineVoltage", "mainReservoir", "equalisingReservoir", "brakeCylinder",
                                     "engineBrakeLine", "force", "tractionForce", "dynamicBrakeForce", "ammeter",
                                     "fuel", "oilPressure", "engineTemperature", "enginePower", "availablePower"})
                many.insert(name, 123456.0);
            for (int i = 0; many.size() < 60; ++i)
                many.insert(QString("value%1").arg(i), i % 5 == 0 ? Sim::MessageValue(QString("state%1").arg(i))
                                                                  : Sim::MessageValue(1000.0 + i));
            const auto perFrame = [&](int frames) {
                QElapsedTimer timer;
                timer.start();
                for (int i = 0; i < frames; ++i) {
                    many.insert("throttle", (i % 10) / 10.0);
                    controls.update(many, 10.0 + i % 7, 1000.0 + i, {});
                }
                return timer.nsecsElapsed() / 1000.0 / frames;
            };
            perFrame(20);
            const double whole = perFrame(500);
            lua_State *L = Ui::Runtime::get()->lua().lua();
            lua_getglobal(L, "locoUpdate");
            const int kept = luaL_ref(L, LUA_REGISTRYINDEX);
            luaL_dostring(L, "function locoUpdate() end");
            const double handing = perFrame(500);
            lua_rawgeti(L, LUA_REGISTRYINDEX, kept);
            lua_setglobal(L, "locoUpdate");
            luaL_unref(L, LUA_REGISTRYINDEX, kept);
            test.check(whole > 0.0 && handing > 0.0,
                       QString("loco controls: 60 values a frame %1 µs, of which loco.lua's update %2 µs and "
                               "taking the values to the UI's Lua %3 µs")
                               .arg(whole, 0, 'f', 1).arg(whole - handing, 0, 'f', 1).arg(handing, 0, 'f', 1));
        }
        // Frame after frame the UI's Lua holds no more: RmlUi's Lua plugin
        // kept an entry for every element, event and document it handed a
        // script, so driving with the panel filled the state's 64 MB in
        // minutes (2026-10-31, about 10 MB in these frames before).
        {
            Script::State &lua = Ui::Runtime::get()->lua();
            const auto collected = [&] {
                // A userdata with __gc goes on the second collection.
                lua_gc(lua.lua(), LUA_GCCOLLECT);
                lua_gc(lua.lua(), LUA_GCCOLLECT);
                return lua.memoryUsed();
            };
            const size_t before = collected();
            for (int i = 0; i < 2000; ++i) {
                values.insert("throttle", (i % 100) / 100.0);
                controls.update(values, 10.0 + (i % 300) * 0.1, 28100.0 + i, {});
                screen.update();
            }
            const size_t after = collected();
            test.check(after < before + (size_t(1) << 20),
                       QString("loco controls: 2000 frames leave the UI's Lua at %1 KB (%2 KB before)")
                               .arg(after / 1024).arg(before / 1024));
        }
        // Frames full of the models' messages leave the UI's Lua small with
        // no full collection (task scripting 04): their short-lived userdata
        // with finalizers outran Lua's incremental collector, and a long
        // drive filled the state's 64 MB; the generational one keeps up.
        {
            Script::State &lua = Ui::Runtime::get()->lua();
            lua_gc(lua.lua(), LUA_GCCOLLECT);
            lua_gc(lua.lua(), LUA_GCCOLLECT);
            const std::vector<std::pair<int, Sim::Message>> burst(
                    50, std::pair<int, Sim::Message>{0, Sim::Message{"sound", QString("12")}});
            for (int i = 0; i < 2000; ++i) {
                values.insert("throttle", (i % 100) / 100.0);
                controls.update(values, 10.0 + (i % 300) * 0.1, 28100.0 + i, burst);
                screen.update();
            }
            const size_t held = lua.memoryUsed();
            test.check(held < (size_t(4) << 20),
                       QString("loco controls: 2000 frames of 50 messages leave the UI's Lua at %1 KB, "
                               "no full collection")
                               .arg(held / 1024));
        }
        // TSRE_UI_SOAK_FRAMES (task scripting 04): a long drive's frames,
        // 60 values and the models' messages, the UI's Lua as the
        // collector leaves it and after full collections, every tenth of
        // the way (a build.10 log filled its 64 MB on a long ride).
        if (const int soak = qEnvironmentVariableIntValue("TSRE_UI_SOAK_FRAMES"); soak >= 10) {
            Script::State &lua = Ui::Runtime::get()->lua();
            QHash<QString, Sim::MessageValue> many = values;
            for (int i = 0; many.size() < 60; ++i)
                many.insert(QString("value%1").arg(i), i % 5 == 0 ? Sim::MessageValue(QString("state%1").arg(i))
                                                                  : Sim::MessageValue(1000.0 + i));
            // The real HUD too (hud.lua reads its event's parameters every frame).
            Ui::Hud hud(screen);
            QElapsedTimer soakTimer;
            soakTimer.start();
            for (int i = 0; i < soak; ++i) {
                Ui::Hud::Values hudValues;
                hudValues.speed = float(10.0 + (i % 300) * 0.1);
                hudValues.distance = float(28100.0 + i);
                hudValues.throttle = float((i % 100) / 100.0);
                hud.update(hudValues);
                many.insert("throttle", (i % 100) / 100.0);
                many.insert("value1", 1000.0 + i * 0.37);
                // TSRE_UI_SOAK_MESSAGES: messages a frame (a slow frame takes many ticks').
                static const int perFrame = std::max(1, qEnvironmentVariableIntValue("TSRE_UI_SOAK_MESSAGES"));
                std::vector<std::pair<int, Sim::Message>> messages;
                static const QString name = qEnvironmentVariable("TSRE_UI_SOAK_MESSAGE_NAME", "sound");
                for (int m = 0; m < perFrame; ++m)
                    messages.push_back({0, {name, QString("horn")}});
                if (i % 50 == 0)
                    messages.push_back({0, {"carTooCold", double(i % 7)}});
                controls.update(many, 10.0 + (i % 300) * 0.1, 28100.0 + i, messages);
                screen.update();
                // As the view does after its documents (TSRE_UI_SOAK_NONET: not).
                if (!qEnvironmentVariableIsSet("TSRE_UI_SOAK_NONET"))
                    Ui::Runtime::collectIfGrown();
                if ((i + 1) % (soak / 10) == 0) {
                    const size_t live = lua.memoryUsed();
                    // TSRE_UI_SOAK_NOGC: the incremental collector alone.
                    if (!qEnvironmentVariableIsSet("TSRE_UI_SOAK_NOGC")) {
                        lua_gc(lua.lua(), LUA_GCCOLLECT);
                        lua_gc(lua.lua(), LUA_GCCOLLECT);
                    }
                    qInfo().noquote() << "[soak]" << i + 1 << "frames: the UI's Lua" << live / 1024
                                      << "KB, after full collections" << lua.memoryUsed() / 1024 << "KB,"
                                      << QString::number(soakTimer.nsecsElapsed() / 1000.0 / (i + 1), 'f', 1)
                                      << "µs a frame so far";
                }
            }
        }
        controls.hide();
        test.check(!controls.visible(), "loco controls: hidden");
    }

    Rml::RemoveContext("tests");
    Ui::Runtime::stop();
    test.check(Ui::Runtime::get() == nullptr, "RmlUi stopped");
    return test.finish();
}
