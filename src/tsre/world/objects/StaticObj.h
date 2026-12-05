/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors. 
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later. 
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef STATICOBJ_H
#define	STATICOBJ_H

#include <tsre/world/objects/WorldObj.h>
#include <QString>
#include <memory>
#include <tsre/fileFunctions/FileBuffer.h>
#include <tsre/shape/ShapeClock.h>
#include <vector>

class RenderQueue;
namespace Ui {
struct PlacedDisplays;
}

class StaticObj : public WorldObj  {
    Q_OBJECT
public:
    StaticObj();
    StaticObj(const StaticObj& o);
    WorldObj* clone();
    virtual ~StaticObj();
    bool allowNew();
    void load(int x, int y);
    void set(TS::TokenId sh, FileBuffer* val);
    void set(QString sh, QString val);
    void set(QString sh, FileBuffer* data);
    void save(QTextStream* out);
    QString getShapePath();
    int getDefaultDetailLevel();
    int getCollisionType();
    void setCollisionType(int val);
    void removeCollisions();
    void snapped(int side);
    void insertSnapablePoints(QVector<float>& points);
    bool hasLinePoints();
    void getLinePoints(float *&punkty);
    void reload();
    bool isSimilar(WorldObj *obj);
    void loadingFixes();
    ErrorMessage* checkForErrors();
    void pushRenderItems(RenderQueue &queue, float lod, float posx, float posz, float* playerW, float* target, float fov, quint32 selectionId);
    void pushCellLights(RenderQueue &queue, float lod, float posx, float posz, float* playerW) override;
    bool castsShadows() override;
    void updateSim(float deltaTime);
    void pushContextMenuActions(QMenu *menu);
    
public slots:
    void menuRot();
    
private:
    void loadSnapablePoints();
    bool getSimpleBorder(float* border);
    bool getBoxPoints(QVector<float> &points);
    void pushRenderSnapableEndpoints(RenderQueue &queue);
    void initSnapableEndPoint();
    QVector<float> snapablePoints;
    // The repaint its shape's state was given (task shapes 18): set again
    // when tsreRepaint changes, an undo or a copy included.
    QString appliedRepaint;
    bool repaintApplied = false;
    // Its shape's displays (task scripting 02), made on its first drawn
    // frame.
    std::unique_ptr<Ui::PlacedDisplays> displays;
    // Open Rails' analog clock (task shapes 22): its shape's hands, looked
    // for once the shape has loaded (again after it loads again), and its
    // Animate flag when its shape's loop was last stopped.
    std::vector<ShapeClock::HandPart> clockHands;
    bool clockLooked = false;
    bool clockFlag = false;
    bool isClock();
    void showTime();
};

#endif	/* STATICOBJ_H */

