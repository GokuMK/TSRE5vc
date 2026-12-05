#include <tsre/fileFunctions/ContentPath.h>
#include "SFileComplexData.h"
#include <tsre/shape/NightTextures.h>
#include <QDataStream>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <type_traits>
#include <shapeViewer/ContentHierarchyInfo.h>
#include <shapeViewer/ShapeHierarchyInfo.h>
#include <shapeViewer/ShapeTextureInfo.h>
#include <tsre/Game.h>
#include <tsre/fileFunctions/SimisTextReader.h>
#include <tsre/shape/ShapeLoader.h>
#include <tsre/shape/ShapeLod.h>
#include <tsre/shape/ShapeMetadata.h>
#include <tsre/world/TerrainSeason.h>
#include <tsre/texture/TexLib.h>
using SFileDetail::Node;
namespace {
Node child(Node n, const char *name) { return n.child(name); }
int integer(Node n, int index, int fallback = 0) { return n.integer(index, fallback); }
std::vector<int> indices(Node n) {
    std::vector<int> out;
    out.reserve(std::max(0, n.scalarCount() - 1));
    for (int i = 1; i < n.scalarCount(); ++i)
        out.push_back(n.integer(i, -1));
    return out;
}
QVector3D vec(const Node &n, int start = 0) {
    return {float(n.number(start)), float(n.number(start + 1)), float(n.number(start + 2))};
}
Node locate(Node root, const QString &path) {
    auto n = root;
    static const QRegularExpression re("^([^\\[\\]]+)(?:\\[(\\d+)\\])?$");
    for (auto part : path.split('/', Qt::SkipEmptyParts)) {
        auto m = re.match(part);
        if (!m.hasMatch())
            return {};
        bool ok = true;
        int index = m.captured(2).isEmpty() ? 0 : m.captured(2).toInt(&ok);
        if (!ok)
            return {};
        n = n.children(m.captured(1).toLower())[index];
        if (!n)
            return {};
    }
    return n;
}
} // namespace
SFileComplex::SFileComplex(QString path, QString name, QString textureRoot) : d(new Data) {
    d->path = std::move(path);
    d->name = std::move(name);
    d->textureRoot = std::move(textureRoot);
    d->texturePath = d->textureRoot;
}
SFileComplex::~SFileComplex() {
    ShapeLoader::cancel(this);
    if (d) {
        releaseGL();
        releaseTextures();
    }
}
void SFileComplex::releaseTextures() {
    for (auto &image : d->images) {
        if (image.id >= 0)
            TexLib::delRef(image.id);
        image.id = image.address = -1;
        if (image.nightTex >= 0)
            TexLib::delRef(image.nightTex);
        image.nightTex = -1;
    }
    d->nightHeld = false;
}
const QString &SFileComplex::getPathId() const { return d->path; }
const QString &SFileComplex::getTexPath() const { return d->texturePath; }
int SFileComplex::getEsdDetailLevel() const { return d->detail; }
bool SFileComplex::isLoaded() const { return d->loaded; }
bool SFileComplex::hasLoadFailed() const { return d->attempted && !d->loaded; }
float SFileComplex::getSize() const { return d->size; }
const float *SFileComplex::getBound() const { return d->bound; }
SFileComplex::Retention SFileComplex::retention() const { return d->retention; }
SFileComplex::Health SFileComplex::health() const { return d->health; }
SFileComplex::GpuState SFileComplex::gpuState() const { return d->gpuState; }
QStringList SFileComplex::diagnostics() const { return d->diagnostics; }
bool SFileComplex::storageFormat(Format &format, bool &compressed) const {
    if (d->retention != Retention::Complete || !d->document)
        return false;
    format = d->document->binary ? Format::Binary : Format::Text;
    compressed = d->document->compressed;
    return true;
}
bool SFileComplex::setLoadOptions(const ShapeLoadOptions &options) {
    if (d->attempted)
        return false;
    d->options.firstLodOnly = options.value(
        QString::fromLatin1(ShapeLoadOption::FirstLodOnly), false).toBool();
    d->options.compact = options.value(
        QString::fromLatin1(ShapeLoadOption::Compact), false).toBool();
    d->options.doubleSided = options.value(
        QString::fromLatin1(ShapeLoadOption::DoubleSided), false).toBool();
    return true;
}
SFileComplex::Statistics SFileComplex::statistics() const {
    Statistics s;
    s.readMs = d->readMs;
    s.extractMs = d->extractMs;
    s.metadataMs = d->metadataMs;
    s.cleanupMs = d->cleanupMs;
    s.loadDocumentBytes = d->loadDocumentBytes;
    s.sourceBlocks = d->sourceBlocks;
    s.sourceScalars = d->sourceScalars;
    s.skippedSourceBlocks = d->skippedSourceBlocks;
    s.matrices = d->matrices.size();
    s.images = d->images.size();
    s.lods = d->lods.size();
    s.animations = d->animations.size();
    s.documentBytes = (d->document ? d->document->storageBytes() : 0) +
                      (d->metadata ? d->metadata->storageBytes() : 0);
    s.sourceGeometryBytes = d->points.capacity() * sizeof(QVector3D) +
                            d->normals.capacity() * sizeof(QVector3D) +
                            d->uvs.capacity() * sizeof(QVector2D);
    s.runtimeBytes = sizeof(Data) + d->matrices.capacity() * sizeof(Data::Matrix) +
                     d->images.capacity() * sizeof(Data::Image) +
                     d->materials.capacity() * sizeof(Data::Material) +
                     d->lods.capacity() * sizeof(Data::Lod) +
                     d->animations.capacity() * sizeof(Data::Animation) +
                     d->states.capacity() * sizeof(Data::State) +
                     d->boxes.capacity() * sizeof(std::array<float, 6>);
    for (const auto &m : d->matrices)
        s.runtimeBytes += m.name.size() * 2;
    for (const auto &image : d->images)
        s.runtimeBytes += image.name.size() * 2;
    for (const auto &a : d->animations) {
        s.runtimeBytes += a.channels.capacity() * sizeof(ShapeAnimation::Channel);
        for (const auto &c : a.channels)
            s.runtimeBytes += c.positions.capacity() * sizeof(ShapeAnimation::PositionKey) +
                              c.rotations.capacity() * sizeof(ShapeAnimation::RotationKey);
    }
    for (const auto &state : d->states)
        s.runtimeBytes += state.matrices.capacity() * sizeof(QMatrix4x4) +
                          state.packets.size() * sizeof(RenderItem);
    for (const auto &l : d->lods)
        s.runtimeBytes += (l.parents.capacity() + l.matrixOrder.capacity()) * sizeof(int) +
                          l.meshes.capacity() * sizeof(Data::Mesh);
    for (auto &l : d->lods)
        for (auto &m : l.meshes) {
            s.runtimeBytes +=
                m.parts.capacity() * sizeof(Data::Part) + m.geometryMap.capacity() * sizeof(int);
            ++s.subobjects;
            s.vertices += m.vertexCount;
            s.parts += m.parts.size();
            s.sourceGeometryBytes += m.vertices.capacity() * sizeof(Data::Vertex);
            if (m.gpu)
                s.gpuBytes += m.gpu->bytes;
            for (auto &p : m.parts)
                s.sourceGeometryBytes += p.indices.capacity() * sizeof(int);
        }
    return s;
}
bool SFileComplex::loadData() {
    if (d->loaded)
        return true;
    d->attempted = true;
    d->readMs = d->extractMs = d->metadataMs = d->cleanupMs = 0;
    QElapsedTimer stage;
    stage.start();
    d->document = std::make_unique<SFileDetail::Document>();
    bool read = d->document->read(d->path, d->options.firstLodOnly, d->options.compact);
    d->readMs = stage.nsecsElapsed() / 1e6;
    d->diagnostics = d->document->diagnostics;
    if (!read) {
        d->health = Health::Broken;
        return false;
    }
    d->retention = d->options.compact
                       ? Retention::Compact
                       : (d->document->partial ? Retention::Partial : Retention::Complete);
    d->health = d->document->damaged ? Health::Broken
                                     : (d->diagnostics.empty() ? Health::Valid : Health::Recovered);
    stage.restart();
    extract();
    d->extractMs = stage.nsecsElapsed() / 1e6;
    stage.restart();
    loadMetadata();
    d->metadataMs = stage.nsecsElapsed() / 1e6;
    stage.restart();
    d->loadDocumentBytes =
        d->document->storageBytes() + (d->metadata ? d->metadata->storageBytes() : 0);
    d->sourceBlocks = d->document->blockCount();
    d->sourceScalars = d->document->scalarCount();
    d->skippedSourceBlocks = d->document->skippedBlocks;
    d->sourceAvailable = true;
    // Compact has already skipped source-only blocks during parsing. After runtime
    // extraction this temporary typed document is no longer needed, even before GL.
    if (d->options.compact && d->health != Health::Broken) {
        d->document.reset();
        d->metadata.reset();
    }
    d->cleanupMs = stage.nsecsElapsed() / 1e6;
    d->loaded = true;
    return true;
}
void SFileComplex::load() {
    if (loadData())
        initGL();
}
ComplexShape *SFileComplex::detachedCopy() const {
    auto *copy = new SFileComplex(d->path, d->name, d->textureRoot);
    copy->setLoadOptions({
        {QString::fromLatin1(ShapeLoadOption::FirstLodOnly), d->options.firstLodOnly},
        {QString::fromLatin1(ShapeLoadOption::Compact), d->options.compact},
        {QString::fromLatin1(ShapeLoadOption::DoubleSided), d->options.doubleSided}
    });
    return copy;
}
void SFileComplex::loadDetached() { load(); }
void SFileComplex::adopt(ComplexShape &copy) {
    auto *loaded = dynamic_cast<SFileComplex *>(&copy);
    if (!loaded || !loaded->d || d->loaded || d->attempted)
        return;
    // As the Compact rebuild in initGL(): the states stay, the data is the copy's.
    auto states = std::move(d->states);
    releaseGL();
    releaseTextures();
    std::swap(d, loaded->d);
    d->states = std::move(states);
    for (auto &state : d->states) {
        state.packets.clear();
        state.matrices.clear();
        state.dirty = state.namesDirty = true;
        if (state.lod >= int(d->lods.size()))
            state.lod = 0;
    }
}
void SFileComplex::reload() {
    ShapeLoader::cancel(this);
    // Its textures that failed to load are tried again (TexLib remembers a
    // failure until a reload).
    for (const auto &image : d->images)
        if (image.id >= 0)
            TexLib::retryIfFailed(image.id);
    releaseGL();
    d->loaded = false;
    d->sourceAvailable = false;
    d->attempted = false;
    d->document.reset();
    d->metadata.reset();
    d->edited = false;
    d->diagnostics.clear();
    d->health = Health::Valid;
    d->retention = Retention::Unloaded;
    forgetReports(d->path);
    load();
}
bool SFileComplex::reloadComplete() {
    if (d->edited) {
        d->diagnostics << "Complete reload refused: unsaved edits";
        return false;
    }
    d->options = {};
    reload();
    return d->loaded && d->retention == Retention::Complete && d->document && !d->document->damaged;
}
bool SFileComplex::compact() {
    if (d->gpuState != GpuState::Ready)
        return false;
    if (d->edited) {
        d->diagnostics << "Compaction refused: unsaved edits require Complete storage";
        return false;
    }
    d->document.reset();
    d->metadata.reset();
    std::vector<QVector3D>().swap(d->points);
    std::vector<QVector3D>().swap(d->normals);
    std::vector<QVector2D>().swap(d->uvs);
    for (auto &l : d->lods)
        for (auto &m : l.meshes) {
            std::vector<Data::Vertex>().swap(m.vertices);
            for (auto &p : m.parts)
                std::vector<int>().swap(p.indices);
        }
    d->sourceAvailable = false;
    d->options.compact = true; // Subsequent context-loss reloads request Compact before parsing.
    d->retention = Retention::Compact;
    return true;
}
bool SFileComplex::save(const QString &path, Format f, bool compressed, QString *error) {
    QString e;
    bool ok = false;
    if (d->retention != Retention::Complete || !d->document)
        e = "Saving requires a full reload into Complete mode";
    else {
        ok = d->document->save(path, f == Format::Binary, compressed, e);
        if (ok) {
            d->document->binary = f == Format::Binary;
            d->document->compressed = compressed;
            d->edited = false;
        }
    }
    if (error)
        *error = e;
    return ok;
}
bool SFileComplex::saveMetadata(const QString &path, bool compressed, QString *error) const {
    QString e;
    bool ok = false;
    if (d->retention != Retention::Complete || !d->metadata)
        e = "Complete metadata required for saving";
    else
        ok = d->metadata->save(path, false, compressed, e);
    if (error)
        *error = e;
    return ok;
}
QString SFileComplex::field(const QString &path, int i) const {
    auto *doc = path.startsWith("sd/") ? d->metadata.get() : d->document.get();
    if (!doc)
        return {};
    auto n = locate(doc->root, path.startsWith("sd/") ? path.mid(3) : path);
    return n ? n->scalar(i) : QString();
}
bool SFileComplex::setField(const QString &path, int i, const QString &value, QString *error) {
    auto fail = [&](const QString &e) {
        if (error)
            *error = e;
        return false;
    };
    if (d->retention != Retention::Complete || !d->document)
        return fail("Editing requires Complete mode");
    auto *doc = path.startsWith("sd/") ? d->metadata.get() : d->document.get();
    if (!doc)
        return fail("No metadata document");
    auto n = locate(doc->root, path.startsWith("sd/") ? path.mid(3) : path);
    if (!n)
        return fail("Unknown block path");
    if (!n.setScalar(i, value, error))
        return false;
    releaseGL();
    d->edited = true;
    if (path.startsWith("sd/"))
        loadMetadata(false);
    else
        extract();
    return true;
}
bool SFileComplex::extract() {
    auto &root = d->document->root;
    d->diagnostics = d->document->diagnostics;
    const bool discardAnimations = d->document->damageConfinedToAnimations();
    d->health = d->document->damaged ? (discardAnimations ? Health::Recovered : Health::Broken)
                                   : (d->diagnostics.empty() ? Health::Valid : Health::Recovered);
    if (discardAnimations)
        d->diagnostics << "Damaged animation section discarded for rendering; source remains damaged";
    d->points.clear();
    d->normals.clear();
    d->uvs.clear();
    d->matrices.clear();
    releaseTextures();
    d->images.clear();
    d->materials.clear();
    d->lods.clear();
    d->animations.clear();
    d->size = 0;
    std::fill(std::begin(d->bound), std::end(d->bound), 0);
    auto broken = [&](const QString &msg) {
        d->health = Health::Broken;
        if (!d->diagnostics.contains(msg))
            d->diagnostics << msg;
    };
    if (root.name() != "shape") {
        broken("Expected shape root");
        return false;
    }
    auto checkFloats = [&](const Node &n, int count) {
        for (int i = 0; i < count; ++i) {
            double v = n.number(i, std::numeric_limits<double>::quiet_NaN());
            if (!std::isfinite(v) || std::abs(v) > std::numeric_limits<float>::max())
                broken("Invalid/missing geometry coordinate");
        }
    };
    auto readCoordinates = [&](Node table, const char *rowName, auto &output, int width) {
        if (const auto *packed = table.packed()) {
            output.reserve(packed->rows());
            for (size_t row = 0; row < packed->rows(); ++row) {
                typename std::decay_t<decltype(output)>::value_type value;
                for (int axis = 0; axis < width; ++axis) {
                    const float coordinate = packed->number(row * width + axis);
                    if (!std::isfinite(coordinate))
                        broken("Invalid/missing geometry coordinate");
                    value[axis] = coordinate;
                }
                output.push_back(value);
            }
        } else {
            for (auto row : table.children(rowName)) {
                checkFloats(row, width);
                typename std::decay_t<decltype(output)>::value_type value;
                for (int axis = 0; axis < width; ++axis)
                    value[axis] = float(row.number(axis));
                output.push_back(value);
            }
        }
    };
    readCoordinates(child(root, "points"), "point", d->points, 3);
    readCoordinates(child(root, "normals"), "vector", d->normals, 3);
    readCoordinates(child(root, "uv_points"), "uv_point", d->uvs, 2);
    if (d->points.empty())
        broken("Missing points");
    else {
        auto min = d->points[0], max = min;
        for (auto p : d->points)
            for (int axis = 0; axis < 3; ++axis) {
                min[axis] = std::min(min[axis], p[axis]);
                max[axis] = std::max(max[axis], p[axis]);
            }
        for (int a = 0; a < 3; ++a) {
            d->bound[2 * a] = max[a];
            d->bound[2 * a + 1] = min[a];
        }
        d->size = (max - min).length();
    }
    for (auto p : child(root, "matrices").children("matrix")) {
        checkFloats(*p, 12);
        Data::Matrix m;
        m.name = p->label();
        float *v = m.transform.data();
        int j = 0;
        for (int i = 0; i < 16; ++i)
            v[i] = i == 15 ? 1 : ((i == 3 || i == 7 || i == 11) ? 0 : float(p->number(j++)));
        d->matrices.push_back(std::move(m));
    }
    if (d->matrices.empty())
        broken("Missing matrices");
    for (auto p : child(root, "images").children("image"))
        d->images.push_back({p->scalar(0), -1, -1});
    auto textures = child(root, "textures").children("texture");
    auto shaders = child(root, "shader_names").children("named_shader");
    auto vertices = child(root, "vtx_states").children("vtx_state");
    for (auto p : child(root, "prim_states").children("prim_state")) {
        Data::Material mat;
        int v = integer(*p, 3, -1); // scalar sequence: flags, shader, zBias,
                                    // vertex-state, alpha, light, z
        if (v < 0 || v >= int(vertices.size()))
            broken("Invalid primitive vertex-state reference");
        else {
            mat.matrix = integer(*vertices[v], 1, -1);
            mat.light = integer(*vertices[v], 2);
        }
        if (mat.matrix < 0 || mat.matrix >= int(d->matrices.size()))
            broken("Invalid matrix reference");
        int sh = integer(*p, 1, -1);
        mat.alpha = (sh >= 0 && sh < int(shaders.size()) &&
                     shaders[sh]->scalar(0).compare("texdiff", Qt::CaseInsensitive) == 0)
                        ? 1
                        : 0;
        if (sh >= 0 && sh < int(shaders.size()))
            mat.pbr = MstsMaterials::shader(shaders[sh]->scalar(0));
        mat.alphaTest = integer(*p, 4) == 1;
        auto tex = indices(child(*p, "tex_idxs"));
        if (!tex.empty()) {
            int t = tex[0];
            if (t >= 0 && t < int(textures.size()))
                mat.image = integer(*textures[t], 0, -1);
            if (mat.image < 0 || mat.image >= int(d->images.size())) {
                mat.image = -1;
                d->diagnostics << "Invalid texture reference; using fallback";
            }
            // A PBR material's ORM and normal map (task shapes 13).
            auto image = [&](size_t k) {
                const int t = k < tex.size() ? tex[k] : -1;
                const int i = t >= 0 && t < int(textures.size()) ? integer(*textures[t], 0, -1) : -1;
                if (i < 0 || i >= int(d->images.size()))
                    return -1;
                d->images[i].data = true;
                return i;
            };
            if (MstsMaterials::pbr(mat.pbr)) {
                mat.ormImage = image(1);
                mat.normalImage = image(2);
            }
        }
        d->materials.push_back(mat);
    }
    int control = 0;
    for (auto c : child(root, "lod_controls").children("lod_control")) {
        int sourceLevel = 0;
        for (auto p : child(*c, "distance_levels").children("distance_level")) {
            Data::Lod lod;
            lod.control = control;
            lod.sourceLevel = sourceLevel++;
            auto hdr = child(*p, "distance_level_header");
            lod.distance = child(hdr, "dlevel_selection").number(0);
            lod.parents = indices(child(hdr, "hierarchy"));
            if (lod.parents.size() != d->matrices.size())
                broken("Hierarchy/matrix count mismatch");
            std::vector<int> mark(d->matrices.size());
            // Iterative parent walk avoids recursion proportional to asset size.
            for (int start = 0; start < int(mark.size()); ++start) {
                std::vector<int> chain;
                int i = start;
                while (i >= 0 && i < int(mark.size()) && mark[i] == 0) {
                    mark[i] = 1;
                    chain.push_back(i);
                    int parent = i < int(lod.parents.size()) ? lod.parents[i] : -1;
                    i = (i == 0 && parent == 0) ? -1 : parent;
                }
                if (i >= int(mark.size()) || (i >= 0 && mark[i] == 1))
                    broken("Invalid/cyclic hierarchy");
                for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
                    mark[*it] = 2;
                    lod.matrixOrder.push_back(*it);
                }
            }
            int sub = 0;
            for (auto obj : child(*p, "sub_objects").children("sub_object")) {
                Data::Mesh mesh;
                mesh.subobject = sub++;
                mesh.geometryMap = indices(child(
                    child(child(*obj, "sub_object_header"), "geometry_info"), "geometry_node_map"));
                auto addVertex = [&](Data::Vertex vertex) {
                    if (vertex.point < 0 || vertex.point >= int(d->points.size()))
                        broken("Invalid point reference");
                    if (vertex.normal < 0 || vertex.normal >= int(d->normals.size()))
                        broken("Missing/invalid normal reference");
                    if (vertex.uv >= int(d->uvs.size()))
                        broken("Invalid UV reference");
                    mesh.vertices.push_back(vertex);
                };
                const auto vertexTable = child(*obj, "vertices");
                if (const auto *packed = vertexTable.packed()) {
                    mesh.vertices.reserve(packed->rows());
                    for (size_t row = 0; row < packed->rows(); ++row)
                        addVertex({packed->integer(row * 3), packed->integer(row * 3 + 1),
                                   packed->integer(row * 3 + 2)});
                } else {
                    for (auto v : vertexTable.children("vertex"))
                        addVertex({integer(v, 1, -1), integer(v, 2, -1),
                                   v.child(TS::vertex_uvs).integer(1, -1)});
                }
                mesh.vertexCount = mesh.vertices.size();
                int state = 0, partId = 0;
                for (auto prim : child(*obj, "primitives").children()) {
                    if (prim->name() == "prim_state_idx") {
                        state = integer(*prim, 0, -1);
                        continue;
                    }
                    if (prim->name() != "indexed_trilist" && prim->name() != "indexed_line_list" &&
                        prim->name() != "point_list")
                        continue;
                    Data::Part part;
                    part.material = state;
                    part.uid = mesh.subobject * 1000 + partId++;
                    part.mode = prim->name() == "indexed_trilist"     ? 0x0004
                                : prim->name() == "indexed_line_list" ? 0x0001
                                                                      : 0x0000;
                    if (part.mode == 0) {
                        int first = integer(*prim, 0, -1), count = integer(*prim, 1, -1);
                        if (first < 0 || count < 0 || first > int(mesh.vertices.size()) ||
                            count > int(mesh.vertices.size()) - first)
                            broken("Invalid point-list range");
                        else
                            for (int i = 0; i < count; ++i)
                                part.indices.push_back(first + i);
                    } else
                        part.indices = indices(child(*prim, "vertex_idxs"));
                    for (int i : part.indices)
                        if (i < 0 || i >= int(mesh.vertices.size())) {
                            broken("Invalid primitive index");
                            break;
                        }
                    if (state < 0 || state >= int(d->materials.size()))
                        broken("Invalid primitive state");
                    if (part.mode == 0x0004 && part.indices.size() % 3)
                        broken("Incomplete triangle");
                    if (part.mode == 0x0001 && part.indices.size() % 2)
                        broken("Incomplete line");
                    part.count = part.indices.size();
                    mesh.parts.push_back(std::move(part));
                }
                lod.meshes.push_back(std::move(mesh));
            }
            d->lods.push_back(std::move(lod));
        }
        ++control;
    }
    if (d->lods.empty())
        broken("Missing LOD geometry");
    if (!discardAnimations) {
        for (auto a : child(root, "animations").children("animation")) {
            Data::Animation anim;
            anim.frames = a->number(0);
            anim.fps = a->number(1);
            for (auto node : child(*a, "anim_nodes").children("anim_node")) {
                ShapeAnimation::Channel ch;
                auto rotationKey = [&](const auto &key) {
                    ShapeAnimation::RotationKey k;
                    k.frame = key.number(0);
                    const float msts[4] = {float(key.number(1)), float(key.number(2)), float(key.number(3)),
                                           float(key.number(4, 1))};
                    ShapeAnimation::fromMsts(msts, k.rotation);
                    ch.rotations.push_back(k);
                };
                for (auto ctrl : child(*node, "controllers").children()) {
                    for (auto key : ctrl->children()) {
                        if ((ctrl->name() == "linear_pos" && key->name() == "linear_key") ||
                            (ctrl->name() == "tcb_pos" && key->name() == "tcb_key")) {
                            ShapeAnimation::PositionKey k;
                            k.frame = key->number(0);
                            const QVector3D p = vec(*key, 1);
                            k.position[0] = p.x();
                            k.position[1] = p.y();
                            k.position[2] = p.z();
                            ch.positions.push_back(k);
                        } else if ((ctrl->name() == "tcb_rot" || ctrl->name() == "slerp_rot") &&
                                   (key->name() == "tcb_key" || key->name() == "slerp_rot")) {
                            rotationKey(*key);
                        }
                    }
                    if (ctrl->name() == "slerp_rot" && ctrl->children().empty() &&
                        !ctrl->scalar(4).isEmpty())
                        rotationKey(*ctrl);
                }
                ShapeAnimation::sortKeys(ch);
                anim.channels.push_back(std::move(ch));
            }
            d->animations.push_back(std::move(anim));
        }
    }
    for (auto &s : d->states) {
        s.dirty = true;
        s.namesDirty = true;
        s.matrices.clear();
        s.packets.clear();
        if (s.lod >= int(d->lods.size()))
            s.lod = 0;
    }
    clearSharedPackets();
    resolvePbrFactors();
    return d->health != Health::Broken;
}
void SFileComplex::resolvePbrFactors() {
    for (auto &mat : d->materials)
        mat.factors = MstsMaterials::pbr(mat.pbr) && mat.image >= 0
                ? d->pbrFactors.value(MstsMaterials::key(d->images[mat.image].name))
                : MstsMaterials::Factors();
}
void SFileComplex::loadMetadata(bool readFile) {
    d->detail = -1;
    d->alternative = 0;
    d->snap = false;
    d->boxes.clear();
    d->pbrFactors.clear();
    d->displays.clear();
    d->displayProblems.clear();
    d->controlAliases.clear();
    d->controlAliasProblems.clear();
    d->lights.clear();
    d->lightProblems.clear();
    d->emitters.clear();
    d->emitterProblems.clear();
    d->extension = ShapeLod::Extension::Default;
    d->lightSchedule = ShapeLights::Schedule::Default;
    d->selfLit = true;
    d->texturePath = d->textureRoot;
    if (readFile) {
        QString path = ContentPath::withExtension(d->path, "sd");
        if (!QFileInfo::exists(path))
            return;
        d->metadata = std::make_unique<SFileDetail::Document>();
        if (!d->metadata->read(path, false, d->options.compact)) {
            d->diagnostics << "Cannot read shape metadata";
            return;
        }
    }
    if (!d->metadata)
        return;
    // The reader MaSzyna's models share (task shapes 18), in an S file's
    // axes (task shapes 20).
    ShapeMetadata read = ShapeMetadata::from(d->metadata->root, ShapeAxes::Axes::Msts);
    d->detail = read.detail;
    d->alternative = read.alternative;
    d->snap = read.snapable;
    d->boxes = std::move(read.boxes);
    // PBR material factors (task shapes 13).
    readPbrFactors();
    resolvePbrFactors();
    d->displays = std::move(read.displays);
    d->displayProblems = std::move(read.displayProblems);
    d->controlAliases = std::move(read.controlAliases);
    d->controlAliasProblems = std::move(read.controlAliasProblems);
    d->lights = std::move(read.lights);
    d->lightProblems = std::move(read.lightProblems);
    d->emitters = std::move(read.emitters);
    d->emitterProblems = std::move(read.emitterProblems);
    d->extension = read.extension;
    d->lightSchedule = read.lightSchedule;
    d->selfLit = read.selfLit != ShapeLights::SelfLit::Off;
    d->texturePath +=TerrainSeason::shapeTextureDirectory(d->alternative, Game::season);
    if (!readFile)
        releaseTextures();
}
unsigned int SFileComplex::newState() {
    for (size_t i = 1; i < d->states.size(); ++i) {
        auto &s = d->states[i];
        if (!s.released)
            continue;
        // Its matrices and packets kept for it.
        Data::State fresh;
        std::swap(fresh.matrices, s.matrices);
        std::swap(fresh.packets, s.packets);
        s = std::move(fresh);
        return unsigned(i);
    }
    d->states.emplace_back();
    return d->states.size() - 1;
}
void SFileComplex::releaseState(unsigned int id) {
    if (id == 0 || id >= d->states.size())
        return;
    auto &s = d->states[id];
    s.released = true;
    drawnLights.resetState(id);
    s.animated = false;
    s.pose.clear();
}
void SFileComplex::setTextureOverride(unsigned int id, const QString &image, unsigned int texture,
                                      ShapeDisplays::Display::Surface surface) {
    if (id >= d->states.size())
        return;
    auto &overrides = d->states[id].overrides;
    for (int i = 0; i < int(d->images.size()); ++i) {
        const QString name = d->images[i].name.section(QLatin1Char('\\'), -1).section(QLatin1Char('/'), -1);
        if (name.compare(image, Qt::CaseInsensitive) != 0)
            continue;
        if (texture == 0)
            overrides.remove(i);
        else
            overrides[i] = {texture, surface};
    }
}
const QVector<ShapeDisplays::Display> &SFileComplex::displays() const { return d->displays; }
const QStringList &SFileComplex::displayProblems() const { return d->displayProblems; }
const QVector<ShapeControls::Alias> &SFileComplex::controlAliases() const { return d->controlAliases; }
const QStringList &SFileComplex::controlAliasProblems() const { return d->controlAliasProblems; }
const QVector<ShapeLights::Light> &SFileComplex::lights() const { return d->lights; }
const QStringList &SFileComplex::lightProblems() const { return d->lightProblems; }
const QVector<ShapeEmitters::Emitter> &SFileComplex::emitters() const { return d->emitters; }
const QStringList &SFileComplex::emitterProblems() const { return d->emitterProblems; }
void SFileComplex::setLightStrength(unsigned int id, int light, float strength) {
    drawnLights.setStrength(*this, id, light, strength);
}
void SFileComplex::pushLights(RenderQueue &queue, unsigned int id) {
    drawnLights.push(queue, *this, id, 0, ShapeLights::Drawn::What::Lights);
}
void SFileComplex::pushLightsAndDiscs(RenderQueue &queue, unsigned int id) {
    drawnLights.push(queue, *this, id, 0, ShapeLights::Drawn::What::LightsAndDiscs);
}
QStringList SFileComplex::imageNames() const {
    QStringList names;
    for (const auto &image : d->images)
        names << image.name.section(QLatin1Char('\\'), -1).section(QLatin1Char('/'), -1);
    return names;
}
QStringList SFileComplex::readImageNames(const QString &path) {
    SFileDetail::Document document;
    QStringList names;
    if (!document.read(path, false, false, true) || !document.root)
        return names;
    for (auto p : child(document.root, "images").children("image"))
        names << p->scalar(0).section(QLatin1Char('\\'), -1).section(QLatin1Char('/'), -1);
    return names;
}
int SFileComplex::partCount() const {
    return d->loaded ? int(d->matrices.size()) : 0;
}
bool SFileComplex::partShown(unsigned int stateId, int part) const {
    if (stateId >= d->states.size())
        return true;
    const QMap<QString, bool> &names = d->states[stateId].names;
    // Hidden by its own name or a parent's.
    for (int at = part; at >= 0 && at < partCount(); at = partParent(at))
        if (!names.value(partName(at).toLower(), true))
            return false;
    return true;
}

