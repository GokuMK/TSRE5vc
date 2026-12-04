/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors. 
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later. 
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/world/objects/WorldObj.h>
#include <tsre/world/objects/TelepoleObj.h>
#include <tsre/shape/ComplexShape.h>
#include <tsre/shape/ShapeLib.h>
#include <tsre/shape/ShapeLod.h>
#include <tsre/fileFunctions/ParserX.h>
#include <tsre/math3d/GLMatrix.h>
#include <math.h>
#include <algorithm>
#include <QString>
#include <QElapsedTimer>
#include <tsre/world/objects/StaticObj.h>
#include <tsre/world/objects/DynTrackObj.h>
#include <tsre/world/objects/ForestObj.h>
#include <tsre/world/objects/TransferObj.h>
#include <tsre/world/objects/TrackObj.h>
#include <tsre/world/objects/SpeedpostObj.h>
#include <tsre/world/objects/SignalObj.h>
#include <tsre/world/objects/PlatformObj.h>
#include <tsre/world/objects/TrWatermarkObj.h>
#include <tsre/world/objects/LevelCrObj.h>
#include <tsre/world/objects/PickupObj.h>
#include <tsre/world/objects/HazardObj.h>
#include <tsre/world/objects/RulerObj.h>
#include <tsre/world/objects/SoundRegionObj.h>
#include <tsre/world/objects/SoundSourceObj.h>
#include <tsre/world/objects/CarSpawnerObj.h>
#include <tsre/Game.h>
#include <settings/SettingsAccess.h>
#include <tsre/fileFunctions/TS.h>

bool WorldObj::positiveQuaternionSerialization() {
    return Settings::boolean("core.geometry.positiveQuaternionsOnly");
}
#include <tsre/world/TerrainLib.h>
#include <routeEditor/RouteEditorClient.h>
#include <tsre/world/Route.h>
#include <tsre/world/Trk.h>
#include <tsre/renderer/Renderer.h>
#include <tsre/world/ObjectBorders.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

TrackItemObj* WorldObj::pointer3d = NULL;

void WorldObj::loadingFixes(){

}

void WorldObj::setModified(bool val){
    modified = val;
    if(val)
        changedAt = clock();
    
    if(Game::serverClient != NULL && val)
        Game::serverClient->updateWorldObjData(this);
    // Its track items changed with it: the databases record them (task
    // tracks 16: a speed post changes the superelevation), and a client
    // sends them to its server.
    if(val){
        QVector<int> ids;
        getTrackItemIds(ids, 0);
        if(Game::trackDB != NULL)
            foreach(int i, ids)
                Game::trackDB->updateTrItem(i);
        ids.clear();
        getTrackItemIds(ids, 1);
        if(Game::roadDB != NULL)
            foreach(int i, ids)
                Game::roadDB->updateTrItem(i);
    }
        
}

int WorldObj::isTrackObj(QString sh) {
    if (sh == "signal") {
        return 1;
    } else if (sh == "speedpost") {
        return 1;
    } else if (sh == "collideobject") {
        return 0;
    } else if (sh == "platform") {
        return 1;
    } else if (sh == "siding") {
        return 1;
    } else if (sh == "carspawner") {
        return 2;
    } else if (sh == "levelcr") {
        return 3;
    } else if (sh == "pickup") {
        return 1;
    } else if (sh == "hazard") {
        return 1;
    } else if (sh == "soundregion") {
        return 1;
    } 
    return 0;
}


