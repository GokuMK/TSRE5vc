/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/shape/E3dShape.h>
#include <tsre/ErrorMessage.h>
#include <tsre/ErrorMessagesLib.h>
#include <tsre/fileFunctions/ContentPath.h>
#include <tsre/maszyna/E3dFile.h>
#include <tsre/maszyna/MaszynaMaterial.h>
#include <tsre/maszyna/MaszynaPaths.h>
#include <tsre/math3d/GLMatrix.h>
#include <tsre/renderer/Mesh.h>
#include <tsre/renderer/RenderItem.h>
#include <tsre/renderer/RenderQueue.h>
#include <tsre/renderer/Renderer.h>
#include <tsre/renderer/SelectionId.h>
#include <tsre/shape/MstsMaterials.h>
#include <tsre/shape/ShapeLoader.h>
#include <tsre/texture/TexLib.h>
#include <tsre/texture/Texture.h>
#include <tsre/texture/TextureAlpha.h>
#include <tsre/world/TerrainSeason.h>
#include <tsre/Game.h>
#include <shapeViewer/ContentHierarchyInfo.h>
#include <shapeViewer/ShapeHierarchyInfo.h>
#include <shapeViewer/ShapeTextureInfo.h>
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

constexpr unsigned GlClampToEdge = 0x812F;
constexpr float PlainGrey = 0.5f;

// The renderer's copy of a model's geometry, freed with the model.
struct DrawnMesh {
    MeshHandle mesh;
    ~DrawnMesh() { Meshes::release(mesh); }
};

bool turnsInsideOut(const float *m) {
    const float det = m[0] * (m[5] * m[10] - m[6] * m[9])
            - m[4] * (m[1] * m[10] - m[2] * m[9])
            + m[8] * (m[1] * m[6] - m[2] * m[5]);
    return det < 0.0f;
}

void retire(QVector<RenderItem *> &items) {
    for (RenderItem *item : items)
        if (item != nullptr)
            Renderer::retirePacket(item);
    items.clear();
}

// A texture's alpha, Unknown until it has been read; one that will never
// load has nothing to wait for.
unsigned char alphaOf(int textureId) {
    const auto found = TexLib::mtex.find(textureId);
    if (found == TexLib::mtex.end() || found->second == nullptr)
        return TextureAlpha::Opaque;
    const Texture *texture = found->second;
    if (texture->missing || texture->error)
        return TextureAlpha::Opaque;
    return texture->loaded || texture->released ? texture->alphaClass.load() : TextureAlpha::Unknown;
}

}

E3dShape::E3dShape(QString pathid, QString name, QString texPath) {
    pathid.replace(QLatin1Char('\\'), QLatin1Char('/'));
    texPath.replace(QLatin1Char('\\'), QLatin1Char('/'));
    this->pathid = ContentPath::normalize(pathid);
    this->name = name;
    this->texPath = ContentPath::normalize(texPath);
    state.emplace_back();
}

E3dShape::~E3dShape() {
    ShapeLoader::cancel(this);
    retirePackets();
    for (State &s : state)
        resetState(s);
    for (Material &material : materials)
        releaseTextures(material);
    for (Repaint &repaint : repaints)
        for (Material &slot : repaint.slot)
            releaseTextures(slot);
}

float E3dShape::getSize() const {
    return model != nullptr ? model->radius * 2.0f : 0.0f;
}

const float *E3dShape::getBound() const {
    static const float none[6] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    return model != nullptr ? model->bound : none;
}

bool E3dShape::getBoxPoints(QVector<float> &points) {
    if (!isLoaded())
        return false;
    const float *bound = model->bound;
    for (int i = 0; i < 2; ++i)
        for (int j = 4; j < 6; ++j)
            points << bound[i] << bound[2] << bound[j] << bound[i] << bound[3] << bound[j];
    for (int i = 0; i < 2; ++i)
        for (int j = 2; j < 4; ++j)
            points << bound[i] << bound[j] << bound[4] << bound[i] << bound[j] << bound[5];
    for (int i = 4; i < 6; ++i)
        for (int j = 2; j < 4; ++j)
            points << bound[0] << bound[j] << bound[i] << bound[1] << bound[j] << bound[i];
    return true;
}

// The file and its materials: everything that does not need the main thread.
bool E3dShape::read() {
    QString error;
    model = E3dFile::read(pathid, &error, freshRead);
    if (model == nullptr) {
        failure = error;
        return false;
    }
    // Its .sd beside it (task shapes 18), its season folder on TSRE's one.
    ShapeMetadata::read(pathid, metadata, &metadataError);
    lookup = maszynaLookups ? MaszynaPaths::Lookup::maszyna(MaszynaPaths::vehicleFolder(pathid, texPath))
                            : MaszynaPaths::Lookup::tsre(texPath + TerrainSeason::shapeTextureDirectory(metadata.alternative, Game::season));
    materials.resize(model->materialNames.size());
    for (int i = 1; i < materials.size(); ++i) {
        materials[i].name = model->materialNames[i];
        materials[i].source = MaszynaMaterial::find(materials[i].name, lookup);
    }
    MaszynaPaths::logLookups(QFileInfo(pathid).fileName());
    return true;
}

void E3dShape::registerTextures(Material &material) {
    if (material.registered || material.source == nullptr)
        return;
    material.registered = true;
    if (!material.source->base.isEmpty())
        material.texture = TexLib::addTex(material.source->base);
    if (!material.source->normal.isEmpty())
        material.normal = TexLib::addTex(material.source->normal, false, TexLib::Data);
    if (!material.source->orm.isEmpty())
        material.orm = TexLib::addTex(material.source->orm, false, TexLib::Data);
    else if (!material.source->specGlossMap.isEmpty())
        // MaSzyna's specgloss map in the metallic-roughness slot (task
        // maszyna 04), read by its own channels (addPacket).
        material.orm = TexLib::addTex(material.source->specGlossMap, false, TexLib::Data);
    if (!material.source->mask.isEmpty())
        material.mask = TexLib::addTex(material.source->mask, false, TexLib::Data);
}

void E3dShape::releaseTextures(Material &material) {
    for (int *id : {&material.texture, &material.normal, &material.orm, &material.mask})
        if (*id >= 0) {
            TexLib::delRef(*id);
            *id = -1;
        }
    material.registered = false;
}