QString SFileComplex::partName(int part) const {
    return part >= 0 && part < partCount() ? d->matrices[part].name : QString();
}
int SFileComplex::partParent(int part) const {
    if (part <= 0 || part >= partCount() || d->lods.empty() || part >= int(d->lods[0].parents.size()))
        return -1;
    return d->lods[0].parents[part];
}
bool SFileComplex::partRest(int part, float *out) const {
    if (part < 0 || part >= partCount())
        return false;
    std::copy(d->matrices[part].transform.constData(), d->matrices[part].transform.constData() + 16, out);
    return true;
}
float SFileComplex::partLastFrame(int part) const {
    if (part < 0 || part >= partCount() || d->animations.empty() ||
        part >= int(d->animations[0].channels.size()) || d->animations[0].channels[part].empty())
        return -1.0f;
    return d->animations[0].channels[part].lastFrame();
}
const ShapeAnimation::Channel *SFileComplex::partChannel(int part) const {
    if (part < 0 || part >= partCount() || d->animations.empty() || part >= int(d->animations[0].channels.size()))
        return nullptr;
    return &d->animations[0].channels[part];
}
bool SFileComplex::partAtFrame(int part, float frame, float *out) const {
    if (part < 0 || part >= partCount())
        return false;
    const float *rest = d->matrices[part].transform.constData();
    if (d->animations.empty() || part >= int(d->animations[0].channels.size()))
        std::copy(rest, rest + 16, out);
    else
        ShapeAnimation::pose(d->animations[0].channels[part], frame, rest, out);
    return true;
}
float SFileComplex::animationFrames() const {
    return d->loaded && !d->animations.empty() ? d->animations[0].frames : 0.0f;
}
float SFileComplex::animationRate() const {
    return d->loaded && !d->animations.empty() ? d->animations[0].fps : 0.0f;
}
void SFileComplex::setPartFrame(unsigned int id, int part, float frame) {
    if (id >= d->states.size())
        return;
    const unsigned int version = d->states[id].pose.version;
    d->states[id].pose.setFrame(part, frame);
    d->states[id].dirty |= d->states[id].pose.version != version;
}
void SFileComplex::setPartTransform(unsigned int id, int part, const float *local) {
    if (id >= d->states.size())
        return;
    const unsigned int version = d->states[id].pose.version;
    d->states[id].pose.setTransform(part, local);
    d->states[id].dirty |= d->states[id].pose.version != version;
}
bool SFileComplex::partTriangles(int part, std::vector<float> &points, std::vector<float> &uvs) const {
    points.clear();
    uvs.clear();
    if (part < 0 || part >= partCount() || d->lods.empty() || d->points.empty())
        return false;
    for (const auto &mesh : d->lods[0].meshes) {
        for (const auto &p : mesh.parts) {
            if (p.material < 0 || size_t(p.material) >= d->materials.size() || d->materials[size_t(p.material)].matrix != part)
                continue;
            for (size_t i = 0; i + 2 < p.indices.size(); i += 3) {
                const auto valid = [&](size_t k) {
                    return p.indices[i + k] >= 0 && size_t(p.indices[i + k]) < mesh.vertices.size();
                };
                if (!valid(0) || !valid(1) || !valid(2))
                    continue;
                for (size_t k = 0; k < 3; ++k) {
                    const auto &vertex = mesh.vertices[size_t(p.indices[i + k])];
                    const QVector3D at = vertex.point >= 0 && size_t(vertex.point) < d->points.size()
                            ? d->points[size_t(vertex.point)] : QVector3D();
                    const QVector2D uv = vertex.uv >= 0 && size_t(vertex.uv) < d->uvs.size()
                            ? d->uvs[size_t(vertex.uv)] : QVector2D();
                    points.insert(points.end(), {at.x(), at.y(), at.z()});
                    uvs.insert(uvs.end(), {uv.x(), uv.y()});
                }
            }
        }
    }
    return true;
}

