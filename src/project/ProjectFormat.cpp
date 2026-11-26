#include "project/ProjectFormat.h"

#include "core/AtomicFile.h"
#include "core/JsonUtil.h"
#include "model/BuiltinCueTypes.h"
#include "model/ModelMutator.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace cueba {

namespace {

const QString kId = QStringLiteral("id");
const QString kType = QStringLiteral("type");
const QString kChildren = QStringLiteral("children");
const QString kParams = QStringLiteral("params");

Error parseError(const QString& message) { return Error{ErrorCode::ParseError, message}; }

QString formatName() { return QString::fromUtf16(kProjectFormatName); }

// ---------- Écriture ----------

QJsonArray idsToJson(const std::vector<CueId>& ids)
{
    QJsonArray a;
    for (const CueId& id : ids)
        a.append(id.toString());
    return a;
}

QJsonObject mediaToJson(const MediaRef& media, const QString& projectDir, const MediaRemap* remap)
{
    QJsonObject o;
    QString absolute = QDir::cleanPath(QDir::fromNativeSeparators(media.path));
    if (remap)
        if (const auto it = remap->find(absolute); it != remap->end())
            absolute = QDir::cleanPath(it->second);
    QString relative;
    if (!projectDir.isEmpty()) {
        relative = QDir(projectDir).relativeFilePath(absolute);
        if (relative.startsWith(QStringLiteral("../")) || relative == u".." || QDir::isAbsolutePath(relative))
            relative.clear();
    }
    if (relative.isEmpty()) {
        o.insert(QStringLiteral("path"), absolute);
        o.insert(QStringLiteral("absolute"), true);
    } else {
        o.insert(QStringLiteral("path"), relative);
    }
    if (media.size)
        o.insert(QStringLiteral("size"), static_cast<double>(*media.size));
    if (media.modified)
        o.insert(QStringLiteral("modified"), media.modified->toUTC().toString(Qt::ISODateWithMs));
    return o;
}

QJsonObject cueToJson(const CueTypeRegistry& types, const Cue& cue, const std::vector<CueId>& children,
                      const QString& projectDir, const MediaRemap* remap = nullptr)
{
    // Type inconnu : on repart de l'objet d'origine pour ne rien perdre, puis on réécrit les
    // champs communs (éventuellement modifiés) par-dessus.
    QJsonObject o;
    const ICueType* type = types.find(cue.type());
    if (!type) {
        if (const auto* unknown = cue.paramsAs<UnknownParams>())
            o = unknown->raw;
    }
    o.insert(kId, cue.id().toString());
    o.insert(kType, cue.type());
    o.insert(QStringLiteral("number"), cue.number.text());
    o.insert(QStringLiteral("name"), cue.name);
    o.insert(QStringLiteral("color"), toString(cue.color));
    o.insert(QStringLiteral("description"), cue.description);
    o.insert(QStringLiteral("notes"), cue.notes);
    o.insert(QStringLiteral("enabled"), cue.enabled);
    o.insert(QStringLiteral("preWait"), static_cast<double>(cue.preWait.count()));
    o.insert(QStringLiteral("postWait"), static_cast<double>(cue.postWait.count()));
    o.insert(QStringLiteral("continueMode"), toString(cue.continueMode));
    o.insert(QStringLiteral("targets"), idsToJson(cue.targets));
    const bool keepChildrenKey = !type && o.contains(kChildren); // type inconnu : forme d'origine
    if (!children.empty() || (type && type->isContainer()) || keepChildrenKey)
        o.insert(kChildren, idsToJson(children));
    else
        o.remove(kChildren);
    if (cue.media)
        o.insert(QStringLiteral("media"), mediaToJson(*cue.media, projectDir, remap));
    else
        o.remove(QStringLiteral("media"));
    if (type)
        o.insert(kParams, type->writeParams(cue.params()));
    return o;
}

QJsonArray audioOutputsToJson(const std::vector<AudioOutputDef>& outputs)
{
    QJsonArray a;
    for (const AudioOutputDef& o : outputs)
        a.append(QJsonObject{{kId, o.id.toString()}, {QStringLiteral("name"), o.name}, {QStringLiteral("channels"), o.channels}});
    return a;
}

// ---------- Lecture ----------

// Sorties audio logiques (format 3). Contrôles de forme ici ; unicité et limites : ModelMutator.
Result<std::vector<AudioOutputDef>> audioOutputsFromJson(const QJsonValue& v)
{
    std::vector<AudioOutputDef> outputs;
    if (v.isUndefined())
        return outputs;
    if (!v.isArray())
        return parseError(QStringLiteral("« audioOutputs » doit être une liste."));
    for (const QJsonValue& item : v.toArray()) {
        const QJsonObject o = item.toObject();
        const AudioOutputDefId id = AudioOutputDefId::fromString(o.value(kId).toString());
        const auto channels = jsonInteger(o.value(u"channels"));
        if (!item.isObject() || id.isNull() || !o.value(u"name").isString() || !channels)
            return parseError(QStringLiteral("Sortie audio invalide (« id », « name » et « channels » sont obligatoires)."));
        outputs.push_back({id, o.value(u"name").toString(), static_cast<int>(std::clamp<qint64>(*channels, -1, 1000))});
    }
    return outputs;
}

// Formats 1 et 2 : une cue Audio nommait sa sortie (« output » : « Principale »). Chaque nom
// devient une sortie logique de 2 canaux (le patch de ces versions en donnait 2), et les cues
// visent désormais son identifiant. withDefault : la sortie « Principale » existe toujours,
// en premier, comme dans un projet neuf.
std::vector<AudioOutputDef> migrateOutputNames(QJsonArray& cues, bool withDefault)
{
    std::vector<AudioOutputDef> outputs;
    const auto idFor = [&](const QString& rawName) {
        const QString name = rawName.trimmed().isEmpty() ? kDefaultAudioOutputName : rawName.trimmed();
        for (const AudioOutputDef& o : outputs)
            if (o.name.compare(name, Qt::CaseInsensitive) == 0)
                return o.id;
        outputs.push_back({AudioOutputDefId::generate(), name, 2});
        return outputs.back().id;
    };
    if (withDefault)
        idFor(kDefaultAudioOutputName);
    for (QJsonValueRef ref : cues) {
        QJsonObject cue = ref.toObject();
        if (cue.value(kType).toString() != cuetype::Audio)
            continue;
        QJsonObject params = cue.value(kParams).toObject();
        params.insert(QStringLiteral("output"), idFor(params.value(u"output").toString(kDefaultAudioOutputName)).toString());
        cue.insert(kParams, params);
        ref = cue;
    }
    return outputs;
}

Result<std::vector<CueId>> idsFromJson(const QJsonValue& v, const QString& what)
{
    if (v.isUndefined())
        return std::vector<CueId>{};
    if (!v.isArray())
        return parseError(QStringLiteral("« %1 » doit être une liste d'identifiants.").arg(what));
    std::vector<CueId> ids;
    for (const QJsonValue& item : v.toArray()) {
        const CueId id = CueId::fromString(item.toString());
        if (id.isNull())
            return parseError(QStringLiteral("Identifiant invalide dans « %1 » : « %2 ».").arg(what, item.toString()));
        ids.push_back(id);
    }
    return ids;
}

Result<Duration> durationFromJson(const QJsonObject& o, const QString& key, const QString& cueRef)
{
    if (!o.contains(key))
        return Duration(0);
    const auto v = jsonInteger(o.value(key));
    if (!v || *v < 0)
        return parseError(QStringLiteral("Cue %1 : « %2 » doit être un entier positif (microsecondes).").arg(cueRef, key));
    return Duration(*v);
}

Result<QString> stringField(const QJsonObject& o, const QString& key, const QString& cueRef)
{
    const QJsonValue v = o.value(key);
    if (v.isUndefined())
        return QString();
    if (!v.isString())
        return parseError(QStringLiteral("Cue %1 : « %2 » doit être un texte.").arg(cueRef, key));
    return v.toString();
}

Result<MediaRef> mediaFromJson(const QJsonValue& v, const QString& projectDir, const QString& cueRef)
{
    const QJsonObject o = v.toObject();
    const QString path = o.value(u"path").toString();
    if (!v.isObject() || path.isEmpty())
        return parseError(QStringLiteral("Cue %1 : référence de média invalide.").arg(cueRef));
    MediaRef media;
    const bool absolute = o.value(u"absolute").toBool(false);
    if (absolute || projectDir.isEmpty())
        media.path = QDir::cleanPath(path);
    else
        media.path = QDir::cleanPath(QDir(projectDir).absoluteFilePath(path));
    if (o.contains(u"size")) {
        const auto size = jsonInteger(o.value(u"size"));
        if (!size || *size < 0)
            return parseError(QStringLiteral("Cue %1 : taille de média invalide.").arg(cueRef));
        media.size = *size;
    }
    if (o.contains(u"modified")) {
        const QDateTime t = QDateTime::fromString(o.value(u"modified").toString(), Qt::ISODateWithMs);
        if (!t.isValid())
            return parseError(QStringLiteral("Cue %1 : date de média invalide.").arg(cueRef));
        media.modified = t.toUTC();
    }
    return media;
}

Result<Cue> cueFromJson(const QJsonObject& o, const CueTypeRegistry& types, const QString& projectDir, qint64 formatVersion)
{
    const CueId id = CueId::fromString(o.value(kId).toString());
    const QString ref = o.value(kId).toString();
    const QString typeId = o.value(kType).toString();
    if (typeId.isEmpty())
        return parseError(QStringLiteral("Cue %1 : type absent.").arg(ref));

    std::unique_ptr<CueParams> params;
    if (const ICueType* type = types.find(typeId)) {
        const QJsonValue p = o.value(kParams);
        if (!p.isUndefined() && !p.isObject())
            return parseError(QStringLiteral("Cue %1 : « params » doit être un objet.").arg(ref));
        auto r = type->readParams(p.toObject());
        if (!r)
            return parseError(QStringLiteral("Cue %1 : %2").arg(ref, r.error().message));
        params = std::move(r).value();
    } else {
        auto unknown = std::make_unique<UnknownParams>();
        unknown->raw = o;
        params = std::move(unknown);
    }
    Cue cue(id, typeId, std::move(params));

    auto number = CueNumber::parse(o.value(u"number").toString());
    if (!number)
        return parseError(QStringLiteral("Cue %1 : %2").arg(ref, number.error().message));
    cue.number = number.value();

    for (auto [key, field] : {std::pair{QStringLiteral("name"), &cue.name},
                              std::pair{QStringLiteral("description"), &cue.description},
                              std::pair{QStringLiteral("notes"), &cue.notes}}) {
        auto s = stringField(o, key, ref);
        if (!s)
            return s.error();
        *field = s.value();
    }

    const auto color = cueColorFromString(o.value(u"color").toString(QStringLiteral("none")));
    if (!color)
        return parseError(QStringLiteral("Cue %1 : couleur inconnue.").arg(ref));
    cue.color = *color;

    const QJsonValue enabled = o.value(u"enabled");
    if (!enabled.isUndefined() && !enabled.isBool())
        return parseError(QStringLiteral("Cue %1 : « enabled » doit être vrai ou faux.").arg(ref));
    cue.enabled = enabled.toBool(true);

    auto pre = durationFromJson(o, QStringLiteral("preWait"), ref);
    if (!pre)
        return pre.error();
    cue.preWait = pre.value();
    auto post = durationFromJson(o, QStringLiteral("postWait"), ref);
    if (!post)
        return post.error();
    cue.postWait = post.value();

    const auto cont = continueModeFromString(o.value(u"continueMode").toString(QStringLiteral("none")));
    if (!cont)
        return parseError(QStringLiteral("Cue %1 : mode d'enchaînement inconnu.").arg(ref));
    cue.continueMode = *cont;

    auto targets = idsFromJson(o.value(u"targets"), QStringLiteral("targets"));
    if (!targets)
        return targets.error();
    cue.targets = std::move(targets).value();

    if (o.contains(u"media")) {
        auto media = mediaFromJson(o.value(u"media"), projectDir, ref);
        if (!media)
            return media.error();
        cue.media = media.value();
    }
    // Format 1 : le fichier d'une cue Audio était dans ses paramètres (« file », chemin absolu).
    // Il est repris dans la référence de média (écrite relative au projet au prochain enregistrement).
    if (formatVersion < 2 && typeId == cuetype::Audio && !cue.media) {
        const QString legacy = o.value(kParams).toObject().value(u"file").toString();
        if (!legacy.isEmpty())
            cue.media = MediaRef{QDir::cleanPath(legacy), std::nullopt, std::nullopt};
    }
    return cue;
}

} // namespace

