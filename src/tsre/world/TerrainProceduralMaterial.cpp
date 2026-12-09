#include "Terrain.h"
#include <tsre/fileFunctions/RouteFiles.h>
#include "TerrainSeason.h"
#include "ScopedBakeTFile.h"
#include "TerrainMaterialMap.h"
#include "TerrainMaterialSource.h"
#include "TerrainMaterialLibrary.h"
#include "TerrainMeshBackend.h"
#include <tsre/Game.h>
#include <tsre/fileFunctions/ContentPath.h>
#include <tsre/Undo.h>
#include <tsre/UndoBuffer.h>
#include <tsre/texture/Brush.h>
#include <tsre/texture/Texture.h>
#include <tsre/texture/TexLib.h>
#include <tsre/texture/AceLib.h>
#include <tsre/texture/DdsLib.h>
#include <tsre/renderer/RenderContext.h>
#include <tsre/renderer/rhi/RhiTextures.h>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QMessageBox>
#include <QUuid>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLExtraFunctions>
#include <QImage>
#include <QVector3D>
#include <QPointer>
#include <QScopedValueRollback>
#include <QThreadPool>
#include <QRunnable>
#include <atomic>
#include <algorithm>
#include <cstring>
#include <cmath>
#include <limits>
#include <future>

namespace {
struct PatchMaterialState { quint32 shader; TerrainFile::PatchUv uv; };
using PatchMaterialSnapshot=std::vector<std::vector<PatchMaterialState>>;
PatchMaterialSnapshot capturePatchMaterials(const TFile &file) {
    PatchMaterialSnapshot result;
    for (const auto &set:file.patchSets) {
        result.emplace_back(); result.back().reserve(set.patches.size());
        for (const auto &p:set.patches) result.back().push_back({p.shaderIndex,p.uv});
    }
    return result;
}
void restorePatchMaterials(TFile &file,const PatchMaterialSnapshot &snapshot) {
    for (size_t s=0;s<file.patchSets.size() && s<snapshot.size();++s)
        for (size_t p=0;p<file.patchSets[s].patches.size() && p<snapshot[s].size();++p) {
            file.patchSets[s].patches[p].shaderIndex=snapshot[s][p].shader;
            file.patchSets[s].patches[p].uv=snapshot[s][p].uv;
        }
}
// Dedicated pool: do not consume the normal ACE/DDS loader's thread budget.
constexpr int WorkerLimit = 4;
constexpr int OutstandingLimit = 4;
constexpr int UploadLimit = 2;
constexpr qint64 UploadBudgetNs = 2000000;
constexpr int RecipeLimit = 16;
constexpr qint64 RecipeBudgetNs = 2000000;
std::atomic<int> activeWorkers{0}, peakWorkers{0}, outstandingJobs{0};
std::atomic<int> miniatureJobs{0}, miniatureInFlight{0};
int uploadsThisFrame=0, recipesThisFrame=0, publishedJobs=0, discardedJobs=0;
qint64 uploadNsThisFrame=0, recipeNsThisFrame=0;
QVector<std::weak_ptr<TerrainProceduralState>> proceduralStates;
QThreadPool &materialPool() {
    static QThreadPool pool;
    static const bool configured = [] { pool.setMaxThreadCount(WorkerLimit); return true; }();
    Q_UNUSED(configured);
    return pool;
}
struct Material;
struct MaterialJob {
    std::atomic<bool> cancelled{false}, done{false};
    QImage rgb;
    QImage miniature;
    QByteArray blocks;
    QString outputKey;
    bool bc1=false, privateEdit=false;
    ~MaterialJob() { --outstandingJobs; }
};
// Separate edit queue: one latest request per patch, not one request per stroke.
// Submitted jobs use the same four-worker pool as background generation.
struct MiniatureJob {
    QImage rgb, miniature;
    QString outputKey;
    std::weak_ptr<Material> target;
    int side=0;
    bool started=false;
    std::atomic<bool> cancelled{false}, done{false};
    std::promise<void> completed;
    std::future<void> completion=completed.get_future();
    MiniatureJob() { ++miniatureJobs; }
    ~MiniatureJob() { --miniatureJobs; }
};
struct PendingTextureDelete { QPointer<QOpenGLContextGroup> group; unsigned int id; };
QVector<PendingTextureDelete> pendingDeletes;
QHash<int,QPointer<QOpenGLContextGroup>> textureGroups;
void flushTextureDeletes() {
    if (pendingDeletes.isEmpty()) return;
    auto *context=QOpenGLContext::currentContext();
    for (auto it=pendingDeletes.begin(); it!=pendingDeletes.end();) {
        if (it->group.isNull()) it=pendingDeletes.erase(it); // Context destruction already freed it.
        else if (context && context->shareGroup()==it->group) {
            context->functions()->glDeleteTextures(1,&it->id);
            it=pendingDeletes.erase(it);
        } else ++it;
    }
}
bool profileEnabled() { static const bool on = qEnvironmentVariableIntValue("TSRE_TERRAIN_MATERIAL_PROFILE") != 0; return on; }
bool useBC1() { static const bool on = !qEnvironmentVariableIsSet("TSRE_TERRAIN_MATERIAL_RGB"); return on; }
QString shaderKey(const TFile &file, int id) {
    const auto source=TerrainMaterialSource::capture(file,id);
    return source ? source->key() : QString();
}
QString primaryName(const TFile &file, int id) {
    return file.textureName(id);
}
QString sourceName(const TFile &file, int id) {
    if (!file.materialUidMapPresent) return primaryName(file,id);
    if (!file.materialUidMapValid) return {};
    const auto material=TerrainMaterialLibrary::current()->find(file.materialUids.value(id));
    return material ? material->texture : QString();
}
QString sourceKey(const TFile &file, int id) {
    return file.materialUidMapPresent ? sourceName(file,id) : shaderKey(file,id);
}
QString sourceRenderKey(const TFile &file,int id) {
    if (!file.materialUidMapPresent) return shaderKey(file,id);
    if (!file.materialUidMapValid) return {};
    const auto material=TerrainMaterialLibrary::current()->find(file.materialUids.value(id));
    return material ? material->texture+'\n'+material->detailTexture+'\n'
                      +QString::number(material->detailScale,'g',9) : QString();
}
QList<int> sourceSlots(const TFile &file) {
    if (file.materialUidMapPresent) return file.materialUids.keys();
    QList<int> ids;
    for (int i=1;i<file.materialCount();++i) ids.push_back(i);
    return ids;
}
QString bakeOptionsKey(int patches,const QString &variant,int mapSide) {
    QByteArray bytes; QDataStream out(&bytes,QIODevice::WriteOnly);
    out << variant << mapSide << TerrainMaterialMap::BakedSide << TerrainMaterialMap::OutputSide
        << TerrainMaterialMap::SamplingMode << qint32(TerrainMaterialMap::BakeSamplingMode)
        << patches << qint32(AceEncoding::Dxt1);
    return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
}
QString bakeSourcesKey(const TFile &file,const QString &directory,const QString &variant) {
    QByteArray bytes;QDataStream out(&bytes,QIODevice::WriteOnly);
    for (int id : sourceSlots(file)) {
        if (file.materialUidMapPresent) out << id;
        out << sourceKey(file,id);
        QString path=TerrainSeason::resolve(directory,variant,sourceName(file,id),false);
        const QFileInfo source(path);
        out << path << source.exists() << source.size() << source.lastModified().toMSecsSinceEpoch();
    }
    return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
}
QString bakeSettingsKey(const TFile &file,const QString &directory,int patches,const QString &variant,int mapSide) {
    return QString::fromLatin1(QCryptographicHash::hash((bakeOptionsKey(patches,variant,mapSide)
            +bakeSourcesKey(file,directory,variant)).toUtf8(),QCryptographicHash::Sha256).toHex());
}
QString storedBakeSettings(const QString &marker) {
    const auto parts=marker.split(':');
    return parts.size()==4 && (parts[1]=="unchecked" || parts[1]=="checked")
            && parts[2].size()==64 ? parts[2] : QString();
}
QString storedBakeValidation(const QString &marker) {
    const auto parts=marker.split(':');
    if (parts.size()==4 && parts[1]=="checked" && parts[3].size()==64) return "v1:"+parts[3];
    return parts.size()==2 && parts[1].size()==64 ? marker : QString(); // Old v1 signatures.
}
QImage loadBakeImage(const QString &path) {
    Texture texture(path);
    AceLoadOptions options; options.cpuPixels=true; options.stageMipmaps=false;
    QString error;
    AceLib::load(path,texture,options,error);
    QImage image;
    if (texture.loaded && texture.decodeToCpu() && texture.imageData && texture.bytesPerPixel==3
            && texture.width>0 && texture.width==texture.height)
        image=QImage(texture.imageData,texture.width,texture.height,texture.width*3,QImage::Format_RGB888).copy();
    delete[] texture.imageData; texture.imageData=nullptr;
    return image;
}
bool loadSource(const QString &directory, const QString &filename, QImage &image, QString &error,
                const QString &variant) {
    const QString path = TerrainSeason::resolve(directory,variant,filename);
    if (path.isEmpty()) { error="Missing procedural source: "+filename+" ("+variant+")";return false; }
    Texture texture(path);
    if (path.endsWith(".ace", Qt::CaseInsensitive)) {
        AceLoadOptions options; options.cpuPixels=true; options.stageMipmaps=false;
        AceLib::load(path,texture,options,error);
    }
    else if (path.endsWith(".dds", Qt::CaseInsensitive)) { DdsLib loader; loader.texture=&texture; loader.run(); }
    else image = QImage(path);
    if (texture.loaded) texture.decodeToCpu(); // No GL upload/readback for sources.
    if (texture.loaded && texture.imageData && (texture.bytesPerPixel == 3 || texture.bytesPerPixel == 4)) {
        image = QImage(texture.imageData, texture.width, texture.height, texture.width*texture.bytesPerPixel,
                       texture.bytesPerPixel == 3 ? QImage::Format_RGB888 : QImage::Format_RGBA8888).copy();
    }
    delete[] texture.imageData;
    if (image.isNull()) { error = "Cannot decode procedural source texture: " + path; return false; }
    image = image.scaled(TerrainMaterialMap::OutputSide, TerrainMaterialMap::OutputSide,
                         Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB888);
    return true;
}
// TexLib retains its existing API. Each Material owns one library reference;
// patches/cache share the Material, not additional untracked texture references.
struct Material {
    int textureId = -1;
    QImage miniature; // Reduced CPU image; independent of uploaded Texture pixels.
    QImage pendingImage; // Only until the edit worker has reduced/hashed this version.
    QString outputKey;
    bool privateEdit = false;
    bool immediateUpload = false; // Interactive edits bypass automatic streaming budgets.
    ~Material() {
        auto it = TexLib::mtex.find(textureId);
        if (it == TexLib::mtex.end() || !it->second) return;
        Texture *t = it->second;
        if (--t->ref > 0) return;
        const auto group=textureGroups.take(textureId);
        if (t->tex && t->tex[0] && RenderContext::rhi()) {
            RhiTextures::release(t->tex[0]);
        } else if (t->tex && !group.isNull()) {
            pendingDeletes.push_back({group,t->tex[0]});
            flushTextureDeletes();
        }
        delete[] t->tex;
        delete[] t->imageData;
        delete t;
        TexLib::mtex.erase(it);
    }
};
using MaterialPtr = std::shared_ptr<Material>;

int registerOutput(const QImage &rgb, bool privateEdit) {
    QElapsedTimer timer; timer.start();
    const QString key = privateEdit ? "terrain-proc:private:" + QUuid::createUuid().toString()
                                    : TerrainMaterialMap::textureKey(rgb,useBC1());
    const qint64 hashNs = timer.nsecsElapsed();
    if (!privateEdit) {
        const int existing = TexLib::getTex(key);
        if (existing >= 0) return existing;
    }
    auto *texture = new Texture(key);
    texture->width = rgb.width(); texture->height = rgb.height();
    texture->bpp = 24; texture->bytesPerPixel = 3; texture->type = GL_RGB;
    texture->typk = 0; texture->imageSize = rgb.width()*rgb.height()*3;
    texture->compressed = 0; texture->loaded = true;
    timer.restart();
    if (useBC1()) {
        texture->compressedData = TerrainMaterialMap::encodeBC1(rgb);
        texture->compressedGLFormat = 0x83F0; // GL_COMPRESSED_RGB_S3TC_DXT1_EXT
    } else {
        texture->imageData = new unsigned char[texture->imageSize];
        for (int y=0; y<rgb.height(); ++y) memcpy(texture->imageData+y*rgb.width()*3, rgb.constScanLine(y), rgb.width()*3);
    }
    if (profileEnabled()) qInfo() << "Terrain material hash ms" << hashNs/1e6 << "encode/copy ms" << timer.nsecsElapsed()/1e6;
    return TexLib::addTex(texture);
}
MaterialPtr makeMaterial(const QImage &rgb, bool privateEdit) {
    auto result = std::make_shared<Material>();
    result->privateEdit = privateEdit;
    result->textureId = registerOutput(rgb,privateEdit);
    return result;
}
// Only the owning/UI thread touches TexLib. Workers already computed both the
// content hash and compression; collecting a result must not repeat that work.
MaterialPtr registerJob(const MaterialJob &job) {
    auto material=std::make_shared<Material>();
    material->miniature=job.miniature;
    material->outputKey=job.outputKey;
    material->privateEdit=job.privateEdit;
    if (!job.privateEdit) {
        material->textureId=TexLib::getTex(job.outputKey);
        if (material->textureId>=0) return material;
    }
    const QString key=job.privateEdit ? "terrain-proc:private:"+QUuid::createUuid().toString() : job.outputKey;
    auto *texture=new Texture(key);
    texture->width=job.rgb.width(); texture->height=job.rgb.height();
    texture->bpp=24; texture->bytesPerPixel=3; texture->type=GL_RGB;
    texture->typk=0; texture->imageSize=texture->width*texture->height*3;
    texture->compressed=0; texture->loaded=true;
    if (job.bc1) {
        texture->compressedData=job.blocks;
        texture->compressedGLFormat=0x83F0;
    } else {
        texture->imageData=new unsigned char[texture->imageSize];
        for(int y=0;y<texture->height;++y)
            memcpy(texture->imageData+y*texture->width*3,job.rgb.constScanLine(y),texture->width*3);
    }
    material->textureId=TexLib::addTex(texture);
    return material;
}
MaterialPtr shareMaterial(const MaterialPtr &material) {
    if (!material || !material->privateEdit || material->outputKey.isEmpty()) return material;
    const int existing=TexLib::getTex(material->outputKey);
    if (existing>=0 && existing!=material->textureId) {
        auto shared=std::make_shared<Material>(); // Owns getTex's acquired reference.
        shared->textureId=existing;
        shared->outputKey=material->outputKey;
        shared->miniature=material->miniature;
        // If the identical texture has not been uploaded yet, do not expose a
        // fallback while it waits behind the automatic upload budget.
        shared->immediateUpload=true;
        return shared;
    }
    auto texture=TexLib::mtex.find(material->textureId);
    if (texture==TexLib::mtex.end() || !texture->second) return material;
    if (existing==material->textureId) --texture->second->ref;
    else {
        texture->second->hashid.clear();
        texture->second->hashid.push_back(material->outputKey);
    }
    // Unique output: publish its content identity without replacing CPU/GPU data.
    material->privateEdit=false;
    return material;
}
void reportToolError(const QString &error) {
    // At most once for identical repeated mouse-move failures; no modal dialog per stamp.
    static QString last;
    if (error == last) return;
    last = error;
    qWarning().noquote() << error;
    QMessageBox::warning(nullptr,
        //% "Experimental procedural terrain"
        qtTrId("tsre.world.terrain.procedural.material.dialog.title.experimental.procedural.terrain"), error);
}
}

