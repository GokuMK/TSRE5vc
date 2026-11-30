/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef UIKEYS_H
#define UIKEYS_H

#include <RmlUi/Core/Input.h>
#include <QString>
#include <Qt>

namespace Rml {
class Element;
}

namespace Ui {

// Qt's keys as RmlUi's (the game UI's, Screen; a display's document looked
// at, task scripting 10): KI_UNKNOWN for one it has not.
Rml::Input::KeyIdentifier keyIdentifier(int key);
// Qt's modifiers as RmlUi's key modifier state.
int keyModifiers(Qt::KeyboardModifiers qt);
// Whether an element takes typed text: a textarea, an input of type text
// or password (the game UI's menus and fields, a display's document).
bool isTextField(const Rml::Element *element);
// Whether a key's text is typed into a text field: printable, without Ctrl
// or Meta (those are shortcuts).
bool typesText(const QString &text, Qt::KeyboardModifiers modifiers);

}

#endif // UIKEYS_H
