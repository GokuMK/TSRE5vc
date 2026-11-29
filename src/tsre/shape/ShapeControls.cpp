/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/shape/ShapeControls.h>
#include <tsre/fileFunctions/ContentPath.h>
#include <tsre/shape/SFileDocument.h>
#include <QFileInfo>

namespace ShapeControls {

QVector<Alias> read(const SFileDetail::Node &shape, QStringList *problems) {
    QVector<Alias> aliases;
    for (const SFileDetail::Node line : shape.children("esd_tsrecontrolalias")) {
        Alias alias;
        alias.name = line.scalar(0).trimmed();
        alias.part = line.scalar(1).trimmed();
        alias.control = line.scalar(2).trimmed();
        if (alias.name.isEmpty() || alias.part.isEmpty()) {
            if (problems != nullptr)
                //% "ESD_TSREControlAlias ( %1 ) left out: it needs a name and a part"
                *problems << qtTrId("shapecontrols.alias.incomplete").arg(alias.name);
            continue;
        }
        aliases.push_back(alias);
    }
    return aliases;
}

QVector<Alias> read(const QString &shapePath, QStringList *problems) {
    const QString path = ContentPath::withExtension(shapePath, "sd");
    if (!QFileInfo::exists(path))
        return {};
    SFileDetail::Document document;
    if (!document.read(path))
        return {};
    return read(document.root, problems);
}

bool displayKey(const QString &name, QString &display, QString &key) {
    const int dot = name.indexOf(QLatin1Char('.'));
    if (dot <= 0 || dot + 1 >= name.size())
        return false;
    display = name.left(dot);
    key = name.mid(dot + 1);
    return true;
}

}