static int uploadProceduralOutput(const MaterialPtr &material, bool background, bool mipmaps=false);

struct TerrainProceduralState {
    quint64 libraryRevision=0;
    QMap<int,QString> resolvedSources;
    bool libraryCanRecover=false;
    void rememberLibrary(const TFile &file) {
        if (!file.materialUidMapPresent) return;
        libraryRevision=TerrainMaterialLibrary::current()->revision();
        resolvedSources.clear();
        for (int id : sourceIds) resolvedSources[id]=sourceRenderKey(file,id);
    }
    TerrainMaterialMap map;
    QHash<int,QImage> sources;
    QHash<QByteArray,MaterialPtr> cache;
    QVector<MaterialPtr> patches;
    QSet<int> sourceIds;
    QSet<int> editedPatches;
    QVector<QByteArray> patchKeys;
    QVector<QByteArray> recipeKeys; // Native recipe hashes survive GPU/cache eviction.
    QSet<QByteArray> failedRecipes;
    QHash<QByteArray,std::shared_ptr<MaterialJob>> pending;
    QHash<int,std::shared_ptr<MiniatureJob>> miniatureQueue;
    QByteArray prefetchBakeKey;
    QString prefetchBakePath;
    QString error;
    bool ready = false;
    bool changed = false;
    bool bakeAvailable = false, bakeCurrent = false, nearCamera = true;
    // The saved bake shows the tile's material map as saved, though maybe
    // made with other bake settings or sources (bakeCurrent false then): a
    // static texture all the same, what switching to static textures takes.
    bool bakeShowsMap = false;
    bool detailViewValid=false;
    double detailCameraX=0, detailCameraZ=0;
    bool fullBakeRequired=true;
    QString bakeSettings, pendingBakeSettings;
    QImage bakeImage, pendingBakeImage;
    bool detailedPatch(int patch, const TerrainGridLayout &grid, double cameraX, double cameraZ, bool valid) const {
        // Keep unbaked/unsaved painting visible instead of displaying stale data.
        if (!valid || !bakeAvailable || changed) return true;
        const double size=double(grid.terrainWorldSize)/grid.patchesPerSide;
        const double dx=(grid.patchColumn(patch)+0.5)*size-cameraX;
        const double dz=(grid.patchRow(patch)+0.5)*size-cameraZ;
        const double limit=std::max(0.0f,TerrainMaterialMap::DetailDistanceMeters);
        return dx*dx+dz*dz<=limit*limit;
    }
    QString savedBakePath, backupBakePath, previousBakeInfo;
    QString loadedSourcesKey;
    quint64 previousContentRevision=0;
    QMap<QString,TFile::BakeRecord> previousSeasonalBakes;
    bool bakeWritten = false, bakeExisted = false;
    PatchMaterialSnapshot previousPatchData;
    int detailTextureId = -1;
    bool detailSourceAttempted=false;
    QString detailSourcePath;
    unsigned int gpuMapTexture=0;
    QPointer<QOpenGLContextGroup> gpuMapGroup;
    bool gpuRhi=false; // The GPU textures are RhiTextures handles.
    int gpuMapSide=0;
    QSet<int> gpuDirtyPatches;
    // Material ids present in the tile map, and the arrays built for them.
    QVector<int> gpuTileMaterials;
    QVector<int> gpuArrayMaterials;
    bool gpuArraysValid=false;
    unsigned int gpuMaterialArray=0;
    unsigned int gpuDetailArray=0;
    unsigned int gpuMaterialParams=0;
    QHash<int,int> gpuBaseTextures;
    QHash<int,int> gpuDetailTextures;
    QHash<int,float> gpuDetailScales;
    // Each material id's colour on the ground (ground cover), set with the
    // arrays: its texture's average times its detail texture's twice.
    QHash<int,QVector3D> gpuGroundColors;
    QString savedMapPath, oldMapPath, backupMapPath;
    bool mapWritten = false;
    bool rollbackMapSave() {
        // Copy back, rather than rename, so the one backup survives rollback.
        if (mapWritten && QFile::exists(savedMapPath) && !QFile::remove(savedMapPath))
            return false;
        mapWritten = false;
        if (!oldMapPath.isEmpty() && !QFile::copy(backupMapPath, oldMapPath))
            return false;
        savedMapPath.clear(); oldMapPath.clear(); backupMapPath.clear();
        return true;
    }
    ~TerrainProceduralState() {
        cancelPending();
        if (detailTextureId >= 0) TexLib::delRef(detailTextureId);
        releaseGpu();
    }
    void dropGpuTexture(unsigned int texture) {
        if (!texture) return;
        if (gpuRhi) RhiTextures::release(texture);
        else if (!gpuMapGroup.isNull()) pendingDeletes.push_back({gpuMapGroup,texture});
    }
    void releaseGpu() {
        for (unsigned int texture : {gpuMapTexture,gpuMaterialArray,gpuDetailArray,gpuMaterialParams})
            dropGpuTexture(texture);
        gpuMapTexture=0; gpuMapSide=0; gpuMapGroup.clear(); gpuRhi=false;
        gpuMaterialArray=gpuDetailArray=gpuMaterialParams=0;
        gpuTileMaterials.clear(); gpuArrayMaterials.clear(); gpuArraysValid=false;
        for (int id : gpuBaseTextures) if (id>=0) TexLib::delRef(id);
        for (int id : gpuDetailTextures) if (id>=0) TexLib::delRef(id);
        gpuBaseTextures.clear(); gpuDetailTextures.clear(); gpuDetailScales.clear();
        gpuGroundColors.clear();
        gpuDirtyPatches.clear();
    }
    void cancelPending(bool includeMiniatures=true) {
        for (const auto &job : pending) job->cancelled.store(true);
        pending.clear();
        failedRecipes.clear();
        if (includeMiniatures) {
            for (const auto &job : miniatureQueue) job->cancelled.store(true);
            miniatureQueue.clear();
        }
    }
    void collectCompleted() {
        for (auto it=pending.begin();it!=pending.end();) {
            const auto &job=it.value();
            if (!job->done.load(std::memory_order_acquire)) { ++it; continue; }
            if (job->cancelled.load() || job->rgb.isNull()) {
                ++discardedJobs;
                if (!job->cancelled.load()) {
                    failedRecipes.insert(it.key());
                    qWarning() << "Procedural material generation failed; retaining fallback";
                }
            } else {
                cache.insert(it.key(),registerJob(*job));
                if (it.key().startsWith("B:")) {
                    bakeImage=job->rgb;
                    if (bakeImage.size()!=QSize(TerrainMaterialMap::BakedSide,TerrainMaterialMap::BakedSide)) {
                        fullBakeRequired=true;bakeCurrent=false;
                    }
                }
                ++publishedJobs;
            }
            it=pending.erase(it);
        }
        serviceMiniatures();
    }
    QByteArray recipe(int patch, int count) {
        if (recipeKeys.size()!=count*count) recipeKeys.fill({},count*count);
        auto &key=recipeKeys[patch];
        if (key.isEmpty()) key=map.patchKey(patch,count);
        return key;
    }
    void queueMiniature(int patch, int count, const MaterialPtr &material) {
        auto old=miniatureQueue.find(patch);
        if (old!=miniatureQueue.end()) {
            if (old.value()->target.lock()==material) return;
            old.value()->cancelled.store(true);
            miniatureQueue.erase(old);
        }
        if (material->pendingImage.isNull()) return;
        auto job=std::make_shared<MiniatureJob>();
        job->rgb=material->pendingImage;
        job->target=material;
        job->side=count>0 && TerrainMaterialMap::BakedSide%count==0 ? TerrainMaterialMap::BakedSide/count : 0;
        miniatureQueue.insert(patch,job);
        // Do not drop work if the pool is busy. The frame pump retries it.
    }
    void serviceMiniatures() {
        for (auto it=miniatureQueue.begin();it!=miniatureQueue.end();) {
            auto job=it.value();
            auto material=job->target.lock();
            if (!material || job->cancelled.load()) {
                job->cancelled.store(true);
                it=miniatureQueue.erase(it); continue;
            }
            if (job->done.load(std::memory_order_acquire)) {
                if (!job->miniature.isNull()) {
                    material->miniature=job->miniature;
                    material->outputKey=job->outputKey;
                    material->pendingImage=QImage();
                }
                it=miniatureQueue.erase(it); continue;
            }
            // Identical fills may share a Material across several patch slots.
            if (!material->miniature.isNull() && !material->outputKey.isEmpty()) {
                job->cancelled.store(true);
                it=miniatureQueue.erase(it); continue;
            }
            if (!job->started && miniatureInFlight.load()<WorkerLimit) {
                job->started=true;
                ++miniatureInFlight;
                materialPool().start(QRunnable::create([job] {
                    const int active=++activeWorkers;
                    int peak=peakWorkers.load();
                    while(active>peak && !peakWorkers.compare_exchange_weak(peak,active)) {}
                    try {
                        if (!job->cancelled.load() && job->side>0) {
                            job->miniature=job->rgb.scaled(job->side,job->side,
                                    Qt::IgnoreAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB888);
                            if (!job->cancelled.load()) job->outputKey=TerrainMaterialMap::textureKey(job->rgb,useBC1());
                        }
                    } catch (...) { job->miniature=QImage(); }
                    --activeWorkers;
                    --miniatureInFlight;
                    job->done.store(true,std::memory_order_release);
                    job->completed.set_value();
                }),1);
            }
            ++it;
        }
    }
    void finishMiniatures() {
        // Route save remains blocking. No event processing or editing while we
        // wait; preserve final painted images instead of regenerating them.
        while (!miniatureQueue.isEmpty()) {
            serviceMiniatures();
            if (miniatureQueue.isEmpty()) break;
            std::shared_ptr<MiniatureJob> running;
            for (const auto &job : miniatureQueue) if (job->started) { running=job; break; }
            if (running) running->completion.wait();
            else materialPool().waitForDone(); // Other tiles currently own the submitted slots.
        }
    }
    void request(const QByteArray &key, int patch, int count, bool privateEdit, const QString &bakePath = {}) {
        if (pending.contains(key) || failedRecipes.contains(key)) return;
        int outstanding=outstandingJobs.load();
        do {
            if (outstanding>=OutstandingLimit) return;
        } while(!outstandingJobs.compare_exchange_weak(outstanding,outstanding+1));
        auto job=std::make_shared<MaterialJob>();
        job->bc1=bakePath.isEmpty() && useBC1(); job->privateEdit=privateEdit;
        pending.insert(key,job);
        // Implicitly shared, immutable snapshots. A later paint detaches the ID
        // array; workers never hold a Terrain, TFile, Material or GL reference.
        materialPool().start(QRunnable::create([job,
                snapshot=bakePath.isEmpty()?map:TerrainMaterialMap(),
                images=bakePath.isEmpty()?sources:QHash<int,QImage>(),
                miniatureSide=count>0 && TerrainMaterialMap::BakedSide%count==0 ? TerrainMaterialMap::BakedSide/count : 0,
                patch, count, bakePath] {
            const int active=++activeWorkers;
            int peak=peakWorkers.load();
            while(active>peak && !peakWorkers.compare_exchange_weak(peak,active)) {}
            try {
                if (!job->cancelled.load()) {
                    if (bakePath.isEmpty()) job->rgb=snapshot.generate(patch,count,images);
                    else job->rgb=loadBakeImage(bakePath);
                }
                if (!job->cancelled.load() && !job->rgb.isNull()) {
                    if (bakePath.isEmpty() && miniatureSide>0)
                        job->miniature=job->rgb.scaled(miniatureSide,miniatureSide,
                                Qt::IgnoreAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB888);
                    job->outputKey=TerrainMaterialMap::textureKey(job->rgb,job->bc1);
                    if (!bakePath.isEmpty()) job->outputKey.prepend("base-level-bake:");
                    if (job->bc1 && !job->cancelled.load()) job->blocks=TerrainMaterialMap::encodeBC1(job->rgb);
                }
            } catch (...) {
                job->rgb=QImage();
            }
            --activeWorkers;
            job->done.store(true,std::memory_order_release);
        }));
    }
    void requestBake() {
        if (!prefetchBakeKey.isEmpty() && !cache.contains(prefetchBakeKey))
            request(prefetchBakeKey,0,0,false,prefetchBakePath);
    }
    bool ensureSource(const TFile &file, int id, const QString &directory, const QString &variant) {
        if (id < 0 || id > 255 || sourceKey(file,id).isEmpty()) {
            error = QString("Missing/invalid procedural source for local ID %1 (route UiD %2)").arg(id).arg(file.materialUids.value(id)); return false;
        }
        if (sources.contains(id)) return true;
        QImage source;
        if (!loadSource(directory,sourceName(file,id),source,error,variant)) return false;
        sources.insert(id,source); return true;
    }
    void pruneCache() {
        for (auto it=cache.begin(); it!=cache.end(); ) {
            // The bake is owned by the tile cache, not individual patch slots.
            if (it.value().use_count()==1 && !it.key().startsWith("B:")) it=cache.erase(it); else ++it;
        }
    }
    MaterialPtr sharedPatch(int patch, int count, bool privateEdit = false) {
        collectCompleted();
        // Keep edited outputs private until save, but share identical fills within this tile.
        const QByteArray key = QByteArray(1, privateEdit ? 'P' : 'S') + recipe(patch,count);
        auto it = cache.constFind(key);
        if (it != cache.constEnd()) {
            queueMiniature(patch,count,it.value());
            return it.value();
        }
        const QImage image = map.generate(patch,count,sources);
        if (image.isNull()) return {};
        auto material = makeMaterial(image,privateEdit);
        material->pendingImage=image;
        cache.insert(key,material);
        queueMiniature(patch,count,material);
        return material;
    }
};

