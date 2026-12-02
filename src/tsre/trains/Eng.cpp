/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors. 
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later. 
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <QHash>
#include <QSet>
#include <tsre/ErrorMessagesLib.h>
#include <tsre/ErrorMessage.h>
#include <tsre/shape/ShapeLod.h>
#include <tsre/world/objects/WorldObj.h>
#include <tsre/fileFunctions/ContentPath.h>
#include <tsre/trains/Eng.h>
#include <tsre/maszyna/MaszynaVehicle.h>
#include <tsre/maszyna/E3dFile.h>
#include <tsre/maszyna/MaszynaFiz.h>
#include <tsre/trains/EngLights.h>
#include <tsre/trains/CarLights.h>
#include <tsre/map/MapFeatures.h>
#include <tsre/fileFunctions/FileBuffer.h>
#include <tsre/fileFunctions/ReadFile.h>
#include <tsre/shape/ShapeLib.h>
#include <tsre/shape/ComplexShape.h>
#include <QDebug>
#include <QFile>
#include <QMatrix4x4>
#include <algorithm>
#include <limits>
#include <tsre/Game.h>
#include <settings/SettingsAccess.h>
#include <tsre/trains/VehiclePreload.h>
#include <tsre/renderer/Renderer.h>
#include <tsre/renderer/ExhaustParticles.h>
#include <tsre/ogl/GLUU.h>
#include <tsre/ogl/OglObj.h>
#include <tsre/math3d/GLMatrix.h>
#include <tsre/tdb/TDB.h>
#include <tsre/tdb/Ruch.h>
#include <tsre/sound/CarSounds.h>
#include <tsre/sound/SoundBank.h>
#include <tsre/sound/SoundSource.h>
#include <tsre/sound/SoundSystem.h>
#include <tsre/sound/TrackSound.h>
#include <tsre/trains/PlayDriver.h>
#include <tsre/tdb/TRitem.h>
#include <tsre/trains/TrainNetworkEng.h>
#include <tsre/geo/GeoCoordinates.h>
#include <shapeViewer/ContentHierarchyInfo.h>
#include <tsre/world/ObjectBorders.h>
#include <QElapsedTimer>
#include <tsre/trains/CarPlacement.h>
#include <tsre/ui/UiRouteDisplays.h>
#include <tsre/ui/UiShapeDisplays.h>
#include <tsre/ui/UiDisplayDocument.h>
#include <tsre/shape/ShapeControls.h>
#include <QFileInfo>
#include <QMutex>
#include <QThreadPool>
#include <cmath>

namespace {

// A rolling stock problem in the editor's error list, each once (a shared
// include's are found again by every vehicle including it); true the
// first time.
bool reportProblem(const SimisDocument::Problem &p) {
    static QMutex lock;
    static QSet<QString> reported;
    const QString where = p.line > 0 ? QString("%1:%2").arg(p.file).arg(p.line) : p.file;
    const QString text = QString("Rolling stock %1: %2").arg(where, p.message);
    {
        QMutexLocker guard(&lock);
        if (reported.contains(text))
            return false;
        reported.insert(text);
    }
    ErrorMessagesLib::PushErrorMessage(new ErrorMessage(ErrorMessage::Type_Warning, ErrorMessage::Source_Other, text));
    return true;
}

// The way along the track from an end of a car toward its rear (as its
// consist lists it), relative to `at` (the end's place, getCurrentPosition)
// in at's tile: a place half a metre on along the end's node (the other way,
// reversed, near the node's end); false where the node cannot tell.
bool towardRear(const Ruch &end, const float *at, float *out) {
    const float step = 0.5f;
    float distance = end.nodeDistance() - step * end.nodeWay();
    float sign = 1.0f;
    if (distance < 0.0f || distance > end.nodeSpan()) {
        distance = end.nodeDistance() + step * end.nodeWay();
        sign = -1.0f;
    }
    float p[8];
    if (distance < 0.0f || distance > end.nodeSpan()
            || !Game::trackDB->getDrawPositionOnTrNode(p, end.nodeIndex(), distance))
        return false;
    out[0] = sign * (p[0] + 2048 * (p[5] - at[5]) - at[0]);
    out[1] = sign * (p[1] - at[1]);
    out[2] = sign * (p[2] + 2048 * (p[6] - at[6]) - at[2]);
    const float length = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
    if (length < 1e-4f)
        return false;
    for (int i = 0; i < 3; ++i)
        out[i] /= length;
    return true;
}

QElapsedTimer &animationTimer() {
    static QElapsedTimer timer;
    if (!timer.isValid())
        timer.start();
    return timer;
}

}

Eng::Eng() {
    
}

Eng::Eng(Eng *o) {
    // Its file's data shared, not copied (task driving 01).
    definition = o->definition;
    name = o->name;
    path = o->path;
    pathid = o->pathid;
    hashid = o->hashid;
    flip = o->flip;
    loaded = o->loaded;
    kierunek = o->kierunek;
    ref = o->ref;
}

Eng::~Eng() {
    if (cabPickerLoad.valid())
        cabPickerLoad.get();
    releaseFreightStates();
    dropDisplays();
    dropCabDisplays();
    if (posedShape != nullptr)
        posedShape->releaseState(posedState);
    if (posedCab != nullptr)
        posedCab->releaseState(posedCabState);
    delete carAnimation;
    delete carLights;
    delete ruch1;
    delete ruch2;
    delete cabSound;
    delete outsideSound;
    delete trackSound;
    delete soundData;
    delete driver;
}

float Eng::soundRegion(bool ahead, int *trackType) {
    if (ruch1 == NULL || Game::trackDB == NULL)
        return -1;
    auto isRegion = [](int id) {
        TRitem *item = Game::trackDB->trackItems[id];
        return item != NULL && item->type == "soundregionitem" && item->trItemSRData != NULL;
    };
    int id = -1;
    const float distance = ruch1->distanceToItem(ahead, 8192, isRegion, &id);
    if (distance >= 0 && trackType != NULL)
        *trackType = (int)Game::trackDB->trackItems[id]->trItemSRData[1];
    return distance;
}

float Eng::soundThrottle() const {
    return driver != NULL ? driver->throttle() : 0;
}

float Eng::soundBrake() const {
    return driver != NULL ? driver->brake() : 1;
}

void Eng::updateSounds(bool lead, int trackType, float speed, float move, float throttle, float brake,
                       float cutoff, float seconds) {
    if (ruch1 == NULL || ruch2 == NULL)
        return;
    if (soundData == NULL)
        soundData = new SoundValues();
    SoundValues &values = *soundData;
    // The cab's sounds and the wheels' inside sound go with the lead (the
    // driven cab, task sound 02).
    if (lead != soundLead) {
        if (!lead) {
            delete cabSound;
            cabSound = NULL;
        }
        cabSoundTried = false;
        delete trackSound;
        trackSound = NULL;
        soundLead = lead;
    }
    const float absSpeed = fabs(speed);
    values.set(Sms::Control::Speed, absSpeed);
    values.distanceTravelled += fabs(move);
    values.set(Sms::Control::WheelRpm, TrainMotion::wheelRpm(absSpeed, definition->wheelRadius > 0 ? definition->wheelRadius : 0.45f));
    // Full brake as a full service application, 50 psi.
    values.set(Sms::Control::BrakeCyl, brake * 50.0f);
    // Curve squeal: smoothed over a second, as the wheels settle.
    const float radius = ruch1->curveRadius();
    const float kilograms = std::isfinite(definition->massKg) && definition->massKg > 0 ? float(definition->massKg) : 50000.0f;
    const float k = std::min(seconds, 1.0f);
    curveForceHeard += (TrainMotion::curveForce(kilograms, absSpeed, radius) - curveForceHeard) * k;
    angleOfAttackHeard += (TrainMotion::angleOfAttack(radius) - angleOfAttackHeard) * k;
    values.set(Sms::Control::CurveForce, curveForceHeard);
    values.set(Sms::Control::AngleOfAttack, angleOfAttackHeard);
    // A car of the driven train: its model's values (task sound 02).
    // Otherwise an engine's Variable1-3 as Open Rails fills them for its
    // type, from the stand-in driver's throttle.
    if (hasSoundInput) {
        values.setFrom(soundInput);
    } else if (definition->type.toLower() == "engine") {
        const QString kind = definition->engType.toLower();
        float variable1 = 0;
        float variable2Target = 0;
        float variable2Rate = 1;
        if (kind.contains("diesel")) {
            variable1 = throttle;
            variable2Target = throttle;
            variable2Rate = 0.2f;
        } else if (kind.contains("electric")) {
            variable1 = throttle * 100;
            variable2Target = throttle * 100;
            variable2Rate = 100;
        } else if (kind.contains("steam")) {
            const float driving = definition->driverWheelRadius > 0 ? definition->driverWheelRadius : 0.9f;
            variable1 = absSpeed / driving / float(M_PI) * 5;
            // Cylinder cocks open while starting.
            variable2Target = throttle > 0 && absSpeed < 3 ? 70 : 0;
            variable2Rate = 1000;
        }
        const float step = variable2Rate * seconds;
        variable2Heard += std::clamp(variable2Target - variable2Heard, -step, step);
        values.set(Sms::Control::Variable1, variable1);
        values.variable1.assign(1, variable1);
        values.set(Sms::Control::Variable2, variable2Heard);
        values.set(Sms::Control::Variable3, 0);
    }

    // The car's middle, and its roll and its centre's rise on canted track
    // (task tracks 16).
    float selev1 = 0.0f, selev2 = 0.0f, pivot1 = 0.0f, pivot2 = 0.0f;
    float *front = ruch1->getCurrentPosition(&selev1, &pivot1);
    const int tileX = (int)front[5];
    const int tileZ = (int)front[6];
    const float x1 = front[0], y1 = front[1], z1 = front[2];
    float *back = ruch2->getCurrentPosition(&selev2, &pivot2);
    const float position[3] = {(x1 + back[0] + 2048 * (back[5] - tileX)) / 2, (y1 + back[1]) / 2,
                               -(z1 + back[2] + 2048 * (back[6] - tileZ)) / 2};
    // Kept for its windows (task sound 03): its model's front.
    {
        float along[3] = {x1 - (back[0] + 2048 * (back[5] - tileX)), y1 - back[1],
                          -(z1 - (back[2] + 2048 * (back[6] - tileZ)))};
        const float length = std::sqrt(along[0] * along[0] + along[1] * along[1] + along[2] * along[2]);
        if (length > 0.001f)
            for (int i = 0; i < 3; ++i)
                soundFront[i] = along[i] / length * (flip ? -1.0f : 1.0f);
        soundPlaced = true;
        // Each window's opening as heard: its animation's, no faster than
        // open in a second (a window without parts is set at once).
        for (int w = 0; w < 4; ++w) {
            const CarAnimation::Group g = CarAnimation::Group(CarAnimation::WindowLeftFront + w);
            const float target = carAnimation != nullptr ? carAnimation->progress(g) : 0.0f;
            windowsHeard[w] += std::clamp(target - windowsHeard[w], -seconds, seconds);
        }
    }

    if (!outsideSoundTried) {
        outsideSoundTried = true;
        // Sounds its definition makes (MaSzyna's, task maszyna 05) in place
        // of the .sms ones.
        if (definition->soundsMaker)
            carSounds = definition->soundsMaker(soundSeed);
        // What reading them found wrong, each once, in the log too: heard
        // in play, where the error list is out of sight (the ET22's horn,
        // its random include missing, 2026-11-12).
        if (carSounds != nullptr) {
            const QString file = definition->maszyna ? definition->maszyna->mmdPath : definition->soundPath;
            for (const QString &problem : carSounds->problems())
                if (reportProblem(SimisDocument::Problem{file, 0, "sounds: " + problem}))
                    qWarning().noquote() << "Rolling stock" << file + ": sounds:" << problem;
        }
        const QString sms = definition->soundPath;
        if (carSounds == nullptr && !sms.isEmpty())
            outsideSound = new SoundSource(sms, SoundSource::Kind::Car, this);
    }
    if (lead && !cabSoundTried) {
        cabSoundTried = true;
        const QString sms = definition->cabSoundPath;
        if (carSounds == nullptr && !sms.isEmpty())
            cabSound = new SoundSource(sms, SoundSource::Kind::Car, this);
    }
    for (SoundSource *source : {outsideSound, cabSound}) {
        if (source == NULL)
            continue;
        source->values() = values;
        source->setLocation(tileX, -tileZ, position);
        source->setCutoffDistance(cutoff);
    }
    if (carSounds != nullptr) {
        CarSounds::Frame frame;
        frame.tileX = tileX;
        frame.tileZ = -tileZ;
        std::copy(position, position + 3, frame.position);
        // Its origin and up as its shape is drawn (CarPlacement::placeCar):
        // a MaSzyna car's sounds are placed in its model's frame, its cab's
        // head too. On canted track raised with the track's centre and
        // leaning with it (task tracks 16).
        const float roll = (selev1 + selev2) / 2.0f;
        frame.position[1] += CarPlacement::RailHeight + CarPlacement::liftOf((pivot1 + pivot2) / 2.0f, roll);
        CarPlacement::bodyUp(frame.up, front, back, roll);
        // Its model's front: toward its front end as the consist lists it,
        // the other way when it is turned.
        float along[3] = {x1 - (back[0] + 2048 * (back[5] - tileX)), y1 - back[1],
                          -(z1 - (back[2] + 2048 * (back[6] - tileZ)))};
        const float length = std::sqrt(along[0] * along[0] + along[1] * along[1] + along[2] * along[2]);
        if (length > 0.001f)
            for (int i = 0; i < 3; ++i)
                frame.front[i] = along[i] / length * (flip ? -1.0f : 1.0f);
        frame.values = &values;
        frame.model = hasSoundInput ? &soundInput : nullptr;
        frame.car = this;
        frame.rain = EngLights::environmentRain();
        frame.train = soundTrain;
        frame.lead = lead;
        frame.seconds = seconds;
        carSounds->set(frame);
        if (!carSounds->trackSounds(trackType)) {
            delete trackSound;
            trackSound = NULL;
            return;
        }
    }
    if (trackSound == NULL)
        trackSound = new TrackSound(this, lead);
    trackSound->setType(trackType);
    trackSound->update(values, cutoff, tileX, -tileZ, position);
}

