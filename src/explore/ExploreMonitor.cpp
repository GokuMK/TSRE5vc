/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <explore/ExploreMonitor.h>
#include <explore/ExplorePanel.h>
#include <tsre/Game.h>
#include <tsre/sim/RouteBook.h>
#include <tsre/sim/SimulationController.h>
#include <tsre/sim/SimulationFrame.h>
#include <tsre/sim/SimulationInput.h>
#include <tsre/sim/TrackAhead.h>
#include <tsre/units/Units.h>

#include <RmlUi/Core.h>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSaveFile>
#include <algorithm>
#include <cmath>

namespace Explore {

namespace {

// Open Rails' TrackMonitor constants, in its design units (150 wide).
constexpr double TextSpacing = 10.0;
constexpr double InfoHeight = 16.0;
constexpr double TrainHeight = 24.0;
// A text's top above the place it labels.
constexpr double TextOffset = -11.0;
// The icons' tops against their place: an end of authority, a train ahead,
// a switch's arrow, a reversal, a signal's lamp.
constexpr double EndAuthorityTop = -14.0;
constexpr double TrainAheadTop = -24.0;
constexpr double SwitchTop = -14.0;
constexpr double ReversalTop = -21.0;
constexpr double LampTop = -16.0;
constexpr double StationLeast = 12.0;
constexpr double MetresPerMile = 1609.344;


Rml::String rml(const QString &text) {
    return text.toStdString();
}

// Open Rails' Convert.ToInt32: halves to even.
double whole(double value) {
    return std::nearbyint(value);
}

const char *kindName(Sim::AheadItem::Kind kind) {
    switch (kind) {
    case Sim::AheadItem::Signal: return "signal";
    case Sim::AheadItem::SpeedSignal: return "speed_signal";
    case Sim::AheadItem::SpeedPost: return "speed_post";
    case Sim::AheadItem::Milepost: return "milepost";
    case Sim::AheadItem::Station: return "station";
    case Sim::AheadItem::Reversal: return "reversal";
    case Sim::AheadItem::Switch: return "switch";
    case Sim::AheadItem::Authority: return "authority";
    }
    return "";
}

QString speedClass(const Sim::AheadItem &item) {
    switch (item.speedKind) {
    case Sim::AheadItem::Warning: return "warning";
    case Sim::AheadItem::ZoneStart: return "zone-start";
    case Sim::AheadItem::ZoneEnd: return "zone-end";
    case Sim::AheadItem::Standard: break;
    }
    return "standard";
}

struct MarkRow {
    float y = 0.0f;
    float h = 0.0f;
    Rml::String text;
    Rml::String cls;
};

struct AheadRow {
    Rml::String kind;
    float distance = 0.0f;
    Rml::String distanceText;
    Rml::String speedText;
    Rml::String aspect;
    Rml::String side;
    Rml::String text;
};

// A row of the driver's timetable as its document draws it (task explore
// 09): its place (dp), classes, columns' texts.
struct BookRowModel {
    float y = 0.0f;
    float h = 0.0f;
    Rml::String cls, km, speed, name, arrive, depart, pass, run, icon;
    // A train row's (the train's details across the row): its locos (in
    // `name`) and its figures.
    Rml::String figures;
    bool arriveHalf = false, departHalf = false, passHalf = false;
};

// A time as the driver's timetable writes it: HH:MM, and whether a half
// minute follows (its small 5).
QString bookTime(int seconds, bool &half) {
    const int t = ((seconds % 86400) + 86400) % 86400;
    half = t % 60 >= 30;
    return QString("%1:%2").arg(t / 3600, 2, 10, QChar('0')).arg(t % 3600 / 60, 2, 10, QChar('0'));
}

QString &rememberedKey() {
    static QString key = "monitor";
    return key;
}

}

MonitorLayout MonitorLayout::make(const Sim::TrackAhead &ahead, bool staticOnly, bool timetable) {
    MonitorLayout out;
    // drawAutoInfo: the train at the bottom, its front at zeroTop.
    const double start = InfoHeight;
    const double end = Height - InfoHeight - TrainHeight;
    const double zeroTop = end;
    const double zeroBottom = zeroTop + TrainHeight;
    const double factor = (end - start) / Reach;
    // drawTrack: the rails by the speed against the limit.
    const double speed = std::fabs(ahead.speed), allowed = ahead.allowed;
    out.rails = speed < allowed - 1.0 ? "green" : speed < allowed ? "pale" : speed < allowed + 5.0 ? "orange" : "red";
    out.rearRed = !ahead.rearFree;
    out.arrow = ahead.direction > 0 ? "up" : ahead.direction < 0 ? "down" : "";
    out.eyeTop = ahead.cabForward;

    // drawDistanceMarkers: four, at the interval rounded in the shown unit.
    const bool metric = ahead.metricRoute;
    const double unit = metric ? 1000.0 : MetresPerMile;
    double interval = Reach / unit / 4.0;
    double rounding = 0.5;
    for (const auto &[above, value] : {std::pair<double, double>{0.0, 0.5}, {5.0, 1.0}, {10.0, 2.0}})
        if (interval > above)
            rounding = value;
    interval = whole(interval / rounding) * rounding;
    out.markerMetres = interval * unit;
    for (int k = 1; k <= 4; ++k) {
        const double at = out.markerMetres * k;
        if (at < Reach)
            out.markers.push_back({zeroTop - whole(at * factor) + TextOffset, 0.0, Sim::AheadDistanceText(at, metric), "marker"});
    }
    const double firstLabel = whole(out.markerMetres * factor) - TextSpacing;

    // drawItems, in distance order.
    bool signalShown = false, firstLabelShown = false, borderShown = false;
    double lastLabel = zeroBottom;
    const double inReach = Reach - TextSpacing / factor;
    const double signalReach = Reach - (TextSpacing / 2.0) / factor;
    auto distanceLabel = [&](double y, double metres) {
        out.distances.push_back({y + TextOffset, 0.0, Sim::AheadDistanceText(metres, metric), "distance"});
        firstLabelShown = true;
    };
    std::vector<Mark> over;
    for (const Sim::AheadItem &item : ahead.items) {
        const double offset = whole(item.distance * factor);
        const double place = zeroTop - offset;
        switch (item.kind) {
        case Sim::AheadItem::Authority: {
            // A red bar at the end of the path (Open Rails also: of the
            // track, a reserved switch, a loop); a train ahead facing; none
            // at the reach's end.
            const bool train = item.authority == Sim::AuthorityEnd::TrainAhead;
            if (item.authority != Sim::AuthorityEnd::EndOfPath && !train)
                break;
            if (item.distance >= inReach)
                break;
            out.icons.push_back({place + (train ? TrainAheadTop : EndAuthorityTop), 24.0, QString(),
                                 train ? "train-ahead" : "end-authority"});
            if (offset < firstLabel && !firstLabelShown)
                distanceLabel(place, item.distance);
            break;
        }
        case Sim::AheadItem::Signal: {
            // drawSignalForward: the first beyond the reach at the top edge.
            double at = place, from = offset;
            if (item.distance < signalReach) {
                signalShown = true;
            } else if (!borderShown && !signalShown) {
                at = start;
                from = 2.0 * start;
                borderShown = true;
            } else {
                break;
            }
            if (!staticOnly && item.aspect != Sim::MonitorAspect::Stop && item.speed > 0.0f)
                out.speeds.push_back({at + TextOffset, 0.0, Sim::AheadSpeedText(item.speed, metric), "signal"});
            if ((from < firstLabel && !firstLabelShown) || item.distance > signalReach)
                distanceLabel(at, item.distance);
            break;
        }
        case Sim::AheadItem::SpeedSignal:
        case Sim::AheadItem::SpeedPost: {
            if (item.distance >= inReach)
                break;
            // Pushed up by the labels below it: none above the track (ours;
            // Open Rails draws it over the texts above).
            const double label = std::min(place, lastLabel - TextSpacing);
            if (label < start)
                break;
            out.speeds.push_back({label + TextOffset, 0.0, Sim::AheadSpeedText(item.speed, metric), speedClass(item)});
            if (offset < firstLabel && !firstLabelShown)
                distanceLabel(label, item.distance);
            lastLabel = label;
            break;
        }
        case Sim::AheadItem::Station:
            // Two bars down from its far end by its length (ours: the
            // platform itself, task explore 07).
            if (item.distance < inReach)
                out.icons.push_back({place, std::max(StationLeast, item.length * factor), QString(), "station"});
            break;
        case Sim::AheadItem::Milepost: {
            // Only where its value is exact (ours, the user 2026-12-09: a
            // route's hectometre posts each carrying their km labelled once
            // a km), none pushed above the track.
            if (item.distance >= inReach || !item.exact)
                break;
            const double label = std::min(place, lastLabel - TextSpacing);
            if (label < start)
                break;
            out.mileposts.push_back({label + TextOffset, 0.0, item.text, "milepost"});
            lastLabel = label;
            break;
        }
        case Sim::AheadItem::Switch: {
            if (staticOnly || item.distance >= inReach)
                break;
            over.push_back({place + SwitchTop, 24.0, QString(), item.right ? "switch-right" : "switch-left"});
            if (offset < firstLabel && !firstLabelShown && !timetable)
                distanceLabel(std::min(place, lastLabel - TextSpacing), item.distance);
            break;
        }
        case Sim::AheadItem::Reversal: {
            if (item.distance >= inReach)
                break;
            over.push_back({place + ReversalTop, 24.0, QString(), item.enabled ? "reversal on" : "reversal"});
            if (offset < firstLabel && !firstLabelShown && !timetable)
                distanceLabel(std::min(place, lastLabel - TextSpacing), item.distance);
            break;
        }
        }
    }
    // Switches and reversals over the rest (drawn again last).
    out.icons.insert(out.icons.end(), over.begin(), over.end());
    // drawSignalBackward: the lamps from the farthest, the nearer over them.
    for (auto it = ahead.items.rbegin(); it != ahead.items.rend(); ++it)
        if (it->kind == Sim::AheadItem::Signal && it->distance < signalReach)
            out.lamps.push_back({zeroTop - whole(it->distance * factor) + LampTop, 16.0, QString(),
                                 staticOnly ? "none" : Sim::MonitorAspectName(it->aspect)});
    // None within the reach: the nearest beyond at the top edge (the last
    // of them Open Rails draws there).
    if (!signalShown)
        for (const Sim::AheadItem &item : ahead.items)
            if (item.kind == Sim::AheadItem::Signal) {
                out.lamps.push_back({start + LampTop, 16.0, QString(),
                                     staticOnly ? "none" : Sim::MonitorAspectName(item.aspect)});
                break;
            }
    return out;
}

const QStringList &Monitor::modes() {
    static const QStringList names = {"orts", "book"};
    return names;
}

struct Monitor::Data {
    Rml::Context &context;
    Rml::DataModelHandle handle;
    bool made = false;
    std::vector<Rml::ElementDocument *> documents;
    int mode = -1;
    bool staticOnly = false;
    bool driving = false;
    // What the model shows now: the track ahead and how.
    std::shared_ptr<const Sim::TrackAhead> shownAhead;
    const Sim::TrackAhead *shownRaw = nullptr;
    bool shownStatic = false;
    bool shownTimetable = false;
    int shownUnits = -1;
    // The checks' own track ahead.
    const Sim::TrackAhead *testAhead = nullptr;
    bool testTimetable = false;

