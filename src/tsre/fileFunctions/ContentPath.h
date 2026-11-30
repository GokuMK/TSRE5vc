#pragma once

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QString>

// Preserve I/O spelling; runtime cache identity is case-insensitive.
// Compute key() once per request/asset and compare stored keys in lookup loops.
namespace ContentPath {
inline bool synthetic(const QString &path) {
    return path.startsWith("gltfimg:") || path.startsWith("terrain-proc:")
            || path.startsWith("base-level-bake:terrain-proc:")
            || path.endsWith(":painttex") || path.endsWith(":maptex");
}
inline QString normalize(QString path) {
    if(synthetic(path))return path;
    path.replace('\\','/');
    // Retain UNC's leading // and authored .. components for ordinary OS lookup.
    QString result;
    for(const auto c:path) {
        if(c=='/' && result.endsWith('/') && result!="/")continue;
        result+=c;
    }
    return result;
}
inline QString join(const QString &base,const QString &name) {
    return normalize(base+"/"+name);
}
inline QString parentDirectory(const QString &directory) {
    return QDir::cleanPath(QDir(normalize(directory)).absoluteFilePath(".."));
}
inline QString key(const QString &path) {
    if(synthetic(path))return path;
    return QDir::cleanPath(QDir::current().absoluteFilePath(normalize(path))).toLower();
}
inline bool readable(const QString &path) {
    const QFileInfo file(normalize(path));return file.isFile() && file.isReadable();
}
inline QString withExtension(const QString &path,const QString &extension) {
    QString result=normalize(path);
    const int dot=result.lastIndexOf('.');
    if(dot>result.lastIndexOf('/'))result.truncate(dot);
    return result+"."+extension;
}
// The file a texture name loads, as Open Rails picks it (SharedTextureManager):
// for an .ace or a .dds name its .dds when there is one, else its .ace, else
// the name as given. An .ace name's .dds is looked for in lowercase; a .dds
// name as spelt, its .ace only when it is not there. TSRE's own step after
// them (docs/tasks/textures/06-ktx2.md): the name's .ktx2 when none of the
// files it could load is there, so an existing .ace or .dds always wins.
inline QString textureSource(const QString &path) {
    const QString source=normalize(path);
    if(source.endsWith(".ace",Qt::CaseInsensitive)) {
        const QString dds=withExtension(source,"dds");
        if(QFileInfo(dds).isFile())return dds;
        if(QFileInfo(source).isFile())return source;
        const QString ktx2=withExtension(source,"ktx2");
        return QFileInfo(ktx2).isFile() ? ktx2 : source;
    }
    if(source.endsWith(".dds",Qt::CaseInsensitive) && !QFileInfo(source).isFile()) {
        const QString ace=withExtension(source,"ace");
        if(QFileInfo(ace).isFile())return ace;
        const QString ktx2=withExtension(source,"ktx2");
        if(QFileInfo(ktx2).isFile())return ktx2;
    }
    return source;
}
// The name MSTS files give a texture (a .t's materials, a shape's images):
// an .ace for a .dds (MSTS reads no .dds; Open Rails finds the .dds by the
// .ace name), the name as given otherwise.
inline QString authoredTextureName(const QString &name) {
    return name.endsWith(".dds",Qt::CaseInsensitive) ? name.left(name.size()-4)+".ace" : name;
}
inline bool requiredDirectory(const QString &path) {
    if(QDir(normalize(path)).exists())return true;
    qWarning()<<"Missing required content directory"<<path
              <<"Check content naming with the content-case planner.";
    const QFileInfo wanted(normalize(path));
    for(const auto &entry:wanted.dir().entryList(QDir::Dirs|QDir::NoDotAndDotDot))
        if(entry.compare(wanted.fileName(),Qt::CaseInsensitive)==0)
            qWarning()<<"Directory has a different spelling:"<<wanted.dir().filePath(entry);
    return false;
}
// A path's absolute, clean spelling with its symbolic links followed (a
// missing file's by its folder's links); empty for an empty path.
inline QString linksFollowed(const QString &path) {
    if(path.isEmpty())return QString();
    const QFileInfo info(path);
    const QString real=info.canonicalFilePath();
    if(!real.isEmpty())return real;
    const QString folder=QFileInfo(info.absolutePath()).canonicalFilePath();
    return folder.isEmpty()?QDir::cleanPath(info.absoluteFilePath()):folder+"/"+info.fileName();
}
// Whether `path` is `folder` or lies in it: as written (absolute, clean) or
// with links followed on both (a linked assets folder); case as the file
// system has it (Windows: any case). Documents' file access (Ui::Runtime),
// shared display documents, TSRE's UI folder.
inline bool within(const QString &path,const QString &folder) {
#ifdef Q_OS_WIN
    constexpr Qt::CaseSensitivity sensitivity=Qt::CaseInsensitive;
#else
    constexpr Qt::CaseSensitivity sensitivity=Qt::CaseSensitive;
#endif
    const auto in=[sensitivity](const QString &file,const QString &root) {
        return !file.isEmpty()&&!root.isEmpty()
                &&(file.compare(root,sensitivity)==0||file.startsWith(root+"/",sensitivity));
    };
    if(path.isEmpty()||folder.isEmpty())return false;
    return in(QDir::cleanPath(QFileInfo(path).absoluteFilePath()),QDir::cleanPath(QFileInfo(folder).absoluteFilePath()))
            ||in(linksFollowed(path),linksFollowed(folder));
}
}
