/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <explore/ExploreMultiplayer.h>
#include <explore/ExploreServerStatus.h>
#include <routeEditor/RouteEditorClient.h>
#include <routeEditor/RouteEditorGLWidget.h>
#include <settings/SettingsAccess.h>
#include <settings/SettingsManager.h>
#include <tsre/ClientInfo.h>
#include <tsre/Game.h>
#include <tsre/fileFunctions/RouteFiles.h>
#include <tsre/humans/HumanSet.h>
#include <tsre/sim/RemoteSimulationLink.h>
#include <tsre/sim/SimulationController.h>
#include <tsre/sim/SimulationFrame.h>
#include <tsre/sim/SimulationCharacters.h>
#include <tsre/sim/SimulationInput.h>
#include <tsre/sim/SimulationLink.h>
#include <tsre/tdb/TDB.h>
#include <tsre/tdb/TRitem.h>
#include <tsre/trains/Activity.h>
#include <tsre/world/Route.h>

#include <RmlUi/Core.h>
#include <QDebug>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QHash>
#include <QPointer>
#include <QSet>
#include <QRegularExpression>
#include <QTimer>
#include <algorithm>
#include <cmath>

namespace Explore {

namespace {

struct Row {
    Rml::String name;
    Rml::String note;
    // A server's: "online", "offline", "checking" or "" (not asked yet).
    Rml::String state;
};

struct TrainRow {
    Rml::String name;
    Rml::String start;
    Rml::String from;
    Rml::String to;
    Rml::String engine;
    Rml::String driver;
    bool drivable = false;
    bool waiting = false;
};

Rml::String rml(const QString &text) {
    return text.toStdString();
}

QString hhmm(int seconds) {
    if (seconds < 0)
        return QString();
    seconds = ((seconds % 86400) + 86400) % 86400;
    return QString("%1:%2").arg(seconds / 3600, 2, 10, QChar('0')).arg(seconds / 60 % 60, 2, 10, QChar('0'));
}

QString hhmmss(double time) {
    int seconds = int(std::floor(time));
    seconds = ((seconds % 86400) + 86400) % 86400;
    return QString("%1:%2:%3").arg(seconds / 3600, 2, 10, QChar('0')).arg(seconds / 60 % 60, 2, 10, QChar('0'))
            .arg(seconds % 60, 2, 10, QChar('0'));
}

// A platform item's station in the loaded track database, empty for none.
QString stationOf(int item) {
    if (Game::trackDB == nullptr || item < 0)
        return QString();
    const auto found = Game::trackDB->trackItems.find(item);
    if (found == Game::trackDB->trackItems.end() || found->second == nullptr)
        return QString();
    return found->second->stationName.trimmed();
}

}

struct Multiplayer::Data {
    explicit Data(Rml::Context &context, RouteEditorGLWidget &view) : context(context), view(view) {}

    Rml::Context &context;
    RouteEditorGLWidget &view;
    Handlers handlers;
    Rml::DataModelHandle handle;
    Rml::ElementDocument *document = nullptr;
    bool made = false;
    bool opened = false;
    bool settingsSaved = true;

    Servers servers;
    int chosen = -1;

    // The connection.
    RouteEditorClient *client = nullptr;
    enum class Phase { None, Connecting, Loading, In } phase = Phase::None;
    QElapsedTimer phaseTimer;
    int shownSeconds = -1;
    QString serverName;
    QString routeName;
    bool quadTreeWas = true;

    // The server's run as shown.
    struct Train {
        int number = -1;
        QString name;
        int start = -1;
        QString from;
        QString to;
        QString engine;
        QStringList stations;
    };
    unsigned int rowsOfRun = 0;
    QVector<Train> trains;
    int train = -1;
    bool walk = false;
    QString station;
    QElapsedTimer sinceRefresh;
    QString status;
    // The run's state for the bar.
    bool hasRun = false;
    QString why;

    // The picker: "character", "station" or none, its rows' values.
    QString picking;
    QStringList optionValues;
    QString focusWanted;
    int focusTries = 0;

    // The model.
    Rml::String mPage = "servers";
    Rml::Vector<Row> mServers;
    int mServer = -1;
    Rml::String mServerStatus;
    Rml::String mServerState;
    Rml::String mStorage = "list";
    Rml::String mCharacter;
    bool mConnected = false;
    bool mHasServer = false;
    Rml::String mStatus;
    Rml::String mTitle;
    Rml::String mRunLine;
    Rml::String mPlayers;
    bool mHasRun = false;
    Rml::Vector<TrainRow> mTrains;
    int mTrain = -1;
    bool mWalk = false;
    Rml::String mStation;
    bool mReady = false;
    bool mJoin = false;
    Rml::Vector<Row> mOptions;
    int mOption = -1;
    Rml::String mPicking;
    Rml::String mPickerTitle;

    ServerEntry *entry() {
        return chosen >= 0 && chosen < servers.entries.size() ? &servers.entries[chosen] : nullptr;
    }
    const ServerEntry *entry() const {
        return chosen >= 0 && chosen < servers.entries.size() ? &servers.entries[chosen] : nullptr;
    }

    // The servers' status (task explore 08, the user's 2026-12-02), by
    // their address: each asked when the window shows the servers, again
    // every 30 s, the chosen one every 5 s; not while connected.
    QHash<QString, ServerStatus> statuses;
    static constexpr qint64 ChosenEvery = 5000;
    static constexpr qint64 OthersEvery = 30000;

    void askStatuses(Multiplayer *self) {
        if (client != nullptr || shownById("mp-servers") == nullptr)
            return;
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        for (int i = 0; i < servers.entries.size(); ++i) {
            const QString address = servers.entries[i].address.trimmed();
            if (address.isEmpty())
                continue;
            const QString url = Servers::url(address);
            ServerStatus &known = statuses[url];
            if (known.state == ServerStatus::State::Checking)
                continue;
            if (known.checkedAt != 0 && now - known.checkedAt < (i == chosen ? ChosenEvery : OthersEvery))
                continue;
            // The last answer kept while asking again (the list does not
            // flicker).
            if (known.state == ServerStatus::State::Unknown)
                known.state = ServerStatus::State::Checking;
            known.checkedAt = now;
            asking.insert(url);
            QPointer<Multiplayer> alive(self);
            StatusProbe::ask(url, [alive, url](const ServerStatus &status) {
                if (alive)
                    alive->statusArrived(url, status);
            });
        }
    }
    QSet<QString> asking;

    const ServerStatus *statusOf(const ServerEntry &e) const {
        const auto it = statuses.constFind(Servers::url(e.address.trimmed()));
        return it == statuses.constEnd() || e.address.trimmed().isEmpty() ? nullptr : &it.value();
    }