WorldObj* WorldObj::createObj(TS::TokenId sh) {
    WorldObj* nowy;
    if (sh == TS::Static) {
        nowy = (WorldObj*) (new StaticObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->sstatic;
    } else if(sh == TS::Signal) {
        nowy = (WorldObj*) (new SignalObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->signal;
    } else if (sh == TS::Speedpost) {
        nowy = (WorldObj*) (new SpeedpostObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->speedpost;
    } else if (sh == TS::TrackObj) {
        nowy = (WorldObj*) (new TrackObj());
        (nowy)->resPath = Game::root + "/GLOBAL/SHAPES";
        (nowy)->typeID = (nowy)->trackobj;
    } else if (sh == TS::Gantry) {
        nowy = (WorldObj*) (new StaticObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->gantry;
    } else if (sh == TS::CollideObject) {
        nowy = (WorldObj*) (new StaticObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->collideobject;
    } else if (sh == TS::Dyntrack) {
        nowy = (WorldObj*) (new DynTrackObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/TEXTURES";
        (nowy)->typeID = (nowy)->dyntrack;
    } else if (sh == TS::Telepole) {
        nowy = new TelepoleObj();
    } else if (sh == TS::Forest) {
        nowy = (WorldObj*) (new ForestObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/TEXTURES";
        (nowy)->typeID = (nowy)->forest;
    } else if (sh == TS::Transfer) {
        nowy = (WorldObj*) (new TransferObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/TEXTURES";
        (nowy)->typeID = (nowy)->transfer;
    } else if (sh == TS::Platform) {
        nowy = (WorldObj*) (new PlatformObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->platform;
    } else if (sh == TS::Siding) {
        nowy = (WorldObj*) (new PlatformObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->siding;
    } else if (sh == TS::CarSpawner) {
        nowy = (WorldObj*) (new CarSpawnerObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->carspawner;
    } else if (sh == TS::LevelCr) {
        nowy = (WorldObj*) (new LevelCrObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->levelcr;
    } else if (sh == TS::Pickup) {
        nowy = (WorldObj*) (new PickupObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->pickup;
    } else if (sh == TS::Hazard) {
        nowy = (WorldObj*) (new HazardObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->hazard;
    } else if (sh == TS::Soundsource) {
        nowy = (WorldObj*) (new SoundSourceObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->soundsource;
    } else if (sh == TS::Soundregion) {
        nowy = (WorldObj*) (new SoundRegionObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->soundregion;
    } else {
        qDebug() << "# Unsupported WorldObj !!! " << TS::describe(sh);
        //(*nowy) = new WorldObj();
        return NULL;
        //
    }
    (nowy)->type = TS::name(sh);
    return nowy;
}

WorldObj* WorldObj::createObj(QString sh) {
    WorldObj* nowy;
    if (sh == "static") {
        nowy = (WorldObj*) (new StaticObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->sstatic;
    } else if (sh == "signal") {
        nowy = (WorldObj*) (new SignalObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->signal;
    } else if (sh == "speedpost") {
        nowy = (WorldObj*) (new SpeedpostObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->speedpost;
    } else if (sh == "trackobj") {
        nowy = (WorldObj*) (new TrackObj());
        (nowy)->resPath = Game::root + "/GLOBAL/SHAPES";
        (nowy)->typeID = (nowy)->trackobj;
    } else if (sh == "gantry") {
        nowy = (WorldObj*) (new StaticObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->gantry;
    } else if (sh == "collideobject") {
        nowy = (WorldObj*) (new StaticObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->collideobject;
    } else if (sh == "dyntrack") {
        nowy = (WorldObj*) (new DynTrackObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/TEXTURES";
        (nowy)->typeID = (nowy)->dyntrack;
    } else if (sh == "telepole") {
        nowy = new TelepoleObj();
    } else if (sh == "forest") {
        nowy = (WorldObj*) (new ForestObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/TEXTURES";
        (nowy)->typeID = (nowy)->forest;
    } else if (sh == "transfer") {
        nowy = (WorldObj*) (new TransferObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/TEXTURES";
        (nowy)->typeID = (nowy)->transfer;
    } else if (sh == "platform") {
        nowy = (WorldObj*) (new PlatformObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->platform;
    } else if (sh == "siding") {
        nowy = (WorldObj*) (new PlatformObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->siding;
    } else if (sh == "carspawner") {
        nowy = (WorldObj*) (new CarSpawnerObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->carspawner;
    } else if (sh == "levelcr") {
        nowy = (WorldObj*) (new LevelCrObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->levelcr;
    } else if (sh == "pickup") {
        nowy = (WorldObj*) (new PickupObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->pickup;
    } else if (sh == "hazard") {
        nowy = (WorldObj*) (new HazardObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->hazard;
    } else if (sh == "soundsource") {
        nowy = (WorldObj*) (new SoundSourceObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->soundsource;
    } else if (sh == "soundregion") {
        nowy = (WorldObj*) (new SoundRegionObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->soundregion;
    } else if (sh == "ruler") {
        nowy = (WorldObj*) (new RulerObj());
        (nowy)->resPath = Game::root + "/ROUTES/" + Game::route + "/SHAPES";
        (nowy)->typeID = (nowy)->ruler;
    } else {
        qDebug() << " Unsupported WorldObj !!! " + sh;
        //(*nowy) = new WorldObj();
        return NULL;
        //
    }
    (nowy)->type = sh;
    return nowy;
}

QString WorldObj::getResPath(Ref::RefItem* sh) {
    if (sh->type == "static") {
        return Game::root + "/ROUTES/" + Game::route + "/SHAPES/"+sh->getShapeName();
    } else if (sh->type == "signal") {
        return Game::root + "/ROUTES/" + Game::route + "/SHAPES/"+sh->getShapeName();
    } else if (sh->type == "speedpost") {
        return Game::root + "/ROUTES/" + Game::route + "/SHAPES/"+sh->getShapeName();
    } else if (sh->type == "trackobj") {
        return Game::root + "/GLOBAL/SHAPES/"+sh->getShapeName();
    } else if (sh->type == "gantry") {
        return Game::root + "/ROUTES/" + Game::route + "/SHAPES/"+sh->getShapeName();
    } else if (sh->type == "collideobject") {
        return Game::root + "/ROUTES/" + Game::route + "/SHAPES/"+sh->getShapeName();
    } else if (sh->type == "telepole") {
        return Game::root + "/ROUTES/" + Game::route + "/SHAPES/"+sh->getShapeName();
    } else {
        return "";
    }
    return "";
}

WorldObj::WorldObj() {
    this->typeObj = this->worldobj;
    this->shape = -1;
    this->loaded = false;
    this->selected = false;
    this->modified = false;
    this->tRotation[0] = 0;
    this->tRotation[1] = 0;
}

WorldObj::WorldObj(const WorldObj& o) {
    typeObj = o.typeObj;
    UiD = o.UiD;
    typeID = o.typeID;
    fileName = o.fileName;
    Vec3::copy(position, (float*)o.position);
    Vec3::copy(placedAtPosition, (float*)o.placedAtPosition);
    Vec3::copy(firstPosition, (float*)o.firstPosition);
    Quat::copy(qDirection, (float*)o.qDirection);
    memcpy(matrix, o.matrix, sizeof(float)*16);
    staticDetailLevel = o.staticDetailLevel;
    tsreLightRange = o.tsreLightRange;
    tsreLightSchedule = o.tsreLightSchedule;
    tsreRepaint = o.tsreRepaint;
    tsreWalk = o.tsreWalk;
    tsreCollision = o.tsreCollision;
    staticFlags = o.staticFlags;
    vDbId = o.vDbId;
    collideFlags = o.collideFlags;
    collideFunction = o.collideFunction;
    type = o.type;
    resPath = o.resPath;
    skipLevel = o.skipLevel;
    x = o.x;
    y = o.y;
    shape = o.shape;
    shapePointer = o.shapePointer;
    loaded = o.loaded;
    size = o.size;
    jestPQ = o.jestPQ;
    modified = o.modified;
    snapable = o.snapable;
    Vec2::copy(tRotation, (float*)o.tRotation);
    endp = o.endp;
    templateName = o.templateName;
    sectionIdx = o.sectionIdx;
    trLoaded = o.trLoaded;
    if(o.matrix3x3 != NULL){
        matrix3x3 = new float[9];
        memcpy(matrix3x3, o.matrix3x3, sizeof(float)*9);
    }
        
}

WorldObj* WorldObj::clone(){
    return new WorldObj(*this);
}

WorldObj::~WorldObj() {
}

bool WorldObj::allowNew(){
    return false;
}

bool WorldObj::isTrackItem(){
    return false;
}

bool WorldObj::isSoundItem(){
    return false;
}

bool WorldObj::containsTrackItem(int tdbId, int id){
    return false;
}

void WorldObj::getTrackItemIds(QVector<int> &ids, int tdbId){
    
}

void WorldObj::addTrackItemIdOffset(unsigned int trackOffset, unsigned int roadOffset){
    
}

void WorldObj::getMapLine(std::vector<float> &segments, int tileX, int tileZ){

}

bool WorldObj::hasLinePoints(){
    return false;
}

void WorldObj::getLinePoints(float *&punkty){
    return;
}

bool WorldObj::isInternalLodControl(){
    return internalLodControl;
}

void WorldObj::setInternalLodControl(bool val){
    internalLodControl = val;
}

// Use this function to init object if loaded before route data.
void WorldObj::loadInit(){

}

ErrorMessage* WorldObj::checkForErrors(){
    return NULL;
}

int WorldObj::updateTrackSectionInfo(QHash<unsigned int,unsigned int> shapes, QHash<unsigned int,unsigned int> sections){
    return 0;
}

void WorldObj::load(int x, int y) {
    this->x = x;
    this->y = y;
    this->loaded = false;
    this->selected = false;
}

void WorldObj::set(QString sh, long long int val) {
    if (sh == ("x")) {
        this->x = val;
        return;
    }
    if (sh == ("z")) {
        this->y = val;
        return;
    }
    if (sh == ("staticflags")) {
        staticFlags = val;
        return;
    }
}

void WorldObj::set(QString sh, float* val) {

}

void WorldObj::set(QString sh, QString val) {

}

void WorldObj::set(TS::TokenId sh, FileBuffer* data) {
    if (sh == TS::UiD) {
        data->skipLabel();
        UiD = data->getUint();
        return;
    }
    if (sh == TS::StaticFlags) {
        data->skipLabel();
        staticFlags = data->getUint();
        return;
    }
    if (sh == TS::Position) {
        data->skipLabel();
        position[0] = data->getFloat();
        position[1] = data->getFloat();
        position[2] = data->getFloat();
        jestPQ++;
        return;
    }
    if (sh == TS::QDirection) {
        data->skipLabel();
        qDirection[0] = data->getFloat();
        qDirection[1] = data->getFloat();
        qDirection[2] = data->getFloat();
        qDirection[3] = data->getFloat();
        if(fabs(qDirection[0]) + fabs(qDirection[1]) + fabs(qDirection[2]) + fabs(qDirection[3]) < 3)
            jestPQ++;
        return;
    }
    if (sh == TS::Matrix3x3) {
        data->skipLabel();
        matrix3x3 = new float[9];
        matrix3x3[0] = data->getFloat();
        matrix3x3[1] = data->getFloat();
        matrix3x3[2] = data->getFloat();
        matrix3x3[3] = data->getFloat();
        matrix3x3[4] = data->getFloat();
        matrix3x3[5] = data->getFloat();
        matrix3x3[6] = data->getFloat();
        matrix3x3[7] = data->getFloat();
        matrix3x3[8] = data->getFloat();
        Quat::fromMat3((float*)&qDirection, matrix3x3);
        Vec4::normalize((float*)&qDirection,(float*)&qDirection);
        //Vec4::normalize((float*)&qDirection,(float*)&qDirection);
        jestPQ++;
        return;
    }
    if (sh == TS::VDbId) {
        data->skipLabel();
        vDbId = data->getUint();
        return;
    }
    if (sh == TS::StaticDetailLevel) {
        data->skipLabel();
        staticDetailLevel = data->getUint();
        return;
    }
    if (sh == TS::CollideFlags) {
        data->skipLabel();
        collideFlags = data->getUint();
        return;
    }
    if (sh == TS::CollideFunction) {
        data->skipLabel();
        collideFunction = data->getUint();
        return;
    }
    if (sh == TS::MaxVisDistance) {
        data->skipLabel();
        // 4byte undefined data
        return;
    }
    qDebug() << "worldObj "<<this->type<<" unknown: " << sh;
    return;
}

void WorldObj::set(QString sh, FileBuffer* data) {
    if (sh == ("uid")) {
        UiD = ParserX::GetUInt(data);
        return;
    }
    if (sh == ("staticflags")) {
        staticFlags = ParserX::GetHex(data);
        return;
    }
    if (sh == ("position")) {
        position[0] = ParserX::GetNumber(data);
        position[1] = ParserX::GetNumber(data);
        position[2] = ParserX::GetNumber(data);
        jestPQ++;
        return;
    }
    if (sh == ("qdirection")) {
        qDirection[0] = ParserX::GetNumber(data);
        qDirection[1] = ParserX::GetNumber(data);
        qDirection[2] = ParserX::GetNumber(data);
        qDirection[3] = ParserX::GetNumber(data);
        if(fabs(qDirection[0]) + fabs(qDirection[1]) + fabs(qDirection[2]) + fabs(qDirection[3]) < 3)
            jestPQ++;
        return;
    }
    if (sh == ("matrix3x3")) {
        matrix3x3 = new float[9];
        matrix3x3[0] = ParserX::GetNumber(data);
        matrix3x3[1] = ParserX::GetNumber(data);
        matrix3x3[2] = ParserX::GetNumber(data);
        matrix3x3[3] = ParserX::GetNumber(data);
        matrix3x3[4] = ParserX::GetNumber(data);
        matrix3x3[5] = ParserX::GetNumber(data);
        matrix3x3[6] = ParserX::GetNumber(data);
        matrix3x3[7] = ParserX::GetNumber(data);
        matrix3x3[8] = ParserX::GetNumber(data);
        Quat::fromMat3((float*)&qDirection, matrix3x3);
        Vec4::normalize((float*)&qDirection,(float*)&qDirection);
        //Vec4::normalize((float*)&qDirection,(float*)&qDirection);
        jestPQ++;
        return;
    }
    if (sh == ("vdbid")) {
        //qDebug()<< ParserX::GetNumber(data);
        vDbId = ParserX::GetUInt(data);
        return;
    }
    if (sh == ("staticdetaillevel")) {
        staticDetailLevel = ParserX::GetNumber(data);
        return;
    }
    if (sh == ("tsrelightrange")) {
        tsreLightRange = std::max(0.0f, float(ParserX::GetNumber(data)));
        return;
    }
    if (sh == ("tsrelightschedule")) {
        const ShapeLights::Schedule schedule = ShapeLights::scheduleFrom(ParserX::GetString(data));
        tsreLightSchedule = quint8(schedule == ShapeLights::Schedule::Unknown ? ShapeLights::Schedule::Default : schedule);
        return;
    }
    if (sh == ("tsrerepaint")) {
        tsreRepaint = ParserX::GetString(data).trimmed();
        return;
    }
    if (sh == ("tsrecollision")) {
        const QString collision = ParserX::GetString(data).trimmed().toLower();
        static const QStringList collisions = {"default", "solid", "none", "box"};
        tsreCollision = quint8(std::max(0, int(collisions.indexOf(collision))));
        return;
    }
    if (sh == ("tsrewalk")) {
        const QString walk = ParserX::GetString(data).trimmed().toLower();
        static const QStringList walks = {"", "floor", "solid", "ground", "ignore"};
        tsreWalk = quint8(std::max(0, int(walks.indexOf(walk))));
        return;
    }
    if (sh == ("collideflags")) {
        collideFlags = ParserX::GetNumber(data);
        return;
    }
    if (sh == ("collidefunction")) {
        collideFunction = ParserX::GetNumber(data);
        return;
    }
    if (sh == ("shapetemplate")) {
        templateName = ParserX::GetStringInside(data);
        return;
    }
    qDebug() << "worldObj "<<this->type<<" unknown: " << sh;
    return;
}

void WorldObj::updateSim(float deltaTime){
    
}

void WorldObj::reload(){
    
}

void WorldObj::reloadProceduralProfile(){

}

QString WorldObj::getTemplate(){
    return templateName;
}

void WorldObj::setTemplate(QString name){
    templateName = name;
    setModified();
}
    
bool WorldObj::isSimilar(WorldObj* obj){
    return false;
}

float WorldObj::gatherDistance() const {
    // Drawn by its ready world cell in the cube and the other secondary
    // views (renderer task 55): the main view's 150 m behind the camera.
    // TSRE_CELL_GATHER_ALL_ROUND=1: all round still (to measure).
    static const bool cellsAllRound = qEnvironmentVariable("TSRE_CELL_GATHER_ALL_ROUND") == "1";
    return cellBaked && !cellsAllRound ? 150.0f : gatherDirectionDistance();
}

float WorldObj::gatherDirectionDistance() {
    // TSRE_GATHER_ALL_ROUND=0: 150 m whatever the cube does (to measure).
    static const bool allRound = qEnvironmentVariable("TSRE_GATHER_ALL_ROUND") != "0";

    return allRound && Game::environmentMapEnabled ? std::max(150.0f, Game::environmentMapObjectDistance)
                                                   : 150.0f;
}

void WorldObj::pushRenderItems(RenderQueue &queue, float lod, float posx, float posz, float* playerW, float* target, float fov, quint32 selectionId){
    if (!loaded) return;
    if (jestPQ < 2) return;

    ComplexShape* shapeToRender = shapePointer;
    if (shapeToRender == NULL) {
        if (shape < 0) return;
        if (Game::currentShapeLib == NULL) return;
        shapeToRender = Game::currentShapeLib->shape[shape];
    }
    if (shapeToRender == NULL) return;
    giveOutEmitters(queue, *shapeToRender);

    if (size > 0) {
        if (lod > size + gatherDistance()) {
            float v1[2];
            v1[0] = playerW[0] - target[0];
            v1[1] = playerW[2] - target[2];
            float v2[2];
            v2[0] = posx;
            v2[1] = posz;
            float iloczyn = v1[0] * v2[0] + v1[1] * v2[1];
            float d1 = sqrt(v1[0] * v1[0] + v1[1] * v1[1]);
            float d2 = sqrt(v2[0] * v2[0] + v2[1] * v2[1]);
            float zz = iloczyn / (d1 * d2);
            if (zz > 0) return;

            // The same field of view for every object: its cosine once (0.25 ms
            // a frame at Prudnik's freight station).
            static float cosineFov = -1.0f;
            static decltype(cos(fov)) cosine = cos(fov);
            if (fov != cosineFov) {
                cosineFov = fov;
                cosine = cos(fov);
            }
            float ccos = cosine + zz;
            float xxx = sqrt(2 * d2 * d2 * (1 - ccos));
            if ((ccos > 0) && (xxx > size) && (skipLevel == 1)) return;
        }
    } else if (shapeToRender->isLoaded()) {
        size = shapeToRender->getSize();
    }

    Mat4::multiply(queue.transform(), queue.transform(), matrix);
    queue.setLightReach(tsreLightRange);
    const ShapeLod::Drawing drawing = ShapeLod::apply(*shapeToRender, shapeState,
            {lod, position[1] - playerW[1], {-posx, playerW[1] - position[1], -posz}, matrix});
    queue.setLightsShown(drawing.lights);
    if (drawing)
        shapeToRender->pushRenderItem(queue, selectionId, shapeState);
    queue.setLightReach(0.0f);
    queue.setLightsShown(true);
    if (selected)
        pushRenderBox(queue);
}

void WorldObj::giveOutEmitters(RenderQueue &queue, const ComplexShape &shape) {
    if (shape.emitters().isEmpty())
        return;
    float model[16];
    Mat4::multiply(model, queue.transform(), matrix);
    // No smoke past its last level where it draws nothing (task shapes 16).
    const float *camera = GLUU::get()->cameraPosition;
    const float dx = model[12] - camera[0], dy = model[13] - camera[1], dz = model[14] - camera[2];
    if (!ShapeLod::drawing(shape, {std::sqrt(dx * dx + dz * dz), dy}))
        return;
    ShapeEmitters::giveOut(shape, shapeState, model, camera, this, UiD);
}

void WorldObj::deleteVBO(){
    
}

void WorldObj::removedFromTDB(){
    
}

void WorldObj::snapped(int side){
    
}

void WorldObj::loadSnapablePoints(){
    
}

void WorldObj::setMartix(){
    Mat4::fromRotationTranslation(this->matrix, qDirection, position);
    Mat4::rotate(this->matrix, this->matrix, M_PI, 0, -1, 0);
}

void WorldObj::flip(bool flipShape){
    
}

void WorldObj::translate(float px, float py, float pz){
    this->position[0]+=px;
    this->position[1]+=py;
    this->position[2]+=pz;
    this->placedAtPosition[0] = this->position[0];
    this->placedAtPosition[1] = this->position[1];
    this->placedAtPosition[2] = this->position[2];
    setModified();
    setMartix();
}

void WorldObj::randomTransform(Ref::RandomTransformation * transformation){
    if((transformation->reX - transformation->rbX) != 0){
        int range = abs(transformation->reX - transformation->rbX);
        float angle = (M_PI*(transformation->rbX + (std::rand()%range)))/180.0;
        Quat::rotateX(this->qDirection, this->qDirection, angle);
    }
    if((transformation->reY - transformation->rbY) != 0){
        int range = abs(transformation->reY - transformation->rbY);
        float angle = (M_PI*(transformation->rbY + (std::rand()%range)))/180.0;
        Quat::rotateY(this->qDirection, this->qDirection, angle);
    }
    if((transformation->reZ - transformation->rbZ) != 0){
        int range = abs(transformation->reZ - transformation->rbZ);
        float angle = (M_PI*(transformation->rbZ + (std::rand()%range)))/180.0;
        Quat::rotateZ(this->qDirection, this->qDirection, angle);
    }
    ///
    if((transformation->tbX - transformation->teX) != 0){
        int range = abs(transformation->teX - transformation->tbX);
        float translation = transformation->tbX + ((float)((std::rand()%1000))/1000)*range;
        this->position[0] += translation;
        this->placedAtPosition[0] = this->position[0];
    }
    if((transformation->tbY - transformation->teY) != 0){
        float range = abs(transformation->teY - transformation->tbY);
        float translation = transformation->tbY + ((float)((std::rand()%1000))/1000)*range;
        this->position[1] += translation;
        this->placedAtPosition[1] = this->position[1];
    }
    if((transformation->tbZ - transformation->teZ) != 0){
        float range = abs(transformation->teZ - transformation->tbZ);
        float translation = transformation->tbZ + ((float)((std::rand()%1000))/1000)*range;
        this->position[2] += translation;
        this->placedAtPosition[2] = this->position[2];
    }
    if(matrix3x3 != NULL) matrix3x3 = NULL;
    setModified();
    setMartix();
}

void WorldObj::rotate(float x, float y, float z){
    this->tRotation[0] += x;
    this->tRotation[1] += y;
    if(matrix3x3 != NULL) matrix3x3 = NULL;

    if(x!=0) Quat::rotateX(this->qDirection, this->qDirection, x);
    if(y!=0) Quat::rotateY(this->qDirection, this->qDirection, y);
    if(z!=0) Quat::rotateZ(this->qDirection, this->qDirection, z);
    setModified();
    setMartix();
}

void WorldObj::resize(float x, float y, float z){
    
}

void WorldObj::setPosition(int x, int z, float* p){
    this->position[0] = -2048*(this->x-x) + p[0];
    this->position[1] = p[1];
    this->position[2] = -2048*(this->y-z) + p[2];
    this->placedAtPosition[0] = this->position[0];
    this->placedAtPosition[1] = this->position[1];
    this->placedAtPosition[2] = this->position[2];
    setModified();
    deleteVBO();
}

void WorldObj::setPosition(float* p){
    this->position[0] = p[0];
    this->position[1] = p[1];
    this->position[2] = p[2];
    this->placedAtPosition[0] = this->position[0];
    this->placedAtPosition[1] = this->position[1];
    this->placedAtPosition[2] = this->position[2];
    setModified();
    deleteVBO();
}

void WorldObj::setNewQdirection(){
    this->qDirection[0] = 0;
    this->qDirection[1] = 0;
    this->qDirection[2] = 0;
    this->qDirection[3] = 1;
}

void WorldObj::setQdirection(float* q){
    this->qDirection[0] = q[0];
    this->qDirection[1] = q[1];
    this->qDirection[2] = q[2];
    this->qDirection[3] = q[3];
}

void WorldObj::initPQ(float* p, float* q){
    this->position[0] = p[0];
    this->position[1] = p[1];
    this->position[2] = -p[2];
    this->placedAtPosition[0] = this->position[0];
    this->placedAtPosition[1] = this->position[1];
    this->placedAtPosition[2] = this->position[2];
    this->firstPosition[0] = this->position[0];
    this->firstPosition[1] = this->position[1];
    this->firstPosition[2] = -this->position[2];
    this->qDirection[0] = q[0];
    this->qDirection[1] = q[1];
    this->qDirection[2] = -q[2];
    this->qDirection[3] = q[3];
    this->jestPQ = 2;
}

void WorldObj::save(QTextStream* out){
    
}

Ref::RefItem* WorldObj::getRefInfo(){
    Ref::RefItem* r = new Ref::RefItem();
    r->type = this->type;
    r->filename.push_back(this->fileName);
    r->staticFlags = this->staticFlags;
    return r;
}

bool WorldObj::getSimpleBorder(float* border){
    return false;
}

// Builds the selection box from the object bounds; false if it has none.
bool WorldObj::ensureBox(){
    if (!box.loaded) {
        QVector<float> punkty;
        if (!this->getBoxPoints(punkty)) return false;

        box.setMaterial(0.0, 0.0, 1.0);
        box.init((float*)&punkty[0], punkty.size(), RenderItem::V, GL_LINES);
        //box.setLineWidth(3);
    }
    return true;
}

void WorldObj::pushRenderBox(RenderQueue &queue){
    if (ObjectBorders::shown && ensureBox())
        box.pushRenderItem(queue);
}

bool WorldObj::getBoxPoints(QVector<float>& points){
    return false;
}

bool WorldObj::select(){
    this->selected = true;
    return true;
}

bool WorldObj::select(int value){
    return select();
}

bool WorldObj::unselect(){
    this->selected = false;
    return false;
}

bool WorldObj::isSelected(){
    return this->selected;
}

void WorldObj::initTrItems(float *tpos){
    
}

void WorldObj::deleteTrItems(){
    
}

QString WorldObj::getShapePath(){
    return "";
}

float *WorldObj::getPosition(){
    return (float*)position;
}

float *WorldObj::getQuatRotation(){
    return (float*)qDirection;
}

int WorldObj::getDefaultDetailLevel(){
    return 0;
}

int WorldObj::getCustomDetailLevel(){
    return staticDetailLevel;
}

int WorldObj::getCurrentDetailLevel(){
    if(staticDetailLevel >= Game::currentRoute->trk->tsreMaxStaticDetailLevel)
        return Game::currentRoute->trk->tsreMaxStaticDetailLevel;
    if(staticDetailLevel >= 0)
        return staticDetailLevel;
    else
        return getDefaultDetailLevel();
}

void WorldObj::setCustomDetailLevel(int val){
    if(val < 0) val = -1;
    if(val > Game::currentRoute->trk->tsreMaxStaticDetailLevel) val = Game::currentRoute->trk->tsreMaxStaticDetailLevel;
    staticDetailLevel = val;
    setModified();
}

bool WorldObj::customDetailLevelEnabled(){
    if(staticDetailLevel >= 0) return true;
    return false;
}

qint64 WorldObj::clock(){
    static const QElapsedTimer started = []{ QElapsedTimer t; t.start(); return t; }();
    return started.elapsed();
}

bool WorldObj::animates(){
    return isAnimated() || typeID == carspawner || typeID == levelcr || typeID == signal;
}

bool WorldObj::isAnimated(){
    if((staticFlags & 0x80000) == 0x80000)
        return true;
    return false;
}

bool WorldObj::isTerrainObj(){
    if((staticFlags & 0x40000) == 0x40000)
        return true;
    return false;
}

float WorldObj::getElevation(){
    float vect[3];
    vect[0] = 0; vect[1] = 0; vect [2] = 1000;
    Vec3::transformQuat(vect, vect, qDirection);
    return asin(-vect[1]/1000.0);
}

bool WorldObj::castsShadows(){
    return true;
}

WorldObj::ShadowType WorldObj::getShadowType(){
    if((staticFlags & 0xFF000) == 0x0)
        return WorldObj::ShadowNone;
    if((staticFlags & 0x2000) == 0x2000)
        return WorldObj::ShadowRound;
    if((staticFlags & 0x4000) == 0x4000)
        return WorldObj::ShadowRect;
    if((staticFlags & 0x8000) == 0x8000)
        return WorldObj::ShadowTreeline;
    if((staticFlags & 0x10000) == 0x10000)
        return WorldObj::ShadowDynamic;
    return WorldObj::ShadowNone;
}

void WorldObj::setAnimated(bool val){
    if(val == true)
        staticFlags = staticFlags | 0x80000;
    else
        staticFlags = staticFlags & (~0x80000);
    
    if(shapePointer != NULL && shapeState > 0)
        shapePointer->setAnimated(shapeState, isAnimated());
    
    setModified();
}

void WorldObj::setTerrainObj(bool val){
    if(val == true)
        staticFlags = staticFlags | 0x40000;
    else
        staticFlags = staticFlags & (~0x40000);
    setModified();
}

void WorldObj::setShadowType(WorldObj::ShadowType val){
    setModified();
    staticFlags = staticFlags & (~0x1E000);
    if(val == WorldObj::ShadowNone)
        return;
    else if(val == WorldObj::ShadowRound)
        staticFlags = staticFlags | 0x2000;
    else if(val == WorldObj::ShadowRect)
        staticFlags = staticFlags | 0x4000;
    else if(val == WorldObj::ShadowTreeline)
        staticFlags = staticFlags | 0x8000;
    else if(val == WorldObj::ShadowDynamic)
        staticFlags = staticFlags | 0x10000;
}

void WorldObj::setCollisionType(int val){
    setModified();
    if(val < 0){
        collideFlags = collideFlags | (2);
        return;
    }
    collideFlags = collideFlags & (~2);
    collideFunction = val;
    return;
}

void WorldObj::adjustPositionToTerrain(){
    position[1] = Game::terrainLib->getHeight(x, y, position[0], position[2]);
    setModified();
    setMartix();
}

void WorldObj::adjustRotationToTerrain(){
    float rot[2];
    Game::terrainLib->getRotation((float*)&rot, x, y, position[0], position[2]);
    this->tRotation[0] += rot[0];
    this->tRotation[1] += rot[1];
    if(matrix3x3 != NULL) matrix3x3 = NULL;
    float *q = Quat::create();
    
    float vect[3];
    vect[0] = 0; vect[1] = 0; vect [2] = 1;
    Vec3::transformQuat(vect, vect, qDirection);
    if(vect[2] < 0)
        vect[0] = -vect[0];
    if(rot[0]!=0) Quat::rotateX(q, q, -rot[0]);
    if(rot[1]!=0) Quat::rotateZ(q, q, rot[1]);
    Quat::rotateY(q, q, asin((vect[0])));
    if(vect[2] < 0)
        Quat::rotateY(q, q, M_PI);
    this->qDirection[0] = q[0];
    this->qDirection[1] = q[1];
    this->qDirection[2] = q[2];
    this->qDirection[3] = q[3];
    setModified();
    setMartix();
}

int WorldObj::getCollisionType(){
    return 0;
}

int WorldObj::getCollisionFlags(){
    return collideFlags;
}

void WorldObj::insertSnapablePoints(QVector<float>& points){
    return;
}

QString WorldObj::getName(){
    return this->type;
}