void Eng::silenceSounds() {
    carSounds.reset();
    // New sounds hear the cab's controls from their next values.
    cabValuesSounded.clear();
    cabControlsSounded = nullptr;
    delete cabSound;
    cabSound = NULL;
    cabSoundTried = false;
    delete outsideSound;
    outsideSound = NULL;
    outsideSoundTried = false;
    delete trackSound;
    trackSound = NULL;
}

const SoundValues *Eng::soundValues() {
    return soundData;
}

Eng::Eng(QString p, QString n) {
    pathid = p + "/" + n;
    pathid = ContentPath::normalize(pathid);
    hashid = ContentPath::key(pathid);
    path = p;
    name = n;
    flip = 0;
    loaded = -1;
    kierunek = false;
    load();
}

Eng::Eng(QString src, QString p, QString n, std::shared_ptr<const VehicleDefinition> read) {
    pathid = src;
    pathid = ContentPath::normalize(pathid);
    hashid = ContentPath::key(pathid);
    path = p;
    name = n;
    flip = 0;
    loaded = -1;
    kierunek = false;
    load(std::move(read));
}

void Eng::load(std::shared_ptr<const VehicleDefinition> read){
    // As Open Rails reads it, its OPENRAILS copy where the setting asks
    // (task driving 01); read ahead when its timetable set was chosen
    // (VehiclePreload), or by EngLib::loadAll's workers (`read`).
    const bool openRails = Settings::boolean("core.content.loading.preferOpenRailsEng");
    definition = std::move(read);
    if (definition == nullptr)
        definition = VehiclePreload::take(path, name, openRails);
    if (definition == nullptr)
        definition = VehicleDefinition::read(path, name, Game::root, openRails, Game::routeFolder());
    // Its problems in the editor's error list, each once.
    const auto report = [](const SimisDocument::Problem &p) { reportProblem(p); };
    if (definition->document)
        for (const SimisDocument::Problem &p : definition->document->problems())
            report(p);
    if (definition->maszyna)
        for (const QString &missing : definition->maszyna->problems)
            report(SimisDocument::Problem{definition->maszyna->mmdPath, 0, "not found: " + missing});
    for (const SimisDocument::Problem &p : definition->problems)
        report(p);
    if (!definition->ok()) {
        qDebug() << pathid << "not exist";
        return;
    }
    loaded = 1;
}

bool Eng::engFilter(QString q){
    if(q == "") return true;
    if(q == "electric" && definition->wagonTypeId == 4)
        return true;
    if(q == "diesel" && definition->wagonTypeId == 5)
        return true;
    if(q == "steam" && definition->wagonTypeId == 6)
        return true;    
    if(q == "carriage" && definition->wagonTypeId == 1)
        return true;
    if(q == "freight" && definition->wagonTypeId == 2)
        return true;
    if(q == "tender" && definition->wagonTypeId == 3)
        return true;   
    return false;
}

bool Eng::couplingFilter(QString q){
    if(q == "") return true;
    for(int i = 0; i < definition->couplings.size(); i++){
       if(q.toLower() == definition->couplings[i].type.toLower()) return true; 
    }
    return false;
}
bool Eng::searchFilter(QString q){
    if(q == "") return true;
    if(definition->displayName.contains(q, Qt::CaseInsensitive)) return true;
    if(definition->engName.contains(q, Qt::CaseInsensitive)) return true;
    if(definition->searchKeywords.contains(q, Qt::CaseInsensitive)) return true;
    return false;
}

QString Eng::getCouplingsName(){
    QString name;
    for(int i = 0; i < definition->couplings.size(); i++){
       if(i != 0) name += " , ";
       name += definition->couplings[i].type; 
    }
    return name;
}

float Eng::getFullWidth(){
    return definition->length();
}

void Eng::select(){
    selected = true;
}

void Eng::unselect(){
    selected = false;
}

bool Eng::isSelected(){
    return selected;
}

void Eng::initBorder(){
    if (borderObj == NULL) {
        borderObj = new OglObj();
        
        float width = this->getFullWidth() / 2;
        
        float* punkty = new float[24];
        float* ptr = punkty;
        
        *ptr++ = 0;
        *ptr++ = 0;
        *ptr++ = -width;
        *ptr++ = 0;
        *ptr++ = 0;
        *ptr++ = width;
        *ptr++ = 0;
        *ptr++ = 6;
        *ptr++ = -width;
        *ptr++ = 0;
        *ptr++ = 6;
        *ptr++ = width;
        
        *ptr++ = 0;
        *ptr++ = 0;
        *ptr++ = -width;
        *ptr++ = 0;
        *ptr++ = 6;
        *ptr++ = -width;
        *ptr++ = 0;
        *ptr++ = 0;
        *ptr++ = width;
        *ptr++ = 0;
        *ptr++ = 6;
        *ptr++ = width;
        borderObj->setMaterial(1.0, 0.0, 0.0);
        borderObj->init(punkty, ptr-punkty, RenderItem::V, GL_LINES);
        delete[] punkty;
    }
}

void Eng::pushDrawBorder(RenderQueue &queue){
    initBorder();
    borderObj->pushRenderItem(queue);
}

void Eng::pushDrawBorder3d(RenderQueue &queue) {
    if (!ObjectBorders::shown)
        return;
    if (borderObj3d == NULL) {
        borderObj3d = new OglObj();

        float width = this->getFullWidth() / 2;

        float* punkty = new float[96];
        float* ptr = punkty;

        float sizexx = definition->size[0] / 2.0;
        for (int j = 0; j <= 1; j++)
            for (int i = -1; i <= 1; i += 2) {
                *ptr++ = sizexx*i;
                *ptr++ = definition->size[1]*j;
                *ptr++ = -width;
                *ptr++ = sizexx*i;
                *ptr++ = definition->size[1]*j;
                *ptr++ = width;
            }
        for (int j = 0; j <= 1; j++)
            for (int i = -1; i <= 1; i += 2) {
                *ptr++ = sizexx;
                *ptr++ = definition->size[1]*j;
                *ptr++ = width*i;
                *ptr++ = -sizexx;
                *ptr++ = definition->size[1]*j;
                *ptr++ = width*i;
            }
        for (int j = -1; j <= 1; j += 2)
            for (int i = -1; i <= 1; i += 2) {
                *ptr++ = sizexx*j;
                *ptr++ = 0;
                *ptr++ = width*i;
                *ptr++ = sizexx*j;
                *ptr++ = definition->size[1];
                *ptr++ = width*i;
            }
        borderObj3d->setMaterial(1.0, 0.0, 0.0);
        borderObj3d->init(punkty, ptr - punkty, RenderItem::V, GL_LINES);
        delete[] punkty;
    }

    borderObj3d->pushRenderItem(queue);
}

void Eng::updateSim(float deltaTime){
    // A stand-in driver until TSRE simulates trains; throttle and brake
    // follow from its speed. Choose its mode here: Sine runs and stands in
    // turn (22 m/s, a 160 s period), Constant runs at 40 m/s from the start
    // (the old test drive). TSRE_PLAY_TOP_SPEED (m/s) and TSRE_PLAY_PERIOD
    // (s) override the speed and period.
    if(driver == NULL){
        const PlayDriver::Mode mode = PlayDriver::Mode::Sine;
        const float defaultSpeed = mode == PlayDriver::Mode::Constant ? 40 : 22;
        const float top = qEnvironmentVariableIsSet("TSRE_PLAY_TOP_SPEED") ? qEnvironmentVariable("TSRE_PLAY_TOP_SPEED").toFloat() : defaultSpeed;
        const float period = qEnvironmentVariableIsSet("TSRE_PLAY_PERIOD") ? qEnvironmentVariable("TSRE_PLAY_PERIOD").toFloat() : 160;
        driver = new PlayDriver(mode, top, period);
    }
    if(!Game::useNetworkEng){
        driver->run(deltaTime);
        currentSpeed = driver->speed();
    }
    if(Game::useNetworkEng) {
        static IghCoordinate* igh = new IghCoordinate();
        static LatitudeLongitudeCoordinate* latlon = new LatitudeLongitudeCoordinate();
        static PreciseTileCoordinate* coords = new PreciseTileCoordinate();
        if(networkEng == NULL){
            networkEng = new TrainNetworkEng();
        }
        currentSpeed = networkEng->getSpeed();
        driver->follow(currentSpeed, deltaTime);
        
        float data[4];
        data[0] = getCurrentElevation();
        if(isBroken())
            data[0] = 666;
        data[1] = getTotalDistanceDownPath();
        float cpos[8];
        getCameraPosition((float*)cpos);
        coords->setTWxyz(cpos[0], -cpos[1], cpos[2], cpos[3], cpos[4]);
        Game::GeoCoordConverter->ConvertToInternal(coords, igh);
        Game::GeoCoordConverter->ConvertToLatLon(igh, latlon);
        data[2] = latlon->Latitude;
        data[3] = latlon->Longitude;
        networkEng->writeData(data);
    } 
    
    if(Game::soundEnabled && SoundSystem::running()){
        if(ruch1->onJunction > 0){
            // A click at junctions, if the engine has one.
            static QHash<QString, bool> clicks;
            const QString click = path + "/j1.wav";
            if(!clicks.contains(click))
                clicks.insert(click, QFile::exists(click));
            if(clicks.value(click)){
                float *pos = ruch1->getCurrentPosition();
                const float at[3] = {pos[0], pos[1], -pos[2]};
                SoundSystem::playOnce(click, (int)pos[5], -(int)pos[6], at);
            }
            ruch1->onJunction = 0;
        }
    }
}

const EngLights *Eng::getLights() {
    if (definition->maszyna != nullptr)
        return maszynaLights();
    return definition->lights != nullptr ? definition->lights->lights() : nullptr;
}

// A MaSzyna car's lamps and smoke sources from its model, once its shape has
// loaded it (the model the shape holds: no second read), the lamps with its
// .fiz's Headlights: colour and strengths (task maszyna 07).
bool Eng::findMaszynaParts() {
    if (maszynaPartsLooked)
        return true;
    const long long int shapeLibId = reinterpret_cast<long long int>(Game::currentShapeLib);
    const int shapeId = shapeIds.value(shapeLibId, -1);
    ComplexShape *carShape = shapeId >= 0 ? Game::currentShapeLib->shape[shapeId] : nullptr;
    if (definition->maszyna == nullptr || carShape == nullptr || !carShape->isLoaded())
        return false;
    maszynaPartsLooked = true;
    QString error;
    const std::shared_ptr<const E3dModel> model = E3dFile::read(carShape->getPathId(), &error);
    if (model == nullptr)
        return true;
    const MaszynaFiz &fiz = definition->maszyna->physics();
    const int rgb[3] = {int(fiz.number(u"Headlights", u"LampRed", -1.0)),
                        int(fiz.number(u"Headlights", u"LampGreen", -1.0)),
                        int(fiz.number(u"Headlights", u"LampBlue", -1.0))};
    auto lamps = std::make_shared<MaszynaLamps::Lamps>(MaszynaLamps::find(
            *model, rgb, float(fiz.number(u"Headlights", u"DimmedMultiplier")),
            float(fiz.number(u"Headlights", u"NormalMultiplier")),
            float(fiz.number(u"Headlights", u"HighBeamMultiplier")),
            float(fiz.number(u"Headlights", u"HighbeamDimmedMultiplier"))));
    if (!lamps->lamps.isEmpty())
        maszynaLamps = lamps;
    maszynaSmoke = MaszynaSmoke::find(*model);
    return true;
}