    static QString runMode(const QString &mode) {
        if (mode == "running")
            return qtTrId("ui.explore.mp.running");
        if (mode == "runningto")
            //% "running to a time"
            return qtTrId("ui.explore.mp.running.to");
        return qtTrId("ui.explore.mp.paused");
    }

    // A row's short note: its players, or offline.
    static QString shortStatus(const ServerStatus *s) {
        if (s == nullptr || s->state == ServerStatus::State::Unknown || s->state == ServerStatus::State::Checking)
            return QStringLiteral("…");
        if (s->state == ServerStatus::State::Offline)
            //% "offline"
            return qtTrId("ui.explore.mp.status.offline.short");
        if (s->players < 0)
            //% "on"
            return qtTrId("ui.explore.mp.status.on.short");
        //% "players: %1"
        return qtTrId("ui.explore.mp.status.players.short").arg(s->players);
    }

    // The chosen server's line under its address.
    static QString longStatus(const ServerStatus *s) {
        if (s == nullptr || s->state == ServerStatus::State::Unknown || s->state == ServerStatus::State::Checking)
            //% "Asking the server…"
            return qtTrId("ui.explore.mp.status.checking");
        if (s->state == ServerStatus::State::Offline)
            //% "Off: %1"
            return qtTrId("ui.explore.mp.status.off").arg(s->why);
        if (!s->why.isEmpty())
            //% "On: %1"
            return qtTrId("ui.explore.mp.status.on").arg(s->why);
        //% "registered users only"
        const QString registered = qtTrId("ui.explore.mp.status.registered");
        QString run;
        if (s->run.isEmpty())
            //% "no run"
            run = qtTrId("ui.explore.mp.status.no.run");
        else
            //% "%1 at %2, %3"
            run = qtTrId("ui.explore.mp.status.run").arg(s->run, hhmm(s->time), runMode(s->mode));
        //% "On: %1, %2; players: %3"
        QString line = qtTrId("ui.explore.mp.status.online").arg(s->route, run).arg(s->players);
        if (s->registered)
            line += " (" + registered + ")";
        return line;
    }

    QString characterSetting() const {
        return Settings::string("core.explore.character").trimmed();
    }

    void save() {
        // Names kept unique (a name typed like another's).
        for (int i = 0; i < servers.entries.size(); ++i) {
            ServerEntry &e = servers.entries[i];
            if (e.name.trimmed().isEmpty())
                e.name = "Server";
            for (int j = 0; j < i; ++j)
                if (servers.entries[j].name.compare(e.name, Qt::CaseInsensitive) == 0) {
                    const QString was = e.name;
                    e.name.clear();
                    e.name = servers.freeName(was);
                    break;
                }
        }
        QString error;
        if (!servers.save(&error))
            qWarning().noquote() << "[explore] the servers' list was not written:" << Servers::file() << error;
    }

    // The players and what each does: drives a train (the crews), walks
    // (a character of theirs in the frame); this player "you".
    QString players() const {
        if (client == nullptr)
            return QString();
        Sim::SimulationController *simulation = Sim::SimulationController::instance();
        const std::shared_ptr<const Sim::SimulationFrame> frame = simulation->exists() ? simulation->frame() : nullptr;
        const QString me = client->username;
        QStringList names = client->clientUsersList.keys();
        if (!names.contains(me))
            names << me;
        std::sort(names.begin(), names.end(), [](const QString &a, const QString &b) {
            return a.compare(b, Qt::CaseInsensitive) < 0;
        });
        QStringList shown;
        for (const QString &name : names) {
            QString doing;
            if (simulation->exists())
                for (const Sim::Crew &crew : simulation->crews())
                    if (crew.players.contains(name)) {
                        const QString train = crew.train >= 0 && simulation->input() != nullptr
                                && crew.train < int(simulation->input()->trains.size())
                                ? simulation->input()->trains[crew.train].service : QString::number(crew.train);
                        //% "drives %1"
                        doing = qtTrId("ui.explore.mp.drives").arg(train);
                        break;
                    }
            if (doing.isEmpty() && frame != nullptr && frame->characters != nullptr)
                for (const Sim::CharacterState &c : *frame->characters)
                    if (c.owner == name && c.placed) {
                        //% "walking"
                        doing = qtTrId("ui.explore.mp.walking");
                        break;
                    }
            //% "you"
            const QString you = qtTrId("ui.explore.mp.you");
            QString text = name == me ? name + " (" + you + (doing.isEmpty() ? QString() : ", " + doing) + ")"
                                      : doing.isEmpty() ? name : name + " (" + doing + ")";
            shown << text;
        }
        //% "Players: %1"
        return qtTrId("ui.explore.mp.players").arg(shown.join(", "));
    }

    // The run's trains from its input (both kinds: an activity's and a
    // timetable's), once a run.
    void readTrains() {
        Sim::SimulationController *simulation = Sim::SimulationController::instance();
        const std::shared_ptr<const Sim::SimulationInput> in = simulation->input();
        const QString kept = train >= 0 && train < trains.size() ? trains[train].name : QString();
        trains.clear();
        train = -1;
        rowsOfRun = simulation->shownRun();
        if (in == nullptr)
            return;
        for (int i = 0; i < int(in->trains.size()); ++i) {
            const Sim::TrainPlan &plan = in->trains[i];
            Train t;
            t.number = i;
            t.name = plan.service.trimmed().isEmpty() ? QString::number(i) : plan.service.trimmed();
            t.start = plan.startTime;
            for (const Sim::StopPlan &stop : plan.stops) {
                QString name = stationOf(stop.platformItem);
                if (name.isEmpty())
                    name = stop.platform.trimmed();
                if (!name.isEmpty() && !t.stations.contains(name, Qt::CaseInsensitive))
                    t.stations << name;
            }
            if (!t.stations.isEmpty()) {
                t.from = t.stations.first();
                t.to = t.stations.last();
            }
            for (const Sim::Vehicle &vehicle : plan.vehicles)
                if (vehicle.definition != nullptr && vehicle.type() >= 4) {
                    t.engine = QFileInfo(vehicle.file).completeBaseName();
                    break;
                }
            trains << t;
        }
        // The player's first; then the trains on the track now, those to
        // start, those done (the run's time when it is first shown), each
        // by their start.
        const std::shared_ptr<const Sim::SimulationFrame> frame = simulation->frame();
        const auto group = [&frame](const Train &t) {
            if (frame != nullptr && t.number < int(frame->trains.size()) && !frame->trains[t.number].fronts.empty())
                return 0;
            return frame == nullptr || t.start > frame->time ? 1 : 2;
        };
        std::stable_sort(trains.begin(), trains.end(), [&in, &group](const Train &a, const Train &b) {
            const bool pa = in->trains[a.number].player, pb = in->trains[b.number].player;
            if (pa != pb)
                return pa;
            const int ga = group(a), gb = group(b);
            if (ga != gb)
                return ga < gb;
            return a.start < b.start;
        });
        for (int i = 0; i < trains.size(); ++i)
            if (trains[i].name == kept)
                train = i;
    }

