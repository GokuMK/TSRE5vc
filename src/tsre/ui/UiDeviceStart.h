/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef UIDEVICESTART_H
#define UIDEVICESTART_H

#include <QByteArray>
#include <QString>
#include <RmlUi/Core/ObserverPtr.h>
#include <vector>

namespace Rml {
class Context;
class Element;
class ElementDocument;
}

namespace Ui {

// TSRE's templates for displays (task scripting 08): the `tsre-*.rml` files
// in TSRE's UI folder, each an RmlUi template named as its file, with the
// style sheet of the same name beside it. Loaded into RmlUi's templates
// before the first display's document (`load`); a document uses one with
// `<body template="tsre-device">`. A template file elsewhere naming itself
// `tsre-...` is refused (reported): TSRE's are kept (`refuses`).
namespace Templates {
// TSRE's templates loaded once, through `context` (a display's).
void load(Rml::Context *context);
// A template file another may not be: one outside TSRE's UI folder whose
// name starts with `tsre-` (its text, `head`, read).
bool refuses(const QString &path, const QByteArray &head);
// A document loaded with one of TSRE's templates (its body's `template`)
// given the template's style sheet before its own (RmlUi merges the style
// sheets of the templates a document links only).
void style(Rml::ElementDocument *document);
// Every document styled so as it loads, before its first update (an RmlUi
// plugin's OnDocumentLoad): registered when RmlUi starts (Runtime::start).
void registerPlugin();
// RmlUi stopped (Runtime::stop): its templates gone, loaded again by the
// next start's first display.
void forget();
}

// A display's device start (task scripting 08): what its document shows
// while its device starts, after its power came on. The document's
// `<start end="s">` blocks hold `<step at="s">` elements, each shown from
// its time until the next step's (or its own `until`, or the start's end);
// any element inside with `at` (and `until`) is shown from then (the
// lines of a console), within its step's time; a `<progress>` fills over
// its own time or its step's. A step with `preset="name"` gets the template's
// preset of that name (`#tsre-preset-<name>`'s content), its `maker`
// text or `maker-src` picture put into the preset's `.tsre-maker`, its
// `text` into `.tsre-text`. The `<app>` elements are shown once the start
// ends (none: at once). Off, neither. The times are the real device's,
// played at the template's `timescale` (#tsre-device's attribute; 1
// without the template). The body's class: `tsre-off`, `tsre-starting` or
// `tsre-ready`; `tsre-blink` half of each second (a cursor's). On each
// change of the three (the first draw's too) the document gets a
// `devicestate` event (its Lua: `ondevicestate`), `state` `off`,
// `starting` or `ready`: an app resets itself there.
class DeviceStart {
public:
    // The document's start and app elements read (presets filled); author
    // messages through the displays' (Runtime::Reporting).
    void read(Rml::ElementDocument *document);
    // Whether the document has a start.
    bool empty() const { return blocks.empty(); }
    // What shows `onFor` seconds (simulation time) after its power came on;
    // off when `on` is false. True when the app shows (ready).
    bool apply(bool on, double onFor);
    // The template's timescale (1 without the template).
    double scale() const { return timescale; }
    // When the app shows (s after power on, the scale applied); 0 without a
    // start.
    double length() const;

private:
    // The elements read, as RmlUi's observers: null once an element is gone
    // (the document's Lua took it away; a data-for made it again), then
    // passed over.
    struct Timed {
        Rml::ObserverPtr<Rml::Element> element;
        double from = 0.0, until = 0.0;
        bool progress = false;
        int shown = -1;
    };
    struct Block {
        Rml::ObserverPtr<Rml::Element> element;
        double end = 0.0;
        int shown = -1;
    };
    Rml::ElementDocument *document = nullptr;
    std::vector<Block> blocks;
    std::vector<Timed> timed;
    std::vector<Rml::ObserverPtr<Rml::Element>> apps;
    int appsShown = -1;
    double timescale = 1.0;
    QString state;
    bool blinking = false;
    static void show(Rml::Element *element, bool visible, int &shown);
    void readStart(Rml::Element *start);
};

}

#endif // UIDEVICESTART_H