void E3dShape::report(const Material &material) {
    if (material.source == nullptr || (material.source->found && (material.source->baseName.isEmpty() || !material.source->base.isEmpty())))
        return;
    const QByteArray topic = "material " + material.name.toUtf8();
    if (!firstReport(pathid, topic.constData()))
        return;
    QString text;
    if (lookup.rules == MaszynaPaths::Lookup::Rules::Maszyna)
        //% "Model %1: its material or texture %2 was not found (tried from %3 and the shared folders)."
        text = qtTrId("maszyna.e3d.material.missing").arg(pathid.section('/', -1), material.name, lookup.folder);
    else if (MaszynaPaths::clean(material.name, lookup.rules).text.startsWith(QLatin1String("dynamic/"), Qt::CaseInsensitive))
        //% "Model %1: its material or texture %2 is a vehicle's; a model placed in a route takes its textures from %3."
        text = qtTrId("maszyna.e3d.material.vehicle").arg(pathid.section('/', -1), material.name, lookup.folder);
    else
        //% "Model %1: its material or texture %2 was not found in %3 (names as written)."
        text = qtTrId("maszyna.e3d.material.missing.tsre").arg(pathid.section('/', -1), material.name, lookup.folder);
    ErrorMessagesLib::PushErrorMessage(new ErrorMessage(ErrorMessage::Type_Warning, ErrorMessage::Source_World, text, pathid));
}

// What each part shows at rest (restOwn, restShowing) and with its lamps on
// (restShowingLit). By TSRE's rules, as MaSzyna's scenery shows a placed
// model (TModel3d::instance_parts): Light_On00 to Light_On07 shown and
// Light_Off00 to Light_Off07 hidden while lit, and only the season's
// *_variant.
void E3dShape::restVisibility() {
    const std::vector<E3dModel::Part> &parts = model->parts;
    restOwn.resize(parts.size());
    for (size_t i = 0; i < parts.size(); ++i)
        restOwn[i] = !parts[i].startsHidden;
    std::vector<unsigned char> lit;
    lamps = false;
    if (!maszynaLookups) {
        const QString season = Game::season.isEmpty() ? QStringLiteral("summer") : Game::season.toLower();
        for (const char *variant : {"winter", "spring", "summer", "autumn"}) {
            const auto found = model->byName.constFind(QLatin1String(variant) + QLatin1String("_variant"));
            if (found != model->byName.constEnd())
                restOwn[size_t(found.value())] = season == QLatin1String(variant);
        }
        lit = restOwn;
        for (int lamp = 0; lamp < 8; ++lamp) {
            const QString number = QStringLiteral("%1").arg(lamp, 2, 10, QLatin1Char('0'));
            const auto on = model->byName.constFind(QLatin1String("light_on") + number);
            const auto off = model->byName.constFind(QLatin1String("light_off") + number);
            if (on != model->byName.constEnd()) {
                lit[size_t(on.value())] = 1;
                lamps = true;
            }
            if (off != model->byName.constEnd()) {
                lit[size_t(off.value())] = 0;
                lamps = true;
            }
        }
    }
    const auto showing = [&parts](const std::vector<unsigned char> &own, std::vector<unsigned char> &out) {
        out.resize(parts.size());
        for (size_t i = 0; i < parts.size(); ++i)
            out[i] = own[i] && (parts[i].parent < 0 || out[size_t(parts[i].parent)]);
    };
    showing(restOwn, restShowing);
    if (lamps)
        showing(lit, restShowingLit);
    else
        restShowingLit.clear();
}

// What needs the main thread: the mesh, once per model, and the textures.
void E3dShape::finishLoad() {
    const std::vector<E3dModel::Part> &parts = model->parts;
    restWorld.resize(parts.size() * 16);
    for (size_t i = 0; i < parts.size(); ++i)
        std::copy(parts[i].world, parts[i].world + 16, restWorld.data() + i * 16);
    restVisibility();
    reportMetadata();
    if (model->drawn == nullptr && !model->vertices.empty()) {
        MeshData data;
        data.layout = RenderItem::PBR;
        data.vertices = std::move(model->vertices);
        data.indices = std::move(model->indices);
        data.indexType = model->indexBytes == 4 ? RenderItem::INDEX_U32 : RenderItem::INDEX_U16;
        auto drawn = std::make_shared<DrawnMesh>();
        drawn->mesh = Meshes::create(std::move(data));
        model->drawn = drawn;
    }
    if (model->drawn != nullptr)
        mesh = static_cast<const DrawnMesh *>(model->drawn.get())->mesh;
    for (Material &material : materials) {
        registerTextures(material);
        report(material);
    }
}

// What its .sd could not give (task shapes 18), once a load. An .sd shared
// with the S file of its name beside it is fine: its positions mean one
// place on both (task shapes 20).
void E3dShape::reportMetadata() {
    const QString sd = ContentPath::withExtension(pathid, "sd");
    if (!metadataError.isEmpty() && firstReport(pathid, "e3d sd"))
        ErrorMessagesLib::PushErrorMessage(new ErrorMessage(ErrorMessage::Type_Warning, ErrorMessage::Source_World,
                //% "Model %1: its %2 could not be read: %3"
                qtTrId("maszyna.e3d.sd.failed").arg(pathid.section('/', -1), sd.section('/', -1), metadataError), pathid));
}

// Snap points as an S file's (SFileLegacy::addSnapablePoints): along the
// first box, else the model's bounds, in the model's space.
void E3dShape::addSnapablePoints(QVector<float> &out) {
    if (!isLoaded())
        return;
    const bool box = !metadata.boxes.empty();
    const float x0 = box ? metadata.boxes[0][0] : model->bound[1], x1 = box ? metadata.boxes[0][3] : model->bound[0];
    const float z0 = box ? metadata.boxes[0][2] : model->bound[5], z1 = box ? metadata.boxes[0][5] : model->bound[4];
    if (std::abs(z1 - z0) > std::abs(x1 - x0) * 4.0f)
        out << (x0 + x1) * 0.5f << 0.0f << z0 << (x0 + x1) * 0.5f << 0.0f << z1;
    else
        out << x0 << 0.0f << (z0 + z1) * 0.5f << x1 << 0.0f << (z0 + z1) * 0.5f;
}

void E3dShape::load() {
    if (!read()) {
        adopt(*this);
        return;
    }
    finishLoad();
    loaded = 1;
}

bool E3dShape::setLoadOptions(const ShapeLoadOptions &options) {
    if (loaded != 0)
        return false;
    maszynaLookups = options.value(QString::fromLatin1(ShapeLoadOption::MaszynaLookups), false).toBool();
    return true;
}

ComplexShape *E3dShape::detachedCopy() const {
    auto *copy = new E3dShape(pathid, name, texPath);
    copy->freshRead = freshRead;
    copy->maszynaLookups = maszynaLookups;
    return copy;
}

void E3dShape::loadDetached() {
    loaded = read() ? 1 : 2;
}

void E3dShape::adopt(ComplexShape &copy) {
    auto *o = dynamic_cast<E3dShape *>(&copy);
    if (o == nullptr)
        return;
    if (o != this && (loaded != 0))
        return;
    if (o->model == nullptr) {
        loaded = 2;
        if (firstReport(pathid, "e3d load"))
            ErrorMessagesLib::PushErrorMessage(new ErrorMessage(ErrorMessage::Type_Error, ErrorMessage::Source_World,
                    //% "Model %1 could not be read: %2"
                    qtTrId("maszyna.e3d.load.failed").arg(pathid.section('/', -1), o->failure), pathid));
        return;
    }
    model = o->model;
    lookup = o->lookup;
    materials = o->materials;
    if (o != this) {
        metadata = o->metadata;
        metadataError = o->metadataError;
    }
    finishLoad();
    freshRead = false;
    loaded = 1;
}

