/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors. 
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later. 
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <routeEditor/RouteEditorClient.h>
#include <tsre/fileFunctions/NetworkMessage.h>
#include <tsre/fileFunctions/ContentPath.h>
#include <tsre/world/Tile.h>
#include <memory>
#include <tsre/Game.h>
#include <tsre/fileFunctions/FileBuffer.h>
#include <tsre/fileFunctions/ParserX.h>
#include <tsre/fileFunctions/ReadFile.h>
#include <tsre/world/objects/WorldObj.h>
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
#include <tsre/ogl/GLUU.h>
#include <QString>
#include <QStringList>
#include <QDebug>
#include <QElapsedTimer>
#include <tsre/renderer/FrameLog.h>
#include <QFile>
#include <tsre/ogl/GLUU.h>
#include <tsre/math3d/GLMatrix.h>
#include <tsre/fileFunctions/TS.h>
#include <tsre/geo/GeoCoordinates.h>
#include <tsre/world/objects/GroupObj.h>
#include <tsre/ErrorMessagesLib.h>
#include <tsre/ErrorMessage.h>
#include <tsre/renderer/Renderer.h>
#include <tsre/renderer/SelectionId.h>
#include <tsre/world/Trk.h>
#include <tsre/world/Route.h>
#include <tsre/world/WorldCells.h>
#include <settings/SettingsAccess.h>
#include <cstring>

Tile::Tile() {
    modified = false;
    loaded = -2;
    inUse = false;
    x = 0;
    z = 0;
    jestObiektow = 0;
    vDbIdCount = 0;
}

Tile::Tile(int xx, int zz) {
    modified = false;
    loaded = -2;
    inUse = false;
    x = xx;
    z = zz;
    jestObiektow = 0;
    vDbIdCount = 0;
    load();
}

Tile::Tile(int xx, int zz, FileBuffer *data) {
    modified = false;
    loaded = -2;
    inUse = false;
    x = xx;
    z = zz;
    qDebug() << xx << zz;
    jestObiektow = 0;
    vDbIdCount = 0;
    loadUtf16Data(data);
    qDebug() << obiekty.size();
    loaded = 0;
    wczytajObiekty();
}

void Tile::initNew(){
    loaded = 1;
    jestObiektow = 0;
    vDbIdCount = 0;
    inUse = false;
    obiekty.clear();
}

Tile::Tile(const Tile& orig) {
}

Tile::~Tile() {
}

QString Tile::getNameXY(int e) {
    QString n = "+";
    if (e < 0) {
        n = "-";
        e = -e;
    }
    QString s = "000000" + QString::number(e);
    return n + s.right(6);
}

void Tile::wczytajObiekty() {
    for (auto it = obiekty.begin(); it != obiekty.end(); ++it) {
        //console.log(obj.type);
        WorldObj* obj = (WorldObj*) it->second;
        if(obj == NULL)
            continue;
        makeObject(obj);
    }
    //qDebug() << "ok";
    loaded = 1;
    //save();
}

void Tile::makeObject(WorldObj *obj) {
    obj->load(x, z);
    if(!obj->isSoundItem()){
        if(obj->UiD < 1000000)
            if(obj->UiD > maxUiD) maxUiD = obj->UiD;
    } else {
        if(obj->UiD < 1000000)
            if(obj->UiD > maxUiDWS) maxUiDWS = obj->UiD;
    }
    obj->loadingFixes();
}

void Tile::checkForErrors(){
    const bool autoFix = Settings::boolean("core.route.validation.autoFix");
    const QStringList objectsToRemove =
            Settings::stringList("core.editing.objectsToRemove");
    if(Game::trackDB == NULL)
        return;
    
    for (auto it = obiekty.begin(); it != obiekty.end(); ++it) {
        WorldObj* obj = (WorldObj*) it->second;
        if(obj == NULL)
            continue;
        checkObjectForErrors(obj, autoFix, objectsToRemove);
    }
}

void Tile::checkObjectForErrors(WorldObj *obj, bool autoFix, const QStringList &objectsToRemove) {
    {
        ErrorMessage* e = obj->checkForErrors();
        if(e != NULL)
            if(autoFix){
                // A message's own repair where it has one (signal options
                // set from the world file); else an object in error removed.
                QString result;
                if(e->fix){
                    e->applyFix(result);
                } else if(e->type == ErrorMessage::Type_Error){
                    e->type = ErrorMessage::Type_AutoFix;
                    e->action += "\nAutoFix: Object removed by TSRE.";
                    obj->loaded = false;
                    obj->modified = true;
                }
            }
        
        // Remove all objects by type
        if(!objectsToRemove.isEmpty()){
            foreach (QString val, objectsToRemove){
                if(val.trimmed().isEmpty())
                    continue;
                if(obj->type == val){
                    obj->loaded = false;
                    modified = true;
                }
            }
        }
    }
}

void Tile::selectObjectsByXYRange(QVector<GameObj*>& objects, int minx, int maxx, int minz, int maxz){
    for (auto it = obiekty.begin(); it != obiekty.end(); ++it) {
        WorldObj* obj = (WorldObj*) it->second;
        if(obj == NULL) 
            continue;
        if(!obj->loaded) 
            continue;
        if(obj->position[0] >= minx && obj->position[0] <= maxx && obj->position[2] >= minz && obj->position[2] <= maxz)
            objects.push_back((GameObj*)obj);
    }
}