bool SFileComplex::cpuTriangleParts(const QString &path, const QString &texPath, std::vector<TrianglePart> &parts) {
    parts.clear();
    SFileComplex shape(path, QFileInfo(path).fileName(), texPath);
    ShapeLoadOptions options;
    options.insert(QString::fromLatin1(ShapeLoadOption::FirstLodOnly), true);
    shape.setLoadOptions(options);
    if (!shape.loadData() || shape.d->lods.empty() || shape.d->points.empty())
        return false;
    const Data &d = *shape.d;
    const unsigned int state = shape.newState();
    for (int part = 0; part < shape.partCount(); ++part) {
        float m[16];
        if (!shape.partMatrix(state, part, m))
            continue;
        // This matrix's parts by surface and vegetation.
        size_t first = parts.size();
        for (const auto &mesh : d.lods[0].meshes)
            for (const auto &p : mesh.parts) {
                // Triangle lists only (not lines or points).
                if (p.mode != 0x0004 || p.material < 0 || size_t(p.material) >= d.materials.size()
                        || d.materials[size_t(p.material)].matrix != part)
                    continue;
                const Data::Material &material = d.materials[size_t(p.material)];
                TrianglePart::Surface surface;
                if (material.pbr == MstsMaterials::Shader::PbrBlended)
                    surface = TrianglePart::Surface::Blended;
                else if (material.pbr == MstsMaterials::Shader::Pbr || material.alpha == 1)
                    surface = material.alphaTest && material.alpha != 1 ? TrianglePart::Surface::AlphaTest
                                                                         : TrianglePart::Surface::Opaque;
                else
                    surface = material.alphaTest ? TrianglePart::Surface::AlphaTest : TrianglePart::Surface::Blended;
                const bool vegetation = material.light == -9 || material.light == -10;
                size_t into = parts.size();
                for (size_t k = first; k < parts.size(); ++k)
                    if (parts[k].surface == surface && parts[k].vegetation == vegetation)
                        into = k;
                if (into == parts.size()) {
                    parts.emplace_back();
                    parts.back().surface = surface;
                    parts.back().vegetation = vegetation;
                }
                std::vector<float> &out = parts[into].triangles;
                for (size_t i = 0; i + 2 < p.indices.size(); i += 3) {
                    bool valid = true;
                    for (size_t k = 0; k < 3; ++k)
                        valid = valid && p.indices[i + k] >= 0 && size_t(p.indices[i + k]) < mesh.vertices.size()
                                && mesh.vertices[size_t(p.indices[i + k])].point >= 0
                                && size_t(mesh.vertices[size_t(p.indices[i + k])].point) < d.points.size();
                    if (!valid)
                        continue;
                    for (size_t k = 0; k < 3; ++k) {
                        const QVector3D &at = d.points[size_t(mesh.vertices[size_t(p.indices[i + k])].point)];
                        for (int r = 0; r < 3; ++r)
                            out.push_back(m[r] * at.x() + m[4 + r] * at.y() + m[8 + r] * at.z() + m[12 + r]);
                    }
                }
            }
        (void)first;
    }
    parts.erase(std::remove_if(parts.begin(), parts.end(), [](const TrianglePart &p) { return p.triangles.empty(); }),
                parts.end());
    return true;
}