void E3dShape::retirePool(Pool &pool) {
    retire(pool.items);
}

void E3dShape::retirePackets() {
    for (PacketSet &set : sets)
        retire(set.owned);
    sets.clear();
    for (State &s : state)
        for (Pool &pool : s.pools)
            retirePool(pool);
}

void E3dShape::resetState(State &s) {
    for (Pool &pool : s.pools)
        retirePool(pool);
    s = State();
}

void E3dShape::reload() {
    ShapeLoader::cancel(this);
    retirePackets();
    for (State &s : state) {
        const bool free = s.free;
        const int repaint = s.repaint;
        const QHash<QString, float> lights = s.lights;
        resetState(s);
        s.free = free;
        s.repaint = repaint;
        s.lights = lights;
        s.lightsStale = true;
    }
    for (Material &material : materials)
        releaseTextures(material);
    for (Repaint &repaint : repaints) {
        for (Material &slot : repaint.slot)
            releaseTextures(slot);
        repaint.made = false;
    }
    materials.clear();
    model.reset();
    mesh = MeshHandle();
    drawnLights.clear();
    metadata = ShapeMetadata();
    metadataError.clear();
    MaszynaMaterial::forget();
    freshRead = true;
    loaded = 0;
    forgetReports(pathid);
}

unsigned int E3dShape::newState() {
    for (size_t i = 1; i < state.size(); ++i)
        if (state[i].free) {
            state[i].free = false;
            return unsigned(i);
        }
    state.emplace_back();
    return unsigned(state.size() - 1);
}

void E3dShape::releaseState(unsigned int stateId) {
    if (stateId == 0 || stateId >= unsigned(state.size()))
        return;
    drawnLights.resetState(stateId);
    resetState(state[stateId]);
    state[stateId].free = true;
}

void E3dShape::setAnimated(unsigned int, bool) {
}

void E3dShape::updateSim(float, unsigned int) {
}

void E3dShape::setCurrentDistanceLevel(unsigned int stateId, int level) {
    if (stateId < unsigned(state.size()))
        state[stateId].level = level;
}

int E3dShape::distanceLevelCount() const {
    return model != nullptr ? int(model->levelLimits.size()) : 0;
}

// ShapeLod adds the shape's radius when it chooses; MaSzyna's limits are from
// its origin.
float E3dShape::distanceLevelDistance(int level) const {
    if (level < 0 || level >= distanceLevelCount())
        return 0.0f;
    return model->levelLimits[size_t(level)] - model->radius;
}

int E3dShape::levelOf(const State &s) const {
    return std::clamp(s.level, 0, std::max(distanceLevelCount() - 1, 0));
}

void E3dShape::setShown(State &s, int part, bool on) {
    const std::vector<E3dModel::Part> &parts = model->parts;
    if (s.shown.empty()) {
        s.shown = restOwn;
        s.showing.resize(parts.size());
    }
    s.shown[size_t(part)] = on;
    for (size_t i = 0; i < parts.size(); ++i)
        s.showing[i] = s.shown[i] && (parts[i].parent < 0 || s.showing[size_t(parts[i].parent)]);
}

void E3dShape::enableSubObjByName(unsigned int stateId, const QString &name, bool val) {
    if (!isLoaded() || stateId >= unsigned(state.size()))
        return;
    const auto found = model->byName.constFind(name.toLower());
    if (found != model->byName.constEnd())
        setShown(state[stateId], found.value(), val);
}

void E3dShape::enableSubObjByNameQueue(unsigned int stateId, const QString &name, bool val) {
    enableSubObjByName(stateId, name, val);
}

void E3dShape::enablePart(unsigned int uid, unsigned int stateId) {
    if (isLoaded() && stateId < unsigned(state.size()) && uid < unsigned(model->parts.size()))
        setShown(state[stateId], int(uid), true);
}

void E3dShape::disablePart(unsigned int uid, unsigned int stateId) {
    if (isLoaded() && stateId < unsigned(state.size()) && uid < unsigned(model->parts.size()))
        setShown(state[stateId], int(uid), false);
}

void E3dShape::setRepaint(unsigned int stateId, const QString &repaint) {
    if (stateId >= unsigned(state.size()))
        return;
    const QString key = repaintKey(repaint);
    if (key.isEmpty()) {
        state[stateId].repaint = -1;
        return;
    }
    auto found = repaintByName.constFind(key);
    if (found == repaintByName.constEnd()) {
        Repaint made;
        made.name = key;
        repaints.push_back(made);
        found = repaintByName.insert(key, repaints.size() - 1);
    }
    state[stateId].repaint = found.value();
}

QString E3dShape::imageKey(const QString &name) {
    QString file = QString(name).replace(QLatin1Char('\\'), QLatin1Char('/')).section(QLatin1Char('/'), -1).toLower();
    for (const char *extension : {".dds", ".ktx2", ".png", ".tga", ".bmp", ".jpg", ".jpeg", ".ace"})
        if (file.endsWith(QLatin1String(extension))) {
            file.chop(int(std::strlen(extension)));
            break;
        }
    return file;
}

void E3dShape::setTextureOverride(unsigned int stateId, const QString &image, unsigned int textureObject,
                                  ShapeDisplays::Display::Surface surface) {
    if (stateId == 0 || stateId >= unsigned(state.size()))
        return;
    const QString key = imageKey(image);
    if (textureObject == 0)
        state[stateId].overrides.remove(key);
    else
        state[stateId].overrides[key] = {textureObject, surface};
}

void E3dShape::setClassLight(unsigned int stateId, const QString &partClass, float level) {
    if (stateId >= unsigned(state.size()))
        return;
    State &s = state[stateId];
    const QString key = partClass.toLower();
    level = level > 0.0f ? std::min(level, 1.0f) : 0.0f;
    if (s.lights.value(key, 0.0f) == level)
        return;
    if (level > 0.0f)
        s.lights.insert(key, level);
    else
        s.lights.remove(key);
    s.lightsStale = true;
}

// The lights by name as the model's sections, once something changed.
void E3dShape::matchLights(State &s) const {
    if (!s.lightsStale)
        return;
    s.lightsStale = false;
    s.classLight.assign(size_t(model->sections.size()), 0.0f);
    s.litClasses = 0;
    s.wholeLight = 0.0f;
    // None with its .sd's ESD_TSRESelfLit ( Off ) (task renderer 49): its
    // interior lit by the lamps placed in it (dusk parts and lamps glow
    // still).
    if (metadata.selfLit == ShapeLights::SelfLit::Off)
        return;
    s.wholeLight = s.lights.value(QString(), 0.0f);
    for (auto light = s.lights.cbegin(); light != s.lights.cend(); ++light) {
        const qsizetype section = model->sections.indexOf(light.key());
        if (section >= 0) {
            s.classLight[size_t(section)] = light.value();
            ++s.litClasses;
        }
    }
}