// A MaSzyna car's lights, lit as its train and its cab say (task maszyna
// 07). Each lit set's lights are kept: CarLights holds them by address, and
// they are few.
const EngLights *Eng::maszynaLights() {
    if (!findMaszynaParts() || maszynaLamps == nullptr)
        return nullptr;
    // The cones' order follows the train's way: its leading end's first.
    const quint64 lit = MaszynaLamps::lit(*maszynaLamps, lightsTrain, maszynaCab);
    std::shared_ptr<EngLights> &set = maszynaLightSets[lit | (lightsTrain.reversed ? quint64(1) << 62 : 0)];
    if (set == nullptr)
        set = MaszynaLamps::lights(*maszynaLamps, lit, lightsTrain.reversed);
    return set.get();
}

void Eng::switchLampParts(ComplexShape *carShape, unsigned int state) {
    if (maszynaLamps == nullptr || state == 0)
        return;
    const quint64 lit = MaszynaLamps::lit(*maszynaLamps, lightsTrain, maszynaCab);
    if (lit == maszynaPartsLit && state == maszynaPartsState)
        return;
    maszynaPartsLit = lit;
    maszynaPartsState = state;
    for (int i = 0; i < maszynaLamps->lamps.size(); ++i) {
        const bool on = MaszynaLamps::isLit(lit, i);
        const QString &name = maszynaLamps->lamps[i].name;
        carShape->enableSubObjByName(state, name + QStringLiteral("_on"), on);
        carShape->enableSubObjByName(state, name + QStringLiteral("_off"), !on);
    }
}

void Eng::setMaszynaCab(const MaszynaLamps::Cab *cab) {
    maszynaCab = cab != nullptr ? *cab : MaszynaLamps::Cab();
}

float Eng::getCurrentSpeed(){
    return currentSpeed;
}

// A MaSzyna car's extra shapes each draw in a state of their own, with its
// livery (task maszyna 02; its low-poly interior's cabs hidden from its
// cab ridden, task maszyna 04); others draw in the shape's first.
unsigned int Eng::freightState(int index, ComplexShape *freight) {
    if ((definition->skin.isEmpty() && definition->maszyna == nullptr) || !freight->isLoaded())
        return 0;
    if (index >= int(freightStates.size()))
        freightStates.resize(size_t(index) + 1);
    auto &held = freightStates[size_t(index)];
    if (held.first != freight) {
        if (held.first != nullptr) {
            forgetHidden(held.first, held.second);
            held.first->releaseState(held.second);
        }
        held = {freight, freight->newState()};
        if (!definition->skin.isEmpty())
            freight->setRepaint(held.second, definition->skin);
    }
    return held.second;
}

// Parts of its own shapes hidden while its cab is ridden
// (Cab3D::Viewpoint::hiddenParts: what the cab's shape stands in for, a
// MaSzyna low-poly interior's cab<N>), shown again after; kept by the
// shape's state, forgotten with it (task maszyna 04). A shared state (0) is
// left alone.
void Eng::hideParts(ComplexShape *shape, unsigned int state, const QStringList &names) {
    if (state == 0)
        return;
    auto held = std::find_if(hiddenOn.begin(), hiddenOn.end(),
                             [&](const HiddenParts &h) { return h.shape == shape && h.state == state; });
    if (held == hiddenOn.end()) {
        if (names.isEmpty())
            return;
        hiddenOn.push_back({shape, state, QStringList()});
        held = hiddenOn.end() - 1;
    }
    if (held->names == names)
        return;
    for (const QString &name : held->names)
        if (!names.contains(name))
            shape->enableSubObjByName(state, name, true);
    for (const QString &name : names)
        if (!held->names.contains(name))
            shape->enableSubObjByName(state, name, false);
    held->names = names;
}

void Eng::forgetHidden(const ComplexShape *shape, unsigned int state) {
    hiddenOn.erase(std::remove_if(hiddenOn.begin(), hiddenOn.end(),
                                  [&](const HiddenParts &h) { return h.shape == shape && h.state == state; }),
                   hiddenOn.end());
}

// Its cab's light (task maszyna 04): the driven end's light class lit on its
// own shapes (Cab3D::lightClass: a MaSzyna low-poly interior's cab<N>, as
// its set_cab_lights), the other end's not; seen from outside.
void Eng::lightCabClasses(ComplexShape *shape, unsigned int state) {
    const std::shared_ptr<const Cab3D> cab = state != 0 ? definition->cab3DOf() : nullptr;
    if (cab == nullptr)
        return;
    const bool rear = cabValuesFor != nullptr && cabValuesFor == definition->cab3DControlsAt(true)
                      && cabValuesFor != definition->cab3DControlsAt(false);
    for (int end = 0; end < 2; ++end)
        if (!cab->lightClass[end].isEmpty())
            shape->setClassLight(state, cab->lightClass[end], end == (rear ? 1 : 0) ? cabLightLevel : 0.0f);
}

QVector<ComplexShape *> Eng::usedShapes() {
    QVector<ComplexShape *> shapes;
    const long long int library = resolveShapeIds();
    const auto take = [&shapes](ComplexShape *shape) {
        if (shape == nullptr)
            return;
        if (!shape->isLoaded() && !shape->hasLoadFailed())
            shape->load();
        shapes.push_back(shape);
    };
    const auto byId = [](int id) -> ComplexShape * {
        return id >= 0 ? Game::currentShapeLib->shape[id] : nullptr;
    };
    take(byId(shapeIds.value(library, -1)));
    for (const QHash<long long int, int> &freight : freightShapeIds)
        take(byId(freight.value(library, -1)));
    take(cab3DShapeOf(library));
    // A MaSzyna vehicle's other cab models (task maszyna 04).
    if (const std::shared_ptr<const Cab3D> cab = definition->maszyna != nullptr ? definition->cab3DOf() : nullptr)
        for (int i = 0; i < cab->viewpoints.size(); ++i)
            if (i != cabViewpoint)
                take(cab3DShapeOf(library, i));
    return shapes;
}

void Eng::releaseFreightStates() {
    for (auto &held : freightStates)
        if (held.first != nullptr) {
            forgetHidden(held.first, held.second);
            held.first->releaseState(held.second);
        }
    freightStates.clear();
}

// A MaSzyna vehicle's models find their files by MaSzyna's lookups (task
// shapes 18); every other shape by TSRE's.
static ShapeLoadOptions shapeOptions(const VehicleDefinition *definition) {
    ShapeLoadOptions options;
    if (definition != nullptr && definition->maszyna != nullptr)
        options.insert(QString::fromLatin1(ShapeLoadOption::MaszynaLookups), true);
    return options;
}

// Adds this engine's shapes to the current shape library once and returns
// the library key of the shape ids.
long long int Eng::resolveShapeIds() {
    long long int shapeLibId = reinterpret_cast<long long int>(Game::currentShapeLib);
    if (!shapeIds.contains(shapeLibId)) {
        if (definition->shape.length() > 1)
            shapeIds[shapeLibId] = Game::currentShapeLib->addShape(definition->shapePath, path, shapeOptions(definition.get()));
        else
            shapeIds[shapeLibId] = -1;
    }

    freightShapeIds.resize(definition->freightAnims.size());
    for (int i = 0; i < freightShapeIds.size(); i++) {
        if (!freightShapeIds[i].contains(shapeLibId)) {
            if (definition->freightAnims[i].shape.length() > 1)
                freightShapeIds[i][shapeLibId] = Game::currentShapeLib->addShape(definition->freightAnims[i].path, path, shapeOptions(definition.get()));
            else
                freightShapeIds[i][shapeLibId] = -1;
        }
    }
    return shapeLibId;
}

// Submits the engine for the Shape Viewer and Consist Editor.
void Eng::pushRenderItems(RenderQueue &queue, quint32 selectionId, const void *exhaustOwner) {
    if (loaded != 1) return;
    const long long int shapeLibId = resolveShapeIds();
    if (shapeIds[shapeLibId] >= 0) {
        ComplexShape *carShape = Game::currentShapeLib->shape[shapeIds[shapeLibId]];
        const unsigned int state = poseShape(carShape, nullptr);
        const float reach = switchShapeLights(queue, *carShape, state);
        carShape->pushRenderItem(queue, selectionId, state);
        queue.setLightReach(reach);
        // Its smoke and steam at the test state's values, where the view
        // takes them (the standalone Shape Viewer's, task shapes 15).
        emitExhaust(queue.transform(), true, exhaustOwner);
    }

    float *mv = queue.transform();
    for (int i = 0; i < freightShapeIds.size(); i++) {
        if (freightShapeIds[i][shapeLibId] < 0)
            continue;
        queue.pushTransform();
        Mat4::translate(mv, mv, -definition->freightAnims[i].offset[0], definition->freightAnims[i].offset[1], -definition->freightAnims[i].offset[2]);
        ComplexShape *freight = Game::currentShapeLib->shape[freightShapeIds[i][shapeLibId]];
        freight->pushRenderItem(queue, selectionId, freightState(i, freight));
        queue.popTransform();
    }
}

void Eng::reload(){
    // Its file read again into a new definition (cars made from it before
    // keep theirs; files not changed are not read again), and what this car
    // made from the old one dropped: its lights, its posed parts, sounds.
    load();
    delete carLights;
    carLights = NULL;
    releaseFreightStates();
    dropDisplays();
    if (posedShape != nullptr) {
        forgetHidden(posedShape, posedState);
        posedShape->releaseState(posedState);
    }
    posedShape = nullptr;
    delete carAnimation;
    carAnimation = nullptr;
    placedKnown = false;
    silenceSounds();
    if (Game::currentShapeLib == nullptr)
        return;
    // Its shapes named again (a file name may have changed), then read
    // again from their files.
    const long long int shapeLibId = reinterpret_cast<long long int>(Game::currentShapeLib);
    shapeIds.remove(shapeLibId);
    for (auto &ids : freightShapeIds)
        ids.remove(shapeLibId);
    cab3DShapeIds.remove(shapeLibId);
    resolveShapeIds();
    if (shapeIds.value(shapeLibId, -1) >= 0)
        Game::currentShapeLib->shape[shapeIds[shapeLibId]]->reload();
    for (const auto &ids : freightShapeIds)
        if (ids.value(shapeLibId, -1) >= 0)
            Game::currentShapeLib->shape[ids[shapeLibId]]->reload();
}

bool Eng::isBroken(){
    QString name = ruch1->getLastItemName();
    if(name == "E_STOP"){
        return true;
    }
    return false;
}

float *Eng::getCurrentPositionOnTrack(){
    if (loaded != 1) return NULL;
    return ruch1->getCurrentPosition();
}

QString Eng::cab3DShapePath(int viewpoint) const {
    if (viewpoint < 0)
        viewpoint = cabViewpoint;
    const std::shared_ptr<const Cab3D> cab = definition->cab3DOf();
    if (cab != nullptr && viewpoint >= 0 && viewpoint < cab->viewpoints.size()
            && !cab->viewpoints[viewpoint].shape.isEmpty())
        return cab->viewpoints[viewpoint].shape;
    return definition->cab3DShapePath;
}

int Eng::cab3DViewpoint(bool rear) const {
    const std::vector<int> viewpoints = cab3DViewpoints(rear);
    return viewpoints.empty() ? -1 : viewpoints.front();
}

std::vector<int> Eng::cab3DViewpoints(bool rear) const {
    std::vector<int> viewpoints;
    const std::shared_ptr<const Cab3D> cab = definition->cab3DOf();
    if (cab == nullptr)
        return viewpoints;
    for (int i = 0; i < cab->viewpoints.size(); ++i) {
        const float yaw = std::fabs(std::remainder(cab->viewpoints[i].start[1], 360.0f));
        if ((yaw > 90.0f) == rear)
            viewpoints.push_back(i);
    }
    return viewpoints;
}

// The parts hidden on its own shapes: its ridden viewpoint's, while its
// cab is drawn (`drawn`); none from outside.
QStringList Eng::partsHiddenFrom(bool drawn) const {
    const std::shared_ptr<const Cab3D> cab = drawn ? definition->cab3DOf() : nullptr;
    if (cab == nullptr || cabViewpoint < 0 || cabViewpoint >= cab->viewpoints.size())
        return QStringList();
    return cab->viewpoints[cabViewpoint].hiddenParts;
}

