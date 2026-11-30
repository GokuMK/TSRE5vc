/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors. 
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later. 
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include "CameraFree.h"
#include <math.h>
#include <algorithm>
#include <cmath>
#include <tsre/math3d/GLMatrix.h>
#include <tsre/ogl/GLUU.h>
#include <tsre/Game.h>
#include <tsre/geo/GeoCoordinates.h>
#include <tsre/world/TerrainLib.h>
#include <tsre/GameObj.h>

CameraFree::CameraFree(float* pt) {
    pozT = pt;
    
    up[0] = 0;
    up[1] = 1;
    up[2] = 0;
    playerRot[0] = 0.0;
    playerRot[1] = 0.0;
    playerPos[0] = 0;
    playerPos[1] = 10;
    playerPos[2] = 0;
    
    relativeRot[0] = 0;
    relativeRot[1] = 0;
    relativeRot[2] = 0;
    relativePos[0] = 0;
    relativePos[1] = 0;
    relativePos[2] = 0;
    
    moveF = moveR = moveB = moveL = false;
    fov = Game::cameraFov;
}

CameraFree::CameraFree(const CameraFree& orig) {
}

CameraFree::~CameraFree() {
}

PreciseTileCoordinate* CameraFree::getCurrentPos(){
    if(this->currentPos == NULL)
        this->currentPos = new PreciseTileCoordinate();
    this->currentPos->TileX = this->pozT[0];
    this->currentPos->TileZ = -this->pozT[1];
    float* p = this->getPos();
    this->currentPos->setWxyz(p[0], p[1], p[2]);
    return this->currentPos;
}

/*
Vector2i Camera::getTilePos() {
    return Vector2i(aktwx, aktwz);
}

void Camera::setTilePos(Vector2i s) {
    aktwx = s.x;
    aktwz = s.z;
}

void Camera::setPlayerPos(float x, float y, float z) {
    playerPos[0] = x;
    playerPos[1] = y;
    playerPos[2] = z;

}

void Camera::setPlayerRot(float x, float y) {
    playerRot[0] = x;
    playerRot[1] = y;
}*/

float* CameraFree::getMatrix() {
    // getTarget reads the place getPos leaves in pos: called in turn, not as
    // arguments in an unspecified order (task renderer 38: the view at another
    // place looked from the last one).
    float *eye = getPos();
    float *at = getTarget();
    Mat4::lookAt(lookAt, eye, at, getUp());
    return lookAt;
};

/*
Vector3f Camera::getEye() {
    //return new Vector3f(obx + trasa.ruch1.pozW.x, oby + trasa.ruch1.pozW.y , obz - trasa.ruch1.pozW.z);
    //return relativePos.add(playerPos);
    return getPos();
}
 */
float* CameraFree::getTarget() {
    // + trasa.ruch1.pozW.x
    //return new Vector3f(obx+ trasa.ruch1.pozW.x + (float) Math.sin(kato) * 35 , oby + trasa.ruch1.pozW.y + (float) Math.sin(katov) * 20 , obz - trasa.ruch1.pozW.z + (float) Math.cos(kato) * 35 );
    //return new Vector3f(playerPos.x + relativePos.x + (float) Math.sin(playerRot.x + relativeRot.x) * 1 , playerPos.y + relativePos.y + (float) Math.sin(playerRot.y  + relativeRot.y) * 1 , playerPos.z + relativePos.z + (float) Math.cos(playerRot.x + relativeRot.x) * 1 );
    //return new float[3]{getPos().x + (float) sin(playerRot[0] + relativeRot[0]) * 1, playerPos.y + relativePos.y + (float) sin(playerRot.y + relativeRot.y) * 1, getPos().z + (float) cos(playerRot.x + relativeRot.x) * 1};
    target[0] = pos[0] + (float) sin(playerRot[0] + relativeRot[0]) * cos(playerRot[1] + relativeRot[1]); 
    target[1] = pos[1] + (float) sin(playerRot[1] + relativeRot[1]) * 1; 
    target[2] = pos[2] + (float) cos(playerRot[0] + relativeRot[0]) * cos(playerRot[1] + relativeRot[1]);
    return target;
    //return new float[3]{playerPos[0], playerPos[1],playerPos[2]+1};
}