// Use this function to init W file if loaded before route data.
void Tile::loadInit(){
    for (auto it = obiekty.begin(); it != obiekty.end(); ++it) {
        WorldObj* obj = (WorldObj*) it->second;
        if(obj == NULL) 
            continue;
        obj->loadInit();
    }
    
    checkForErrors();
}

void Tile::updateTrackSectionInfo(QHash<unsigned int, unsigned int> shapes, QHash<unsigned int, unsigned int> sect){
    int count = 0;
    for (auto it = obiekty.begin(); it != obiekty.end(); ++it) {
        WorldObj* obj = (WorldObj*) it->second;
        if(obj == NULL) 
            continue;
        count += obj->updateTrackSectionInfo(shapes, sect);
    }
    if(count > 0)
        modified = true;
}

unsigned int Tile::newUiD(bool soundItem){
    if(Game::serverClient != NULL){
        const int id = Game::serverClient->takeId(
                soundItem ? NetworkMessage::IdKind::UidSound : NetworkMessage::IdKind::Uid, x, z);
        if(id >= 0){
            if(soundItem && id > maxUiDWS)
                maxUiDWS = id;
            if(!soundItem && id > maxUiD)
                maxUiD = id;
            return (unsigned int)id;
        }
        // Without a block: the next local one (refused by the server).
    }
    return soundItem ? ++maxUiDWS : ++maxUiD;
}

WorldObj *Tile::findObject(unsigned int uid, int typeID){
    for (int i = 0; i < jestObiektow; i++) {
        WorldObj* obj = obiekty[i];
        if(obj != NULL && obj->UiD == uid && obj->typeID == typeID)
            return obj;
    }
    return NULL;
}

WorldObj *Tile::replaceWorldObj(WorldObj *nowy){
    nowy->load(x, z);
    
    if(Game::serverClient == NULL)
        nowy->setModified();
    
    for (int i = 0; i < jestObiektow; i++) {
        //console.log(obj.type);
        WorldObj* obj = obiekty[i];
        if(obj == NULL) 
            continue;
        if(obj->UiD == nowy->UiD && obj->typeID == nowy->typeID){
            //qDebug() << "replace obj";
            obiekty[i] = nowy;
            return obj;
        }
    }
    if(nowy->isSoundItem()){
        if(nowy->UiD > maxUiDWS)
            maxUiDWS = nowy->UiD;
    } else {
        if(nowy->UiD > maxUiD)
            maxUiD = nowy->UiD;
    }
    obiekty[jestObiektow++] = nowy;
    return NULL;
}

QString Tile::filePath(int x, int z, bool sound) {
    return ContentPath::normalize(Game::root + "/ROUTES/" + Game::route + "/WORLD/w" + getNameXY(x) + ""
                                  + getNameXY(-z) + (sound ? ".ws" : ".w"));
}

void Tile::load() {
    QElapsedTimer timer;
    timer.start();
    if (!readWorld(filePath(x, z, false)))
        return;
    const qint64 parsedMs = timer.restart();
    loaded = 0;
    wczytajObiekty();
    checkForErrors();
    const qint64 objectsMs = timer.restart();
    loadWS();
    // On the main thread as the camera reaches the tile: a stutter's share.
    qInfo().noquote() << "World tile" << x << -z << ":" << obiekty.size() << "objects, read in" << parsedMs
                      << "ms, made in" << objectsMs << "ms, sounds" << timer.elapsed() << "ms";
    if (FrameLog::active()) {
        FrameLog::add(FrameLog::WorldTiles, 1);
        FrameLog::add(FrameLog::WorldTileMs, double(parsedMs + objectsMs + timer.elapsed()));
    }
}

Tile *Tile::read(int x, int z, const QString &worldPath, const QString &soundPath) {
    QElapsedTimer timer;
    timer.start();
    Tile *tile = new Tile();
    tile->x = x;
    tile->z = z;
    if (tile->readWorld(worldPath)) {
        tile->loaded = 0;
        tile->readSounds(soundPath, tile->readSoundObjects);
    }
    tile->readMs = timer.elapsed();
    return tile;
}

bool Tile::adopt(const QElapsedTimer &clock, qint64 deadlineNs) {
    if (loaded != 0)
        return true;
    const qint64 start = clock.nsecsElapsed();
    madeSlices++;
    int done = 0;
    const auto outOfTime = [&]() {
        return (++done & 15) == 0 && clock.nsecsElapsed() >= deadlineNs;
    };
    const auto spent = [&]() {
        madeMs += (clock.nsecsElapsed() - start) / 1e6;
    };
    // The objects, as wczytajObiekty makes them (its order: the list's).
    if (adoptStage == 0) {
        if (!adoptStarted) {
            adoptAt = obiekty.begin();
            adoptStarted = true;
        }
        while (adoptAt != obiekty.end()) {
            WorldObj *obj = adoptAt->second;
            ++adoptAt;
            if (obj != NULL)
                makeObject(obj);
            if (outOfTime()) {
                spent();
                return false;
            }
        }
        adoptStage = 1;
        adoptStarted = false;
    }
    // Their errors, as checkForErrors checks them.
    if (adoptStage == 1) {
        if (!adoptStarted) {
            adoptAutoFix = Settings::boolean("core.route.validation.autoFix");
            adoptObjectsToRemove = Settings::stringList("core.editing.objectsToRemove");
            adoptAt = obiekty.begin();
            adoptStarted = true;
        }
        if (Game::trackDB != NULL) {
            while (adoptAt != obiekty.end()) {
                WorldObj *obj = adoptAt->second;
                ++adoptAt;
                if (obj != NULL)
                    checkObjectForErrors(obj, adoptAutoFix, adoptObjectsToRemove);
                if (outOfTime()) {
                    spent();
                    return false;
                }
            }
        }
        adoptStage = 2;
        adoptStarted = false;
    }
    // The sounds, as loadWS adds them.
    addSounds(readSoundObjects);
    adoptStage = 3;
    loaded = 1;
    spent();
    return true;
}

