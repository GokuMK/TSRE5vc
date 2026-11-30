/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef SHAPECONTROLS_H
#define SHAPECONTROLS_H

#include <QString>
#include <QStringList>
#include <QVector>

class FileBuffer;
namespace SFileDetail {
struct Node;
}

// A cab shape's names for its controls (task scripting 07, design 4): its
// .sd's ESD_TSREControlAlias ( <name> <part> [<control>] ) lines, plain words
// in the shape block. The part is the model's own (an .e3d submodel, an S
// file's matrix, a glTF node); the cab takes the control using it. The
// control, as the cab's description names it (a .mmd label, a .cvf
// TYPE:order), is a check: the line applies only where that control uses
// that part. A name `<display>.<key>` is a display's key (the display named
// so, ESD_TSREDisplay's Name).
namespace ShapeControls {

struct Alias {
    QString name;
    QString part;
    QString control;
};

// The lines of a parsed .sd's shape block; one without a name or a part
// left out, why into `problems`. Read with the shape's other .sd blocks
// (ShapeMetadata, SFileLegacy: ComplexShape::controlAliases), never again.
QVector<Alias> read(const SFileDetail::Node &shape, QStringList *problems = nullptr);
// One line's words read by tokens (ParserX, the line's name read: the
// legacy S file reader's); false, why into `problems`, for one without a
// name or a part.
bool readLine(FileBuffer *data, Alias &alias, QStringList *problems = nullptr);

// A display's key: `name` split at its first dot into the display's name and
// the key; false for a name without one (TSRE's own names: windowLeft ...).
bool displayKey(const QString &name, QString &display, QString &key);

}

#endif // SHAPECONTROLS_H