    // The route's stations (its platforms' in the loaded track database),
    // a chosen train's stops first.
    QStringList stations() const {
        QStringList names;
        if (train >= 0 && train < trains.size())
            names = trains[train].stations;
        QStringList rest;
        if (Game::trackDB != nullptr)
            for (const auto &item : Game::trackDB->trackItems) {
                if (item.second == nullptr || item.second->type != "platformitem")
                    continue;
                const QString name = item.second->stationName.trimmed();
                if (!name.isEmpty() && !names.contains(name, Qt::CaseInsensitive)
                        && !rest.contains(name, Qt::CaseInsensitive))
                    rest << name;
            }
        std::sort(rest.begin(), rest.end(), [](const QString &a, const QString &b) {
            return a.compare(b, Qt::CaseInsensitive) < 0;
        });
        return names + rest;
    }

    // Whether the chosen train can be started, and why not.
    bool startable(QString &whyNot, bool &join) const {
        join = false;
        whyNot.clear();
        Sim::SimulationController *simulation = Sim::SimulationController::instance();
        if (phase != Phase::In || !hasRun || !simulation->exists())
            return false;
        if (walk) {
            if (station.isEmpty()) {
                //% "Choose a station."
                whyNot = qtTrId("ui.explore.mp.choose.station");
                return false;
            }
            return true;
        }
        if (train < 0 || train >= trains.size()) {
            //% "Choose a train."
            whyNot = qtTrId("ui.explore.mp.choose.train");
            return false;
        }
        const Train &t = trains[train];
        if (!simulation->drivable(t.number)) {
            //% "No engine drives this train."
            whyNot = qtTrId("ui.explore.mp.not.drivable");
            return false;
        }
        const Sim::Crew crew = simulation->crewOf(t.number);
        if (crew.train >= 0 && !crew.players.isEmpty()) {
            if (!crew.shared) {
                //% "Driven by %1; its cab is not shared."
                whyNot = qtTrId("ui.explore.mp.not.shared").arg(crew.players.join(", "));
                return false;
            }
            join = true;
        }
        const std::shared_ptr<const Sim::SimulationFrame> frame = simulation->frame();
        if (frame == nullptr || t.number >= int(frame->trains.size()) || frame->trains[t.number].fronts.empty()) {
            if (frame != nullptr && t.start <= frame->time)
                //% "Not on the track now."
                whyNot = qtTrId("ui.explore.mp.not.on.track.now");
            else
                //% "Starts at %1: not on the track yet."
                whyNot = qtTrId("ui.explore.mp.not.on.track").arg(hhmm(t.start));
            return false;
        }
        return true;
    }

    void refresh() {
        mPage = phase == Phase::In ? "run" : "servers";
        mServers.clear();
        for (const ServerEntry &e : servers.entries) {
            const ServerStatus *s = statusOf(e);
            const char *state = s == nullptr ? "" : s->state == ServerStatus::State::Online ? "online"
                    : s->state == ServerStatus::State::Offline ? "offline"
                    : s->state == ServerStatus::State::Checking ? "checking" : "";
            mServers.push_back({rml(e.name), rml(shortStatus(s)), state});
        }
        mServerStatus = rml(entry() != nullptr && client == nullptr ? longStatus(statusOf(*entry())) : QString());
        mServerState = entry() != nullptr ? mServers.empty() ? Rml::String() : mServers[size_t(chosen)].state
                                          : Rml::String();
        mServer = chosen;
        mHasServer = entry() != nullptr;
        mStorage = rml(Servers::storageName(entry() != nullptr ? entry()->storage : ServerEntry::Storage::List));
        const QString human = characterSetting();
        //% "By your name"
        const QString byName = qtTrId("ui.explore.mp.by.name");
        mCharacter = rml(human.isEmpty() ? byName : Multiplayer::humanName(human));
        mConnected = client != nullptr;
        // The run's page.
        //% "%1 · %2"
        mTitle = rml(qtTrId("ui.explore.mp.title").arg(serverName, routeName));
        Sim::SimulationController *simulation = Sim::SimulationController::instance();
        hasRun = phase == Phase::In && simulation->exists() && !simulation->controlsRun();
        mHasRun = hasRun;
        // The server's run's trains drawn (the user's report, 2026-12-11:
        // none were, their sounds played): the route draws the trains of
        // the activity chosen in it (Route::currentActivity), as the
        // editor's client chooses a server's run in its Activity Tools
        // (showServerRun); none once the run is gone (else its trains
        // would stand at their starts).
        if (phase == Phase::In && Game::currentRoute != nullptr) {
            Activity *shown = hasRun ? simulation->activity() : nullptr;
            if (Game::currentRoute->getCurrentActivity() != shown)
                Game::currentRoute->activitySelected(shown);
        }
        // Its trains once a frame places them (their order: those on the
        // track first).
        const std::shared_ptr<const Sim::SimulationFrame> placed = hasRun ? simulation->frame() : nullptr;
        if (hasRun && placed != nullptr && !placed->trains.empty() && simulation->shownRun() != rowsOfRun) {
            const bool none = trains.isEmpty();
            readTrains();
            qInfo().noquote() << QString("Explore: the server's run shown here: %1 trains").arg(trains.size());
            // The keys on the trains once they are there (the page came
            // before them, the keys on Disconnect).
            Rml::Element *focus = context.GetFocusElement();
            if (none && !trains.isEmpty() && (focus == nullptr || focus->GetId() == "mp-disconnect"
                                              || focus->GetId() == "mp-mode-drive" || focus->GetTagName() == "body"))
                focusLater("entry");
        }
        if (!hasRun && !trains.isEmpty()) {
            trains.clear();
            train = -1;
            rowsOfRun = 0;
        }
        if (hasRun) {
            Activity *act = simulation->activity();
            const QString name = act == nullptr ? QString()
                    : act->header != nullptr && !act->header->name.trimmed().isEmpty() ? act->header->name.trimmed()
                    : act->name;
            const std::shared_ptr<const Sim::SimulationFrame> frame = simulation->frame();
            //% "running"
            const QString running = qtTrId("ui.explore.mp.running");
            //% "paused"
            const QString paused = qtTrId("ui.explore.mp.paused");
            mRunLine = rml(name + " · " + (frame != nullptr ? hhmmss(frame->time) : QString()) + " · "
                           + (simulation->linkInUse() != nullptr && simulation->linkInUse()->mode() != Sim::RunMode::Paused ? running : paused));
        } else if (phase == Phase::In) {
            const Sim::RemoteSimulationLink *link = dynamic_cast<const Sim::RemoteSimulationLink *>(simulation->linkInUse());
            //% "Preparing the server's run…"
            const QString preparing = qtTrId("ui.explore.mp.preparing");
            //% "No run on the server: its console starts one."
            const QString none = qtTrId("ui.explore.mp.no.run");
            mRunLine = rml(link != nullptr && link->preparing() ? preparing : none);
        } else {
            mRunLine.clear();
        }
        mPlayers = rml(phase == Phase::In ? players() : QString());
        mTrains.clear();
        const std::shared_ptr<const Sim::SimulationFrame> frame = hasRun ? simulation->frame() : nullptr;
        for (const Train &t : trains) {
            TrainRow row;
            row.name = rml(t.name);
            row.start = rml(hhmm(t.start));
            row.from = rml(t.from);
            row.to = rml(t.to);
            row.engine = rml(t.engine);
            row.driver = rml(simulation->drivers(t.number));
            row.drivable = simulation->drivable(t.number);
            row.waiting = frame == nullptr || t.number >= int(frame->trains.size()) || frame->trains[t.number].fronts.empty();
            mTrains.push_back(row);
        }
        mTrain = train;
        mWalk = walk;
        //% "Choose a station"
        const QString noStation = qtTrId("ui.explore.mp.station.none");
        mStation = rml(station.isEmpty() ? noStation : station);
        QString whyNot;
        bool join = false;
        mReady = startable(whyNot, join);
        mJoin = join && !walk;
        why = whyNot;
        mStatus = rml(phase == Phase::In && !status.isEmpty() ? status : phase == Phase::In ? whyNot : status);
        mPicking = rml(picking);
        mOptions.clear();
        if (picking == "character") {
            //% "Your character"
            mPickerTitle = rml(qtTrId("ui.explore.mp.character.title"));
            for (const QString &file : optionValues)
                mOptions.push_back({rml(file.isEmpty() ? byName : Multiplayer::humanName(file)), rml(file)});
            mOption = std::max(0, int(optionValues.indexOf(human)));
        } else if (picking == "station") {
            //% "Station"
            mPickerTitle = rml(qtTrId("ui.explore.mp.station.title"));
            for (const QString &name : optionValues)
                mOptions.push_back({rml(name), Rml::String()});
            mOption = std::max(0, int(optionValues.indexOf(station)));
        }
        if (handle)
            handle.DirtyAllVariables();
    }