void Tile::discard(Tile *tile) {
    if (tile == NULL)
        return;
    for (auto &entry : tile->obiekty)
        delete entry.second;
    for (WorldObj *obj : tile->readSoundObjects)
        delete obj;
    delete tile;
}

bool Tile::readWorld(const QString &path) {
    QString sh;
    QFile *file = new QFile(path);
    if (!file->open(QIODevice::ReadOnly)){
        qDebug() << "W file: not exist " << path;
        delete file;
        return false;
    }
    FileBuffer* data = ReadFile::read(file);

    data->off = 32;
    if (!data->isBinarySimis()){
        qDebug() << "w file uncompressed " << path;
        data->off = 0;
        ParserX::NextLine(data);
        while (!((sh = ParserX::NextTokenInside(data).toLower()) == "")) {
            if(sh == "tr_worldfile"){
                loadUtf16Data(data);
                ParserX::SkipToken(data);
                continue;
            }
            qDebug() << "#Tile - undefined token" << sh;
            ParserX::SkipToken(data);
        }
    } else {
        QString error;
        const bool parsed = loadBinaryData(data, false, &error);
        if (!error.isEmpty())
            qWarning() << path << error;
        if (!parsed) {
            delete data;
            delete file;
            return false;
        }
    }
    file->close();
    delete data;
    delete file;
    return true;
}

bool Tile::loadBinaryData(FileBuffer* data, bool sound, QString* error) {
    // Parse object state only. Asset/GL loading is performed by the caller.
    BinaryLoadState& state = sound ? soundBinaryLoadState : worldBinaryLoadState;
    state = BinaryLoadState::Failed;
    if (error)
        error->clear();
    const QString fileKind = sound ? QStringLiteral("WS") : QStringLiteral("W");
    QStringList diagnostics;
    const int firstObject = jestObiektow;

    try {
        data->off = 32;
        const auto root = data->readBlock();
        const auto expected = sound ? TS::Tr_Worldsoundfile : TS::Tr_Worldfile;
        if (root.id != expected)
            throw FileBuffer::ParseError("Unexpected world-file root token");
        FileBuffer::ScopedLimit rootScope(*data, root.end);
        data->skipLabel();
        state = BinaryLoadState::Complete;

        while (data->off < root.end) {
            const int blockStart = data->off;
            FileBuffer::Block block;
            try {
                block = data->readBlock();
            } catch (const FileBuffer::ParseError& failure) {
                state = BinaryLoadState::Recovered;
                diagnostics.push_back(QStringLiteral(
                    "%1 top-level framing error at byte %2; parsing stopped after %3 completed object(s): %4")
                    .arg(fileKind).arg(blockStart).arg(jestObiektow - firstObject)
                    .arg(QString::fromLatin1(failure.what())));
                break;
            }

            try {
                FileBuffer::ScopedLimit blockScope(*data, block.end);
                if (!sound && block.id == TS::ViewDbSphere) {
                    data->skipLabel();
                    ViewDbSphere sphere{};
                    while (data->off < block.end) {
                        const auto id = data->getToken();
                        sphere.set(id, data);
                    }
                    viewDbSphere.push_back(sphere);
                } else if (!sound && block.id == TS::VDbIdCount) {
                    data->skipLabel();
                    const int count = data->getInt();
                    vDbIdCount = count;
                } else if (!sound && block.id == TS::Tr_Watermark) {
                    data->skipLabel();
                    std::unique_ptr<WorldObj> watermark(new TrWatermarkObj(data->getInt()));
                    obiekty[jestObiektow++] = watermark.release();
                } else {
                    std::unique_ptr<WorldObj> object(WorldObj::createObj(block.id));
                    if (object) {
                        data->skipLabel();
                        while (data->off < block.end) {
                            const auto child = data->readBlock();
                            FileBuffer::ScopedLimit childScope(*data, child.end);
                            object->set(child.id, data);
                            data->off = child.end;
                        }
                        obiekty[jestObiektow++] = object.release();
                    }
                }
            } catch (const FileBuffer::ParseError& failure) {
                state = BinaryLoadState::Recovered;
                diagnostics.push_back(QStringLiteral(
                    "%1 block %2 at byte %3 was discarded; parsing continued at byte %4: %5")
                    .arg(fileKind).arg(TS::describe(block.id)).arg(blockStart)
                    .arg(block.end).arg(QString::fromLatin1(failure.what())));
            }
            data->off = block.end;
        }

        if (error)
            *error = diagnostics.join(QStringLiteral("\n"));
        return true;
    } catch (const FileBuffer::ParseError& failure) {
        // Root validation happens before any tile state is published.
        state = BinaryLoadState::Failed;
        if (error)
            *error = QStringLiteral("%1 root parse failed at byte %2: %3")
                    .arg(fileKind).arg(data->off)
                    .arg(QString::fromLatin1(failure.what()));
        return false;
    }
}

