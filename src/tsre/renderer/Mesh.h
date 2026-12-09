/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef MESH_H
#define MESH_H

#include <QtGlobal>
#include <QByteArray>
#include <vector>
#include <tsre/renderer/MeshHandle.h>
#include <tsre/renderer/RenderItem.h>

class QOpenGLFunctions;
class QRhi;
class QRhiBuffer;
class QRhiTexture;
class QRhiResourceUpdateBatch;

// Data a producer hands to the renderer. Without indices the mesh draws
// vertex ranges.
struct MeshData {
    // How the renderer reads the vertices. FloatLayout interleaves floats in
    // `layout` (V, VT, VNT or VNTA). TerrainHeightNormal is the paged
    // terrain vertex: a float height and a packed 2_10_10_10 normal, 8 bytes.
    // Buffer is plain storage without vertex attributes, for uniform blocks
    // or an index buffer other meshes share.
    enum Format : unsigned char { FloatLayout = 0, TerrainHeightNormal, Buffer };
    Format format = FloatLayout;
    RenderItem::VertexAttr layout = RenderItem::NO_ATTR;
    // FloatLayout vertices; the other formats use `bytes`.
    std::vector<float> vertices;
    QByteArray bytes;
    QByteArray indices;
    RenderItem::IndexType indexType = RenderItem::INDEX_U16;
    // Draw with this mesh's storage as the index buffer instead of `indices`.
    MeshHandle sharedIndices;
    // Ranges are rewritten often (terrain editing).
    bool dynamic = false;
};

namespace Meshes {
    // Sets the data's indices (task renderer 56): 16-bit while every index
    // fits below 65535 (the 16-bit restart value), else 32-bit. Returns the
    // type, for the packets drawing the mesh.
    inline RenderItem::IndexType setIndices(MeshData &data, const std::vector<quint32> &indices,
                                            size_t vertexCount) {
        if (vertexCount < 65535u) {
            data.indexType = RenderItem::INDEX_U16;
            data.indices.resize(qsizetype(indices.size() * 2));
            quint16 *out = reinterpret_cast<quint16 *>(data.indices.data());
            for (size_t i = 0; i < indices.size(); ++i)
                out[i] = quint16(indices[i]);
        } else {
            data.indexType = RenderItem::INDEX_U32;
            data.indices = QByteArray(reinterpret_cast<const char *>(indices.data()),
                                      qsizetype(indices.size() * 4));
        }
        return data.indexType;
    }
    inline unsigned int indexBytes(RenderItem::IndexType type) {
        return type == RenderItem::INDEX_U32 ? 4u : 2u;
    }
    // A packet's range of an indexed mesh: count indices from first.
    inline void setIndexedRange(RenderItem::Mesh &mesh, RenderItem::IndexType type, unsigned int first,
                                unsigned int count) {
        mesh.indexed = true;
        mesh.indexType = type;
        mesh.indexOffset = first * indexBytes(type);
        mesh.baseVertex = 0;
        mesh.first = 0;
        mesh.count = count;
    }

    // Takes the data; the renderer uploads it before the mesh is first drawn.
    MeshHandle create(MeshData data);
    // Replaces the mesh's data; an invalid handle creates a new mesh.
    void update(MeshHandle &handle, MeshData data);
    // Rewrites bytes of the mesh's vertex data (or plain storage) in place,
    // uploaded before the next draw. False for a dead mesh or a range outside
    // the data.
    bool updateRange(MeshHandle handle, int byteOffset, const void *data, int bytes);
    // Frees the mesh and resets the handle. The GL objects go on the GL thread.
    void release(MeshHandle &handle);

