/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef EXPLORESERVERS_H
#define EXPLORESERVERS_H

#include <QString>
#include <QVector>

namespace Explore {

// A server the Multiplayer window remembers (task explore 08).
struct ServerEntry {
    // Where its password is (the user, 2026-12-02): kept in the list (the
    // default), read from the secrets file by a key typed here (TSRE never
    // writes that file), or typed for one connection and never written.
    enum class Storage { List, Secrets, None };
    QString name;
    // host:port, ws://... or wss://...
    QString address;
    QString user;
    Storage storage = Storage::List;
    // Storage::List: the password kept; Storage::None: the one typed for
    // this connection (in memory only).
    QString password;
    // Storage::Secrets: the secret's key.
    QString secret;
};

// The servers the Multiplayer window remembers (task explore 08): the
// profile's servers.json (format tsre-servers, version 1), beside
// explore.json; the last one connected to chosen first.
struct Servers {
    QVector<ServerEntry> entries;
    QString last;

    // Read from the file (none or unreadable: empty).
    void load();
    // Written whole; passwords of Storage::None left out.
    bool save(QString *error = nullptr) const;
    // The entry named so, -1 for none.
    int find(const QString &name) const;
    // A name no entry has: "Server", "Server 2", ...
    QString freeName(const QString &base) const;

    // The file: the profile's servers.json, unless the checks name another
    // (empty: the profile's again).
    static QString file();
    static void setFile(const QString &path);
    // A storage's name in the file ("list", "secrets", "none") and back.
    static QString storageName(ServerEntry::Storage storage);
    static ServerEntry::Storage storageOf(const QString &name);
    // The client's address: ws:// added when no scheme is given.
    static QString url(const QString &address);
    // The password to log in with; false with why when there is none to
    // have (a secret's key missing from the secrets file).
    static bool password(const ServerEntry &entry, QString &out, QString *why = nullptr);
};

}

#endif // EXPLORESERVERS_H