    // The driver's timetable (task explore 09): the driven train's book,
    // made once for its input; the checks' own; what is shown.
    std::shared_ptr<const Sim::RouteBook> book;
    const Sim::RouteBook *testBook = nullptr;
    double testPosition = 0.0;
    const Sim::RouteBook *shownBook = nullptr;
    double shownPosition = -1e18;
    const Sim::TrackAhead *shownBookAhead = nullptr;
    bool shownBookStatic = false;
    Rml::String mBookTitle, mBookRelation;
    Rml::Vector<BookRowModel> mBookRows;
    float mBookMarker = 0.0f, mBookScroll = 0.0f;

    // The model's variables.
    Rml::String mSpeed, mProjected, mLimit, mControl, mGradient, mGradientClass, mMilepost, mRails, mArrow, mMode;
    bool mStatic = false, mRearRed = false, mEyeTop = true;
    Rml::Vector<MarkRow> mMarkers, mSpeeds, mMileposts, mDistances, mLamps, mIcons;
    Rml::Vector<AheadRow> mAhead;

    explicit Data(Rml::Context &context) : context(context) {}

    void load() {
        QFile file(Panel::rememberedFile());
        if (!file.open(QIODevice::ReadOnly))
            return;
        const QJsonObject saved = QJsonDocument::fromJson(file.readAll()).object().value(rememberedKey()).toObject();
        mode = int(modes().indexOf(saved.value("mode").toString()));
        staticOnly = saved.value("static").toBool(false);
    }
    // Its own key in explore.json, the rest as the file has it.
    void save() const {
        QJsonObject all;
        {
            QFile was(Panel::rememberedFile());
            if (was.open(QIODevice::ReadOnly))
                all = QJsonDocument::fromJson(was.readAll()).object();
        }
        QJsonObject own;
        own.insert("mode", mode >= 0 ? modes().value(mode) : QString("off"));
        own.insert("static", staticOnly);
        all.insert(rememberedKey(), own);
        QSaveFile file(Panel::rememberedFile());
        if (!file.open(QIODevice::WriteOnly))
            return;
        file.write(QJsonDocument(all).toJson());
        file.commit();
    }

