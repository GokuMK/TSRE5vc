/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/ui/UiDocumentFunctions.h>
#include <utility>
#include <vector>
#include <lua.h>

#include <QDate>
#include <QLocale>
#include <QPair>
#include <QStringList>
#include <QTime>
#include <QVector>
#include <RmlUi/Core.h>
#include <cmath>
#include <string>

namespace Ui {

namespace {

constexpr int Day = 86400;

QString text(const Rml::Variant &value) {
    return QString::fromStdString(value.Get<Rml::String>()).trimmed();
}

Rml::Variant textVariant(const QString &value) {
    return Rml::Variant(value.toStdString());
}

// No value, or empty text: a field the train has not.
bool isEmpty(const Rml::Variant &value) {
    return value.GetType() == Rml::Variant::NONE || (value.GetType() == Rml::Variant::STRING && text(value).isEmpty());
}

// Empty text and a warning, the document's message for its author.
Rml::Variant wrong(const char *function, const QString &why) {
    Rml::Log::Message(Rml::Log::LT_WARNING, "%s: %s", function, why.toStdString().c_str());
    return Rml::Variant(Rml::String());
}

// A time: "H:mm" or "H:mm:ss" text, or seconds after midnight; -1 none.
// `withSeconds`: its text had them.
int secondsOf(const Rml::Variant &value, bool *withSeconds = nullptr) {
    if (withSeconds != nullptr)
        *withSeconds = false;
    if (value.GetType() == Rml::Variant::STRING) {
        const QString t = text(value);
        QTime time = QTime::fromString(t, "H:mm:ss");
        if (time.isValid()) {
            if (withSeconds != nullptr)
                *withSeconds = true;
        } else {
            time = QTime::fromString(t, "H:mm");
        }
        return time.isValid() ? time.msecsSinceStartOfDay() / 1000 : -1;
    }
    double number = 0.0;
    if (value.GetType() == Rml::Variant::NONE || value.GetType() == Rml::Variant::BOOL || !value.GetInto(number))
        return -1;
    return ((int(std::floor(number)) % Day) + Day) % Day;
}

QString timeText(int seconds, bool withSeconds) {
    return QTime::fromMSecsSinceStartOfDay(seconds * 1000).toString(withSeconds ? "HH:mm:ss" : "HH:mm");
}

// The segments a seven-segment display lights for a character (a the top,
// b upper right, c lower right, d the bottom, e lower left, f upper left, g
// the middle): digits, '-', '_' and the letters it can show, in the case
// they are shown in (the other case where only one exists); none for a
// space or a character it cannot show.
const char *segmentsOf(QChar character) {
    switch (character.unicode()) {
    case '0': case 'O': return "abcdef";
    case '1': return "bc";
    case '2': return "abdeg";
    case '3': return "abcdg";
    case '4': return "bcfg";
    case '5': case 'S': case 's': return "acdfg";
    case '6': return "acdefg";
    case '7': return "abc";
    case '8': return "abcdefg";
    case '9': return "abcdfg";
    case '-': return "g";
    case '_': return "d";
    case 'A': case 'a': return "abcefg";
    case 'b': case 'B': return "cdefg";
    case 'C': return "adef";
    case 'c': return "deg";
    case 'd': case 'D': return "bcdeg";
    case 'E': case 'e': return "adefg";
    case 'F': case 'f': return "aefg";
    case 'G': case 'g': return "acdef";
    case 'H': return "bcefg";
    case 'h': return "cefg";
    case 'I': return "ef";
    case 'i': return "c";
    case 'J': case 'j': return "bcde";
    case 'L': case 'l': return "def";
    case 'n': case 'N': return "ceg";
    case 'o': return "cdeg";
    case 'P': case 'p': return "abefg";
    case 'q': case 'Q': return "abcfg";
    case 'r': case 'R': return "eg";
    case 't': case 'T': return "defg";
    case 'U': return "bcdef";
    case 'u': return "cde";
    case 'y': case 'Y': return "bcdfg";
    default: return "";
    }
}

// The functions, each as RmlUi takes it (a data model's transform) and as
// documents' Lua calls it (the module tsre.document).
using Function = Rml::Variant (*)(const Rml::VariantList &);
const std::vector<std::pair<const char *, Function>> &functions() {
    static const std::vector<std::pair<const char *, Function>> list = [] {
        std::vector<std::pair<const char *, Function>> out;
        const auto add = [&out](const char *name, Function function) { out.emplace_back(name, function); };
        // A time in a Qt time pattern: {{ row.time | format_time('h:mm AP') }}.
        add("format_time", [](const Rml::VariantList &a) -> Rml::Variant {
            if (a.size() != 2)
                return wrong("format_time", "a time and a pattern, as row.time | format_time('h:mm AP')");
            if (isEmpty(a[0]))
                return Rml::Variant(Rml::String());
            const int seconds = secondsOf(a[0]);
            if (seconds < 0)
                return wrong("format_time", "not a time: " + text(a[0]));
            return textVariant(QTime::fromMSecsSinceStartOfDay(seconds * 1000).toString(text(a[1])));
        });
        // The date (yyyy-MM-dd) in a Qt date pattern, names of days and months
        // in a language (English without one): {{ date | format_date('dddd', 'pl') }}.
        add("format_date", [](const Rml::VariantList &a) -> Rml::Variant {
            if (a.size() != 2 && a.size() != 3)
                return wrong("format_date", "a date, a pattern and perhaps a language, as date | format_date('dd.MM.yyyy')");
            if (isEmpty(a[0]))
                return Rml::Variant(Rml::String());
            const QDate date = QDate::fromString(text(a[0]), Qt::ISODate);
            if (!date.isValid())
                return wrong("format_date", "not a date (yyyy-MM-dd): " + text(a[0]));
            const QLocale locale = a.size() == 3 ? QLocale(text(a[2])) : QLocale::c();
            return textVariant(locale.toString(date, text(a[1])));
        });
        // Filled on the left to a width ('0' by default): {{ day | pad(2) }}.
        add("pad", [](const Rml::VariantList &a) -> Rml::Variant {
            int width = 0;
            if ((a.size() != 2 && a.size() != 3) || !a[1].GetInto(width) || width < 0)
                return wrong("pad", "a value and a width, as day | pad(2)");
            if (isEmpty(a[0]))
                return Rml::Variant(Rml::String());
            const QString fill = a.size() == 3 ? text(a[2]) : QString("0");
            return textVariant(text(a[0]).rightJustified(width, fill.isEmpty() ? QChar(' ') : fill.front()));
        });
        // Its own text where it has one, else the default: {{ row.platform | default('-') }}.
        add("default", [](const Rml::VariantList &a) -> Rml::Variant {
            if (a.size() != 2)
                return wrong("default", "a value and its default, as row.platform | default('-')");
            return isEmpty(a[0]) ? a[1] : a[0];
        });
        // Words separated by spaces hold a word (task scripting 03: a car's
        // tags): {{ car.tags | has('bike') }}, a data-if's condition.
        add("has", [](const Rml::VariantList &a) -> Rml::Variant {
            if (a.size() != 2)
                return wrong("has", "words and a word, as car.tags | has('bike')");
            return Rml::Variant(text(a[0]).split(' ', Qt::SkipEmptyParts).contains(text(a[1])));
        });
        // The time n minutes later (an empty n none), past midnight too:
        // {{ row.time | add_minutes(row.delay) }}.
        add("add_minutes", [](const Rml::VariantList &a) -> Rml::Variant {
            if (a.size() != 2)
                return wrong("add_minutes", "a time and minutes, as row.time | add_minutes(row.delay)");
            if (isEmpty(a[0]))
                return Rml::Variant(Rml::String());
            bool withSeconds = false;
            const int seconds = secondsOf(a[0], &withSeconds);
            if (seconds < 0)
                return wrong("add_minutes", "not a time: " + text(a[0]));
            double minutes = 0.0;
            if (!isEmpty(a[1]) && !a[1].GetInto(minutes))
                return wrong("add_minutes", "not minutes: " + text(a[1]));
            const int later = seconds + int(std::lround(minutes * 60.0));
            return textVariant(timeText(((later % Day) + Day) % Day, withSeconds));
        });
        // Whole minutes from the clock (seconds after midnight) to a time
        // (negative once it passed; the nearer way round midnight), rounded
        // down, or up with 'up': {{ row.time | minutes_until(clock) }}.
        add("minutes_until", [](const Rml::VariantList &a) -> Rml::Variant {
            if (a.size() != 2 && !(a.size() == 3 && (text(a[2]) == "up" || text(a[2]) == "down")))
                return wrong("minutes_until", "a time, the clock and perhaps 'up', as row.time | minutes_until(clock)");
            if (isEmpty(a[0]))
                return Rml::Variant(Rml::String());
            const int seconds = secondsOf(a[0]);
            const int now = secondsOf(a[1]);
            if (seconds < 0 || now < 0)
                return wrong("minutes_until", "not a time: " + text(seconds < 0 ? a[0] : a[1]));
            int until = seconds - now;
            if (until > Day / 2)
                until -= Day;
            else if (until <= -Day / 2)
                until += Day;
            // Down by default; 'up' as MaSzyna's terminals count (a
            // departure 30 s away: 1 minute).
            const bool up = a.size() == 3 && text(a[2]) == "up";
            return Rml::Variant(int(up ? std::ceil(until / 60.0) : std::floor(until / 60.0)));
        });
        // The time left from the clock to a time as H:MM:SS (task scripting 08:
        // a terminal's countdown to its train's departure), the nearer way round
        // midnight; empty once it passed: {{ train.departs | countdown(clock) }}.
        add("countdown", [](const Rml::VariantList &a) -> Rml::Variant {
            if (a.size() != 2)
                return wrong("countdown", "a time and the clock, as train.departs | countdown(clock)");
            if (isEmpty(a[0]))
                return Rml::Variant(Rml::String());
            const int seconds = secondsOf(a[0]);
            double now = 0.0;
            if (seconds < 0 || a[1].GetType() == Rml::Variant::STRING || !a[1].GetInto(now))
                return wrong("countdown", "not a time: " + text(seconds < 0 ? a[0] : a[1]));
            double until = seconds - now;
            if (until > Day / 2)
                until -= Day;
            else if (until <= -Day / 2)
                until += Day;
            if (until < 0.0)
                return Rml::Variant(Rml::String());
            const int left = int(std::floor(until));
            return Rml::Variant(QString("%1:%2:%3").arg(left / 3600).arg(left / 60 % 60, 2, 10, QLatin1Char('0'))
                                        .arg(left % 60, 2, 10, QLatin1Char('0')).toStdString());
        });
        // Whether a number has any of a mask's bits (task maszyna 08: a lamps
        // value's lamps): data-if="eng.lamps1 | bit(4)".
        add("bit", [](const Rml::VariantList &a) -> Rml::Variant {
            double value = 0.0, mask = 0.0;
            if (a.size() != 2 || a[0].GetType() == Rml::Variant::STRING || !a[0].GetInto(value) || !a[1].GetInto(mask))
                return wrong("bit", "a number and a mask, as eng.lamps1 | bit(4)");
            return Rml::Variant((static_cast<long long>(value) & static_cast<long long>(mask)) != 0);
        });
        // A seven-segment display's place (the user's, 2026-11-30: digits drawn
        // in CSS, without a font): the value right-aligned on `places` places,
        // the lit segments of the one at `place` (0 the leftmost) as class
        // names, seg-a to seg-g and seg-dp for a point after it; empty for a
        // blank place. A number shows its whole part (towards zero) without
        // leading zeros, '-' before a negative one; text as given, a '.' or ','
        // lighting the point of the character before it; more characters than
        // places, the rightmost:
        // data-attr-class="'digit ' + (speed | seven_segment(0, 3))".
        add("seven_segment", [](const Rml::VariantList &a) -> Rml::Variant {
            double placeNumber = 0.0, placesNumber = 0.0;
            if (a.size() != 3 || a[0].GetType() == Rml::Variant::BOOL || !a[1].GetInto(placeNumber)
                    || !a[2].GetInto(placesNumber) || placesNumber < 1.0 || placesNumber > 64.0 || placeNumber < 0.0
                    || placeNumber >= placesNumber)
                return wrong("seven_segment", "a value, a place from 0 and the places, as speed | seven_segment(0, 3)");
            if (isEmpty(a[0]))
                return Rml::Variant(Rml::String());
            QString shown;
            double number = 0.0;
            if (a[0].GetType() == Rml::Variant::STRING) {
                shown = text(a[0]);
            } else if (a[0].GetInto(number) && std::isfinite(number)) {
                shown = QString::number(static_cast<long long>(std::trunc(number)));
            } else {
                return Rml::Variant(Rml::String());
            }
            // Each place: its character and its point.
            QVector<QPair<QChar, bool>> characters;
            for (const QChar character : shown) {
                if ((character == '.' || character == ',') && !characters.isEmpty() && !characters.last().second)
                    characters.last().second = true;
                else if (character == '.' || character == ',')
                    characters.append({QChar(' '), true});
                else
                    characters.append({character, false});
            }
            const int places = int(placesNumber), at = int(placeNumber) - (places - int(characters.size()));
            if (at < 0)
                return Rml::Variant(Rml::String());
            const QPair<QChar, bool> &character = characters[at];
            QStringList names;
            for (const char *segment = segmentsOf(character.first); *segment != '\0'; ++segment)
                names << QString("seg-%1").arg(QChar(*segment));
            if (character.second)
                names << "seg-dp";
            return textVariant(names.join(' '));
        });
        // One of the values in turn by a number (the clock: each `period`
        // seconds): {{ clock | cycle(4, 'Odjazdy', 'Departures') }},
        // data-if="clock | cycle(4, true, false)".
        add("cycle", [](const Rml::VariantList &a) -> Rml::Variant {
            double now = 0.0, period = 0.0;
            if (a.size() < 4 || a[0].GetType() == Rml::Variant::STRING || !a[0].GetInto(now) || !a[1].GetInto(period)
                    || period <= 0.0)
                return wrong("cycle", "the clock, seconds each, then two values or more, as "
                                      "clock | cycle(4, 'Odjazdy', 'Departures')");
            const long long turns = (long long)(a.size() - 2);
            const long long turn = (long long)std::floor(now / period);
            return a[2 + size_t(((turn % turns) + turns) % turns)];
        });
        return out;
    }();
    return list;
}

// A Lua value as an RmlUi one: a number (an integer as int), text, a flag;
// nil and the rest as empty text.
Rml::Variant variantOf(lua_State *L, int index) {
    switch (lua_type(L, index)) {
    case LUA_TNUMBER:
        return lua_isinteger(L, index) ? Rml::Variant(int(lua_tointeger(L, index))) : Rml::Variant(lua_tonumber(L, index));
    case LUA_TBOOLEAN:
        return Rml::Variant(lua_toboolean(L, index) != 0);
    case LUA_TSTRING: {
        size_t size = 0;
        const char *s = lua_tolstring(L, index, &size);
        return Rml::Variant(Rml::String(s, size));
    }
    default:
        return Rml::Variant(Rml::String());
    }
}

void pushVariant(lua_State *L, const Rml::Variant &value) {
    switch (value.GetType()) {
    case Rml::Variant::BOOL:
        lua_pushboolean(L, value.Get<bool>());
        break;
    case Rml::Variant::INT:
    case Rml::Variant::INT64:
        lua_pushinteger(L, lua_Integer(value.Get<long long>()));
        break;
    case Rml::Variant::FLOAT:
    case Rml::Variant::DOUBLE:
        lua_pushnumber(L, value.Get<double>());
        break;
    case Rml::Variant::NONE:
        lua_pushnil(L);
        break;
    default:
        lua_pushstring(L, value.Get<Rml::String>().c_str());
        break;
    }
}

// A function called from Lua: its arguments as a document's expression
// gives them (the value first).
int callFunction(lua_State *L) {
    const auto index = size_t(lua_tointeger(L, lua_upvalueindex(1)));
    Rml::VariantList arguments;
    for (int i = 1; i <= lua_gettop(L); ++i)
        arguments.push_back(variantOf(L, i));
    pushVariant(L, functions()[index].second(arguments));
    return 1;
}

}

void registerDocumentFunctions(Rml::DataModelConstructor &constructor) {
    for (const auto &[name, function] : functions())
        constructor.RegisterTransformFunc(name, function);
}

int openDocumentFunctions(lua_State *L) {
    lua_createtable(L, 0, int(functions().size()));
    for (size_t i = 0; i < functions().size(); ++i) {
        lua_pushinteger(L, lua_Integer(i));
        lua_pushcclosure(L, callFunction, 1);
        lua_setfield(L, -2, functions()[i].first);
    }
    return 1;
}

}