void Eng::cab3DCameraPosition(int viewpoint, float *out) {
    getCameraPosition(out);
    const std::shared_ptr<const Cab3D> cab = definition->cab3DOf();
    if (out == NULL || loaded != 1 || ruch1 == NULL || ruch2 == NULL || cab == nullptr
            || viewpoint < 0 || viewpoint >= cab->viewpoints.size())
        return;
    float selev1, selev2;
    float pivot1 = 0.0f, pivot2 = 0.0f;
    float front[7], rear[7];
    const float *first = ruch1->getCurrentPosition(&selev1, &pivot1);
    std::copy(first, first + 7, front);
    const float *second = ruch2->getCurrentPosition(&selev2, &pivot2);
    std::copy(second, second + 7, rear);
    const float roll = (selev1 + selev2) / 2.0;
    const float lift = CarPlacement::liftOf((pivot1 + pivot2) / 2.0f, roll);
    // As its body is drawn: on its bogies once its animation knows them
    // (task shapes 12), its frame turned and tilted with that body.
    float placedFront[7], placedRear[7];
    std::vector<float> bogieTurns;
    if (placeOnCarriers(front, rear, roll, placedFront, placedRear, bogieTurns)) {
        std::copy(placedFront, placedFront + 7, front);
        std::copy(placedRear, placedRear + 7, rear);
        const float dx = front[0] - (rear[0] + 2048 * (rear[5] - front[5]));
        const float dy = front[1] - rear[1];
        const float dz = front[2] - (rear[2] + 2048 * (rear[6] - front[6]));
        const float length = std::sqrt(dx * dx + dy * dy + dz * dz);
        // As getCameraPosition turns it.
        const int side = int((dz + 0.00001f) / std::fabs(dz + 0.00001f));
        const float rotY = (float(side) + 1.0f) * float(M_PI / 2.0) + std::atan(dx / dz);
        out[5] = -rotY + float(M_PI);
        out[6] = length > 0.0f ? std::asin(dy / length) : 0.0f;
    }
    // Relative to the front's tile, as getCameraPosition gives it.
    const float tile[2] = {front[5], -front[6]};
    float car[16];
    Mat4::identity(car);
    CarPlacement::placeCar(car, tile, front, rear, roll, flip, lift);
    // As a point of its shape, whose root mirrors x (an MSTS shape's).
    const float *head = cab->viewpoints[viewpoint].position;
    float at[3] = {cab->mirrored ? -head[0] : head[0], head[1], head[2]};
    Vec3::transformMat4(at, at, car);
    std::copy(at, at + 3, out + 2);
}

// The head's start direction (Open Rails': degrees down, then round from
// ahead towards the shape's +x) in the riding frame, which has the car's
// shape facing ahead (-z) unless it is flipped; a MaSzyna cab's box there.
bool Eng::cab3DMount(int viewpoint, CameraMount &mount) const {
    const std::shared_ptr<const Cab3D> cab = definition->cab3DOf();
    if (cab == nullptr || viewpoint < 0 || viewpoint >= cab->viewpoints.size())
        return false;
    const Cab3D::Viewpoint &v = cab->viewpoints[viewpoint];
    const float degree = float(M_PI / 180.0);
    mount = CameraMount();
    std::fill(mount.position, mount.position + 3, 0.0f);
    mount.look[0] = (flip ? 0.0f : float(M_PI)) - v.start[1] * degree;
    mount.look[1] = -v.start[0] * degree;
    std::copy(CabMove, CabMove + 3, mount.moveBox);
    if (v.hasBox) {
        // From the head, in the riding frame: the shape's x and z turned
        // round (x to the right, -z ahead) unless the car is flipped. The
        // head inside it.
        const float turn = flip ? 1.0f : -1.0f;
        const float head[3] = {cab->mirrored ? -v.position[0] : v.position[0], v.position[1], v.position[2]};
        for (int i = 0; i < 3; ++i) {
            const float sign = i == 1 ? 1.0f : turn;
            const float a = sign * (v.box[i] - head[i]), b = sign * (v.box[i + 3] - head[i]);
            const float low = std::min({a, b, 0.0f}), high = std::max({a, b, 0.0f});
            mount.moveCentre[i] = 0.5f * (low + high);
            mount.moveBox[i] = 0.5f * (high - low);
        }
    }
    mount.moveStep = CabMoveStep;
    mount.turnLimit[0] = v.limit[1] * degree;
    mount.turnLimit[1] = v.limit[0] * degree;
    mount.id = viewpoint + 1;
    return true;
}

ComplexShape *Eng::cab3DShapeOf(long long int shapeLibId, int viewpoint) {
    const QString file = cab3DShapePath(viewpoint);
    QHash<QString, int> &ids = cab3DShapeIds[shapeLibId];
    auto found = ids.constFind(file);
    if (found == ids.constEnd()) {
        ShapeLoadOptions options = shapeOptions(definition.get());
        options.insert(QString::fromLatin1(ShapeLoadOption::DoubleSided), true);
        found = ids.insert(file, file.isEmpty() ? -1 : Game::currentShapeLib->addShape(file, QFileInfo(file).path(), options));
    }
    return found.value() >= 0 ? Game::currentShapeLib->shape[found.value()] : nullptr;
}

bool Eng::shapesLoaded(bool cab) {
    // Its file failed (it loads as it is made): never drawn, nothing to wait for.
    if (loaded != 1)
        return true;
    const long long int shapeLibId = resolveShapeIds();
    auto ready = [](const ComplexShape *shape) {
        return shape == nullptr || shape->isLoaded() || shape->hasLoadFailed();
    };
    auto readyId = [&](int id) {
        if (id < 0)
            return true;
        const auto found = Game::currentShapeLib->shape.find(id);
        return found == Game::currentShapeLib->shape.end() || ready(found->second);
    };
    if (cab) {
        if (!ready(cab3DShapeOf(shapeLibId)))
            return false;
        // A MaSzyna cab is drawn on top of its vehicle (task maszyna 04).
        const std::shared_ptr<const CabControls> controls = definition->cab3DControlsAt(cabRear());
        if (controls == nullptr || !controls->drawsBody())
            return true;
    }
    if (!readyId(shapeIds[shapeLibId]))
        return false;
    for (const QHash<long long int, int> &freight : freightShapeIds)
        if (!readyId(freight.value(shapeLibId, -1)))
            return false;
    return true;
}

void Eng::getCameraPosition(float* out){
    if(out == NULL)
        return;
    //qDebug() << "get position";
    float selev1, selev2;
    float *drawPosition1 = ruch1->getCurrentPosition(&selev1);
    float *drawPosition2 = ruch2->getCurrentPosition(&selev2);
    selev1 = (selev1 + selev2) / 2.0;
    
    
    float pos[5];
    pos[3] = drawPosition1[5];
    pos[4] = drawPosition1[6];
    drawPosition2[0] += 2048*(drawPosition2[5]-drawPosition1[5]);
    drawPosition2[2] += 2048*(drawPosition2[6]-drawPosition1[6]);
    Vec3::add(pos, drawPosition1, drawPosition2);
    Vec3::scale(pos, pos, 0.5);
    float dlugosc = Vec3::distance(drawPosition1, drawPosition2);
    
    int someval = (((drawPosition1[2]-drawPosition2[2])+0.00001f)/fabs((drawPosition1[2]-drawPosition2[2])+0.00001f));
    float rotY = ((float)someval+1.0)*(M_PI/2.0)+(float)(atan((drawPosition1[0]-drawPosition2[0])/(drawPosition1[2]-drawPosition2[2]))); 
    float rotX = (float)(asin((drawPosition1[1]-drawPosition2[1])/(dlugosc))); 

    out[0] = pos[3];
    out[1] = -pos[4];
    out[2] = drawPosition1[0]; // pos?
    out[3] = drawPosition1[1];
    out[4] = -drawPosition1[2];
    out[5] = -rotY+M_PI;
    out[6] = rotX;
    //out[6] = 0; // distant camera test only
    out[7] = selev1;
    //Mat4::translate(gluu->mvMatrix, gluu->mvMatrix, pos[0] + 2048 * (pos[3] - playerT[0]), pos[1]+0.28, -pos[2] + 2048 * (-pos[4] - playerT[1]));
    //Mat4::rotateY(gluu->mvMatrix, gluu->mvMatrix, -rotY /* + flip*M_PI+ M_PI*/);
    //Mat4::rotateX(gluu->mvMatrix, gluu->mvMatrix, rotX );
    //Mat4::rotateY(gluu->mvMatrix, gluu->mvMatrix, flip*M_PI /*+ M_PI*/);
}

// Submits the wagon at its track position; the selection border is submitted
// inside the wagon transform.
void Eng::getMapFeatures(MapFeatures &features, int tileX, int tileZ) {
    if (loaded != 1 || ruch1 == NULL || ruch2 == NULL)
        return;
    // Positions are rebuilt by each call: the front's copied first.
    float front[7];
    const float *first = ruch1->getCurrentPosition();
    std::copy(first, first + 7, front);
    getMapFeaturesBetween(features, tileX, tileZ, front, ruch2->getCurrentPosition());
}

void Eng::getMapFeaturesBetween(MapFeatures &features, int tileX, int tileZ, const float *front,
                                const float *rear) const {
    if (loaded != 1)
        return;
    // Both ends, relative to the tile.
    float ends[2][2];
    const float *end[2] = {front, rear};
    for (int i = 0; i < 2; i++) {
        const float *p = end[i];
        ends[i][0] = (p[5] - tileX) * 2048 + p[0];
        ends[i][1] = (-p[6] - tileZ) * 2048 - p[2];
    }
    float dx = ends[1][0] - ends[0][0];
    float dz = ends[1][1] - ends[0][1];
    const float span = sqrt(dx * dx + dz * dz);
    if (span > 0.001f) {
        dx /= span;
        dz /= span;
    } else {
        dx = 0;
        dz = 1;
    }
    const float vehicle[MapFeatures::VehicleFloats] = {
        (ends[0][0] + ends[1][0]) * 0.5f, (ends[0][1] + ends[1][1]) * 0.5f, dx, dz,
        definition->size[2] > 0 ? definition->size[2] : span, definition->size[0] > 0 ? definition->size[0] : 3.0f, definition->wagonTypeId >= 4 ? 1.0f : 0.0f};
    features.vehicles.insert(features.vehicles.end(), vehicle, vehicle + MapFeatures::VehicleFloats);
}

void Eng::pushRenderItemOnTrack(RenderQueue &queue, float* playerT, quint32 selectionId, bool selected) {
    if (loaded != 1 || ruch1 == NULL || ruch2 == NULL) return;

    float selev1, selev2;
    float pivot1 = 0.0f, pivot2 = 0.0f;
    float drawPosition1[7];
    const float *first = ruch1->getCurrentPosition(&selev1, &pivot1);
    std::copy(first, first + 7, drawPosition1);
    float drawPosition2[7];
    const float *second = ruch2->getCurrentPosition(&selev2, &pivot2);
    std::copy(second, second + 7, drawPosition2);
    const float roll = (selev1 + selev2) / 2.0;
    const float lift = CarPlacement::liftOf((pivot1 + pivot2) / 2.0f, roll);
    // On its bogies (task shapes 12), once its animation knows them.
    float placedFront[7], placedRear[7];
    std::vector<float> bogieTurns;
    if (placeOnCarriers(drawPosition1, drawPosition2, roll, placedFront, placedRear, bogieTurns))
        pushRenderItemBetween(queue, playerT, selectionId, selected, placedFront, placedRear, roll, flip, &bogieTurns,
                              lift);
    else
        pushRenderItemBetween(queue, playerT, selectionId, selected, drawPosition1, drawPosition2, roll, flip,
                              nullptr, lift);
}

void Eng::setAnimated(CarAnimation::Group group, bool on, bool now) {
    animationWanted[group] = on;
    if (carAnimation != nullptr)
        carAnimation->set(group, on, now);
}

bool Eng::isAnimated(CarAnimation::Group group) const {
    return animationWanted[group];
}

void Eng::setPantograph(int n, bool up) {
    if (n < 1 || n > 2)
        return;
    pantographs[n - 1] = up ? 1 : 0;
    if (carAnimation != nullptr)
        carAnimation->setPantograph(n, up, flip != 0);
}

void Eng::setSoundInput(const CarSoundInput *input) {
    // No longer driven: the stand-in's values from scratch (no model's
    // engines left over), the distance run kept.
    if (input == NULL && hasSoundInput && soundData != NULL) {
        const double distance = soundData->distanceTravelled;
        *soundData = SoundValues();
        soundData->distanceTravelled = distance;
    }
    hasSoundInput = input != NULL;
    if (input != NULL)
        soundInput = *input;
}

void Eng::setExhaust(const CarExhaust *exhaust) {
    hasExhaust = exhaust != NULL;
    if (exhaust != NULL)
        exhaustOutput = *exhaust;
}

const CarExhaust *Eng::exhaust() {
    if (hasExhaust)
        return &exhaustOutput;
    static const bool test = qEnvironmentVariableIntValue("TSRE_EXHAUST_TEST") == 1;
    if (!test || definition->exhaustKinds.isEmpty())
        return NULL;
    if (exhaustTest == nullptr)
        exhaustTest = std::make_unique<CarExhaust>(testExhaust(definition->exhaustKinds));
    return exhaustTest.get();
}

