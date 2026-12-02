/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <explore/ExploreServerStatus.h>
#include <tsre/fileFunctions/FileBuffer.h>
#include <tsre/fileFunctions/NetworkMessage.h>
#include <tsre/fileFunctions/ParserX.h>

#include <QDateTime>
#include <QSslConfiguration>
#include <QTimer>
#include <QUrl>
#include <QtWebSockets/QWebSocket>
#include <memory>

namespace Explore {

void StatusProbe::ask(const QString &url, std::function<void(const ServerStatus &)> done, int timeoutMs) {
    new StatusProbe(url, std::move(done), timeoutMs);
}

StatusProbe::StatusProbe(const QString &url, std::function<void(const ServerStatus &)> done, int timeoutMs)
    : done(std::move(done)) {
    socket = new QWebSocket(QString(), QWebSocketProtocol::VersionLatest, this);
#if QT_CONFIG(ssl)
    // As the client's (RouteEditorClient): a test's or a private proxy's
    // certificate trusted besides the system's.
    const QString authority = qEnvironmentVariable("TSRE_SERVER_TLS_CA");
    if (url.startsWith("wss://") && !authority.isEmpty()) {
        QSslConfiguration configuration = QSslConfiguration::defaultConfiguration();
        configuration.addCaCertificates(authority);
        socket->setSslConfiguration(configuration);
    }
#endif
    timer = new QTimer(this);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, this, [this] {
        ServerStatus status;
        status.state = ServerStatus::State::Offline;
        //% "No answer."
        status.why = qtTrId("ui.explore.mp.status.no.answer");
        finish(status);
    });
    connect(socket, &QWebSocket::connected, this, [this] {
        socket->sendBinaryMessage(NetworkMessage::frame(
                NetworkMessage::utf16("status ( protocol ( " + QString::number(NetworkMessage::Protocol) + " ) )\n"), 1));
    });
    connect(socket, &QWebSocket::binaryMessageReceived, this, [this](const QByteArray &message) {
        finish(read(message));
    });
    connect(socket, &QWebSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        ServerStatus status;
        status.state = ServerStatus::State::Offline;
        status.why = socket->errorString();
        finish(status);
    });
    // Closed before it answered: on, but no status (a server that does not
    // know the record would have said so first).
    connect(socket, &QWebSocket::disconnected, this, [this] {
        ServerStatus status;
        status.state = ServerStatus::State::Offline;
        //% "The connection closed without an answer."
        status.why = qtTrId("ui.explore.mp.status.closed");
        finish(status);
    });
    timer->start(timeoutMs);
    socket->open(QUrl(url));
}

ServerStatus StatusProbe::read(const QByteArray &message) {
    ServerStatus status;
    status.state = ServerStatus::State::Online;
    status.answered = true;
    NetworkMessage::Frame frame;
    QString error;
    const NetworkMessage::Read result = NetworkMessage::readFrame(message, 1024 * 1024, frame, &error);
    if (result == NetworkMessage::Read::OtherProtocol || result == NetworkMessage::Read::NotFrame) {
        status.sameProtocol = false;
        //% "Another TSRE version (%1)."
        status.why = qtTrId("ui.explore.mp.status.other.version").arg(error);
        return status;
    }
    if (result != NetworkMessage::Read::Ok || frame.kind != NetworkMessage::Text) {
        status.why = error;
        return status;
    }
    std::unique_ptr<FileBuffer> data(NetworkMessage::buffer(frame.payload));
    data->skipBOM();
    bool found = false;
    QString sh;
    while (!(sh = ParserX::NextTokenInside(data.get()).toLower()).isEmpty()) {
        if (sh == "server_status") {
            found = true;
            QString field;
            while (!(field = ParserX::NextTokenInside(data.get()).toLower()).isEmpty()) {
                if (field == "protocol")
                    status.sameProtocol = int(ParserX::GetNumber(data.get())) == NetworkMessage::Protocol;
                else if (field == "tsre")
                    status.tsre = ParserX::GetStringInside(data.get());
                else if (field == "route")
                    status.route = ParserX::GetStringInside(data.get());
                else if (field == "players")
                    status.players = int(ParserX::GetNumber(data.get()));
                else if (field == "users")
                    status.registered = ParserX::GetStringInside(data.get()).trimmed() == "file";
                else if (field == "run")
                    status.run = ParserX::GetStringInside(data.get());
                else if (field == "file")
                    status.file = ParserX::GetStringInside(data.get());
                else if (field == "mode")
                    status.mode = ParserX::GetStringInside(data.get()).trimmed();
                else if (field == "time")
                    status.time = int(ParserX::GetNumber(data.get()));
                ParserX::SkipToken(data.get());
            }
        } else if (sh == "refused") {
            // A TSRE before the status record: on, nothing more known.
            //% "On; an older TSRE that tells no status."
            status.why = qtTrId("ui.explore.mp.status.older");
            found = true;
        }
        ParserX::SkipToken(data.get());
    }
    if (!found)
        status.why = qtTrId("ui.explore.mp.status.older");
    return status;
}

void StatusProbe::finish(const ServerStatus &status) {
    if (finished)
        return;
    finished = true;
    timer->stop();
    ServerStatus out = status;
    out.checkedAt = QDateTime::currentMSecsSinceEpoch();
    QObject::disconnect(socket, nullptr, this, nullptr);
    socket->abort();
    if (done)
        done(out);
    deleteLater();
}

}
