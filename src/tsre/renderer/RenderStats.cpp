/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/renderer/RenderStats.h>
#include <tsre/renderer/Renderer.h>

#include <QElapsedTimer>
#include <QJsonArray>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QVector>

#include <atomic>

#ifndef GL_PRIMITIVES_GENERATED
#define GL_PRIMITIVES_GENERATED 0x8C87
#endif
#ifndef GL_SAMPLES_PASSED
#define GL_SAMPLES_PASSED 0x8914
#endif

namespace RenderStats {
namespace {

struct PendingQuery {
    Phase phase;
    // 0 when the query counts samples only.
    GLuint primitives;
    GLuint samples;
};

struct State {
    bool enabled = false;
    bool inFrame = false;
    Category category = CategoryOther;
    int activePhase = -1;
    // The phase draws are counted in: as activePhase, kept without GL
    // queries too (QRhi).
    int drawPhase = -1;
    bool samplesPaused = false;
    FrameStats current;
    FrameStats last;
    quint64 frameCounter = 0;
    quint64 renderItemsAtStart = 0;
    quint64 matrixClonesAtStart = 0;
    QElapsedTimer timer;

    // Query objects are reused across frames and belong to one GL context.
    QOpenGLContext *queryContext = nullptr;
    QVector<GLuint> queryPool;
    int queryPoolUsed = 0;
    QVector<PendingQuery> pending;
    bool queriesFailed = false;
};

State &state() {
    static State s;
    return s;
}

std::atomic<quint64> renderItemCounter{0};
std::atomic<quint64> matrixCloneCounter{0};

QOpenGLExtraFunctions *queryFunctions() {
    QOpenGLContext *context = QOpenGLContext::currentContext();
    if (context == nullptr)
        return nullptr;
    State &s = state();
    if (s.queryContext != context) {
        // Queries from a destroyed context cannot be released here.
        s.queryContext = context;
        s.queryPool.clear();
        s.queryPoolUsed = 0;
        s.pending.clear();
    }
    return context->extraFunctions();
}

GLuint takeQuery(QOpenGLExtraFunctions *f) {
    State &s = state();
    if (s.queryPoolUsed == s.queryPool.size()) {
        GLuint id = 0;
        f->glGenQueries(1, &id);
        s.queryPool.push_back(id);
    }
    return s.queryPool[s.queryPoolUsed++];
}

}

bool enabled() {
    return state().enabled;
}

void setEnabled(bool enabled) {
    state().enabled = enabled;
}

void beginFrame() {
    State &s = state();
    if (!s.enabled)
        return;
    s.current = FrameStats();
    s.current.frameIndex = ++s.frameCounter;
    s.renderItemsAtStart = renderItemCounter.load(std::memory_order_relaxed);
    s.matrixClonesAtStart = matrixCloneCounter.load(std::memory_order_relaxed);
    s.activePhase = -1;
    s.drawPhase = -1;
    s.samplesPaused = false;
    s.queryPoolUsed = 0;
    s.pending.clear();
    s.queriesFailed = false;
    s.inFrame = true;
    s.timer.start();
}

void endFrame() {
    State &s = state();
    if (!s.inFrame)
        return;
    if (s.activePhase >= 0)
        endPhase(static_cast<Phase>(s.activePhase));
    s.inFrame = false;

    FrameStats &frame = s.current;
    frame.renderItemsCreated = renderItemCounter.load(std::memory_order_relaxed)
            - s.renderItemsAtStart;
    frame.matrixClones = matrixCloneCounter.load(std::memory_order_relaxed)
            - s.matrixClonesAtStart;

    QOpenGLExtraFunctions *f = queryFunctions();
    frame.gpuQueriesValid = f != nullptr && !s.queriesFailed;
    if (frame.gpuQueriesValid) {
        for (const PendingQuery &query : s.pending) {
            GLuint primitives = 0;
            GLuint samples = 0;
            if (query.primitives != 0)
                f->glGetQueryObjectuiv(query.primitives, GL_QUERY_RESULT, &primitives);
            f->glGetQueryObjectuiv(query.samples, GL_QUERY_RESULT, &samples);
            frame.phases[query.phase].primitives += primitives;
            frame.phases[query.phase].samples += samples;
        }
    }
    s.pending.clear();
    frame.cpuMs = s.timer.nsecsElapsed() / 1000000.0;
    s.last = frame;
}

bool inFrame() {
    return state().inFrame;
}

void beginPhase(Phase phase) {
    State &s = state();
    if (!s.inFrame || phase < 0 || phase >= PhaseCount)
        return;
    if (s.drawPhase < 0)
        s.drawPhase = phase;
    // GL does not allow nested queries of one target; keep the outer phase.
    if (s.activePhase >= 0)
        return;
    QOpenGLExtraFunctions *f = queryFunctions();
    if (f == nullptr) {
        s.queriesFailed = true;
        return;
    }
    PendingQuery query;
    query.phase = phase;
    query.primitives = takeQuery(f);
    query.samples = takeQuery(f);
    f->glBeginQuery(GL_PRIMITIVES_GENERATED, query.primitives);
    f->glBeginQuery(GL_SAMPLES_PASSED, query.samples);
    s.pending.push_back(query);
    s.activePhase = phase;
}

void endPhase(Phase phase) {
    State &s = state();
    if (s.inFrame && s.drawPhase == phase)
        s.drawPhase = -1;
    if (!s.inFrame || s.activePhase != phase)
        return;
    QOpenGLExtraFunctions *f = queryFunctions();
    if (f == nullptr) {
        s.queriesFailed = true;
    } else {
        if (!s.samplesPaused)
            f->glEndQuery(GL_SAMPLES_PASSED);
        f->glEndQuery(GL_PRIMITIVES_GENERATED);
    }
    s.activePhase = -1;
    s.samplesPaused = false;
}

void pauseSamples() {
    State &s = state();
    if (!s.inFrame || s.activePhase < 0 || s.samplesPaused)
        return;
    QOpenGLExtraFunctions *f = queryFunctions();
    if (f == nullptr)
        return;
    f->glEndQuery(GL_SAMPLES_PASSED);
    s.samplesPaused = true;
}

void resumeSamples(unsigned int callerQuery) {
    State &s = state();
    if (!s.inFrame || s.activePhase < 0 || !s.samplesPaused)
        return;
    QOpenGLExtraFunctions *f = queryFunctions();
    if (f == nullptr)
        return;
    const Phase phase = static_cast<Phase>(s.activePhase);
    if (callerQuery != 0)
        s.pending.push_back({phase, 0, callerQuery});
    const GLuint samples = takeQuery(f);
    f->glBeginQuery(GL_SAMPLES_PASSED, samples);
    s.pending.push_back({phase, 0, samples});
    s.samplesPaused = false;
}

void setCategory(Category category) {
    state().category = category;
}

Category category() {
    return state().category;
}

FrameStats &current() {
    return state().current;
}

FrameStats lastFrame() {
    return state().last;
}

void countRenderItem() {
    renderItemCounter.fetch_add(1, std::memory_order_relaxed);
}

void countMatrixClone() {
    matrixCloneCounter.fetch_add(1, std::memory_order_relaxed);
}

void countDraw(Category category, unsigned int glPrimitive, unsigned int vertexCount) {
    State &s = state();
    if (!s.inFrame)
        return;
    if (category < 0 || category >= CategoryCount)
        category = CategoryOther;
    quint64 primitives = vertexCount;
    if (glPrimitive == GL_TRIANGLES)
        primitives = vertexCount / 3;
    else if (glPrimitive == GL_LINES)
        primitives = vertexCount / 2;
    else if (glPrimitive == GL_LINE_STRIP)
        primitives = vertexCount > 0 ? vertexCount - 1 : 0;
    else if (glPrimitive == GL_TRIANGLE_STRIP || glPrimitive == GL_TRIANGLE_FAN)
        primitives = vertexCount > 2 ? vertexCount - 2 : 0;
    s.current.drawCalls++;
    s.current.categories[category].draws++;
    if (s.drawPhase >= 0) {
        s.current.phases[s.drawPhase].draws++;
        s.current.phases[s.drawPhase].categoryDraws[category]++;
    }
    s.current.categories[category].primitives += primitives;
}

void countCellDraw() {
    State &s = state();
    if (s.inFrame && s.drawPhase >= 0)
        s.current.phases[s.drawPhase].cellDraws++;
}

void countPassDraw(int pass) {
    State &s = state();
    if (!s.inFrame || pass < 0 || pass >= FrameStats::PassSlots)
        return;
    s.current.passDraws[pass]++;
}

const char *phaseName(Phase phase) {
    switch (phase) {
    case PhaseShadow: return "shadow";
    case PhaseSky: return "sky";
    case PhaseDistant: return "distant";
    case PhaseScene: return "scene";
    case PhaseUi: return "ui";
    case PhaseEnvironment: return "environment";
    case PhaseReflection: return "reflection";
    case PhaseViews: return "views";
    default: return "unknown";
    }
}

const char *categoryName(Category category) {
    switch (category) {
    case CategoryOther: return "other";
    case CategoryTerrain: return "terrain";
    case CategoryWorld: return "world";
    case CategoryOverlay: return "overlay";
    case CategoryTrains: return "trains";
    default: return "unknown";
    }
}

QJsonObject toJson(const FrameStats &stats) {
    QJsonObject phases;
    for (int i = 0; i < PhaseCount; ++i) {
        QJsonObject phase;
        phase["primitives"] = double(stats.phases[i].primitives);
        phase["samples"] = double(stats.phases[i].samples);
        phases[phaseName(static_cast<Phase>(i))] = phase;
    }
    QJsonObject categories;
    for (int i = 0; i < CategoryCount; ++i) {
        QJsonObject category;
        category["items"] = double(stats.categories[i].items);
        category["draws"] = double(stats.categories[i].draws);
        category["primitives"] = double(stats.categories[i].primitives);
        categories[categoryName(static_cast<Category>(i))] = category;
    }
    QJsonObject json;
    json["frameIndex"] = double(stats.frameIndex);
    json["cpuMs"] = stats.cpuMs;
    json["gpuQueriesValid"] = stats.gpuQueriesValid;
    json["phases"] = phases;
    json["categories"] = categories;
    json["renderItemsCreated"] = double(stats.renderItemsCreated);
    json["matrixClones"] = double(stats.matrixClones);
    json["queuedItems"] = double(stats.queuedItems);
    json["groupedPackets"] = double(stats.groupedPackets);
    json["groupedInstances"] = double(stats.groupedInstances);
    json["textureGroups"] = double(stats.textureGroups);
    json["drawCalls"] = double(stats.drawCalls);
    json["flushes"] = double(stats.flushes);
    json["culledInstances"] = double(stats.culledInstances);
    json["instancedDraws"] = double(stats.instancedDraws);
    json["instancedInstances"] = double(stats.instancedInstances);
    json["texturesCreated"] = double(stats.texturesCreated);
    json["textureCreateMs"] = stats.textureCreateMs;
    json["meshCreateMs"] = stats.meshCreateMs;
    json["bindingCreateMs"] = stats.bindingCreateMs;
    json["pipelineCreateMs"] = stats.pipelineCreateMs;
    json["uploadsDeferred"] = double(stats.uploadsDeferred);
    if (stats.exposureActive) {
        QJsonObject exposure;
        if (stats.exposureMeasured)
            exposure["measuredLog2"] = stats.exposureMeasuredLog2;
        exposure["referenceLog2"] = stats.exposureReferenceLog2;
        exposure["correction"] = stats.exposureCorrection;
        exposure["bias"] = stats.exposureBias;
        json["exposure"] = exposure;
    }
    static_assert(Renderer::PASS_COUNT <= FrameStats::PassSlots, "pass slots");
    // Shadow cascades follow the render passes.
    static const char *passNames[FrameStats::PassSlots] = {
        "sky", "distant", "terrain", "opaque", "alphaTest", "blended",
        "overlay", "water", "transmission", "ui", "shadow0", "shadow1", "shadow2"};
    static_assert(Renderer::PASS_COUNT == 10, "pass names");
    QJsonObject passDraws;
    for (int i = 0; i < FrameStats::PassSlots; ++i)
        passDraws[passNames[i]] = double(stats.passDraws[i]);
    json["passDraws"] = passDraws;
    return json;
}

}