Tile::BinaryLoadState Tile::binaryLoadState(bool sound) const {
    return sound ? soundBinaryLoadState : worldBinaryLoadState;
}

void Tile::loadUtf16Data(FileBuffer *data){
    QString sh = "";
    WorldObj* nowy;
                while (!((sh = ParserX::NextTokenInside(data).toLower()) == "")) {
                    //qDebug() << sh;
                    if (sh == "tr_watermark") {
                        nowy = (WorldObj*)(new TrWatermarkObj((int)ParserX::GetNumber(data)));
                        obiekty[jestObiektow++] = nowy;
                        ParserX::SkipToken(data);
                        continue;
                    }
                    if (sh == "vdbidcount") {
                        vDbIdCount = ParserX::GetNumber(data);
                        //viewDbSphere = new ViewDbSphere[vDbIdCount];
                        ParserX::SkipToken(data);
                        continue;
                    }
                    if (sh == "viewdbsphere") {
                        viewDbSphere.push_back(ViewDbSphere());
                        while (!((sh = ParserX::NextTokenInside(data).toLower()) == "")) {
                            viewDbSphere.back().set(sh, data);
                            ParserX::SkipToken(data);
                        }
                        ParserX::SkipToken(data);
                        continue;
                    }
                    if ((nowy = WorldObj::createObj(sh)) != NULL) {
                        //qDebug() << nowy->type;
                        while (!((sh = ParserX::NextTokenInside(data).toLower()) == "")) {
                            nowy->set(sh, data);
                            ParserX::SkipToken(data);
                        }
                        obiekty[jestObiektow++] = nowy;
                        ParserX::SkipToken(data);
                        continue;
                    }
                    qDebug() << "#tr_worldfile - undefined token " << sh;
                    ParserX::SkipToken(data);
                }
    return;
}

void Tile::loadWS() {
    std::vector<WorldObj*> sounds;
    if (!readSounds(filePath(x, z, true), sounds))
        return;
    addSounds(sounds);
    qDebug() <<"WS size: "<< obiekty.size();
}

void Tile::addSounds(std::vector<WorldObj*> &objects) {
    for (WorldObj *object : objects) {
        obiekty[jestObiektow++] = object;
        object->load(x, z);
        if (object->UiD < 1000000 && object->UiD > maxUiDWS)
            maxUiDWS = object->UiD;
    }
    objects.clear();
}

bool Tile::readSounds(const QString &path, std::vector<WorldObj*> &objects) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)){
        //qDebug() << "ws file not exist    " << path;
        return false;
    }
    FileBuffer* data = ReadFile::read(&file);
    //qDebug() << "Date:" << data->length;
    //data->off = 0;
    //for(int i = 0; i < 64; i++){
    //    data->off = i;
    //    qDebug() << (char)data->get()<<"-"<<data->get();
    //}
    data->off = 32;
    if (!data->isBinarySimis()){
        qDebug() << "ws file uncompressed " << path;
        data->off = 0;
        ParserX::NextLine(data);
    
        QString sh = "";
        while (!((sh = ParserX::NextTokenInside(data).toLower()) == "")) {
            if(sh == "tr_worldsoundfile"){
                WorldObj* nowy;
                while (!((sh = ParserX::NextTokenInside(data).toLower()) == "")) {
                    if ((nowy = WorldObj::createObj(sh)) != NULL) {
                        //qDebug() << nowy->type;
                        while (!((sh = ParserX::NextTokenInside(data).toLower()) == "")) {
                            nowy->set(sh, data);
                            ParserX::SkipToken(data);
                        }
                        objects.push_back(nowy);
                        ParserX::SkipToken(data);
                        continue;
                    }
                    qDebug() << "#tr_wrldsoundfile - undefined token " << sh;
                    ParserX::SkipToken(data);
                }
                ParserX::SkipToken(data);
                continue;
            }
            qDebug() << "#TileWS - undefined token" << sh;
            ParserX::SkipToken(data);
        }
    } else {
        // Parsed into a tile of its own, then taken out in order.
        Tile scratch;
        QString error;
        const bool parsed = scratch.loadBinaryData(data, true, &error);
        soundBinaryLoadState = scratch.soundBinaryLoadState;
        if (!error.isEmpty())
            qWarning() << path << error;
        if (parsed)
            for (int i = 0; i < scratch.jestObiektow; ++i)
                objects.push_back(scratch.obiekty[i]);
        scratch.obiekty.clear();
    }
    delete data;
    return true;
}

WorldObj* Tile::getObj(int id) {
    /*for (int i = 0; i < jestObiektow; i++) {
        if(obiekty[i] == NULL) continue;
        if (obiekty[i]->UiD == uid) {
            return obiekty[i];
        }
    }*/
    if(obiekty[id] == NULL)
        return NULL;
    return obiekty[id];
}

WorldObj* Tile::findNearestObj(float* pos) {
    WorldObj *obj = NULL;
    float dist = 99999;
    for(int i = 0; i < this->jestObiektow; i++){
        if(obiekty[i] == NULL) continue;
        float tdist = Vec3::dist(pos, obiekty[i]->position);
        if(tdist < dist){
            obj = obiekty[i];
            dist = tdist;
        }
    }
    return obj;
}