    // Renderer side, GL thread with a context of the share group current.
    struct Buffers {
        unsigned int vertexBuffer = 0;
        unsigned int indexBuffer = 0;
        MeshData::Format format = MeshData::FloatLayout;
        RenderItem::VertexAttr layout = RenderItem::NO_ATTR;
        // Changes whenever the buffers, the format or the layout change, so
        // per-context vertex arrays know to rebuild.
        quint64 stamp = 0;
    };
    // Uploads pending data and ranges and returns the mesh's buffers; false
    // for a released mesh.
    bool prepare(MeshHandle handle, QOpenGLFunctions *f, Buffers &buffers);
    // Whether the handle still names a live mesh.
    bool alive(MeshHandle handle);
    // Deletes the buffers of released meshes.
    void collectGarbage(QOpenGLFunctions *f);
    // Changes whenever a mesh is released, so renderers know when to drop
    // vertex arrays of released meshes.
    quint64 releaseCount();
    // Enables the vertex attributes of a mesh on the bound vertex array,
    // reading from the bound array buffer.
    void setupAttributes(QOpenGLFunctions *f, const Buffers &buffers);

    // QRhi renderer side, GUI thread. Meshes live in RhiContext's QRhi.
    struct RhiBuffers {
        QRhiBuffer *vertexBuffer = nullptr;
        QRhiBuffer *indexBuffer = nullptr;
        // Where the mesh's data starts in them, in bytes: meshes share buffers.
        quint32 vertexOffset = 0;
        quint32 indexOffset = 0;
        MeshData::Format format = MeshData::FloatLayout;
        RenderItem::VertexAttr layout = RenderItem::NO_ATTR;
    };
    // Records uploads of pending data and ranges into the batch and returns
    // the mesh's buffers; false for a released mesh. firstUpload false: a
    // mesh never uploaded waits (false, nothing recorded; the renderer's
    // per-frame upload budget); new data of an uploaded one still goes.
    // uploaded: whether it recorded an upload (else it only looked up).
    // uploadNs: the time an upload took (timed only when one is due: a
    // timer for every draw cost 1 ms a frame at Prudnik's freight station).
    bool prepareRhi(MeshHandle handle, QRhi *rhi, QRhiResourceUpdateBatch *batch,
                    RhiBuffers &buffers, bool firstUpload = true, bool *uploaded = nullptr,
                    qint64 *uploadNs = nullptr);
    // A Buffer-format mesh (terrain patch parameters) as a one-row RGBA32F
    // texture, one texel per 16 bytes, for shaders to fetch from.
    QRhiTexture *dataTextureRhi(MeshHandle handle, QRhi *rhi, QRhiResourceUpdateBatch *batch);
    // Releases the QRhi buffers of released meshes.
    void collectGarbageRhi();
    // Releases every QRhi buffer, before the QRhi goes away.
    void releaseAllRhi();
    // The live QRhi buffers' bytes by kind and the uploads since the last
    // call, for TSRE_RHI_TRACE.
    QString rhiTraceSummary();
    // The meshes' memory for the memory log, in bytes: their QRhi buffers
    // and data textures (GPU), and the data of meshes not drawn yet (CPU).
    struct RhiMemory {
        qint64 gpu = 0, pending = 0;
        // The live VNTA and PBR meshes' data (shapes, task renderer 56), and
        // what the same corners take as plain triangle lists.
        qint64 shapes = 0, shapeLists = 0;
    };
    RhiMemory rhiMemory();
    // Where a mesh's QRhi data lies (TSRE_SELECT_DEBUG, task renderer 42):
    // its vertex and index storage as a part of a shared chunk (the chunk's
    // number in its pool, the part's offset and its size, rounded up to 256
    // bytes) or a buffer of its own (chunk -1, the buffer's size; size 0:
    // none). Chunk -2: a part of a chunk its pool no longer has.
    struct RhiPlace {
        bool live = false;
        bool uploaded = false;
        MeshData::Format format = MeshData::FloatLayout;
        RenderItem::VertexAttr layout = RenderItem::NO_ATTR;
        // The vertex data's bytes as uploaded.
        int vertexBytes = 0;
        int vertexChunk = -1;
        quint32 vertexOffset = 0;
        quint32 vertexSize = 0;
        int indexChunk = -1;
        quint32 indexOffset = 0;
        quint32 indexSize = 0;
        // The mesh whose storage holds this one's indices (paged terrain).
        MeshHandle sharedIndices;
    };
    RhiPlace rhiPlace(MeshHandle handle);
}

#endif // MESH_H