void Eng::soundEvent(int trigger) {
    if (cabSound != NULL)
        cabSound->event(trigger);
    if (outsideSound != NULL)
        outsideSound->event(trigger);
    if (carSounds != nullptr)
        carSounds->event(trigger);
}

void Eng::soundEvent(const QString &name) {
    if (carSounds != nullptr)
        carSounds->event(name);
}

void Eng::soundWindows(SoundListener &listener) {
    listener.windowCount = 0;
    if (!soundPlaced || listener.cab < 1 || listener.cab > 2 || loaded != 1 || ruch1 == NULL || ruch2 == NULL)
        return;
    const int first = listener.cab == 1 ? 0 : 2;
    // The window on the driver's left (0) or right (1) by Open Rails'
    // numbering: the front cab's left and right, the rear cab's by the car's
    // own sides (the driver's left there its right; ToggleWindow).
    const auto windowOf = [&](int side) { return listener.cab == 1 ? first + side : first + 1 - side; };
    // A MaSzyna cab's windows and side doors (task sound 04): a side's most
    // open, as its parts show it, in place of the car's window there.
    struct Side {
        bool own = false;
        float open = 0.0f;
        const CabOpening *at = nullptr;
    } sides[2];
    static const std::vector<CabOpening> none;
    const std::shared_ptr<const CabControls> &controls = definition->cab3DControlsAt(listener.cab == 2);
    const std::vector<CabOpening> &openings = controls != nullptr ? controls->openings() : none;
    for (const CabOpening &o : openings) {
        Side &side = sides[o.side < 0 ? 0 : 1];
        side.own = true;
        double value = std::numeric_limits<double>::quiet_NaN();
        if (cabPose == nullptr || posedCabControls != controls || !cabPose->shown(o.control, value))
            if (cabValuesFor == controls && size_t(o.control) < cabValues.size())
                value = cabValues[size_t(o.control)];
        if (std::isnan(value))
            continue;
        const float open = o.share(value);
        if (side.at == nullptr || open > side.open) {
            side.open = open;
            side.at = &o;
        }
    }
    bool heard = false;
    for (int side = 0; side < 2; ++side)
        heard = heard || (sides[side].own ? sides[side].open : windowsHeard[windowOf(side)]) > 0.0f;
    if (!heard)
        return;
    // Placed as its body is drawn (cab3DCameraPosition's way): a part's
    // place through the car's matrix, relative to its front's tile.
    float selev1, selev2;
    float pivot1 = 0.0f, pivot2 = 0.0f;
    float front[7], rear[7];
    const float *one = ruch1->getCurrentPosition(&selev1, &pivot1);
    std::copy(one, one + 7, front);
    const float *two = ruch2->getCurrentPosition(&selev2, &pivot2);
    std::copy(two, two + 7, rear);
    const float roll = (selev1 + selev2) / 2.0;
    const float lift = CarPlacement::liftOf((pivot1 + pivot2) / 2.0f, roll);
    float placedFront[7], placedRear[7];
    std::vector<float> bogieTurns;
    if (placeOnCarriers(front, rear, roll, placedFront, placedRear, bogieTurns)) {
        std::copy(placedFront, placedFront + 7, front);
        std::copy(placedRear, placedRear + 7, rear);
    }
    const float tile[2] = {front[5], -front[6]};
    float car[16];
    Mat4::identity(car);
    CarPlacement::placeCar(car, tile, front, rear, roll, flip, lift);
    const float shift[3] = {2048.0f * (tile[0] - float(listener.tileX)), 0.0f,
                            2048.0f * (tile[1] - float(listener.tileZ))};
    // The driver's right in the ridden cab: facing its model's front from
    // the front cab, its rear from the rear one.
    const float facing = listener.cab == 1 ? 1.0f : -1.0f;
    const float right[3] = {-soundFront[2] * facing, 0.0f, soundFront[0] * facing};
    const std::shared_ptr<const Cab3D> cab = definition->cab3DOf();
    for (int side = 0; side < 2; ++side) {
        const int w = windowOf(side);
        const float open = sides[side].own ? sides[side].open : windowsHeard[w];
        if (open <= 0.0f)
            continue;
        SoundListener::Window &window = listener.windows[listener.windowCount++];
        window.open = open;
        float point[3];
        if (sides[side].own) {
            // At its parts, a point of the cab's space as its head is.
            const float *at = sides[side].at->place;
            point[0] = cab != nullptr && cab->mirrored ? -at[0] : at[0];
            point[1] = at[1];
            point[2] = at[2];
        } else if (carAnimation == nullptr
                   || !carAnimation->place(CarAnimation::Group(CarAnimation::WindowLeftFront + w), point)) {
            const float away = side == 0 ? -0.7f : 0.7f;
            for (int i = 0; i < 3; ++i)
                window.position[i] = listener.position[i] + right[i] * away;
            continue;
        }
        Vec3::transformMat4(point, point, car);
        for (int i = 0; i < 3; ++i)
            window.position[i] = point[i] + shift[i];
    }
}

int Eng::ridingCab() const {
    return cabViewpoint < 0 ? 0 : cabRear() ? 2 : 1;
}

void Eng::setTravelled(double metres, bool reversed) {
    if (trainTravelledKnown) {
        // Along the train's way: toward this car's front (as its consist
        // lists it) unless the train runs reversed; its shape's front the
        // other way when flipped.
        const double gone = (metres - trainTravelled) * (reversed ? -1.0 : 1.0) * (flip ? -1.0 : 1.0);
        carTravelled += gone;
    }
    trainTravelled = metres;
    trainTravelledKnown = true;
}

void Eng::setCabLight(float level) {
    cabLightLevel = std::clamp(level, 0.0f, 1.0f);
}

void Eng::setCabControls(const std::vector<double> *values, std::shared_ptr<const CabControls> controls,
                         std::shared_ptr<const CabStops> stops) {
    if (values != nullptr)
        cabValues = *values;
    else
        cabValues.clear();
    cabValuesFor = values != nullptr ? std::move(controls) : nullptr;
    if (stops != cabStops) {
        cabStops = std::move(stops);
        if (cabPose != nullptr)
            cabPose->setStops(cabStops);
    }
}

bool Eng::cabRear() const {
    const std::shared_ptr<const Cab3D> cab = definition->cab3DOf();
    return cab != nullptr && cabViewpoint >= 0 && cabViewpoint < cab->viewpoints.size()
           && std::fabs(std::remainder(cab->viewpoints[cabViewpoint].start[1], 360.0f)) > 90.0f;
}

const CabControls *Eng::ridingCabControls() const {
    return cabViewpoint >= 0 ? definition->cab3DControlsAt(cabRear()).get() : nullptr;
}

bool Eng::cabDragged(int control) const {
    return cabPose != nullptr && cabPose->dragged(control);
}

double Eng::cabValueAt(int control, float stop) const {
    return cabPose != nullptr ? cabPose->valueAt(control, stop) : std::numeric_limits<double>::quiet_NaN();
}

// Its parts bound to the ridden cab's controls once, posed from the values
// its model gives for them (CabControls, CabPose).
unsigned int Eng::poseCab(ComplexShape *cab) {
    const std::shared_ptr<const CabControls> &controls = definition->cab3DControlsAt(cabRear());
    if (cab == nullptr || !cab->isLoaded() || controls == nullptr)
        return 0;
    if (posedCab != cab || posedCabControls != controls) {
        dropCabDisplays();
        if (posedCab != nullptr)
            posedCab->releaseState(posedCabState);
        posedCab = cab;
        posedCabState = cab->newState();
        // A MaSzyna cab model takes its vehicle's livery as its body does.
        if (!definition->skin.isEmpty())
            cab->setRepaint(posedCabState, definition->skin);
        posedCabControls = controls;
        cabPose = controls->bind(*cab, cab3DShapePath());
        nameCabControls(*controls, *cab);
        cabScreens = controls->displays(*cab);
        cabPose->setStops(cabStops);
        cabClock = -1;
        // Its interactive parts' triangles for the mouse, on a worker: a
        // pool's QThread. The load reads the shape (a QFile), and a std::async
        // thread that used a QObject crashed in Qt's per-thread cleanup as it
        // ended (Qt 6.10, MinGW): Windows' crash report froze TSRE for half a
        // minute on Drive.
        cabPicker.reset();
        if (cabPickerLoad.valid())
            cabPickerLoad.get();
        auto loading = std::make_shared<std::promise<CabPicker::Loaded>>();
        cabPickerLoad = loading->get_future();
        std::vector<int> keyParts;
        for (const auto &[part, name] : cabKeyParts)
            keyParts.push_back(part);
        QThreadPool::globalInstance()->start([loading, job = cabPose->pickerJob(keyParts)] {
            try {
                loading->set_value(job());
            } catch (...) {
                loading->set_exception(std::current_exception());
            }
        });
    }
    const qint64 now = animationTimer().elapsed();
    CabPose::Moment moment;
    moment.first = cabClock < 0;
    moment.dt = moment.first ? 0.0f : std::clamp(float(now - cabClock) / 1000.0f, 0.0f, 0.5f);
    moment.wanted = animationWanted;
    moment.rear = cabRear();
    cabClock = now;
    static const std::vector<double> none;
    cabPose->pose(*cab, posedCabState, cabValuesFor == controls ? cabValues : none, moment);
    // Its worked controls where their parts show them (task renderer 46 C):
    // the cab's lamps' maps take them at once (a lever dragged redrawn as it
    // moves, a cube at most a frame); displays never.
    if (cabValuesFor == controls) {
        std::vector<double> worked;
        for (size_t i = 0; i < cabValues.size(); ++i) {
            if (!cabPose->interactive(int(i)))
                continue;
            double value = cabValues[i];
            double shown = 0.0;
            if (cabPose->shown(int(i), shown))
                value = shown;
            worked.push_back(std::isnan(value) ? -1.0e30 : std::round(value * 1000.0) / 1000.0);
        }
        cabControlsHash = quint64(qHashBits(worked.data(), worked.size() * sizeof(double), 0x51ed270bU)) + 1;
    }
    // Its sounds hear the controls' values change (their clicks, task
    // maszyna 05).
    if (carSounds != nullptr && cabValuesFor == controls) {
        if (cabControlsSounded != controls.get()) {
            cabValuesSounded.clear();
            cabControlsSounded = controls.get();
        }
        cabValuesSounded.resize(cabValues.size(), std::numeric_limits<double>::quiet_NaN());
        for (size_t i = 0; i < cabValues.size(); ++i) {
            const double value = cabValues[i];
            if (std::isnan(value) || value == cabValuesSounded[i])
                continue;
            cabValuesSounded[i] = value;
            float place[3];
            const bool placed = cabPose->controlPlace(*cab, int(i), place);
            carSounds->control(controls.get(), int(i), value, placed ? place : nullptr);
        }
    }
    return posedCabState;
}

