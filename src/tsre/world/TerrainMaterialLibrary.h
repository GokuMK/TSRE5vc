#pragma once
#include <QString>
#include <QMap>
#include <QVector>
#include <QStringList>
#include <memory>

// One ground cover layer of a material (task terrain ground-cover, research):
// shapes scattered over the ground the material is painted on. Read from a
// GroundCover block of the material; a block that cannot be used is left out
// with a warning, never the file (the material keeps its texture).
struct GroundCoverLayer {
    struct Shape {
        QString file; // A glTF in the route's SHAPES.
        float weight = 1.0f;
    };
    QVector<Shape> shapes;
    // Shapes a square metre where the material is painted alone.
    float density = 1.0f;
    // Patchy density: noise features (m) and the share of the density they
    // vary (0 to 1); 0 none.
    float patchSize = 0.0f, patchAmount = 0.0f;
    float scaleMin = 1.0f, scaleMax = 1.0f;
    // Upright (0) to square on the ground (1); a random lean (degrees); the
    // share of the shape's height sunk into the ground.
    float align = 0.0f, tilt = 0.0f, sink = 0.0f;
    // The ground's slope it grows on (degrees).
    float slopeMin = 0.0f, slopeMax = 90.0f;
    // Full density to the first distance (m), thinned to none at the second
    // (GroundCover::keepShare: as the square of the distance, so far
    // ground shows its texture, not a wall of clumps).
    float fullDistance = 30.0f, endDistance = 80.0f;
    // How far its colour and shading go to the ground's with distance (0 to
    // 1): none to the full distance, this share from half way to the end
    // distance (QRhi variants B, C, D; the ground's colour is its texture's
    // average).
    float groundTint = 0.0f;
    // Kept clear of track and road centre lines (m).
    float clearance = 0.0f;
    bool castShadows = false;
    quint32 seed = 0;
};

// Route-wide procedural source. Independent of the MSTS TFile::Mat record.
struct TerrainMaterialDefinition {
    static constexpr const char *DefaultDetailTexture = "microtex.ace";
    static constexpr float DefaultDetailScale = 32.0f;
    quint32 uid = 0;
    QString displayName;
    QString texture; // Relative to the route's TERRTEX directory.
    QString detailTexture = DefaultDetailTexture;
    float detailScale = DefaultDetailScale;
    QVector<GroundCoverLayer> cover;
};

class TerrainMaterialLibrary {
public:
    static constexpr const char *FileName = "terrainmaterials.dat";
    explicit TerrainMaterialLibrary(QString routeDirectory);
    static std::shared_ptr<TerrainMaterialLibrary> current();
    bool reload();
    void poll(); // Throttled, UI thread only; never called by generation workers.
    bool save(QString &error);
    quint32 addImage(const QString &source, QString &error);
    bool rename(quint32 uid, const QString &name, QString &error);
    // Tools and tests (the ground cover test scene): a material's cover
    // layers set and the library saved.
    bool setCover(quint32 uid, const QVector<GroundCoverLayer> &cover, QString &error);
    const QMap<quint32,TerrainMaterialDefinition> &materials() const { return definitions; }
    const TerrainMaterialDefinition *find(quint32 uid) const;
    QString textureDirectory() const;
    QString path() const;
    QString error() const { return loadError; }
    // What the last load left out (cover blocks that could not be used).
    const QStringList &warnings() const { return loadWarnings; }
    quint64 revision() const { return generation; }
    static bool validTextureName(const QString &name);
private:
    QString directory, loadError;
    QStringList loadWarnings;
    QMap<quint32,TerrainMaterialDefinition> definitions;
    quint64 nextUid = 1, generation = 0;
    qint64 stamp = -1, fileSize = -1, nextPoll = 0;
    bool loaded = false;
};