void Tile::ViewDbSphere::set(QString sh, FileBuffer* data){
    if (sh == ("vdbid")) {
        vDbId = ParserX::GetUInt(data);
        return;
    }
    if (sh == ("position")) {
        position[0] = ParserX::GetNumber(data);
        position[1] = ParserX::GetNumber(data);
        position[2] = ParserX::GetNumber(data);
        return;
    }
    if (sh == ("radius")) {
        radius = ParserX::GetNumber(data);
        return;
    }
    if (sh == ("viewdbsphere")) {
        viewDbSphere.push_back(ViewDbSphere());
        while (!((sh = ParserX::NextTokenInside(data).toLower()) == "")) {
            viewDbSphere.back().set(sh, data);
            ParserX::SkipToken(data);
            }
        return;
    }
    qDebug() << "viewdbsphere unknown:" << sh;
}

void Tile::ViewDbSphere::set(TS::TokenId sh, FileBuffer* data){
    const int offset = data->readBlockEnd();
    FileBuffer::ScopedLimit scope(*data, offset);
    data->skipLabel();
    
    if (sh == TS::VDbId) {
        vDbId = data->getUint();
    } else if (sh == TS::Radius) {
        radius = data->getFloat();
    } else if (sh == TS::Position) {
        position[0] = data->getFloat();
        position[1] = data->getFloat();
        position[2] = data->getFloat();
    } else if(sh == TS::ViewDbSphere){
        viewDbSphere.push_back(ViewDbSphere());
        TS::TokenId idx;
        while (data->off < offset) {
            idx = data->getToken();
            viewDbSphere.back().set(idx, data);
        }
    } else {
        qDebug() << "viewdbsphere unknown:" << sh;
    }
    data->off = offset;
}

void Tile::ViewDbSphere::save(QTextStream* out, const QString offset){
*(out) << offset+"ViewDbSphere (\n";
*(out) << offset+"	VDbId ( "<<this->vDbId<<" )\n";
*(out) << offset+"	Position ( "<<this->position[0]<<" "<<this->position[1]<<" "<<this->position[2]<<" )\n";
*(out) << offset+"	Radius ( "<<this->radius<<" )\n";
for(int i = 0; i < this->viewDbSphere.size(); i++){
    this->viewDbSphere[i].save(out, offset + "	");
}
*(out) << offset+")\n";
}

void Tile::transalteObj(float px, float py, float pz, int uid) {
    for (int i = 0; i < jestObiektow; i++) {
        if(obiekty[i] == NULL) continue;
        if (obiekty[i]->UiD == uid) {
            obiekty[i]->translate(px, py, pz);
        }
    }
    modified = true;
}

void Tile::deleteObject(WorldObj* obj){
    for(int i = 0; i < jestObiektow; i++ ){
        if(obiekty[i] == NULL) continue;
        if(obiekty[i] == obj){
            obiekty[i] = NULL;
            // Its world cell baked again without it (renderer task 55).
            WorldCells::changed(x, z, obj->matrix + 12);
            if(i == jestObiektow - 1)
                jestObiektow--;
            // The next object takes it again; not on a client, whose UiDs
            // come from its blocks.
            if(obj->UiD == maxUiD && Game::serverClient == NULL)
                maxUiD--;
            return;
        }
    }
}

WorldObj* Tile::placeObject(WorldObj* obj){
    if(loaded != 1) return NULL;
    obiekty[jestObiektow++] = obj;
    //qDebug() << obiekty[jestObiektow-1]->qDirection[3];
    obj->set("x", x);
    obj->set("z", z);
    obj->UiD = newUiD(obj->isSoundItem());
    modified = true;
    obj->setModified();
    obj->setMartix();
    return obj;
}

WorldObj* Tile::placeObject(float* p, Ref::RefItem* itemData) {
    float q[4];
    q[0] = 0; 
    q[1] = 0;
    q[2] = 0;
    q[3] = 1;
    return placeObject(p, (float*)&q, itemData, NULL);
}

WorldObj* Tile::placeObject(float* p, float* q, Ref::RefItem* itemData, float* tpos) {
    if(loaded != 1) return NULL;
    if(itemData == NULL) return NULL;
    //qDebug() << pozW[0] << " " << pozW[1] << " " << pozW[2] << " " << itemData->type << " " << itemData->filename;

    WorldObj* nowy = WorldObj::createObj(itemData->type);
    if(nowy == NULL) return NULL;
    if(!nowy->allowNew()) {
        qDebug() << itemData->type << " <- object not supported yet ";
        return NULL;
    }

    QString itemShapeName = itemData->getNextShapeName();
    nowy->set("ref_class", itemData->clas);
    nowy->set("ref_filename", itemShapeName);
    nowy->set("ref_value", itemData->value);
    if(itemData->staticFlags != 0)
        nowy->set("staticflags", itemData->staticFlags);
    if(itemData->type == "dyntrack"
            && DynTrackObj::isRoadStaticFlags(itemData->staticFlags))
        nowy->setTemplate("RdProfile_single");

    //Quat::rotateY(q, q, M_PI/2);
    nowy->set("x", x);
    nowy->set("z", z);
    if(nowy->isTrackItem()){
        q[0] = 0;
        q[1] = 0;
        q[2] = 0;
        q[3] = 1;
        nowy->initPQ(p, q);
        nowy->initTrItems(tpos);
    } else {
        nowy->initPQ(p, q);
    }
       
    //qDebug() << maxUiD;
    nowy->UiD = newUiD(nowy->isSoundItem());
    qDebug() << itemData->type << " " << itemShapeName << nowy->UiD;
    //nowy->fileName = itemData->filename;
    nowy->load(x, z);

    if(itemData->randomTransformation != NULL)
        nowy->randomTransform(itemData->randomTransformation);

    obiekty[jestObiektow++] = nowy;
    //qDebug() << obiekty[jestObiektow-1]->qDirection[3];

    modified = true;
    nowy->setModified();
    return nowy;
}

