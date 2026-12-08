/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef RENDERSTATS_H
#define RENDERSTATS_H

#include <QtGlobal>
#include <QJsonObject>

// Per-frame renderer measurements. GPU phase counters come from GL queries;
// queue counters describe the renderer's gathered items and draw calls.
namespace RenderStats {

// Frame phases, in draw order.
enum Phase {
    PhaseShadow = 0,
    PhaseSky,
    PhaseDistant,
    PhaseScene,
    PhaseUi,
    PhaseEnvironment,
    PhaseReflection,
    // The cameras' and mirrors' views (renderer task 53).
    PhaseViews,
    PhaseCount
};

// Producer groups for gathered items.
enum Category {
    CategoryOther = 0,
    CategoryTerrain,
    CategoryWorld,
    CategoryOverlay,
    // Rolling stock: the simulation's trains and the loose and static
    // consists (gathered with the overlays, budgeted as the world).
    CategoryTrains,
    CategoryCount
};

struct PhaseCounters {
    quint64 primitives = 0;
    quint64 samples = 0;
    // Draw calls recorded within the phase (either renderer; the outer
    // phase when phases nest).
    quint64 draws = 0;
    // Of them, by producer (Category, as CategoryCounters) and world cells'
    // (renderer task 55).
    quint64 categoryDraws[CategoryCount] = {};
    quint64 cellDraws = 0;
};

struct CategoryCounters {
    quint64 items = 0;
    quint64 draws = 0;
    quint64 primitives = 0;
};

struct FrameStats {
    quint64 frameIndex = 0;
    double cpuMs = 0.0;
    bool gpuQueriesValid = false;
    PhaseCounters phases[PhaseCount];
    CategoryCounters categories[CategoryCount];

    // Heap churn during the frame.
    quint64 renderItemsCreated = 0;
    quint64 matrixClones = 0;

    // Gather queue shape.
    quint64 queuedItems = 0;
    quint64 groupedPackets = 0;
    quint64 groupedInstances = 0;
    quint64 textureGroups = 0;
    quint64 drawCalls = 0;
    quint64 flushes = 0;
    // Instances skipped because their bounds lie outside the view.
    quint64 culledInstances = 0;
    // Instanced draw calls and the instances they drew.
    quint64 instancedDraws = 0;
    quint64 instancedInstances = 0;
    // Draw calls per Renderer::RenderPass.
    static constexpr int PassSlots = 13;
    quint64 passDraws[PassSlots] = {};
    // GPU resources the frame made (QRhi): textures uploaded and the time
    // their uploads, meshes, resource sets and pipelines took on the CPU.
    quint64 texturesCreated = 0;
    double textureCreateMs = 0.0;
    double meshCreateMs = 0.0;
    double bindingCreateMs = 0.0;
    double pipelineCreateMs = 0.0;
    // Textures and meshes left for later frames by the upload budget.
    quint64 uploadsDeferred = 0;
    // Auto exposure (task renderer 29), when on: the view's measured log2
    // luminance (scene light; once measured), the hour's ordinary view's,
    // the adaptation's correction and the offset (stops).
    bool exposureActive = false;
    bool exposureMeasured = false;
    double exposureMeasuredLog2 = 0.0;
    double exposureReferenceLog2 = 0.0;
    double exposureCorrection = 0.0;
    double exposureBias = 0.0;
};

bool enabled();
void setEnabled(bool enabled);

void beginFrame();
void endFrame();
bool inFrame();

void beginPhase(Phase phase);
void endPhase(Phase phase);
// Occlusion queries cannot nest. A caller counting samples with its own
// GL_SAMPLES_PASSED query pauses the phase's one around it; on resume the
// caller's query (still owned by the caller) is added to the phase.
void pauseSamples();
void resumeSamples(unsigned int callerQuery);

void setCategory(Category category);
Category category();

FrameStats &current();
FrameStats lastFrame();

// Cheap process-wide allocation counters, always active.
void countRenderItem();
void countMatrixClone();

void countDraw(Category category, unsigned int glPrimitive, unsigned int vertexCount);
void countPassDraw(int pass);
// A world cell's draw (renderer task 55), counted in the phase.
void countCellDraw();

const char *phaseName(Phase phase);
const char *categoryName(Category category);
QJsonObject toJson(const FrameStats &stats);

// Scoped helpers keep begin/end pairs balanced across early returns.
class ScopedFrame {
public:
    explicit ScopedFrame(bool record) : active(record && enabled() && !inFrame()) {
        if (active)
            beginFrame();
    }
    ~ScopedFrame() {
        if (active)
            endFrame();
    }
private:
    bool active;
};

class ScopedPhase {
public:
    explicit ScopedPhase(Phase phase) : phase(phase) { beginPhase(phase); }
    ~ScopedPhase() { endPhase(phase); }
private:
    Phase phase;
};

class ScopedCategory {
public:
    explicit ScopedCategory(Category next) : previous(category()) { setCategory(next); }
    ~ScopedCategory() { setCategory(previous); }
private:
    Category previous;
};

}

#endif /* RENDERSTATS_H */
