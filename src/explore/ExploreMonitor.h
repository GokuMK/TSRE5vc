/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef EXPLOREMONITOR_H
#define EXPLOREMONITOR_H

#include <QString>
#include <QStringList>
#include <memory>
#include <vector>

namespace Rml {
class Context;
class ElementDocument;
}

namespace Sim {
struct RouteBook;
struct TrackAhead;
}

namespace Explore {

// Open Rails' track monitor laid out (task explore 07): its rules
// (TrackMonitorWindow.cs, drawAutoInfo and drawItems) on its grid, 150
// units wide and MonitorLayout::Height high, in those units; the document
// multiplies them by MonitorLayout::Dp. The train at the bottom, 5000 m up
// to the top.
struct MonitorLayout {
    static constexpr double Width = 150.0;
    static constexpr double Height = 240.0;
    static constexpr double Reach = 5000.0;
    static constexpr double Dp = 1.5;
    // Something drawn: its top (and height), its text, its class.
    struct Mark {
        double y = 0.0;
        double h = 0.0;
        QString text;
        QString cls;
    };
    // The rails: green, pale, orange, red (the speed against the limit).
    QString rails;
    // The line under the train: red without track behind it.
    bool rearRed = false;
    // The reverser's arrow beside the train: "up", "down", empty none.
    QString arrow;
    // The eye at the top (else the bottom).
    bool eyeTop = true;
    // The distance markers (x 117), the speed column's texts (x 70), the
    // milepost column's (x 0), the items' distances (x 117), the signal
    // lamps (x 95, their aspect's class; gray in Static only), the icons
    // (station, reversal, switches, authority, train ahead) by class.
    std::vector<Mark> markers;
    std::vector<Mark> speeds;
    std::vector<Mark> mileposts;
    std::vector<Mark> distances;
    std::vector<Mark> lamps;
    std::vector<Mark> icons;
    // The marker interval (m) and the first label's limit (units).
    double markerMetres = 0.0;

    // `timetable`: an Open Rails timetable's train (no distances at
    // reversals and switches, as Open Rails).
    static MonitorLayout make(const Sim::TrackAhead &ahead, bool staticOnly, bool timetable);
};

// Explore mode's track monitor (task explore 07): F4 while driving steps
// through its modes and off; Shift+F4 Static only (what a driver knows by
// heart: no aspects, no speeds at signals, no switches), a flag every mode
// reads. A mode is a document reading the data model "monitor"
// (appdata/<version>/ui/explore-monitor-<mode>.rml); the first, ORTS, Open
// Rails' own. Its data: the driven train's track ahead
// (Sim::DrivenFrame::ahead). The mode and Static only are remembered in
// explore.json ("monitor").
class Monitor {
public:
    // The modes' names, in the order F4 shows them.
    static const QStringList &modes();

    // Makes the data model "monitor" in `context` (before its documents
    // load) and reads what was remembered.
    explicit Monitor(Rml::Context &context);
    ~Monitor();
    bool usable() const;
    // The documents of the modes (modes()' order; null for one that did not
    // load).
    void setDocuments(const std::vector<Rml::ElementDocument *> &documents);
    // F4: the next mode, after the last off. Shift+F4: Static only.
    void cycle();
    void toggleStatic();
    // The mode shown (-1 off).
    int mode() const;
    bool staticOnly() const;
    // Each frame: shown while `driving` (its train's track ahead), hidden
    // else.
    void frame(bool driving);
    // Hidden (the run left).
    void hide();
    // The checks: the model's value by name, an element's text in the shown
    // document, whether a document shows.
    QString value(const QString &name) const;
    QString text(const QString &id) const;
    bool shown() const;
    // The checks: the track ahead shown instead of the simulation's.
    void showAhead(const Sim::TrackAhead *ahead, bool timetable = false);
    // The checks: the driver's timetable (task explore 09) shown instead of
    // the driven train's, the train at `position` (metres from its start).
    void showBook(const Sim::RouteBook *book, double position);
    // The driver's timetable's layout (task explore 09): its rows' heights
    // (dp) and its window's room for them.
    static constexpr float BookRoom = 420.0f;

private:
    struct Data;
    std::unique_ptr<Data> d;
};

}

#endif // EXPLOREMONITOR_H