CabPicker::Hit Eng::pickCab(const float *origin, const float *direction,
                             const std::function<bool(const CabPicker::Part &)> &accept) {
    if (!cabPlaced || posedCab == nullptr || cabPose == nullptr)
        return {};
    if (cabPicker == nullptr && cabPickerLoad.valid()
            && cabPickerLoad.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
        cabPicker = cabPickerLoad.get().picker;
    if (cabPicker == nullptr || origin == nullptr || direction == nullptr)
        return {};
    QMatrix4x4 placement;
    std::copy(cabPlacement, cabPlacement + 16, placement.data());
    return cabPicker->pick(origin, direction, [&](int part, float *matrix) {
        QMatrix4x4 posed;
        if (!posedCab->partMatrix(posedCabState, part, posed.data()))
            return false;
        const QMatrix4x4 placed = placement * posed;
        std::copy(placed.constData(), placed.constData() + 16, matrix);
        return true;
    }, accept);
}

Eng::CabTouch Eng::pickCabDisplay(const float *origin, const float *direction) {
    CabTouch touch;
    if (!cabPlaced || posedCab == nullptr || posedCabState == 0 || !cabDisplays || !cabDisplays->displays
            || cabDisplays->shape != posedCab || cabDisplays->state != posedCabState)
        return touch;
    QMatrix4x4 placement;
    std::copy(cabPlacement, cabPlacement + 16, placement.data());
    const Ui::ShapeDisplays::Touched met = cabDisplays->displays->pick(*posedCab, posedCabState, placement, origin,
                                                                       direction);
    touch.document = met.document;
    touch.distance = met.distance;
    touch.x = met.x;
    touch.y = met.y;
    if (met.document != nullptr) {
        touch.faced = true;
        touch.face = DisplayFocus::squareFace(met.square);
    }
    // A replaced texture's (a display the cab's description gives): the
    // nearest of the picker's screen parts (no control's: the controls lying
    // on a screen, MaSzyna's touch zones, passed over; the widget lets a
    // control well in front win), the point's texture coordinates in its
    // document's pixels (the texture's top row first).
    const CabPicker::Hit hit = pickCab(origin, direction,
                                       [](const CabPicker::Part &p) { return p.control < 0 && !p.key; });
    static const bool logged = qEnvironmentVariableIsSet("TSRE_CAB_LOG");
    if (logged)
        qInfo().noquote() << "[cab] display pick: part" << (hit.part >= 0 ? posedCab->partName(hit.part) : QString("-"))
                          << "control" << hit.control << "uv" << hit.uv[0] << hit.uv[1] << "distance" << hit.distance
                          << "square" << (touch.document != nullptr) << touch.distance;
    if (hit.part < 0 || hit.control >= 0 || (touch.document != nullptr && touch.distance <= hit.distance))
        return touch;
    const QString part = posedCab->partName(hit.part);
    const auto &definitions = cabDisplays->displays->definitions();
    const auto &documents = cabDisplays->displays->documents();
    for (size_t i = 0; i < definitions.size() && i < documents.size(); ++i) {
        const ShapeDisplays::Display &d = definitions[i];
        if (d.part.isEmpty() || d.part.compare(part, Qt::CaseInsensitive) != 0 || documents[i] == nullptr)
            continue;
        const QSize size = Ui::ShapeDisplays::documentSize(*posedCab, d);
        const float u = hit.uv[0] - std::floor(hit.uv[0]), v = hit.uv[1] - std::floor(hit.uv[1]);
        touch.document = documents[i];
        touch.distance = hit.distance;
        touch.x = u * float(size.width());
        touch.y = (1.0f - v) * float(size.height());
        touch.faced = DisplayFocus::textureFace(hit.corners, hit.cornerUvs, hit.uv, touch.face);
        break;
    }
    return touch;
}

void Eng::resolveCabAliases(const CabControls &controls, const ComplexShape &cab, const QString &file,
                            std::vector<QString> &names, std::vector<std::pair<int, QString>> &keyParts,
                            QStringList &problems) {
    names.assign(size_t(std::max(0, controls.count())), QString());
    keyParts.clear();
    // Its .sd's lines, read with the cab shape (ComplexShape::controlAliases).
    problems << cab.controlAliasProblems();
    for (const ShapeControls::Alias &alias : cab.controlAliases()) {
        const int control = controls.controlOfPart(alias.part, alias.control);
        if (control >= 0) {
            names[size_t(control)] = alias.name;
            continue;
        }
        if (control == -2) {
            //% "%1: ESD_TSREControlAlias ( %2 %3 ): the part serves several controls; name the control too"
            problems << qtTrId("shapecontrols.alias.several").arg(file, alias.name, alias.part);
            continue;
        }
        // A display's key on a part no control uses: the part a key of its
        // own, each of the cab's parts of its name.
        QString display, key;
        size_t found = 0;
        if (alias.control.isEmpty() && ShapeControls::displayKey(alias.name, display, key))
            for (int part = 0; part < cab.partCount(); ++part)
                if (cab.partName(part).compare(alias.part, Qt::CaseInsensitive) == 0) {
                    keyParts.push_back({part, alias.name});
                    ++found;
                }
        if (found == 0)
            //% "%1: ESD_TSREControlAlias ( %2 %3 %4 ): no control of the cab uses that part"
            problems << qtTrId("shapecontrols.alias.none").arg(file, alias.name, alias.part, alias.control);
    }
}

void Eng::nameCabControls(const CabControls &controls, const ComplexShape &cab) {
    QStringList problems;
    resolveCabAliases(controls, cab, QFileInfo(cab3DShapePath()).fileName(), cabControlNames, cabKeyParts, problems);
    for (const QString &problem : problems)
        Ui::displayMessage(false, problem);
}

std::shared_ptr<Ui::DisplayDocument> Eng::cabPartDisplayKey(int part, QString &key) const {
    key.clear();
    for (const auto &[keyPart, name] : cabKeyParts)
        if (keyPart == part)
            return cabDisplayKeyNamed(name, key);
    return nullptr;
}

std::shared_ptr<Ui::DisplayDocument> Eng::cabDisplayKey(int control, QString &key) const {
    key.clear();
    if (control < 0 || size_t(control) >= cabControlNames.size())
        return nullptr;
    return cabDisplayKeyNamed(cabControlNames[size_t(control)], key);
}

std::shared_ptr<Ui::DisplayDocument> Eng::cabDisplayKeyNamed(const QString &name, QString &key) const {
    key.clear();
    if (!cabDisplays || !cabDisplays->displays)
        return nullptr;
    QString display;
    if (!ShapeControls::displayKey(name, display, key))
        return nullptr;
    const auto &definitions = cabDisplays->displays->definitions();
    const auto &documents = cabDisplays->displays->documents();
    for (size_t i = 0; i < definitions.size() && i < documents.size(); ++i)
        if (documents[i] != nullptr && ::ShapeDisplays::displayName(definitions[i]).compare(display, Qt::CaseInsensitive) == 0)
            return documents[i];
    key.clear();
    return nullptr;
}

bool Eng::cabPartPaths(int control, int part, const float *point, int samples,
                       std::vector<float> &stops, std::vector<std::vector<QVector3D>> &paths, float &current) {
    stops.clear();
    paths.clear();
    current = 0.0f;
    if (!cabPlaced || posedCab == nullptr || cabPose == nullptr)
        return false;
    std::vector<float> wanted;
    QMatrix4x4 placement, posed, parent;
    std::copy(cabPlacement, cabPlacement + 16, placement.data());
    const int up = posedCab->partParent(part);
    if (!cabPose->stops(*posedCab, control, part, samples, wanted, current) || up < 0
            || !posedCab->partMatrix(posedCabState, part, posed.data())
            || !posedCab->partMatrix(posedCabState, up, parent.data()))
        return false;
    // The points in the part's own space: the one picked, its sphere's ends.
    bool invertible = false;
    std::vector<QVector3D> locals{
            (placement * posed).inverted(&invertible).map(QVector3D(point[0], point[1], point[2]))};
    if (!invertible)
        return false;
    if (cabPicker != nullptr)
        for (const CabPicker::Part &p : cabPicker->parts())
            if (p.part == part)
                for (int axis = 0; axis < 3; ++axis)
                    for (float side : {-1.0f, 1.0f}) {
                        QVector3D end(p.center[0], p.center[1], p.center[2]);
                        end[axis] += side * p.radius;
                        locals.push_back(end);
                    }
    paths.assign(locals.size(), {});
    for (const float stop : wanted) {
        QMatrix4x4 own;
        if (!cabPose->partAt(*posedCab, control, part, stop, own.data()))
            continue;
        stops.push_back(stop);
        const QMatrix4x4 at = placement * parent * own;
        for (size_t i = 0; i < locals.size(); ++i)
            paths[i].push_back(at.map(locals[i]));
    }
    return !stops.empty();
}

bool Eng::cabDrawnView(float *viewProjection) const {
    if (!cabPlaced)
        return false;
    std::copy(cabView, cabView + 16, viewProjection);
    return true;
}

std::vector<std::pair<int, QVector3D>> Eng::cabControlCentres() {
    std::vector<std::pair<int, QVector3D>> centres;
    if (!cabPlaced || posedCab == nullptr || cabPicker == nullptr)
        return centres;
    QMatrix4x4 placement;
    std::copy(cabPlacement, cabPlacement + 16, placement.data());
    for (const CabPicker::Part &p : cabPicker->parts()) {
        QMatrix4x4 posed;
        if (p.control >= 0 && posedCab->partMatrix(posedCabState, p.part, posed.data()))
            centres.push_back({p.control, (placement * posed).map(QVector3D(p.center[0], p.center[1], p.center[2]))});
    }
    return centres;
}

void Eng::dropDisplays() {
    if (displays)
        displays->release();
}

void Eng::dropCabDisplays() {
    if (cabDisplays)
        cabDisplays->release();
}

unsigned int Eng::poseShape(ComplexShape *carShape, const std::vector<float> *bogieTurns) {
    if (carShape == nullptr || !carShape->isLoaded())
        return 0;
    if (carAnimation == nullptr || posedShape != carShape) {
        dropDisplays();
        if (posedShape != nullptr) {
            forgetHidden(posedShape, posedState);
            posedShape->releaseState(posedState);
        }
        delete carAnimation;
        posedShape = carShape;
        posedState = carShape->newState();
        if (!definition->skin.isEmpty())
            carShape->setRepaint(posedState, definition->skin);
        carAnimation = definition->maszyna != nullptr ? new CarAnimation(*carShape, *definition->maszyna)
                                                      : new CarAnimation(*carShape, definition->wagonTypeId >= 4, definition->wagonTypeId == 6, definition->wheelRadius, definition->driverWheelRadius);
        for (int g = 0; g < CarAnimation::GroupCount; ++g)
            carAnimation->set(CarAnimation::Group(g), animationWanted[g]);
        for (int n = 1; n <= 2; ++n)
            if (pantographs[n - 1] >= 0)
                carAnimation->setPantograph(n, pantographs[n - 1] > 0, flip != 0);
        // What it found, with TSRE_ANIMATION_LOG set.
        static const bool log = qEnvironmentVariableIsSet("TSRE_ANIMATION_LOG");
        if (log)
            qInfo().noquote() << "animation" << carShape->getPathId() << carAnimation->summary();
        carTravelledSeen = carTravelled;
        animationClock = -1;
        placedKnown = false;
    }
    const qint64 now = animationTimer().elapsed();
    const float dt = animationClock < 0 ? 0.0f : std::clamp(float(now - animationClock) / 1000.0f, 0.0f, 0.5f);
    animationClock = now;
    carAnimation->update(float(carTravelled - carTravelledSeen), dt);
    carTravelledSeen = carTravelled;
    carAnimation->pose(*carShape, posedState, bogieTurns);
    return posedState;
}

float Eng::switchShapeLights(RenderQueue &queue, ComplexShape &carShape, unsigned int state) {
    const float reach = queue.lightReach();
    const EngLights *lights = getLights();
    if (lights == nullptr)
        return reach;
    if (carLights == nullptr)
        carLights = new CarLights();
    carLights->switchShapeLights(carShape, state, *lights, lightsTrain, pathid);
    if (carLights->shapeLightReach() > reach)
        queue.setLightReach(carLights->shapeLightReach());
    return reach;
}

bool Eng::placeOnCarriers(const float *front, const float *rear, float roll, float *placedFront, float *placedRear,
                          std::vector<float> &bogieTurns) {
    if (carAnimation == nullptr || carAnimation->carriers().size() < 2 || ruch1 == NULL || ruch2 == NULL
            || posedShape == nullptr)
        return false;
    // Both ends in the front's tile, the way toward the rear at each.
    const float p0[3] = {front[0], front[1], front[2]};
    const float p1[3] = {rear[0] + 2048 * (rear[5] - front[5]), rear[1], rear[2] + 2048 * (rear[6] - front[6])};
    // Placed as last time while its ends and roll are.
    float key[16];
    std::copy(front, front + 7, key);
    std::copy(rear, rear + 7, key + 7);
    key[14] = roll;
    key[15] = flip ? 1.0f : 0.0f;
    if (placedKnown && std::equal(key, key + 16, placedKey)) {
        std::copy(placedEnds, placedEnds + 7, placedFront);
        std::copy(placedEnds + 7, placedEnds + 14, placedRear);
        bogieTurns = placedTurns;
        return placedOk;
    }
    float t0[3], t1[3];
    // Where the track cannot tell its way: the chord's.
    float chord[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]};
    const float chordLength = std::sqrt(chord[0] * chord[0] + chord[1] * chord[1] + chord[2] * chord[2]);
    for (float &c : chord)
        c = chordLength > 0.0f ? c / chordLength : 0.0f;
    if (!towardRear(*ruch1, front, t0))
        std::copy(chord, chord + 3, t0);
    if (!towardRear(*ruch2, rear, t1))
        std::copy(chord, chord + 3, t1);
    std::vector<CarPlacement::Bogie> bogies;
    for (const CarAnimation::Bogie &b : carAnimation->bogies()) {
        bogies.emplace_back();
        bogies.back().z = b.z;
        if (!posedShape->partRest(b.part, bogies.back().rest))
            return false;
    }
    placedOk = CarPlacement::onCarriers(front, p0, t0, p1, t1, roll, flip != 0, carAnimation->carriers(), bogies,
                                        placedFront, placedRear, bogieTurns);
    std::copy(key, key + 16, placedKey);
    std::copy(placedFront, placedFront + 7, placedEnds);
    std::copy(placedRear, placedRear + 7, placedEnds + 7);
    placedTurns = bogieTurns;
    placedKnown = true;
    return placedOk;
}

