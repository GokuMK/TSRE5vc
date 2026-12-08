/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/ui/UiDisplayDocument.h>
#include <tsre/ui/UiKeys.h>
#include <tsre/ui/UiDisplay.h>
#include <tsre/ui/UiRenderInterface.h>
#include <QElapsedTimer>
#include <QFileInfo>
#include <functional>
#include <tsre/ui/UiDeviceStart.h>
#include <tsre/ui/UiDocumentFunctions.h>
#include <tsre/ui/UiRuntime.h>
#include <tsre/tdb/StationPlatforms.h>
#include <tsre/sim/RouteBook.h>
#include <tsre/sim/TrackAhead.h>
#include <tsre/units/Units.h>
#include <tsre/script/ScriptState.h>
#include <tsre/ErrorMessage.h>
#include <tsre/ErrorMessagesLib.h>

#include <QSet>
#include <RmlUi/Core.h>
#include <lauxlib.h>
#include <lua.h>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <vector>

namespace Ui {

void displayMessage(bool error, const QString &text, const QString &action) {
    static QSet<QString> told;
    if (told.contains(text))
        return;
    told.insert(text);
    ErrorMessagesLib::PushErrorMessage(new ErrorMessage(error ? ErrorMessage::Type_Error : ErrorMessage::Type_Warning,
                                                        ErrorMessage::Source_World, text, action));
}

namespace {

// A display drawn before its pictures loaded: drawn again after this (ms).
constexpr qint64 PicturesRetry = 250;

// A train's data (`row.extra`, `train.extra`).
struct ModelExtra {
    std::map<Rml::String, Rml::String> values;
};

// `row.extra.<key>`: its value, empty text for a key it has not (RmlUi binds
// structs by their members, none by key).
class ExtraDefinition final : public Rml::VariableDefinition {
public:
    explicit ExtraDefinition(Rml::VariableDefinition *text)
        : Rml::VariableDefinition(Rml::DataVariableType::Struct), text(text) {}
    Rml::DataVariable Child(void *ptr, const Rml::DataAddressEntry &address) override {
        std::map<Rml::String, Rml::String> &values = static_cast<ModelExtra *>(ptr)->values;
        const auto found = values.find(address.name);
        if (found != values.end())
            return Rml::DataVariable(text, &found->second);
        none.clear();
        return Rml::DataVariable(text, &none);
    }

private:
    Rml::VariableDefinition *text;
    Rml::String none;
};

// A vehicle's values (`eng`, task scripting 07): each a number, a flag or
// text.
struct ModelValue {
    enum class Kind { Number, Flag, Text };
    Kind kind = Kind::Number;
    double number = 0.0;
    bool flag = false;
    Rml::String text;
};
struct ModelEng {
    std::map<Rml::String, ModelValue> values;
};

// `eng.<name>`: its value as its kind, 0 for a name it has not (an
// expression comparing it stays false, none fails).
class EngDefinition final : public Rml::VariableDefinition {
public:
    EngDefinition(Rml::VariableDefinition *number, Rml::VariableDefinition *flag, Rml::VariableDefinition *text)
        : Rml::VariableDefinition(Rml::DataVariableType::Struct), number(number), flag(flag), text(text) {}
    Rml::DataVariable Child(void *ptr, const Rml::DataAddressEntry &address) override {
        std::map<Rml::String, ModelValue> &values = static_cast<ModelEng *>(ptr)->values;
        const auto found = values.find(address.name);
        if (found == values.end()) {
            none = 0.0;
            return Rml::DataVariable(number, &none);
        }
        ModelValue &v = found->second;
        switch (v.kind) {
        case ModelValue::Kind::Flag: return Rml::DataVariable(flag, &v.flag);
        case ModelValue::Kind::Text: return Rml::DataVariable(text, &v.text);
        default: return Rml::DataVariable(number, &v.number);
        }
    }

private:
    Rml::VariableDefinition *number, *flag, *text;
    double none = 0.0;
};

ModelEng modelEng(const QVariantHash &eng) {
    ModelEng out;
    for (auto it = eng.cbegin(); it != eng.cend(); ++it) {
        ModelValue v;
        if (it.value().typeId() == QMetaType::Bool) {
            v.kind = ModelValue::Kind::Flag;
            v.flag = it.value().toBool();
        } else if (it.value().typeId() == QMetaType::QString) {
            v.kind = ModelValue::Kind::Text;
            v.text = it.value().toString().toStdString();
        } else {
            v.number = it.value().toDouble();
        }
        out.values[it.key().toStdString()] = v;
    }
    return out;
}

// A train's fields (TrainFields), as rows and trains have them.
struct ModelFields {
    Rml::String category, number, name, operatorName, line, origin, destination;
};

// A car of the data model's train or row, and the data model's car (task
// scripting 03); an Eng display's train's cars' values.
struct ModelDoor {
    double position = 0.0, width = 0.0;
    Rml::String side;
};

struct ModelCar {
    int index = 0;
    Rml::String number, tags, kind, name;
    ModelEng eng;
    double length = 0.0;
    std::vector<ModelDoor> doors;
    double maxSpeed = 0.0;
    bool flipped = false;
};

// A stop of the data model's train or row; its km and line speed from an
// Eng display's train's book (-1 not known).
struct ModelStop {
    Rml::String station, platform, platformNumber, edge, arrives, departs, kmText, speedText;
    bool passed = false;
    double km = -1.0, speed = -1.0;
};

// The data model's row.
struct ModelRow : ModelFields {
    Rml::String time, id, platform, platformNumber, edge, delay, arrives, departs;
    ModelExtra extra;
    std::vector<ModelStop> stops;
    std::vector<ModelCar> cars;
};

// The data model's train (a car's display).
// A driven train's track ahead (task explore 07): Open Rails' track
// monitor's data, speeds in m/s and as texts, distances in metres and as
// the route's texts.
struct ModelAheadItem {
    Rml::String kind, distanceText, speedText, speedKind, aspect, side, text, authority;
    double distance = 0.0, speed = -1.0, length = 0.0;
    bool enabled = false, exact = true;
};

struct ModelAhead {
    bool known = false;
    double speed = 0.0, projected = 0.0, limit = 0.0, gradient = 0.0, milepost = 0.0;
    Rml::String speedText, projectedText, limitText, control, why;
    int direction = 0;
    bool signalMode = true, hasMilepost = false, metricRoute = true, rearFree = true;
    std::vector<ModelAheadItem> items;
};

// An Eng display's train's driver's timetable (task explore 09,
// Sim::RouteBook): its rows in the path's order, top to bottom: `kind`
// (start, station, stop, marker, speed, train), `name`, `distance` (m from
// the train's start), `km` (the route's units: km, else miles) and
// `km_text` (three decimals), `km_from_posts`
// (false: from the train's start), `speed` (the line speed from it on,
// m/s) and `speed_text` (the route's units), `speed_changes`, `stop` (its
// place in `stops`, from 1; 0 none), `arrives`, `departs`, `passes`
// (HH:MM, empty none) with `arrival`, `departure`, `passing` (seconds after
// midnight, -1 none) and `arrives_half`, `departs_half`, `passes_half` (a
// half minute more), `estimated` (worked out, not booked), `passed`; a
// train row's (the train's details from there on) `locos` (their names,
// joined), `mass` (t), `length` (m), `top_speed` (m/s), `top_speed_text`.
// The book's `known`, `metric`, `at` (the train's front, m from its start;
// -1 not known), `current` (the first row not passed, from 1; 0 none).
struct ModelBookRow {
    Rml::String kind, name, kmText, speedText, arrives, departs, passes, locos, topSpeedText;
    double distance = 0.0, km = 0.0, speed = 0.0, mass = 0.0, length = 0.0, topSpeed = 0.0;
    int stop = 0, arrival = -1, departure = -1, passing = -1;
    bool kmFromPosts = false, speedChanges = false, arrivesHalf = false, departsHalf = false, passesHalf = false,
         estimated = false, passed = false;
};

struct ModelBook {
    bool known = false, metric = true;
    double at = -1.0;
    int current = 0;
    std::vector<ModelBookRow> rows;
};

struct ModelTrain : ModelFields {
    Rml::String id, state, at, next, previous, platform, platformNumber, edge, departs, arrives, distance, delay;
    std::vector<ModelStop> stops;
    ModelExtra extra;
    std::vector<ModelCar> cars;
    ModelAhead ahead;
    ModelBook book;
    bool reversed = false;
};

// HH:MM of seconds after midnight (the minutes whole), and whether a half
// minute follows.
Rml::String bookClock(int seconds, bool &half) {
    half = false;
    if (seconds < 0)
        return Rml::String();
    const int t = ((seconds % 86400) + 86400) % 86400;
    half = t % 60 >= 30;
    char text[8];
    std::snprintf(text, sizeof(text), "%02d:%02d", t / 3600, t / 60 % 60);
    return text;
}

ModelBook modelBook(const DisplayDocument::Train &train) {
    ModelBook out;
    const Sim::RouteBook *book = train.book.get();
    if (book == nullptr || !book->valid())
        return out;
    out.known = true;
    out.metric = book->metricRoute;
    out.at = train.bookAt;
    static const char *kinds[] = {"start", "station", "stop", "marker", "speed", "train"};
    // A train row holds until the train passes the next.
    size_t trainNow = book->rows.size();
    for (size_t k = 0; k < book->rows.size(); ++k)
        if (book->rows[k].kind == Sim::BookRow::Train && train.bookAt >= 0.0
                && book->rows[k].fromStart < train.bookAt - 1.0)
            trainNow = k;
    out.rows.reserve(book->rows.size());
    for (size_t k = 0; k < book->rows.size(); ++k) {
        const Sim::BookRow &r = book->rows[k];
        ModelBookRow row;
        row.kind = kinds[std::min<int>(r.kind, 5)];
        row.name = r.name.toStdString();
        row.distance = r.fromStart;
        row.km = r.km;
        row.kmText = QString::number(r.km, 'f', 3).toStdString();
        row.kmFromPosts = r.kmFromPosts;
        row.speed = r.speed;
        row.speedText = Sim::AheadSpeedText(r.speed, book->metricRoute).toStdString();
        row.speedChanges = r.speedChanges;
        row.stop = r.stop + 1;
        row.arrival = r.arrival;
        row.departure = r.departure;
        row.passing = r.stop < 0 ? r.passing : -1;
        row.arrives = bookClock(row.arrival, row.arrivesHalf);
        row.departs = bookClock(row.departure, row.departsHalf);
        row.passes = bookClock(row.passing, row.passesHalf);
        row.estimated = r.estimated;
        if (r.kind == Sim::BookRow::Train) {
            row.locos = r.consist.locos.join(", ").toStdString();
            row.mass = r.consist.mass / 1000.0;
            row.length = r.consist.length;
            row.topSpeed = r.consist.topSpeed;
            row.topSpeedText = Sim::AheadSpeedText(r.consist.topSpeed, book->metricRoute).toStdString();
            row.passed = trainNow < book->rows.size() && k < trainNow;
        } else if (r.stop >= 0 && r.stop < train.stops.size()) {
            row.passed = train.stops[r.stop].passed;
        } else {
            row.passed = train.bookAt >= 0.0 && r.fromStart < train.bookAt - 1.0;
        }
        if (out.current == 0 && !row.passed && r.kind != Sim::BookRow::Train)
            out.current = int(k) + 1;
        out.rows.push_back(std::move(row));
    }
    return out;
}

const char *aheadKindName(Sim::AheadItem::Kind kind) {
    switch (kind) {
    case Sim::AheadItem::Signal: return "signal";
    case Sim::AheadItem::SpeedSignal: return "speed_signal";
    case Sim::AheadItem::SpeedPost: return "speed_post";
    case Sim::AheadItem::Milepost: return "milepost";
    case Sim::AheadItem::Station: return "station";
    case Sim::AheadItem::Reversal: return "reversal";
    case Sim::AheadItem::Switch: return "switch";
    case Sim::AheadItem::Authority: return "authority";
    }
    return "";
}

ModelAhead modelAhead(const Sim::TrackAhead *ahead) {
    ModelAhead out;
    if (ahead == nullptr)
        return out;
    out.known = true;
    out.speed = ahead->speed;
    out.projected = ahead->projected;
    out.limit = ahead->allowed;
    out.gradient = ahead->gradient;
    out.milepost = ahead->milepost;
    out.speedText = Units::format(std::fabs(ahead->speed), Units::Quantity::Speed, 1).toStdString();
    out.projectedText = Units::format(std::fabs(ahead->projected), Units::Quantity::Speed, 1).toStdString();
    out.limitText = Units::format(ahead->allowed, Units::Quantity::Speed, 0).toStdString();
    out.control = Sim::AheadControlText(*ahead).toStdString();
    out.why = Sim::AuthorityEndName(ahead->why);
    out.direction = ahead->direction;
    out.signalMode = ahead->signalMode;
    out.hasMilepost = ahead->hasMilepost;
    out.metricRoute = ahead->metricRoute;
    out.rearFree = ahead->rearFree;
    static const char *speedKinds[] = {"standard", "warning", "zone_start", "zone_end"};
    for (const Sim::AheadItem &item : ahead->items) {
        ModelAheadItem row;
        row.kind = aheadKindName(item.kind);
        row.distance = item.distance;
        row.distanceText = Sim::AheadDistanceText(item.distance, ahead->metricRoute).toStdString();
        row.speed = item.speed;
        row.speedText = item.speed > 0.0f ? Sim::AheadSpeedText(item.speed, ahead->metricRoute).toStdString() : "";
        row.speedKind = speedKinds[std::min<int>(item.speedKind, 3)];
        row.aspect = item.kind == Sim::AheadItem::Signal || item.kind == Sim::AheadItem::SpeedSignal
                ? Sim::MonitorAspectName(item.aspect) : "";
        row.side = item.kind == Sim::AheadItem::Switch ? (item.right ? "right" : "left") : "";
        row.text = item.text.toStdString();
        row.authority = item.kind == Sim::AheadItem::Authority ? Sim::AuthorityEndName(item.authority) : "";
        row.length = item.length;
        row.enabled = item.enabled;
        row.exact = item.exact;
        out.items.push_back(std::move(row));
    }
    return out;
}

// A platform's name, and its number and its edge read from it
// (StationPlatforms::numbers: "Zawiercie p3t7" 3 and 7).
template <typename T>
void modelPlatform(T &out, const QString &platform) {
    const StationPlatforms::Numbers numbers = StationPlatforms::numbers(platform);
    out.platform = platform.toStdString();
    out.platformNumber = numbers.platform.toStdString();
    out.edge = numbers.edge.toStdString();
}

ModelExtra modelExtra(const QMap<QString, QString> &extra) {
    ModelExtra out;
    for (auto it = extra.cbegin(); it != extra.cend(); ++it)
        out.values[it.key().toStdString()] = it.value().toStdString();
    return out;
}

void modelFields(ModelFields &out, const TrainFields &fields) {
    out.category = fields[TrainFields::Category].toStdString();
    out.number = fields[TrainFields::Number].toStdString();
    out.name = fields[TrainFields::Name].toStdString();
    out.operatorName = fields[TrainFields::Operator].toStdString();
    out.line = fields[TrainFields::Line].toStdString();
    out.origin = fields[TrainFields::Origin].toStdString();
    out.destination = fields[TrainFields::Destination].toStdString();
}

// The fields' names in a struct of them (`row.category`, `train.number`;
// RmlUi takes the struct's own member pointers).
template <typename T>
void registerFields(Rml::StructHandle<T> &handle) {
    using Text = Rml::String T::*;
    handle.RegisterMember("category", static_cast<Text>(&ModelFields::category));
    handle.RegisterMember("number", static_cast<Text>(&ModelFields::number));
    handle.RegisterMember("name", static_cast<Text>(&ModelFields::name));
    handle.RegisterMember("operator", static_cast<Text>(&ModelFields::operatorName));
    handle.RegisterMember("line", static_cast<Text>(&ModelFields::line));
    handle.RegisterMember("origin", static_cast<Text>(&ModelFields::origin));
    handle.RegisterMember("destination", static_cast<Text>(&ModelFields::destination));
}

ModelCar modelCar(const DisplayDocument::Car &car) {
    ModelCar out{car.index, car.number.toStdString(), car.tags.toStdString(), car.kind.toStdString(),
                  car.name.toStdString(), modelEng(car.eng)};
    out.length = car.length;
    out.maxSpeed = car.maxSpeed;
    out.flipped = car.flipped;
    for (const DisplayDocument::Car::Door &door : car.doors)
        out.doors.push_back({door.position, door.width, door.side.toStdString()});
    return out;
}

ModelStop modelStop(const DisplayDocument::Stop &stop) {
    ModelStop out;
    out.station = stop.station.toStdString();
    modelPlatform(out, stop.platform);
    out.arrives = stop.arrives.toStdString();
    out.departs = stop.departs.toStdString();
    out.passed = stop.passed;
    out.km = stop.km;
    out.kmText = stop.kmText.toStdString();
    out.speed = stop.speed;
    out.speedText = stop.speedText.toStdString();
    return out;
}

ModelRow modelRow(const DisplayDocument::Row &row) {
    ModelRow out;
    modelFields(out, row.fields);
    out.time = row.time.toStdString();
    out.id = row.id.toStdString();
    modelPlatform(out, row.platform);
    out.delay = row.delay.toStdString();
    out.arrives = row.arrives.toStdString();
    out.departs = row.departs.toStdString();
    out.extra = modelExtra(row.extra);
    for (const DisplayDocument::Stop &stop : row.stops)
        out.stops.push_back(modelStop(stop));
    for (const DisplayDocument::Car &car : row.cars)
        out.cars.push_back(modelCar(car));
    return out;
}

ModelTrain modelTrain(const DisplayDocument::Train &train) {
    ModelTrain out;
    modelFields(out, train.fields);
    out.id = train.id.toStdString();
    out.state = train.state.toStdString();
    out.at = train.at.toStdString();
    out.next = train.next.toStdString();
    out.previous = train.previous.toStdString();
    modelPlatform(out, train.platform);
    out.departs = train.departs.toStdString();
    out.arrives = train.arrives.toStdString();
    out.distance = train.distance.toStdString();
    out.delay = train.delay.toStdString();
    for (const DisplayDocument::Stop &stop : train.stops)
        out.stops.push_back(modelStop(stop));
    out.extra = modelExtra(train.extra);
    for (const DisplayDocument::Car &car : train.cars)
        out.cars.push_back(modelCar(car));
    out.ahead = modelAhead(train.ahead.get());
    out.book = modelBook(train);
    out.reversed = train.reversed;
    return out;
}

// The data model's device (task scripting 08).
struct ModelDevice {
    bool on = true;
    double onFor = 0.0;
    bool ready = true;
    // Its own seconds since power on: onFor at the template's timescale.
    double time = 0.0;
};

// The data model as Lua tables (the review of task maszyna 08: documents'
// Lua read it as `display`, no hidden elements): the same names, lists
// from 1.
void pushText(lua_State *L, const char *key, const Rml::String &value) {
    lua_pushlstring(L, value.data(), value.size());
    lua_setfield(L, -2, key);
}

void pushExtraTable(lua_State *L, const ModelExtra &extra) {
    lua_createtable(L, 0, int(extra.values.size()));
    for (const auto &[key, value] : extra.values)
        pushText(L, key.c_str(), value);
}

void pushEngTable(lua_State *L, const ModelEng &eng) {
    lua_createtable(L, 0, int(eng.values.size()));
    for (const auto &[key, value] : eng.values) {
        if (value.kind == ModelValue::Kind::Flag)
            lua_pushboolean(L, value.flag);
        else if (value.kind == ModelValue::Kind::Text)
            lua_pushlstring(L, value.text.data(), value.text.size());
        else
            lua_pushnumber(L, value.number);
        lua_setfield(L, -2, key.c_str());
    }
}

void pushFieldsInto(lua_State *L, const ModelFields &f) {
    pushText(L, "category", f.category);
    pushText(L, "number", f.number);
    pushText(L, "name", f.name);
    pushText(L, "operator", f.operatorName);
    pushText(L, "line", f.line);
    pushText(L, "origin", f.origin);
    pushText(L, "destination", f.destination);
}

void pushStopTable(lua_State *L, const ModelStop &s) {
    lua_createtable(L, 0, 11);
    pushText(L, "station", s.station);
    pushText(L, "platform", s.platform);
    pushText(L, "platform_number", s.platformNumber);
    pushText(L, "edge", s.edge);
    pushText(L, "arrives", s.arrives);
    pushText(L, "departs", s.departs);
    lua_pushboolean(L, s.passed);
    lua_setfield(L, -2, "passed");
    lua_pushnumber(L, s.km);
    lua_setfield(L, -2, "km");
    pushText(L, "km_text", s.kmText);
    lua_pushnumber(L, s.speed);
    lua_setfield(L, -2, "speed");
    pushText(L, "speed_text", s.speedText);
}

void pushBookRowTable(lua_State *L, const ModelBookRow &r) {
    lua_createtable(L, 0, 26);
    pushText(L, "kind", r.kind);
    pushText(L, "name", r.name);
    lua_pushnumber(L, r.distance);
    lua_setfield(L, -2, "distance");
    lua_pushnumber(L, r.km);
    lua_setfield(L, -2, "km");
    pushText(L, "km_text", r.kmText);
    lua_pushboolean(L, r.kmFromPosts);
    lua_setfield(L, -2, "km_from_posts");
    lua_pushnumber(L, r.speed);
    lua_setfield(L, -2, "speed");
    pushText(L, "speed_text", r.speedText);
    lua_pushboolean(L, r.speedChanges);
    lua_setfield(L, -2, "speed_changes");
    lua_pushinteger(L, r.stop);
    lua_setfield(L, -2, "stop");
    pushText(L, "arrives", r.arrives);
    pushText(L, "departs", r.departs);
    pushText(L, "passes", r.passes);
    const std::pair<const char *, int> times[] = {{"arrival", r.arrival}, {"departure", r.departure}, {"passing", r.passing}};
    for (const auto &[key, value] : times) {
        lua_pushinteger(L, value);
        lua_setfield(L, -2, key);
    }
    const std::pair<const char *, bool> flags[] = {{"arrives_half", r.arrivesHalf}, {"departs_half", r.departsHalf},
                                                   {"passes_half", r.passesHalf},   {"estimated", r.estimated},
                                                   {"passed", r.passed}};
    for (const auto &[key, value] : flags) {
        lua_pushboolean(L, value);
        lua_setfield(L, -2, key);
    }
    pushText(L, "locos", r.locos);
    lua_pushnumber(L, r.mass);
    lua_setfield(L, -2, "mass");
    lua_pushnumber(L, r.length);
    lua_setfield(L, -2, "length");
    lua_pushnumber(L, r.topSpeed);
    lua_setfield(L, -2, "top_speed");
    pushText(L, "top_speed_text", r.topSpeedText);
}

void pushCarTable(lua_State *L, const ModelCar &c) {
    lua_createtable(L, 0, 6);
    lua_pushinteger(L, c.index);
    lua_setfield(L, -2, "index");
    pushText(L, "number", c.number);
    pushText(L, "tags", c.tags);
    pushText(L, "kind", c.kind);
    pushText(L, "name", c.name);
    pushEngTable(L, c.eng);
    lua_setfield(L, -2, "eng");
    lua_pushnumber(L, c.length);
    lua_setfield(L, -2, "length");
    lua_pushnumber(L, c.maxSpeed);
    lua_setfield(L, -2, "maxSpeed");
    lua_pushboolean(L, c.flipped);
    lua_setfield(L, -2, "flipped");
    lua_createtable(L, int(c.doors.size()), 0);
    for (size_t i = 0; i < c.doors.size(); ++i) {
        lua_createtable(L, 0, 3);
        lua_pushnumber(L, c.doors[i].position);
        lua_setfield(L, -2, "position");
        lua_pushnumber(L, c.doors[i].width);
        lua_setfield(L, -2, "width");
        pushText(L, "side", c.doors[i].side);
        lua_rawseti(L, -2, lua_Integer(i + 1));
    }
    lua_setfield(L, -2, "doors");
}

template <typename T, typename Push>
void pushList(lua_State *L, const char *key, const std::vector<T> &list, Push push) {
    lua_createtable(L, int(list.size()), 0);
    for (size_t i = 0; i < list.size(); ++i) {
        push(L, list[i]);
        lua_rawseti(L, -2, lua_Integer(i + 1));
    }
    lua_setfield(L, -2, key);
}

void pushRowTable(lua_State *L, const ModelRow &r) {
    lua_createtable(L, 0, 20);
    pushFieldsInto(L, r);
    pushText(L, "time", r.time);
    pushText(L, "id", r.id);
    pushText(L, "platform", r.platform);
    pushText(L, "platform_number", r.platformNumber);
    pushText(L, "edge", r.edge);
    pushText(L, "delay", r.delay);
    pushText(L, "arrives", r.arrives);
    pushText(L, "departs", r.departs);
    pushExtraTable(L, r.extra);
    lua_setfield(L, -2, "extra");
    pushList(L, "stops", r.stops, pushStopTable);
    pushList(L, "cars", r.cars, pushCarTable);
}

void pushTrainTable(lua_State *L, const ModelTrain &t) {
    lua_createtable(L, 0, 24);
    pushFieldsInto(L, t);
    pushText(L, "id", t.id);
    pushText(L, "state", t.state);
    pushText(L, "at", t.at);
    pushText(L, "next", t.next);
    pushText(L, "previous", t.previous);
    pushText(L, "platform", t.platform);
    pushText(L, "platform_number", t.platformNumber);
    pushText(L, "edge", t.edge);
    pushText(L, "departs", t.departs);
    pushText(L, "arrives", t.arrives);
    pushText(L, "distance", t.distance);
    pushText(L, "delay", t.delay);
    pushList(L, "stops", t.stops, pushStopTable);
    pushExtraTable(L, t.extra);
    lua_setfield(L, -2, "extra");
    pushList(L, "cars", t.cars, pushCarTable);
    lua_pushboolean(L, t.reversed);
    lua_setfield(L, -2, "reversed");
    // Its driver's timetable (an Eng display's train), else none (nil).
    if (t.book.known) {
        lua_createtable(L, 0, 5);
        lua_pushboolean(L, true);
        lua_setfield(L, -2, "known");
        lua_pushboolean(L, t.book.metric);
        lua_setfield(L, -2, "metric");
        lua_pushnumber(L, t.book.at);
        lua_setfield(L, -2, "at");
        lua_pushinteger(L, t.book.current);
        lua_setfield(L, -2, "current");
        pushList(L, "rows", t.book.rows, pushBookRowTable);
        lua_setfield(L, -2, "book");
    }
}

}

// The data model `display`.
struct DisplayDocument::Model {
    Rml::DataModelHandle handle;
    Rml::String time, date, station, platform, platformNumber, edge;
    // Seconds after midnight (the functions' clock: cycle, minutes_until).
    double clock = 0.0;
    double sun = 45.0;
    int hours = 0, minutes = 0, seconds = 0, year = 0, month = 0, day = 0;
    std::vector<ModelRow> departures, arrivals, trains;
    ModelTrain train;
    ModelCar car;
    ModelEng eng, cab;
    ModelDevice device;
    ModelExtra params;
};

DisplayDocument::DisplayDocument(const QString &path, QSize size, float refreshSeconds,
                                 ::ShapeDisplays::Display::Input input)
    : file(path), pixels(size), seconds(refreshSeconds), takes(input) {
}

DisplayDocument::~DisplayDocument() {
    if (luaData != LUA_NOREF && Runtime::get() != nullptr)
        luaL_unref(Runtime::get()->lua().lua(), LUA_REGISTRYINDEX, luaData);
}

void DisplayDocument::storeLuaData() {
    if (!model || Runtime::get() == nullptr)
        return;
    lua_State *L = Runtime::get()->lua().lua();
    const Model &m = *model;
    lua_createtable(L, 0, 28);
    pushText(L, "time", m.time);
    pushText(L, "date", m.date);
    lua_pushnumber(L, m.clock);
    lua_setfield(L, -2, "clock");
    lua_pushnumber(L, m.sun);
    lua_setfield(L, -2, "sun");
    const std::pair<const char *, int> numbers[] = {{"hours", m.hours},   {"minutes", m.minutes}, {"seconds", m.seconds},
                                                    {"year", m.year},     {"month", m.month},     {"day", m.day}};
    for (const auto &[key, value] : numbers) {
        lua_pushinteger(L, value);
        lua_setfield(L, -2, key);
    }
    pushText(L, "station", m.station);
    pushText(L, "platform", m.platform);
    pushText(L, "platform_number", m.platformNumber);
    pushText(L, "edge", m.edge);
    pushList(L, "departures", m.departures, pushRowTable);
    pushList(L, "arrivals", m.arrivals, pushRowTable);
    pushList(L, "trains", m.trains, pushRowTable);
    pushTrainTable(L, m.train);
    lua_setfield(L, -2, "train");
    pushCarTable(L, m.car);
    lua_setfield(L, -2, "car");
    pushEngTable(L, m.eng);
    lua_setfield(L, -2, "eng");
    pushEngTable(L, m.cab);
    lua_setfield(L, -2, "cab");
    lua_createtable(L, 0, 4);
    lua_pushboolean(L, m.device.on);
    lua_setfield(L, -2, "on");
    lua_pushnumber(L, m.device.onFor);
    lua_setfield(L, -2, "on_for");
    lua_pushboolean(L, m.device.ready);
    lua_setfield(L, -2, "ready");
    lua_pushnumber(L, m.device.time);
    lua_setfield(L, -2, "time");
    lua_setfield(L, -2, "device");
    pushExtraTable(L, m.params);
    lua_setfield(L, -2, "params");
    if (luaData != LUA_NOREF)
        luaL_unref(L, LUA_REGISTRYINDEX, luaData);
    luaData = luaL_ref(L, LUA_REGISTRYINDEX);
}

void DisplayDocument::useLuaData() const {
    if (luaData == LUA_NOREF || Runtime::get() == nullptr)
        return;
    lua_State *L = Runtime::get()->lua().lua();
    lua_rawgeti(L, LUA_REGISTRYINDEX, luaData);
    lua_setglobal(L, "display");
}

bool DisplayDocument::due() const {
    if (broken)
        return false;
    if (!drawn || touched || poweredNow != drawnOn)
        return true;
    // Off and drawn so: dark until its power comes back.
    if (!poweredNow)
        return picturesPending && last.elapsed() >= PicturesRetry;
    const bool starting = !drawnReady;
    return (seconds > 0.0f && last.elapsed() >= qint64(1000.0f * seconds))
            || (starting && last.elapsed() >= StartRefresh)
            || (picturesPending && last.elapsed() >= PicturesRetry) || viewsChanged();
}

void DisplayDocument::showViews(unsigned int frame) {
    for (const QString &name : views)
        if (std::shared_ptr<ViewSurface> s = viewSurfaces().find(viewOwner, name))
            s->shownFrame = frame;
}

bool DisplayDocument::viewsChanged() const {
    for (int i = 0; i < views.size(); ++i) {
        const std::shared_ptr<ViewSurface> s = viewSurfaces().find(viewOwner, views[i]);
        const quint64 version = s ? s->version : 0;
        if (size_t(i) >= viewVersions.size() || viewVersions[size_t(i)] != version)
            return true;
    }
    return false;
}

bool DisplayDocument::key(const QString &name, bool pressed) {
    Rml::ElementDocument *document = !broken && display ? display->document() : nullptr;
    if (document == nullptr)
        return false;
    const Runtime::Reporting reporting(file);
    Script::State::Deadline deadline(Runtime::get()->lua());
    Rml::Dictionary parameters;
    parameters["key"] = name.toStdString();
    parameters["pressed"] = pressed;
    useLuaData();
    document->DispatchEvent("cabkey", parameters);
    touched = true;
    return true;
}

bool DisplayDocument::keyboard(bool pressed, int key, Qt::KeyboardModifiers modifiers, const QString &text) {
    Rml::Context *context = !broken && display ? display->context() : nullptr;
    Rml::ElementDocument *document = context != nullptr ? display->document() : nullptr;
    if (document == nullptr)
        return false;
    const Runtime::Reporting reporting(file);
    Script::State::Deadline deadline(Runtime::get()->lua());
    useLuaData();
    Rml::Element *focus = context->GetFocusElement();
    if (focus == nullptr || focus == context->GetRootElement()) {
        document->Focus();
        focus = context->GetFocusElement();
    }
    const bool field = isTextField(focus);
    const Rml::Input::KeyIdentifier identifier = keyIdentifier(key);
    const int state = keyModifiers(modifiers);
    // RmlUi's: true when no handler stopped the event.
    bool taken = false;
    if (identifier != Rml::Input::KI_UNKNOWN)
        taken = !(pressed ? context->ProcessKeyDown(identifier, state) : context->ProcessKeyUp(identifier, state));
    if (pressed && field && typesText(text, modifiers))
        context->ProcessTextInput(text.toStdString());
    touched = true;
    return taken || field;
}

bool DisplayDocument::touch(Touch kind, float x, float y, float wheel) {
    Rml::Context *context = !broken && display ? display->context() : nullptr;
    if (context == nullptr)
        return false;
    const Runtime::Reporting reporting(file);
    Script::State::Deadline deadline(Runtime::get()->lua());
    useLuaData();
    const int px = int(std::floor(x)), py = int(std::floor(y));
    if (kind != Touch::Leave)
        context->ProcessMouseMove(px, py, 0);
    switch (kind) {
    case Touch::Press: context->ProcessMouseButtonDown(0, 0); break;
    case Touch::Release: context->ProcessMouseButtonUp(0, 0); break;
    case Touch::Wheel: context->ProcessMouseWheel(Rml::Vector2f(0.0f, wheel), 0); break;
    case Touch::Leave: context->ProcessMouseLeave(); break;
    case Touch::Move: break;
    }
    touched = true;
    return true;
}

qint64 DisplayDocument::waiting() const {
    if (!due())
        return 0;
    if (!drawn)
        return std::numeric_limits<qint64>::max() / 2;
    // Touched, its power changed: before every other but one never drawn.
    if (touched || poweredNow != drawnOn)
        return std::numeric_limits<qint64>::max() / 4;
    qint64 interval = seconds > 0.0f ? qint64(1000.0f * seconds) : PicturesRetry;
    if (!drawnReady)
        interval = std::min(interval, StartRefresh);
    // A camera's new picture (task scripting 11): due since its last draw.
    if (viewsChanged())
        interval = 0;
    return last.elapsed() - (picturesPending ? std::min(interval, PicturesRetry) : interval);
}

// The data model's values: the clock's, a platform's trains, a station's
// departures and arrivals, the train for a car's display (Train, Car), the
// car for Car.
void DisplayDocument::fill(const QDateTime &now, const Data &data) {
    Model &m = *model;
    m.time = now.toString("HH:mm").toStdString();
    m.date = now.toString("yyyy-MM-dd").toStdString();
    m.hours = now.time().hour();
    m.minutes = now.time().minute();
    m.seconds = now.time().second();
    m.year = now.date().year();
    m.month = now.date().month();
    m.day = now.date().day();
    m.clock = now.time().msecsSinceStartOfDay() / 1000.0;
    m.sun = data.sun;
    m.station = data.station.toStdString();
    modelPlatform(m, data.platform);
    m.departures.clear();
    m.arrivals.clear();
    m.trains.clear();
    if (takes == ::ShapeDisplays::Display::Input::Station) {
        for (const Row &row : data.departures)
            m.departures.push_back(modelRow(row));
        for (const Row &row : data.arrivals)
            m.arrivals.push_back(modelRow(row));
    } else if (takes == ::ShapeDisplays::Display::Input::Platform) {
        for (const Row &row : data.trains)
            m.trains.push_back(modelRow(row));
    }
    const bool eng = takes == ::ShapeDisplays::Display::Input::Eng;
    const bool car = takes == ::ShapeDisplays::Display::Input::Car || eng;
    m.train = takes == ::ShapeDisplays::Display::Input::Train || car ? modelTrain(data.train) : ModelTrain();
    m.car = car ? modelCar(data.car) : ModelCar();
    m.eng = eng ? modelEng(data.eng) : ModelEng();
    m.cab = eng ? modelEng(data.cab) : ModelEng();
    m.params = modelExtra(data.params);
    m.device.on = data.device.on;
    m.device.onFor = data.device.on ? std::max(0.0, data.device.onFor) : 0.0;
}

void DisplayDocument::draw(Renderer &renderer, const QDateTime &now, const Data &data) {
    if (broken)
        return;
    if (!display) {
        display = std::make_unique<Display>(pixels.width(), pixels.height());
        display->setBottomRowFirst(bottomRows);
        model = std::make_unique<Model>();
        Rml::Context *context = display->context();
        Rml::DataModelConstructor constructor = context != nullptr ? context->CreateDataModel("display")
                                                                   : Rml::DataModelConstructor();
        if (!constructor) {
            broken = true;
            return;
        }
        Rml::VariableDefinition *text = constructor.GetDataTypeRegister()->GetDefinition<Rml::String>();
        constructor.RegisterCustomDataVariableDefinition<ModelExtra>(Rml::MakeUnique<ExtraDefinition>(text));
        constructor.RegisterCustomDataVariableDefinition<ModelEng>(Rml::MakeUnique<EngDefinition>(
                constructor.GetDataTypeRegister()->GetDefinition<double>(),
                constructor.GetDataTypeRegister()->GetDefinition<bool>(), text));
        if (auto door = constructor.RegisterStruct<ModelDoor>()) {
            door.RegisterMember("position", &ModelDoor::position);
            door.RegisterMember("width", &ModelDoor::width);
            door.RegisterMember("side", &ModelDoor::side);
        }
        constructor.RegisterArray<std::vector<ModelDoor>>();
        if (auto car = constructor.RegisterStruct<ModelCar>()) {
            car.RegisterMember("index", &ModelCar::index);
            car.RegisterMember("number", &ModelCar::number);
            car.RegisterMember("tags", &ModelCar::tags);
            car.RegisterMember("kind", &ModelCar::kind);
            car.RegisterMember("name", &ModelCar::name);
            car.RegisterMember("eng", &ModelCar::eng);
            car.RegisterMember("length", &ModelCar::length);
            car.RegisterMember("doors", &ModelCar::doors);
            car.RegisterMember("maxSpeed", &ModelCar::maxSpeed);
            car.RegisterMember("flipped", &ModelCar::flipped);
        }
        constructor.RegisterArray<std::vector<ModelCar>>();
        if (auto stop = constructor.RegisterStruct<ModelStop>()) {
            stop.RegisterMember("station", &ModelStop::station);
            stop.RegisterMember("platform", &ModelStop::platform);
            stop.RegisterMember("platform_number", &ModelStop::platformNumber);
            stop.RegisterMember("edge", &ModelStop::edge);
            stop.RegisterMember("arrives", &ModelStop::arrives);
            stop.RegisterMember("departs", &ModelStop::departs);
            stop.RegisterMember("passed", &ModelStop::passed);
            stop.RegisterMember("km", &ModelStop::km);
            stop.RegisterMember("km_text", &ModelStop::kmText);
            stop.RegisterMember("speed", &ModelStop::speed);
            stop.RegisterMember("speed_text", &ModelStop::speedText);
        }
        constructor.RegisterArray<std::vector<ModelStop>>();
        if (auto device = constructor.RegisterStruct<ModelDevice>()) {
            device.RegisterMember("on", &ModelDevice::on);
            device.RegisterMember("on_for", &ModelDevice::onFor);
            device.RegisterMember("ready", &ModelDevice::ready);
            device.RegisterMember("time", &ModelDevice::time);
        }
        if (auto row = constructor.RegisterStruct<ModelRow>()) {
            row.RegisterMember("time", &ModelRow::time);
            row.RegisterMember("id", &ModelRow::id);
            registerFields(row);
            row.RegisterMember("platform", &ModelRow::platform);
            row.RegisterMember("platform_number", &ModelRow::platformNumber);
            row.RegisterMember("edge", &ModelRow::edge);
            row.RegisterMember("delay", &ModelRow::delay);
            row.RegisterMember("arrives", &ModelRow::arrives);
            row.RegisterMember("departs", &ModelRow::departs);
            row.RegisterMember("extra", &ModelRow::extra);
            row.RegisterMember("stops", &ModelRow::stops);
            row.RegisterMember("cars", &ModelRow::cars);
        }
        constructor.RegisterArray<std::vector<ModelRow>>();
        if (auto item = constructor.RegisterStruct<ModelAheadItem>()) {
            item.RegisterMember("kind", &ModelAheadItem::kind);
            item.RegisterMember("distance", &ModelAheadItem::distance);
            item.RegisterMember("distance_text", &ModelAheadItem::distanceText);
            item.RegisterMember("speed", &ModelAheadItem::speed);
            item.RegisterMember("speed_text", &ModelAheadItem::speedText);
            item.RegisterMember("speed_kind", &ModelAheadItem::speedKind);
            item.RegisterMember("aspect", &ModelAheadItem::aspect);
            item.RegisterMember("side", &ModelAheadItem::side);
            item.RegisterMember("text", &ModelAheadItem::text);
            item.RegisterMember("authority", &ModelAheadItem::authority);
            item.RegisterMember("length", &ModelAheadItem::length);
            item.RegisterMember("enabled", &ModelAheadItem::enabled);
            item.RegisterMember("exact", &ModelAheadItem::exact);
        }
        constructor.RegisterArray<std::vector<ModelAheadItem>>();
        if (auto ahead = constructor.RegisterStruct<ModelAhead>()) {
            ahead.RegisterMember("known", &ModelAhead::known);
            ahead.RegisterMember("speed", &ModelAhead::speed);
            ahead.RegisterMember("projected", &ModelAhead::projected);
            ahead.RegisterMember("limit", &ModelAhead::limit);
            ahead.RegisterMember("gradient", &ModelAhead::gradient);
            ahead.RegisterMember("milepost", &ModelAhead::milepost);
            ahead.RegisterMember("has_milepost", &ModelAhead::hasMilepost);
            ahead.RegisterMember("speed_text", &ModelAhead::speedText);
            ahead.RegisterMember("projected_text", &ModelAhead::projectedText);
            ahead.RegisterMember("limit_text", &ModelAhead::limitText);
            ahead.RegisterMember("control", &ModelAhead::control);
            ahead.RegisterMember("why", &ModelAhead::why);
            ahead.RegisterMember("direction", &ModelAhead::direction);
            ahead.RegisterMember("signal_mode", &ModelAhead::signalMode);
            ahead.RegisterMember("metric_route", &ModelAhead::metricRoute);
            ahead.RegisterMember("rear_free", &ModelAhead::rearFree);
            ahead.RegisterMember("items", &ModelAhead::items);
        }
        if (auto row = constructor.RegisterStruct<ModelBookRow>()) {
            row.RegisterMember("kind", &ModelBookRow::kind);
            row.RegisterMember("name", &ModelBookRow::name);
            row.RegisterMember("distance", &ModelBookRow::distance);
            row.RegisterMember("km", &ModelBookRow::km);
            row.RegisterMember("km_text", &ModelBookRow::kmText);
            row.RegisterMember("km_from_posts", &ModelBookRow::kmFromPosts);
            row.RegisterMember("speed", &ModelBookRow::speed);
            row.RegisterMember("speed_text", &ModelBookRow::speedText);
            row.RegisterMember("speed_changes", &ModelBookRow::speedChanges);
            row.RegisterMember("stop", &ModelBookRow::stop);
            row.RegisterMember("arrives", &ModelBookRow::arrives);
            row.RegisterMember("departs", &ModelBookRow::departs);
            row.RegisterMember("passes", &ModelBookRow::passes);
            row.RegisterMember("arrival", &ModelBookRow::arrival);
            row.RegisterMember("departure", &ModelBookRow::departure);
            row.RegisterMember("passing", &ModelBookRow::passing);
            row.RegisterMember("arrives_half", &ModelBookRow::arrivesHalf);
            row.RegisterMember("departs_half", &ModelBookRow::departsHalf);
            row.RegisterMember("passes_half", &ModelBookRow::passesHalf);
            row.RegisterMember("estimated", &ModelBookRow::estimated);
            row.RegisterMember("passed", &ModelBookRow::passed);
            row.RegisterMember("locos", &ModelBookRow::locos);
            row.RegisterMember("mass", &ModelBookRow::mass);
            row.RegisterMember("length", &ModelBookRow::length);
            row.RegisterMember("top_speed", &ModelBookRow::topSpeed);
            row.RegisterMember("top_speed_text", &ModelBookRow::topSpeedText);
        }
        constructor.RegisterArray<std::vector<ModelBookRow>>();
        if (auto book = constructor.RegisterStruct<ModelBook>()) {
            book.RegisterMember("known", &ModelBook::known);
            book.RegisterMember("metric", &ModelBook::metric);
            book.RegisterMember("at", &ModelBook::at);
            book.RegisterMember("current", &ModelBook::current);
            book.RegisterMember("rows", &ModelBook::rows);
        }
        if (auto train = constructor.RegisterStruct<ModelTrain>()) {
            train.RegisterMember("id", &ModelTrain::id);
            registerFields(train);
            train.RegisterMember("state", &ModelTrain::state);
            train.RegisterMember("at", &ModelTrain::at);
            train.RegisterMember("next", &ModelTrain::next);
            train.RegisterMember("previous", &ModelTrain::previous);
            train.RegisterMember("platform", &ModelTrain::platform);
            train.RegisterMember("platform_number", &ModelTrain::platformNumber);
            train.RegisterMember("edge", &ModelTrain::edge);
            train.RegisterMember("departs", &ModelTrain::departs);
            train.RegisterMember("arrives", &ModelTrain::arrives);
            train.RegisterMember("distance", &ModelTrain::distance);
            train.RegisterMember("delay", &ModelTrain::delay);
            train.RegisterMember("stops", &ModelTrain::stops);
            train.RegisterMember("extra", &ModelTrain::extra);
            train.RegisterMember("cars", &ModelTrain::cars);
            train.RegisterMember("reversed", &ModelTrain::reversed);
            train.RegisterMember("ahead", &ModelTrain::ahead);
            train.RegisterMember("book", &ModelTrain::book);
        }
        Model &m = *model;
        registerDocumentFunctions(constructor);
        constructor.Bind("time", &m.time);
        constructor.Bind("clock", &m.clock);
        constructor.Bind("sun", &m.sun);
        constructor.Bind("date", &m.date);
        constructor.Bind("hours", &m.hours);
        constructor.Bind("minutes", &m.minutes);
        constructor.Bind("seconds", &m.seconds);
        constructor.Bind("year", &m.year);
        constructor.Bind("month", &m.month);
        constructor.Bind("day", &m.day);
        constructor.Bind("station", &m.station);
        constructor.Bind("platform", &m.platform);
        constructor.Bind("platform_number", &m.platformNumber);
        constructor.Bind("edge", &m.edge);
        constructor.Bind("departures", &m.departures);
        constructor.Bind("arrivals", &m.arrivals);
        constructor.Bind("trains", &m.trains);
        constructor.Bind("train", &m.train);
        constructor.Bind("car", &m.car);
        constructor.Bind("eng", &m.eng);
        constructor.Bind("cab", &m.cab);
        constructor.Bind("device", &m.device);
        constructor.Bind("params", &m.params);
        m.handle = constructor.GetModelHandle();
        // Its lists filled before it loads: its loops find their rows; its
        // Lua's `display` too (its onload).
        fill(now, data);
        storeLuaData();
        useLuaData();
        const Runtime::Reporting reporting(file);
        if (!display->load(file)) {
            broken = true;
            //% "The display document %1 did not load (its errors are in the log)."
            displayMessage(true, qtTrId("displays.document.load").arg(file));
            return;
        }
        // Its pictures of cameras' views (task scripting 11): the texture
        // of the camera of that name, its car's or its train's.
        display->setViews([this](const QString &name) {
            const std::shared_ptr<ViewSurface> s = viewSurfaces().find(viewOwner, name);
            return s ? s->texture : 0u;
        });
        // Its device's start (task scripting 08).
        start = std::make_unique<DeviceStart>();
        start->read(display->document());
        if (const Rml::ElementDocument *body = display->document()) {
            const QString surface = QString::fromStdString(body->GetAttribute<Rml::String>("surface", "")).toLower();
            ownSurface = surface == QLatin1String("paper") ? 1 : surface == QLatin1String("glass") ? 0 : -1;
        }
    }
    const Runtime::Reporting reporting(file);
    static const bool timingLog = qEnvironmentVariableIsSet("TSRE_DISPLAY_LOG");
    QElapsedTimer timing;
    timing.start();
    display->resetCounts();
    fill(now, data);
    {
        // Its start's state change runs its Lua (devicestate): its own
        // `display` (its last draw's) in place.
        useLuaData();
        Script::State::Deadline deadline(Runtime::get()->lua());
        model->device.ready = start->apply(model->device.on, model->device.onFor);
        model->device.time = model->device.on ? model->device.onFor / start->scale() : 0.0;
    }
    model->handle.DirtyAllVariables();
    // Its Lua's `display`: the data model's values as tables.
    storeLuaData();
    useLuaData();
    const double fillMs = double(timing.nsecsElapsed()) * 1e-6;
    timing.restart();
    if (Rml::ElementDocument *document = display->document()) {
        // Its Lua, under a deadline of its own.
        Script::State::Deadline deadline(Runtime::get()->lua());
        Rml::Dictionary parameters;
        parameters["time"] = double(now.time().msecsSinceStartOfDay()) / 1000.0;
        // Real seconds (task scripting 13): the clock RmlUi's animations run
        // on, going on where the world's clock stands (the editor, a pause).
        if (Rml::SystemInterface *system = Rml::GetSystemInterface())
            parameters["real"] = system->GetElapsedTime();
        document->DispatchEvent("displayupdate", parameters);
    }
    const double luaMs = double(timing.nsecsElapsed()) * 1e-6;
    timing.restart();
    display->update();
    const double updateMs = double(timing.nsecsElapsed()) * 1e-6;
    display->draw(renderer);
    if (timingLog) {
        RenderInterface *ri = display->counts();
        long long vertices = 0;
        for (const UiDrawList::Draw &d : ri->list().draws) {
            const auto g = ri->list().geometries.find(d.geometry);
            if (g != ri->list().geometries.end())
                vertices += (long long)g->second.vertices.size();
        }
        int elements = 0;
        std::function<void(Rml::Element *)> count = [&](Rml::Element *e) {
            ++elements;
            for (int i = 0; i < e->GetNumChildren(); ++i)
                count(e->GetChild(i));
        };
        if (display->document())
            count(display->document());
        QString shaders, filters;
        for (const auto &s : ri->counts.shaders)
            shaders += QString("%1x%2 ").arg(QString::fromStdString(s.first)).arg(s.second);
        for (const auto &f : ri->counts.filters)
            filters += QString("%1x%2 ").arg(QString::fromStdString(f.first)).arg(f.second);
        qInfo().noquote() << QString("display-time %1 fill %2 lua %3 update %4 render %5 gl %6 ms | draws %7 "
                                     "vertices %8 compiled %9 (%10 v) elements %11 | clipmask %12 (renders %13) "
                                     "layers %14 | shaders %15| filters %16")
                .arg(QFileInfo(file).fileName()).arg(fillMs, 0, 'f', 3).arg(luaMs, 0, 'f', 3)
                .arg(updateMs, 0, 'f', 3).arg(display->renderMs, 0, 'f', 3).arg(display->glMs, 0, 'f', 3)
                .arg(ri->list().draws.size()).arg(vertices).arg(ri->counts.compiles).arg(ri->counts.compiledVertices)
                .arg(elements).arg(ri->counts.clipMaskEnables).arg(ri->counts.clipMaskRenders)
                .arg(ri->counts.layers).arg(shaders).arg(filters);
    }
    picturesPending = display->picturesPending();
    views = display->viewNames();
    viewVersions.clear();
    for (const QString &name : views) {
        const std::shared_ptr<ViewSurface> s = viewSurfaces().find(viewOwner, name);
        viewVersions.push_back(s ? s->version : 0);
    }
    drawn = true;
    touched = false;
    drawnOn = model->device.on;
    drawnReady = !model->device.on || model->device.ready;
    last.start();
}

UiDrawList *DisplayDocument::drawList() {
    if (broken || !display || display->document() == nullptr)
        return nullptr;
    return &display->render();
}

unsigned int DisplayDocument::texture() const {
    return display ? display->texture() : 0;
}

void DisplayDocument::release(Renderer &renderer) {
    if (display)
        display->release(renderer);
    drawn = false;
}

}