bool Tile::saveEmpty(int nx, int nz) {
    if (!Game::writeEnabled)
        return false;
    QString sh;
    QString path;
    path = Game::root + "/ROUTES/" + Game::route + "/WORLD/w" + getNameXY(nx) + "" + getNameXY(nz) + ".w";
    path = ContentPath::normalize(path);
    qDebug() << path;
    QFile file(path);
    if(file.exists()) return true;
    
    if(!file.open(QIODevice::WriteOnly | QIODevice::Text)){
        qDebug() << "Error creating empty W file " << path;
        return false;
    }
    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf16);
    out.setGenerateByteOrderMark(true);
    out << "SIMISA@@@@@@@@@@JINX0w0t______\n";
    out << "\n";
    out << "Tr_Worldfile (\n";
    out << ")";

    out.flush();
    const bool saved = out.status() == QTextStream::Ok
            && file.error() == QFile::NoError;
    file.close();
    return saved && file.error() == QFile::NoError;
}

void Tile::saveToStream(QTextStream &out){
    out << "Tr_Worldfile (\n";

    for(int i = 0; i < this->jestObiektow; i++){
        if(obiekty[i] == NULL) continue;
        if(!obiekty[i]->loaded) continue;
        this->obiekty[i]->save(&out);
    }
    
    out << ")";
}

bool Tile::save() {
    if (worldBinaryLoadState != BinaryLoadState::Complete) {
        qWarning() << "Refusing to overwrite an incomplete binary W file for tile" << x << z;
        return false;
    }
    const bool deleteViewDbSpheres =
            Settings::boolean("core.editing.deleteViewDbSpheres");
    const bool sortTileObjects =
            Settings::boolean("core.editing.sortTileObjects");
    QString sh;
    QString path;
    path = Game::root + "/ROUTES/" + Game::route + "/WORLD/w" + getNameXY(x) + "" + getNameXY(-z) + ".w";
    path = ContentPath::normalize(path);
    qDebug() << path;
    QFile file(path);
    
    if(!file.open(QIODevice::WriteOnly | QIODevice::Text)){
        qDebug() << "Error saving W file " << path;
        return false;
    }
    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf16);
    out.setGenerateByteOrderMark(true);
    out << "SIMISA@@@@@@@@@@JINX0w0t______\n";
    out << "\n";
    out << "Tr_Worldfile (\n";

    QString offset = "";
    if(!deleteViewDbSpheres && this->vDbIdCount > 0){
        out << "	VDbIdCount ( "<<this->vDbIdCount<<" )\n";
        for(int i = 0; i < this->viewDbSphere.size(); i++){
            this->viewDbSphere[i].save(&out, offset + "	");
        }
    }

    if(!sortTileObjects){
        for(int i = 0; i < this->jestObiektow; i++){
            if(obiekty[i] == NULL) continue;
            if(this->obiekty[i]->isSoundItem()) continue;
                this->obiekty[i]->save(&out);
        }
    } else {
        int count = 0;
        for(int iLevel = -15; iLevel < Game::currentRoute->trk->tsreMaxStaticDetailLevel+1; iLevel++){
            // get current level count;
            count = 0;
            if( iLevel > 0 ){
                for(int i = 0; i < this->jestObiektow; i++){
                    if(obiekty[i] == NULL) continue;
                    if(this->obiekty[i]->isSoundItem()) continue;
                    if(this->obiekty[i]->getCurrentDetailLevel() == iLevel)
                        count++;
                }
                if( count > 0 ){
                    out << "	Tr_Watermark ( "<<iLevel<<" )\n";
                }
            }
            // save current level objects;
            for(int i = 0; i < this->jestObiektow; i++){
                if(obiekty[i] == NULL) continue;
                if(this->obiekty[i]->isSoundItem()) continue;
                if(this->obiekty[i]->getCurrentDetailLevel() == iLevel)
                    this->obiekty[i]->save(&out);
            }
        }
    }
    out << ")";
 
    // optional, as QFile destructor will already do it:
    file.close(); 
    return saveWS();
}

bool Tile::saveWS() {
    if (soundBinaryLoadState != BinaryLoadState::Complete) {
        qWarning() << "Refusing to overwrite an incomplete binary WS file for tile" << x << z;
        return false;
    }
    QString path;
    
    path = Game::root + "/ROUTES/" + Game::route + "/WORLD/w" + getNameXY(x) + "" + getNameXY(-z) + ".ws";
    path = ContentPath::normalize(path);
    qDebug() << path;
    QFile file(path);
    
    int countWS = 0;
    for(int i = 0; i < this->jestObiektow; i++){
        if(obiekty[i] == NULL) continue;
        if(this->obiekty[i]->isSoundItem() && this->obiekty[i]->loaded) countWS++;
    }
    qDebug() << countWS;
    if(countWS == 0){
        qDebug() << "delete ws file if exist";
        if (!file.exists())
            return true;
        if (!file.remove()) {
            qWarning() << "Error deleting empty WS file " << path;
            return false;
        }
        return true;
    }
    
    if(!file.open(QIODevice::WriteOnly | QIODevice::Text)){
        qDebug() << "Error saving WS file " << path;
        return false;
    }   
    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf16);
    out.setGenerateByteOrderMark(true);
    out << "SIMISA@@@@@@@@@@JINX0W0t______\n";
    out << "\n";
    out << "Tr_Worldsoundfile (\n";
    for(int i = 0; i < this->jestObiektow; i++){
        if(obiekty[i] == NULL) continue;
        if(!this->obiekty[i]->isSoundItem()) continue;
            this->obiekty[i]->save(&out);
    }
    out << ")";
 
    file.close();
    return true;
}

