/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors. 
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later. 
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef CAMERAFREE_H
#define	CAMERAFREE_H
#include "Camera.h"
#include <set>

class CameraFree : public Camera {
public:
    CameraFree(float* pt = 0);
    CameraFree(const CameraFree& orig);
    virtual ~CameraFree();
    float* getTarget();
    float* getUp();
    /*Vector2i getTilePos();
    void setTilePos(Vector2i s);
    void setPlayerPos(float x, float y, float z);
    void setPlayerRot(float x, float y);
    Vector3f getEye();
    Vector3f getTarget0();*/
    float* getMatrix();
    /*void setRelativePos(Vector3f p);
    void setRelativeRot(Vector2f p);
    void scalPosRot();*/
    float* getPos();
    void setPos(float* pos);
    void releaseObject();
    void setPos(float x, float y, float z);
    float getRotX();
    float getRotY();
    void setPozT(int x, int y);
    //Vector3f getUp();
    void moveForward(float fps);
    void moveBackward(float fps);
    void moveLeft(float fps);
    void moveRight(float fps);
    void moveUp();
    void moveDown();
    void patrzX(float f);
    void patrzY(float f);
    void check_coords();
    void MouseMove(QMouseEvent* e);
    void MouseDown(QMouseEvent* e);
    void MouseUp(QMouseEvent* e);
    void keyDown(QKeyEvent * e);
    void keyUp(QKeyEvent * e);
    void update(float fps);
    // Within the ridden object's place for the camera (Camera::mount).
    void keepInMount();
    // A step of its own (metres; a test's): riding an object, in the
    // object's frame and within its place for the camera (the head in a
    // cab); otherwise in the world.
    void stepBy(const float move[3]);
    bool arrowsMove() const;
    // A closer look at a display (task scripting 10): while held, its own
    // place and look (in the frame of what it rides) are set from outside
    // (setOwnPose); the ridden object's box and turn limits, the move keys
    // and mouse look set aside.
    void holdForFocus(bool held) { focusHeld = held; }
    bool heldForFocus() const { return focusHeld; }
    // Its own place and look: playerPos, playerRot (yaw, pitch).
    void ownPose(float position[3], float look[2]) const;
    void setOwnPose(const float position[3], const float look[2]);
    // A place and a direction (unit) in its view's space (getPos's) as its
    // own place and look, as what it rides lies now.
    void ownOf(const float *place, const float *forward, float position[3], float look[2]) const;
    bool takesKey(const QKeyEvent *e);
    void releaseKeys();
    float step(float own) const;
    PreciseTileCoordinate* getCurrentPos();

private:
    // The keys it flies on until they are released (takesKey).
    std::set<int> flown;
    bool focusHeld = false;
};

#endif	/* CAMERAFREE_H */

