#pragma once
// Private implementation shared by the CPU and GL translation units.
#include "SFileComplex.h"
#include "SFileDocument.h"
#include <QMap>
#include <QMatrix4x4>
#include <QOpenGLContext>
#include <tsre/renderer/Mesh.h>
#include <QPointer>
#include <QQuaternion>
#include <QSet>
#include <QVector2D>
#include <QVector3D>
#include <array>
#include <limits>
#include <map>
#include <tsre/renderer/RenderItem.h>
#include <tsre/renderer/Renderer.h>
#include <tsre/shape/MstsMaterials.h>
#include <tsre/shape/ShapeAnimation.h>
#include <vector>
struct SFileComplex::Data {
    struct Options {
        bool firstLodOnly = false;
        bool compact = false;
        bool doubleSided = false;
    };
    struct Matrix {
        QString name;
        QMatrix4x4 transform;
    };
    struct Image {
        QString name;
        int id = -1;
        int address = -1;
        // TextureAlpha::Class of the texture once loaded.
        unsigned char alpha = 0;
        // Night texture (task 35): its file (looked up once: 0 not yet, 1
        // found, -1 none) and its TexLib texture while held.
        QString nightFile;
        signed char night = 0;
        int nightTex = -1;
        // A PBR map's (task shapes 13): its texels are data (TexLib::Data).
        bool data = false;
    };
    struct Material {
        int image = -1, matrix = 0, light = 0;
        float alpha = 0;
        bool alphaTest = false;
        // PBR (task shapes 13): PbrTexDiff or BlendAPbrTexDiff, its ORM and
        // normal map images (-1 none), and its factors (the .sd's).
        MstsMaterials::Shader pbr = MstsMaterials::Shader::Other;
        int ormImage = -1, normalImage = -1;
        MstsMaterials::Factors factors;
    };
    struct Vertex {
        int point = -1, normal = -1, uv = -1;
    };
    struct Part {
        int material = 0;
        unsigned int uid = 0;
        std::vector<int> indices;
        // Its first index in its mesh's buffer and how many (the buffers
        // are indexed, task renderer 56).
        int offset = 0, count = 0;
        // A PBR part's first index in its mesh's PBR buffer, else -1.
        int pbrOffset = -1;
        unsigned int mode = 0x0004;
        // Sphere around the part's vertices, set when it is uploaded.
        float boundCenter[3] = {0.0f, 0.0f, 0.0f};
        float boundRadius = -1.0f;
    };
    // A mesh's packed VNTA vertices and their indices, renderer-owned
    // while this exists.
    struct Gpu {
        MeshHandle mesh;
        int bytes = 0;
        RenderItem::IndexType indexType = RenderItem::INDEX_U16;
        Gpu() = default;
        Gpu(const Gpu &) = delete;
        Gpu &operator=(const Gpu &) = delete;
        ~Gpu() { Meshes::release(mesh); }
    };
    struct Mesh {
        int subobject = 0, vertexCount = 0;
        std::vector<int> geometryMap;
        std::vector<Vertex> vertices;
        std::vector<Part> parts;
        std::unique_ptr<Gpu> gpu;
        // Its PBR parts again with tangents (RenderItem::PBR), when it has
        // any.
        std::unique_ptr<Gpu> pbrGpu;
    };
    struct Lod {
        float distance = 0;
        int control = 0, sourceLevel = 0;
        std::vector<int> parents;
        std::vector<int> matrixOrder;
        std::vector<Mesh> meshes;
    };
    // One channel per matrix (ShapeAnimation).
    struct Animation {
        float frames = 0, fps = 0;
        std::vector<ShapeAnimation::Channel> channels;
    };
    struct State {
        bool animated = false, dirty = true, namesDirty = true;
        // Released (releaseState): newState() takes it again, its matrices
        // and packets kept (the renderer may still hold them this frame).
        bool released = false;
        float frame = 0;
        // Its parts posed (setPartFrame, setPartTransform).
        ShapeAnimation::Pose pose;
        int lod = 0;
        quint32 enabled = 0xffffffff;
        QMap<QString, bool> names;
        QSet<unsigned int> disabledParts;
        QSet<int> disabledSubs;
        // Texture overrides (setTextureOverride): by image, the texture
        // object drawn instead and its surface. A state with any owns its
        // packets.
        struct TextureOverride {
            unsigned int texture = 0;
            ShapeDisplays::Display::Surface surface = ShapeDisplays::Display::Surface::Shape;
        };
        QHash<int, TextureOverride> overrides;
        std::vector<QMatrix4x4> matrices;
        // Packets can still be queued when a state is cleared; retire them.
        struct PacketRetirer {
            void operator()(RenderItem *packet) const { Renderer::retirePacket(packet); }
        };
        std::vector<std::unique_ptr<RenderItem, PacketRetirer>> packets;
    };
    QString path, name, textureRoot, texturePath;
    Options options;
    qint64 loadDocumentBytes = 0, sourceBlocks = 0, sourceScalars = 0, skippedSourceBlocks = 0;
    double readMs = 0, extractMs = 0, metadataMs = 0, cleanupMs = 0;
    bool sourceAvailable = false; // Required CPU arrays survive until successful GL upload.
    bool loaded = false, attempted = false, snap = false, edited = false;
    Retention retention = Retention::Unloaded;
    Health health = Health::Valid;
    GpuState gpuState = GpuState::NotInitialized;
    int detail = -1, alternative = 0;
    // Night textures held (task 35): while the frame wants them.
    bool nightHeld = false;
    float size = 0;
    float bound[6] = {};
    std::vector<std::array<float, 6>> boxes;
    QStringList diagnostics;
    std::unique_ptr<SFileDetail::Document> document, metadata;
    std::vector<QVector3D> points, normals;
    std::vector<QVector2D> uvs;
    std::vector<Matrix> matrices;
    std::vector<Image> images;
    std::vector<Material> materials;
    // PBR material factors from the .sd (ESD_TSREMaterial), by key, and
    // whether the editor changed them.
    QHash<QString, MstsMaterials::Factors> pbrFactors;
    // Its displays: the .sd's ESD_TSREDisplay blocks (task scripting 02);
    // the blocks left out, why.
    QVector<ShapeDisplays::Display> displays;
    QStringList displayProblems;
    QVector<ShapeControls::Alias> controlAliases;
    QStringList controlAliasProblems;
    // Its lights: the .sd's ESD_TSRELight blocks (task shapes 14); the
    // problems.
    QVector<ShapeLights::Light> lights;
    QStringList lightProblems;
    // Its emitters: the .sd's ESD_TSREEmitter blocks (task shapes 15); the
    // problems.
    QVector<ShapeEmitters::Emitter> emitters;
    QStringList emitterProblems;
    // How far its last level is drawn on: the .sd's
    // ESD_TSREDistanceLevelExtension (task shapes 16).
    ShapeLod::Extension extension = ShapeLod::Extension::Default;
    // When its lights are on: the .sd's ESD_TSRELightSchedule (task
    // renderer 46).
    ShapeLights::Schedule lightSchedule = ShapeLights::Schedule::Default;
    // Its materials' own light shown: the .sd's ESD_TSRESelfLit (task
    // renderer 49); off, full and half bright lit as the rest (night
    // textures stay).
    bool selfLit = true;
    bool metadataEdited = false;
    std::vector<Lod> lods;
    std::vector<Animation> animations;
    std::vector<State> states{1};
    // Non-animated states share the static pose of their LOD and, when they
    // draw the same parts (see packetKey()), one packet set. Repeated objects
    // then submit the same packets and the renderer draws them instanced.
    std::vector<std::vector<QMatrix4x4>> staticMatrices;
    struct SharedPackets {
        quint64 frame = std::numeric_limits<quint64>::max();
        std::vector<std::unique_ptr<RenderItem, State::PacketRetirer>> packets;
        std::vector<RenderItem *> active;
        // Each active packet's primitive number (ShapePart selection ids).
        std::vector<int> activeNumbers;
    };
    std::map<QByteArray, SharedPackets> sharedPackets;
};