QByteArray serializeProject(const Project& project, const QString& projectDir, const MediaRemap* mediaRemap)
{
    QJsonObject root;
    root.insert(QStringLiteral("format"), formatName());
    root.insert(QStringLiteral("formatVersion"), kProjectFormatVersion);
    root.insert(QStringLiteral("application"),
                QJsonObject{{QStringLiteral("name"), QStringLiteral("Cueba - Libre")}});
    root.insert(QStringLiteral("projectId"), project.id().toString());
    root.insert(QStringLiteral("name"), project.name());
    root.insert(QStringLiteral("audioOutputs"), audioOutputsToJson(project.audioOutputs()));

    QJsonArray lists;
    for (const CueList& list : project.cueLists())
        lists.append(QJsonObject{{kId, list.id.toString()},
                                 {QStringLiteral("name"), list.name},
                                 {kChildren, idsToJson(list.children)}});
    root.insert(QStringLiteral("cueLists"), lists);

    QJsonArray cues;
    project.forEachCue(
        [&](const Cue& cue, int) { cues.append(cueToJson(project.types(), cue, cue.children(), projectDir, mediaRemap)); });
    root.insert(QStringLiteral("cues"), cues);

    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

Result<Project> deserializeProject(const QByteArray& data, std::shared_ptr<const CueTypeRegistry> types,
                                   const QString& projectDir)
{
    QJsonParseError jsonError;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &jsonError);
    if (jsonError.error != QJsonParseError::NoError)
        return parseError(QStringLiteral("Fichier de projet illisible ou incomplet (JSON invalide à l'octet %1 : %2).")
                              .arg(jsonError.offset)
                              .arg(jsonError.errorString()));
    if (!doc.isObject())
        return parseError(QStringLiteral("Ce fichier n'est pas un projet Cueba - Libre."));
    const QJsonObject root = doc.object();
    if (root.value(u"format").toString() != formatName())
        return parseError(QStringLiteral("Ce fichier n'est pas un projet Cueba - Libre."));

    const auto version = jsonInteger(root.value(u"formatVersion"));
    if (!version || *version < 1)
        return parseError(QStringLiteral("Version de format de projet absente ou invalide."));
    if (*version > kProjectFormatVersion)
        return Error{ErrorCode::UnsupportedVersion,
                     QStringLiteral("Ce projet utilise le format %1, créé par une version plus récente de "
                                    "Cueba - Libre. Cette version ne lit que le format %2 : mettez à jour le "
                                    "logiciel pour l'ouvrir.")
                         .arg(*version)
                         .arg(kProjectFormatVersion)};

    const ProjectId projectId = ProjectId::fromString(root.value(u"projectId").toString());
    if (projectId.isNull())
        return parseError(QStringLiteral("Identifiant de projet absent ou invalide."));
    ProjectBuilder builder(projectId, root.value(u"name").toString(), types);

    if (!root.value(u"cues").isArray() || !root.value(u"cueLists").isArray())
        return parseError(QStringLiteral("Structure de projet invalide (« cues » ou « cueLists » manquant)."));

    QJsonArray cueArray = root.value(u"cues").toArray();
    std::vector<AudioOutputDef> outputs;
    if (*version < 3) {
        outputs = migrateOutputNames(cueArray, true);
    } else {
        auto read = audioOutputsFromJson(root.value(u"audioOutputs"));
        if (!read)
            return read.error();
        outputs = std::move(read).value();
    }
    for (const AudioOutputDef& o : outputs)
        if (auto r = builder.addAudioOutput(o); !r)
            return parseError(QStringLiteral("Sortie audio « %1 » : %2").arg(o.name, r.error().message));

    std::unordered_map<CueId, QJsonObject> cueJson;
    for (const QJsonValue& v : cueArray) {
        const QJsonObject o = v.toObject();
        const CueId id = CueId::fromString(o.value(kId).toString());
        if (id.isNull())
            return parseError(QStringLiteral("Cue sans identifiant valide."));
        if (!cueJson.emplace(id, o).second)
            return parseError(QStringLiteral("Identifiant de cue en double : %1.").arg(id.toString()));
    }

    std::unordered_set<CueId> placed;
    struct Pending { ContainerRef parent; std::vector<CueId> children; size_t next; };
    for (const QJsonValue& lv : root.value(u"cueLists").toArray()) {
        const QJsonObject lo = lv.toObject();
        const CueListId listId = CueListId::fromString(lo.value(kId).toString());
        if (listId.isNull())
            return parseError(QStringLiteral("Liste de cues sans identifiant valide."));
        if (auto r = builder.addCueList(listId, lo.value(u"name").toString()); !r)
            return parseError(QStringLiteral("Liste de cues en double : %1.").arg(listId.toString()));
        auto rootChildren = idsFromJson(lo.value(kChildren), QStringLiteral("children"));
        if (!rootChildren)
            return rootChildren.error();

        // Parcours itératif (pas de récursion sur une imbrication profonde).
        std::vector<Pending> stack{{ContainerRef::list(listId), std::move(rootChildren).value(), 0}};
        while (!stack.empty()) {
            Pending& top = stack.back();
            if (top.next == top.children.size()) {
                stack.pop_back();
                continue;
            }
            const CueId id = top.children[top.next++];
            const ContainerRef parent = top.parent;
            const auto it = cueJson.find(id);
            if (it == cueJson.end())
                return parseError(QStringLiteral("Le projet fait référence à une cue absente (%1).").arg(id.toString()));
            if (!placed.insert(id).second)
                return parseError(QStringLiteral("La cue %1 apparaît à deux endroits du projet.").arg(id.toString()));
            auto cue = cueFromJson(it->second, *types, projectDir, *version);
            if (!cue)
                return cue.error();
            if (auto r = builder.addCue(std::move(cue).value(), parent); !r)
                return parseError(QStringLiteral("Cue %1 : %2").arg(id.toString(), r.error().message));
            auto children = idsFromJson(it->second.value(kChildren), QStringLiteral("children"));
            if (!children)
                return children.error();
            if (!children.value().empty())
                stack.push_back({ContainerRef::group(id), std::move(children).value(), 0});
        }
    }
    if (placed.size() != cueJson.size())
        return parseError(QStringLiteral("Le projet contient %1 cue(s) qui n'appartiennent à aucune liste.")
                              .arg(cueJson.size() - placed.size()));
    return std::move(builder).build();
}

