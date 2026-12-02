/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef EXPLOREMULTIPLAYER_H
#define EXPLOREMULTIPLAYER_H

#include <explore/ExploreChoice.h>
#include <explore/ExploreServerStatus.h>
#include <explore/ExploreServers.h>

#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>
#include <memory>

class RouteEditorGLWidget;

namespace Rml {
class Context;
class Element;
class ElementDocument;
}

namespace Explore {

// The Multiplayer window's content (task explore 08), the RmlUi data model
// `multiplayer` of explore-menu.rml. Page "servers": the servers remembered
// (Servers), one's fields, where its password is, the player's character
// (core.explore.character), Connect. Connected (Game::serverClient, made
// here), the server's route is entered in the view behind the menu; page
// "run" then: the server's run (its name, time, players, trains and who
// drives them) and a bar: Drive or Walk, a station, Start (Join for a train
// others drive with its cab shared). Start gives the run chosen
// (RunChoice::Kind::Server) to `start`.
class Multiplayer : public QObject {
public:
    // The callbacks: a run chosen; a notice for the player (the connection
    // lost and back, the server's); the connection ended under a run (a
    // kick, a refusal, the route switched): the run must go, `why` shown.
    struct Handlers {
        std::function<void(const RunChoice &)> start;
        std::function<void(const QString &)> notice;
        std::function<void(const QString &why)> ended;
        // The server's route entered in the view (a local run of it later
        // reads its files again).
        std::function<void(const QString &route)> entered;
    };
    // The context and the view outlive it.
    Multiplayer(Rml::Context &context, RouteEditorGLWidget &view, Handlers handlers);
    ~Multiplayer() override;
    bool usable() const;
    void setDocument(Rml::ElementDocument *document);
    // Each frame: the connection's progress, the run's lines (twice a
    // second), a focus waiting for its element.
    void frame();
    // The window opened: the list read (the first time).
    void open();
    // "servers" or "run".
    QString page() const;

    // Page "servers", as the clicks and keys do (the checks too).
    QStringList serverNames() const;
    bool chooseServer(const QString &name);
    QString chosenServer() const;
    void addServer();
    void removeServer();
    // A field of the chosen server: "name", "address", "user", "password",
    // "secret".
    void setField(const QString &field, const QString &value);
    QString field(const QString &field) const;
    void setStorage(ServerEntry::Storage storage);
    ServerEntry::Storage storage() const;
    // The characters offered: "" (by the player's name) first, then the
    // basic set's humans' files; the one chosen (the setting).
    QStringList characterFiles() const;
    static QStringList characterFilesOf();
    bool chooseCharacter(const QString &file);
    QString character() const;
    // The checks keep the setting out of the profile: only for the session.
    void setSettingsSaved(bool saved);
    // A readable name of a human's file: "woman2_jacket.glb" is "Woman 2
    // (jacket)".
    static QString humanName(const QString &file);

    // Connect with the chosen server (false, why in the status, when its
    // fields are not complete); Disconnect: the client closed, the route
    // left, back on page "servers" (`why` in the status).
    bool connectNow();
    void disconnect(const QString &why = QString());
    // A client is made (connecting, loading the route, or in).
    bool connected() const;
    // The server's route is in the view.
    bool routeIn() const;

    // Page "run".
    QStringList trainNames() const;
    bool chooseTrain(const QString &name);
    void setWalk(bool on);
    QStringList stationNames() const;
    bool chooseStation(const QString &name);
    // Start can be pressed; it reads Join.
    bool ready() const;
    bool joins() const;
    RunChoice choice() const;
    bool go();
    // The runs' lines read again now (the checks: not twice a second).
    void refreshRun();
    // The players and what each does ("Players: jan (drives 1051), ola
    // (walking), ana (you)"); empty when not connected.
    QString playersLine() const;
    // The servers' status (the user's 2026-12-02): asked while the window
    // shows the servers (each every 30 s, the chosen one every 5 s); a
    // server's as last answered (Unknown before); how many are asked now.
    void statusArrived(const QString &url, const ServerStatus &status);
    ServerStatus statusOf(const QString &name) const;
    int statusesAsking() const;

    void setStatus(const QString &text);
    QString status() const;
    // An element's text by id, as the document shows it (a text field's
    // value); empty for none.
    QString text(const QString &id) const;
    // The picker (the character, the station) open; closed.
    bool picking() const;
    void closePicker();
    // The element focused when the window is entered: the chosen server,
    // else Add; on page "run" the chosen train, else the first.
    Rml::Element *entry() const;
    // Left or Right from the focused element (the servers' list and the
    // form; the trains and the bar): false when it is not one to move.
    bool moveAcross(Rml::Element *focus, bool right);
    // Up or Down in the form (its fields in order, text fields too); false
    // for any other.
    bool moveUpDown(Rml::Element *focus, bool down);
    // A focus asked for and not given yet dropped (the keys went to the
    // menu).
    void cancelFocus();

private:
    struct Data;
    std::unique_ptr<Data> d;
};

}

#endif // EXPLOREMULTIPLAYER_H