// A repaint as its sets are keyed: in lower case by MaSzyna's rules, as
// written by TSRE's; MaSzyna's "none" is no repaint.
QString E3dShape::repaintKey(const QString &repaint) const {
    if (repaint.compare(QLatin1String("none"), Qt::CaseInsensitive) == 0)
        return QString();
    return maszynaLookups ? repaint.toLower() : repaint;
}

// A repaint's slots, as material_data::assign fills them: a|b|c by position,
// else <skin>,1 to <skin>,4 while they exist, else <skin> in slot 1.
QStringList E3dShape::repaintMaterials(const QString &repaint) const {
    QStringList names;
    if (repaint.contains(QLatin1Char('|')))
        return repaint.split(QLatin1Char('|'));
    for (int slot = 1; slot <= SlotCount; ++slot) {
        const QString name = repaint + QLatin1Char(',') + QString::number(slot);
        if (!MaszynaMaterial::exists(name, lookup))
            break;
        names << name;
    }
    if (names.isEmpty())
        names << repaint;
    return names;
}

void E3dShape::makeRepaint(Repaint &repaint) {
    repaint.made = true;
    const QStringList names = repaintMaterials(repaint.name);
    for (int slot = 0; slot < SlotCount && slot < names.size(); ++slot) {
        Material &material = repaint.slot[slot];
        material.name = names[slot];
        material.source = MaszynaMaterial::find(names[slot], lookup);
        registerTextures(material);
        report(material);
    }
}

bool E3dShape::cpuTriangleParts(const QString &path, std::vector<TrianglePart> &parts) {
    parts.clear();
    // Parsed here: the shared model's vertices go to the renderer on the
    // main thread.
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QString error;
    const std::shared_ptr<E3dModel> model = E3dFile::parse(file.readAll(), &error);
    if (!model || model->levelParts.empty())
        return false;
    const E3dModel &m = *model;
    const auto indexAt = [&m](unsigned i) -> unsigned {
        const char *data = m.indices.constData();
        if (m.indexBytes == 4) {
            quint32 v;
            std::memcpy(&v, data + size_t(i) * 4, 4);
            return v;
        }
        quint16 v;
        std::memcpy(&v, data + size_t(i) * 2, 2);
        return v;
    };
    for (int index : m.levelParts.front()) {
        if (index < 0 || size_t(index) >= m.parts.size())
            continue;
        const E3dModel::Part &part = m.parts[size_t(index)];
        bool hidden = false;
        for (int at = index; at >= 0 && !hidden; at = m.parts[size_t(at)].parent)
            hidden = m.parts[size_t(at)].startsHidden;
        if (hidden || part.kind != E3dModel::Kind::Mesh || part.vertexCount == 0)
            continue;
        TrianglePart out;
        out.surface = (part.passes & E3dModel::Opaque) != 0 || part.passes == 0 ? TrianglePart::Surface::Opaque
                : (part.passes & E3dModel::BySlot) != 0 ? TrianglePart::Surface::AlphaTest
                                                         : TrianglePart::Surface::Blended;
        const unsigned n = part.indexCount > 0 ? part.indexCount : part.vertexCount;
        for (unsigned k = 0; k < n; ++k) {
            const unsigned vertex = part.firstVertex + (part.indexCount > 0 ? indexAt(part.firstIndex + k) : k);
            if (size_t(vertex) * E3dModel::VertexFloats + 2 >= m.vertices.size())
                break;
            const float *v = m.vertices.data() + size_t(vertex) * E3dModel::VertexFloats;
            for (int r = 0; r < 3; ++r)
                out.triangles.push_back(part.world[r] * v[0] + part.world[4 + r] * v[1] + part.world[8 + r] * v[2]
                                        + part.world[12 + r]);
        }
        out.triangles.resize(out.triangles.size() - out.triangles.size() % 9);
        if (!out.triangles.empty())
            parts.push_back(std::move(out));
    }
    return true;
}

int E3dShape::partCount() const {
    return model != nullptr ? int(model->parts.size()) : 0;
}

bool E3dShape::partShown(unsigned int stateId, int part) const {
    if (!isLoaded() || part < 0 || stateId >= unsigned(state.size()))
        return true;
    const std::vector<unsigned char> &showing = !state[stateId].showing.empty() ? state[stateId].showing : restShowing;
    return size_t(part) >= showing.size() || showing[size_t(part)] != 0;
}

QString E3dShape::partName(int part) const {
    if (part < 0 || part >= partCount())
        return QString();
    const int index = model->parts[size_t(part)].name;
    return index >= 0 ? model->names[index] : QString();
}

int E3dShape::partParent(int part) const {
    return part >= 0 && part < partCount() ? model->parts[size_t(part)].parent : -1;
}

bool E3dShape::partRest(int part, float *out) const {
    if (part < 0 || part >= partCount())
        return false;
    std::copy(model->parts[size_t(part)].rest, model->parts[size_t(part)].rest + 16, out);
    return true;
}

void E3dShape::setPartTransform(unsigned int stateId, int part, const float *local) {
    if (stateId >= unsigned(state.size()) || part < 0 || part >= partCount())
        return;
    State &s = state[stateId];
    const std::vector<E3dModel::Part> &parts = model->parts;
    if (local == nullptr) {
        if (s.posed.empty() || !s.posed[size_t(part)])
            return;
        s.posed[size_t(part)] = 0;
        --s.posedParts;
    } else {
        if (s.posed.empty()) {
            s.posed.assign(parts.size(), 0);
            s.locals.resize(parts.size() * 16);
        }
        float *kept = s.locals.data() + size_t(part) * 16;
        if (s.posed[size_t(part)]) {
            if (std::memcmp(kept, local, 16 * sizeof(float)) == 0)
                return;
            std::copy(local, local + 16, kept);
            s.worldStale = true;
            return;
        }
        std::copy(local, local + 16, kept);
        s.posed[size_t(part)] = 1;
        ++s.posedParts;
    }
    s.moved.assign(parts.size(), 0);
    for (size_t i = 0; i < parts.size(); ++i)
        s.moved[i] = s.posed[i] || (parts[i].parent >= 0 && s.moved[size_t(parts[i].parent)]);
    s.worldStale = true;
}

void E3dShape::clearPose(unsigned int stateId) {
    if (stateId >= unsigned(state.size()))
        return;
    State &s = state[stateId];
    for (Pool &pool : s.pools)
        retirePool(pool);
    s.pools.clear();
    s.posed.clear();
    s.locals.clear();
    s.moved.clear();
    s.world.clear();
    s.posedParts = 0;
    s.worldStale = false;
}