// Only authoritative material state is captured, never generated images, jobs,
// height bounds or mesh buffers. Shader IDs and UVs must survive mode changes.
struct TerrainMaterialUndo : UndoSnapshot {
    QPointer<Terrain> terrain;
    quint64 epoch = 0;
    QString root, route, name, reference, bakeInfo;
    int samples = 0, patches = 0;
    float spacing = 0;
    QVector<std::shared_ptr<const TerrainMaterialSource>> palette;
    PatchMaterialSnapshot patchMaterials;
    bool uidMapPresent=false, uidMapValid=true;
    QMap<int,quint32> uids;
    QMap<QString,TFile::BakeRecord> seasonalBakes;
    bool targetValid() const override {
        return terrain && terrain->loaded && terrain->tfile
                && terrain->proceduralUndoEpoch == epoch
                && Game::root == root && Game::route == route && terrain->name == name
                && terrain->gridLayout.sampleCount == samples
                && terrain->gridLayout.patchesPerSide == patches
                && *terrain->tfile->samples.spacing == spacing;
    }
    bool restore() override {
        if (!targetValid() || !Game::writeEnabled || !terrain->editable || Game::serverClient) return false;
        auto &t = *terrain;
        if (t.procedural && (!t.procedural->savedMapPath.isEmpty() || !t.procedural->savedBakePath.isEmpty()))
            return false; // Never discard recovery state from a failed save.
        auto next = std::make_shared<TerrainProceduralState>();
        next->detailSourcePath=TerrainSeason::resolve(t.proceduralSourceRoot(),t.proceduralVariant,"microtex.ace");
        QSet<int> dirty;
        bool samePalette = t.tfile->materialCount() == palette.size()
                && t.tfile->materialUidMapPresent==uidMapPresent && t.tfile->materialUids==uids;
        for (int i=0; samePalette && i<palette.size(); ++i) {
            const auto current = TerrainMaterialSource::capture(*t.tfile,i);
            samePalette = current && current->key() == palette[i]->key();
        }
        if (!reference.isEmpty()) {
            if (!next->map.setIds(buffer->bytes())) return false;
            next->sourceIds = next->map.usedIds();
            // Validate sources before changing either the map or its palette.
            for (int id : next->sourceIds) {
                const auto definition=uidMapPresent ? TerrainMaterialLibrary::current()->find(uids.value(id)) : nullptr;
                if (uidMapPresent ? (!uidMapValid || !definition) : (id<=0 || id>=palette.size())) return false;
                QImage image;
                if (!uidMapPresent && samePalette && t.procedural && t.procedural->sources.contains(id))
                    image = t.procedural->sources[id];
                else if (!loadSource(t.proceduralSourceRoot(),uidMapPresent ? definition->texture : palette[id]->normal.textures[0].filename,image,next->error,t.proceduralVariant)) return false;
                next->sources.insert(id,image);
            }
            next->patches.resize(patches*patches);
            next->patchKeys.resize(patches*patches);
            next->recipeKeys.resize(patches*patches);
            const bool reuse = samePalette && t.procedural && t.procedural->ready;
            if (reuse) next->cache = t.procedural->cache;
            for (int p=0; p<patches*patches; ++p) {
                // Keys include the sampling halo, so neighbours affected by a
                // restored border are regenerated, even if their IDs are equal.
                if (reuse && next->map.patchKey(p,patches) == t.procedural->map.patchKey(p,patches)) {
                    if (p<t.procedural->patches.size()) next->patches[p]=t.procedural->patches[p];
                    if (p<t.procedural->patchKeys.size()) next->patchKeys[p]=t.procedural->patchKeys[p];
                    if (p<t.procedural->recipeKeys.size()) next->recipeKeys[p]=t.procedural->recipeKeys[p];
                } else dirty.insert(p);
            }
            next->ready = next->changed = next->fullBakeRequired = true;
            next->bakeCurrent = false;
            next->bakeAvailable = bakeInfo != "v1:pending"
                    && QFileInfo::exists(QDir(t.texturepath).filePath(palette[0]->normal.textures[0].filename));
        }
        if (t.procedural) t.procedural->cancelPending();
        t.clearStaticTextureRefs();
        if (!samePalette) TerrainMaterialSource::restorePalette(*t.tfile,palette);
        t.tfile->sampleMaterialBuffer = reference;
        t.tfile->bakedMaterialInfo = bakeInfo;
        t.tfile->seasonalBakes=seasonalBakes;
        // Never rewind the shared revision: the restored map is a new edit,
        // and its next save must not collide with another season's saved revision.
        t.tfile->materialUidMapPresent=uidMapPresent;
        t.tfile->materialUidMapValid=uidMapValid;
        t.tfile->materialUids=uids;
        restorePatchMaterials(*t.tfile,patchMaterials);
        t.procedural = reference.isEmpty() ? nullptr : next;
        if (t.procedural) {
            next->libraryCanRecover=true;
            next->rememberLibrary(*t.tfile);
            proceduralStates.push_back(next);
            for (int p : dirty) {
                next->editedPatches.insert(p);
                next->patches[p] = next->sharedPatch(p,patches,true);
                if (next->patches[p]) {
                    next->patches[p]->immediateUpload = true;
                    if (RenderContext::ready()) t.proceduralTexture(p);
                }
            }
            next->pruneCache();
        }
        t.modified = true; // Disk may have been saved since the snapshot.
        t.groundCoverChanged();
        t.invalidateAll(TerrainDirtyUvParams);
        t.refreshModified();
        return true;
    }
};
std::shared_ptr<UndoSnapshot> Terrain::captureProceduralUndo() {
    if (!TerrainMaterialMap::Enabled) return {};
    if (!tfile || (usesProceduralMaterial() && (!procedural || !procedural->ready))) return {};
    auto snapshot = std::make_shared<TerrainMaterialUndo>();
    snapshot->terrain=this; snapshot->epoch=proceduralUndoEpoch;
    snapshot->root=Game::root; snapshot->route=Game::route; snapshot->name=name;
    snapshot->samples=gridLayout.sampleCount; snapshot->patches=gridLayout.patchesPerSide;
    snapshot->spacing=*tfile->samples.spacing;
    snapshot->reference=tfile->sampleMaterialBuffer; snapshot->bakeInfo=tfile->bakedMaterialInfo;
    snapshot->seasonalBakes=tfile->seasonalBakes;
    snapshot->uidMapPresent=tfile->materialUidMapPresent;
    snapshot->uidMapValid=tfile->materialUidMapValid; snapshot->uids=tfile->materialUids;
    for (int id=0; id<tfile->materialCount(); ++id) {
        const auto source=TerrainMaterialSource::capture(*tfile,id);
        if (!source) return {};
        snapshot->palette.push_back(source);
    }
    snapshot->patchMaterials=capturePatchMaterials(*tfile);
    if (usesProceduralMaterial()) snapshot->buffer=std::make_shared<UndoBuffer>(procedural->map.ids);
    return snapshot;
}

