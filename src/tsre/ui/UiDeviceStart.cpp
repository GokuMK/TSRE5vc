/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/ui/UiDeviceStart.h>
#include <tsre/ui/UiDisplayDocument.h>
#include <tsre/ui/UiRuntime.h>

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringList>
#include <RmlUi/Core.h>
#include <RmlUi/Core/Plugin.h>
#include <RmlUi/Core/StyleSheetContainer.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

namespace Ui {

namespace {

// TSRE's templates' names (their files' names), once loaded.
bool templatesLoaded = false;
QStringList templateNames;

const double None = std::numeric_limits<double>::quiet_NaN();

double number(Rml::Element *element, const char *name) {
    const Rml::Variant *value = element->GetAttribute(name);
    if (value == nullptr)
        return None;
    bool ok = false;
    const double v = QString::fromStdString(value->Get<Rml::String>()).trimmed().toDouble(&ok);
    return ok ? v : None;
}

bool within(const QString &path, const QString &folder) {
    const auto under = [](const QString &file, const QString &root) {
        return !file.isEmpty() && !root.isEmpty() && file.startsWith(root + "/");
    };
    return under(QFileInfo(path).canonicalFilePath(), QFileInfo(folder).canonicalFilePath())
            || under(QDir::cleanPath(QFileInfo(path).absoluteFilePath()),
                     QDir::cleanPath(QFileInfo(folder).absoluteFilePath()));
}

// A step's preset (`preset="name"`): the template's `#tsre-preset-<name>`
// content and classes, its maker and text filled from the step's.
void fillPreset(Rml::ElementDocument *document, Rml::Element *step) {
    const Rml::String name = step->GetAttribute<Rml::String>("preset", "");
    if (name.empty())
        return;
    Rml::Element *source = document->GetElementById("tsre-preset-" + name);
    if (source == nullptr) {
        //% "A display's start names the preset %1, which the template has not (step left as it is)."
        displayMessage(false, qtTrId("devicestart.preset.none").arg(QString::fromStdString(name)));
        return;
    }
    for (int i = 0; i < source->GetNumChildren(); ++i)
        step->AppendChild(source->GetChild(i)->Clone());
    const Rml::String classes = source->GetClassNames();
    if (!classes.empty())
        step->SetClassNames(step->GetClassNames() + " " + classes);
    Rml::ElementList makers;
    step->GetElementsByClassName(makers, "tsre-maker");
    const Rml::String picture = step->GetAttribute<Rml::String>("maker-src", "");
    const Rml::Variant *maker = step->GetAttribute("maker");
    for (Rml::Element *m : makers) {
        if (!picture.empty()) {
            m->SetInnerRML("<img src=\"" + Rml::StringUtilities::EncodeRml(picture) + "\"/>");
            m->SetClass("tsre-maker-picture", true);
        } else if (maker != nullptr) {
            m->SetInnerRML(Rml::StringUtilities::EncodeRml(maker->Get<Rml::String>()));
        }
    }
    if (const Rml::Variant *text = step->GetAttribute("text")) {
        Rml::ElementList texts;
        step->GetElementsByClassName(texts, "tsre-text");
        for (Rml::Element *t : texts)
            t->SetInnerRML(Rml::StringUtilities::EncodeRml(text->Get<Rml::String>()));
    }
}

}

namespace Templates {

namespace {

class Styling final : public Rml::Plugin {
public:
    int GetEventClasses() override { return EVT_DOCUMENT; }
    void OnDocumentLoad(Rml::ElementDocument *document) override { style(document); }
};

}

void registerPlugin() {
    static Styling plugin;
    Rml::RegisterPlugin(&plugin);
}

void forget() {
    templatesLoaded = false;
    templateNames.clear();
}

void load(Rml::Context *context) {
    Runtime *runtime = Runtime::get();
    if (templatesLoaded || context == nullptr || runtime == nullptr)
        return;
    templatesLoaded = true;
    const QDir folder(runtime->folder());
    QString links;
    for (const QString &file : folder.entryList({"tsre-*.rml"}, QDir::Files, QDir::Name)) {
        templateNames << QFileInfo(file).completeBaseName();
        links += QString("<link type=\"text/template\" href=\"%1\"/>")
                .arg(folder.filePath(file).toHtmlEscaped());
    }
    if (templateNames.isEmpty())
        return;
    // A document linking them puts them into RmlUi's templates (by name);
    // it goes, they stay.
    const QString rml = "<rml><head>" + links + "</head><body></body></rml>";
    if (Rml::ElementDocument *document = context->LoadDocumentFromMemory(
                rml.toStdString(), folder.filePath("tsre-templates.rml").toStdString()))
        document->Close();
    qDebug().noquote() << "[ui] TSRE's display templates:" << templateNames.join(' ');
}

bool refuses(const QString &path, const QByteArray &head) {
    if (!path.endsWith(".rml", Qt::CaseInsensitive))
        return false;
    Runtime *runtime = Runtime::get();
    if (runtime != nullptr && within(path, runtime->folder()))
        return false;
    static const QRegularExpression named(R"(<template\b[^>]*\bname\s*=\s*["']tsre-)",
                                          QRegularExpression::CaseInsensitiveOption);
    return named.match(QString::fromUtf8(head)).hasMatch();
}

void style(Rml::ElementDocument *document) {
    Runtime *runtime = Runtime::get();
    if (document == nullptr || runtime == nullptr)
        return;
    const QString name = QString::fromStdString(document->GetAttribute<Rml::String>("template", ""));
    if (name.isEmpty() || !templateNames.contains(name))
        return;
    const QString path = QDir(runtime->folder()).filePath(name + ".rcss");
    if (!QFileInfo::exists(path))
        return;
    const Rml::SharedPtr<Rml::StyleSheetContainer> own = Rml::Factory::InstanceStyleSheetFile(path.toStdString());
    if (!own)
        return;
    // The template's first: the document's own rules win.
    const Rml::StyleSheetContainer *documents = document->GetStyleSheetContainer();
    document->SetStyleSheetContainer(documents != nullptr ? own->CombineStyleSheetContainer(*documents) : own);
}

}

void DeviceStart::show(Rml::Element *element, bool visible, int &shown) {
    if (element == nullptr || shown == int(visible))
        return;
    shown = int(visible);
    if (visible)
        element->RemoveProperty("display");
    else
        element->SetProperty("display", "none");
}

void DeviceStart::readStart(Rml::Element *start) {
    std::vector<Rml::Element *> steps;
    for (int i = 0; i < start->GetNumChildren(); ++i)
        if (start->GetChild(i)->GetTagName() == "step")
            steps.push_back(start->GetChild(i));
    // Presets first: they bring elements (a progress bar) the times take.
    Rml::ElementList presets;
    std::function<void(Rml::Element *)> collect = [&](Rml::Element *e) {
        for (int i = 0; i < e->GetNumChildren(); ++i) {
            Rml::Element *c = e->GetChild(i);
            if (c->GetAttribute("preset") != nullptr)
                presets.push_back(c);
            collect(c);
        }
    };
    collect(start);
    for (Rml::Element *p : presets)
        fillPreset(document, p);

    Block block;
    block.element = start->GetObserverPtr();
    block.end = number(start, "end");
    if (std::isnan(block.end)) {
        // Without an end: its last step's until, else a second after it.
        double last = 0.0;
        if (!steps.empty()) {
            const double until = number(steps.back(), "until");
            const double at = number(steps.back(), "at");
            last = !std::isnan(until) ? until : (std::isnan(at) ? 0.0 : at) + 1.0;
        }
        block.end = last;
        //% "A display's <start> has no end: its app shows at %1 s (its last step's)."
        displayMessage(false, qtTrId("devicestart.end.none").arg(last));
    }
    blocks.push_back(block);

    // Elements inside a step (or the start) with their own times, and
    // progress bars: within the span around them.
    std::function<void(Rml::Element *, double, double)> inner = [&](Rml::Element *e, double from, double until) {
        for (int i = 0; i < e->GetNumChildren(); ++i) {
            Rml::Element *c = e->GetChild(i);
            const double at = number(c, "at");
            double f = from, u = until;
            if (!std::isnan(at)) {
                const double own = number(c, "until");
                f = at;
                u = std::isnan(own) ? until : own;
                timed.push_back({c->GetObserverPtr(), f, u, false, -1});
            }
            if (c->GetTagName() == "progress")
                timed.push_back({c->GetObserverPtr(), f, u, true, -1});
            inner(c, f, u);
        }
    };
    for (int i = 0; i < start->GetNumChildren(); ++i) {
        Rml::Element *c = start->GetChild(i);
        const auto found = std::find(steps.begin(), steps.end(), c);
        if (found == steps.end()) {
            // Not a step: its own time, else the whole start's.
            const double at = number(c, "at");
            const double own = number(c, "until");
            const double f = std::isnan(at) ? 0.0 : at;
            const double u = std::isnan(own) ? block.end : own;
            if (!std::isnan(at))
                timed.push_back({c->GetObserverPtr(), f, u, false, -1});
            if (c->GetTagName() == "progress")
                timed.push_back({c->GetObserverPtr(), f, u, true, -1});
            inner(c, f, u);
            continue;
        }
        const double at = number(c, "at");
        const double own = number(c, "until");
        const double f = std::isnan(at) ? 0.0 : at;
        double u = block.end;
        if (!std::isnan(own))
            u = own;
        else if (found + 1 != steps.end())
            u = std::isnan(number(*(found + 1), "at")) ? block.end : number(*(found + 1), "at");
        timed.push_back({c->GetObserverPtr(), f, u, false, -1});
        inner(c, f, u);
    }
}

void DeviceStart::read(Rml::ElementDocument *read) {
    document = read;
    blocks.clear();
    timed.clear();
    apps.clear();
    appsShown = -1;
    state.clear();
    timescale = 1.0;
    if (document == nullptr)
        return;
    if (Rml::Element *device = document->GetElementById("tsre-device")) {
        const double s = number(device, "timescale");
        timescale = s > 0.0 ? s : 1.0;
    }
    Rml::ElementList starts;
    document->GetElementsByTagName(starts, "start");
    for (Rml::Element *start : starts)
        readStart(start);
    Rml::ElementList found;
    document->GetElementsByTagName(found, "app");
    for (Rml::Element *app : found)
        apps.push_back(app->GetObserverPtr());
}

double DeviceStart::length() const {
    double end = 0.0;
    for (const Block &b : blocks)
        end = std::max(end, b.end);
    return end * timescale;
}

bool DeviceStart::apply(bool on, double onFor) {
    if (document == nullptr)
        return on;
    // The steps' seconds: the real device's.
    const double t = std::max(0.0, onFor) / timescale;
    double end = 0.0;
    for (const Block &b : blocks)
        end = std::max(end, b.end);
    const bool ready = on && t >= end;
    const QString now = !on ? "tsre-off" : ready ? "tsre-ready" : "tsre-starting";
    if (now != state) {
        for (const char *name : {"tsre-off", "tsre-starting", "tsre-ready"})
            document->SetClass(name, now == name);
        state = now;
        // Its app told (its Lua: ondevicestate): off, starting or ready.
        Rml::Dictionary parameters;
        parameters["state"] = now.mid(5).toStdString();
        document->DispatchEvent("devicestate", parameters);
    }
    // A cursor's blink: hidden the second half of each second.
    const bool blink = on && std::fmod(std::max(0.0, onFor), 1.0) >= 0.5;
    if (blink != blinking) {
        document->SetClass("tsre-blink", blink);
        blinking = blink;
    }
    for (Block &b : blocks)
        show(b.element.get(), on && !ready && t < b.end, b.shown);
    for (Timed &e : timed) {
        if (e.progress) {
            const double span = e.until - e.from;
            const double value = span > 0.0 ? std::clamp((t - e.from) / span, 0.0, 1.0) : 1.0;
            // Its tenths of a percent: set when they change.
            const int step = int(std::lround(value * 1000.0));
            if (step != e.shown && e.element) {
                e.shown = step;
                e.element->SetAttribute("value", float(value));
            }
        } else {
            show(e.element.get(), t >= e.from && t < e.until, e.shown);
        }
    }
    for (const Rml::ObserverPtr<Rml::Element> &app : apps) {
        int shown = appsShown;
        show(app.get(), ready, shown);
    }
    appsShown = int(ready);
    return ready;
}

}