bool Tile::isModified(){
    bool value = this->modified;
    
    if(value == false)
        for (int i = 0; i < jestObiektow; i++) {
            if(obiekty[i] == NULL) continue;
            if(obiekty[i]->modified)
                return true;
            }
    
    return value;
}


void Tile::setModified(bool value){
    this->modified = value;
    
    if(value == false){
        for (int i = 0; i < jestObiektow; i++) {
            if(obiekty[i] == NULL) continue;
            obiekty[i]->modified = false;
        }
    }
}

void Tile::fillWorldObjectsByTrackItemId(QVector<WorldObj*>& objects, int tdbId, int id){
    for (int i = 0; i < jestObiektow; i++) {
        if(obiekty[i] == NULL) continue;
        
        if(obiekty[i]->containsTrackItem(tdbId, id))
            objects.push_back(obiekty[i]);
    }
}

void Tile::fillWorldObjectsByTrackItemIds(QHash<int,QVector<WorldObj*> > &objects, int tdbId){
    for (int i = 0; i < jestObiektow; i++) {
        if(obiekty[i] == NULL) continue;
        
        QVector<int> ids;
        obiekty[i]->getTrackItemIds(ids, tdbId);
        foreach(int i, ids){
            objects[i].push_back(obiekty[i]);
        }
    }
}

void Tile::findSimilar(WorldObj* obj, GroupObj* group){
    for (int i = 0; i < jestObiektow; i++) {
        if(obiekty[i] == NULL) continue;
        if (obiekty[i]->loaded)
            if(obiekty[i]->isSimilar(obj))
                group->addObject(obiekty[i]);
    }
}

void Tile::updateTerrainObjects(){
    for (int i = 0; i < jestObiektow; i++) {
        if(obiekty[i] == NULL) continue;
        if (obiekty[i]->loaded)
            if(obiekty[i]->typeID == WorldObj::forest || obiekty[i]->typeID == WorldObj::transfer)
               obiekty[i]->deleteVBO();
    }
}

float Tile::getNearestSnapablePosition(float* pos, float *quat, int uid){
    QVector<float> points;
    for (int i = 0; i < jestObiektow; i++) {
        if(obiekty[i] == NULL) continue;
        if (obiekty[i]->loaded && obiekty[i]->snapable) {
            obiekty[i]->insertSnapablePoints(points);                
        }
    }
    float distance = 9999;
    float t;
    float tpos[3];
    float tquat[4];
    int nrp = -1;
    for (int i = 0, j = 0; i < points.size(); i+=11, j++){
        if(points[i+10] == uid) continue;
        //qDebug() << points[i+3] << points[i+4] << points[i+5];
        t = Vec3::dist(pos, (float*)&points[i+3]);
        //qDebug() << t;
        if(t < distance){
            distance = t;
            nrp = j%2;
            Vec3::copy(tpos, (float*)&points[i+3]);
            //Vec3::add(tpos, tpos, (float*)&points[i]);
            //if(j%2 == 0)
            //    Vec3::sub(tpos, tpos, (float*)&points[i+11]);
            //else
            //    Vec3::sub(tpos, tpos, (float*)&points[i-11]);
            Quat::copy(tquat, (float*)&points[i+6]);
        }
    }
    if(distance < Game::snapableRadius){
        Vec3::copy(pos, tpos);
        if(quat != NULL)
            Quat::copy(quat, tquat);
        if(quat != NULL)
            Quat::copy(quat, tquat);
    }
    return nrp;
}

void Tile::updateSim(float deltaTime){
    if (loaded != 1) return;
    for (int i = 0; i < jestObiektow; i++) {
        if(obiekty[i] == NULL) continue;
        if (obiekty[i]->loaded) {
            obiekty[i]->updateSim(deltaTime);
        }
    }
}

// What an object contributes to the signatures of cached maps (task
// renderer 37): its identity, tile, place and last change; computed
// again only after an edit (a change stamped).
static quint64 objectSignature(WorldObj &obj, int tileX, int tileZ){
    if (obj.signatureFor == obj.changedAt)
        return obj.signatureHash;
    quint64 hash = quint64(reinterpret_cast<quintptr>(&obj)) ^ (quint64(quint32(tileX)) << 32) ^ quint32(tileZ);
    const auto mix = [&hash](quint64 value){
        hash ^= value + 0x9e3779b97f4a7c15ULL + (hash << 6) + (hash >> 2);
        hash ^= hash >> 31;
        hash *= 0xbf58476d1ce4e5b9ULL;
    };
    for (float f : obj.position){ quint32 bits; std::memcpy(&bits, &f, 4); mix(bits); }
    for (float f : obj.qDirection){ quint32 bits; std::memcpy(&bits, &f, 4); mix(bits); }
    mix(quint64(obj.changedAt));
    obj.signatureHash = hash ^ (hash >> 29);
    obj.signatureFor = obj.changedAt;
    return obj.signatureHash;
}

