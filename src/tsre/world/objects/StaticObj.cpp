/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors. 
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later. 
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/world/objects/StaticObj.h>
#include <tsre/shape/ComplexShape.h>
#include <tsre/shape/ShapeLib.h>
#include <tsre/shape/ShapeLod.h>
#include <tsre/math3d/GLMatrix.h>
#include <math.h>
#include <tsre/fileFunctions/ParserX.h>
#include <tsre/fileFunctions/TS.h>
#include <tsre/ogl/TrackItemObj.h>
#include <QDebug>
#include <tsre/Game.h>
#include <QMenu>
#include <tsre/ErrorMessagesLib.h>
#include <tsre/ErrorMessage.h>
#include <tsre/renderer/Renderer.h>
#include <tsre/ui/UiRouteDisplays.h>
#include <tsre/environment/WorldClock.h>

StaticObj::StaticObj() {
    this->shape = -1;
    this->loaded = false;
    this->modified = false;
}

bool StaticObj::allowNew(){
    return true;
}

StaticObj::StaticObj(const StaticObj& o) : WorldObj(o) {
    snapablePoints.append(o.snapablePoints);
    
}

WorldObj* StaticObj::clone(){
    return new StaticObj(*this);
}

StaticObj::~StaticObj() {
}

void StaticObj::loadingFixes(){
    if(WorldObj::positiveQuaternionSerialization()){
        if(qDirection[3] < 0){
            Quat::makePositive(qDirection);
            ErrorMessage *e = new ErrorMessage(
                    ErrorMessage::Type_Info, 
                    ErrorMessage::Source_Editor, 
                    QString("Fixed negative quaternion in tile ") + QString::number(x) + " " + QString::number(y) + " : " + QString::number(typeID) );
            ErrorMessagesLib::PushErrorMessage(e);
            setModified();
        }            
    }
}

ErrorMessage* StaticObj::checkForErrors(){
    
    if(abs(position[0]) > 2047 || abs(position[2]) > 2047){
        ErrorMessage *e = new ErrorMessage(
                ErrorMessage::Type_Warning, 
                ErrorMessage::Source_World, 
                QString("Object seems to be located too far from it's Tile. ") + QString::number(x) + " " + QString::number(y) + " : " + QString::number(UiD),
                            "This location may cause unwanted behavior. \n"
                            "Jump to it's location or select it and check if it should be moved or removed. "
                            );
        e->setObject((GameObj*)this);
        e->setLocationXYZ(x, -y, position[0], position[1], -position[2]);
        ErrorMessagesLib::PushErrorMessage(e);
        return e;
    }
    
    return NULL;
}

void StaticObj::load(int x, int y) {
    this->shape = Game::currentShapeLib->addShape(resPath +"/"+ fileName);
    this->shapePointer = Game::currentShapeLib->shape[this->shape];
    this->shapeState = shapePointer->newState();
    shapePointer->setAnimated(shapeState, isAnimated());
    this->repaintApplied = false;
    this->clockLooked = false;
    this->clockHands.clear();
    this->x = x;
    this->y = y;
    this->position[2] = -this->position[2];
    this->qDirection[2] = -this->qDirection[2];
    this->loaded = true;
    this->size = -1;
    this->skipLevel = 1;
    this->box.loaded = false;
            
    setMartix();
}

void StaticObj::set(QString sh, QString val){
    if (sh == ("filename")) {
        fileName = val;
        return;
    }
    if (sh == ("ref_filename")) {
        fileName = val;
        return;
    }
    WorldObj::set(sh, val);
    return;
}

void StaticObj::set(TS::TokenId sh, FileBuffer* data) {
    if (sh == TS::FileName) {
        data->skipLabel();
        int slen = data->getShort()*2;
        fileName = *data->getString(data->off, data->off + slen);
        data->off += slen;
        return;
    }
    if (sh == TS::NoDirLight) {
        //data->skipLabel();
        return;
    }
    WorldObj::set(sh, data);
    return;
}

void StaticObj::set(QString sh, FileBuffer* data) {
    if (sh == ("filename")) {
        fileName = ParserX::GetString(data);
        return;
    }
    WorldObj::set(sh, data);
    return;
}

void StaticObj::updateSim(float deltaTime){
    if (!loaded) return;
    if (shape < 0) return;
    if (jestPQ < 2) return;
    if (shapePointer == NULL) return;
    // A clock's hands follow the time where it is drawn; nothing loops.
    if (isClock()) return;
    shapePointer->updateSim(deltaTime, shapeState);
}

