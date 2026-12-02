#include "PaintTexTestSuite.h"
#include "TokenTestSupport.h"
#include <tsre/texture/PaintTexLib.h>
#include <QColor>

namespace {
bool hasOpaqueColor(const Texture &texture, const QColor &color) {
    for(int i = 0; i + 3 < texture.imageSize; i += 4){
        const unsigned char *pixel = texture.imageData + i;
        if(pixel[3] == 255 && pixel[0] == color.red()
                && pixel[1] == color.green() && pixel[2] == color.blue())
            return true;
    }
    return false;
}
}

int TsreTests::runPaintTexSuite(bool verbose) {
    TokenTest::Suite test{"[tests:paint-text]", verbose};
    // Exercise the generated RGBA pixels, including colors used by consist
    // names/numbers and engine-type markers, without requiring an OpenGL driver.
    for(const QString &name : {QString("#ffff00"), QString("#ff0000"),
                              QString("#ffffff"), QString("#000000"),
                              QString("blue")}){
        Texture texture("Wagon.size:8.color:" + name + ".:paintTex");
        PaintTexLib painter;
        painter.texture = &texture;
        painter.run();
        test.check(texture.loaded && hasOpaqueColor(texture, QColor::fromString(name)),
                   "text pixels retain requested color " + name);
        test.check(texture.imageData[3] == 0, "text background stays transparent");
        delete[] texture.imageData;
        texture.imageData = nullptr;
    }
    Texture outlined("Wagon.resm:2.size:8.color:#ff0000.ocolor:#00ff00.:paintTex");
    PaintTexLib painter;
    painter.texture = &outlined;
    painter.run();
    test.check(hasOpaqueColor(outlined, QColor(255, 0, 0)),
               "outlined text retains its fill color");
    test.check(hasOpaqueColor(outlined, QColor(0, 255, 0)),
               "outline retains its independent color");
    delete[] outlined.imageData;
    outlined.imageData = nullptr;
    // A box behind the text (task server 07: players' names): its colour at
    // its alpha round the text, the text opaque over it, the texture's ends
    // beyond the box transparent.
    Texture boxed("Wagon.size:8.color:#ffffff.bg:#8c000000.:paintTex");
    PaintTexLib boxPainter;
    boxPainter.texture = &boxed;
    boxPainter.run();
    bool boxPixel = false;
    for (int i = 0; i + 3 < boxed.imageSize; i += 4)
        boxPixel = boxPixel || (boxed.imageData[i] == 0 && boxed.imageData[i + 1] == 0 && boxed.imageData[i + 2] == 0
                                && boxed.imageData[i + 3] >= 0x86 && boxed.imageData[i + 3] <= 0x92);
    test.check(boxPixel && hasOpaqueColor(boxed, QColor(255, 255, 255)) && boxed.imageData[3] == 0,
               "a box behind the text: half transparent round the text, the text opaque, the ends transparent");
    delete[] boxed.imageData;
    boxed.imageData = nullptr;
    return test.finish();
}