// One forward pass over the parts, only when something changed.
void E3dShape::updateWorld(State &s) const {
    if (!s.worldStale)
        return;
    s.worldStale = false;
    const std::vector<E3dModel::Part> &parts = model->parts;
    s.world.resize(parts.size() * 16);
    for (size_t i = 0; i < parts.size(); ++i) {
        float *world = s.world.data() + i * 16;
        const E3dModel::Part &part = parts[i];
        const float *local = s.posed[i] ? s.locals.data() + i * 16 : part.rest;
        if (part.parent >= 0)
            Mat4::multiply(world, s.world.data() + size_t(part.parent) * 16, const_cast<float *>(local));
        else
            std::copy(local, local + 16, world);
    }
}

bool E3dShape::partMatrix(unsigned int stateId, int part, float *out) const {
    if (!isLoaded() || stateId >= unsigned(state.size()) || part < 0 || part >= partCount())
        return false;
    State &s = const_cast<State &>(state[stateId]);
    if (s.posedParts > 0) {
        updateWorld(s);
        if (!s.world.empty()) {
            std::copy(s.world.data() + size_t(part) * 16, s.world.data() + size_t(part) * 16 + 16, out);
            return true;
        }
    }
    std::copy(restWorld.data() + size_t(part) * 16, restWorld.data() + size_t(part) * 16 + 16, out);
    return true;
}

bool E3dShape::matrixByName(const QString &name, float *out) const {
    if (!isLoaded())
        return false;
    const auto found = model->byName.constFind(name.toLower());
    if (found == model->byName.constEnd())
        return false;
    std::copy(restWorld.data() + size_t(found.value()) * 16, restWorld.data() + size_t(found.value()) * 16 + 16, out);
    return true;
}

QStringList E3dShape::imageNames() const {
    QStringList names;
    for (const Material &material : materials)
        if (material.source != nullptr && !material.source->base.isEmpty())
            names << QFileInfo(material.source->base).fileName();
    return names;
}

QString E3dShape::partImage(const QString &part, QString *file) const {
    if (!isLoaded() || model == nullptr)
        return QString();
    const auto found = model->byName.constFind(part.toLower());
    if (found == model->byName.constEnd() || found.value() < 0 || size_t(found.value()) >= model->parts.size())
        return QString();
    const Material *material = materialOf(model->parts[size_t(found.value())].material, -1);
    if (material == nullptr || material->source == nullptr)
        return QString();
    // Its file not found (a MaSzyna screen's in its scripts/, out of the
    // game root's reach): the name it is written with, as the drawn parts
    // match a display's texture (startSet's images), no file.
    const QString &base = material->source->base;
    if (file != nullptr)
        *file = base;
    return QFileInfo(!base.isEmpty() ? base : material->source->baseName).fileName();
}

bool E3dShape::usedFiles(const QString &repaint, QStringList &found, QStringList &missing) const {
    if (!isLoaded())
        return true;
    QVector<std::shared_ptr<const MaszynaMaterial>> sources;
    QStringList names;
    for (const Material &material : materials)
        if (material.source != nullptr) {
            sources.push_back(material.source);
            names.push_back(material.name);
        }
    const QString key = repaintKey(repaint);
    if (!key.isEmpty())
        for (const QString &name : repaintMaterials(key)) {
            sources.push_back(MaszynaMaterial::find(name, lookup));
            names.push_back(name);
        }
    const auto add = [&](const QString &written, const QString &path) {
        if (!path.isEmpty())
            found << path;
        else if (!written.isEmpty())
            missing << MaszynaPaths::expectedPlace(MaszynaPaths::clean(written, lookup.rules).text, lookup) + QLatin1String(".dds");
    };
    for (int i = 0; i < sources.size(); ++i) {
        const MaszynaMaterial &source = *sources[i];
        if (!source.file.isEmpty())
            found << source.file;
        if (source.baseName.isEmpty() && !source.found)
            add(names[i], QString());
        add(source.baseName, source.base);
        add(source.normalName, source.normal);
        add(source.ormName, source.orm);
    }
    return true;
}

const E3dShape::Material *E3dShape::materialOf(int partMaterial, int repaint) const {
    if (partMaterial > 0)
        return partMaterial < materials.size() ? &materials[partMaterial] : nullptr;
    if (partMaterial < 0 && partMaterial >= -SlotCount && repaint >= 0) {
        const Material &slot = repaints[repaint].slot[-partMaterial - 1];
        return slot.source != nullptr ? &slot : nullptr;
    }
    return nullptr;
}

