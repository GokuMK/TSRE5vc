/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors. 
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later. 
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/texture/PaintTexLib.h>
#include <tsre/fileFunctions/ReadFile.h>
#include <tsre/fileFunctions/FileBuffer.h>
#include <tsre/texture/Texture.h>
#include <QDebug>
#include <QOpenGLShaderProgram>
#include <QString>
#include <QOpenGLShaderProgram>
#include <QImage>
#include <QPainter>
#include <algorithm>
#include <QPainterPath>

void PaintTexLib::run() {
    
    int size = 4;
    int resM = 1;
    // cells:n and cellw:pixels: a character a cell of that width, each
    // centred in its own (TextObj's digit texture).
    int cells = 0;
    int cellWidth = 0;
    QString fontname = "Arial";
    bool isOutline = false;
    
    QStringList data = texture->pathid.split(".");
    QString val = data.first();
    QColor color;
    QColor colorOutline;
    colorOutline.setRgb(0,0,0);
    // bg:#AARRGGBB: a rounded box behind the text, the text's width (task
    // server 07: players' names on a darker half-transparent box).
    QColor background;
    
    for(int i = 1; i < data.length()-1; i++){
        if(data[i].split(":").first() == "color"){
            color = QColor::fromString(data[i].split(":").last());
        }
        if(data[i].split(":").first() == "bg"){
            background = QColor::fromString(data[i].split(":").last());
        }
        if(data[i].split(":").first() == "ocolor"){
            colorOutline = QColor::fromString(data[i].split(":").last());
            isOutline = true;
        }
        if(data[i].split(":").first() == "size"){
            size = data[i].split(":").last().toInt();
        }
        if(data[i].split(":").first() == "resm"){
            resM = data[i].split(":").last().toInt();
        }
        if(data[i].split(":").first() == "font"){
            fontname = data[i].split(":").last();
        }
        if(data[i].split(":").first() == "cells"){
            cells = data[i].split(":").last().toInt();
        }
        if(data[i].split(":").first() == "cellw"){
            cellWidth = data[i].split(":").last().toInt();
        }
    }
    
    int h = 32*resM;
    int w = cells > 0 && cellWidth > 0 ? cells*cellWidth*resM : size*h;
    
    texture->width = w;
    texture->height = h;

    texture->bpp = 32;
    texture->typk = 0;

    texture->bytesPerPixel = (texture->bpp / 8);
    texture->imageSize = (texture->bytesPerPixel * texture->width * texture->height);
    texture->imageData = new unsigned char[texture->imageSize];
    std::fill(texture->imageData, texture->imageData+texture->imageSize, 0);
    texture->type = GL_RGBA;

    
    QImage img(texture->imageData, w, h, QImage::Format_RGBA8888);
    
    QPainter p;
    p.begin(&img);
    p.setRenderHint(QPainter::RenderHint::Antialiasing, false);
    QFont font(fontname, 24*resM);
    // Cells: 32 px a line whatever the screen (24 pt are 32 px at 96 dpi,
    // 80 px at 240), so a character fits its cell.
    if(cells > 0 && cellWidth > 0)
        font.setPixelSize(32*resM);
    p.setFont(font);
    if(background.isValid() && background.alpha() > 0 && !(cells > 0 && cellWidth > 0)){
        QFontMetrics fm(font);
        const int boxH = h;
        const int boxW = std::min(w, fm.horizontalAdvance(val) + boxH / 2);
        p.setRenderHint(QPainter::RenderHint::Antialiasing, true);
        p.setPen(Qt::NoPen);
        p.setBrush(background);
        p.drawRoundedRect(QRectF((w - boxW) / 2.0, 0.0, boxW, boxH), boxH * 0.3, boxH * 0.3);
        p.setBrush(Qt::NoBrush);
        p.setRenderHint(QPainter::RenderHint::Antialiasing, false);
    }
    QPen spen(color);
    QPen apen(colorOutline);
    apen.setWidth(3);
    QBrush abrush(color);
    
    if(cells > 0 && cellWidth > 0){
        p.setPen(spen);
        const int cw = w / cells;
        for(int c = 0; c < cells && c < val.size(); ++c)
            p.drawText(QRect(c*cw, 0, cw, h), Qt::AlignCenter, QString(val[c]));
    } else if(!isOutline){
        p.setPen(spen); 
        p.drawText(QRect(0,0,w,h), Qt::AlignCenter, val);
    } else {
        p.setBrush(abrush);
        p.setPen(apen); 
        QFontMetrics fm(font);
        int pwide = fm.horizontalAdvance(val);
        int phigh = fm.ascent();
        QPainterPath myPath;
        myPath.addText(w/2-pwide/2,phigh-2, font, val);
        p.drawPath(myPath);
    }
    
    p.end();
    texture->loaded = true;

    //qDebug() << "2";
    return;
}
