/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/ui/UiKeys.h>
#include <RmlUi/Core/Element.h>

namespace Ui {

Rml::Input::KeyIdentifier keyIdentifier(int key) {
    using namespace Rml::Input;
    if (key >= Qt::Key_A && key <= Qt::Key_Z)
        return KeyIdentifier(KI_A + (key - Qt::Key_A));
    if (key >= Qt::Key_0 && key <= Qt::Key_9)
        return KeyIdentifier(KI_0 + (key - Qt::Key_0));
    if (key >= Qt::Key_F1 && key <= Qt::Key_F24)
        return KeyIdentifier(KI_F1 + (key - Qt::Key_F1));
    switch (key) {
    case Qt::Key_Space: return KI_SPACE;
    case Qt::Key_Return: return KI_RETURN;
    case Qt::Key_Enter: return KI_NUMPADENTER;
    case Qt::Key_Escape: return KI_ESCAPE;
    case Qt::Key_Tab:
    case Qt::Key_Backtab: return KI_TAB;
    case Qt::Key_Backspace: return KI_BACK;
    case Qt::Key_Delete: return KI_DELETE;
    case Qt::Key_Insert: return KI_INSERT;
    case Qt::Key_Home: return KI_HOME;
    case Qt::Key_End: return KI_END;
    case Qt::Key_PageUp: return KI_PRIOR;
    case Qt::Key_PageDown: return KI_NEXT;
    case Qt::Key_Left: return KI_LEFT;
    case Qt::Key_Right: return KI_RIGHT;
    case Qt::Key_Up: return KI_UP;
    case Qt::Key_Down: return KI_DOWN;
    case Qt::Key_Shift: return KI_LSHIFT;
    case Qt::Key_Control: return KI_LCONTROL;
    case Qt::Key_Alt: return KI_LMENU;
    case Qt::Key_Meta: return KI_LMETA;
    case Qt::Key_Semicolon: return KI_OEM_1;
    case Qt::Key_Plus:
    case Qt::Key_Equal: return KI_OEM_PLUS;
    case Qt::Key_Comma: return KI_OEM_COMMA;
    case Qt::Key_Minus: return KI_OEM_MINUS;
    case Qt::Key_Period: return KI_OEM_PERIOD;
    case Qt::Key_Slash: return KI_OEM_2;
    case Qt::Key_QuoteLeft: return KI_OEM_3;
    case Qt::Key_BracketLeft: return KI_OEM_4;
    case Qt::Key_Backslash: return KI_OEM_5;
    case Qt::Key_BracketRight: return KI_OEM_6;
    case Qt::Key_Apostrophe: return KI_OEM_7;
    default: return KI_UNKNOWN;
    }
}

int keyModifiers(Qt::KeyboardModifiers qt) {
    int state = 0;
    if (qt & Qt::ControlModifier)
        state |= Rml::Input::KM_CTRL;
    if (qt & Qt::ShiftModifier)
        state |= Rml::Input::KM_SHIFT;
    if (qt & Qt::AltModifier)
        state |= Rml::Input::KM_ALT;
    if (qt & Qt::MetaModifier)
        state |= Rml::Input::KM_META;
    return state;
}

bool isTextField(const Rml::Element *element) {
    if (element == nullptr)
        return false;
    const Rml::String tag = element->GetTagName();
    const Rml::String type = element->GetAttribute<Rml::String>("type", "text");
    return tag == "textarea" || (tag == "input" && (type == "text" || type == "password"));
}

bool typesText(const QString &text, Qt::KeyboardModifiers modifiers) {
    return !text.isEmpty() && text.at(0).isPrint() && !(modifiers & (Qt::ControlModifier | Qt::MetaModifier));
}

}
