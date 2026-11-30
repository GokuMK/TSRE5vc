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
#include <tsre/ui/UiDeviceStart.h>
#include <tsre/ui/UiDocumentFunctions.h>
#include <tsre/ui/UiRuntime.h>
#include <tsre/tdb/StationPlatforms.h>
#include <tsre/sim/TrackAhead.h>
#include <tsre/units/Units.h>
#include <tsre/script/ScriptState.h>
#include <tsre/ErrorMessage.h>
#include <tsre/ErrorMessagesLib.h>

#include <QSet>
#include <RmlUi/Core.h>
#include <cmath>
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
struct ModelCar {
    int index = 0;
    Rml::String number, tags, kind, name;
    ModelEng eng;
};

// A stop of the data model's train or row.
struct ModelStop {
    Rml::String station, platform, platformNumber, edge, arrives, departs;
    bool passed = false;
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
    bool enabled = false;
};

struct ModelAhead {
    bool known = false;
    double speed = 0.0, projected = 0.0, limit = 0.0, gradient = 0.0, milepost = 0.0;
    Rml::String speedText, projectedText, limitText, control, why;
    int direction = 0;
    bool signalMode = true, hasMilepost = false, metricRoute = true, rearFree = true;
    std::vector<ModelAheadItem> items;
};

struct ModelTrain : ModelFields {
    Rml::String id, state, at, next, previous, platform, platformNumber, edge, departs, arrives, distance, delay;
    std::vector<ModelStop> stops;
    ModelExtra extra;
    std::vector<ModelCar> cars;
    ModelAhead ahead;
};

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
    return {car.index, car.number.toStdString(), car.tags.toStdString(), car.kind.toStdString(),
            car.name.toStdString(), modelEng(car.eng)};
}

ModelStop modelStop(const DisplayDocument::Stop &stop) {
    ModelStop out;
    out.station = stop.station.toStdString();
    modelPlatform(out, stop.platform);
    out.arrives = stop.arrives.toStdString();
    out.departs = stop.departs.toStdString();
    out.passed = stop.passed;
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

DisplayDocument::~DisplayDocument() = default;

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
            || (picturesPending && last.elapsed() >= PicturesRetry);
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
    Rml::Element *focus = context->GetFocusElement();
    if (focus == nullptr || focus == context->GetRootElement()) {
        document->Focus();
        focus = context->GetFocusElement();
    }
    const Rml::String tag = focus != nullptr ? focus->GetTagName() : Rml::String();
    const Rml::String type = focus != nullptr ? focus->GetAttribute<Rml::String>("type", "text") : Rml::String();
    const bool field = tag == "textarea" || (tag == "input" && (type == "text" || type == "password"));
    const Rml::Input::KeyIdentifier identifier = keyIdentifier(key);
    const int state = keyModifiers(modifiers);
    // RmlUi's: true when no handler stopped the event.
    bool taken = false;
    if (identifier != Rml::Input::KI_UNKNOWN)
        taken = !(pressed ? context->ProcessKeyDown(identifier, state) : context->ProcessKeyUp(identifier, state));
    if (pressed && field && !text.isEmpty() && text.at(0).isPrint()
            && !(modifiers & (Qt::ControlModifier | Qt::MetaModifier)))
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
        if (auto car = constructor.RegisterStruct<ModelCar>()) {
            car.RegisterMember("index", &ModelCar::index);
            car.RegisterMember("number", &ModelCar::number);
            car.RegisterMember("tags", &ModelCar::tags);
            car.RegisterMember("kind", &ModelCar::kind);
            car.RegisterMember("name", &ModelCar::name);
            car.RegisterMember("eng", &ModelCar::eng);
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
            train.RegisterMember("ahead", &ModelTrain::ahead);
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
        // Its lists filled before it loads: its loops find their rows.
        fill(now, data);
        const Runtime::Reporting reporting(file);
        if (!display->load(file)) {
            broken = true;
            //% "The display document %1 did not load (its errors are in the log)."
            displayMessage(true, qtTrId("displays.document.load").arg(file));
            return;
        }
        // Its device's start (task scripting 08).
        start = std::make_unique<DeviceStart>();
        start->read(display->document());
        if (const Rml::ElementDocument *body = display->document()) {
            const QString surface = QString::fromStdString(body->GetAttribute<Rml::String>("surface", "")).toLower();
            ownSurface = surface == QLatin1String("paper") ? 1 : surface == QLatin1String("glass") ? 0 : -1;
        }
    }
    const Runtime::Reporting reporting(file);
    fill(now, data);
    {
        // Its start's state change runs its Lua (devicestate).
        Script::State::Deadline deadline(Runtime::get()->lua());
        model->device.ready = start->apply(model->device.on, model->device.onFor);
        model->device.time = model->device.on ? model->device.onFor / start->scale() : 0.0;
    }
    model->handle.DirtyAllVariables();
    if (Rml::ElementDocument *document = display->document()) {
        // Its Lua, under a deadline of its own.
        Script::State::Deadline deadline(Runtime::get()->lua());
        Rml::Dictionary parameters;
        parameters["time"] = double(now.time().msecsSinceStartOfDay()) / 1000.0;
        document->DispatchEvent("displayupdate", parameters);
    }
    display->update();
    display->draw(renderer);
    picturesPending = display->picturesPending();
    drawn = true;
    touched = false;
    drawnOn = model->device.on;
    drawnReady = !model->device.on || model->device.ready;
    last.start();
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