void E3dShape::addPacket(PacketSet &set, int part, const Material *material, int pass, bool alphaTest) {
    const E3dModel::Part &p = model->parts[size_t(part)];
    auto *item = new RenderItem();
    item->shared = true;
    item->mesh.handle = mesh;
    item->mesh.layout = RenderItem::PBR;
    item->mesh.primitive = RenderItem::PRIMITIVE_TRIANGLES;
    if (p.indexCount > 0) {
        item->mesh.indexed = true;
        item->mesh.indexType = model->indexBytes == 4 ? RenderItem::INDEX_U32 : RenderItem::INDEX_U16;
        item->mesh.indexOffset = p.firstIndex * unsigned(model->indexBytes);
        item->mesh.baseVertex = int(p.firstVertex);
        item->mesh.count = p.indexCount;
    } else {
        item->mesh.first = p.firstVertex;
        item->mesh.count = p.vertexCount;
    }

    const MaszynaMaterial *source = material != nullptr ? material->source.get() : nullptr;
    MstsMaterials::Factors factors;
    if (source != nullptr) {
        factors.metalness = source->metalness;
        factors.roughness = !std::isnan(source->roughness) ? source->roughness : source->presetRoughness();
    }
    const bool hasTexture = material != nullptr && material->texture >= 0;
    const bool blended = pass == E3dModel::Blended;
    if (material == nullptr) {
        // A colour part, or a skin slot with no repaint: plain grey.
        if (p.material == 0)
            std::copy(p.diffuse, p.diffuse + 4, factors.tint);
        else
            std::fill(factors.tint, factors.tint + 3, PlainGrey);
    }
    MstsMaterials::fill(*item, factors, material != nullptr ? material->orm : -1,
                        material != nullptr ? material->normal : -1,
                        blended ? MstsMaterials::Shader::PbrBlended : MstsMaterials::Shader::Pbr, alphaTest);
    if (alphaTest) {
        const float cutoff = source != nullptr && source->hasOpacity ? source->opacity : 0.5f;
        if (blended)
            item->pbr.alphaKeepBelow = cutoff;
        else
            item->pbr.alphaCutoff = cutoff;
    }
    // Its MaSzyna shader family's reflection (task maszyna 04): none for its
    // default and colour materials, a map's alpha times it for reflective
    // ones.
    item->pbr.specular = source != nullptr ? source->reflectionStrength() : 0.0f;
    if (material != nullptr && material->mask >= 0 && item->pbr.specular > 0.0f)
        item->pbr.textures[RenderItem::Pbr::MAP_SPECULAR] = material->mask;
    // A specgloss map in the ORM's place (its own tsre_orm none): R the
    // highlights' strength, G gloss, B metal; no occlusion
    // (RenderItem::Pbr::MetallicRoughness::SpecGloss).
    if (material != nullptr && material->orm >= 0 && source != nullptr && source->orm.isEmpty()
            && !source->specGlossMap.isEmpty()) {
        item->pbr.metallicRoughnessLayout = RenderItem::Pbr::MetallicRoughness::SpecGloss;
        item->pbr.textures[RenderItem::Pbr::MAP_OCCLUSION] = -1;
    }
    if (blended && p.name >= 0 && model->names[p.name].compare(QLatin1String("cien"), Qt::CaseInsensitive) == 0)
        item->pbr.glass = false;
    // Its alpha the glass's darkness: what it reflects dimmed with what lies
    // behind it (RenderItem::Pbr::darkGlass).
    item->pbr.darkGlass = item->pbr.glass;
    if (source != nullptr && (source->clampS || source->clampT))
        for (int map : {int(RenderItem::Pbr::MAP_BASE_COLOR), int(RenderItem::Pbr::MAP_NORMAL)}) {
            item->pbr.wrap[map][0] = source->clampS ? GlClampToEdge : 0;
            item->pbr.wrap[map][1] = source->clampT ? GlClampToEdge : 0;
        }

    // Its glow, by MaSzyna's light threshold (selfillum; task maszyna 01),
    // and how it meets the exposure (Pbr::emissiveExposure, task maszyna
    // 04): a lamp (1 or more: MaSzyna's always lit, _on parts shown by
    // state) as painted, read as on by day; a dusk part (between 0 and 1:
    // MaSzyna lights it below that light level) as a night texture, its
    // light following the exposure; a lit class's part its class's light
    // (MaSzyna sets a section's each frame, 0 with the lights off), drawn by
    // the state's copies, never the shared packets, following the exposure
    // as a lit interior does. Its texture glows, or its colour without one.
    const float illumination = source != nullptr && !std::isnan(source->selfIllum) ? source->selfIllum : p.lightThreshold;
    const bool glows = illumination >= 1.0f;
    const bool dusk = illumination > 0.0f && illumination < 1.0f;
    if ((glows || dusk) && p.section < 0) {
        if (hasTexture) {
            std::fill(item->pbr.emissive, item->pbr.emissive + 3, 1.0f);
            item->pbr.textures[RenderItem::Pbr::MAP_EMISSIVE] = material->texture;
        } else {
            std::copy(item->pbr.baseColor, item->pbr.baseColor + 3, item->pbr.emissive);
        }
        item->pbr.emissiveExposure = glows ? 0.0f : 1.0f;
    }
    if (glows && p.section >= 0)
        item->pbr.emissiveExposure = 1.0f;

    if (hasTexture)
        item->enableTextureId(material->texture);
    else if (material != nullptr && source != nullptr && !source->baseName.isEmpty())
        item->disableTextures(1.0f, 0.0f, 1.0f, 1.0f);
    else
        item->disableTextures(1.0f, 1.0f, 1.0f, 1.0f);

    float *world = restWorld.data() + size_t(part) * 16;
    item->msMatrix = world;
    item->material.mirrored = turnsInsideOut(world);
    item->setBounds(p.boundCenter, p.boundRadius, world);
    item->setSelectionId(0);

    set.owned.push_back(item);
    set.all.push_back(item);
    set.parts.push_back(part);
    set.glows.push_back(glows && p.section >= 0);
    set.emits.push_back((glows || dusk) && p.section < 0);
    set.images.push_back(source == nullptr ? QString()
                                           : imageKey(!source->base.isEmpty() ? source->base : source->baseName));
    if (restShowing[size_t(part)])
        set.atRest.push_back(item);
    if (lamps && restShowingLit[size_t(part)])
        set.atRestLit.push_back(item);
}

void E3dShape::startSet(PacketSet &set) {
    retire(set.owned);
    set.all.clear();
    set.parts.clear();
    set.glows.clear();
    set.emits.clear();
    set.images.clear();
    set.atRest.clear();
    set.atRestLit.clear();
    set.waiting.clear();
    set.generation = ++generations;
    set.built = true;
}

void E3dShape::addPart(PacketSet &set, int part, int repaint) {
    const E3dModel::Part &p = model->parts[size_t(part)];
    const Material *material = materialOf(p.material, repaint);
    const MaszynaMaterial *source = material != nullptr ? material->source.get() : nullptr;
    const unsigned char alpha = material != nullptr && material->texture >= 0 ? alphaOf(material->texture)
                                                                              : (unsigned char)TextureAlpha::Opaque;
    if (alpha == TextureAlpha::Unknown && !set.waiting.contains(material->texture))
        set.waiting.push_back(material->texture);

    unsigned char passes = p.passes & (E3dModel::Opaque | E3dModel::Blended);
    const bool bySlot = (p.passes & E3dModel::BySlot) != 0;
    // The blended pass keeps only what is below the material's opacity, as
    // MaSzyna's translucent pass takes it negated for every part
    // (opengl33renderer.cpp, Bind_Material); without one it keeps every
    // pixel. A part in both passes so draws each pixel once (bodywork and
    // windows from one texture), and a blended-only part's solid pixels,
    // which MaSzyna never shows, no longer draw as glass, perhaps over
    // another part (2026-11-11).
    const bool keepBelow = source != nullptr && source->hasOpacity && source->opacity > 0.0f
            && source->opacity <= 1.0f;
    if (bySlot) {
        // As MaSzyna's alpha masks: drawn when a slot it names has a texture
        // whose file has an alpha channel, else not at all, and then in the
        // blended pass only: its opaque pass inverts the slots' alpha flags
        // (opengl33renderer.cpp, Render: "odwrócenie flag tekstur, aby
        // wyłapać nieprzezroczyste"), so a slot is drawn in one pass, never
        // both. Its pixels only say whether anything is left there. Drawn in
        // both, uncut in the blended one, a low-poly interior's copy of the
        // body in the livery (ET22's `szyby`, the EP09's) fought the body:
        // its opaque copy lit by its own normals, its blended one as glass,
        // in specks and whole triangles that changed as the train moved (the
        // user, 2026-11-11).
        bool channel = false;
        for (int slot = 0; slot < SlotCount && repaint >= 0; ++slot) {
            const Material &named = repaints[repaint].slot[slot];
            channel = channel || ((p.slotMask >> slot) & 1 && named.source != nullptr && named.source->alphaChannel);
        }
        if (channel)
            passes |= E3dModel::Blended;
    } else if (passes == 0) {
        // No pass in the file: only a part with a material of its own gets
        // one, from its opacity or else the texture's alpha channel.
        if (p.material <= 0)
            return;
        const bool cut = source != nullptr && (source->hasOpacity ? source->opacity == 0.0f : source->alphaChannel);
        passes = cut ? E3dModel::Blended : E3dModel::Opaque;
    }
    if ((passes & E3dModel::Opaque) != 0) {
        // A texture whose alpha is not known yet is cut as if it had some.
        const bool noCut = source != nullptr && source->hasOpacity && source->opacity <= 0.0f;
        addPacket(set, part, material, E3dModel::Opaque, !noCut && alpha != TextureAlpha::Opaque);
    }
    // A texture known opaque leaves nothing below an opacity.
    if ((passes & E3dModel::Blended) != 0 && !(keepBelow && alpha == TextureAlpha::Opaque))
        addPacket(set, part, material, E3dModel::Blended, keepBelow);
}