float* CameraFree::getUp() {
    // + trasa.ruch1.pozW.x
    //return new Vector3f(obx+ trasa.ruch1.pozW.x + (float) Math.sin(kato) * 35 , oby + trasa.ruch1.pozW.y + (float) Math.sin(katov) * 20 , obz - trasa.ruch1.pozW.z + (float) Math.cos(kato) * 35 );
    //return new Vector3f(playerPos.x + relativePos.x + (float) Math.sin(playerRot.x + relativeRot.x) * 1 , playerPos.y + relativePos.y + (float) Math.sin(playerRot.y  + relativeRot.y) * 1 , playerPos.z + relativePos.z + (float) Math.cos(playerRot.x + relativeRot.x) * 1 );
    //return new float[3]{getPos().x + (float) sin(playerRot[0] + relativeRot[0]) * 1, playerPos.y + relativePos.y + (float) sin(playerRot.y + relativeRot.y) * 1, getPos().z + (float) cos(playerRot.x + relativeRot.x) * 1};
    //up[0] = (float) (float) sin(playerRot[0] + relativeRot[0]) * sin(relativeRot[2]); 
    //up[1] = 1.0;//(float) cos(relativeRot[2]); 
    //up[2] = (float) (float) cos(playerRot[0] + relativeRot[0]) * sin(relativeRot[2]); 
    Vec3::set(up, 0, 1, 0);
    float q[4];
    Quat::fill(q);
    Quat::rotateY(q, q, relativeRot[0]);
    Quat::rotateZ(q, q, relativeRot[2]);
    Vec3::transformQuat(up, up, q);
    return up;
}
/*
Vector3f Camera::getTarget0() {
    return Vector3f((float) sin(playerRot.x + relativeRot.x) * 35, (float) sin(playerRot.y + relativeRot.y) * 20, (float) cos(playerRot.x + relativeRot.x) * 35);
}

void Camera::setRelativePos(Vector3f p) {
    relativePos = p;
}

void Camera::setRelativeRot(Vector2f p) {
    relativeRot = p;
}

void Camera::scalPosRot() {
    //playerPos = playerPos.add(relativePos);
    playerPos = getPos();
    playerRot = playerRot.add(relativeRot);
    relativePos = Vector3f();
    relativeRot = Vector2f();
}
*/

void CameraFree::setPos(float* pos){
    playerPos[0] = pos[0];
    playerPos[1] = pos[1];
    playerPos[2] = pos[2];
}

void CameraFree::setPos(float x, float y, float z){
    playerPos[0] = x;
    playerPos[1] = y;
    playerPos[2] = z;
}

void CameraFree::setPozT(int x, int y){
    pozT[0] = x;
    pozT[1] = y;
}

float* CameraFree::getPos() {
    pos[0] = relativePos[0] + (playerPos[0] * (float) cos(-relativeRot[0]) - playerPos[2] * (float) sin(-relativeRot[0]));
    pos[1] = relativePos[1] + playerPos[1];
    pos[2] = relativePos[2] + (playerPos[0] * (float) sin(-relativeRot[0]) + playerPos[2] * (float) cos(-relativeRot[0]));
    return pos;
}

void CameraFree::releaseObject() {
    if (cameraObject == NULL)
        return;
    const float *at = getPos();
    const float place[3] = {at[0], at[1], at[2]};
    playerRot[0] = getRotX();
    playerRot[1] = getRotY();
    cameraObject->cameraAttached(false);
    cameraObject = NULL;
    mounted = false;
    for (int i = 0; i < 3; i++) {
        relativePos[i] = 0;
        relativeRot[i] = 0;
    }
    playerPos[0] = place[0];
    playerPos[1] = place[1];
    playerPos[2] = place[2];
    check_coords();
}

float CameraFree::getRotX() {
    return playerRot[0] + relativeRot[0];
}
float CameraFree::getRotY() {
    return playerRot[1] + relativeRot[1];
}
/*
Vector3f Camera::getUp() {
    return Vector3f(0, 1, 0);
}*/