void Tile::pushRenderItems(RenderQueue &queue, float* playerT, float* playerW, float* target, float fov, int renderMode){
    if (loaded != 1) return;
    const qint64 now = WorldObj::clock();
    quint32 selectionId = 0;
    float lodx, lodz, lod;
    // TSRE_OBJECT_DISTANCE=<m>: objects gathered only to this distance, the
    // views' far planes, terrain and water as before (renderer task 55: the
    // main view's objects beyond 1,024 m, the distant cells' upper bound;
    // the cube, the reflection and the shadows reach less); read once.
    static const float objectDistance = [] {
        bool ok = false;
        const float metres = qEnvironmentVariable("TSRE_OBJECT_DISTANCE").toFloat(&ok);
        return ok && metres > 0.0f ? metres : 0.0f;
    }();
    const float objectFar = objectDistance > 0.0f ? std::min(objectDistance, Game::objectLod) : Game::objectLod;

    const auto push = [&](int i, WorldObj *obj) {
        if (obj->loaded) {
            // What the cached maps hold (task 37): every loaded object, in
            // range or not, drawn or not, so only edits, additions, deletions
            // and loaded tiles change the sums, not the camera moving or
            // turning; an object being edited stays out of the shadow sum
            // until it settles.
            const quint64 signature = objectSignature(*obj, x, z);
            queue.addSceneSignature(signature);
            if (!obj->recentlyChanged(now) && obj->castsShadows()) {
                queue.addShadowSignature(signature);
                // Its place for the lamps' maps (task renderer 46); the
                // shape's size once loaded, 50 m before.
                queue.addShadowObject(signature, float((x - playerT[0]) * 2048) + obj->position[0], obj->position[1],
                                      float((z - playerT[1]) * 2048) + obj->position[2],
                                      obj->size > 0.0f ? obj->size : 50.0f);
            }
            lodx = (x - playerT[0])*2048 + obj->position[0] - playerW[0];
            lodz = (z - playerT[1])*2048 + obj->position[2] - playerW[2];
            //console.log(this.x);
            lod = (float) sqrt(lodx * lodx + lodz * lodz);
            if (lod < objectFar || obj->isInternalLodControl()) {
                // Its shape drawn by its world cell in the main view too
                // (renderer task 55, TSRE_CELL_MAIN): its lights alone, or
                // its partly transparent blended parts as well. Picking
                // draws every object.
                const bool cellFar = obj->cellFar != WorldObj::CellFarNone
                        && renderMode != RenderQueue::RENDER_SELECTION;
                if (cellFar && obj->cellFar == WorldObj::CellFarLights) {
                    queue.pushTransform();
                    obj->pushCellLights(queue, lod, lodx, lodz, playerW);
                    queue.popTransform();
                    return;
                }
                queue.pushTransform();
                //obiekty[i]->render(gluu, lod, x-playerT[0]*2048, z-playerT[1]*2048);
                if (renderMode == RenderQueue::RENDER_SELECTION) {
                    selectionId = SelectionIdCodec::worldObject(
                                x - static_cast<int>(playerT[0]),
                                z - static_cast<int>(playerT[1]), i);
                }
                queue.setShadowCasting(obj->castsShadows());
                // Animated objects and objects being edited cast on top of
                // the cached shadow maps (task 37); objects being edited until
                // they settle into the cache (two cache redraws per edit, none
                // while dragged), and they stay roofs in the sky enclosure.
                queue.setShadowDynamic(obj->recentlyChanged(now));
                queue.setAnimated(obj->animates());
                // Its moving parts' last-frame matrices (task renderer 38).
                queue.setMotionOwner(obj->animates() ? obj : nullptr);
                // Drawn by its ready world cell in the views that draw
                // cells (renderer task 55).
                queue.setCellBaked(obj->cellBaked);
                queue.setBlendedOnly(cellFar);
                obj->pushRenderItems(queue, lod, lodx, lodz, playerW, target, fov, selectionId);
                queue.setBlendedOnly(false);
                queue.setCellBaked(false);
                queue.setShadowCasting(true);
                queue.setShadowDynamic(false);
                queue.setAnimated(false);
                queue.setMotionOwner(nullptr);
                queue.popTransform();
            }
        }
    };
    // Transfers first within this tile, the other objects after them, each
    // in index order (picking takes the index). One lookup an object: the
    // others wait in a list (two passes over the indices cost 0.3 ms a frame
    // at Prudnik's freight station, 8,600 objects).
    static std::vector<std::pair<int, WorldObj *>> others;
    others.clear();
    for (int i = 0; i < jestObiektow; i++) {
        const auto found = obiekty.find(i);
        if (found == obiekty.end() || !found->second) continue;
        if (found->second->typeID == WorldObj::transfer)
            push(i, found->second);
        else
            others.emplace_back(i, found->second);
    }
    for (const auto &other : others)
        push(other.first, other.second);
}

/*
Tile.prototype.getObjHash = function(UiD) {
    for(int objK : obiekty.keySet()){
     Obj o = obiekty.get(objK);
     if( o==null || !o.loaded) continue;
     if(o.UiD == UiD) return objK;
     }
    return 0;
};
 */