bool Terrain::usesProceduralMaterial() const { return tfile && !tfile->sampleMaterialBuffer.isEmpty(); }
void Terrain::synchronizeMaterialLibrary() {
    if (!TerrainMaterialMap::Enabled) return;
    if (!procedural || !tfile->materialUidMapPresent || !procedural->libraryCanRecover) return;
    const auto library=TerrainMaterialLibrary::current(); library->poll();
    if (procedural->libraryRevision==library->revision()) return;
    procedural->libraryRevision=library->revision();
    QMap<int,QString> names;
    bool valid=tfile->materialUidMapValid && procedural->map.valid();
    for (int id : procedural->sourceIds) {
        names[id]=sourceRenderKey(*tfile,id);
        valid &= !names[id].isEmpty();
    }
    if (names==procedural->resolvedSources && valid==procedural->ready) return;
    // Changes to other, unreferenced definitions do not invalidate this tile.
    // Workers own immutable snapshots; cancellation prevents stale publication.
    releaseProceduralTextures();
    procedural->recipeKeys.clear();
    procedural->resolvedSources=names;
    const bool modeChanged=procedural->ready!=valid;
    procedural->ready=valid;
    if (modeChanged) {
        // Legacy vertices and paged UV parameters differ for the saved bake.
        invalidateAll(TerrainDirtyUvParams);
        refreshModified();
    }
    if (!valid) {
        procedural->error="Missing/invalid route material UiD or material map; repair terrainmaterials.dat. Saved bake retained.";
        qWarning() << name << procedural->error; return;
    }
    procedural->error.clear();
    procedural->fullBakeRequired=true; procedural->bakeCurrent=procedural->bakeShowsMap=false;
    modified=true;
}
void Terrain::beginProceduralFrame() {
    if (!TerrainMaterialMap::Enabled) return;
    uploadsThisFrame=recipesThisFrame=0;
    uploadNsThisFrame=recipeNsThisFrame=0;
    flushTextureDeletes();
    for (auto it=proceduralStates.begin();it!=proceduralStates.end();) {
        if (auto state=it->lock()) { state->collectCompleted(); ++it; }
        else it=proceduralStates.erase(it);
    }
    // Tile-load prefetch is independent of patch visibility. Retry requests that
    // encountered a full worker pool, and give completed bakes the first uploads
    // of the frame, before any near patch can consume the streaming budget.
    if (proceduralStates.isEmpty()) return;
    auto *context=RenderContext::openGl() ? QOpenGLContext::currentContext() : nullptr;
    auto *f=context ? context->functions() : nullptr;
    GLint activeUnit=GL_TEXTURE0, binding=0;
    if (f) {
        f->glGetIntegerv(GL_ACTIVE_TEXTURE,&activeUnit);
        f->glActiveTexture(GL_TEXTURE0);
        f->glGetIntegerv(GL_TEXTURE_BINDING_2D,&binding);
    }
    for (const auto &weak : proceduralStates) if (auto state=weak.lock()) {
        state->requestBake();
        const auto found=state->cache.constFind(state->prefetchBakeKey);
        // A/B test: no bake mipmap generation on the render thread.
        if (found!=state->cache.constEnd()) uploadProceduralOutput(*found,true,false);
    }
    if (f) {
        f->glBindTexture(GL_TEXTURE_2D,binding);
        f->glActiveTexture(activeUnit);
    }
}
Terrain::ProceduralWorkStats Terrain::proceduralWorkStats() {
    return {activeWorkers.load(),peakWorkers.load(),outstandingJobs.load()+miniatureJobs.load(),uploadsThisFrame,publishedJobs,discardedJobs};
}
bool Terrain::rendersProceduralMaterial() const { return TerrainMaterialMap::Enabled && usesProceduralMaterial() && procedural && procedural->ready; }
bool Terrain::hasProceduralBake() const {
    return TerrainMaterialMap::Enabled && procedural && procedural->bakeAvailable;
}
void Terrain::clearStaticTextureRefs() {
    for (int p=0;p<gridLayout.patchRecordCount();++p) {
        if (texid[p]>=0) TexLib::delRef(texid[p]);
        if (texid2[p]>=0) TexLib::delRef(texid2[p]);
        texid[p]=texid2[p]=-1;
    }
}
bool Terrain::reserveProceduralBake(QString &error) {
    if (!tfile->bakedMaterialsValid) {error="Invalid or unsupported procedural bake metadata";return false;}
    if (!tfile->bakedMaterialInfo.isEmpty()) {
        if (!tfile->bakedMaterialInfo.startsWith("v1:") || tfile->materialCount()<(tfile->materialUidMapPresent?1:2) || tfile->materialCount()>256
                || !TerrainMaterialSource::capture(*tfile,0)
                || primaryName(*tfile,0)!=name+(lowTile?"_lo_procedural.ace":"_procedural.ace")) {
            error="Unsupported or invalid baked terrain material marker/palette"; return false;
        }
        return true;
    }
    if (tfile->materialUidMapPresent) {
        error="Mapped procedural terrain requires its baked material marker; local byte IDs must not be shifted";
        return false;
    }
    const int count=tfile->materialCount();
    if (count<1 || count>=256) {
        error="Procedural conversion needs one reserved bake slot and at most 255 source shaders"; return false;
    }
    for (int i=0;i<count;++i) if (!TerrainMaterialSource::capture(*tfile,i)) {
        error="Cannot convert an incomplete terrain shader palette"; return false;
    }
    if (procedural && procedural->map.valid()) {
        for (int id : procedural->map.usedIds()) if (id>=count || id==255) {
            error="Cannot migrate an invalid/out-of-range procedural source ID"; return false;
        }
    }
    if (!tfile->canRemapMaterials(error)) return false;
    const int bake=tfile->newMat();
    if (bake<0) {error="Cannot append terrain bake material";return false;}
    tfile->setTextureName(bake,name+(lowTile?"_lo_procedural.ace":"_procedural.ace"));
    tfile->setDetailScale(bake,ProceduralDetailScale*gridLayout.patchesPerSide);
    if (!tfile->moveMaterialToFront(bake,error)) return false;
    tfile->bakedMaterialInfo="v1:pending";
    if (procedural && procedural->map.valid()) {
        for (char &id : procedural->map.ids) id=char(quint8(id)+1);
        procedural->changed=true;
    }
    clearStaticTextureRefs();
    modified=true;
    return true;
}
QString Terrain::proceduralBakeSignature() const {
    if (!procedural || !procedural->map.valid()) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(procedural->map.ids);
    QByteArray settings;
    QDataStream out(&settings,QIODevice::WriteOnly);
    out << qint32(1) << procedural->map.side() << TerrainMaterialMap::BakedSide
        << TerrainMaterialMap::OutputSide << TerrainMaterialMap::SamplingMode
        << qint32(TerrainMaterialMap::BakeSamplingMode) << gridLayout.patchesPerSide;
    for (int i : sourceSlots(*tfile)) {
        if (tfile->materialUidMapPresent) out << i;
        out << sourceKey(*tfile,i);
        const QString path=TerrainSeason::resolve(proceduralSourceRoot(),proceduralVariant,sourceName(*tfile,i),false);
        const QFileInfo source(path);
        out << proceduralVariant << path << source.size() << source.lastModified().toMSecsSinceEpoch();
    }
    hash.addData(settings);
    return "v1:"+QString::fromLatin1(hash.result().toHex());
}
bool Terrain::proceduralNearCamera(const PatchVisibility &visibility) const {
    if (!procedural || !procedural->bakeAvailable || procedural->changed || !visibility.valid) return true;
    // Cheap tile rejection; individual patches still test their own centers.
    const double half=double(gridLayout.terrainWorldSize)/gridLayout.patchesPerSide/2;
    const double end=gridLayout.terrainWorldSize-half;
    const double dx=visibility.cameraLocalX-std::clamp(double(visibility.cameraLocalX),half,end);
    const double dz=visibility.cameraLocalZ-std::clamp(double(visibility.cameraLocalZ),half,end);
    const double limit=std::max(0.0f,TerrainMaterialMap::DetailDistanceMeters);
    return dx*dx+dz*dz<=limit*limit;
}
QVector3D Terrain::proceduralTextureRemap(int patch, int generatedTexture) const {
    if (!rendersProceduralMaterial() || generatedTexture>=0 || !hasProceduralBake()
            || tfile->patches()[patch].shaderIndex!=0) return {};
    const float p=gridLayout.patchesPerSide;
    return QVector3D(1.0f/p-1.0f,(patch%gridLayout.patchesPerSide)/p,(patch/gridLayout.patchesPerSide)/p);
}
int Terrain::proceduralResidentPatchCount() const {
    if (!procedural) return 0;
    return int(std::count_if(procedural->patches.cbegin(), procedural->patches.cend(),
                            [](const MaterialPtr &p) { return bool(p); }));
}
void Terrain::releaseProceduralTextures() {
    if (!procedural) return;
    procedural->prefetchBakeKey.clear();
    procedural->prefetchBakePath.clear();
    procedural->cancelPending();
    procedural->patchKeys.clear();
    procedural->detailViewValid=false;
    procedural->patches.clear();
    procedural->cache.clear();
    procedural->bakeImage=QImage();
    procedural->sources.clear();
    procedural->releaseGpu();
    procedural->detailSourceAttempted=false;
    if (procedural->detailTextureId >= 0) {
        TexLib::delRef(procedural->detailTextureId);
        procedural->detailTextureId = -1;
    }
    // editedPatches, map and changed survive: generated images are not edit storage.
    flushTextureDeletes();
}
bool Terrain::proceduralToolAllowed() const {
    if (!usesProceduralMaterial()) return true;
    reportToolError("This static texture/UV tool is disabled on procedural terrain. Use Texture painting or switch the tile to static textures first.");
    return false;
}
QString Terrain::proceduralSourceRoot() const {
    return rootTexturepath.isEmpty()?texturepath:rootTexturepath;
}
void Terrain::reloadProceduralBakeMetadata() {
    if (!loaded || !usesProceduralMaterial() || modified) return;
    const QString directory=Game::root+"/ROUTES/"+Game::route+"/"+TileDir[int(lowTile)];
    ScopedBakeTFile saved;
    if (!saved.readT(QDir(directory).filePath(name+".t")) || !saved.bakedMaterialsValid) return;
    tfile->seasonalBakes=saved.seasonalBakes;
    tfile->materialContentRevision=saved.materialContentRevision;
    tfile->bakedMaterialInfo=saved.bakedMaterialInfo;
    releaseProceduralTextures();
    loadProceduralMaterial(directory);
}
void Terrain::configureProceduralSeason() {
    if (rootTexturepath.isEmpty()) rootTexturepath=texturepath;
    proceduralVariant=TerrainSeason::canonical(Game::season);
    if (proceduralVariant.isEmpty()) proceduralVariant="Base";
    texturepath=TerrainSeason::directory(rootTexturepath,proceduralVariant)+"/";
    tfile->selectBakeVariant(proceduralVariant);
}
QByteArray Terrain::proceduralMapBytes() const {
    return procedural && procedural->map.side() > 0 ? procedural->map.encode() : QByteArray();
}
void Terrain::loadProceduralMaterial(const QString &directory, bool prefetch) {
    ++proceduralUndoEpoch;
    procedural.reset();
    if (!TerrainMaterialMap::Enabled || !usesProceduralMaterial()) return;
    configureProceduralSeason();
    procedural = std::make_shared<TerrainProceduralState>();
    procedural->detailSourcePath=TerrainSeason::resolve(proceduralSourceRoot(),proceduralVariant,"microtex.ace");
    proceduralStates.push_back(procedural);
    const QString ref = tfile->sampleMaterialBuffer;
    if (QFileInfo(ref).fileName() != ref || ref.contains('\\') || ref.contains(':'))
        procedural->error = "Unsafe procedural material bitmap reference";
    else if (procedural->map.read(QDir(directory).filePath(ref),procedural->error)
             && procedural->map.side()%gridLayout.patchesPerSide==0) {
        procedural->ready = reserveProceduralBake(procedural->error);
        procedural->libraryCanRecover=procedural->ready;
        procedural->sourceIds = procedural->map.usedIds();
        for (int id : procedural->sourceIds) {
            if (!procedural->ready) break;
            if (id==0 && !tfile->materialUidMapPresent) { procedural->error="Reserved bake cannot be a procedural source"; procedural->ready=false; break; }
            if (!procedural->ensureSource(*tfile,id,proceduralSourceRoot(),proceduralVariant)) { procedural->ready = false; break; }
        }
        procedural->bakeAvailable=QFileInfo::exists(QDir(texturepath).filePath(primaryName(*tfile,0)));
        procedural->bakeCurrent=procedural->bakeAvailable
                && tfile->seasonalBakes.contains(proceduralVariant)
                && tfile->seasonalBakes.value(proceduralVariant).revision==tfile->materialContentRevision
                && (!TerrainMaterialMap::ValidateBakeOnLoad
                    || storedBakeValidation(tfile->bakedMaterialInfo)==proceduralBakeSignature());
        procedural->bakeShowsMap=procedural->bakeCurrent;
        procedural->bakeSettings=storedBakeSettings(tfile->bakedMaterialInfo);
        procedural->loadedSourcesKey=bakeSettingsKey(*tfile,proceduralSourceRoot(),gridLayout.patchesPerSide,
                                                     proceduralVariant,procedural->map.side());
        procedural->fullBakeRequired=!procedural->bakeCurrent || procedural->bakeSettings.isEmpty()
                || procedural->bakeSettings!=procedural->loadedSourcesKey;
        procedural->bakeCurrent &= !procedural->fullBakeRequired;
        if (procedural->ready && procedural->bakeAvailable && !procedural->bakeCurrent) {
            // Which check failed.
            QStringList why;
            if (!tfile->seasonalBakes.contains(proceduralVariant))
                why << "no bake recorded for " + proceduralVariant;
            else if (tfile->seasonalBakes.value(proceduralVariant).revision!=tfile->materialContentRevision)
                why << QString("bake revision %1, material revision %2")
                        .arg(tfile->seasonalBakes.value(proceduralVariant).revision).arg(tfile->materialContentRevision);
            if (TerrainMaterialMap::ValidateBakeOnLoad
                    && storedBakeValidation(tfile->bakedMaterialInfo)!=proceduralBakeSignature())
                why << "material map or sources differ from the bake's";
            if (procedural->bakeSettings.isEmpty())
                why << "no bake settings stored";
            else if (procedural->bakeSettings!=procedural->loadedSourcesKey)
                why << "bake settings or sources differ";
            qWarning() << name << "Bake validation mismatch (" + why.join("; ")
                    + "); retaining saved fallback, baked again at the tile's next save";
        }
        if (procedural->ready && TerrainMaterialMap::ValidateBakeOnLoad && !procedural->bakeCurrent) modified=true;
        if (procedural->ready && procedural->bakeAvailable) {
            procedural->prefetchBakeKey="B:"+QDir(texturepath).filePath(primaryName(*tfile,0)).toUtf8()+":"+tfile->bakedMaterialInfo.toUtf8();
            procedural->prefetchBakePath=QDir(texturepath).filePath(primaryName(*tfile,0));
            if (prefetch) procedural->requestBake(); // CPU only: tile loading need not own a GL context.
        }
    } else if (procedural->map.valid())
        procedural->error="Procedural bitmap is not divisible by this patch count";
    if (!procedural->ready) qWarning() << name << procedural->error << "Procedural painting/save refused; static fallback retained";
    procedural->rememberLibrary(*tfile);
}
bool Terrain::hasSavedProceduralMap() const {
    return RouteFiles::exists(Game::root+"/ROUTES/"+Game::route+"/"+TileDir[int(lowTile)]
                              +"/"+name+"_materials.pmap");
}
bool Terrain::setProceduralMaterial(bool enabled, QString &error, quint32 materialUid, bool restoreSavedMap) {
    if (!TerrainMaterialMap::Enabled) { error="Procedural materials are disabled in settings. Enable them and restart TSRE first."; return false; }
    if (!Game::writeEnabled || !editable || Game::serverClient) { error = "Terrain is not writable/editable in this session"; return false; }
    if (enabled == usesProceduralMaterial()) return true;
    if (enabled) {
        QScopedValueRollback<QString> previousPath(texturepath),previousRoot(rootTexturepath),
                previousVariant(proceduralVariant),previousIdentity(tfile->bakedMaterialInfo);
        configureProceduralSeason();
        if (!restoreSavedMap && TerrainMaterialMap::Side%gridLayout.patchesPerSide!=0) {
            error="Bitmap size must divide evenly into patches"; return false;
        }
        // Save outstanding static paint first, so switching cannot redirect ACE writes.
        for (int i=0; i<gridLayout.patchRecordCount(); ++i) if (texModified[i]) {
            error = "Save the tile's static texture edits before enabling procedural materials"; return false;
        }
        auto state = std::make_shared<TerrainProceduralState>();
        QMap<int,quint32> restoredUids;
        if (restoreSavedMap) {
            const QString path=Game::root+"/ROUTES/"+Game::route+"/"+TileDir[int(lowTile)]
                    +"/"+name+"_materials.pmap";
            if (!state->map.read(path,error)) return false;
            if (state->map.side()%gridLayout.patchesPerSide!=0) {
                error="Bitmap size must divide evenly into patches"; return false;
            }
            const auto library=TerrainMaterialLibrary::current();
            auto available=library->materials().keys();
            if (available.isEmpty()) { error="Choose or create a route material before restoring the map"; return false; }
            if (materialUid && library->find(materialUid)) {
                available.removeAll(materialUid); available.prepend(materialUid);
            }
            if (!materialUid) materialUid=available.first();
            auto ids=state->map.usedIds().values();
            std::sort(ids.begin(),ids.end());
            int next=0;
            for (int id : ids) {
                const quint32 old=tfile->materialUidMapPresent && tfile->materialUidMapValid
                        ? tfile->materialUids.value(id) : 0;
                const quint32 uid=library->find(old) ? old : available[next++ % available.size()];
                QImage source;
                if (!loadSource(proceduralSourceRoot(),library->find(uid)->texture,source,error,proceduralVariant)) return false;
                restoredUids.insert(id,uid);
                state->sources.insert(id,source);
                state->sourceIds.insert(id);
            }
        }
        const int first=tfile->bakedMaterialInfo.isEmpty()?0:1;
        if (materialUid) {
            const auto definition=TerrainMaterialLibrary::current()->find(materialUid);
            QImage source;
            if (!definition) { error="Selected route material UiD does not exist"; return false; }
            if (!loadSource(proceduralSourceRoot(),definition->texture,source,error,proceduralVariant)) return false;
            if (!restoreSavedMap) state->sources.insert(first,source);
        } else if (tfile->materialUidMapPresent) {
            error="Choose a route material before enabling procedural terrain"; return false;
        } else if (!state->ensureSource(*tfile,first,proceduralSourceRoot(),proceduralVariant)) { error = state->error; return false; }
        if (!Undo::PushTerrainMaterial(this)) { error="Cannot capture procedural undo state"; return false; }
        if (materialUid) {
            // No source-palette migration or spare local shader slot is needed.
            // The old palette is already captured by undo; keep only a fresh
            // conventional baked shader pair in the descriptor.
            if (!tfile->canRemapMaterials(error)) return false;
            const int slot=tfile->newMat();
            if (slot<0) {error="Cannot append terrain bake material";return false;}
            tfile->setTextureName(slot,name+(lowTile?"_lo_procedural.ace":"_procedural.ace"));
            tfile->setDetailScale(slot,ProceduralDetailScale*gridLayout.patchesPerSide);
            const auto bake=TerrainMaterialSource::capture(*tfile,slot);
            TerrainMaterialSource::restorePalette(*tfile,{bake});
            if (!tfile->bakedMaterialInfo.startsWith("v1:")) tfile->bakedMaterialInfo="v1:pending";
            tfile->materialUidMapPresent=tfile->materialUidMapValid=true;
            tfile->materialUids=restoreSavedMap ? restoredUids : QMap<int,quint32>{{1,materialUid}};
            for (auto &set:tfile->patchSets) for (auto &p:set.patches) p.shaderIndex=0;
            clearStaticTextureRefs();
        } else if (!reserveProceduralBake(error)) return false;
        if (!restoreSavedMap) {
            state->sources.insert(1,state->sources.take(first));
            state->map.initialize(1);
            state->sourceIds.insert(1);
        }
        state->ready=true; state->changed=true;
        state->detailSourcePath=TerrainSeason::resolve(proceduralSourceRoot(),proceduralVariant,"microtex.ace");
        state->libraryCanRecover=true;
        state->rememberLibrary(*tfile);
        state->bakeAvailable=tfile->bakedMaterialInfo!="v1:pending"
                && QFileInfo::exists(QDir(texturepath).filePath(primaryName(*tfile,0)));
        procedural = state;
        proceduralStates.push_back(procedural);
        tfile->sampleMaterialBuffer = name + "_materials.pmap";
        previousPath.commit();previousRoot.commit();previousVariant.commit();previousIdentity.commit();
    } else {
        // A saved bake of the map as it is, whatever bake settings made it.
        if (!procedural || !(procedural->bakeCurrent || procedural->bakeShowsMap) || procedural->changed
                || !QFileInfo::exists(QDir(texturepath).filePath(primaryName(*tfile,0)))) {
            error="Save the current procedural tile successfully before switching to static textures"; return false;
        }
        if (!Undo::PushTerrainMaterial(this)) { error="Cannot capture procedural undo state"; return false; }
        tfile->sampleMaterialBuffer.clear();
        procedural.reset();
        clearStaticTextureRefs();
    }
    modified = true;
    groundCoverChanged();
    invalidateAll(TerrainDirtyUvParams);
    refreshModified();
    return true;
}
void Terrain::groundCoverChanged() {
    static quint64 next = 0;
    groundCoverRevision = ++next;
}
const TerrainMaterialMap *Terrain::coverMaterialMap() const {
    if (!TerrainMaterialMap::Enabled || !usesProceduralMaterial() || !procedural || !procedural->ready
            || !tfile->materialUidMapPresent || !tfile->materialUidMapValid || !procedural->map.valid())
        return nullptr;
    return &procedural->map;
}
unsigned int Terrain::coverMapTexture() const {
    return coverMaterialMap() != nullptr && procedural->gpuRhi ? procedural->gpuMapTexture : 0;
}
quint32 Terrain::coverMaterialUid(int localId) const {
    if (!tfile || !tfile->materialUidMapPresent) return 0;
    return tfile->materialUids.value(localId,0);
}
bool Terrain::coverGroundColor(quint32 materialUid, float *rgb) const {
    if (coverMaterialMap()==nullptr || !procedural->gpuArraysValid) return false;
    for (auto it=procedural->gpuGroundColors.cbegin();it!=procedural->gpuGroundColors.cend();++it)
        if (coverMaterialUid(it.key())==materialUid) {
            rgb[0]=it.value().x(); rgb[1]=it.value().y(); rgb[2]=it.value().z();
            return true;
        }
    return false;
}
bool Terrain::replaceProceduralIds(const QByteArray &ids, const QMap<int,quint32> &uids, QString &error) {
    if (!coverMaterialMap()) { error="Not a ready procedural tile of route materials"; return false; }
    if (!Game::writeEnabled || !editable || Game::serverClient) { error="Terrain is not writable/editable in this session"; return false; }
    const int side=procedural->map.side();
    if (ids.size()!=side*side) { error="The new map's size differs from the tile's"; return false; }
    const auto library=TerrainMaterialLibrary::current();
    for (auto it=uids.cbegin();it!=uids.cend();++it) {
        if (it.key()<0 || it.key()>255) { error="Local ids are 0 to 255"; return false; }
        const auto *definition=library->find(it.value());
        if (!definition) { error=QString("No route material %1").arg(it.value()); return false; }
        if (tfile->materialUids.value(it.key(),it.value())!=it.value()) { error=QString("Local id %1 names another material").arg(it.key()); return false; }
        if (!procedural->sources.contains(it.key())) {
            QImage source;
            if (!loadSource(proceduralSourceRoot(),definition->texture,source,error,proceduralVariant)) return false;
            procedural->sources.insert(it.key(),source);
        }
        tfile->materialUids.insert(it.key(),it.value());
        procedural->sourceIds.insert(it.key());
    }
    procedural->cancelPending(false);
    procedural->map.ids=ids;
    procedural->rememberLibrary(*tfile);
    procedural->changed=true;
    procedural->bakeCurrent=false;
    modified=true;
    if (procedural->patches.isEmpty()) procedural->patches.resize(gridLayout.patchRecordCount());
    for (int patch=0; patch<gridLayout.patchRecordCount(); ++patch) {
        procedural->editedPatches.insert(patch);
        procedural->gpuDirtyPatches.insert(patch);
        if (!procedural->patchKeys.isEmpty()) procedural->patchKeys[patch].clear();
        if (!procedural->recipeKeys.isEmpty()) procedural->recipeKeys[patch].clear();
        procedural->patches[patch].reset();
    }
    procedural->gpuArraysValid=false;
    procedural->pruneCache();
    groundCoverChanged();
    return true;
}
QVector<int> Terrain::proceduralRequestOrder(const PatchVisibility &visibility) const {
    QVector<int> order;
    if (!rendersProceduralMaterial()) return order;
    struct Candidate { int patch; double distance; };
    QVector<Candidate> candidates;
    const bool hasContext=RenderContext::ready();
    const double patchSize=gridLayout.terrainWorldSize/gridLayout.patchesPerSide;
    for(int patch=0;patch<gridLayout.patchRecordCount();++patch) {
        if (hidden[patch] || (tfile->patches()[patch].flags&1) || !isPatchVisible(patch,visibility)) continue;
        if (!procedural->detailedPatch(patch,gridLayout,visibility.cameraLocalX,visibility.cameraLocalZ,visibility.valid)) continue;
        if (patch<procedural->patches.size() && procedural->patches[patch]) {
            const auto texture=TexLib::mtex.find(procedural->patches[patch]->textureId);
            if (texture!=TexLib::mtex.end() && texture->second
                    && (!hasContext || texture->second->glLoaded)) continue;
        }
        const bool bounded=patch<patchBounds.size() && patchBounds[patch].valid;
        const double x=bounded ? patchBounds[patch].centerX
                               : (gridLayout.patchColumn(patch)+0.5)*patchSize;
        const double z=bounded ? -patchBounds[patch].centerZ
                               : (gridLayout.patchRow(patch)+0.5)*patchSize;
        const double dx=x-visibility.cameraLocalX, dz=z-visibility.cameraLocalZ;
        const double distance=dx*dx+dz*dz;
        candidates.push_back({patch,std::isfinite(distance) ? distance : std::numeric_limits<double>::infinity()});
    }
    std::sort(candidates.begin(),candidates.end(),[](const Candidate &a,const Candidate &b) {
        return a.distance!=b.distance ? a.distance<b.distance : a.patch<b.patch;
    });
    order.reserve(candidates.size());
    for(const Candidate &candidate : candidates) order.push_back(candidate.patch);
    return order;
}
void Terrain::prepareVisibleProceduralTextures(const PatchVisibility &visibility) {
    synchronizeMaterialLibrary();
    if (!rendersProceduralMaterial()) return;
    procedural->nearCamera=proceduralNearCamera(visibility);
    procedural->detailViewValid=visibility.valid;
    procedural->detailCameraX=visibility.cameraLocalX;
    procedural->detailCameraZ=visibility.cameraLocalZ;
    const auto order=procedural->nearCamera ? proceduralRequestOrder(visibility) : QVector<int>();
    if (procedural->nearCamera && order.isEmpty()) return;
    // Only resource requests/uploads are sorted. Restore texture state so this
    // prepass cannot invalidate GLUU/the Gather renderer's binding caches.
    auto *context=RenderContext::openGl() ? QOpenGLContext::currentContext() : nullptr;
    auto *f=context ? context->functions() : nullptr;
    GLint activeUnit=GL_TEXTURE0, binding=0;
    if (f) {
        f->glGetIntegerv(GL_ACTIVE_TEXTURE,&activeUnit);
        f->glActiveTexture(GL_TEXTURE0);
        f->glGetIntegerv(GL_TEXTURE_BINDING_2D,&binding);
    }
    proceduralFallbackTexture(); // One bounded file job before near-image jobs.
    if (!TerrainMaterialMap::DirectGpuRendering)
        for(int patch : order) proceduralTexture(patch,true);
    if (f) {
        f->glBindTexture(GL_TEXTURE_2D,binding);
        f->glActiveTexture(activeUnit);
    }
}