void CameraFree::update(float fps) {
    if(cameraObject != NULL){
        // As it is, where the object gives no place (not on the track).
        float cpos[8] = {pozT[0], pozT[1], relativePos[0], relativePos[1], relativePos[2],
                         relativeRot[0], relativeRot[1], relativeRot[2]};
        cameraObject->getCameraPosition((float*)cpos);
        pozT[0] = cpos[0];
        pozT[1] = cpos[1];
        relativePos[0] = cpos[2];
        relativePos[1] = cpos[3];
        relativePos[2] = cpos[4];
        relativeRot[0] = cpos[5];
        relativeRot[1] = cpos[6];
        relativeRot[2] = cpos[7];
        // Its place for the camera: another one (another cab) starts the
        // camera there.
        CameraMount now;
        if (!cameraObject->getCameraMount(now)) {
            mounted = false;
        } else if (!mounted || now.id != mount.id) {
            mount = now;
            mounted = true;
            std::copy(mount.position, mount.position + 3, playerPos);
            playerRot[0] = mount.look[0];
            playerRot[1] = mount.look[1];
        }
    }
    
        // Looking at a display: held where the look puts it.
        if (focusHeld)
            return;
        if(moveF){
            if (jestcontrol == 1) {
                moveUp();
            } else {
                moveForward(fps);
            }
        }
        if(moveB){
            if (jestcontrol == 1) {
                moveDown();
            } else {
                moveBackward(fps);
            }
        }
        if(moveR)
            moveRight(fps);
        if(moveL)
            moveLeft(fps);
        keepInMount();
        
        //this.patrzX((this.moveX)/(this.sensitivity));
        //this.patrzY((this.moveY)/(this.sensitivity));
        //this.moveX = 0;
        //this.moveY = 0;
    }

// Riding an object with a place for the camera: within it, turning no
// farther than it allows.
void CameraFree::keepInMount() {
    if (cameraObject == NULL || !mounted)
        return;
    for (int i = 0; i < 3; ++i)
        playerPos[i] = std::clamp(playerPos[i], mount.position[i] + mount.moveCentre[i] - mount.moveBox[i],
                                  mount.position[i] + mount.moveCentre[i] + mount.moveBox[i]);
    if (mount.turnLimit[0] > 0.0f) {
        const float off = std::remainder(playerRot[0] - mount.look[0], float(2.0 * M_PI));
        playerRot[0] = mount.look[0] + std::clamp(off, -mount.turnLimit[0], mount.turnLimit[0]);
    }
    if (mount.turnLimit[1] > 0.0f)
        playerRot[1] = std::clamp(playerRot[1], mount.look[1] - mount.turnLimit[1], mount.look[1] + mount.turnLimit[1]);
}

void CameraFree::ownPose(float position[3], float look[2]) const {
    std::copy(playerPos, playerPos + 3, position);
    look[0] = playerRot[0];
    look[1] = playerRot[1];
}

void CameraFree::setOwnPose(const float position[3], const float look[2]) {
    std::copy(position, position + 3, playerPos);
    playerRot[0] = look[0];
    playerRot[1] = look[1];
}

// getPos's and getTarget's the other way: the place less what it rides,
// turned back by its yaw; the look less its yaw and pitch.
void CameraFree::ownOf(const float *place, const float *forward, float position[3], float look[2]) const {
    const float d[3] = {place[0] - relativePos[0], place[1] - relativePos[1], place[2] - relativePos[2]};
    const float c = std::cos(-relativeRot[0]), s = std::sin(-relativeRot[0]);
    position[0] = c * d[0] + s * d[2];
    position[1] = d[1];
    position[2] = -s * d[0] + c * d[2];
    look[0] = std::atan2(forward[0], forward[2]) - relativeRot[0];
    // Its pitch within the camera's own limit (patrzY's: straight down or
    // up has no view).
    look[1] = std::clamp(std::asin(std::clamp(forward[1], -1.0f, 1.0f)) - relativeRot[1], -1.57f, 1.57f);
}

void CameraFree::stepBy(const float move[3]) {
    for (int i = 0; i < 3; ++i)
        playerPos[i] += move[i];
    keepInMount();
    check_coords();
}