    Rml::ElementDocument *document(int index) const {
        return index >= 0 && size_t(index) < documents.size() ? documents[size_t(index)] : nullptr;
    }

    void showOnly(int index) {
        for (size_t k = 0; k < documents.size(); ++k) {
            Rml::ElementDocument *doc = documents[k];
            if (doc == nullptr)
                continue;
            const bool want = int(k) == index;
            if (want && !doc->IsVisible())
                doc->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
            else if (!want && doc->IsVisible())
                doc->Hide();
        }
    }

    static Rml::Vector<MarkRow> rows(const std::vector<MonitorLayout::Mark> &marks) {
        Rml::Vector<MarkRow> out;
        out.reserve(marks.size());
        for (const MonitorLayout::Mark &mark : marks)
            out.push_back({float(mark.y * MonitorLayout::Dp), float(mark.h * MonitorLayout::Dp), rml(mark.text),
                           rml(mark.cls)});
        return out;
    }

    void show(const Sim::TrackAhead &ahead, bool timetable) {
        const QLocale locale;
        mSpeed = rml(Units::format(std::fabs(ahead.speed), Units::Quantity::Speed, 1));
        mProjected = rml(Units::format(std::fabs(ahead.projected), Units::Quantity::Speed, 1));
        mLimit = rml(Units::format(ahead.allowed, Units::Quantity::Speed, 0));
        mControl = rml(Sim::AheadControlText(ahead));
        // Open Rails: any slope over 0.00015 %, one decimal.
        if (ahead.gradient > 0.00015f || ahead.gradient < -0.00015f) {
            mGradient = rml(locale.toString(double(ahead.gradient), 'f', 1) + "%");
            mGradientClass = ahead.gradient > 0.0f ? "uphill" : "downhill";
        } else {
            mGradient.clear();
            mGradientClass.clear();
        }
        mMilepost = ahead.hasMilepost ? rml(locale.toString(double(ahead.milepost), 'f', 1)) : Rml::String();
        mStatic = staticOnly;
        mMode = mode >= 0 ? rml(modes().value(mode)) : Rml::String();
        const MonitorLayout layout = MonitorLayout::make(ahead, staticOnly, timetable);
        mRails = rml(layout.rails);
        mRearRed = layout.rearRed;
        mArrow = rml(layout.arrow);
        mEyeTop = layout.eyeTop;
        mMarkers = rows(layout.markers);
        mSpeeds = rows(layout.speeds);
        mMileposts = rows(layout.mileposts);
        mDistances = rows(layout.distances);
        mLamps = rows(layout.lamps);
        mIcons = rows(layout.icons);
        mAhead.clear();
        mAhead.reserve(ahead.items.size());
        for (const Sim::AheadItem &item : ahead.items) {
            AheadRow row;
            row.kind = kindName(item.kind);
            row.distance = float(item.distance);
            row.distanceText = rml(Sim::AheadDistanceText(item.distance, ahead.metricRoute));
            row.speedText = item.speed > 0.0f ? rml(Sim::AheadSpeedText(item.speed, ahead.metricRoute)) : Rml::String();
            row.aspect = item.kind == Sim::AheadItem::Signal || item.kind == Sim::AheadItem::SpeedSignal
                    ? Sim::MonitorAspectName(staticOnly ? Sim::MonitorAspect::None : item.aspect) : "";
            row.side = item.kind == Sim::AheadItem::Switch ? (item.right ? "right" : "left") : "";
            row.text = rml(item.text);
            mAhead.push_back(std::move(row));
        }
        if (handle)
            handle.DirtyAllVariables();
    }