namespace {
QByteArray reducedMaterialMap(const TerrainMaterialMap &map,int side) {
    if (!map.valid() || side<=0 || side>map.side()) return {};
    if (side==map.side()) return map.ids;
    QByteArray out(side*side,'\0');
    for (int z=0;z<side;++z) {
        const int sourceZ=((2*z+1)*map.side())/(2*side);
        char *dst=out.data()+z*side;
        for (int x=0;x<side;++x)
            dst[x]=char(map.at(((2*x+1)*map.side())/(2*side),sourceZ));
    }
    return out;
}
QByteArray reducedMaterialPatch(const TerrainMaterialMap &map,int outputSide,
                                int patch,int patches) {
    if (!map.valid() || outputSide<=0 || outputSide%patches) return {};
    const int side=outputSide/patches;
    const int ox=(patch%patches)*side,oz=(patch/patches)*side;
    QByteArray out(side*side,'\0');
    for (int z=0;z<side;++z) {
        const int sourceZ=((2*(oz+z)+1)*map.side())/(2*outputSide);
        char *dst=out.data()+z*side;
        for (int x=0;x<side;++x)
            dst[x]=char(map.at(((2*(ox+x)+1)*map.side())/(2*outputSide),sourceZ));
    }
    return out;
}
bool uploadOrdinaryTexture(int id,int unit,unsigned int &address) {
    auto found=TexLib::mtex.find(id);
    if (found==TexLib::mtex.end() || !found->second || !found->second->loaded
            || found->second->error || found->second->missing) return false;
    Texture *texture=found->second;
    // The QRhi renderer samples only the material arrays, made from the
    // CPU pixels (textureImage).
    if (RenderContext::rhi()) return true;
    auto *context=QOpenGLContext::currentContext();
    if (!context) return false;
    auto *f=context->functions();
    GLint active=GL_TEXTURE0,binding=0;
    f->glGetIntegerv(GL_ACTIVE_TEXTURE,&active);
    f->glActiveTexture(GL_TEXTURE0+unit);
    f->glGetIntegerv(GL_TEXTURE_BINDING_2D,&binding);
    if (!texture->glLoaded) texture->GLTextures(true);
    f->glBindTexture(GL_TEXTURE_2D,binding);
    f->glActiveTexture(active);
    if (!texture->glLoaded || !texture->tex) return false;
    address=texture->tex[0];
    return true;
}

#ifndef GL_TEXTURE_2D_ARRAY
#define GL_TEXTURE_2D_ARRAY 0x8C1A
#endif
#ifndef GL_TEXTURE_BINDING_2D_ARRAY
#define GL_TEXTURE_BINDING_2D_ARRAY 0x8C1D
#endif
#ifndef GL_RGBA32F
#define GL_RGBA32F 0x8814
#endif
#ifndef GL_TEXTURE_WIDTH
#define GL_TEXTURE_WIDTH 0x1000
#endif
#ifndef GL_TEXTURE_HEIGHT
#define GL_TEXTURE_HEIGHT 0x1001
#endif

// Sorted material ids in a reduced material map.
QVector<int> materialIdsIn(const QByteArray &map) {
    bool present[256]={};
    for (char id : map) present[quint8(id)]=true;
    QVector<int> ids;
    for (int id=0;id<256;++id) if (present[id]) ids.push_back(id);
    return ids;
}

// Level 0 of an uploaded 2D texture as RGBA8. Compressed textures are
// decompressed by the driver; their CPU copies are gone after upload.
QImage readTexture(QOpenGLContext *context,unsigned int texture) {
    using GetTexImage=void (QOPENGLF_APIENTRYP)(GLenum,GLint,GLenum,GLenum,void*);
    const auto getTexImage=reinterpret_cast<GetTexImage>(context->getProcAddress("glGetTexImage"));
    if (!getTexImage || !texture) return QImage();
    auto *f=context->extraFunctions();
    GLint active=GL_TEXTURE0,binding=0,pack=4;
    f->glGetIntegerv(GL_ACTIVE_TEXTURE,&active);
    f->glActiveTexture(GL_TEXTURE5);
    f->glGetIntegerv(GL_TEXTURE_BINDING_2D,&binding);
    f->glBindTexture(GL_TEXTURE_2D,texture);
    GLint width=0,height=0;
    f->glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_WIDTH,&width);
    f->glGetTexLevelParameteriv(GL_TEXTURE_2D,0,GL_TEXTURE_HEIGHT,&height);
    QImage image;
    if (width>0 && height>0 && width<=8192 && height<=8192) {
        image=QImage(width,height,QImage::Format_RGBA8888);
        f->glGetIntegerv(GL_PACK_ALIGNMENT,&pack);
        f->glPixelStorei(GL_PACK_ALIGNMENT,4);
        getTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_UNSIGNED_BYTE,image.bits());
        f->glPixelStorei(GL_PACK_ALIGNMENT,pack);
    }
    f->glBindTexture(GL_TEXTURE_2D,binding);
    f->glActiveTexture(active);
    return image;
}

// Level 0 of a library texture as RGBA8, from its CPU pixels, or decoded
// again from its file when they went with an upload (or its preparation).
QImage textureImage(int id) {
    auto found=TexLib::mtex.find(id);
    if (found==TexLib::mtex.end() || !found->second || !found->second->loaded) return QImage();
    Texture *texture=found->second;
    auto image=[](Texture &source) {
        if (!source.decodeToCpu() || !source.imageData || source.width<=0 || source.height<=0
                || (source.bytesPerPixel!=3 && source.bytesPerPixel!=4)) return QImage();
        return QImage(source.imageData,source.width,source.height,source.width*source.bytesPerPixel,
                      source.bytesPerPixel==3 ? QImage::Format_RGB888 : QImage::Format_RGBA8888)
                .convertToFormat(QImage::Format_RGBA8888);
    };
    if (!texture->glLoaded && !texture->prepared) return image(*texture);
    Texture copy(texture->pathid);
    QString error;
    if (texture->pathid.endsWith(".ace",Qt::CaseInsensitive)) {
        AceLoadOptions options; options.cpuPixels=true; options.stageMipmaps=false;
        AceLib::load(texture->pathid,copy,options,error);
    } else if (texture->pathid.endsWith(".dds",Qt::CaseInsensitive)) {
        DdsLib loader; loader.texture=&copy; loader.run();
    } else {
        return QImage(texture->pathid).convertToFormat(QImage::Format_RGBA8888);
    }
    const QImage result=copy.loaded ? image(copy) : QImage();
    delete[] copy.imageData; copy.imageData=nullptr;
    return result;
}

// Smallest power of two holding the largest image, at most 1024.
int arraySide(const QVector<QImage> &images) {
    int largest=4;
    for (const QImage &image : images)
        largest=std::max({largest,image.width(),image.height()});
    int side=4;
    while (side<largest && side<1024) side*=2;
    return side;
}

// Uploads the images as the layers of a new mipmapped 2D texture array.
// An image's average colour (gamma, 0 to 1), from up to 64 x 64 of its
// texels.
QVector3D averageColor(const QImage &image) {
    if (image.isNull()) return QVector3D(1.0f,1.0f,1.0f);
    const QImage rgba=image.convertToFormat(QImage::Format_RGBA8888);
    const int stepX=std::max(1,rgba.width()/64), stepY=std::max(1,rgba.height()/64);
    double sum[3]={0.0,0.0,0.0};
    qint64 count=0;
    for (int y=0;y<rgba.height();y+=stepY) {
        const uchar *line=rgba.constScanLine(y);
        for (int x=0;x<rgba.width();x+=stepX) {
            for (int c=0;c<3;++c) sum[c]+=line[x*4+c];
            ++count;
        }
    }
    if (count==0) return QVector3D(1.0f,1.0f,1.0f);
    return QVector3D(float(sum[0]/count/255.0),float(sum[1]/count/255.0),float(sum[2]/count/255.0));
}

unsigned int uploadArray(QOpenGLContext *context,const QVector<QImage> &images) {
    if (images.isEmpty()) return 0;
    const int side=arraySide(images);
    if (!context) {
        QVector<QByteArray> layers;
        for (const QImage &source : images) {
            const QImage scaled=(source.width()==side && source.height()==side ? source
                    : source.scaled(side,side,Qt::IgnoreAspectRatio,Qt::SmoothTransformation))
                    .convertToFormat(QImage::Format_RGBA8888);
            layers.push_back(QByteArray(reinterpret_cast<const char *>(scaled.constBits()),
                                        qsizetype(side)*side*4));
        }
        return RhiTextures::createArray(side,layers);
    }
    auto *f=context->extraFunctions();
    GLint active=GL_TEXTURE0,binding=0,unpack=4;
    f->glGetIntegerv(GL_ACTIVE_TEXTURE,&active);
    f->glActiveTexture(GL_TEXTURE5);
    f->glGetIntegerv(GL_TEXTURE_BINDING_2D_ARRAY,&binding);
    f->glGetIntegerv(GL_UNPACK_ALIGNMENT,&unpack);
    f->glPixelStorei(GL_UNPACK_ALIGNMENT,4);
    unsigned int texture=0;
    f->glGenTextures(1,&texture);
    f->glBindTexture(GL_TEXTURE_2D_ARRAY,texture);
    f->glTexImage3D(GL_TEXTURE_2D_ARRAY,0,GL_RGBA8,side,side,images.size(),0,
                    GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    for (int layer=0;layer<images.size();++layer) {
        const QImage &source=images[layer];
        const QImage scaled=source.width()==side && source.height()==side ? source
                : source.scaled(side,side,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
        f->glTexSubImage3D(GL_TEXTURE_2D_ARRAY,0,0,0,layer,side,side,1,
                           GL_RGBA,GL_UNSIGNED_BYTE,scaled.constBits());
    }
    f->glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    f->glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    f->glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_S,GL_REPEAT);
    f->glTexParameteri(GL_TEXTURE_2D_ARRAY,GL_TEXTURE_WRAP_T,GL_REPEAT);
    f->glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
    f->glPixelStorei(GL_UNPACK_ALIGNMENT,unpack);
    f->glBindTexture(GL_TEXTURE_2D_ARRAY,binding);
    f->glActiveTexture(active);
    return texture;
}

// Per material id: base layer, detail layer (-1 for none), detail scale.
unsigned int uploadMaterialParams(QOpenGLContext *context,const QVector<float> &params) {
    if (!context)
        return RhiTextures::createData(256,1,true,QByteArray(reinterpret_cast<const char *>(params.constData()),
                                                             params.size()*int(sizeof(float))));
    auto *f=context->functions();
    GLint active=GL_TEXTURE0,binding=0,unpack=4;
    f->glGetIntegerv(GL_ACTIVE_TEXTURE,&active);
    f->glActiveTexture(GL_TEXTURE7);
    f->glGetIntegerv(GL_TEXTURE_BINDING_2D,&binding);
    f->glGetIntegerv(GL_UNPACK_ALIGNMENT,&unpack);
    f->glPixelStorei(GL_UNPACK_ALIGNMENT,4);
    unsigned int texture=0;
    f->glGenTextures(1,&texture);
    f->glBindTexture(GL_TEXTURE_2D,texture);
    f->glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    f->glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    f->glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA32F,256,1,0,GL_RGBA,GL_FLOAT,params.constData());
    f->glPixelStorei(GL_UNPACK_ALIGNMENT,unpack);
    f->glBindTexture(GL_TEXTURE_2D,binding);
    f->glActiveTexture(active);
    return texture;
}
}