// A move key's step: the object's while riding one with a place for the
// camera.
float CameraFree::step(float own) const {
    return cameraObject != NULL && mounted ? mount.moveStep : own;
}

void CameraFree::moveForward(float fps) {
    playerPos[2] = playerPos[2] + (30.0 / fps) * step(przesz) * cos(playerRot[0]) * cos(playerRot[1]);
    playerPos[0] = playerPos[0] + (30.0 / fps) * step(przesz) * sin(playerRot[0]) * cos(playerRot[1]);
    if(!lockYaxis)
        playerPos[1] = playerPos[1] + (30.0 / fps) * step(przesz) * sin(playerRot[1]);

    //playerPos[2] = playerPos[2] + przesz * (float) cos(playerRot[0]);
    // playerPos[0] = playerPos[0] + przesz * (float) sin(playerRot[0]);
    check_coords();
}

void CameraFree::moveBackward(float fps) {
    playerPos[2] = playerPos[2] - (30.0 / fps) * step(przesz) * cos(playerRot[0]) * cos(playerRot[1]);
    playerPos[0] = playerPos[0] - (30.0 / fps) * step(przesz) * sin(playerRot[0]) * cos(playerRot[1]);
    if(!lockYaxis)
        playerPos[1] = playerPos[1] - (30.0 / fps) * step(przesz) * sin(playerRot[1]);
    //playerPos[2] = playerPos[2] - przesz * (float) cos(playerRot[0]);
    //playerPos[0] = playerPos[0] - przesz * (float) sin(playerRot[0]);
    check_coords();
}

void CameraFree::moveLeft(float fps) {
    playerPos[0] = playerPos[0] + (30.0 / fps) * step(przesx) * (float) cos(playerRot[0]);
    playerPos[2] = playerPos[2] - (30.0 / fps) * step(przesx) * (float) sin(playerRot[0]);
    check_coords();
}

void CameraFree::moveRight(float fps) {
    playerPos[0] = playerPos[0] - (30.0 / fps) * step(przesx) * (float) cos(playerRot[0]);
    playerPos[2] = playerPos[2] + (30.0 / fps) * step(przesx) * (float) sin(playerRot[0]);
    check_coords();
}

void CameraFree::moveUp() {
    playerPos[1] += step(przesy);
}

void CameraFree::moveDown() {
    playerPos[1] -= step(przesy);
}

void CameraFree::patrzX(float f) {
    if (focusHeld)
        return;
    playerRot[0] = (float) (playerRot[0] + f);
}

void CameraFree::patrzY(float f) {
    if (focusHeld)
        return;
    playerRot[1] = (float) (playerRot[1] + f);
    if (playerRot[1] > 1.57) {
        playerRot[1] = (float) 1.57;
    }
    if (playerRot[1] < -1.57) {
        playerRot[1] = (float) - 1.57;
    }
}

void CameraFree::check_coords() {
    if(cameraObject != NULL)
        return;
    if (playerPos[0] > 1024) {
        playerPos[0] -= 2048;
        pozT[0]++;
    }
    if (playerPos[0]<-1024) {
        playerPos[0] += 2048;
        pozT[0]--;
    }
    if (playerPos[2] > 1024) {
        playerPos[2] -= 2048;
        pozT[1]++;
    }
    if (playerPos[2]<-1024) {
        playerPos[2] += 2048;
        pozT[1]--;
    }
    
    if(Game::cameraStickToTerrain){
        float h = Game::terrainLib->getHeight(pozT[0], pozT[1], playerPos[0], playerPos[2]);
        if(h + 2 > playerPos[1])
            playerPos[1] = h + 2;
    }
}

void CameraFree::MouseMove(QMouseEvent* e) {
    if ((lpm != 0 || rpm != 0) && !focusHeld) {
        patrzX(Game::mouseSpeed*(float)(starex - e->position().x())/30.0*(fov/45.0));
        patrzY(Game::mouseSpeed*(float)(starey - e->position().y())/30.0*(fov/45.0));
    }
    starex = e->position().x();
    starey = e->position().y();
}