QByteArray serializeCueFragment(const CueFragment& fragment, const CueTypeRegistry& types, const QString& projectDir)
{
    QJsonArray cues;
    for (const CueFragmentNode& node : fragment.nodes)
        cues.append(cueToJson(types, node.cue, node.children, projectDir));
    const QJsonObject root{{QStringLiteral("format"), QString::fromUtf16(kFragmentFormatName)},
                           {QStringLiteral("formatVersion"), kFragmentFormatVersion},
                           {QStringLiteral("roots"), idsToJson(fragment.roots)},
                           {QStringLiteral("audioOutputs"), audioOutputsToJson(fragment.audioOutputs)},
                           {QStringLiteral("cues"), cues}};
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

Result<CueFragment> deserializeCueFragment(const QByteArray& data, const CueTypeRegistry& types,
                                           const QString& projectDir)
{
    const Error invalid = parseError(QStringLiteral("Contenu du presse-papiers illisible : ce ne sont pas des cues "
                                                    "Cueba - Libre."));
    QJsonParseError jsonError;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &jsonError);
    if (jsonError.error != QJsonParseError::NoError || !doc.isObject())
        return invalid;
    const QJsonObject root = doc.object();
    if (root.value(u"format").toString() != QString::fromUtf16(kFragmentFormatName))
        return invalid;
    const auto version = jsonInteger(root.value(u"formatVersion"));
    if (!version || *version < 1)
        return invalid;
    if (*version > kFragmentFormatVersion)
        return Error{ErrorCode::UnsupportedVersion,
                     QStringLiteral("Ces cues viennent d'une version plus récente de Cueba - Libre (format %1).")
                         .arg(*version)};
    if (!root.value(u"cues").isArray())
        return invalid;

    CueFragment fragment;
    QJsonArray cueArray = root.value(u"cues").toArray();
    if (*version < 3) {
        fragment.audioOutputs = migrateOutputNames(cueArray, false);
    } else {
        auto outputs = audioOutputsFromJson(root.value(u"audioOutputs"));
        if (!outputs)
            return invalid;
        fragment.audioOutputs = std::move(outputs).value();
    }

    std::unordered_map<CueId, QJsonObject> cueJson;
    for (const QJsonValue& v : cueArray) {
        const QJsonObject o = v.toObject();
        const CueId id = CueId::fromString(o.value(kId).toString());
        if (id.isNull() || !cueJson.emplace(id, o).second)
            return invalid;
    }
    auto roots = idsFromJson(root.value(u"roots"), QStringLiteral("roots"));
    if (!roots || roots.value().empty())
        return invalid;

    fragment.roots = roots.value();
    std::unordered_set<CueId> placed;
    for (const CueId& r : fragment.roots) {
        std::vector<CueId> stack{r}; // préordre itératif
        while (!stack.empty()) {
            const CueId id = stack.back();
            stack.pop_back();
            const auto it = cueJson.find(id);
            if (it == cueJson.end() || !placed.insert(id).second)
                return invalid;
            auto cue = cueFromJson(it->second, types, projectDir, *version);
            if (!cue)
                return cue.error();
            auto children = idsFromJson(it->second.value(kChildren), QStringLiteral("children"));
            if (!children)
                return children.error();
            for (auto c = children.value().rbegin(); c != children.value().rend(); ++c)
                stack.push_back(*c);
            fragment.nodes.push_back({std::move(cue).value(), std::move(children).value()});
        }
    }
    if (placed.size() != cueJson.size())
        return invalid;
    return fragment;
}