bool Eng::placedMatrix(const float *tile, float *matrix) {
    if (loaded != 1 || ruch1 == NULL || ruch2 == NULL)
        return false;
    // As pushRenderItemOnTrack places it (its carriers' fit cached by its
    // ends: the paint finds it again).
    float selev1, selev2;
    float pivot1 = 0.0f, pivot2 = 0.0f;
    float front[7], rear[7];
    const float *first = ruch1->getCurrentPosition(&selev1, &pivot1);
    std::copy(first, first + 7, front);
    const float *second = ruch2->getCurrentPosition(&selev2, &pivot2);
    std::copy(second, second + 7, rear);
    const float roll = (selev1 + selev2) / 2.0;
    const float lift = CarPlacement::liftOf((pivot1 + pivot2) / 2.0f, roll);
    float placedFront[7], placedRear[7];
    std::vector<float> bogieTurns;
    Mat4::identity(matrix);
    if (placeOnCarriers(front, rear, roll, placedFront, placedRear, bogieTurns))
        CarPlacement::placeCar(matrix, tile, placedFront, placedRear, roll, flip, lift);
    else
        CarPlacement::placeCar(matrix, tile, front, rear, roll, flip, lift);
    return true;
}

bool Eng::lastDrawn(float *matrix, int *tile, qint64 *when) const {
    if (drawnWhen < 0)
        return false;
    std::copy(drawnMatrix, drawnMatrix + 16, matrix);
    tile[0] = drawnTile[0];
    tile[1] = drawnTile[1];
    *when = drawnWhen;
    return true;
}

void Eng::pushRenderItemBetween(RenderQueue &queue, const float *playerT, quint32 selectionId, bool selected,
                                const float *front, const float *rear, float roll, bool flipped,
                                const std::vector<float> *bogieTurns, float lift) {
    if (loaded != 1) return;

    const long long int shapeLibId = resolveShapeIds();

    queue.pushTransform();
    CarPlacement::placeCar(queue.transform(), playerT, front, rear, roll, flipped, lift);
    std::copy(queue.transform(), queue.transform() + 16, drawnMatrix);
    drawnTile[0] = int(std::lround(playerT[0]));
    drawnTile[1] = int(std::lround(playerT[1]));
    drawnWhen = WorldObj::clock();

    // Its distance level (shapes task 11) as world objects choose theirs,
    // from where its origin is from the camera; the shadow maps take the
    // same, so a near car shadows itself in detail.
    const float *model = queue.transform();
    const float *camera = GLUU::get()->cameraPosition;
    const float dx = model[12] - camera[0], dy = model[13] - camera[1], dz = model[14] - camera[2];
    const ShapeLod::Place place{std::sqrt(dx * dx + dz * dz), dy, {-dx, -dy, -dz}, model};
    // A static consist's car stays in the cached shadow maps and the sky
    // enclosure: its place goes into their sums, so they are drawn again
    // when it is placed, moved or gone. Any other car standing a while
    // (its place unchanged StandingMs, not seen from its cab) goes into the
    // lamps' cached maps (task renderer 46) and the sun's (task renderer
    // 47): drawn into the maps reaching it once, out of them as it moves
    // off. Its two-state parts (doors, pantographs, mirrors, windows) where
    // they rest go into its place; one on its way, or its wipers on, keeps
    // it moving (the caches would hold it mid-way).
    float partsRest = 0.0f;
    bool partsMoving = false;
    if (carAnimation != nullptr)
        for (int g = 0; g < CarAnimation::GroupCount; ++g) {
            const CarAnimation::Group group = CarAnimation::Group(g);
            if (group == CarAnimation::Wipers) {
                partsMoving = partsMoving || carAnimation->isSet(group);
                continue;
            }
            const float progress = carAnimation->progress(group);
            partsMoving = partsMoving || (progress > 0.0f && progress < 1.0f);
            partsRest += progress * float(g + 1);
        }
    const float placed[16] = {front[0], front[1], front[2], front[5], front[6],
                              rear[0], rear[1], rear[2], rear[5], rear[6], flipped ? 1.0f : 0.0f,
                              float(shapeIds[shapeLibId]), roll, carAnimation != nullptr ? 1.0f : 0.0f,
                              float(cabViewpoint), partsRest};
    const quint64 hash = quint64(qHashBits(placed, sizeof(placed), 0x9e3779b9U)) * 0x9e3779b97f4a7c15ULL + 1;
    const qint64 now = WorldObj::clock();
    if (hash != placedHash || partsMoving) {
        placedHash = hash;
        placedSince = now;
    }
    const float radius = definition->size[2] * 0.5f + 2.0f;
    // TSRE_TRAIN_STANDING_MS: how long (ms) a car stands before the lamps'
    // maps take it, to compare their shadows with the boxes'.
    static const qint64 standingMs = qEnvironmentVariableIsSet("TSRE_TRAIN_STANDING_MS")
            ? qEnvironmentVariableIntValue("TSRE_TRAIN_STANDING_MS") : StandingMs;
    // Never a car of the train the camera is in (task renderer 50): its own
    // map holds it there, and the static maps' coarse copy would shadow its
    // interior.
    const bool standing = !staticOnTrack && cabViewpoint < 0 && now - placedSince >= standingMs
            && std::find(viewerTrain.begin(), viewerTrain.end(), this) == viewerTrain.end();
    // What it draws in its own frame, for its lamps' maps there (task
    // renderer 46 C): not its place, bogies or wheels; its parts once they
    // rest.
    if (!partsMoving) {
        const bool cabView = cabViewpoint >= 0;
        const float content[4] = {float(shapeIds[shapeLibId]), cabView ? 1.0f : 0.0f,
                                  shapesLoaded(cabView) ? 1.0f : 0.0f, partsRest};
        contentHash = quint64(qHashBits(content, sizeof(content), 0x2545f491U)) * 0x9e3779b97f4a7c15ULL + 1;
        // Seen from its cab, its worked controls where they are.
        if (cabView)
            contentHash ^= cabControlsHash * 0xc2b2ae3d27d4eb4fULL;
    }
    if (staticOnTrack) {
        queue.addShadowSignature(hash);
        queue.addShadowObject(hash, model[12], model[13], model[14], radius);
        queue.addSceneSignature(hash);
    } else if (standing) {
        queue.addStandingCar(hash ^ 0x5bd1e995ULL, model[12], model[13], model[14], radius);
    }
    // Its boxes for the lamps (task renderer 46 A), drawn over the maps of
    // the lamps reaching it while it moves: its body above its bogies, the
    // whole length and width, and a bogie at each carrier (front and rear),
    // so the light under the body between them passes. A car in detail (the
    // driven cab, the cab ridden: lampDetail) draws its own shape instead
    // (seen from its cab, the cab's), its boxes only finding the lamps.
    if (!staticOnTrack && (cabViewpoint < 0 || lampDetail)) {
        const float width = definition->size[0] > 0.0f ? definition->size[0] : 3.0f;
        const float height = definition->size[1] > 0.0f ? definition->size[1] : 4.0f;
        const float length = definition->size[2] > 0.0f ? definition->size[2] : 20.0f;
        const float bottom = std::clamp(0.28f * height, 0.5f, 1.2f);
        const float body[3] = {0.0f, 0.5f * (bottom + height), 0.0f};
        const float bodyHalf[3] = {0.5f * width, 0.5f * (height - bottom), 0.5f * length};
        const float dx = front[0] - (rear[0] + 2048 * (rear[5] - front[5]));
        const float dy = front[1] - rear[1];
        const float dz = front[2] - (rear[2] + 2048 * (rear[6] - front[6]));
        const float span = 0.5f * std::sqrt(dx * dx + dy * dy + dz * dz);
        const bool bogies = span > 1.0f && bottom > 0.3f;
        // All of it first, then its body and bogies within.
        const float all[3] = {0.0f, 0.5f * (0.15f + height), 0.0f};
        const float allHalf[3] = {0.5f * width, 0.5f * (height - 0.15f), 0.5f * length};
        queue.addCarBox(this, model, all, allHalf, bogies ? 3 : 1, lampDetail, standing, contentHash);
        queue.addCarBox(this, model, body, bodyHalf, 0, lampDetail, standing);
        if (bogies) {
            const float bogieHalf[3] = {std::min(1.3f, 0.5f * width), 0.5f * (bottom - 0.15f), std::min(1.5f, 0.5f * span)};
            for (const float side : {-1.0f, 1.0f}) {
                const float bogie[3] = {0.0f, 0.5f * (bottom + 0.15f), side * span};
                queue.addCarBox(this, model, bogie, bogieHalf, 0, lampDetail, standing);
            }
        }
    }

    // Activities submit their consists with the editor overlays; the
    // rolling stock itself is scene geometry, lit and shadowed. Trains count
    // as animated (they move, their parts animate): they cast on top of the
    // cached static shadow maps (task renderer 37) and are no roofs in the
    // cached sky enclosure maps (task renderer 27); static consists do
    // neither.
    const RenderQueue::Layer layer = queue.layer();
    const bool animated = queue.animatedEnabled();
    const void *motionOwner = queue.motionOwnerNow();
    queue.setLayer(RenderQueue::LAYER_SCENE);
    queue.setAnimated(!staticOnTrack);
    queue.setLampStatic(standing, this);
    // The camera inside it (its cab view, the walking character in it): its
    // lamps' ambient fills light (task renderer 46 C).
    queue.setViewerInside(cabViewpoint >= 0 || viewerCar == this);
    // Its parts' last-frame matrices are its own (task renderer 38).
    queue.setMotionOwner(this);
    // A car in detail moving: its shape's shadow level for the lamps' tiles
    // where that is not the view's (else the view's parts stand for it),
    // drawn nowhere else, its lights left out (task renderer 46 A).
    auto pushLampStandIn = [&](ComplexShape *shape, unsigned int state) {
        if (!lampDetail || standing || staticOnTrack || !Game::localLightsEnabled)
            return;
        const int shadow = shape->shadowLevel();
        const int viewLevel = ShapeLod::level(*shape, place);
        if (shadow < 0 || shadow == viewLevel)
            return;
        shape->setCurrentDistanceLevel(state, shadow);
        shape->setShadowDistanceLevel(state, -1);
        const bool lightsOn = queue.lightsOn();
        queue.setLightsOn(false);
        queue.setLampOnly(true);
        shape->pushRenderItem(queue, 0, state);
        queue.setLampOnly(false);
        queue.setLightsOn(lightsOn);
        shape->setCurrentDistanceLevel(state, viewLevel);
        shape->setShadowDistanceLevel(state, ShapeLod::shadowLevel(*shape, place, viewLevel));
    };
    // Seen from inside its 3D cab, the cab's shape in place of its body and
    // its loads (Open Rails draws the cab alone), or on top of them (a
    // MaSzyna cab model, task maszyna 04); the body until the cab has loaded
    // (pushed, a shape starts loading).
    ComplexShape *cab = cabViewpoint >= 0 ? cab3DShapeOf(shapeLibId) : nullptr;
    if (cab != nullptr && !cab->isLoaded()) {
        cab->pushRenderItem(queue, selectionId, 0);
        cab = nullptr;
    }
    cabPlaced = cab != nullptr;
    const std::shared_ptr<const CabControls> cabControlsDrawn = cab != nullptr ? definition->cab3DControlsAt(cabRear())
                                                                               : nullptr;
    const bool body = cab == nullptr || (cabControlsDrawn != nullptr && cabControlsDrawn->drawsBody());
    // What its body draws past its shape's last level (task shapes 16): its
    // loads, lamps and smoke go with it.
    ShapeLod::Drawing drawing;
    if (cab != nullptr) {
        // Its parts as its controls stand, and where it is for the mouse
        // (task driving 08), with the view the scene is gathered in.
        std::copy(queue.transform(), queue.transform() + 16, cabPlacement);
        std::copy(GLUU::get()->pMatrix, GLUU::get()->pMatrix + 16, cabView);
        const unsigned int state = poseCab(cab);
        // Its light (task maszyna 04): the cab's shape lit whole (a MaSzyna
        // cab model, as its interior light), from inside.
        if (state != 0)
            cab->setClassLight(state, QString(), cabLightLevel);
        if (ShapeLod::apply(*cab, state, place)) {
            // Its displays (task scripting 07) as its body's: the state's
            // textures as their documents' are now, then its squares on its
            // parts as posed; in its own state only (0 is every car's).
            if (state != 0)
                Ui::RouteDisplays::instance().overrideTextures(cabDisplays, *cab, state);
            cab->pushRenderItem(queue, selectionId, state);
            pushLampStandIn(cab, state);
            if (state != 0)
                Ui::RouteDisplays::instance().pushCar(cabDisplays, queue, *cab, state, displayTrain, displayCar,
                                                      displayStanding, selectionId, place.distance, &cabScreens);
        }
        // Its shape's lights its ENG lights switch (task shapes 14), its
        // headlights lighting the track ahead of the cab.
        if (!body && shapeIds[shapeLibId] >= 0) {
            ComplexShape *carShape = Game::currentShapeLib->shape[shapeIds[shapeLibId]];
            if (carShape->isLoaded()) {
                const unsigned int carState = poseShape(carShape, bogieTurns);
                const float reach = switchShapeLights(queue, *carShape, carState);
                carShape->pushLights(queue, carState);
                queue.setLightReach(reach);
            }
        }
    }
    // What its cab's shape stands in for, hidden from it (task maszyna 04).
    const QStringList hidden = partsHiddenFrom(cab != nullptr);
    if (body && shapeIds[shapeLibId] >= 0) {
        // Its parts posed in its own state (task shapes 12).
        ComplexShape *carShape = Game::currentShapeLib->shape[shapeIds[shapeLibId]];
        const unsigned int state = poseShape(carShape, bogieTurns);
        hideParts(carShape, state, hidden);
        lightCabClasses(carShape, state);
        drawing = ShapeLod::apply(*carShape, state, place);
        queue.setLightsShown(drawing.lights);
        if (drawing) {
            // The state's textures as its displays' are now (task scripting 02).
            Ui::RouteDisplays::instance().overrideTextures(displays, *carShape, state);
            const float reach = switchShapeLights(queue, *carShape, state);
            // Its MaSzyna lamps' parts, lit or dark (task maszyna 07).
            switchLampParts(carShape, state);
            carShape->pushRenderItem(queue, selectionId, state);
            queue.setLightReach(reach);
            pushLampStandIn(carShape, state);
            // Its displays on its parts as posed (task scripting 02).
            Ui::RouteDisplays::instance().pushCar(displays, queue, *carShape, state, displayTrain, displayCar,
                                                  displayStanding, selectionId, place.distance);
        }
    }

    for (int i = 0; i < freightShapeIds.size() && body && drawing; i++) {
        if (freightShapeIds[i][shapeLibId] >= 0) {
            queue.pushTransform();
            // Its offset as Open Rails adds it (z mirrored from MSTS's), in
            // the car's shape space (x mirrored: the shapes' mirrored root),
            // as the Shape Viewer has it: x was not mirrored here, and a
            // driver sat outside the cab (the user, 2026-10-28, SA103-013).
            Mat4::translate(queue.transform(), queue.transform(), -definition->freightAnims[i].offset[0], definition->freightAnims[i].offset[1], -definition->freightAnims[i].offset[2]);
            ComplexShape *freight = Game::currentShapeLib->shape[freightShapeIds[i][shapeLibId]];
            const unsigned int state = freightState(i, freight);
            hideParts(freight, state, hidden);
            lightCabClasses(freight, state);
            // A low-poly interior seen from outside: its glass behind the car's own
            // (RenderQueue::setBlendedBehind).
            queue.setBlendedBehind(definition->freightAnims[i].interior && !queue.viewerInside()
                                           ? std::max(definition->size[2], 10.0f) : 0.0f);
            if (ShapeLod::apply(*freight, state, place))
                freight->pushRenderItem(queue, selectionId, state);
            queue.setBlendedBehind(0.0f);
            queue.popTransform();
        }
    }
    // Its lamps (task renderer 34), once its shape shows; from its cab their
    // beams alone.
    const EngLights *carLightsData = getLights();
    if (drawing && carLightsData != nullptr && shapeIds[shapeLibId] >= 0
            && Game::currentShapeLib->shape[shapeIds[shapeLibId]]->isLoaded()) {
        if (carLights == nullptr)
            carLights = new CarLights();
        carLights->push(queue, *carLightsData, lightsTrain, definition->size[2] * 0.5f, selectionId, cab == nullptr);
    }
    queue.setLightsShown(true);
    queue.setLayer(layer);
    queue.setAnimated(animated);
    queue.setLampStatic(false);
    queue.setViewerInside(false);
    queue.setMotionOwner(motionOwner);
    if (drawing)
        emitExhaust(model);
    if (selected && cab == nullptr)
        pushDrawBorder3d(queue);
    queue.popTransform();
}