// Open Rails' analog clocks (task shapes 22): a Static or CollideObject
// whose shape has clock hands shows the time of day with them (showTime).
// Its other parts stay at rest whatever its Animate flag says. False when
// it is no clock (or its shape is not loaded yet).
bool StaticObj::isClock(){
    if (!shapePointer->isLoaded()) {
        // Loading (again): looked at once it has.
        clockLooked = false;
        clockHands.clear();
        return false;
    }
    if (!clockLooked) {
        clockLooked = true;
        clockHands.clear();
        if (typeID == sstatic || typeID == collideobject)
            clockHands = ShapeClock::hands(*shapePointer);
        clockFlag = !isAnimated();
    }
    if (clockHands.empty())
        return false;
    // Its loop stopped, again after the Animate flag was set.
    if (clockFlag != isAnimated()) {
        clockFlag = isAnimated();
        shapePointer->setAnimated(shapeState, false);
    }
    return true;
}

// The hands at the time of day: the simulation's while one exists, else
// the world's clock (stopped or not); set where it is drawn, so a paused
// world (the editor, captures) shows the time too. Unchanged frames cost
// nothing (Pose::setFrame).
void StaticObj::showTime(){
    const double seconds = WorldClock::instance()->hours() * 3600.0;
    for (const ShapeClock::HandPart &hand : clockHands) {
        const float frame = ShapeClock::frame(*shapePointer, hand.part, hand.hand, seconds);
        if (frame >= 0.0f)
            shapePointer->setPartFrame(shapeState, hand.part, frame);
    }
}

bool StaticObj::castsShadows(){
    return !Game::mstsShadows || getShadowType() == WorldObj::ShadowDynamic;
}

void StaticObj::pushRenderItems(RenderQueue &queue, float lod, float posx, float posz, float* playerW, float* target, float fov, quint32 selectionId){
    if (!loaded) return;
    if (shape < 0) return;
    if (jestPQ < 2) return;
    if (shapePointer != NULL)
        giveOutEmitters(queue, *shapePointer);
    
    if (size > 0) {
        if (lod > size + gatherDirectionDistance()) {
            float v1[2];
            v1[0] = playerW[0] - (target[0]);
            v1[1] = playerW[2] - (target[2]);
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
            //if((ccos > 0) && (xxx > 200+50)) return;
            if ((ccos > 0) && (xxx > size) && (skipLevel == 1)) return;
        }
    } else {
        ComplexShape* shapeAsset = Game::currentShapeLib->shape[shape];
        if (shapeAsset != NULL && shapeAsset->isLoaded()) {
            size = shapeAsset->getSize();
            loadSnapablePoints();
        }
    }

    if(Game::viewSnapable)
        if(snapablePoints.size() == 6)
            pushRenderSnapableEndpoints(queue);
    
    Mat4::multiply(queue.transform(), queue.transform(), matrix);
    
    if(Game::showWorldObjPivotPoints){
        if(pointer3d == NULL){
            pointer3d = new TrackItemObj(1);
            pointer3d->setMaterial(0.9,0.9,0.7);
        }
        pointer3d->pushRenderItem(queue, selectionId);
    }
    
    /*if(selectionId != 0){
        gluu->setSelectionId(selectionId);
    } else {
        gluu->enableTextures();
    }*/
    
    if(shapePointer != NULL){
        queue.setLightReach(tsreLightRange);
        // Its lights on at night, or always (task renderer 46).
        queue.setLightsOn(ShapeLights::lit(ShapeLights::Schedule(tsreLightSchedule), *shapePointer));
        // Its repaint (task shapes 18), again once it changed.
        if (!repaintApplied || appliedRepaint != tsreRepaint) {
            shapePointer->setRepaint(shapeState, tsreRepaint);
            appliedRepaint = tsreRepaint;
            repaintApplied = true;
        }
        // Its clock's hands at the time now (task shapes 22).
        if (isClock())
            showTime();
        const ShapeLod::Drawing drawing = ShapeLod::apply(*shapePointer, shapeState,
                {lod, position[1] - playerW[1], {-posx, playerW[1] - position[1], -posz}, matrix});
        queue.setLightsShown(drawing.lights);
        if (drawing) {
            // The state's textures as its displays' are now (task scripting 02).
            Ui::RouteDisplays::instance().overrideTextures(displays, *shapePointer, shapeState);
            shapePointer->pushRenderItem(queue, selectionId, shapeState);
            Ui::RouteDisplays::instance().push(displays, queue, *shapePointer, shapeState, x, y, matrix, selectionId,
                                               lod, int(UiD));
        }
        queue.setLightReach(0.0f);
        queue.setLightsShown(true);
        queue.setLightsOn(true);
    }

    if(selected){
        pushRenderBox(queue);
    }
}