    void focusLater(const QString &what) {
        focusWanted = what;
        focusTries = 0;
    }

    Rml::Element *shownById(const QString &id) const {
        if (document == nullptr)
            return nullptr;
        Rml::ElementList found;
        document->QuerySelectorAll(found, ("#" + id).toStdString());
        for (Rml::Element *e : found)
            if (e->IsVisible(true))
                return e;
        return nullptr;
    }

    Rml::Element *shownButton(Rml::Element *parent, int n) const {
        if (parent == nullptr)
            return nullptr;
        Rml::ElementList buttons;
        parent->GetElementsByTagName(buttons, "button");
        int k = 0;
        for (Rml::Element *b : buttons) {
            if (!b->IsVisible(true))
                continue;
            if (k == n)
                return b;
            ++k;
        }
        return nullptr;
    }

    // The form's fields in order (the ones shown).
    QStringList formOrder() const {
        QStringList ids = {"mp-name", "mp-address", "mp-user", "mp-store-list", "mp-store-secrets",
                           "mp-store-none", "mp-password", "mp-secret", "mp-character", "mp-remove", "mp-connect"};
        QStringList shown;
        for (const QString &id : ids)
            if (shownById(id) != nullptr)
                shown << id;
        return shown;
    }

    void openPicker(const QString &what) {
        if (what == "character") {
            optionValues = Multiplayer::characterFilesOf();
        } else if (what == "station") {
            optionValues = stations();
            if (optionValues.isEmpty())
                return;
        } else {
            return;
        }
        picking = what;
        refresh();
        focusLater("picker");
    }

    void pickOption(int index) {
        if (index < 0 || index >= optionValues.size()) {
            closePicker();
            return;
        }
        const QString value = optionValues[index];
        const QString what = picking;
        picking.clear();
        optionValues.clear();
        if (what == "character") {
            setCharacter(value);
            focusLater("mp-character");
        } else if (what == "station") {
            station = value;
            status.clear();
            focusLater("mp-station");
        }
        refresh();
    }

    void closePicker() {
        const QString was = picking;
        picking.clear();
        optionValues.clear();
        refresh();
        focusLater(was == "character" ? "mp-character" : "mp-station");
    }