void CameraFree::MouseDown(QMouseEvent* e) {
    if((e->button()) == Qt::RightButton){
        rpm = 1;
    }
    if((e->button()) == Qt::LeftButton){
        lpm = 1;
    }
    starex = e->position().x();
    starey = e->position().y();
}

void CameraFree::MouseUp(QMouseEvent* e) {
    if((e->button()) == Qt::RightButton){
        rpm = 0;
    }
    if((e->button()) == Qt::LeftButton){
        lpm = 0;
    }
    starex = e->position().x();
    starey = e->position().y();
}

// The arrows move it as W, A, S and D do: with the numeric keypad setting
// (the editor's tools then have no arrows), or riding an object that takes
// the keys (a driven train: W, A, S and D are its controls), whatever that
// setting.
bool CameraFree::arrowsMove() const {
    return Game::usenNumPad || (cameraObject != NULL && cameraObject->keyTaker() != NULL);
}

// Riding an object that takes the keys (a driven train): while a mouse
// button turns the camera, it flies on W, A, S, D and Space before the
// object has them (Alt and a letter stay the object's). A key stays with
// whichever got its press until it is released, its auto-repeats too.
bool CameraFree::takesKey(const QKeyEvent *e) {
    const int key = e->key();
    if (e->type() == QEvent::KeyRelease) {
        if (flown.count(key) == 0)
            return false;
        if (!e->isAutoRepeat())
            flown.erase(key);
        return true;
    }
    if (flown.count(key) != 0)
        return true;
    if (e->isAutoRepeat() || (lpm == 0 && rpm == 0) || (e->modifiers() & Qt::AltModifier))
        return false;
    if (key != Qt::Key_W && key != Qt::Key_A && key != Qt::Key_S && key != Qt::Key_D && key != Qt::Key_Space)
        return false;
    flown.insert(key);
    return true;
}

void CameraFree::releaseKeys() {
    flown.clear();
    Camera::releaseKeys();
}

void CameraFree::keyUp(QKeyEvent * e) {
    int code = e->key();
    switch (code) {
        case Qt::Key_Q: // Q
        case Qt::Key_Space:
            jestcontrol = 0;
            break;
        //case Qt::Key_E: // E
        case Qt::Key_Shift:
            przesx = przesz = Game::cameraSpeedStd;
            break;
        case Qt::Key_Control:
            przesx = przesz = Game::cameraSpeedStd;
            break;
        case Qt::Key_Left:    
            if(!arrowsMove()) break;
        case Qt::Key_A: // A 
            moveL = false;
            break;
        case Qt::Key_Up:    
            if(!arrowsMove()) break;
        case Qt::Key_W: // W
            moveF = false;
            break;
        case Qt::Key_Right:   
            if(!arrowsMove()) break;
        case Qt::Key_D: // D
            moveR = false;
            break;
        case Qt::Key_Down:    
            if(!arrowsMove()) break;
        case Qt::Key_S: // D
            moveB = false;
            break;
        default:
            break;
    }
}

void CameraFree::keyDown(QKeyEvent * e) {
    int code = e->key();
    switch (code) {
            //case 17:
            //    jestcontrol = 1;
            //     break;
        //case Qt::Key_Q: // Q
        case Qt::Key_Space:
            jestcontrol = 1;
            break;
        case Qt::Key_Left:    
            if(!arrowsMove()) break;
        case Qt::Key_A: // A 
            moveL = true;
            break;
        case Qt::Key_Up:    
            if(!arrowsMove()) break;
        case Qt::Key_W: // W
            moveF = true;
            break;
        case Qt::Key_Right:   
            if(!arrowsMove()) break;
        case Qt::Key_D: // D
            moveR = true;
            break;
        case Qt::Key_Down:    
            if(!arrowsMove()) break;
        case Qt::Key_S: // D
            moveB = true;
            break;
        //case Qt::Key_E: // E
        case Qt::Key_Shift:
            przesx = przesz = Game::cameraSpeedMax;
            break;
        case Qt::Key_Control:
            przesx = przesz = Game::cameraSpeedMin;
            break;
        case Qt::Key_Period:
            lockYaxis = !lockYaxis;
            break;
        default:
            break;
    }
};