void E3dShape::build(PacketSet &set, int level, int repaint, const PacketSet *common) {
    startSet(set);
    if (repaint >= 0 && !repaints[repaint].made)
        makeRepaint(repaints[repaint]);
    int k = 0;
    for (int part : model->levelParts[size_t(level)]) {
        if (model->parts[size_t(part)].material < 0) {
            if (common != nullptr)
                addPart(set, part, repaint);
            continue;
        }
        if (common == nullptr) {
            addPart(set, part, NoSkins);
            continue;
        }
        for (; k < common->all.size() && common->parts[size_t(k)] == part; ++k) {
            set.all.push_back(common->all[k]);
            set.parts.push_back(part);
            set.glows.push_back(common->glows[size_t(k)]);
            set.emits.push_back(common->emits[size_t(k)]);
            set.images.push_back(common->images[size_t(k)]);
            if (restShowing[size_t(part)])
                set.atRest.push_back(common->all[k]);
            if (lamps && restShowingLit[size_t(part)])
                set.atRestLit.push_back(common->all[k]);
        }
    }
    if (common != nullptr)
        set.commonGeneration = common->generation;
}

// The set made, or made again once what it waited for is known.
E3dShape::PacketSet &E3dShape::packets(int level, int repaint) {
    PacketSet &common = sets[keyOf(level, NoSkins)];
    const auto waitingOver = [](PacketSet &set) {
        if (set.waiting.isEmpty() || set.checkedFrame == Renderer::frameNumber())
            return false;
        set.checkedFrame = Renderer::frameNumber();
        for (int texture : set.waiting)
            if (alphaOf(texture) == TextureAlpha::Unknown)
                return false;
        return true;
    };
    if (!common.built || waitingOver(common))
        build(common, level, NoSkins, nullptr);
    if (repaint == NoSkins)
        return common;
    PacketSet &set = sets[keyOf(level, repaint)];
    if (!set.built || set.commonGeneration != common.generation || waitingOver(set))
        build(set, level, repaint, &common);
    return set;
}

void E3dShape::pushRenderItem(RenderQueue &queue) {
    pushRenderItem(queue, 0, 0);
}

void E3dShape::pushRenderItem(RenderQueue &queue, quint32 selectionId, unsigned int stateId) {
    if (loaded == 2 || stateId >= unsigned(state.size()))
        return;
    if (loaded == 0) {
        const ShapeLoader::Request request = ShapeLoader::request(this);
        if (request == ShapeLoader::Request::Wait) {
            queue.noteShapeWaiting();
            return;
        }
        if (request == ShapeLoader::Request::LoadHere) {
            load();
            return;
        }
        if (loaded != 1)
            return;
    }
    if (distanceLevelCount() == 0 || !mesh.valid())
        return;

    State &s = state[stateId];
    const int level = levelOf(s);
    PacketSet &set = packets(level, s.repaint);
    const bool picking = SelectionIdCodec::isKind(selectionId, SelectionIdCodec::Kind::ShapePart);
    // Its .sd's lights, per state (task shapes 18): an ENG light may switch
    // them.
    if (!picking && !metadata.lights.isEmpty())
        drawnLights.push(queue, *this, stateId, selectionId);
    // A placed model's lamps follow the queue's lights (TSRE's rules).
    const bool lampsLit = lamps && queue.lightsOn();
    if (!isCustom(s) && !picking) {
        const QVector<RenderItem *> &atRest = lampsLit ? set.atRestLit : set.atRest;
        if (!atRest.isEmpty())
            queue.submit(atRest, selectionId);
        return;
    }

    if (s.posedParts > 0)
        updateWorld(s);
    if (!s.lights.isEmpty())
        matchLights(s);
    const std::vector<unsigned char> &showing = !s.showing.empty() ? s.showing : lampsLit ? restShowingLit : restShowing;
    Pool *pool = nullptr;
    if (s.posedParts > 0 || s.litClasses > 0 || s.wholeLight > 0.0f || !s.overrides.isEmpty()) {
        pool = &s.pools[keyOf(level, s.repaint)];
        if (pool->generation != set.generation) {
            retirePool(*pool);
            pool->generation = set.generation;
            pool->items.fill(nullptr, set.all.size());
            pool->overridden.assign(size_t(set.all.size()), 0);
        }
    }
    for (int k = 0; k < set.all.size(); ++k) {
        const int part = set.parts[size_t(k)];
        if (!showing[size_t(part)])
            continue;
        RenderItem *item = set.all[k];
        const E3dModel::Part &p = model->parts[size_t(part)];
        const bool moved = s.posedParts > 0 && s.moved[size_t(part)];
        const bool lit = s.litClasses > 0 && set.glows[size_t(k)];
        float light = lit ? s.classLight[size_t(p.section)] : 0.0f;
        // The shape lit whole (task maszyna 04), but what glows of its own.
        if (!set.emits[size_t(k)])
            light = std::max(light, s.wholeLight);
        // A display's document in its texture's place (task scripting 07).
        const State::Override *shown = nullptr;
        if (!s.overrides.isEmpty() && !set.images[size_t(k)].isEmpty()) {
            const auto found = s.overrides.constFind(set.images[size_t(k)]);
            if (found != s.overrides.constEnd())
                shown = &found.value();
        }
        if (pool != nullptr && (moved || light > 0.0f || shown != nullptr)) {
            RenderItem *&own = pool->items[k];
            if (own == nullptr)
                own = new RenderItem(*item);
            own->msMatrix = (moved ? s.world.data() : restWorld.data()) + size_t(part) * 16;
            unsigned char &overridden = pool->overridden[size_t(k)];
            if (overridden || shown != nullptr) {
                // Its texture and material as the shared packet's, then the
                // document's in place of its texture, glowing of nothing.
                own->material.textured = item->material.textured;
                own->material.textureId = item->material.textureId;
                own->material.textureObject = item->material.textureObject;
                own->material.textureAlpha = item->material.textureAlpha;
                own->pbr = item->pbr;
                overridden = shown != nullptr;
            }
            if (shown != nullptr) {
                own->enableTextures(shown->texture);
                own->material.textureId = -1;
                own->material.textureAlpha = 0;
                own->pbr.textures[RenderItem::Pbr::MAP_EMISSIVE] = -1;
                std::fill(own->pbr.emissive, own->pbr.emissive + 3, 0.0f);
                ShapeDisplays::applySurface(*own, shown->surface);
            } else if (!set.emits[size_t(k)]) {
                // As MaSzyna lights a section, and its cab model by its
                // interior light: its texture (its colour without one) times
                // the light, following the exposure as a lit interior.
                const bool textured = own->material.textured && own->material.textureId >= 0;
                for (int c = 0; c < 3; ++c)
                    own->pbr.emissive[c] = light * (textured ? 1.0f : own->pbr.baseColor[c]);
                own->pbr.textures[RenderItem::Pbr::MAP_EMISSIVE] = light > 0.0f && textured ? own->material.textureId : -1;
                own->pbr.emissiveExposure = 1.0f;
            }
            own->setBounds(p.boundCenter, p.boundRadius, own->msMatrix);
            item = own;
        }
        queue.submit(item, picking ? SelectionIdCodec::forShapePart(selectionId, k) : selectionId);
    }
}