bool SFileComplex::cpuBakeShape(const QString &path, const QString &texPath, int level, BakeShape &out,
                                float levelDistance, int lodBias) {
    out = BakeShape();
    SFileComplex shape(path, QFileInfo(path).fileName(), texPath);
    if (!shape.loadData() || shape.d->lods.empty() || shape.d->points.empty())
        return false;
    const Data &d = *shape.d;
    out.levels = int(d.lods.size());
    out.displays = !d.displays.isEmpty();
    out.emitters = !d.emitters.isEmpty();
    for (const Data::Matrix &matrix : d.matrices)
        out.clock = out.clock || matrix.name.contains(QLatin1String("HAND_CLOCK"), Qt::CaseInsensitive);
    // The level asked for, else the one drawn at levelDistance (the first
    // LOD control's levels, as distanceLevelCount), else the last.
    int lodIndex = level < 0 || level >= out.levels ? out.levels - 1 : level;
    if (level < 0 && levelDistance > 0.0f) {
        int count = 0;
        while (count < out.levels && d.lods[size_t(count)].control == d.lods[0].control)
            ++count;
        std::vector<float> distances(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i)
            distances[size_t(i)] = d.lods[size_t(i)].distance;
        lodIndex = ShapeLod::levelAtDistance(distances.data(), count, d.size * 0.5f, levelDistance, lodBias);
    }
    out.level = lodIndex;
    std::vector<QMatrix4x4> matrices;
    shape.fillMatrices(lodIndex, nullptr, false, 0.0f, matrices);
    // Night textures (task 35) by image, looked up once.
    const bool nightBit = (d.alternative & NightTextures::AlternativeFlag) != 0;
    std::vector<QString> nights(d.images.size());
    std::vector<bool> nightLooked(d.images.size(), false);
    for (const auto &mesh : d.lods[size_t(lodIndex)].meshes)
        for (const auto &p : mesh.parts) {
            if (p.mode != 0x0004 || p.material < 0 || size_t(p.material) >= d.materials.size())
                continue;
            const Data::Material &material = d.materials[size_t(p.material)];
            if (material.matrix < 0 || size_t(material.matrix) >= matrices.size())
                continue;
            // As its packets draw it (SFileComplexGL's alpha).
            const TrianglePart::Surface surface = material.alpha == 1 ? TrianglePart::Surface::Opaque
                    : material.alphaTest ? TrianglePart::Surface::AlphaTest : TrianglePart::Surface::Blended;
            const bool vegetation = material.light == -9 || material.light == -10;
            const int light = MstsMaterials::lightMaterial(material.light, d.selfLit);
            QString texture, night;
            if (material.image >= 0 && size_t(material.image) < d.images.size()) {
                const size_t image = size_t(material.image);
                texture = d.texturePath + "/" + d.images[image].name;
                if (nightBit && !nightLooked[image]) {
                    nightLooked[image] = true;
                    nights[image] = NightTextures::find(d.texturePath, d.images[image].name);
                }
                night = nights[image];
            }
            BakePart *into = nullptr;
            for (BakePart &part : out.parts)
                if (part.texture == texture && part.surface == surface && part.vegetation == vegetation
                        && part.light == light)
                    into = &part;
            if (into == nullptr) {
                out.parts.emplace_back();
                into = &out.parts.back();
                into->texture = texture;
                into->surface = surface;
                into->vegetation = vegetation;
                into->light = light;
                into->night = night;
            }
            const QMatrix4x4 &m = matrices[size_t(material.matrix)];
            const QMatrix3x3 nm = m.normalMatrix();
            const float *n3 = nm.constData();
            // Triangles last to first, each turned round, as the packets
            // (the mirror in x turns the winding).
            const size_t count = p.indices.size() / 3;
            for (size_t t = count; t-- > 0;) {
                const Data::Vertex *corner[3] = {};
                bool valid = true;
                for (int k = 0; k < 3; ++k) {
                    const int index = p.indices[t * 3 + size_t(2 - k)];
                    if (index < 0 || size_t(index) >= mesh.vertices.size()) {
                        valid = false;
                        break;
                    }
                    const Data::Vertex &v = mesh.vertices[size_t(index)];
                    valid = valid && v.point >= 0 && size_t(v.point) < d.points.size() && v.normal >= 0
                            && size_t(v.normal) < d.normals.size();
                    corner[k] = &v;
                }
                if (!valid)
                    continue;
                for (int k = 0; k < 3; ++k) {
                    const Data::Vertex &v = *corner[k];
                    const QVector3D at = m.map(d.points[size_t(v.point)]);
                    const QVector3D n0 = d.normals[size_t(v.normal)];
                    QVector3D n(n3[0] * n0.x() + n3[3] * n0.y() + n3[6] * n0.z(),
                                n3[1] * n0.x() + n3[4] * n0.y() + n3[7] * n0.z(),
                                n3[2] * n0.x() + n3[5] * n0.y() + n3[8] * n0.z());
                    n.normalize();
                    const QVector2D uv = v.uv >= 0 && size_t(v.uv) < d.uvs.size() ? d.uvs[size_t(v.uv)] : QVector2D();
                    into->vertices.insert(into->vertices.end(), {at.x(), at.y(), at.z(), n.x(), n.y(), n.z(),
                                                                 uv.x(), uv.y()});
                }
            }
        }
    out.parts.erase(std::remove_if(out.parts.begin(), out.parts.end(),
                                   [](const BakePart &part) { return part.vertices.empty(); }),
                    out.parts.end());
    return true;
}

