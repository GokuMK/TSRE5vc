/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <explore/ExploreServers.h>
#include <settings/SettingsManager.h>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace Explore {

namespace {

QString &fileOverride() {
    static QString path;
    return path;
}

}

QString Servers::file() {
    if (!fileOverride().isEmpty())
        return fileOverride();
    return QDir(SettingsManager::instance().profileDirectory()).filePath("servers.json");
}

void Servers::setFile(const QString &path) {
    fileOverride() = path;
}

QString Servers::storageName(ServerEntry::Storage storage) {
    switch (storage) {
    case ServerEntry::Storage::Secrets:
        return QStringLiteral("secrets");
    case ServerEntry::Storage::None:
        return QStringLiteral("none");
    case ServerEntry::Storage::List:
        break;
    }
    return QStringLiteral("list");
}

ServerEntry::Storage Servers::storageOf(const QString &name) {
    if (name == QLatin1String("secrets"))
        return ServerEntry::Storage::Secrets;
    if (name == QLatin1String("none"))
        return ServerEntry::Storage::None;
    return ServerEntry::Storage::List;
}

QString Servers::url(const QString &address) {
    const QString trimmed = address.trimmed();
    if (trimmed.startsWith("ws://", Qt::CaseInsensitive) || trimmed.startsWith("wss://", Qt::CaseInsensitive))
        return trimmed;
    return "ws://" + trimmed;
}

bool Servers::password(const ServerEntry &entry, QString &out, QString *why) {
    out.clear();
    if (entry.storage != ServerEntry::Storage::Secrets) {
        out = entry.password;
        return true;
    }
    const QString key = entry.secret.trimmed();
    if (key.isEmpty()) {
        if (why != nullptr)
            //% "Type the key of the password's secret in the secrets file."
            *why = qtTrId("ui.explore.mp.error.no.secret.key");
        return false;
    }
    out = SettingsManager::instance().secretValue(key);
    if (out.isEmpty()) {
        if (why != nullptr)
            //% "No secret %1 in the secrets file."
            *why = qtTrId("ui.explore.mp.error.no.secret").arg(key);
        return false;
    }
    return true;
}

void Servers::load() {
    entries.clear();
    last.clear();
    QFile in(file());
    if (!in.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(in.readAll()).object();
    if (root.value("format").toString() != QLatin1String("tsre-servers"))
        return;
    last = root.value("last").toString();
    for (const QJsonValue &value : root.value("servers").toArray()) {
        const QJsonObject o = value.toObject();
        ServerEntry entry;
        entry.name = o.value("name").toString();
        if (entry.name.trimmed().isEmpty() || find(entry.name) >= 0)
            continue;
        entry.address = o.value("address").toString();
        entry.user = o.value("user").toString();
        entry.storage = storageOf(o.value("storage").toString());
        if (entry.storage == ServerEntry::Storage::List)
            entry.password = o.value("password").toString();
        if (entry.storage == ServerEntry::Storage::Secrets)
            entry.secret = o.value("secret").toString();
        entries << entry;
    }
}

bool Servers::save(QString *error) const {
    QJsonArray list;
    for (const ServerEntry &entry : entries) {
        QJsonObject o;
        o["name"] = entry.name;
        o["address"] = entry.address;
        o["user"] = entry.user;
        o["storage"] = storageName(entry.storage);
        if (entry.storage == ServerEntry::Storage::List)
            o["password"] = entry.password;
        if (entry.storage == ServerEntry::Storage::Secrets)
            o["secret"] = entry.secret;
        list << o;
    }
    QJsonObject root;
    root["format"] = "tsre-servers";
    root["schemaVersion"] = 1;
    root["last"] = last;
    root["servers"] = list;
    QSaveFile out(file());
    if (!out.open(QIODevice::WriteOnly)) {
        if (error != nullptr)
            *error = out.errorString();
        return false;
    }
    out.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!out.commit()) {
        if (error != nullptr)
            *error = out.errorString();
        return false;
    }
    return true;
}

int Servers::find(const QString &name) const {
    for (int i = 0; i < entries.size(); ++i)
        if (entries[i].name.compare(name, Qt::CaseInsensitive) == 0)
            return i;
    return -1;
}

QString Servers::freeName(const QString &base) const {
    if (find(base) < 0)
        return base;
    for (int i = 2; i < 1000; ++i) {
        const QString name = base + " " + QString::number(i);
        if (find(name) < 0)
            return name;
    }
    return base;
}

}