Result<void> saveProjectFile(const Project& project, const QString& filePath)
{
    const QString dir = QFileInfo(filePath).absolutePath();
    return writeFileAtomically(filePath, serializeProject(project, dir));
}

Result<QString> backupBeforeMigratedSave(const QString& filePath, int oldFormatVersion)
{
    if (oldFormatVersion >= kProjectFormatVersion || !QFileInfo::exists(filePath))
        return QString();
    const QString backup = QStringLiteral("%1.v%2.bak").arg(filePath).arg(oldFormatVersion);
    if (QFileInfo::exists(backup))
        return backup; // la copie de l'original existe déjà : jamais écrasée
    if (!QFile::copy(filePath, backup))
        return Error{ErrorCode::IoError,
                     QStringLiteral("Copie de sauvegarde « %1 » impossible : le projet n'a pas été enregistré.").arg(backup)};
    return backup;
}

Result<Project> loadProjectFile(const QString& filePath, std::shared_ptr<const CueTypeRegistry> types, int* formatVersion)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return Error{ErrorCode::IoError, QStringLiteral("Impossible d'ouvrir « %1 » : %2").arg(filePath, file.errorString())};
    const QByteArray data = file.readAll();
    if (file.error() != QFileDevice::NoError)
        return Error{ErrorCode::IoError, QStringLiteral("Lecture de « %1 » impossible : %2").arg(filePath, file.errorString())};
    if (formatVersion) {
        const auto v = jsonInteger(QJsonDocument::fromJson(data).object().value(u"formatVersion"));
        *formatVersion = v ? static_cast<int>(*v) : 0;
    }
    return deserializeProject(data, std::move(types), QFileInfo(filePath).absolutePath());
}

} // namespace cueba