int E3dShape::drawnPrimitiveCount(unsigned int stateId) const {
    if (!isLoaded() || stateId >= unsigned(state.size()))
        return 0;
    const auto found = sets.constFind(keyOf(levelOf(state[stateId]), state[stateId].repaint));
    return found != sets.constEnd() ? found->all.size() : 0;
}

int E3dShape::drawnPrimitiveMaterial(unsigned int stateId, int primitive) const {
    if (!isLoaded() || stateId >= unsigned(state.size()) || primitive < 0)
        return -1;
    const auto found = sets.constFind(keyOf(levelOf(state[stateId]), state[stateId].repaint));
    if (found == sets.constEnd() || primitive >= found->all.size())
        return -1;
    return model->parts[size_t(found->parts[size_t(primitive)])].material;
}

void E3dShape::pushPrimitiveHighlight(RenderQueue &queue, unsigned int stateId,
                                      const QVector<int> &primitives, const float *color) {
    if (primitives.isEmpty() || !isLoaded() || stateId >= unsigned(state.size()))
        return;
    State &s = state[stateId];
    const auto found = sets.constFind(keyOf(levelOf(s), s.repaint));
    if (found == sets.constEnd())
        return;
    if (s.posedParts > 0)
        updateWorld(s);
    for (int k : primitives) {
        if (k < 0 || k >= found->all.size())
            continue;
        const int part = found->parts[size_t(k)];
        auto *item = new RenderItem(*found->all[k]);
        item->shared = false;
        const float *world = s.posedParts > 0 && !s.world.empty() ? s.world.data() + size_t(part) * 16
                                                                  : restWorld.data() + size_t(part) * 16;
        item->msMatrix = queue.frameMatrix(world);
        item->pbr = RenderItem::Pbr();
        item->pbr.enabled = true;
        item->pbr.unlit = true;
        item->pbr.blend = true;
        std::copy(color, color + 4, item->pbr.baseColor);
        item->disableTextures(1.0f, 1.0f, 1.0f, 1.0f);
        item->material.surface = RenderItem::SURFACE_BLENDED;
        item->material.decal = true;
        item->material.doubleSided = true;
        queue.submitFrameItem(item);
    }
}

void E3dShape::invalidateRenderState(bool) {
    retirePackets();
    for (State &s : state)
        s.pools.clear();
}

void E3dShape::fillShapeTextureInfo(QHash<int, ShapeTextureInfo*> &list, unsigned int stateId) {
    if (!isLoaded())
        return;
    QVector<int> ids;
    for (const Material &material : materials)
        if (material.texture >= 0)
            ids.push_back(material.texture);
    const int repaint = stateId < unsigned(state.size()) ? state[stateId].repaint : -1;
    if (repaint >= 0)
        for (const Material &slot : repaints[repaint].slot)
            if (slot.texture >= 0)
                ids.push_back(slot.texture);
    for (int id : ids) {
        if (list.contains(id))
            continue;
        auto *info = new ShapeTextureInfo();
        info->shapeName = name;
        info->textureId = id;
        const auto it = TexLib::mtex.find(id);
        const Texture *texture = it == TexLib::mtex.end() ? nullptr : it->second;
        if (texture == nullptr) {
            info->textureName = QString("tex:%1").arg(id);
            info->loaded = "MISSING";
        } else {
            info->textureName = texture->pathid;
            if (texture->missing)
                info->loaded = "MISSING";
            else if (texture->error)
                info->loaded = "ERROR";
            else if (!texture->loaded || !texture->glLoaded)
                info->loading = true;
            else {
                info->loaded = "YES";
                info->resolution = QString::number(texture->width) + "x" + QString::number(texture->height);
                info->format = texture->gpuIsCompressed() ? "GPU compressed" : texture->bytesPerPixel == 4 ? "RGBA" : "RGB";
            }
        }
        list[id] = info;
    }
}

void E3dShape::fillShapeHierarchyInfo(ShapeHierarchyInfo *info, unsigned int stateId) {
    if (info == nullptr || !isLoaded())
        return;
    info->hierarchy.clear();
    info->matrices.clear();
    info->parts.clear();
    const std::vector<E3dModel::Part> &parts = model->parts;
    for (size_t i = 0; i < parts.size(); ++i) {
        info->hierarchy.push_back(parts[i].parent);
        info->matrices.push_back(partName(int(i)));
    }
    if (distanceLevelCount() == 0 || stateId >= unsigned(state.size()))
        return;
    const State &s = state[stateId];
    const std::vector<unsigned char> &showing = s.showing.empty() ? restShowing : s.showing;
    for (int part : model->levelParts[size_t(levelOf(s))]) {
        const E3dModel::Part &p = parts[size_t(part)];
        ShapeHierarchyInfo::ShapePart entry;
        entry.matrixId = part;
        entry.uid = unsigned(part);
        entry.enabled = showing[size_t(part)];
        entry.polyCount = int((p.indexCount > 0 ? p.indexCount : p.vertexCount) / 3);
        const Material *material = materialOf(p.material, s.repaint);
        if (material != nullptr && material->texture >= 0) {
            const auto it = TexLib::mtex.find(material->texture);
            if (it != TexLib::mtex.end() && it->second != nullptr)
                entry.textureName = it->second->pathid;
        }
        info->parts.push_back(entry);
    }
}

void E3dShape::fillContentHierarchyInfo(QVector<ContentHierarchyInfo*> &list, int parent) {
    if (!isLoaded())
        return;
    auto *info = new ContentHierarchyInfo();
    info->parent = parent;
    info->name = name.isEmpty() ? QFileInfo(pathid).fileName() : name;
    info->distanceLevelId = -1;
    info->shape = this;
    info->type = "shape";
    list.push_back(info);
    parent = list.size() - 1;
    for (int i = 0; i < distanceLevelCount() && distanceLevelCount() > 1; ++i) {
        auto *level = new ContentHierarchyInfo();
        level->parent = parent;
        level->name = QString("LOD %1: to %2 m").arg(i).arg(double(model->levelLimits[size_t(i)]));
        level->distanceLevelId = i;
        level->shape = this;
        level->type = "shape";
        list.push_back(level);
    }
}