    void setCharacter(const QString &file) {
        SettingsManager &settings = SettingsManager::instance();
        if (settingsSaved) {
            QString error;
            if (!settings.setValue("core.explore.character", file, &error) || !settings.save(&error))
                qWarning().noquote() << "[explore] the character was not kept:" << error;
        } else {
            settings.setSessionValue("core.explore.character", file);
        }
    }
};

Multiplayer::Multiplayer(Rml::Context &context, RouteEditorGLWidget &view, Handlers handlers)
    : d(new Data(context, view)) {
    d->handlers = std::move(handlers);
    Rml::DataModelConstructor constructor = context.CreateDataModel("multiplayer");
    if (!constructor)
        return;
    if (auto row = constructor.RegisterStruct<Row>()) {
        row.RegisterMember("name", &Row::name);
        row.RegisterMember("note", &Row::note);
        row.RegisterMember("state", &Row::state);
    }
    constructor.RegisterArray<Rml::Vector<Row>>();
    if (auto row = constructor.RegisterStruct<TrainRow>()) {
        row.RegisterMember("name", &TrainRow::name);
        row.RegisterMember("start", &TrainRow::start);
        row.RegisterMember("from", &TrainRow::from);
        row.RegisterMember("to", &TrainRow::to);
        row.RegisterMember("engine", &TrainRow::engine);
        row.RegisterMember("driver", &TrainRow::driver);
        row.RegisterMember("drivable", &TrainRow::drivable);
        row.RegisterMember("waiting", &TrainRow::waiting);
    }
    constructor.RegisterArray<Rml::Vector<TrainRow>>();
    Data &m = *d;
    constructor.Bind("page", &m.mPage);
    constructor.Bind("servers", &m.mServers);
    constructor.Bind("server", &m.mServer);
    constructor.Bind("hasServer", &m.mHasServer);
    constructor.Bind("serverStatus", &m.mServerStatus);
    constructor.Bind("serverState", &m.mServerState);
    constructor.Bind("storage", &m.mStorage);
    constructor.Bind("character", &m.mCharacter);
    constructor.Bind("connected", &m.mConnected);
    constructor.Bind("status", &m.mStatus);
    constructor.Bind("title", &m.mTitle);
    constructor.Bind("runLine", &m.mRunLine);
    constructor.Bind("players", &m.mPlayers);
    constructor.Bind("hasRun", &m.mHasRun);
    constructor.Bind("trains", &m.mTrains);
    constructor.Bind("train", &m.mTrain);
    constructor.Bind("walk", &m.mWalk);
    constructor.Bind("stationName", &m.mStation);
    constructor.Bind("ready", &m.mReady);
    constructor.Bind("join", &m.mJoin);
    constructor.Bind("options", &m.mOptions);
    constructor.Bind("option", &m.mOption);
    constructor.Bind("picking", &m.mPicking);
    constructor.Bind("pickerTitle", &m.mPickerTitle);
    // The chosen server's fields as typed.
    for (const char *name : {"name", "address", "user", "password", "secret"}) {
        const QString field = QString::fromLatin1(name);
        constructor.BindFunc(name, [this, field](Rml::Variant &value) { value = rml(this->field(field)); },
                             [this, field](const Rml::Variant &value) {
                                 setField(field, QString::fromStdString(value.Get<Rml::String>()));
                             });
    }
    const auto index = [](const Rml::VariantList &arguments) {
        return arguments.empty() ? -1 : arguments[0].Get<int>(-1);
    };
    constructor.BindEventCallback("chooseServer", [this, index](Rml::DataModelHandle, Rml::Event &,
                                                                const Rml::VariantList &arguments) {
        const int row = index(arguments);
        if (row < 0 || row >= d->servers.entries.size() || d->client != nullptr)
            return;
        d->save();
        d->chosen = row;
        d->status.clear();
        d->refresh();
        d->focusLater("mp-connect");
    });
    constructor.BindEventCallback("addServer", [this](Rml::DataModelHandle, Rml::Event &, const Rml::VariantList &) {
        addServer();
        d->focusLater("mp-name");
    });
    constructor.BindEventCallback("removeServer", [this](Rml::DataModelHandle, Rml::Event &, const Rml::VariantList &) {
        removeServer();
    });
    constructor.BindEventCallback("setStorage", [this](Rml::DataModelHandle, Rml::Event &,
                                                       const Rml::VariantList &arguments) {
        if (!arguments.empty())
            setStorage(Servers::storageOf(QString::fromStdString(arguments[0].Get<Rml::String>())));
    });
    constructor.BindEventCallback("pick", [this](Rml::DataModelHandle, Rml::Event &,
                                                 const Rml::VariantList &arguments) {
        if (!arguments.empty())
            d->openPicker(QString::fromStdString(arguments[0].Get<Rml::String>()));
    });
    constructor.BindEventCallback("pickOption", [this, index](Rml::DataModelHandle, Rml::Event &,
                                                              const Rml::VariantList &arguments) {
        d->pickOption(index(arguments));
    });
    constructor.BindEventCallback("connect", [this](Rml::DataModelHandle, Rml::Event &, const Rml::VariantList &) {
        // After RmlUi's event: a failure may close the client at once.
        QTimer::singleShot(0, this, [this] {
            if (d->client != nullptr)
                disconnect();
            else
                connectNow();
        });
    });
    constructor.BindEventCallback("disconnect", [this](Rml::DataModelHandle, Rml::Event &, const Rml::VariantList &) {
        QTimer::singleShot(0, this, [this] { disconnect(); });
    });
    constructor.BindEventCallback("chooseTrain", [this, index](Rml::DataModelHandle, Rml::Event &,
                                                               const Rml::VariantList &arguments) {
        const int row = index(arguments);
        if (row < 0 || row >= d->trains.size())
            return;
        d->train = row;
        d->status.clear();
        if (d->walk && !d->trains[row].stations.isEmpty()
                && !d->trains[row].stations.contains(d->station, Qt::CaseInsensitive))
            d->station = d->trains[row].stations.first();
        d->refresh();
        if (d->mReady)
            d->focusLater("mp-go");
    });
    constructor.BindEventCallback("setWalk", [this](Rml::DataModelHandle, Rml::Event &,
                                                    const Rml::VariantList &arguments) {
        setWalk(!arguments.empty() && arguments[0].Get<bool>(false));
    });
    constructor.BindEventCallback("go", [this](Rml::DataModelHandle, Rml::Event &, const Rml::VariantList &) {
        go();
    });
    d->handle = constructor.GetModelHandle();
    d->made = true;
}

Multiplayer::~Multiplayer() {
    // The connection closed with the window (Exit).
    if (d->client != nullptr)
        disconnect();
    if (d->made)
        d->context.RemoveDataModel("multiplayer");
}

bool Multiplayer::usable() const {
    return d->made;
}

void Multiplayer::setDocument(Rml::ElementDocument *document) {
    d->document = document;
}

void Multiplayer::open() {
    if (!d->opened) {
        d->opened = true;
        d->servers.load();
        d->chosen = d->servers.find(d->servers.last);
        if (d->chosen < 0 && !d->servers.entries.isEmpty())
            d->chosen = 0;
    }
    d->refresh();
}

QString Multiplayer::page() const {
    return d->phase == Data::Phase::In ? QStringLiteral("run") : QStringLiteral("servers");
}

void Multiplayer::frame() {
    Data &m = *d;
    // The connection's progress in the status line.
    if (m.phase == Data::Phase::Connecting || m.phase == Data::Phase::Loading) {
        const int seconds = int(m.phaseTimer.elapsed() / 1000);
        if (seconds != m.shownSeconds) {
            m.shownSeconds = seconds;
            //% "Connecting to %1: %2 s"
            const QString connecting = qtTrId("ui.explore.mp.connecting").arg(m.serverName).arg(seconds);
            //% "Loading the route %1: %2 s"
            const QString loading = qtTrId("ui.explore.mp.loading").arg(m.routeName).arg(seconds);
            m.status = m.phase == Data::Phase::Connecting ? connecting : loading;
            m.refresh();
        }
        // The route in: its run's page.
        if (m.phase == Data::Phase::Loading && m.view.showsRoute()) {
            m.phase = Data::Phase::In;
            m.status.clear();
            qInfo().noquote() << QString("Explore: the server's route %1 in after %2 ms")
                                         .arg(m.routeName).arg(m.phaseTimer.elapsed());
            m.sinceRefresh.start();
            m.refresh();
            m.focusLater("entry");
        }
    } else if (m.phase == Data::Phase::In && (!m.sinceRefresh.isValid() || m.sinceRefresh.elapsed() >= 500)) {
        m.sinceRefresh.start();
        m.refresh();
    }
    // The servers' status while the window shows them.
    if (m.phase == Data::Phase::None)
        m.askStatuses(this);
    if (m.focusWanted.isEmpty() || m.document == nullptr)
        return;
    Rml::Element *element = nullptr;
    if (m.focusWanted == "entry") {
        element = entry();
        // The trains' rows come with the model's next update: waited for.
        if (m.phase == Data::Phase::In && !m.trains.isEmpty() && element != nullptr
                && element->GetId() == "mp-mode-drive" && m.focusTries < 5)
            element = nullptr;
    }
    else if (m.focusWanted == "picker")
        element = m.shownButton(m.shownById("mp-picker-options"), std::max(0, m.mOption));
    else
        element = m.shownById(m.focusWanted);
    if (element != nullptr) {
        element->Focus(true);
        element->ScrollIntoView(Rml::ScrollAlignment::Nearest);
        m.focusWanted.clear();
    } else if (++m.focusTries > 5) {
        m.focusWanted.clear();
    }
}

QStringList Multiplayer::serverNames() const {
    QStringList names;
    for (const ServerEntry &e : d->servers.entries)
        names << e.name;
    return names;
}

bool Multiplayer::chooseServer(const QString &name) {
    const int found = d->servers.find(name);
    if (found < 0 || d->client != nullptr)
        return false;
    d->save();
    d->chosen = found;
    d->status.clear();
    d->refresh();
    return true;
}

QString Multiplayer::chosenServer() const {
    return d->entry() != nullptr ? d->entry()->name : QString();
}

void Multiplayer::addServer() {
    if (d->client != nullptr)
        return;
    ServerEntry entry;
    //% "Server"
    entry.name = d->servers.freeName(qtTrId("ui.explore.mp.server.default"));
    d->servers.entries << entry;
    d->chosen = d->servers.entries.size() - 1;
    d->status.clear();
    d->save();
    d->refresh();
}

void Multiplayer::removeServer() {
    if (d->entry() == nullptr || d->client != nullptr)
        return;
    d->servers.entries.removeAt(d->chosen);
    d->chosen = std::min(d->chosen, int(d->servers.entries.size()) - 1);
    d->status.clear();
    d->save();
    d->refresh();
    d->focusLater(d->chosen >= 0 ? "mp-connect" : "mp-add");
}

void Multiplayer::setField(const QString &field, const QString &value) {
    ServerEntry *e = d->entry();
    if (e == nullptr || d->client != nullptr)
        return;
    if (field == "name")
        e->name = value;
    else if (field == "address")
        e->address = value.trimmed();
    else if (field == "user")
        e->user = value.trimmed();
    else if (field == "password")
        e->password = value;
    else if (field == "secret")
        e->secret = value.trimmed();
    else
        return;
    d->status.clear();
    // The list's row follows the name (the field itself is not dirtied).
    if (field == "name" && d->chosen < int(d->mServers.size())) {
        d->mServers[size_t(d->chosen)].name = rml(value);
        if (d->handle)
            d->handle.DirtyVariable("servers");
    }
    if (d->handle)
        d->handle.DirtyVariable("status");
}

QString Multiplayer::field(const QString &field) const {
    const ServerEntry *e = d->entry();
    if (e == nullptr)
        return QString();
    if (field == "name")
        return e->name;
    if (field == "address")
        return e->address;
    if (field == "user")
        return e->user;
    if (field == "password")
        return e->password;
    if (field == "secret")
        return e->secret;
    return QString();
}

void Multiplayer::setStorage(ServerEntry::Storage storage) {
    ServerEntry *e = d->entry();
    if (e == nullptr || d->client != nullptr)
        return;
    e->storage = storage;
    d->status.clear();
    d->save();
    d->refresh();
}

ServerEntry::Storage Multiplayer::storage() const {
    return d->entry() != nullptr ? d->entry()->storage : ServerEntry::Storage::List;
}

QStringList Multiplayer::characterFiles() const {
    return characterFilesOf();
}

QStringList Multiplayer::characterFilesOf() {
    QStringList files{QString()};
    Humans::HumanSet set;
    if (Humans::HumanSet::read(Humans::HumanSet::basicHumansFolder() + "/humans.dat",
                               Humans::HumanSet::basicHumansFolder(), set) && !set.empty())
        for (const Humans::HumanSet::Human &human : set.lists.front().humans)
            files << QFileInfo(human.path).fileName();
    return files;
}

bool Multiplayer::chooseCharacter(const QString &file) {
    if (!characterFilesOf().contains(file))
        return false;
    d->setCharacter(file);
    d->refresh();
    return true;
}

QString Multiplayer::character() const {
    return d->characterSetting();
}

void Multiplayer::setSettingsSaved(bool saved) {
    d->settingsSaved = saved;
}

QString Multiplayer::humanName(const QString &file) {
    // "woman2_jacket.glb": "Woman 2 (jacket)".
    const QString base = QFileInfo(file).completeBaseName();
    static const QRegularExpression form("^([A-Za-z]+)(\\d*)(?:_(.+))?$");
    const QRegularExpressionMatch match = form.match(base);
    if (!match.hasMatch())
        return base;
    QString name = match.captured(1);
    if (!name.isEmpty())
        name[0] = name[0].toUpper();
    if (!match.captured(2).isEmpty())
        name += " " + match.captured(2);
    if (!match.captured(3).isEmpty())
        name += " (" + QString(match.captured(3)).replace('_', ' ') + ")";
    return name;
}

bool Multiplayer::connectNow() {
    Data &m = *d;
    if (m.client != nullptr)
        return false;
    ServerEntry *e = m.entry();
    if (e == nullptr) {
        //% "Add a server first."
        setStatus(qtTrId("ui.explore.mp.error.no.server"));
        return false;
    }
    if (e->address.trimmed().isEmpty()) {
        //% "Type the server's address (host:port)."
        setStatus(qtTrId("ui.explore.mp.error.no.address"));
        return false;
    }
    if (e->user.trimmed().isEmpty()) {
        //% "Type your user name."
        setStatus(qtTrId("ui.explore.mp.error.no.user"));
        return false;
    }
    QString password, why;
    if (!Servers::password(*e, password, &why)) {
        setStatus(why);
        return false;
    }
    m.servers.last = e->name;
    m.save();
    // Typed for this connection only: used once (the client keeps its own
    // copy for its reconnects).
    if (e->storage == ServerEntry::Storage::None)
        e->password.clear();
    m.serverName = e->name;
    m.routeName.clear();
    // As a client started with TSRE (main.cpp): the route's quad tree.
    m.quadTreeWas = Game::useQuadTree;
    Game::useQuadTree = true;
    RouteEditorClient *client = new RouteEditorClient(Servers::url(e->address), e->user, password);
    m.client = client;
    Game::serverClient = client;
    // Closed after the client's signal (it goes on reading the message it
    // came in).
    connect(client, &RouteEditorClient::loginFailed, this, [this, client](QString message) {
        qWarning().noquote() << "Explore: the server refused or could not be reached:" << message;
        QTimer::singleShot(0, this, [this, client, message] {
            if (d->client == client)
                disconnect(message);
        });
    });
    connect(client, &RouteEditorClient::loadRoute, this, [this] {
        Data &m = *d;
        m.routeName = Game::route;
        m.phase = Data::Phase::Loading;
        m.phaseTimer.start();
        m.shownSeconds = -1;
        if (m.handlers.entered)
            m.handlers.entered(Game::route);
        if (!m.view.exploreEnterRoute(true)) {
            //% "The route %1 did not load."
            disconnect(qtTrId("ui.explore.error.route.load").arg(m.routeName));
            return;
        }
        m.refresh();
    });
    // The server serves another route now: the run goes, the route too.
    connect(client, &RouteEditorClient::routeSwitchNeeded, this, [this](QString route) {
        Data &m = *d;
        //% "The server serves the route %1 now."
        const QString why = qtTrId("ui.explore.mp.route.switched").arg(route);
        if (m.handlers.ended)
            m.handlers.ended(why);
        m.view.exploreLeaveRoute();
        Game::route = route;
        m.routeName = route;
        if (!Game::checkRemoteRoute(route)) {
            //% "The route %1 the server serves is not in this game root."
            disconnect(qtTrId("ui.explore.mp.error.no.route").arg(route));
            return;
        }
        m.phase = Data::Phase::Loading;
        m.phaseTimer.start();
        m.shownSeconds = -1;
        if (m.handlers.entered)
            m.handlers.entered(route);
        if (!m.view.exploreEnterRoute(true)) {
            disconnect(qtTrId("ui.explore.error.route.load").arg(route));
            return;
        }
        m.status = why;
        m.refresh();
    });
    // Connected again: the route read again in place; a run on goes (its
    // trains are taken again).
    connect(client, &RouteEditorClient::routeReplacing, this, [this] {
        Data &m = *d;
        //% "Connected again: the route is read again from the server; choose again."
        const QString why = qtTrId("ui.explore.mp.refreshing");
        if (m.handlers.ended)
            m.handlers.ended(why);
        m.view.dropAll();
        Sim::SimulationController::instance()->stop();
        m.status = why;
        m.refresh();
    });
    connect(client, &RouteEditorClient::connectionChanged, this, [this, client](bool, QString message) {
        Data &m = *d;
        // A kick, or a refusal after the login: no reconnect; the server's
        // own words shown (not the editor's text).
        if (m.client == client && client->state() == RouteEditorClient::State::Refused) {
            QString why = message;
            if (!client->reason().isEmpty()) {
                //% "The server disconnected you: %1"
                const QString kicked = qtTrId("ui.explore.mp.kicked").arg(client->reason());
                //% "The server refused you: %1"
                const QString refused = qtTrId("ui.explore.mp.refused").arg(client->reason());
                why = client->kicked() ? kicked : refused;
            }
            QTimer::singleShot(0, this, [this, client, why] {
                if (d->client == client)
                    disconnect(why);
            });
            return;
        }
        qInfo().noquote() << "Explore: the connection:" << message;
        // Explore's own words (the client's are the editor's: edits
        // refused): lost and trying again, or back (the route then read
        // again, the run chosen again: routeReplacing says so).
        const bool lost = client->state() != RouteEditorClient::State::Connected;
        //% "The connection to the server was lost; trying again."
        const QString lostText = qtTrId("ui.explore.mp.connection.lost");
        //% "Connected to the server again."
        const QString backText = qtTrId("ui.explore.mp.connection.back");
        const QString text = lost ? lostText : backText;
        if (lost || m.status.isEmpty())
            m.status = text;
        m.refresh();
        if (m.handlers.notice)
            m.handlers.notice(text);
    });
    connect(client, &RouteEditorClient::noticeShown, this, [this](QString message) {
        Data &m = *d;
        qInfo().noquote() << "Explore: the server's notice:" << message;
        if (m.phase != Data::Phase::In)
            m.status = message;
        m.refresh();
        if (m.handlers.notice)
            m.handlers.notice(message);
    });
    m.phase = Data::Phase::Connecting;
    m.phaseTimer.start();
    m.shownSeconds = -1;
    m.status = qtTrId("ui.explore.mp.connecting").arg(m.serverName).arg(0);
    qInfo().noquote() << "Explore: connecting to" << m.serverName << Servers::url(e->address) << "as" << e->user;
    m.refresh();
    client->connectNow();
    return true;
}

void Multiplayer::disconnect(const QString &why) {
    Data &m = *d;
    RouteEditorClient *client = m.client;
    if (client == nullptr) {
        if (!why.isEmpty())
            setStatus(why);
        return;
    }
    const bool routeEntered = m.phase == Data::Phase::Loading || m.phase == Data::Phase::In;
    m.client = nullptr;
    m.phase = Data::Phase::None;
    // A run on it goes first (its driven train given back).
    if (m.handlers.ended)
        m.handlers.ended(why);
    QObject::disconnect(client, nullptr, this, nullptr);
    // Closed, and the view's run a local session's again, now: the client
    // goes later (this may be its own signal).
    client->end();
    if (Game::serverClient == client)
        Game::serverClient = nullptr;
    client->deleteLater();
    if (routeEntered)
        m.view.exploreLeaveRoute();
    RouteFiles::clearServed();
    Game::useQuadTree = m.quadTreeWas;
    m.trains.clear();
    m.train = -1;
    m.rowsOfRun = 0;
    m.picking.clear();
    m.status = why;
    qInfo().noquote() << "Explore: disconnected from" << m.serverName << (why.isEmpty() ? QString() : ": " + why);
    m.refresh();
    m.focusLater("mp-connect");
}

bool Multiplayer::connected() const {
    return d->client != nullptr;
}

bool Multiplayer::routeIn() const {
    return d->phase == Data::Phase::In;
}

QStringList Multiplayer::trainNames() const {
    QStringList names;
    for (const Data::Train &t : d->trains)
        names << t.name;
    return names;
}

bool Multiplayer::chooseTrain(const QString &name) {
    for (int i = 0; i < d->trains.size(); ++i)
        if (d->trains[i].name == name) {
            d->train = i;
            d->status.clear();
            d->refresh();
            return true;
        }
    return false;
}

void Multiplayer::setWalk(bool on) {
    d->walk = on;
    d->status.clear();
    if (on && d->station.isEmpty()) {
        const QStringList names = d->stations();
        if (!names.isEmpty())
            d->station = names.first();
    }
    d->refresh();
}

QStringList Multiplayer::stationNames() const {
    return d->stations();
}

bool Multiplayer::chooseStation(const QString &name) {
    for (const QString &s : d->stations())
        if (s.compare(name, Qt::CaseInsensitive) == 0) {
            d->station = s;
            d->status.clear();
            d->refresh();
            return true;
        }
    return false;
}

bool Multiplayer::ready() const {
    QString why;
    bool join = false;
    return d->startable(why, join);
}

bool Multiplayer::joins() const {
    QString why;
    bool join = false;
    return d->startable(why, join) && join && !d->walk;
}

RunChoice Multiplayer::choice() const {
    RunChoice c;
    c.kind = RunChoice::Kind::Server;
    c.route = Game::route;
    c.routeName = d->routeName;
    c.walk = d->walk;
    c.station = d->station;
    if (d->train >= 0 && d->train < d->trains.size()) {
        c.serverTrain = d->trains[d->train].number;
        c.train = d->trains[d->train].name;
    }
    return c;
}

bool Multiplayer::go() {
    QString why;
    bool join = false;
    if (!d->startable(why, join)) {
        if (!why.isEmpty())
            setStatus(why);
        return false;
    }
    const RunChoice c = choice();
    d->status.clear();
    d->refresh();
    QTimer::singleShot(0, this, [this, c] {
        if (d->handlers.start)
            d->handlers.start(c);
    });
    return true;
}

void Multiplayer::refreshRun() {
    d->refresh();
}

void Multiplayer::statusArrived(const QString &url, const ServerStatus &status) {
    d->asking.remove(url);
    d->statuses[url] = status;
    d->refresh();
}

ServerStatus Multiplayer::statusOf(const QString &name) const {
    const int found = d->servers.find(name);
    const ServerStatus *s = found >= 0 ? d->statusOf(d->servers.entries[found]) : nullptr;
    return s != nullptr ? *s : ServerStatus();
}

int Multiplayer::statusesAsking() const {
    return d->asking.size();
}

QString Multiplayer::playersLine() const {
    return d->phase == Data::Phase::In ? d->players() : QString();
}

void Multiplayer::setStatus(const QString &text) {
    d->status = text;
    d->refresh();
}

QString Multiplayer::status() const {
    return QString::fromStdString(d->mStatus);
}

QString Multiplayer::text(const QString &id) const {
    Rml::Element *e = d->shownById(id);
    if (e == nullptr)
        return QString();
    if (e->GetTagName() == "input")
        return QString::fromStdString(e->GetAttribute<Rml::String>("value", ""));
    Rml::String inner;
    e->GetInnerRML(inner);
    return QString::fromStdString(inner);
}

bool Multiplayer::picking() const {
    return !d->picking.isEmpty();
}

void Multiplayer::closePicker() {
    d->closePicker();
}

Rml::Element *Multiplayer::entry() const {
    if (d->phase == Data::Phase::In) {
        Rml::Element *list = d->shownById("mp-trains");
        Rml::Element *row = d->shownButton(list, std::max(0, d->train));
        // Not Disconnect: an Enter there would close the connection.
        return row != nullptr ? row : d->shownById("mp-mode-drive");
    }
    if (d->phase != Data::Phase::None)
        return d->shownById("mp-connect");
    Rml::Element *row = d->chosen >= 0 ? d->shownButton(d->shownById("mp-servers"), d->chosen) : nullptr;
    return row != nullptr ? row : d->shownById("mp-add");
}

namespace {
bool inside(Rml::Element *element, Rml::Element *ancestor) {
    if (ancestor == nullptr)
        return false;
    for (Rml::Element *e = element; e != nullptr; e = e->GetParentNode())
        if (e == ancestor)
            return true;
    return false;
}
}

bool Multiplayer::moveAcross(Rml::Element *focus, bool right) {
    if (focus == nullptr || !d->picking.isEmpty())
        return false;
    if (d->phase == Data::Phase::In) {
        // The trains, then the bar.
        if (right && inside(focus, d->shownById("mp-trains"))) {
            Rml::Element *target = d->shownById(d->mReady ? "mp-go" : "mp-mode-drive");
            if (target != nullptr)
                target->Focus(true);
            return target != nullptr;
        }
        if (!right && focus->GetId() == "mp-mode-drive" && !d->trains.isEmpty()) {
            Rml::Element *target = entry();
            if (target != nullptr)
                target->Focus(true);
            return target != nullptr;
        }
        return false;
    }
    // The servers, then the form.
    if (right && (inside(focus, d->shownById("mp-servers")) || focus->GetId() == "mp-add")) {
        Rml::Element *target = d->shownById("mp-name");
        if (target == nullptr)
            target = d->shownById("mp-connect");
        if (target != nullptr)
            target->Focus(true);
        return target != nullptr;
    }
    // A text field keeps Left and Right for its caret.
    if (!right && inside(focus, d->shownById("mp-form")) && focus->GetTagName() != "input") {
        // Between the storages and between Remove and Connect, RmlUi's own.
        const Rml::String id = focus->GetId();
        if (id == "mp-store-secrets" || id == "mp-store-none" || id == "mp-connect")
            return false;
        Rml::Element *target = d->chosen >= 0 ? d->shownButton(d->shownById("mp-servers"), d->chosen)
                                              : d->shownById("mp-add");
        if (target != nullptr)
            target->Focus(true);
        return target != nullptr;
    }
    return false;
}

void Multiplayer::cancelFocus() {
    d->focusWanted.clear();
}

bool Multiplayer::moveUpDown(Rml::Element *focus, bool down) {
    if (focus == nullptr || !d->picking.isEmpty() || d->phase == Data::Phase::In)
        return false;
    if (!inside(focus, d->shownById("mp-form")))
        return false;
    // One row each: the storages a row, Remove and Connect a row.
    QStringList order = d->formOrder();
    const auto row = [](const QString &id) {
        if (id.startsWith("mp-store-"))
            return QStringLiteral("store");
        if (id == "mp-remove" || id == "mp-connect")
            return QStringLiteral("buttons");
        return id;
    };
    const QString id = QString::fromStdString(focus->GetId());
    const int at = order.indexOf(id);
    if (at < 0)
        return false;
    int next = at;
    do {
        next += down ? 1 : -1;
    } while (next >= 0 && next < order.size() && row(order[next]) == row(id));
    if (next < 0 || next >= order.size())
        return true;
    // Into a row: its chosen storage, or Connect.
    QString target = order[next];
    if (row(target) == "store")
        target = "mp-store-" + QString::fromStdString(d->mStorage);
    else if (row(target) == "buttons")
        target = "mp-connect";
    if (Rml::Element *e = d->shownById(target))
        e->Focus(true);
    return true;
}

}
