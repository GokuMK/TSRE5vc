/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef SHAPEDISPLAYS_H
#define SHAPEDISPLAYS_H

#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>
#include <tsre/fileFunctions/SimisDocument.h>

class FileBuffer;
class RenderItem;
namespace SFileDetail {
struct Node;
}

// A shape's displays (task scripting 02): its .sd's ESD_TSREDisplay blocks,
// documents drawn into textures the shape shows.
namespace ShapeDisplays {

struct Display {
    // What the block is (task scripting 11, view surfaces): a document shown
    // (ESD_TSREDisplay with a Document); a camera's picture shown
    // (ESD_TSREDisplay with a View, no document); a camera (ESD_TSRECamera:
    // its square's centre its place, looking the way a square faces, +z,
    // its up +y; not drawn); a mirror (ESD_TSREMirror: its square the glass,
    // reflecting on the side a square faces). Cameras and mirrors are view
    // surfaces: textures the renderer draws a view into (Ui::ViewSurfaces).
    enum class Kind { Document, View, Camera, Mirror };
    Kind kind = Kind::Document;
    // A View display's camera, by its Name: its own vehicle's first, then
    // its train's.
    QString view;
    // A camera's vertical field of view (degrees); a camera's or a mirror's
    // farthest distance drawn (m; 0: the renderer's view distance). Not
    // `far`: Windows' headers define it away.
    float fov = 60.0f;
    float farthest = 0.0f;
    // A mirror's glass where it is not the whole square (Outline ( x1 y1 x2
    // y2 ... ), the user's 2026-11-30: an analog mirror's shape): its edge in
    // order, x and y in the square's own units (-0.5 to 0.5: its texture's
    // left at +x, its top at +y); the mirror drawn in that shape, its view
    // the square's. Empty: the square.
    QVector<float> outline;
    // A mirror's glass turned in its housing (Aim ( x y ), the user's
    // 2026-12-01: a model whose mirror arm does not turn): degrees about the
    // square's own x, then its own y, as its Rotation turns it. The square
    // stays where it is; the plane it reflects in turns.
    float aim[2] = {0.0f, 0.0f};
    // The .rml file as written: in the documents folder (documentsFolder),
    // or from a root (documentFile).
    QString document;
    // Its name (task scripting 07): the keys named `<name>.<key>` in the
    // cab's ESD_TSREControlAlias lines are its; empty, its document's file
    // name without its extension (displayName).
    QString name;
    // A texture replaced: the image as the shape's `images` name it.
    QString image;
    // A square: the matrix it hangs on (empty: the root), its centre in
    // that matrix's space (m), its turn (degrees about x, then y, then z;
    // facing +z before it) and its width, height and depth (m).
    QString hierarchy;
    float position[3] = {0.0f, 0.0f, 0.0f};
    float rotation[3] = {0.0f, 0.0f, 0.0f};
    float size[3] = {0.0f, 0.0f, 0.0f};
    bool square = false;
    // Pixels; 0: the replaced texture's.
    int resolution[2] = {0, 0};
    // Shape (none given): a replaced texture's parts lit as the shape has
    // them (a square: Glass).
    enum class Surface { Shape, Glass, Paper };
    Surface surface = Surface::Shape;
    // Its .sd gave a Surface: it comes before what the document declares
    // (DisplayDocument::shownSurface).
    bool surfaceStated = false;
    // RefreshRate: the seconds between redraws; 0 draws it once.
    float refreshSeconds = 0.0f;
    // What it shows besides the clock: a platform's or a station's
    // departures and arrivals (a placed object's), its train's data (a
    // car's: given by its train), its train's and its car's (task scripting
    // 03: a document per car); Eng: a car's, and the values its vehicle's
    // model publishes (task scripting 07: a cab's displays).
    enum class Input { None, Clock, Platform, Station, Train, Car, Eng };
    Input input = Input::None;
    // Share (task scripting 14): how far one document goes. Beyond its
    // input's own (a platform line's, a station's, a train's, a car's), one
    // for each placed object (a car's display: each car), station, platform
    // line, train or car; Route (and Default, no Share): the input's alone.
    // It only splits: a station's board never shows another's departures.
    enum class Share { Default, Object, Station, Platform, Train, Car, Route };
    Share share = Share::Default;
    // Power (task scripting 08): an Eng display's device's power, its
    // vehicle's value of this name (a flag, a number not 0, text not
    // empty); empty: the vehicle's own (RouteDisplays::DefaultPower).
    QString power;
    // A display a cab's description gives (task scripting 07: a MaSzyna
    // .mmd's pyscreen line, CabControls::displays), not an .sd's: the part
    // its replaced texture lies on (touch finds it there) and its
    // parameters (the document's params.<key>).
    QString part;
    QMap<QString, QString> params;
};

// The displays of the shape's .sd (next to it), in the shape's own axes (its
// ESD_TSREAxes, task shapes 20); none without one. A shape reads its own as
// it reads its .sd (ComplexShape::displays).
QVector<Display> read(const QString &shapePath);
// An ESD_TSREDisplay block's values, its name read: false for one without a
// document (or a View), or with neither an image nor a square. An
// ESD_TSRECamera's or an ESD_TSREMirror's with its `kind` (task scripting
// 11): false for a camera without a Name or a Position, a mirror without a
// Name or a square.
bool readBlock(FileBuffer *data, Display &display, Display::Kind kind = Display::Kind::Document);
// A simple polygon's triangles (an Outline: x y pairs, either way round), x
// y of each corner in turn, three corners a triangle, each counter-clockwise
// (x right, y up: as a square's mesh); none for fewer than three points.
QVector<float> triangulate(const QVector<float> &outline);
// The block's kind for its .sd name (lower case: esd_tsredisplay,
// esd_tsrecamera, esd_tsremirror); false for another name.
bool blockKind(const QString &name, Display::Kind &kind);
// Whether a display shows a picture on the shape: a document (Document) or
// a camera's (View); cameras and mirrors are view surfaces.
inline bool showsPicture(const Display &display) {
    return display.kind == Display::Kind::Document || display.kind == Display::Kind::View;
}
// A display's name: its Name, else its document's file name without its
// extension.
QString displayName(const Display &display);
// Why a block read so was left out (for the messages; translated).
QString leftOut(const Display &display);
// The displays of a parsed .sd's shape block (SFileComplex's); the blocks
// left out, why, into `problems`.
QVector<Display> read(const SFileDetail::Node &shape, QStringList *problems = nullptr);
// A display mirrored in x (task shapes 20: its .sd's axes not its model's):
// its square's centre and turn (a square's face stays an MSTS one: drawn
// with its x flipped on a model of glTF axes, Ui::ShapeDisplays).
void mirror(Display &display);
// A display's surface on a packet showing it, a preset in place of the
// part's own material (its light material, or its PBR factors and maps, the
// .sd's included): glass shines as painted at any hour, paper is lit by the
// scene. An MSTS part as full bright or normal light material; a PBR part
// stays PBR (glTF's too), unlit or a matte dielectric, its texture
// coordinates and alpha mode kept. Shape leaves the packet as it is.
void applySurface(RenderItem &item, Display::Surface surface);
// Where its documents are: the route's DISPLAYS folder for a route's shape
// (ROUTES/<route>/SHAPES/...), the trainset's for a car's or a cab's
// (TRAINS/TRAINSET/<dir>/...); empty for others.
QString documentsFolder(const QString &shapePath);
// The shared documents' folders, searched in turn after a vehicle's or a
// route's own DISPLAYS (the user, 2026-11-29, as the humans: the route's,
// then assets/humans, then appdata's): assets/displays (local, the user's:
// downloaded documents, such as those drawn with a game's pictures:
// MaSzyna's Koliber radio), then appdata/<version>/ui/displays (TSRE's own:
// the timetable book, the Polish railways' design). Relative to TSRE's
// folder.
QStringList sharedFolders();
// A shared document by a plain name (no folder, no extension: "timetable"):
// the first `folders`' <name>.rml as an absolute path; empty where none has
// it. A vehicle's or route's document of its own comes first (documentFile,
// MaszynaCabControls::displays).
QString sharedDocument(const QString &name, const QStringList &folders = sharedFolders());
// Whether a document lies in one of `folders` or below (or is that folder:
// RmlUi's base for its pictures): a shared one, its paths' roots the game
// being run's (roots).
bool isShared(const QString &documentPath, const QStringList &folders = sharedFolders());
// The roots a display's paths take (task scripting 02's file access, the
// user's 2026-11-03): the game folder the content `path` (a shape's, a
// document's) lies in, the trainset's folder for one in
// TRAINS/TRAINSET/<dir> ([[Vehicle]]), the route being run or edited
// ([[Route]]); a shared document's (isShared): the game being run
// (Game::root) and no vehicle; no game folder for a path in neither ROUTES
// nor TRAINS.
SimisDocument::Roots roots(const QString &path);
// A display's document file: its .sd's Document by the documents' rule
// (SimisDocument::Rule::Documents), relative to the shape's documents
// folder and down from it, or from a root; a plain name (`timetable.rml`)
// not there, or on a shape with no documents folder: the shared document of
// that name (sharedDocument). Empty, with `problem`, for one breaking the
// rule, or a shape with no documents folder and no shared one.
QString documentFile(const QString &shapePath, const QString &document, QString *problem = nullptr);
// Where a document's pictures are (the user, 2026-11-01): its asset's
// texture folder, as its shapes' textures (and glTF's) are: the route's
// TEXTURES for a document in ROUTES/<route>/DISPLAYS, the trainset's own
// folder for one in TRAINS/TRAINSET/<dir>/DISPLAYS (its subfolders too);
// empty for a document elsewhere (a shared one's pictures are its own
// folder's, or from a root).
QString picturesFolder(const QString &documentPath);
// A file name a picture's (an image format TexLib reads), by its extension.
bool isPicture(const QString &path);

}

#endif // SHAPEDISPLAYS_H