// Its lights and their discs alone, its shape drawn by its world cell in the
// main view (renderer task 55): as pushRenderItems gives them out.
void StaticObj::pushCellLights(RenderQueue &queue, float lod, float posx, float posz, float* playerW){
    if (!loaded || shape < 0 || jestPQ < 2 || shapePointer == NULL || shapePointer->lights().isEmpty())
        return;
    Mat4::multiply(queue.transform(), queue.transform(), matrix);
    queue.setLightReach(tsreLightRange);
    queue.setLightsOn(ShapeLights::lit(ShapeLights::Schedule(tsreLightSchedule), *shapePointer));
    const ShapeLod::Drawing drawing = ShapeLod::apply(*shapePointer, shapeState,
            {lod, position[1] - playerW[1], {-posx, playerW[1] - position[1], -posz}, matrix});
    queue.setLightsShown(drawing.lights);
    if (drawing)
        shapePointer->pushLightsAndDiscs(queue, shapeState);
    queue.setLightReach(0.0f);
    queue.setLightsShown(true);
    queue.setLightsOn(true);
}

void StaticObj::snapped(int side){
    if(side > -1){
        QVector<float> points;
        loadSnapablePoints();
        insertSnapablePoints(points);
        if(points.size() > 11){
            if(side%2 == 0)
                Vec3::sub(position, position, (float*)&points[11]);
            else
                Vec3::sub(position, position, (float*)&points[0]);
            setMartix();
        }
    }
}

bool StaticObj::hasLinePoints(){

    return true;
}

void StaticObj::getLinePoints(float *&punkty){
    float *beg = punkty;
    if(shapePointer != NULL)
        shapePointer->getFloorBorderLinePoints(punkty);
    int len = punkty - beg;
    for(int i = 0; i < len; i+=3){
        beg[i+0] = -beg[i+0];
        beg[i+2] = beg[i+2];
        Vec3::transformMat4(&beg[i], &beg[i], matrix);
        qDebug() << beg[i] << beg[i+1] << beg[i+2];
    }
    return;
}

void StaticObj::loadSnapablePoints() {
    if(snapable == true)
        return;
    if(shapePointer == NULL)
        return;

    snapable = shapePointer->isSnapable();
    if(snapable)
        shapePointer->addSnapablePoints(this->snapablePoints);
}

void StaticObj::initSnapableEndPoint() {
    if (snapableEndPoint == NULL) {
        snapableEndPoint = new OglObj();
        float *punkty = new float[3 * 2];
        int ptr = 0;
        punkty[ptr++] = 0;
        punkty[ptr++] = 0;
        punkty[ptr++] = 0;
        punkty[ptr++] = 0;
        punkty[ptr++] = 30;
        punkty[ptr++] = 0;
        snapableEndPoint->setMaterial(0.0, 1.0, 0.0);
        snapableEndPoint->init(punkty, ptr, RenderItem::V, GL_LINES);
        delete[] punkty;
    }
}

// Submits the snapable endpoint markers in tile space.
void StaticObj::pushRenderSnapableEndpoints(RenderQueue &queue) {
    initSnapableEndPoint();
    float *mv = queue.transform();
    float vec[3];
    for(int i = 0; i < 6; i+=3){
        Vec3::transformQuat(vec, (float*)&snapablePoints[i], qDirection);
        Vec3::add(vec, vec, position);
        queue.pushTransform();
        Mat4::translate(mv, mv, vec);
        snapableEndPoint->pushRenderItem(queue);
        queue.popTransform();
    }
}

void StaticObj::insertSnapablePoints(QVector<float>& points){
    if(snapablePoints.size() == 6){
        float vec[3];
        for(int i = 0; i < 6; i+=3){
            Vec3::transformQuat(vec, (float*)&snapablePoints[i], qDirection);
            points.push_back(vec[0]);
            points.push_back(vec[1]);
            points.push_back(vec[2]);
            Vec3::add(vec, vec, position);
            points.push_back(vec[0]);
            points.push_back(vec[1]);
            points.push_back(vec[2]);
            
            points.push_back(qDirection[0]);
            points.push_back(qDirection[1]);
            points.push_back(qDirection[2]);
            points.push_back(qDirection[3]);
            points.push_back(UiD);
        }
    }
    return;
}

bool StaticObj::getSimpleBorder(float* border){
    if (shapePointer == 0) return false;
    if (!shapePointer->isLoaded())
        return false;
    const float* bound = shapePointer->getBound();
    border[0] = bound[0];
    border[1] = bound[1];
    border[2] = bound[2];
    border[3] = bound[3];
    border[4] = bound[4];
    border[5] = bound[5];
    return true;
}

bool StaticObj::getBoxPoints(QVector<float>& points){
    if (shapePointer == 0) return false;
    if (!shapePointer->isLoaded())
        return false;
    return shapePointer->getBoxPoints(points);
}