bool Terrain::prepareProceduralGpuPatch(int patch,QVector<int> &materials) {
    materials.clear();
    if (!TerrainMaterialMap::DirectGpuRendering || !rendersProceduralMaterial()
            || !procedural || !RenderContext::ready()
            || patch<0 || patch>=gridLayout.patchRecordCount()
            || !procedural->detailedPatch(patch,gridLayout,procedural->detailCameraX,
                                          procedural->detailCameraZ,procedural->detailViewValid))
        return false;
    return prepareProceduralGpuResources(materials);
}

bool Terrain::configureMapProceduralPacket(RenderItem &item) {
    QVector<int> materials;
    if (!loaded || !TerrainMaterialMap::DirectGpuRendering || !rendersProceduralMaterial()
            || !procedural || !RenderContext::ready()
            || !prepareProceduralGpuResources(materials))
        return false;
    configureProceduralGpuPacket(item,0);
    // One square for the whole tile: its texture coordinates span the tile
    // for the material map; the materials repeat once a patch, as in 3D.
    item.terrain.materialMapRemap=QVector3D(1.0f,0.0f,0.0f);
    item.terrain.textureRemap=QVector3D(float(gridLayout.patchesPerSide-1),0.0f,0.0f);
    return true;
}

bool Terrain::prepareProceduralGpuResources(QVector<int> &materials) {
    materials.clear();
    // The QRhi renderer takes RhiTextures handles instead of GL names; the
    // map, arrays and parameters hold the same data.
    const bool rhi=RenderContext::rhi();
    auto *context=rhi ? nullptr : QOpenGLContext::currentContext();
    auto *f=context ? context->functions() : nullptr;
    // A renderer/context restart invalidates the numeric GL name even when the
    // terrain object survives. Rebuild both the map and its source references
    // in the new share group instead of binding an unrelated recycled name.
    if (procedural->gpuMapTexture && (procedural->gpuRhi!=rhi
            || (!rhi && procedural->gpuMapGroup.data()!=context->shareGroup())
            || (rhi && RhiTextures::texture(procedural->gpuMapTexture)==nullptr)))
        procedural->releaseGpu();
    if (!procedural->gpuMapTexture && rhi) {
        int side=std::min(procedural->map.side(),16384);
        while (side>0 && (side%gridLayout.patchesPerSide || (side&(side-1)))) --side;
        if (side<=0) return false;
        const QByteArray bytes=reducedMaterialMap(procedural->map,side);
        if (bytes.size()!=side*side) return false;
        procedural->gpuMapTexture=RhiTextures::createData(side,side,false,bytes);
        if (!procedural->gpuMapTexture) return false;
        procedural->gpuRhi=true;
        procedural->gpuMapSide=side;
        procedural->gpuDirtyPatches.clear();
        procedural->gpuTileMaterials=materialIdsIn(bytes);
    } else if (!procedural->gpuDirtyPatches.isEmpty() && rhi) {
        const int side=procedural->gpuMapSide/gridLayout.patchesPerSide;
        for (int dirty : std::as_const(procedural->gpuDirtyPatches)) {
            const QByteArray bytes=reducedMaterialPatch(procedural->map,procedural->gpuMapSide,
                                                        dirty,gridLayout.patchesPerSide);
            if (bytes.size()==side*side)
                RhiTextures::updateRegion(procedural->gpuMapTexture,(dirty%gridLayout.patchesPerSide)*side,
                                          (dirty/gridLayout.patchesPerSide)*side,side,side,bytes);
        }
        procedural->gpuDirtyPatches.clear();
        procedural->gpuTileMaterials=materialIdsIn(
                    reducedMaterialMap(procedural->map,procedural->gpuMapSide));
    } else if (!procedural->gpuMapTexture) {
        GLint maximum=0,active=GL_TEXTURE0,binding=0,alignment=4;
        f->glGetIntegerv(GL_MAX_TEXTURE_SIZE,&maximum);
        int side=std::min(procedural->map.side(),maximum);
        while (side>0 && (side%gridLayout.patchesPerSide || (side&(side-1)))) --side;
        if (side<=0) return false;
        const QByteArray bytes=reducedMaterialMap(procedural->map,side);
        if (bytes.size()!=side*side) return false;
        f->glGetIntegerv(GL_ACTIVE_TEXTURE,&active);
        f->glActiveTexture(GL_TEXTURE4);
        f->glGetIntegerv(GL_TEXTURE_BINDING_2D,&binding);
        f->glGetIntegerv(GL_UNPACK_ALIGNMENT,&alignment);
        f->glPixelStorei(GL_UNPACK_ALIGNMENT,1);
        f->glGenTextures(1,&procedural->gpuMapTexture);
        f->glBindTexture(GL_TEXTURE_2D,procedural->gpuMapTexture);
        f->glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        f->glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        f->glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        f->glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        f->glTexImage2D(GL_TEXTURE_2D,0,GL_R8,side,side,0,GL_RED,GL_UNSIGNED_BYTE,bytes.constData());
        f->glPixelStorei(GL_UNPACK_ALIGNMENT,alignment);
        f->glBindTexture(GL_TEXTURE_2D,binding);
        f->glActiveTexture(active);
        procedural->gpuMapSide=side;
        procedural->gpuMapGroup=context->shareGroup();
        procedural->gpuDirtyPatches.clear();
        procedural->gpuTileMaterials=materialIdsIn(bytes);
    } else if (!procedural->gpuDirtyPatches.isEmpty()) {
        GLint active=GL_TEXTURE0,binding=0,alignment=4;
        f->glGetIntegerv(GL_ACTIVE_TEXTURE,&active);
        f->glActiveTexture(GL_TEXTURE4);
        f->glGetIntegerv(GL_TEXTURE_BINDING_2D,&binding);
        f->glGetIntegerv(GL_UNPACK_ALIGNMENT,&alignment);
        f->glPixelStorei(GL_UNPACK_ALIGNMENT,1);
        f->glBindTexture(GL_TEXTURE_2D,procedural->gpuMapTexture);
        const int side=procedural->gpuMapSide/gridLayout.patchesPerSide;
        for (int dirty : std::as_const(procedural->gpuDirtyPatches)) {
            const QByteArray bytes=reducedMaterialPatch(procedural->map,procedural->gpuMapSide,
                                                        dirty,gridLayout.patchesPerSide);
            if (bytes.size()==side*side)
                f->glTexSubImage2D(GL_TEXTURE_2D,0,(dirty%gridLayout.patchesPerSide)*side,
                                   (dirty/gridLayout.patchesPerSide)*side,side,side,
                                   GL_RED,GL_UNSIGNED_BYTE,bytes.constData());
        }
        f->glPixelStorei(GL_UNPACK_ALIGNMENT,alignment);
        f->glBindTexture(GL_TEXTURE_2D,binding);
        f->glActiveTexture(active);
        procedural->gpuDirtyPatches.clear();
        // Painting may add or remove materials anywhere in the tile.
        procedural->gpuTileMaterials=materialIdsIn(
                    reducedMaterialMap(procedural->map,procedural->gpuMapSide));
    }
    // Every material of the tile gets a layer, so one draw covers a patch.
    // The editor keeps every referenced material; unlike the simulator's
    // bounded runtime renderer it must not hide rare painted IDs.
    materials=procedural->gpuTileMaterials;
    if (materials!=procedural->gpuArrayMaterials)
        procedural->gpuArraysValid=false;

    for (int id : materials) {
        QString base,detail=TerrainMaterialDefinition::DefaultDetailTexture;
        float detailScale=TerrainMaterialDefinition::DefaultDetailScale;
        if (tfile->materialUidMapPresent) {
            const auto definition=TerrainMaterialLibrary::current()->find(tfile->materialUids.value(id));
            if (!definition) return false;
            base=definition->texture; detail=definition->detailTexture; detailScale=definition->detailScale;
        } else {
            base=sourceName(*tfile,id);
            const QString stored=tfile->textureName(id,1);
            if (!stored.isEmpty()) detail=stored;
            detailScale=tfile->detailScale(id);
        }
        if (!procedural->gpuBaseTextures.contains(id)) {
            const QString path=TerrainSeason::resolve(proceduralSourceRoot(),proceduralVariant,base);
            // Terrain textures (the painted ones are the same files): editable.
            procedural->gpuBaseTextures[id]=path.isEmpty() ? -1
                    : TexLib::addTex(QFileInfo(path).path(),QFileInfo(path).fileName(),false,TexLib::Editable);
        }
        if (!procedural->gpuDetailTextures.contains(id)) {
            const QString path=TerrainSeason::resolve(proceduralSourceRoot(),proceduralVariant,detail);
            procedural->gpuDetailTextures[id]=path.isEmpty() ? -1
                    : TexLib::addTex(QFileInfo(path).path(),QFileInfo(path).fileName(),false,TexLib::Editable);
            procedural->gpuDetailScales[id]=detailScale;
        }
        unsigned int unused=0;
        if (!uploadOrdinaryTexture(procedural->gpuBaseTextures.value(id,-1),0,unused))
            return false;
        const int detailId=procedural->gpuDetailTextures.value(id,-1);
        if (detailId>=0 && !uploadOrdinaryTexture(detailId,1,unused)) return false;
    }
    if (materials.isEmpty())
        return false;
    if (!procedural->gpuArraysValid) {
        // Layers in material order; detail textures shared between materials
        // get one layer.
        QVector<QImage> bases,details;
        QHash<int,int> detailLayers;
        QHash<int,QVector3D> groundColors;
        QVector<float> params(256*4,0.0f);
        for (int i=0;i<256;++i) params[i*4]=params[i*4+1]=-1.0f;
        for (int id : std::as_const(materials)) {
            unsigned int address=0;
            uploadOrdinaryTexture(procedural->gpuBaseTextures.value(id,-1),0,address);
            const QImage base=rhi ? textureImage(procedural->gpuBaseTextures.value(id,-1))
                                  : readTexture(context,address);
            if (base.isNull()) return false;
            params[id*4]=bases.size();
            bases.push_back(base);
            groundColors[id]=averageColor(base);
            const int detailId=procedural->gpuDetailTextures.value(id,-1);
            if (detailId<0) continue;
            if (!detailLayers.contains(detailId)) {
                unsigned int detailAddress=0;
                uploadOrdinaryTexture(detailId,1,detailAddress);
                const QImage detail=rhi ? textureImage(detailId) : readTexture(context,detailAddress);
                if (detail.isNull()) return false;
                detailLayers[detailId]=details.size();
                details.push_back(detail);
            }
            const QVector3D detailColor=2.0f*averageColor(details[detailLayers[detailId]]);
            groundColors[id]=QVector3D(std::min(1.0f,groundColors[id].x()*detailColor.x()),
                                       std::min(1.0f,groundColors[id].y()*detailColor.y()),
                                       std::min(1.0f,groundColors[id].z()*detailColor.z()));
            params[id*4+1]=detailLayers[detailId];
            params[id*4+2]=procedural->gpuDetailScales.value(
                        id,TerrainMaterialDefinition::DefaultDetailScale);
        }
        for (unsigned int texture : {procedural->gpuMaterialArray,procedural->gpuDetailArray,
                                     procedural->gpuMaterialParams})
            procedural->dropGpuTexture(texture);
        procedural->gpuMaterialArray=uploadArray(context,bases);
        procedural->gpuDetailArray=uploadArray(context,details);
        procedural->gpuMaterialParams=uploadMaterialParams(context,params);
        procedural->gpuArrayMaterials=materials;
        procedural->gpuGroundColors=groundColors;
        procedural->gpuArraysValid=procedural->gpuMaterialArray!=0
                && procedural->gpuMaterialParams!=0;
    }
    return procedural->gpuArraysValid;
}

