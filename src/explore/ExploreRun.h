/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef EXPLORERUN_H
#define EXPLORERUN_H

#include <explore/ExploreChoice.h>

#include <QObject>
#include <QString>
#include <functional>
#include <memory>

class Activity;
class RouteEditorGLWidget;

namespace Explore {
class Monitor;
class Wait;
}

namespace Ui {
class Screen;
}

namespace Explore {

// A run of explore mode (task explore 02): the route chosen loaded behind a
// loading screen, its activity (an activity, a timetable set with the
// player's train, or a new one in memory for exploring), the day, season
// and weather, and the player's train driven from its start, the camera in
// its cab (SimulationController::playDriving). Esc in it shows the game
// menu (appdata/<version>/ui/explore-game.rml): Resume, Wait (walking, task
// explore 06), Main menu, Exit. T while walking opens the wait (Wait). F4
// while driving shows the track monitor (Monitor, task explore 07).
class Run : public QObject {
public:
    enum class State { None, Loading, Running };

    // `menu`: the main menu back (a run left, or one that did not start,
    // with why); `exit` quits explore mode. The view outlives it.
    Run(RouteEditorGLWidget &view, std::function<void(const QString &why)> menu, std::function<void()> exit);
    ~Run() override;

    // Each frame, before the screen's update: the documents, the load once
    // the loading screen was drawn.
    void frame(Ui::Screen &screen);
    // The run chosen: the loading screen now, the route at the next frames.
    // A server's run (task explore 08): its route in already; Drive or
    // Join the chosen train, or walk at the station, the run going on.
    void start(const RunChoice &choice);
    // The run left (Main menu): the simulation stopped, the route left. A
    // server's: its train given back, the character let go; the route
    // stays (the Multiplayer window leaves it with the connection).
    void leave();
    // A server's run (task explore 08): the game menu's Leave (the
    // connection closed after the run), and its players' line.
    void setServerHandlers(std::function<void()> leave, std::function<QString()> players);
    bool onServer() const;
    // A line at the top of the view for a while (the connection's news);
    // only while a run is on.
    void notice(const QString &text);
    QString noticeShown() const;
    // A route entered elsewhere (the server's): a local run of it reads its
    // files again.
    void routeEnteredElsewhere(const QString &route);
    State state() const { return now; }
    // Running, its train on the track (the loading screen gone); walking,
    // the character on its platform.
    bool onTrack() const;
    const RunChoice &choice() const { return chosen; }
    // The run's activity, null without a run.
    Activity *activity() const { return running; }

    // The game menu (the screen's menu handler while a run is on).
    bool showGameMenu();
    bool gameMenuShown() const;
    // An element of the game menu clicked (the checks).
    bool click(const QString &id);
    // The wait (task explore 06): while walking (the player's character on
    // foot or in a car, no train driven), its dialog opened; false when it
    // cannot be. The wait itself, null before the documents loaded.
    bool canWait() const;
    bool openWait();
    Wait *wait() const;
    // The track monitor (task explore 07): while a train is driven, F4 its
    // next mode, Shift+F4 Static only; false when not driving. The monitor
    // itself, null before the documents loaded.
    bool driving() const;
    bool monitorKey(bool shift);
    Monitor *monitor() const;

private:
    struct Data;
    RouteEditorGLWidget &view;
    std::unique_ptr<Data> d;
    std::function<void(const QString &)> menuBack;
    std::function<void()> exitHandler;
    State now = State::None;
    RunChoice chosen;
    Activity *running = nullptr;

    void load();
    bool loadDocuments();
    void showLoading();
    // The line under the route's name: the seconds the run has been
    // prepared (-1: none).
    void setLoadingStatus(int seconds);
    void hideLoading();
    void fail(const QString &why);
    Activity *prepareActivity(QString &why);
    // Walking (task explore 04): the run started paused, the platform found,
    // the run on to its start; each frame then until the character stands.
    bool startWalking(Activity *activity, QString &why);
    void walkFrame();
    // A server's run (task explore 08).
    void startOnServer();
};

}

#endif // EXPLORERUN_H