    // The driver's timetable: its rows laid out top to bottom, the train
    // at `position` (metres from its start), the track ahead's objects in
    // the first column unless Static only; the window around the train.
    // `in`, `train`, `part`, `front`: the run's, for the objects' km (null
    // in the checks: from the start).
    void showBook(const Sim::RouteBook &b, double position, const Sim::TrackAhead *ahead,
                  const Sim::SimulationInput *in, int train, int part, double front) {
        const QLocale locale;
        const bool metric = b.metricRoute;
        struct Line {
            double g = 0.0;
            float h = 0.0f;
            BookRowModel row;
        };
        std::vector<Line> lines;
        // The rows of the book. A train row is passed once the train is
        // past the next one (its details hold until then).
        size_t trainNow = b.rows.size();
        for (size_t k = 0; k < b.rows.size(); ++k)
            if (b.rows[k].kind == Sim::BookRow::Train && b.rows[k].fromStart < position - 1.0)
                trainNow = k;
        double lastTime = -1.0;
        for (size_t k = 0; k < b.rows.size(); ++k) {
            const Sim::BookRow &r = b.rows[k];
            Line line;
            line.g = r.fromStart;
            BookRowModel &m = line.row;
            QString cls;
            switch (r.kind) {
            case Sim::BookRow::Start: cls = "start"; line.h = 22.0f; break;
            case Sim::BookRow::Station: cls = "station"; line.h = 30.0f; break;
            case Sim::BookRow::Stop: cls = "stop"; line.h = 26.0f; break;
            case Sim::BookRow::Marker: cls = "marker"; line.h = 22.0f; break;
            case Sim::BookRow::Speed: cls = "speed"; line.h = 18.0f; break;
            case Sim::BookRow::Train: cls = "train"; line.h = 22.0f; break;
            }
            if (r.kind == Sim::BookRow::Train) {
                // Across the row: the locos (a second line for a long
                // list, as its width holds about 40 letters), then mass,
                // length and top speed.
                const QString locos = r.consist.locos.join(", ");
                if (locos.size() > 40)
                    line.h = 34.0f;
                QStringList figures;
                if (r.consist.mass > 0.0)
                    figures << locale.toString(std::round(r.consist.mass / 1000.0), 'f', 0) + " t";
                if (r.consist.length > 0.0)
                    figures << locale.toString(std::round(r.consist.length), 'f', 0) + " m";
                if (r.consist.topSpeed > 0.0f)
                    figures << Sim::AheadSpeedText(r.consist.topSpeed, metric) + (metric ? " km/h" : " mph");
                if (trainNow < b.rows.size() && k < trainNow)
                    cls += " passed";
                m.cls = rml(cls);
                m.name = rml(locos);
                m.figures = rml(figures.join(QString(" ") + QChar(0x00B7) + QString(" ")));
                lines.push_back(line);
                continue;
            }
            if (!r.kmFromPosts)
                cls += " km-start";
            if (r.estimated)
                cls += " estimated";
            if (r.fromStart < position - 1.0 && !(r.stop >= 0 && std::fabs(r.fromStart - position) < 200.0))
                cls += " passed";
            m.cls = rml(cls);
            m.km = rml(locale.toString(r.km, 'f', 3));
            if (r.speedChanges)
                m.speed = rml(Sim::AheadSpeedText(r.speed, metric));
            m.name = rml(r.name);
            if (r.stop >= 0) {
                if (r.arrival >= 0)
                    m.arrive = rml(bookTime(r.arrival, m.arriveHalf));
                if (r.departure >= 0)
                    m.depart = rml(bookTime(r.departure, m.departHalf));
            } else if (r.kind != Sim::BookRow::Speed && r.passing >= 0) {
                m.pass = rml(bookTime(r.passing, m.passHalf));
            }
            // The running time from the last timed row (minutes, halves).
            const double comes = r.arrival >= 0 ? r.arrival : r.stop < 0 && r.kind != Sim::BookRow::Speed ? r.passing : -1;
            if (comes >= 0 && lastTime >= 0)
                m.run = rml(locale.toString(std::round((comes - lastTime) / 30.0) / 2.0, 'g', 4));
            const double leaves = r.departure >= 0 ? r.departure : comes;
            if (leaves >= 0)
                lastTime = leaves;
            lines.push_back(line);
        }
        // The track ahead's objects (what the ORTS mode has): rows of
        // their own, unless Static only.
        if (ahead != nullptr && !staticOnly) {
            const Sim::TrainPlan *plan = in != nullptr && train >= 0 && size_t(train) < in->trains.size()
                    ? &in->trains[size_t(train)] : nullptr;
            for (const Sim::AheadItem &item : ahead->items) {
                QString icon;
                switch (item.kind) {
                case Sim::AheadItem::Signal: icon = QString("lamp ") + Sim::MonitorAspectName(item.aspect); break;
                case Sim::AheadItem::Switch: icon = item.right ? "switch-right" : "switch-left"; break;
                case Sim::AheadItem::Reversal: icon = item.enabled ? "reversal on" : "reversal"; break;
                case Sim::AheadItem::Authority:
                    if (item.authority == Sim::AuthorityEnd::TrainAhead)
                        icon = "train-ahead";
                    else if (item.authority == Sim::AuthorityEnd::EndOfPath)
                        icon = "end-authority";
                    break;
                default: break;
                }
                if (icon.isEmpty())
                    continue;
                Line line;
                line.g = position + item.distance;
                line.h = 18.0f;
                BookRowModel &m = line.row;
                m.cls = "object";
                m.icon = rml(icon);
                double km = line.g / (metric ? 1000.0 : 1609.344);
                bool posts = false;
                float reading = 0.0f;
                if (plan != nullptr && part >= 0 && size_t(part) < plan->projection.size() && in->network != nullptr
                        && Sim::MilepostReading(plan->projection[size_t(part)], *in->network, front + item.distance, reading)) {
                    km = reading;
                    posts = true;
                }
                m.km = rml(locale.toString(km, 'f', 3));
                if (!posts)
                    m.cls += " km-start";
                if (item.kind == Sim::AheadItem::Signal && item.speed > 0.0f && item.aspect != Sim::MonitorAspect::Stop)
                    m.speed = rml(Sim::AheadSpeedText(item.speed, metric));
                m.name = rml(Sim::AheadDistanceText(item.distance, metric));
                lines.push_back(line);
            }
        }
        std::stable_sort(lines.begin(), lines.end(), [](const Line &a, const Line &c) { return a.g < c.g; });
        // Top to bottom; the train between the rows around its place.
        float y = 0.0f;
        for (Line &line : lines) {
            line.row.y = y;
            line.row.h = line.h;
            y += line.h;
        }
        float marker = 0.0f;
        for (size_t k = 0; k < lines.size(); ++k) {
            const float mid = lines[k].row.y + lines[k].h / 2.0f;
            if (lines[k].g <= position) {
                marker = mid;
                if (k + 1 < lines.size() && lines[k + 1].g > position) {
                    const float next = lines[k + 1].row.y + lines[k + 1].h / 2.0f;
                    const double span = lines[k + 1].g - lines[k].g;
                    marker = mid + float(span > 1e-6 ? (position - lines[k].g) / span : 0.0) * (next - mid);
                }
            }
        }
        mBookMarker = marker;
        mBookScroll = std::max(0.0f, std::min(marker - Monitor::BookRoom / 3.0f, y - Monitor::BookRoom));
        // The rows in the window (and a little around it).
        mBookRows.clear();
        for (const Line &line : lines)
            if (line.row.y + line.h >= mBookScroll - 60.0f && line.row.y <= mBookScroll + Monitor::BookRoom + 60.0f)
                mBookRows.push_back(line.row);
        mBookTitle = rml((b.number + " " + b.name.toUpper()).trimmed());
        mBookRelation = rml(b.origin.isEmpty() && b.destination.isEmpty() ? QString()
                                                                         : b.origin + " - " + b.destination);
        mStatic = staticOnly;
        mMode = mode >= 0 ? rml(modes().value(mode)) : Rml::String();
        if (handle)
            handle.DirtyAllVariables();
    }
};

Monitor::Monitor(Rml::Context &context) : d(new Data(context)) {
    d->load();
    Rml::DataModelConstructor constructor = context.CreateDataModel("monitor");
    if (!constructor)
        return;
    if (Rml::StructHandle<MarkRow> mark = constructor.RegisterStruct<MarkRow>()) {
        mark.RegisterMember("y", &MarkRow::y);
        mark.RegisterMember("h", &MarkRow::h);
        mark.RegisterMember("text", &MarkRow::text);
        mark.RegisterMember("cls", &MarkRow::cls);
    }
    constructor.RegisterArray<Rml::Vector<MarkRow>>();
    if (Rml::StructHandle<AheadRow> row = constructor.RegisterStruct<AheadRow>()) {
        row.RegisterMember("kind", &AheadRow::kind);
        row.RegisterMember("distance", &AheadRow::distance);
        row.RegisterMember("distance_text", &AheadRow::distanceText);
        row.RegisterMember("speed_text", &AheadRow::speedText);
        row.RegisterMember("aspect", &AheadRow::aspect);
        row.RegisterMember("side", &AheadRow::side);
        row.RegisterMember("text", &AheadRow::text);
    }
    constructor.RegisterArray<Rml::Vector<AheadRow>>();
    if (Rml::StructHandle<BookRowModel> row = constructor.RegisterStruct<BookRowModel>()) {
        row.RegisterMember("y", &BookRowModel::y);
        row.RegisterMember("h", &BookRowModel::h);
        row.RegisterMember("cls", &BookRowModel::cls);
        row.RegisterMember("km", &BookRowModel::km);
        row.RegisterMember("speed", &BookRowModel::speed);
        row.RegisterMember("name", &BookRowModel::name);
        row.RegisterMember("arrive", &BookRowModel::arrive);
        row.RegisterMember("depart", &BookRowModel::depart);
        row.RegisterMember("pass", &BookRowModel::pass);
        row.RegisterMember("run", &BookRowModel::run);
        row.RegisterMember("icon", &BookRowModel::icon);
        row.RegisterMember("figures", &BookRowModel::figures);
        row.RegisterMember("arrive_half", &BookRowModel::arriveHalf);
        row.RegisterMember("depart_half", &BookRowModel::departHalf);
        row.RegisterMember("pass_half", &BookRowModel::passHalf);
    }
    constructor.RegisterArray<Rml::Vector<BookRowModel>>();
    constructor.Bind("speed", &d->mSpeed);
    constructor.Bind("projected", &d->mProjected);
    constructor.Bind("limit", &d->mLimit);
    constructor.Bind("control", &d->mControl);
    constructor.Bind("gradient", &d->mGradient);
    constructor.Bind("gradient_class", &d->mGradientClass);
    constructor.Bind("milepost", &d->mMilepost);
    constructor.Bind("mode", &d->mMode);
    constructor.Bind("static_only", &d->mStatic);
    constructor.Bind("rails", &d->mRails);
    constructor.Bind("rear_red", &d->mRearRed);
    constructor.Bind("arrow", &d->mArrow);
    constructor.Bind("eye_top", &d->mEyeTop);
    constructor.Bind("markers", &d->mMarkers);
    constructor.Bind("speeds", &d->mSpeeds);
    constructor.Bind("mileposts", &d->mMileposts);
    constructor.Bind("distances", &d->mDistances);
    constructor.Bind("lamps", &d->mLamps);
    constructor.Bind("icons", &d->mIcons);
    constructor.Bind("ahead", &d->mAhead);
    constructor.Bind("book_title", &d->mBookTitle);
    constructor.Bind("book_relation", &d->mBookRelation);
    constructor.Bind("book_rows", &d->mBookRows);
    constructor.Bind("book_marker", &d->mBookMarker);
    constructor.Bind("book_scroll", &d->mBookScroll);
    d->handle = constructor.GetModelHandle();
    d->made = true;
}

Monitor::~Monitor() {
    hide();
    if (d->made)
        d->context.RemoveDataModel("monitor");
}

bool Monitor::usable() const {
    return d->made;
}

void Monitor::setDocuments(const std::vector<Rml::ElementDocument *> &documents) {
    d->documents = documents;
}

void Monitor::cycle() {
    int next = d->mode + 1;
    while (next < int(modes().size()) && d->document(next) == nullptr)
        ++next;
    d->mode = next < int(modes().size()) ? next : -1;
    d->shownRaw = nullptr;
    d->save();
    frame(d->driving);
}

void Monitor::toggleStatic() {
    d->staticOnly = !d->staticOnly;
    d->shownRaw = nullptr;
    d->save();
    frame(d->driving);
}

int Monitor::mode() const {
    return d->mode;
}

bool Monitor::staticOnly() const {
    return d->staticOnly;
}

void Monitor::frame(bool driving) {
    d->driving = driving;
    std::shared_ptr<const Sim::TrackAhead> ahead;
    const Sim::TrackAhead *raw = d->testAhead;
    bool timetable = d->testTimetable;
    if (raw == nullptr && driving) {
        Sim::SimulationController *simulation = Sim::SimulationController::instance();
        const int train = simulation->driven();
        const std::shared_ptr<const Sim::SimulationFrame> frame = simulation->frame();
        const Sim::DrivenFrame *driven = frame != nullptr && train >= 0 ? frame->drivenOf(train) : nullptr;
        if (driven != nullptr)
            ahead = driven->ahead;
        raw = ahead.get();
        const std::shared_ptr<const Sim::SimulationInput> input = simulation->input();
        timetable = input != nullptr && train >= 0 && size_t(train) < input->trains.size()
                && input->trains[size_t(train)].timetableTrain;
    }
    // The driver's timetable (task explore 09): the driven train's book and
    // place.
    if (d->mode >= 0 && modes().value(d->mode) == "book") {
        const Sim::RouteBook *book = d->testBook;
        double position = d->testPosition;
        const Sim::SimulationInput *in = nullptr;
        int train = -1, part = -1;
        double front = 0.0;
        if (book == nullptr && driving) {
            Sim::SimulationController *simulation = Sim::SimulationController::instance();
            train = simulation->driven();
            const std::shared_ptr<const Sim::SimulationInput> input = simulation->input();
            const std::shared_ptr<const Sim::SimulationFrame> frame = simulation->frame();
            in = input.get();
            if (in != nullptr && train >= 0 && size_t(train) < in->trains.size() && Game::trackDB != nullptr) {
                d->book = Sim::SharedRouteBook(*in, train, *Game::trackDB);
                book = d->book.get();
                if (frame != nullptr && size_t(train) < frame->trains.size()) {
                    part = frame->trains[size_t(train)].state.part;
                    front = frame->trains[size_t(train)].state.front;
                    position = Sim::BookDistance(*in, train, part, front);
                }
            }
        }
        const bool show = driving && book != nullptr && book->valid();
        d->showOnly(show ? d->mode : -1);
        if (!show)
            return;
        if (book == d->shownBook && std::fabs(position - d->shownPosition) < 0.5 && raw == d->shownBookAhead
                && d->shownBookStatic == d->staticOnly)
            return;
        d->shownBook = book;
        d->shownPosition = position;
        d->shownBookAhead = raw;
        d->shownBookStatic = d->staticOnly;
        d->shownAhead = ahead;
        d->showBook(*book, position, raw, in, train, part, front);
        return;
    }
    const bool show = driving && d->mode >= 0 && raw != nullptr;
    d->showOnly(show ? d->mode : -1);
    if (!show)
        return;
    const int units = int(Units::system());
    if (raw == d->shownRaw && d->shownStatic == d->staticOnly && d->shownTimetable == timetable
            && d->shownUnits == units)
        return;
    d->shownAhead = ahead;
    d->shownRaw = raw;
    d->shownStatic = d->staticOnly;
    d->shownTimetable = timetable;
    d->shownUnits = units;
    d->show(*raw, timetable);
}

void Monitor::hide() {
    d->showOnly(-1);
    d->shownAhead.reset();
    d->shownRaw = nullptr;
    d->shownBook = nullptr;
    d->book.reset();
}

QString Monitor::value(const QString &name) const {
    const auto join = [](const Rml::Vector<MarkRow> &rows) {
        QStringList out;
        for (const MarkRow &row : rows)
            out << QString::fromStdString(row.cls) + ":" + QString::fromStdString(row.text) + "@"
                    + QString::number(double(row.y) / MonitorLayout::Dp, 'f', 0);
        return out.join(" ");
    };
    if (name == "speed") return QString::fromStdString(d->mSpeed);
    if (name == "projected") return QString::fromStdString(d->mProjected);
    if (name == "limit") return QString::fromStdString(d->mLimit);
    if (name == "control") return QString::fromStdString(d->mControl);
    if (name == "gradient") return QString::fromStdString(d->mGradient);
    if (name == "gradient_class") return QString::fromStdString(d->mGradientClass);
    if (name == "milepost") return QString::fromStdString(d->mMilepost);
    if (name == "rails") return QString::fromStdString(d->mRails);
    if (name == "arrow") return QString::fromStdString(d->mArrow);
    if (name == "markers") return join(d->mMarkers);
    if (name == "speeds") return join(d->mSpeeds);
    if (name == "mileposts") return join(d->mMileposts);
    if (name == "distances") return join(d->mDistances);
    if (name == "lamps") return join(d->mLamps);
    if (name == "icons") return join(d->mIcons);
    if (name == "book") {
        QStringList out;
        for (const BookRowModel &row : d->mBookRows)
            out << QString::fromStdString(row.cls).section(' ', 0, 0) + ":" + QString::fromStdString(row.km) + ":"
                    + QString::fromStdString(row.speed) + ":" + QString::fromStdString(row.name) + ":"
                    + QString::fromStdString(row.arrive) + "/" + QString::fromStdString(row.depart) + "/"
                    + QString::fromStdString(row.pass)
                    + (row.figures.empty() ? QString() : ":" + QString::fromStdString(row.figures));
        return out.join(" | ");
    }
    if (name == "book_marker") return QString::number(double(d->mBookMarker), 'f', 1);
    if (name == "book_scroll") return QString::number(double(d->mBookScroll), 'f', 1);
    if (name == "book_title") return QString::fromStdString(d->mBookTitle);
    return QString();
}

QString Monitor::text(const QString &id) const {
    Rml::ElementDocument *doc = d->document(d->mode);
    Rml::Element *element = doc != nullptr ? doc->GetElementById(id.toStdString()) : nullptr;
    return element != nullptr ? QString::fromStdString(element->GetInnerRML()) : QString();
}

bool Monitor::shown() const {
    Rml::ElementDocument *doc = d->document(d->mode);
    return doc != nullptr && doc->IsVisible();
}

void Monitor::showAhead(const Sim::TrackAhead *ahead, bool timetable) {
    d->testAhead = ahead;
    d->testTimetable = timetable;
    d->shownRaw = nullptr;
    d->shownBook = nullptr;
}

void Monitor::showBook(const Sim::RouteBook *book, double position) {
    d->testBook = book;
    d->testPosition = position;
    d->shownBook = nullptr;
}

}
