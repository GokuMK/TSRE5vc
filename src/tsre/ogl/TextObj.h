/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors. 
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later. 
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef TEXTOBJ_H
#define	TEXTOBJ_H

#include <tsre/ogl/OglObj.h>
#include <QPainter>
#include <QString>

class RenderQueue;

class TextObj : public OglObj{
public:
    bool inUse = false;
    float pos[3];
    TextObj(QString val, float s = 0, float sc = 0, int resm = 1);
    TextObj();
    TextObj(int val, float s = 0, float sc = 0, int resm = 1);
    TextObj(const TextObj& orig);
    virtual ~TextObj();
    void pushRenderItem(RenderQueue &queue);
    void pushRenderItem(RenderQueue &queue, float rot);
    void setColor(int r, int g, int b);
    void setOColor(int r, int g, int b);
    // A rounded box behind the text in this colour (its alpha: half
    // transparent), the label then drawn blended (task server 07).
    void setBackground(const QColor &value);
    void setFontName(QString val);
    void setRotOffset(float val);
private:
    QString text;
    QString fontName;
    void init();
    // A number (track node and car numbers): quads cut from one texture of
    // the digits a colour, nothing painted a label; false for other text.
    bool initDigits();
    QColor color;
    QColor ocolor;
    QColor background;
    bool isOutline = false;
    bool isInit = false;
    float size = 4;
    float scale = 1;
    float rotOffset = 3.14;
    int resMult = 1;
};

#endif	/* TEXTOBJ_H */

