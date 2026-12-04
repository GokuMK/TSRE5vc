/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef WORLDTILELOADER_H
#define WORLDTILELOADER_H

#include <QHash>
#include <QMutex>
#include <QString>
#include <QVector>
#include <QWaitCondition>
#include <memory>

class QThreadPool;
class Tile;

// World tiles read on a worker (task world tile-streaming): a tile's W and
// WS files read and parsed into its objects' state (Tile::read), which
// touches nothing shared; the route makes the objects on the main thread
// (Tile::adopt). Called from the main thread; the jobs run on a pool of its
// own (QThreadPool: Qt's threads, the MinGW rule).
class WorldTileLoader {
public:
    WorldTileLoader();
    // Drops the queued jobs, waits for the running ones, frees what they read.
    ~WorldTileLoader();

    // Starts reading a tile unless it is already on its way (queued, being
    // read or read); higher priorities first. The paths are the route's
    // (Tile::filePath), taken on the main thread.
    void request(int x, int z, const QString &worldPath, const QString &soundPath, int priority);
    bool contains(int x, int z) const;
    // A read tile, the first done; the caller owns it. NULL for none.
    Tile *takeRead();
    // This tile now: read here when still queued, waited for while being
    // read; the caller owns it. NULL when it was not asked for.
    Tile *takeNow(int x, int z);
    // Tiles asked for and not taken.
    int pending() const;
    // Drops the queued jobs, waits for the running ones, frees what was read.
    void clear();

private:
    struct Job;
    void run(const std::shared_ptr<Job> &job);
    QThreadPool *pool;
    mutable QMutex mutex;
    QWaitCondition done;
    QHash<int, std::shared_ptr<Job>> jobs;
    // The keys of the jobs read, in the order they were.
    QVector<int> readOrder;
};

#endif
