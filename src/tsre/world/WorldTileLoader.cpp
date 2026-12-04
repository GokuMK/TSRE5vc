/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include "WorldTileLoader.h"
#include <tsre/world/Tile.h>
#include <QThreadPool>

struct WorldTileLoader::Job {
    enum State { Queued, Reading, Read, Taken };
    int x = 0;
    int z = 0;
    QString worldPath;
    QString soundPath;
    State state = Queued;
    Tile *result = nullptr;
};

namespace {
int keyOf(int x, int z) {
    return x * 10000 + z;
}
}

WorldTileLoader::WorldTileLoader() : pool(new QThreadPool()) {
    // Two: a heavy tile's parse takes tens of ms; files are small.
    pool->setMaxThreadCount(2);
}

WorldTileLoader::~WorldTileLoader() {
    clear();
    delete pool;
}

void WorldTileLoader::request(int x, int z, const QString &worldPath, const QString &soundPath, int priority) {
    const int key = keyOf(x, z);
    std::shared_ptr<Job> job;
    {
        QMutexLocker lock(&mutex);
        if (jobs.contains(key))
            return;
        job = std::make_shared<Job>();
        job->x = x;
        job->z = z;
        job->worldPath = worldPath;
        job->soundPath = soundPath;
        jobs.insert(key, job);
    }
    pool->start([this, job]() { run(job); }, priority);
}

void WorldTileLoader::run(const std::shared_ptr<Job> &job) {
    {
        QMutexLocker lock(&mutex);
        if (job->state != Job::Queued)
            return;
        job->state = Job::Reading;
    }
    Tile *tile = Tile::read(job->x, job->z, job->worldPath, job->soundPath);
    QMutexLocker lock(&mutex);
    if (job->state == Job::Taken) {
        // Cleared while it read.
        Tile::discard(tile);
        return;
    }
    job->result = tile;
    job->state = Job::Read;
    readOrder.append(keyOf(job->x, job->z));
    done.wakeAll();
}

bool WorldTileLoader::contains(int x, int z) const {
    QMutexLocker lock(&mutex);
    return jobs.contains(keyOf(x, z));
}

Tile *WorldTileLoader::takeRead() {
    QMutexLocker lock(&mutex);
    if (readOrder.isEmpty())
        return nullptr;
    const int key = readOrder.takeFirst();
    std::shared_ptr<Job> job = jobs.take(key);
    if (!job)
        return nullptr;
    job->state = Job::Taken;
    return job->result;
}

Tile *WorldTileLoader::takeNow(int x, int z) {
    const int key = keyOf(x, z);
    QMutexLocker lock(&mutex);
    std::shared_ptr<Job> job = jobs.value(key);
    if (!job)
        return nullptr;
    if (job->state == Job::Queued) {
        // Read here: the pool skips it when it comes to it.
        job->state = Job::Taken;
        jobs.remove(key);
        lock.unlock();
        return Tile::read(job->x, job->z, job->worldPath, job->soundPath);
    }
    while (job->state == Job::Reading)
        done.wait(&mutex);
    jobs.remove(key);
    readOrder.removeOne(key);
    job->state = Job::Taken;
    return job->result;
}

int WorldTileLoader::pending() const {
    QMutexLocker lock(&mutex);
    return jobs.size();
}

void WorldTileLoader::clear() {
    {
        QMutexLocker lock(&mutex);
        for (const std::shared_ptr<Job> &job : jobs) {
            if (job->state == Job::Read)
                Tile::discard(job->result);
            job->result = nullptr;
            // Queued ones skip themselves, those reading discard what they read.
            job->state = Job::Taken;
        }
        jobs.clear();
        readOrder.clear();
    }
    pool->clear();
    pool->waitForDone();
}
