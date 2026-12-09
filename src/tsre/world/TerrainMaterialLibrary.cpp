#include "TerrainMaterialLibrary.h"
#include <tsre/Game.h>
#include <tsre/fileFunctions/ContentPath.h>
#include <tsre/fileFunctions/RouteFiles.h>
#include <tsre/texture/AceLib.h>
#include <tsre/texture/DdsLib.h>
#include <tsre/texture/Texture.h>
#include <QImage>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QSaveFile>
#include <QTextStream>
#include <QStringConverter>
#include <QDateTime>
#include <QRegularExpression>
#include <QSet>
#include <QDebug>
#include <algorithm>
#include <cmath>
#include <limits>

namespace {
QString quote(QString text) {
    return '"'+text.replace('\\',"\\\\").replace('"',"\\\"")+ '"';
}
bool sameFileContents(const QFileInfo &a,const QFileInfo &b) {
    const QString first=a.canonicalFilePath(),second=b.canonicalFilePath();
    if (!first.isEmpty() && !second.isEmpty()
#ifdef Q_OS_WIN
            && !first.compare(second,Qt::CaseInsensitive)) return true;
#else
            && first==second) return true;
#endif
    if (!a.isFile() || !b.isFile() || a.size()!=b.size()) return false;
    QFile left(a.filePath()),right(b.filePath());
    if (!left.open(QIODevice::ReadOnly) || !right.open(QIODevice::ReadOnly)) return false;
    constexpr qint64 chunk=64*1024;
    while (!left.atEnd()) if (left.read(chunk)!=right.read(chunk)) return false;
    return right.atEnd();
}
// Small strict MSTS-style block reader. No dependence on permissive binary parsers.
struct Tokens {
    QStringList values;
    int at=0;
    bool ok=true;
    QString take() { if (at>=values.size()) { ok=false; return {}; } return values[at++]; }
    bool expect(const QString &value) { if (take().compare(value,Qt::CaseInsensitive)) ok=false; return ok; }
    quint64 number() { bool valid=false; auto value=take().toULongLong(&valid); ok &= valid; return value; }
    double real() { bool valid=false; auto value=take().toDouble(&valid); ok &= valid && std::isfinite(value); return value; }
};
Tokens tokenize(const QString &text) {
    Tokens out;
    for (int i=0;i<text.size();) {
        if (text[i].isSpace() || text[i]==QChar(0xfeff)) { ++i; continue; }
        if (text[i]=='(' || text[i]==')') { out.values.push_back(text.mid(i++,1)); continue; }
        if (text[i]=='"') {
            QString value; bool closed=false; ++i;
            while (i<text.size()) {
                QChar c=text[i++];
                if (c=='"') { closed=true; break; }
                if (c=='\\' && i<text.size() && (text[i]=='\\' || text[i]=='"')) c=text[i++];
                value+=c;
            }
            out.ok &= closed; out.values.push_back(value);
        } else {
            const int start=i;
            while (i<text.size() && !text[i].isSpace() && text[i]!='(' && text[i]!=')') ++i;
            out.values.push_back(text.mid(start,i-start));
        }
    }
    return out;
}
// A field's values up to its closing bracket, which is taken; nested
// blocks' words flattened (nested true). False at the end of the text.
bool fieldValues(Tokens &t, QStringList &values, bool &nested) {
    int depth=1; nested=false;
    while (t.at<t.values.size()) {
        const QString value=t.take();
        if (value=="(") { ++depth; nested=true; continue; }
        if (value==")") { if (--depth==0) return true; continue; }
        values.push_back(value);
    }
    t.ok=false;
    return false;
}
bool coverNumber(const QStringList &values, int index, float &out) {
    if (index>=values.size()) return false;
    bool valid=false;
    const double value=values[index].toDouble(&valid);
    if (!valid || !std::isfinite(value)) return false;
    out=float(value);
    return true;
}
// The fields of a GroundCover block, up to (not taking) its closing bracket.
// False for a layer that cannot be used (why says so); the reader stays in
// step unless the text itself is broken (t.ok false). Unknown fields are
// passed over (a later TSRE's), noted in why.
bool readCoverLayer(Tokens &t, GroundCoverLayer &layer, QString &why) {
    bool usable=true;
    auto bad=[&](const QString &reason) { if (usable) why=reason; usable=false; };
    while (t.ok && t.at<t.values.size() && t.values[t.at]!=")") {
        const QString field=t.take().toLower();
        if (!t.expect("(")) return false;
        QStringList v; bool nested=false;
        if (!fieldValues(t,v,nested)) return false;
        if (nested) { bad(field+": nested blocks"); continue; }
        auto pair=[&](float &a, float &b) {
            if (!coverNumber(v,0,a) || !coverNumber(v,1,b) || v.size()!=2) bad(field+": two numbers expected");
        };
        auto one=[&](float &a) {
            if (!coverNumber(v,0,a) || v.size()!=1) bad(field+": a number expected");
        };
        if (field=="shapes") {
            for (int i=0;i<v.size();) {
                GroundCoverLayer::Shape shape; shape.file=v[i++];
                float weight=0.0f;
                if (i<v.size() && coverNumber(v,i,weight)) { shape.weight=weight; ++i; }
                const QString lower=shape.file.toLower();
                if (!TerrainMaterialLibrary::validTextureName(shape.file)
                        || !(lower.endsWith(".gltf") || lower.endsWith(".glb"))
                        || !(shape.weight>0.0f)) { bad("Shapes: "+shape.file+" is not a glTF with a weight above 0"); continue; }
                layer.shapes.push_back(shape);
            }
        }
        else if (field=="density") one(layer.density);
        else if (field=="patches") pair(layer.patchSize,layer.patchAmount);
        else if (field=="scale") pair(layer.scaleMin,layer.scaleMax);
        else if (field=="align") one(layer.align);
        else if (field=="tilt") one(layer.tilt);
        else if (field=="sink") one(layer.sink);
        else if (field=="slope") pair(layer.slopeMin,layer.slopeMax);
        else if (field=="distance") pair(layer.fullDistance,layer.endDistance);
        else if (field=="groundtint") one(layer.groundTint);
        else if (field=="clearance") one(layer.clearance);
        else if (field=="shadows") {
            const QString value=v.value(0).toLower();
            if (v.size()!=1 || (value!="cast" && value!="none")) bad("Shadows: Cast or None expected");
            layer.castShadows=value=="cast";
        }
        else if (field=="seed") {
            float seed=0.0f; one(seed);
            layer.seed=quint32(std::clamp(seed,0.0f,4294967295.0f));
        }
        else if (why.isEmpty()) why=field+": unknown, passed over";
    }
    if (layer.shapes.isEmpty()) bad("no Shapes");
    if (!(layer.density>0.0f && layer.density<=64.0f)) bad("Density: above 0, at most 64 a square metre");
    if (!(layer.scaleMin>0.0f && layer.scaleMin<=layer.scaleMax)) bad("Scale: 0 < min <= max");
    if (!(layer.fullDistance>=0.0f && layer.fullDistance<=layer.endDistance && layer.endDistance>0.0f
          && layer.endDistance<=2048.0f)) bad("Distance: 0 <= full <= end <= 2048 m");
    if (!(layer.patchSize>=0.0f && layer.patchAmount>=0.0f && layer.patchAmount<=1.0f)) bad("Patches: size >= 0, amount 0 to 1");
    if (!(layer.slopeMin>=0.0f && layer.slopeMin<=layer.slopeMax)) bad("Slope: 0 <= min <= max");
    if (!(layer.align>=0.0f && layer.align<=1.0f && layer.sink>=0.0f && layer.sink<=1.0f
          && layer.tilt>=0.0f && layer.tilt<=90.0f)) bad("Align and Sink 0 to 1, Tilt 0 to 90");
    if (!(layer.groundTint>=0.0f && layer.groundTint<=1.0f && layer.clearance>=0.0f)) bad("GroundTint 0 to 1, Clearance >= 0");
    return usable;
}
QString writeNumber(float value) { return QString::number(value,'g',6); }
void writeCoverLayer(QTextStream &out, const GroundCoverLayer &layer) {
    out << "        GroundCover (\n            Shapes (";
    for (const auto &shape : layer.shapes) out << " " << quote(shape.file) << " " << writeNumber(shape.weight);
    out << " )\n            Density ( " << writeNumber(layer.density)
        << " )\n            Patches ( " << writeNumber(layer.patchSize) << " " << writeNumber(layer.patchAmount)
        << " )\n            Scale ( " << writeNumber(layer.scaleMin) << " " << writeNumber(layer.scaleMax)
        << " )\n            Align ( " << writeNumber(layer.align)
        << " )\n            Tilt ( " << writeNumber(layer.tilt)
        << " )\n            Sink ( " << writeNumber(layer.sink)
        << " )\n            Slope ( " << writeNumber(layer.slopeMin) << " " << writeNumber(layer.slopeMax)
        << " )\n            Distance ( " << writeNumber(layer.fullDistance) << " " << writeNumber(layer.endDistance)
        << " )\n            GroundTint ( " << writeNumber(layer.groundTint)
        << " )\n            Clearance ( " << writeNumber(layer.clearance)
        << " )\n            Shadows ( " << (layer.castShadows ? "Cast" : "None")
        << " )\n            Seed ( " << layer.seed << " )\n        )\n";
}
}
TerrainMaterialLibrary::TerrainMaterialLibrary(QString routeDirectory) : directory(QDir::cleanPath(routeDirectory)) { reload(); }
std::shared_ptr<TerrainMaterialLibrary> TerrainMaterialLibrary::current() {
    static std::shared_ptr<TerrainMaterialLibrary> library;
    const QString directory=QDir::cleanPath(Game::root+"/ROUTES/"+Game::route);
    if (!library || library->directory!=directory) library=std::make_shared<TerrainMaterialLibrary>(directory);
    return library;
}
QString TerrainMaterialLibrary::path() const { return QDir(directory).filePath(FileName); }
QString TerrainMaterialLibrary::textureDirectory() const { return QDir(directory).filePath("TERRTEX"); }
bool TerrainMaterialLibrary::validTextureName(const QString &name) {
    if (name.isEmpty() || QDir::isAbsolutePath(name) || name.contains(':') || name.contains('\\')
            || QDir::cleanPath(name)!=name || name.split('/').contains("..")) return false;
    for (const auto &part : name.split('/')) if (part.isEmpty() || part.trimmed()!=part || part.endsWith('.')) return false;
    return true;
}
const TerrainMaterialDefinition *TerrainMaterialLibrary::find(quint32 uid) const {
    if (!loadError.isEmpty()) return nullptr;
    auto found=definitions.constFind(uid);
    return found==definitions.constEnd()?nullptr:&found.value();
}
void TerrainMaterialLibrary::poll() {
    const auto now=QDateTime::currentMSecsSinceEpoch();
    if (now<nextPoll) return;
    nextPoll=now+1000;
    // A server client's library is its server's, as sent: no file to watch.
    if (RouteFiles::served(path())) return;
    QFileInfo info(path());
    if ((info.exists()?info.lastModified().toMSecsSinceEpoch():-1)!=stamp
            || (info.exists()?info.size():-1)!=fileSize) reload();
}
bool TerrainMaterialLibrary::reload() {
    // Through the route's files: a server client's are its server's.
    const bool fromServer=RouteFiles::served(path());
    QFileInfo info(path());
    const bool present=fromServer?RouteFiles::exists(path()):info.exists();
    stamp=present && !fromServer?info.lastModified().toMSecsSinceEpoch():-1;
    fileSize=present?RouteFiles::size(path()):-1;
    loadError.clear(); ++generation;
    if (!present) {
        if (nextUid>1) { loaded=false; loadError="Previously loaded material library is missing; restore it before adding materials"; return false; }
        definitions.clear(); loaded=true; return true;
    }
    auto fail=[&](const QString &why) { loadError=path()+": "+why; loaded=false; return false; };
    QByteArray bytes;
    if (fileSize>16*1024*1024 || !RouteFiles::read(path(),bytes)) return fail("Cannot read material library");
    if (bytes.size()<2 || bytes.size()%2 || (!bytes.startsWith("\xff\xfe") && !bytes.startsWith("\xfe\xff")))
        return fail("Expected UTF-16 text with BOM");
    QStringDecoder decode(QStringDecoder::Utf16);
    QString text=decode(bytes);
    if (decode.hasError()) return fail("Invalid UTF-16 text");
    if (text.startsWith("SIMISA")) text=text.mid(text.indexOf('\n')+1);
    Tokens t=tokenize(text);
    t.expect("TSRE_Terrain_Materials"); t.expect("(");
    QMap<quint32,TerrainMaterialDefinition> parsed;
    QStringList warnings;
    quint64 next=0; bool versionSeen=false, nextSeen=false;
    while (t.ok && t.at<t.values.size() && t.values[t.at]!=")") {
        const QString block=t.take().toLower(); t.expect("(");
        if (block=="version") { if (versionSeen || t.number()!=1) t.ok=false; versionSeen=true; }
        else if (block=="nextuid") { if (nextSeen) t.ok=false; next=t.number(); nextSeen=true; }
        else if (block=="material") {
            TerrainMaterialDefinition definition; QSet<QString> fields;
            while (t.ok && t.at<t.values.size() && t.values[t.at]!=")") {
                const QString field=t.take().toLower(); t.expect("(");
                if (fields.contains(field) && field!="groundcover") t.ok=false;
                fields.insert(field);
                if (field=="groundcover") {
                    // Never the file for it: a layer that cannot be used is
                    // left out, the material keeps its texture.
                    GroundCoverLayer layer; QString why;
                    const bool usable=readCoverLayer(t,layer,why);
                    if (usable) definition.cover.push_back(layer);
                    if (!why.isEmpty())
                        warnings.push_back(QString("Material %1, GroundCover %2: %3")
                                           .arg(definition.uid ? QString::number(definition.uid) : definition.displayName)
                                           .arg(usable ? "used" : "left out").arg(why));
                }
                else if (field=="uid") { auto uid=t.number(); if (!uid || uid>UINT32_MAX) t.ok=false; definition.uid=quint32(uid); }
                else if (field=="name") definition.displayName=t.take();
                else if (field=="texture") definition.texture=t.take();
                else if (field=="detailtexture") definition.detailTexture=t.take();
                else if (field=="detailscale") definition.detailScale=float(t.real());
                else t.ok=false;
                t.expect(")");
            }
            if (!definition.uid || definition.displayName.isEmpty() || !validTextureName(definition.texture)
                    || !validTextureName(definition.detailTexture) || !std::isfinite(definition.detailScale)
                    || definition.detailScale<=0
                    || parsed.contains(definition.uid)) t.ok=false;
            parsed.insert(definition.uid,definition);
        } else t.ok=false;
        t.expect(")");
    }
    t.expect(")");
    if (!t.ok || t.at!=t.values.size() || !versionSeen || !nextSeen || !next || next>quint64(UINT32_MAX)+1
            || (!parsed.isEmpty() && next<=parsed.lastKey())) return fail("Invalid blocks, duplicate UiD or invalid NextUiD");
    definitions=std::move(parsed); nextUid=next; loaded=true;
    loadWarnings=warnings;
    for (const QString &warning : loadWarnings) qWarning().noquote() << path() << warning;
    return true;
}
bool TerrainMaterialLibrary::setCover(quint32 uid, const QVector<GroundCoverLayer> &cover, QString &error) {
    error.clear();
    if (!loaded || !loadError.isEmpty()) { error=loadError; return false; }
    auto material=definitions.find(uid);
    if (material==definitions.end()) { error="Material UiD no longer exists"; return false; }
    const auto previous=material->cover;
    material->cover=cover;
    if (save(error)) return true;
    material->cover=previous;
    return false;
}
bool TerrainMaterialLibrary::save(QString &error) {
    if (!Game::writeEnabled || Game::serverClient) { error="Route is not writable"; return false; }
    if (!loaded || !loadError.isEmpty()) { error=loadError; return false; }
    QFileInfo current(path());
    if ((current.exists()?current.lastModified().toMSecsSinceEpoch():-1)!=stamp
            || (current.exists()?current.size():-1)!=fileSize) { error="Material library changed on disk; reopen Choose before editing"; return false; }
    QSaveFile file(path());
    if (!file.open(QIODevice::WriteOnly)) { error=file.errorString(); return false; }
    QTextStream out(&file); out.setEncoding(QStringConverter::Utf16LE); out.setGenerateByteOrderMark(true);
    out << "SIMISA@@@@@@@@@@JINX0t1t______\n\nTSRE_Terrain_Materials (\n    Version ( 1 )\n    NextUiD ( " << nextUid << " )\n";
    for (const auto &m : definitions) {
        out << "    Material (\n        UiD ( " << m.uid << " )\n        Name ( " << quote(m.displayName)
            << " )\n        Texture ( " << quote(m.texture)
            << " )\n        DetailTexture ( " << quote(m.detailTexture)
            << " )\n        DetailScale ( " << QString::number(m.detailScale,'g',9) << " )\n";
        for (const auto &layer : m.cover) writeCoverLayer(out,layer);
        out << "    )\n";
    }
    out << ")\n"; out.flush();
    if (out.status()!=QTextStream::Ok || !file.commit()) { error=file.errorString(); return false; }
    stamp=QFileInfo(path()).lastModified().toMSecsSinceEpoch(); fileSize=QFileInfo(path()).size(); ++generation;
    return true;
}
bool TerrainMaterialLibrary::rename(quint32 uid, const QString &name, QString &error) {
    error.clear();
    if (!Game::writeEnabled || Game::serverClient) { error="Route is not writable"; return false; }
    if (!loaded || !loadError.isEmpty()) { error=loadError; return false; }
    auto material=definitions.find(uid);
    if (material==definitions.end()) { error="Material UiD no longer exists"; return false; }
    const QString trimmed=name.trimmed();
    if (trimmed.isEmpty()) { error="Material name cannot be empty"; return false; }
    if (material->displayName==trimmed) return true;
    const QString previous=material->displayName;
    material->displayName=trimmed;
    if (save(error)) return true;
    material->displayName=previous;
    return false;
}
quint32 TerrainMaterialLibrary::addImage(const QString &source, QString &error) {
    if (!Game::writeEnabled || Game::serverClient) { error="Route is not writable"; return 0; }
    if (!loaded || !loadError.isEmpty()) { error=loadError; return 0; }
    if (nextUid>UINT32_MAX) { error="Material UiD range exhausted"; return 0; }
    QFileInfo image(source);
    if (!image.isFile() || !validTextureName(image.fileName())) { error="Invalid source image path"; return 0; }
    bool valid=false;
    if (source.endsWith(".ace",Qt::CaseInsensitive) || source.endsWith(".dds",Qt::CaseInsensitive)) {
        Texture texture(source);
        if (source.endsWith(".ace",Qt::CaseInsensitive)) {
            AceLoadOptions options; options.cpuPixels=true; options.stageMipmaps=false;
            valid=AceLib::load(source,texture,options,error);
        } else { DdsLib reader; reader.texture=&texture; reader.run(); valid=texture.loaded; }
        delete[] texture.imageData; texture.imageData=nullptr;
    } else valid=!QImage(source).isNull();
    if (!valid) { error="Cannot decode material source: "+source+"\n"+error; return 0; }
    if (!QDir().mkpath(textureDirectory())) { error="Cannot create route TERRTEX directory"; return 0; }
    QString relative,target;
    bool copied=false;
    for (int suffix=0;;++suffix) {
        relative=suffix ? image.completeBaseName()+"_"+QString::number(suffix)+"."+image.suffix()
                        : image.fileName();
        target=QDir(textureDirectory()).filePath(relative);
        const QFileInfo candidate(target);
        // Selecting an existing route texture, selecting it through an
        // equivalent path, or importing the same bytes again must reuse the
        // existing file. Only genuinely different content needs a suffix.
        if (candidate.exists()) {
            if (sameFileContents(image,candidate)) break;
            continue;
        }
        // Nor beside the other of an .ace and a .dds of its name: the .dds
        // is loaded for both (ContentPath::textureSource), so a new .ace
        // would not show and a new .dds would change the .ace's materials.
        const QString other=image.suffix().compare("ace",Qt::CaseInsensitive)==0 ? "dds"
                : image.suffix().compare("dds",Qt::CaseInsensitive)==0 ? "ace" : QString();
        if (!other.isEmpty() && QFileInfo(ContentPath::withExtension(target,other)).exists()) continue;
        if (!QFile::copy(source,target)) { error="Cannot copy source image into route TERRTEX"; return 0; }
        copied=true; break;
    }
    TerrainMaterialDefinition definition;
    definition.uid=quint32(nextUid);
    definition.displayName=image.completeBaseName();
    definition.texture=relative;
    definitions.insert(definition.uid,definition); ++nextUid;
    if (!save(error)) {
        definitions.remove(definition.uid); --nextUid;
        if (copied && !QFile::remove(target)) error+="\nUnused copied source remains: "+target;
        return 0;
    }
    return definition.uid;
}
