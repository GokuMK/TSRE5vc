/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef EXPLORESERVERSTATUS_H
#define EXPLORESERVERSTATUS_H

#include <QObject>
#include <QString>
#include <functional>

class QTimer;
class QWebSocket;

namespace Explore {

// A server's status as its answer before a login gave it (task explore 08,
// the user's 2026-12-02: the Multiplayer window shows whether a server is
// on, its run, its players).
struct ServerStatus {
    enum class State { Unknown, Checking, Online, Offline };
    State state = State::Unknown;
    // Offline: why (no answer, refused the connection); Online with
    // another protocol or no status (an older TSRE): what it said.
    QString why;
    bool sameProtocol = true;
    bool answered = false;
    QString tsre;
    QString route;
    // The run: its name and file, "running", "paused" or "runningto", its
    // time (seconds after midnight); none: empty `run`.
    QString run;
    QString file;
    QString mode;
    int time = -1;
    int players = -1;
    // Registered users only ("file"), or anyone.
    bool registered = false;
    // When it was last asked (ms since the epoch), 0 never.
    qint64 checkedAt = 0;
};

// One status asked (task explore 08): a connection, `status ( protocol (
// N ) )`, the server's server_status read, the connection closed; offline
// after `timeoutMs` without an answer. A few hundred bytes each way, no
// login. Deletes itself after `done`.
class StatusProbe : public QObject {
public:
    static void ask(const QString &url, std::function<void(const ServerStatus &)> done, int timeoutMs = 4000);
    // The status of a server_status record's text (the checks).
    static ServerStatus read(const QByteArray &message);

private:
    StatusProbe(const QString &url, std::function<void(const ServerStatus &)> done, int timeoutMs);
    void finish(const ServerStatus &status);
    QWebSocket *socket = nullptr;
    QTimer *timer = nullptr;
    std::function<void(const ServerStatus &)> done;
    bool finished = false;
};

}

#endif // EXPLORESERVERSTATUS_H