bool SFileComplex::partBright(int part) const {
    if (part < 0 || part >= partCount() || d->lods.empty())
        return false;
    bool any = false;
    for (const auto &mesh : d->lods[0].meshes)
        for (const auto &p : mesh.parts) {
            if (p.indices.empty() || p.material < 0 || size_t(p.material) >= d->materials.size()
                    || d->materials[size_t(p.material)].matrix != part)
                continue;
            const int light = d->materials[size_t(p.material)].light;
            if (light != -8 && light != -11)
                return false;
            any = true;
        }
    return any;
}

bool SFileComplex::partMatrix(unsigned int id, int part, float *out) const {
    if (id >= d->states.size() || part < 0 || part >= partCount() || d->lods.empty())
        return false;
    const auto &s = d->states[id];
    std::vector<QMatrix4x4> matrices;
    fillMatrices(0, &s.pose, s.animated, s.frame, matrices);
    if (part >= int(matrices.size()))
        return false;
    std::copy(matrices[part].constData(), matrices[part].constData() + 16, out);
    return true;
}
void SFileComplex::clearPose(unsigned int id) {
    if (id >= d->states.size())
        return;
    const unsigned int version = d->states[id].pose.version;
    d->states[id].pose.clear();
    d->states[id].dirty |= d->states[id].pose.version != version;
}
void SFileComplex::setAnimated(unsigned int id, bool val) {
    if (id >= d->states.size())
        return;
    d->states[id].animated = val;
    d->states[id].dirty = true;
}
void SFileComplex::setEnabledSubObjs(unsigned int id, unsigned int val) {
    if (id >= d->states.size())
        return;
    d->states[id].enabled = val;
}
void SFileComplex::setCurrentDistanceLevel(unsigned int id, int level) {
    if (id >= d->states.size())
        return;
    auto &s = d->states[id];
    level = level >= 0 && level < int(d->lods.size()) ? level : 0;
    // Set per object and frame by ShapeLod: nothing to redo when it holds.
    if (level == s.lod)
        return;
    s.namesDirty = true;
    s.disabledSubs.clear();
    s.lod = level;
    s.dirty = true;
    s.packets.clear();
}
int SFileComplex::distanceLevelCount() const {
    if (!d->loaded || d->lods.empty())
        return 0;
    // The first LOD control's levels (pushRenderItem() draws one level).
    int count = 0;
    while (count < int(d->lods.size()) && d->lods[count].control == d->lods[0].control)
        ++count;
    return count;
}
float SFileComplex::distanceLevelDistance(int level) const {
    return level >= 0 && level < int(d->lods.size()) ? d->lods[level].distance : 0.0f;
}
ShapeLod::Extension SFileComplex::distanceLevelExtension() const { return d->extension; }
ShapeLights::Schedule SFileComplex::lightSchedule() const { return d->lightSchedule; }
void SFileComplex::enableSubObjByNameQueue(unsigned int id, const QString &name, bool val) {
    if (id < d->states.size()) {
        d->states[id].names[name.toLower()] = val;
        d->states[id].namesDirty = true;
    }
}
void SFileComplex::enableSubObjByName(unsigned int id, const QString &name, bool val) {
    enableSubObjByNameQueue(id, name, val);
}
void SFileComplex::enablePart(unsigned int uid, unsigned int id) {
    if (id < d->states.size())
        d->states[id].disabledParts.remove(uid);
}
void SFileComplex::disablePart(unsigned int uid, unsigned int id) {
    if (id < d->states.size())
        d->states[id].disabledParts.insert(uid);
}
void SFileComplex::updateSim(float dt, unsigned int id) {
    if (id >= d->states.size() || !std::isfinite(dt))
        return;
    auto &s = d->states[id];
    if (s.animated && !d->animations.empty()) {
        auto &a = d->animations[0];
        s.frame = dt <= 0 ? 0 : (a.frames > 0 ? std::fmod(s.frame + dt * a.fps, a.frames) : 0);
        s.dirty = true;
    }
}
void SFileComplex::invalidateRenderState(bool) {
    for (auto &s : d->states)
        s.dirty = true;
    clearSharedPackets();
}
void SFileComplex::clearSharedPackets() {
    d->staticMatrices.clear();
    d->sharedPackets.clear();
}
const std::vector<QMatrix4x4> &SFileComplex::staticMatrices(int lod) {
    if (d->staticMatrices.size() != d->lods.size())
        d->staticMatrices.assign(d->lods.size(), {});
    auto &matrices = d->staticMatrices[lod];
    if (matrices.empty())
        fillMatrices(lod, nullptr, false, 0.0f, matrices);
    return matrices;
}
QByteArray SFileComplex::packetKey(unsigned int id) const {
    const auto &s = d->states[id];
    QList<int> subs(s.disabledSubs.begin(), s.disabledSubs.end());
    QList<unsigned int> parts(s.disabledParts.begin(), s.disabledParts.end());
    std::sort(subs.begin(), subs.end());
    std::sort(parts.begin(), parts.end());
    QByteArray key;
    QDataStream out(&key, QIODevice::WriteOnly);
    out << qint32(s.lod) << quint32(s.enabled) << subs << parts;
    return key;
}
void SFileComplex::updateMatrices(unsigned int id) {
    auto &s = d->states[id];
    if (!s.dirty)
        return;
    fillMatrices(s.lod, &s.pose, s.animated, s.frame, s.matrices);
    s.dirty = false;
}
void SFileComplex::fillMatrices(int lodIndex, const ShapeAnimation::Pose *pose, bool looping, float frame,
                                std::vector<QMatrix4x4> &matrices) const {
    matrices.resize(d->matrices.size());
    const auto &lod = d->lods[lodIndex];
    const auto *channels = d->animations.empty() ? nullptr : &d->animations[0].channels;
    looping = looping && channels != nullptr && d->animations[0].frames > 0;
    for (int i : lod.matrixOrder) {
        QMatrix4x4 m = d->matrices[i].transform;
        if (pose != nullptr || looping) {
            const ShapeAnimation::Channel *channel =
                channels != nullptr && i < int(channels->size()) ? &(*channels)[i] : nullptr;
            const ShapeAnimation::Pose none;
            float local[16];
            (pose != nullptr ? *pose : none).local(i, channel, looping, frame,
                                                   d->matrices[i].transform.constData(), local);
            m = QMatrix4x4(local).transposed();
        }
        // Legacy MSTS convention: matrix 0 is the mirrored asset root.
        int parent = lod.parents[i];
        if (i == 0 || parent < 0) {
            matrices[i].setToIdentity();
            matrices[i].scale(-1, 1, 1);
            if (i != 0)
                matrices[i] *= m;
        } else
            matrices[i] = matrices[parent] * m;
    }
}
bool SFileComplex::matrixByName(const QString &name, float *out) const {
    if (!d->loaded || d->lods.empty())
        return false;
    for (size_t i = 0; i < d->matrices.size(); ++i)
        if (d->matrices[i].name.compare(name, Qt::CaseInsensitive) == 0) {
            std::vector<QMatrix4x4> matrices;
            fillMatrices(0, nullptr, false, 0.0f, matrices);
            if (i >= matrices.size())
                return false;
            std::copy(matrices[i].constData(), matrices[i].constData() + 16, out);
            return true;
        }
    return false;
}
bool SFileComplex::getBoxPoints(QVector<float> &out) {
    if (!d->loaded)
        return false;
    auto add = [&](const float *b) {
        for (int axis = 0; axis < 3; ++axis)
            for (int a = 0; a < 2; ++a)
                for (int c = 0; c < 2; ++c) {
                    int x = (axis + 1) % 3, y = (axis + 2) % 3;
                    for (int end = 0; end < 2; ++end) {
                        float p[3];
                        p[axis] = b[axis * 2 + end];
                        p[x] = b[x * 2 + a];
                        p[y] = b[y * 2 + c];
                        out << -p[0] << p[1] << p[2];
                    }
                }
    };
    if (d->boxes.empty())
        add(d->bound);
    else
        for (auto &box : d->boxes) {
            float b[] = {box[0], box[3], box[1], box[4], box[2], box[5]};
            add(b);
        }
    return true;
}
void SFileComplex::getFloorBorderLinePoints(float *&out) {
    if (!d->loaded || !out)
        return;
    auto add = [&](const float *b) {
        QVector3D p[] = {{b[0], std::min(b[2], b[3]), b[4]},
                         {b[0], std::min(b[2], b[3]), b[5]},
                         {b[1], std::min(b[2], b[3]), b[5]},
                         {b[1], std::min(b[2], b[3]), b[4]}};
        for (int j = 0; j < 4; ++j) {
            auto v = p[(j + 1) % 4] - p[j];
            float length = v.length();
            if (length == 0)
                continue;
            v /= length;
            for (float x = 0; x < length + 2; x += 4) {
                auto q = p[j] + v * x;
                *out++ = q.x();
                *out++ = q.y();
                *out++ = q.z();
            }
        }
    };
    if (d->boxes.empty())
        add(d->bound);
    else
        for (auto &box : d->boxes) {
            float b[] = {box[0], box[3], box[1], box[4], box[2], box[5]};
            add(b);
        }
}
bool SFileComplex::isSnapable() const { return d->snap; }
void SFileComplex::addSnapablePoints(QVector<float> &out) {
    if (!d->loaded)
        return;
    const float x0 = d->boxes.empty() ? d->bound[0] : d->boxes[0][0],
                x1 = d->boxes.empty() ? d->bound[1] : d->boxes[0][3];
    const float z0 = d->boxes.empty() ? -d->bound[4] : d->boxes[0][2],
                z1 = d->boxes.empty() ? -d->bound[5] : d->boxes[0][5];
    if (std::abs(z1 - z0) > std::abs(x1 - x0) * 4)
        out << (x0 + x1) / 2 << 0 << z0 << (x0 + x1) / 2 << 0 << z1;
    else
        out << x0 << 0 << (z0 + z1) / 2 << x1 << 0 << (z0 + z1) / 2;
}
void SFileComplex::fillShapeHierarchyInfo(ShapeHierarchyInfo *info, unsigned int id) {
    if (!info || !d->loaded || d->health == Health::Broken || id >= d->states.size() ||
        d->lods.empty())
        return;
    info->hierarchy.clear();
    info->matrices.clear();
    info->parts.clear();
    auto &state = d->states[id];
    auto &l = d->lods[state.lod];
    for (int p : l.parents)
        info->hierarchy << p;
    for (auto &m : d->matrices)
        info->matrices << m.name;
    for (auto &m : l.meshes)
        for (auto &p : m.parts) {
            if (p.material < 0 || p.material >= int(d->materials.size()))
                continue;
            auto &mat = d->materials[p.material];
            ShapeHierarchyInfo::ShapePart part;
            part.uid = p.uid;
            part.matrixId = mat.matrix;
            part.polyCount = p.mode == 0x0004 ? p.count / 3 : 0;
            part.enabled = !state.disabledParts.contains(p.uid);
            if (mat.image >= 0)
                part.textureName = d->images[mat.image].name;
            info->parts << part;
        }
}
void SFileComplex::fillContentHierarchyInfo(QVector<ContentHierarchyInfo *> &out, int parent) {
    auto *n = new ContentHierarchyInfo;
    n->name = d->name;
    n->shape = this;
    n->type = "shape";
    n->parent = parent;
    int index = out.size();
    out << n;
    for (int i = 0; i < int(d->lods.size()); ++i) {
        auto *l = new ContentHierarchyInfo;
        l->name = QString("Distance Level: %1 m").arg(d->lods[i].distance);
        l->shape = this;
        l->type = "shape";
        l->parent = index;
        l->distanceLevelId = i;
        out << l;
    }
}