const Eng *Eng::viewerCar = nullptr;
std::vector<const Eng *> Eng::viewerTrain;

// Emitters farther from the camera give out nothing (m).
static constexpr float ExhaustDistance = 2000.0f;

void Eng::emitExhaust(const float *model, bool preview, const void *owner) {
    ExhaustParticles &particles = ExhaustParticles::instance();
    if (!particles.acceptsGas())
        return;
    if (definition->maszyna != nullptr) {
        emitMaszynaSmoke(model, preview, owner);
        return;
    }
    if (definition->emitters.isEmpty())
        return;
    const float *camera = GLUU::get()->cameraPosition;
    const float dx = model[12] - camera[0], dy = model[13] - camera[1], dz = model[14] - camera[2];
    if (dx * dx + dy * dy + dz * dz > ExhaustDistance * ExhaustDistance)
        return;
    const CarExhaust previewed = preview ? testExhaust(definition->exhaustKinds) : CarExhaust();
    const CarExhaust *out = preview ? &previewed : exhaust();
    if (out == NULL)
        return;
    // A kind's flow shared by its emitters.
    const QVector<VehicleDefinition::Emitter> &emitters = definition->emitters;
    int kinds[32];
    int shared[32] = {};
    const int count = std::min(int(emitters.size()), 32);
    for (int i = 0; i < count; ++i) {
        kinds[i] = definition->exhaustKinds.indexOf(emitters[i].kind);
        if (kinds[i] >= 0 && kinds[i] < 32)
            ++shared[kinds[i]];
    }
    for (int i = 0; i < count; ++i) {
        const int kind = kinds[i];
        if (kind < 0 || kind >= 32 || kind >= int(out->outputs.size()))
            continue;
        // A point and a way of its shape, whose root mirrors x.
        const VehicleDefinition::Emitter &e = emitters[i];
        const float point[3] = {-e.position[0], e.position[1], e.position[2]};
        const float local[3] = {-e.direction[0], e.direction[1], e.direction[2]};
        float at[3], way[3];
        for (int r = 0; r < 3; ++r) {
            at[r] = model[r] * point[0] + model[4 + r] * point[1] + model[8 + r] * point[2] + model[12 + r];
            way[r] = model[r] * local[0] + model[4 + r] * local[1] + model[8 + r] * local[2];
        }
        const float length = std::sqrt(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);
        if (length > 0.0f)
            for (float &w : way)
                w /= length;
        particles.emitGas(owner != nullptr ? owner : this, i, at, way, e.diameter, out->outputs[kind],
                          1.0f / float(shared[kind]), exhaustWetness(e.kind));
    }
}

// A MaSzyna diesel's smoke (task maszyna 07): out of its model's smoke
// sources, up, its engine's exhaust (the exhaust kind) shared by them and
// adapted by each source's preset (MaszynaSmoke).
void Eng::emitMaszynaSmoke(const float *model, bool preview, const void *owner) {
    if (!findMaszynaParts() || maszynaSmoke.empty())
        return;
    ExhaustParticles &particles = ExhaustParticles::instance();
    const int kind = definition->exhaustKinds.indexOf(QStringLiteral("exhaust"));
    if (kind < 0)
        return;
    const float *camera = GLUU::get()->cameraPosition;
    const float dx = model[12] - camera[0], dy = model[13] - camera[1], dz = model[14] - camera[2];
    if (dx * dx + dy * dy + dz * dz > ExhaustDistance * ExhaustDistance)
        return;
    const CarExhaust previewed = preview ? testExhaust(definition->exhaustKinds) : CarExhaust();
    const CarExhaust *out = preview ? &previewed : exhaust();
    if (out == NULL || kind >= int(out->outputs.size()) || out->outputs[size_t(kind)].flow <= 0.0f)
        return;
    const int count = std::min(int(maszynaSmoke.size()), 32);
    for (int i = 0; i < count; ++i) {
        const MaszynaSmoke::Source &s = maszynaSmoke[size_t(i)];
        // A point of its shape, whose root mirrors x, and up.
        const float point[3] = {-s.position[0], s.position[1], s.position[2]};
        float at[3], way[3];
        for (int r = 0; r < 3; ++r) {
            at[r] = model[r] * point[0] + model[4 + r] * point[1] + model[8 + r] * point[2] + model[12 + r];
            way[r] = model[4 + r];
        }
        const float length = std::sqrt(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);
        if (length > 0.0f)
            for (float &w : way)
                w /= length;
        const ExhaustOutput gas = MaszynaSmoke::adapt(out->outputs[size_t(kind)], *s.preset);
        particles.emitGas(owner != nullptr ? owner : this, i, at, way, s.preset->diameter, gas,
                          1.0f / float(count), exhaustWetness(QString::fromLatin1(s.preset->kind)));
    }
}

void Eng::move(float m){
    // Its wheels turned by it (task shapes 12): toward its front as its
    // consist lists it, its shape's the other way when flipped.
    carTravelled += flip ? -m : m;
    if(ruch1 != NULL)
        ruch1->next(m);
    if(ruch2 != NULL)
        ruch2->next(m);
}

void Eng::placeOnTrack(int frontNode, float frontDistance, int frontDirection,
                       int rearNode, float rearDistance, int rearDirection){
    if(ruch1 == NULL)
        ruch1 = new Ruch();
    if(ruch2 == NULL)
        ruch2 = new Ruch();
    ruch1->place(frontNode, frontDistance, frontDirection);
    ruch2->place(rearNode, rearDistance, rearDirection);
}

void Eng::moveOnTrack(float metres, bool backwards, QMap<int, int> *junctions){
    if(ruch1 == NULL || ruch2 == NULL || metres <= 0.0f)
        return;
    if(junctions == NULL){
        // No route to follow: within each end's node (a junction's branch
        // unknown here).
        for(Ruch *end : {ruch1, ruch2}){
            const bool ahead = (end->nodeWay() > 0) != backwards;
            const float left = ahead ? end->nodeSpan() - end->nodeDistance() : end->nodeDistance();
            metres = std::min(metres, std::max(0.0f, left - 0.001f));
        }
    }
    for(Ruch *end : {ruch1, ruch2}){
        end->setJunctions(junctions);
        if(backwards)
            end->back(-metres);
        else
            end->next(metres);
        end->setJunctions(NULL);
    }
}

float Eng::getCurrentElevation(){
    if(ruch1 == NULL)
        return 0;
    if(ruch2 == NULL)
        return 0;
    
    float *drawPosition1 = ruch1->getCurrentPosition();
    float *drawPosition2 = ruch2->getCurrentPosition();
    drawPosition2[0] += 2048*(drawPosition2[5]-drawPosition1[5]);
    drawPosition2[2] += 2048*(drawPosition2[6]-drawPosition1[6]);
    float d = Vec3::distance(drawPosition1, drawPosition2);
    float h = drawPosition1[1] - drawPosition2[1];
    return (h/d)*1000.0;
}

float Eng::getTotalDistanceDownPath(){
    if(ruch1 == NULL)
        return 0;
    return ruch1->getDistanceDownPath();
}

void Eng::initOnTrack(float *tpos, int direction, QMap<int, int>* junctionDirections, float offset){
    TDB* tdb = Game::trackDB;
    
    if(ruch1 == NULL)
        ruch1 = new Ruch();
    ruch1->set(tpos[0], tpos[1], direction, junctionDirections);
    ruch1->trackPassingItems(true);
    if(offset != 0)
        ruch1->next(offset);
    if(ruch2 == NULL)
        ruch2 = new Ruch();
    ruch2->set(tpos[0], tpos[1], direction, junctionDirections);
    ruch2->next(offset - getFullWidth());
    //ruch1->getCurrentPosition();
    
    //qDebug() << drawPosition[0] << drawPosition[1] << drawPosition[2];
    //qDebug() << drawPosition[5] << drawPosition[6];

    //    qDebug() << "fail";
    //    this->loaded = -1;
    this->loaded = 1;
    qDebug() << "ok";
}

void Eng::fillContentHierarchyInfo(QVector<ContentHierarchyInfo*>& list, int parent){
    ContentHierarchyInfo *info = new ContentHierarchyInfo();
    info->parent = parent;
    info->name = name;
    info->eng = this;
    info->type = "eng";
    list.push_back(info);
    parent = list.size()-1;

    long long int shapeLibId = reinterpret_cast<long long int>(Game::currentShapeLib);
    if(shapeIds[shapeLibId] >= 0) 
        if(Game::currentShapeLib->shape[shapeIds[shapeLibId]] != NULL){
            Game::currentShapeLib->shape[shapeIds[shapeLibId]]->fillContentHierarchyInfo(list, list.size()-1);
        }

    for(int i = 0; i < freightShapeIds.size(); i++){
        if(freightShapeIds[i][shapeLibId] >= 0) {
            if(Game::currentShapeLib->shape[freightShapeIds[i][shapeLibId]] != NULL){
                Game::currentShapeLib->shape[freightShapeIds[i][shapeLibId]]->fillContentHierarchyInfo(list, parent);
            }
        }
    }
}