QString StaticObj::getShapePath(){
    if (!loaded) return "";
    if (shapePointer == 0) return "";
    return shapePointer->getShapePreviewPath();
}

int StaticObj::getDefaultDetailLevel(){
    if (!loaded) return 0;
    if (shapePointer == 0) return 0;
    int esdDLevel = shapePointer->getEsdDetailLevel();
    if(esdDLevel >= 0) return esdDLevel;
    return 0;
}

int StaticObj::getCollisionType(){
    if(this->type == "collideobject"){
        bool enabled = ((this->collideFlags & 2) >> 1) == 0;
        if(enabled){
            if(this->collideFunction == 1 )
                return 2;
            else 
                return 1;
        } else {
            return 0;
        }
    } else {
        return 0;
    }
}

void StaticObj::setCollisionType(int val){
    setModified();
    if(val < 0){
        if(this->type == "collideobject")
            collideFlags = collideFlags | (2);
        return;
    }
    if(this->type != "collideobject"){
        type = "collideobject";
        typeID = WorldObj::collideobject;
        collideFlags = 32;
    }
    collideFlags = collideFlags & (~2);
    collideFunction = val;
    return;
}

void StaticObj::removeCollisions(){
    if(type != "static"){
        type = "static";
        typeID = WorldObj::sstatic;
        collideFlags = 0;
        collideFunction = 0;
        setModified();
    }
}

void StaticObj::reload(){
    if(shapePointer != NULL)
        shapePointer->reload();
    clockLooked = false;
    clockHands.clear();
}

void StaticObj::save(QTextStream* out){
    if (!loaded) return;
    if (jestPQ < 2) return;
    if(WorldObj::positiveQuaternionSerialization())
        Quat::makePositive(this->qDirection);
    
if(type == "static")
*(out) << "	Static (\n";
if(type == "gantry")
*(out) << "	Gantry (\n";
if(type == "collideobject")
*(out) << "	CollideObject (\n";

*(out) << "		UiD ( "<<this->UiD<<" )\n";
if(type == "collideobject"){
*(out) << "		CollideFlags ( "<<this->collideFlags<<" )\n";
if(this->collideFunction > 0 )
*(out) << "		CollideFunction ( "<<this->collideFunction<<" )\n";
}
*(out) << "		FileName ( "<<ParserX::AddComIfReq(this->fileName)<<" )\n";
if(this->staticFlags != 0)
*(out) << "		StaticFlags ( "<<ParserX::MakeFlagsString(this->staticFlags)<<" )\n";
*(out) << "		Position ( "<<this->position[0]<<" "<<this->position[1]<<" "<<-this->position[2]<<" )\n";
*(out) << "		QDirection ( "<<this->qDirection[0]<<" "<<this->qDirection[1]<<" "<<-this->qDirection[2]<<" "<<this->qDirection[3]<<" )\n";
*(out) << "		VDbId ( "<<this->vDbId<<" )\n";
if(this->staticDetailLevel > -1)
*(out) << "		StaticDetailLevel ( "<<this->staticDetailLevel<<" )\n";
if(this->tsreLightRange > 0.0f)
*(out) << "		TSRELightRange ( "<<this->tsreLightRange<<" )\n";
if(this->tsreLightSchedule != 0)
*(out) << "		TSRELightSchedule ( "<<ShapeLights::scheduleName(ShapeLights::Schedule(this->tsreLightSchedule))<<" )\n";
if(!this->tsreRepaint.isEmpty())
*(out) << "		TSRERepaint ( \""<<this->tsreRepaint<<"\" )\n";
if(this->tsreWalk > 0 && this->tsreWalk < 5){
static const char *const walks[] = {"", "Floor", "Solid", "Ground", "Ignore"};
*(out) << "		TSREWalk ( "<<walks[this->tsreWalk]<<" )\n";
}
if(this->tsreCollision > 0 && this->tsreCollision < 4){
static const char *const collisions[] = {"Default", "Solid", "None", "Box"};
*(out) << "		TSRECollision ( "<<collisions[this->tsreCollision]<<" )\n";
}
*(out) << "	)\n";
}

bool StaticObj::isSimilar(WorldObj* obj){
    if(obj->typeID != this->typeID)
        return false;
    if(obj->fileName == this->fileName)
        return true;
    return false;
}

void StaticObj::pushContextMenuActions(QMenu *menu){
    /*if(contextMenuActions["Rot"] == NULL){
        contextMenuActions["Rot"] = new QAction(tr("&Rot")); 
        QObject::connect(contextMenuActions["Rot"], SIGNAL(triggered()), this, SLOT(menuRot()));
    }
    menu->addAction(contextMenuActions["Rot"]);*/

}

void StaticObj::menuRot(){
    qDebug() << "aaa";
}