void Terrain::configureProceduralGpuPacket(RenderItem &item,int patch) {
    // Colour and detail come from the material arrays; the base texture slot
    // only selects the shader's textured path.
    item.enableTextures(0);
    item.material.detailTextureObject=0;
    item.material.detailScale=0.0f;
    item.terrain.materialMap=procedural->gpuMapTexture;
    item.terrain.materialTextures=procedural->gpuMaterialArray;
    item.terrain.materialDetails=procedural->gpuDetailArray;
    item.terrain.materialParams=procedural->gpuMaterialParams;
    const float count=gridLayout.patchesPerSide;
    item.terrain.materialMapRemap=QVector3D(1.0f/count,(patch%gridLayout.patchesPerSide)/count,
                                          (patch/gridLayout.patchesPerSide)/count);
    item.terrain.materialMapSide=procedural->gpuMapSide;
    item.terrain.materialNoiseScale=TerrainMaterialMap::DirectNoiseSide;
}
int Terrain::proceduralTexture(int patch, bool background) {
    if (!TerrainMaterialMap::Enabled) return -1;
    flushTextureDeletes();
    if (!usesProceduralMaterial() || !procedural || !procedural->ready) return -1;
    if (patch < 0 || patch >= gridLayout.patchRecordCount()) return -1;
    if (background && !procedural->detailedPatch(patch,gridLayout,procedural->detailCameraX,
                                              procedural->detailCameraZ,procedural->detailViewValid)) return -1;
    if (procedural->patches.isEmpty())
        procedural->patches.resize(gridLayout.patchRecordCount());
    if (!procedural->patches[patch]) {
        // Sources may have been released when this tile left the resident region.
        for (int id : procedural->sourceIds)
            if (!procedural->ensureSource(*tfile,id,proceduralSourceRoot(),proceduralVariant)) return -1;
        if (background) {
            if (procedural->patchKeys.isEmpty()) procedural->patchKeys.resize(gridLayout.patchRecordCount());
            auto &key=procedural->patchKeys[patch];
            if (key.isEmpty() && recipesThisFrame<RecipeLimit && recipeNsThisFrame<RecipeBudgetNs) {
                QElapsedTimer timer; timer.start();
                key=QByteArray(1,procedural->editedPatches.contains(patch)?'P':'S')
                        +procedural->recipe(patch,gridLayout.patchesPerSide);
                ++recipesThisFrame; recipeNsThisFrame+=timer.nsecsElapsed();
            }
            if (!key.isEmpty()) {
                const auto found=procedural->cache.constFind(key);
                if (found!=procedural->cache.constEnd()) {
                    procedural->patches[patch]=found.value();
                } else procedural->request(key,patch,gridLayout.patchesPerSide,procedural->editedPatches.contains(patch));
            }
        } else {
            procedural->patches[patch]=procedural->sharedPatch(
                patch,gridLayout.patchesPerSide,procedural->editedPatches.contains(patch));
        }
    }
    const auto &material = procedural->patches[patch];
    return uploadProceduralOutput(material,background);
}
int Terrain::proceduralFallbackTexture() {
    if (!TerrainMaterialMap::Enabled) return -1;
    if (!rendersProceduralMaterial() || !hasProceduralBake()) return -1;
    const QByteArray key="B:"+QDir(texturepath).filePath(primaryName(*tfile,0)).toUtf8()+":"+tfile->bakedMaterialInfo.toUtf8();
    if (procedural->failedRecipes.contains(key)) {
        procedural->bakeAvailable=procedural->bakeCurrent=procedural->bakeShowsMap=false;
        procedural->nearCamera=true; modified=true;
        return -1; // Missing/failed file returns to generation, not permanent blank far terrain.
    }
    const auto found=procedural->cache.constFind(key);
    if (found==procedural->cache.constEnd()) {
        procedural->prefetchBakeKey=key;
        procedural->prefetchBakePath=QDir(texturepath).filePath(primaryName(*tfile,0));
        procedural->requestBake();
        return -1;
    }
    return uploadProceduralOutput(*found,true,false);
}
static int uploadProceduralOutput(const MaterialPtr &material, bool background, bool mipmaps) {
    if (!material) return -1;
    auto it = TexLib::mtex.find(material->textureId);
    if (it == TexLib::mtex.end() || !it->second) return -1;
    if (!it->second->glLoaded && RenderContext::ready()) {
        const bool budgetedUpload=background && !material->immediateUpload;
        if (budgetedUpload && (uploadsThisFrame>=UploadLimit || uploadNsThisFrame>=UploadBudgetNs)) return -1;
        QElapsedTimer timer; timer.start();
        if (RenderContext::rhi()) {
            it->second->GLTextures(mipmaps);
            if (it->second->glLoaded)
                RhiTextures::setSampling(it->second->tex[0],mipmaps,true);
        } else {
            textureGroups[material->textureId]=QOpenGLContext::currentContext()->shareGroup();
            it->second->GLTextures(mipmaps);
        }
        if (it->second->glLoaded && !RenderContext::rhi()) {
            auto *f=QOpenGLContext::currentContext()->functions();
            f->glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            f->glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        }
        if (profileEnabled()) qInfo() << "Terrain material upload ms" << timer.nsecsElapsed()/1e6;
        if (budgetedUpload) { ++uploadsThisFrame; uploadNsThisFrame+=timer.nsecsElapsed(); }
        if (it->second->glLoaded) material->immediateUpload=false;
    }
    if (RenderContext::ready() && !it->second->glLoaded) return -1;
    return material->textureId;
}
int Terrain::proceduralDetailTexture() {
    if (!TerrainMaterialMap::Enabled) return -1;
    if (!rendersProceduralMaterial() || !RenderContext::ready()) return -1;
    // Same route/season texture lookup and mipmapped upload as static terrain.
    // Own one ordinary TexLib reference per tile, not one per generated patch.
    if (!procedural->detailSourceAttempted) {
        procedural->detailSourceAttempted=true;
        const QString &source=procedural->detailSourcePath;
        if (!source.isEmpty()) procedural->detailTextureId = TexLib::addTex(QFileInfo(source).path(),QFileInfo(source).fileName(),false,TexLib::Editable);
    }
    auto it = TexLib::mtex.find(procedural->detailTextureId);
    if (it == TexLib::mtex.end() || !it->second || !it->second->loaded) return -1;
    Texture *texture = it->second;
    if (!texture->glLoaded && RenderContext::rhi()) {
        texture->GLTextures(true);
    } else if (!texture->glLoaded) {
        auto *f = QOpenGLContext::currentContext()->functions();
        GLint activeUnit, previousBinding;
        f->glGetIntegerv(GL_ACTIVE_TEXTURE, &activeUnit);
        f->glActiveTexture(GL_TEXTURE1);
        f->glGetIntegerv(GL_TEXTURE_BINDING_2D, &previousBinding);
        texture->GLTextures(true);
        f->glBindTexture(GL_TEXTURE_2D, previousBinding);
        f->glActiveTexture(activeUnit);
    }
    return texture->glLoaded ? procedural->detailTextureId : -1;
}
int Terrain::proceduralSourceTexture(int x, int z, float posx, float posz) {
    if (!TerrainMaterialMap::Enabled) return -1;
    if (!procedural || !procedural->ready) return -1;
    getLocalCoords(x,z,posx,posz);
    const int id=procedural->map.at(int(posx*procedural->map.side()/gridLayout.terrainWorldSize),
                                    int(posz*procedural->map.side()/gridLayout.terrainWorldSize));
    const QString source=TerrainSeason::resolve(proceduralSourceRoot(),proceduralVariant,sourceName(*tfile,id));
    return source.isEmpty()?-1:TexLib::addTex(QFileInfo(source).path(),QFileInfo(source).fileName(),false,TexLib::Editable);
}
void Terrain::rememberProceduralSource(Brush *brush, int x, int z, float posx, float posz) {
    if (!TerrainMaterialMap::Enabled) return;
    if (!brush || !loaded) return;
    getPatchCoords(x,z,posx,posz);
    int id = int(tfile->patchValue(z*gridLayout.patchesPerSide+x,TFile::PatchField::ShaderIndex));
    if (usesProceduralMaterial() && procedural && procedural->ready)
        id=procedural->map.at(int(posx*procedural->map.side()/gridLayout.terrainWorldSize),
                              int(posz*procedural->map.side()/gridLayout.terrainWorldSize));
    brush->terrainShaderKey = shaderKey(*tfile,id);
    brush->terrainMaterialUid=usesProceduralMaterial() && tfile->materialUidMapPresent ? tfile->materialUids.value(id) : 0;
    brush->terrainMaterialRoute=TerrainMaterialLibrary::current()->path();
    brush->terrainShaderIsBake = id==0 && !tfile->bakedMaterialInfo.isEmpty();
    brush->terrainShaderSource = TerrainMaterialSource::capture(*tfile,id);
    brush->terrainShaderTextureId = brush->texId;
    brush->terrainPickedShaderId = id;
    brush->terrainShaderTile = Game::route + "/" + (lowTile ? "lo/" : "hi/") + name;
}
void Terrain::paintProceduralMaterial(Brush *brush, int x, int z, float posx, float posz,
                                      float radiusMeters, int operation) {
    if (!TerrainMaterialMap::Enabled) return;
    if (!usesProceduralMaterial()) return;
    synchronizeMaterialLibrary();
    if (operation<TerrainMaterialMap::TexturePaint || operation>TerrainMaterialMap::FloodFill) return;
    if (!Game::writeEnabled || !editable || Game::serverClient || !brush) return;
    if (!procedural || !procedural->ready) { reportToolError(procedural ? procedural->error : "Procedural bitmap unavailable"); return; }
    if (!brush->useTexture || !brush->tex) { reportToolError("Procedural terrain paints shader IDs, not colors. Select an existing terrain shader texture."); return; }
    const bool exactPick = brush->terrainShaderTextureId == brush->texId && !brush->terrainShaderKey.isEmpty();
    int id = -1;
    const bool global=tfile->materialUidMapPresent;
    const auto library=TerrainMaterialLibrary::current();
    const auto definition=library->find(brush->terrainMaterialUid);
    if (global) {
        if (!tfile->materialUidMapValid || !definition || brush->terrainMaterialRoute!=library->path()) {
            reportToolError("Choose an existing material from this route's global list first"); return;
        }
        for (auto it=tfile->materialUids.cbegin();it!=tfile->materialUids.cend();++it)
            if (it.value()==definition->uid) { id=it.key(); break; }
    } else {
    if (brush->terrainMaterialUid) {
        reportToolError("This legacy procedural tile has no UiD table. Save it, switch to static, then enable with a global material to start a new map."); return;
    }
    // As the .t names it: an .ace for a .dds.
    const QString filename = ContentPath::authoredTextureName(QFileInfo(brush->tex->pathid).fileName());
    if (exactPick && brush->terrainShaderIsBake) {
        reportToolError("The baked composite is not a procedural source; pick an original source shader"); return;
    }
    for (int i=1; i<std::min(256,tfile->materialCount()); ++i) {
        bool matches = exactPick ? shaderKey(*tfile,i) == brush->terrainShaderKey
                                      : primaryName(*tfile,i).compare(filename,Qt::CaseInsensitive) == 0;
        if (matches && exactPick && brush->terrainShaderSource) {
            const auto target = TerrainMaterialSource::capture(*tfile,i);
            matches = target && target->key() == brush->terrainShaderSource->key();
        }
        if (!matches) continue;
        if (id >= 0 && shaderKey(*tfile,id) != shaderKey(*tfile,i)) { reportToolError("Ambiguous source texture: pick the intended shader from terrain first"); return; }
        id=i;
    }
    if (exactPick && brush->terrainShaderTile == Game::route + "/" + (lowTile ? "lo/" : "hi/") + name
        && brush->terrainPickedShaderId >= 1 && brush->terrainPickedShaderId < 256
        && shaderKey(*tfile,brush->terrainPickedShaderId) == brush->terrainShaderKey)
        id = brush->terrainPickedShaderId;
    }
    const bool importing = id < 0;
    if (importing && global) {
        for (int slot=0;slot<256;++slot) if (!tfile->materialUids.contains(slot)) { id=slot; break; }
        if (id<0) { reportToolError("Tile material map is full (256 local IDs)"); return; }
    } else if (importing) {
        if (!exactPick || !brush->terrainShaderSource) {
            reportToolError("Pick a source shader from a terrain palette tile first; its complete definition is needed for import."); return;
        }
        if (tfile->materialCount() < 0 || tfile->materialCount() >= 256) {
            reportToolError("Procedural shader palette is full (256 entries). No existing shader was replaced."); return;
        }
        id = tfile->materialCount();
    }
    getLocalCoords(x,z,posx,posz);
    const double scale=double(procedural->map.side())/gridLayout.terrainWorldSize;
    QSet<int> locked;
    for (int i=0; i<gridLayout.patchRecordCount(); ++i) if (texLocked[i]) locked.insert(i);
    auto apply=[&](bool dryRun) {
        if (operation==TerrainMaterialMap::TexturePaint)
            return procedural->map.paint(posx*scale,posz*scale,radiusMeters*scale,id,gridLayout.patchesPerSide,
                                          brush->brushshape ? *brush->brushshape : QImage(),locked,dryRun);
        if (!std::isfinite(posx) || !std::isfinite(posz) || posx<0 || posz<0
                || posx>=gridLayout.terrainWorldSize || posz>=gridLayout.terrainWorldSize)
            return QSet<int>();
        return procedural->map.fill(int(posx*scale),int(posz*scale),id,gridLayout.patchesPerSide,
                                     operation==TerrainMaterialMap::FillPatch,locked,dryRun);
    };
    const bool capture = Undo::NeedsTerrainMaterialSnapshot(this);
    if ((capture || importing) && apply(true).isEmpty()) return;
    QImage importedSource;
    if (importing && global) {
        if (!loadSource(proceduralSourceRoot(),definition->texture,importedSource,procedural->error,proceduralVariant)) {
            reportToolError(procedural->error); return;
        }
    } else if (importing) {
        // Import only for a real, unlocked, nonwhite paint stamp. Existing IDs
        // and cached outputs remain stable because the shader pair is appended.
        if (id!=tfile->materialCount()) {
            reportToolError("Cannot append to an inconsistent terrain shader table"); return;
        }
        if (!loadSource(proceduralSourceRoot(),brush->terrainShaderSource->normal.textures[0].filename,importedSource,procedural->error,proceduralVariant)) {
            reportToolError(procedural->error); return;
        }
    } else if (!procedural->ensureSource(*tfile,id,proceduralSourceRoot(),proceduralVariant)) {
        reportToolError(procedural->error); return;
    }
    // A retained editable tile may have released its source-image cache.
    // Synchronous painting needs every existing source before changing IDs.
    for (int sourceId : procedural->sourceIds) {
        if (!procedural->ensureSource(*tfile,sourceId,proceduralSourceRoot(),proceduralVariant)) {
            reportToolError(procedural->error); return;
        }
    }
    // Capture after validation, before palette/ID mutation, once per action.
    if (capture && !Undo::PushTerrainMaterial(this)) {
        reportToolError("Cannot capture procedural undo state"); return;
    }
    if (importing) {
        if (global) tfile->materialUids.insert(id,definition->uid);
        else id = brush->terrainShaderSource->appendTo(*tfile,procedural->error);
        if (id < 0) { reportToolError(procedural->error); return; }
        procedural->sources.insert(id,importedSource);
    }
    const auto changed = apply(false);
    if (changed.isEmpty()) return;
    groundCoverChanged();
    procedural->cancelPending(false); // Edits replace only their own miniature requests.
    procedural->sourceIds.insert(id);
    procedural->rememberLibrary(*tfile);
    procedural->changed = true;
    procedural->bakeCurrent = false;
    modified = true;
    if (procedural->patches.isEmpty()) procedural->patches.resize(gridLayout.patchRecordCount());
    QElapsedTimer timer; timer.start();
    for (int patch : changed) {
        procedural->editedPatches.insert(patch);
        procedural->gpuDirtyPatches.insert(patch);
        if (!procedural->patchKeys.isEmpty()) procedural->patchKeys[patch].clear();
        if (!procedural->recipeKeys.isEmpty()) procedural->recipeKeys[patch].clear();
        if (!TerrainMaterialMap::DirectGpuRendering) {
            procedural->patches[patch]=procedural->sharedPatch(
                    patch,gridLayout.patchesPerSide,true);
            if (procedural->patches[patch]) {
                procedural->patches[patch]->immediateUpload=true;
                // Upload immediately if the edit already owns a GL context; otherwise
                // the next draw uploads this result without the two-upload frame cap.
                if (RenderContext::ready()) proceduralTexture(patch);
            }
        } else {
            // The native ID texture is authoritative in the direct renderer.
            // Keep CPU generation available for fallback, but do not pay for it
            // on every brush stamp while the direct path is selected.
            procedural->patches[patch].reset();
        }
    }
    procedural->pruneCache();
    if (profileEnabled()) qInfo() << "Terrain material synchronously painted patches" << changed.size()
                                << "generation+upload ms" << timer.nsecsElapsed()/1e6;
}
QHash<QByteArray,QImage> Terrain::proceduralBakeMiniatures() const {
    QHash<QByteArray,QImage> miniatures;
    if (!procedural || gridLayout.patchesPerSide<=0
            || TerrainMaterialMap::BakedSide%gridLayout.patchesPerSide) return miniatures;
    const int side=TerrainMaterialMap::BakedSide/gridLayout.patchesPerSide;
    for (auto it=procedural->cache.constBegin();it!=procedural->cache.constEnd();++it) {
        if ((it.key().startsWith('S') || it.key().startsWith('P'))
                && it.value()->miniature.size()==QSize(side,side))
            miniatures.insert(it.key().mid(1),it.value()->miniature);
    }
    return miniatures;
}
bool Terrain::saveProceduralBake() {
    if (!TerrainMaterialMap::Enabled) return true;
    if (!usesProceduralMaterial()) return true;
    synchronizeMaterialLibrary();
    if (!procedural || !procedural->ready) return false;
    if (QFileInfo(primaryName(*tfile,0)).fileName()!=primaryName(*tfile,0)
            || primaryName(*tfile,0).contains('\\') || primaryName(*tfile,0).contains(':')) {
        qWarning() << "Refusing unsafe terrain bake filename"; return false;
    }
    if (!procedural->savedBakePath.isEmpty() || !procedural->savedMapPath.isEmpty()) {
        qWarning() << "Previous procedural save needs recovery before another save"; return false;
    }
    const QString settings=bakeSettingsKey(*tfile,proceduralSourceRoot(),gridLayout.patchesPerSide,
                                           proceduralVariant,procedural->map.side());
    const QString signature=TerrainMaterialMap::ValidateBakeOnLoad ? proceduralBakeSignature() : QString();
    const QString target=QDir(texturepath).filePath(primaryName(*tfile,0));
    bool fullBake=procedural->fullBakeRequired || settings!=procedural->bakeSettings
            || !procedural->bakeAvailable || !QFileInfo(target).isFile();
    if (TerrainMaterialMap::ValidateBakeOnLoad && storedBakeValidation(tfile->bakedMaterialInfo)!=signature)
        fullBake=true;
    if (!procedural->changed && !fullBake) {
        procedural->bakeAvailable=procedural->bakeCurrent=procedural->bakeShowsMap=true;
        return true;
    }
    // Check current source pixels too when writing a bake. No full ID-map hash
    // is needed: tracked patch edits and compact source/settings metadata suffice.
    // Decode only used sources, with no dependency on resident output or GL.
    QHash<int,QImage> bakeSources;
    const auto used=procedural->map.usedIds();
    bool sourceChanged=false;
    for (int id : used) {
        QImage image;
        if (settings==procedural->loadedSourcesKey && procedural->sources.contains(id)) image=procedural->sources.value(id);
        else if (sourceName(*tfile,id).isEmpty() || !loadSource(proceduralSourceRoot(),sourceName(*tfile,id),image,procedural->error,proceduralVariant)) {
            qWarning() << procedural->error; return false;
        }
        sourceChanged |= procedural->sources.contains(id) && procedural->sources[id]!=image;
        bakeSources.insert(id,image);
    }
    if (sourceChanged) {
        releaseProceduralTextures();
        fullBake=procedural->fullBakeRequired=true;
        procedural->bakeCurrent=false; modified=true;
    }
    procedural->sources=std::move(bakeSources); procedural->sourceIds=used;
    procedural->loadedSourcesKey=settings;
    procedural->collectCompleted();
    procedural->finishMiniatures();
    const auto miniatures=proceduralBakeMiniatures();
    if (profileEnabled()) qInfo() << "Terrain bake reusable miniature recipes" << miniatures.size();
    QElapsedTimer timer; timer.start();
    // Saving already waits for the bake. Assemble it (and generate/reduce any
    // cache misses) in the same four-worker pool, never in the render/upload path.
    struct BakeResult {
        QImage image;
        QVector<QByteArray> keys;
        AceDocument document;
        QString error;
    };
    auto bakeJob=std::make_shared<std::packaged_task<BakeResult()>>(
            [map=procedural->map, sources=procedural->sources, miniatures,
             keys=procedural->recipeKeys, previous=procedural->bakeImage,
             dirty=procedural->editedPatches, fullBake, target,
             count=gridLayout.patchesPerSide]() mutable {
                QImage base=fullBake ? QImage() : previous;
                if (!fullBake && base.isNull()) base=loadBakeImage(target);
                if (profileEnabled()) qInfo() << "Terrain bake mode" << (base.isNull()?"full":"incremental")
                                             << "dirty patches" << dirty.size();
                BakeResult output;
                output.image=map.bake(count,sources,miniatures,base,dirty,&keys);
                output.keys=std::move(keys);
                if (output.image.isNull()) return output;
                const QImage rgb=output.image.convertToFormat(QImage::Format_RGB888);
                AceWriteOptions options; options.encoding=AceEncoding::Dxt1;
                if (!AceDocument::fromPixels(rgb.constBits(),rgb.sizeInBytes(),rgb.width(),rgb.height(),
                                             3,options,output.document,output.error)) return output;
                // Patch miniatures are 4x4-block aligned. Preserve old compressed
                // blocks outside edited patches/halos, avoiding lossy recompression
                // drift after the CPU bake has been evicted and decoded from disk.
                AceDocument previousDocument;
                QString readError;
                if (!base.isNull() && count>0 && rgb.width()%count==0 && (rgb.width()/count)%4==0
                        && AceDocument::read(target,previousDocument,readError)
                        && previousDocument.surface()==18 && !previousDocument.hasAlpha()
                        && previousDocument.levels.size()==1 && previousDocument.levels[0].raw
                        && previousDocument.levels[0].width==rgb.width()
                        && previousDocument.levels[0].height==rgb.height()
                        && previousDocument.levels[0].data.size()==output.document.levels[0].data.size()) {
                    const int blocks=rgb.width()/4, patchSide=rgb.width()/count;
                    auto &encoded=output.document.levels[0].data;
                    const auto &old=previousDocument.levels[0].data;
                    for (int z=0;z<rgb.height()/4;++z) for (int x=0;x<blocks;++x)
                        if (!dirty.contains((z*4/patchSide)*count+x*4/patchSide))
                            memcpy(encoded.data()+(z*blocks+x)*8,old.constData()+(z*blocks+x)*8,8);
                }
                return output;
             });
    auto result=bakeJob->get_future();
    materialPool().start(QRunnable::create([bakeJob] { (*bakeJob)(); }),1);
    QImage image;
    AceDocument bakeDocument;
    try {
        auto output=result.get();
        if (!output.error.isEmpty()) { qWarning() << output.error; return false; }
        image=std::move(output.image);
        bakeDocument=std::move(output.document);
        procedural->recipeKeys=std::move(output.keys);
    }
    catch (...) { qWarning() << "Cannot generate terrain bake" << name; return false; }
    if (image.isNull()) { qWarning() << "Cannot synthesize terrain bake" << name; return false; }
    const QString backup=target+".bk";
    if (!QDir().mkpath(QFileInfo(target).path())) { qWarning()<<"Cannot create bake directory"<<target;return false; }
    const bool existed=QFileInfo::exists(target);
    if (existed && (!QFileInfo(target).isFile()
            || (QFile::exists(backup) && !QFile::remove(backup)) || !QFile::copy(target,backup))) {
        qWarning() << "Cannot back up terrain bake" << target; return false;
    }
    if (!bakeDocument.write(target,false,procedural->error)) {
        qWarning() << procedural->error; return false; // QSaveFile left old ACE intact.
    }
    procedural->savedBakePath=target; procedural->backupBakePath=backup;
    procedural->bakeWritten=true; procedural->bakeExisted=existed;
    procedural->previousBakeInfo=tfile->bakedMaterialInfo;
    procedural->previousContentRevision=tfile->materialContentRevision;
    procedural->previousSeasonalBakes=tfile->seasonalBakes;
    procedural->pendingBakeImage=image;
    procedural->pendingBakeSettings=settings;
    procedural->previousPatchData=capturePatchMaterials(*tfile);
    for (auto &set:tfile->patchSets) {
        const int side=set.patchesPerSide.value_or(0);
        if (!side) continue;
        for (size_t i=0;i<set.patches.size();++i) {
            auto &p=set.patches[i]; p.shaderIndex=0;
            p.uv={float(i%side)/side,float(i/side)/side,
                  1.0f/gridLayout.sampleCount,0,0,1.0f/gridLayout.sampleCount};
        }
    }
    // Preserve v1 palette semantics, but never present a stale validation hash
    // as current. Unchecked saves get a cheap unique output revision instead.
    if (procedural->changed || !tfile->materialContentRevision) ++tfile->materialContentRevision;
    TFile::BakeRecord record;
    record.revision=tfile->materialContentRevision;record.resolution=TerrainMaterialMap::BakedSide;
    record.settings=bakeOptionsKey(gridLayout.patchesPerSide,proceduralVariant,procedural->map.side());
    record.sources=bakeSourcesKey(*tfile,proceduralSourceRoot(),proceduralVariant);record.validation=signature.mid(3);
    tfile->seasonalBakes.insert(proceduralVariant,record);
    tfile->selectBakeVariant(proceduralVariant);
    if (profileEnabled()) qInfo() << "Terrain bake synthesis+DXT1 ACE save ms" << timer.nsecsElapsed()/1e6;
    return true;
}
bool Terrain::saveProceduralMap(const QString &directory, QString &previousReference) {
    previousReference = tfile->sampleMaterialBuffer;
    if (!TerrainMaterialMap::Enabled) return true;
    if (!usesProceduralMaterial()) return true;
    if (!procedural || !procedural->ready) { qWarning() << "Refusing to save unavailable procedural map" << name; return false; }
    if (!procedural->savedMapPath.isEmpty() && !procedural->rollbackMapSave()) {
        qWarning() << "Cannot restore procedural map; refusing to overwrite its backup" << procedural->backupMapPath;
        return false;
    }
    const QString ref = name + "_materials.pmap";
    if (!procedural->changed && previousReference == ref && QFileInfo::exists(QDir(directory).filePath(ref))) return true;
    const QString target = QDir(directory).filePath(ref);
    const QString backup = target + ".bk";
    const QString previous = QDir(directory).filePath(previousReference);
    // Also migrate the previously referenced hash-named map on the next edit/save.
    const QString old = QFile::exists(previous) ? previous
            : (QFile::exists(target) ? target : QString());
    if (old != target && QFileInfo(target).isFile()) {
        qWarning() << "Refusing to overwrite a different existing procedural map" << target;
        return false;
    }
    if (!old.isEmpty()) {
        if (!QFileInfo(old).isFile()
                || (QFile::exists(backup) && !QFile::remove(backup))
                || !QFile::rename(old, backup)) {
            qWarning() << "Cannot rotate procedural map backup" << old << backup;
            return false;
        }
    }
    procedural->savedMapPath = target;
    procedural->oldMapPath = old;
    procedural->backupMapPath = backup;
    if (!procedural->map.write(target,procedural->error)) {
        qWarning() << procedural->error;
        proceduralSaveFailed();
        return false;
    }
    procedural->mapWritten = true;
    tfile->sampleMaterialBuffer = ref;
    return true;
}
void Terrain::proceduralSaveFailed() {
    if (procedural && !procedural->savedMapPath.isEmpty() && !procedural->rollbackMapSave())
        qWarning() << "Procedural map rollback failed; recover from" << procedural->backupMapPath;
    if (!procedural || procedural->savedBakePath.isEmpty()) return;
    bool restored=true;
    if (procedural->bakeWritten) {
        restored=!QFile::exists(procedural->savedBakePath) || QFile::remove(procedural->savedBakePath);
        if (restored && procedural->bakeExisted)
            restored=QFile::copy(procedural->backupBakePath,procedural->savedBakePath);
    }
    if (!procedural->previousPatchData.empty()) {
        restorePatchMaterials(*tfile,procedural->previousPatchData);
        tfile->bakedMaterialInfo=procedural->previousBakeInfo;
        tfile->materialContentRevision=procedural->previousContentRevision;
        tfile->seasonalBakes=procedural->previousSeasonalBakes;
    }
    if (!restored) { qWarning() << "Terrain bake rollback failed; recover from" << procedural->backupBakePath; return; }
    procedural->savedBakePath.clear(); procedural->backupBakePath.clear();
    procedural->pendingBakeImage=QImage(); procedural->pendingBakeSettings.clear();
    procedural->previousPatchData.clear(); procedural->bakeWritten=false;
}
void Terrain::proceduralSaveCompleted() {
    if (!procedural || !procedural->ready) return;
    // A successful save can replace the stable file. Never retry its old recipe.
    procedural->prefetchBakeKey.clear();
    procedural->prefetchBakePath.clear();
    if (!procedural->savedBakePath.isEmpty()) {
        // Never destroy/mutate an asynchronously loading ordinary Texture. Retire
        // its lookup key; existing users keep their object, new requests load the
        // newly committed file. This is deliberately not a general TexLib rewrite.
        const QString path=QDir::cleanPath(procedural->savedBakePath).replace('\\','/');
        for (auto &entry : TexLib::mtex) if (entry.second) {
            auto &keys=entry.second->hashid; // UI-owned lookup aliases, not loader-owned path/pixels.
            keys.erase(std::remove_if(keys.begin(),keys.end(),[&](const QString &key) {
                return QDir::cleanPath(key).replace('\\','/').compare(path,Qt::CaseInsensitive)==0;
            }),keys.end());
        }
        clearStaticTextureRefs();
        procedural->savedBakePath.clear(); procedural->backupBakePath.clear();
        for (int patch=0;patch<gridLayout.patchRecordCount();++patch) uniqueTex[patch]=false;
        for (auto it=procedural->cache.begin();it!=procedural->cache.end();) {
            if (it.key().startsWith("B:")) it=procedural->cache.erase(it); else ++it;
        }
        procedural->previousPatchData.clear(); procedural->bakeWritten=false;
        procedural->bakeAvailable=procedural->bakeCurrent=procedural->bakeShowsMap=true;
        procedural->bakeImage=std::move(procedural->pendingBakeImage);
        procedural->bakeSettings=std::move(procedural->pendingBakeSettings);
        procedural->fullBakeRequired=false;
    }
    procedural->cancelPending(false);
    procedural->finishMiniatures();
    procedural->patchKeys.clear();
    procedural->savedMapPath.clear();
    procedural->oldMapPath.clear();
    procedural->backupMapPath.clear();
    procedural->mapWritten = false;
    if (!procedural->patches.isEmpty()) {
        for (int i=0; i<procedural->patches.size(); ++i) {
            auto &material=procedural->patches[i];
            if (!material || !material->privateEdit) continue;
            material=shareMaterial(material);
            if (!material->privateEdit)
                procedural->cache.insert("S"+procedural->recipe(i,gridLayout.patchesPerSide),material);
        }
        for (auto it=procedural->cache.begin();it!=procedural->cache.end();) {
            if (it.key().startsWith('P')) it=procedural->cache.erase(it); else ++it;
        }
        // Drop obsolete immutable entries after deduplication.
        procedural->pruneCache();
    }
    procedural->editedPatches.clear();
    procedural->changed=false;
}
