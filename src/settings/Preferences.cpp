#include "settings/Preferences.h"

#include "core/AtomicFile.h"
#include "core/JsonUtil.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QStandardPaths>

namespace cueba {

namespace {

const QString kFormatName = QStringLiteral("cueba-libre-preferences");
constexpr int kHashRounds = 10000;

QByteArray derive(const QString& password, const QByteArray& salt)
{
    QByteArray h = salt + password.toUtf8();
    for (int i = 0; i < kHashRounds; ++i)
        h = QCryptographicHash::hash(salt + h, QCryptographicHash::Sha256);
    return h;
}

Error invalid(const QString& what)
{
    return Error{ErrorCode::ParseError, QStringLiteral("Préférences illisibles (%1) : valeurs par défaut utilisées.").arg(what)};
}

Result<QByteArray> base64(const QJsonObject& o, const QString& key)
{
    const QJsonValue v = o.value(key);
    if (v.isUndefined())
        return QByteArray();
    if (!v.isString())
        return invalid(key);
    auto decoded = QByteArray::fromBase64Encoding(v.toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded)
        return invalid(key);
    return *decoded;
}

} // namespace

PasswordHash makePasswordHash(const QString& password)
{
    QByteArray salt(16, Qt::Uninitialized);
    QRandomGenerator::system()->fillRange(reinterpret_cast<quint32*>(salt.data()), salt.size() / 4);
    return PasswordHash{salt, derive(password, salt)};
}

bool verifyPassword(const QString& password, const PasswordHash& stored)
{
    const QByteArray h = derive(password, stored.salt);
    if (h.size() != stored.hash.size())
        return false;
    unsigned char diff = 0; // comparaison en temps constant
    for (qsizetype i = 0; i < h.size(); ++i)
        diff |= static_cast<unsigned char>(h[i] ^ stored.hash[i]);
    return diff == 0;
}

QByteArray serializePreferences(const Preferences& prefs)
{
    QJsonObject shortcuts;
    for (const auto& [id, keys] : prefs.shortcuts)
        shortcuts.insert(id, keys);
    QJsonObject root{
        {QStringLiteral("format"), kFormatName},
        {QStringLiteral("formatVersion"), kPreferencesFormatVersion},
        {QStringLiteral("shortcuts"), shortcuts},
        {QStringLiteral("window"),
         QJsonObject{{QStringLiteral("geometry"), QString::fromLatin1(prefs.windowGeometry.toBase64())},
                     {QStringLiteral("state"), QString::fromLatin1(prefs.windowState.toBase64())}}},
        {QStringLiteral("confirmDelete"), prefs.confirmDelete},
        {QStringLiteral("lockSeekBarInShowMode"), prefs.lockSeekBarInShowMode},
        {QStringLiteral("numberIncrement"), prefs.numberIncrement},
        {QStringLiteral("panicFadeMs"), prefs.panicFadeMs},
    };
    if (!prefs.lastProjectFolder.isEmpty() || !prefs.lastMediaFolder.isEmpty())
        root.insert(QStringLiteral("lastFolders"), QJsonObject{{QStringLiteral("project"), prefs.lastProjectFolder},
                                                               {QStringLiteral("media"), prefs.lastMediaFolder}});
    if (!prefs.recentProjects.isEmpty())
        root.insert(QStringLiteral("recentProjects"), QJsonArray::fromStringList(prefs.recentProjects));
    if (!prefs.latencyCorrectionsUs.empty()) {
        QJsonObject corrections;
        for (const auto& [device, us] : prefs.latencyCorrectionsUs)
            corrections.insert(device, static_cast<qint64>(us));
        root.insert(QStringLiteral("latencyCorrections"), corrections);
    }
    if (!prefs.legacyAudioOutputs.empty()) {
        QJsonObject outputs;
        for (const auto& [output, device] : prefs.legacyAudioOutputs)
            outputs.insert(output, device);
        root.insert(QStringLiteral("audioOutputs"), outputs);
    }
    if (!prefs.audioPatch.empty()) {
        QJsonObject projects;
        for (const auto& [projectId, patch] : prefs.audioPatch) {
            QJsonObject outputs;
            for (const auto& [outputId, point] : patch.outputs) {
                QJsonObject o{{QStringLiteral("device"), point.device},
                              {QStringLiteral("firstChannel"), point.firstChannel},
                              {QStringLiteral("outputName"), point.outputName}};
                if (!point.deviceName.isEmpty()) // facultatif : absent des fichiers écrits avant K31
                    o.insert(QStringLiteral("deviceName"), point.deviceName);
                if (!point.card.isEmpty()) // facultatif (étape 8)
                    o.insert(QStringLiteral("card"), point.card);
                outputs.insert(outputId, o);
            }
            projects.insert(projectId, QJsonObject{{QStringLiteral("projectName"), patch.projectName},
                                                   {QStringLiteral("outputs"), outputs}});
        }
        root.insert(QStringLiteral("audioPatch"), projects);
    }
    if (prefs.showModePassword)
        root.insert(QStringLiteral("showModePassword"),
                    QJsonObject{{QStringLiteral("salt"), QString::fromLatin1(prefs.showModePassword->salt.toBase64())},
                                {QStringLiteral("hash"), QString::fromLatin1(prefs.showModePassword->hash.toBase64())}});
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

Result<Preferences> parsePreferences(const QByteArray& data)
{
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return invalid(QStringLiteral("JSON invalide"));
    const QJsonObject root = doc.object();
    if (root.value(u"format").toString() != kFormatName)
        return invalid(QStringLiteral("format inconnu"));
    const auto version = jsonInteger(root.value(u"formatVersion"));
    if (!version || *version < 1)
        return invalid(QStringLiteral("version absente"));
    if (*version > kPreferencesFormatVersion)
        return Error{ErrorCode::UnsupportedVersion,
                     QStringLiteral("Les préférences viennent d'une version plus récente de Cueba - Libre (format %1) : "
                                    "valeurs par défaut utilisées, le fichier n'est pas modifié.")
                         .arg(*version)};

    Preferences prefs;
    const QJsonValue shortcuts = root.value(u"shortcuts");
    if (!shortcuts.isUndefined()) {
        if (!shortcuts.isObject())
            return invalid(QStringLiteral("shortcuts"));
        const QJsonObject o = shortcuts.toObject();
        for (auto it = o.begin(); it != o.end(); ++it) {
            if (!it.value().isString())
                return invalid(QStringLiteral("raccourci « %1 »").arg(it.key()));
            prefs.shortcuts.emplace(it.key(), it.value().toString());
        }
    }
    const QJsonValue window = root.value(u"window");
    if (!window.isUndefined()) {
        if (!window.isObject())
            return invalid(QStringLiteral("window"));
        auto geometry = base64(window.toObject(), QStringLiteral("geometry"));
        auto state = base64(window.toObject(), QStringLiteral("state"));
        if (!geometry || !state)
            return invalid(QStringLiteral("window"));
        prefs.windowGeometry = geometry.value();
        prefs.windowState = state.value();
    }
    const QJsonValue legacyOutputs = root.value(u"audioOutputs");
    if (!legacyOutputs.isUndefined()) {
        if (!legacyOutputs.isObject())
            return invalid(QStringLiteral("audioOutputs"));
        const QJsonObject o = legacyOutputs.toObject();
        for (auto it = o.begin(); it != o.end(); ++it) {
            if (!it.value().isString())
                return invalid(QStringLiteral("sortie audio « %1 »").arg(it.key()));
            prefs.legacyAudioOutputs.emplace(it.key(), it.value().toString());
        }
    }
    const QJsonValue patch = root.value(u"audioPatch");
    if (!patch.isUndefined()) {
        if (!patch.isObject())
            return invalid(QStringLiteral("audioPatch"));
        const QJsonObject projects = patch.toObject();
        for (auto p = projects.begin(); p != projects.end(); ++p) {
            const QJsonObject po = p.value().toObject();
            if (!p.value().isObject() || !po.value(u"outputs").isObject())
                return invalid(QStringLiteral("patch audio du projet « %1 »").arg(p.key()));
            ProjectAudioPatch project;
            project.projectName = po.value(u"projectName").toString();
            const QJsonObject outputs = po.value(u"outputs").toObject();
            for (auto o = outputs.begin(); o != outputs.end(); ++o) {
                const QJsonObject oo = o.value().toObject();
                const auto first = jsonInteger(oo.value(u"firstChannel"));
                if (!o.value().isObject() || !oo.value(u"device").isString() || oo.value(u"device").toString().isEmpty() ||
                    !first || *first < 1 || *first > 1024)
                    return invalid(QStringLiteral("patch audio de la sortie « %1 »").arg(o.key()));
                project.outputs.emplace(o.key(), AudioPatchPoint{oo.value(u"device").toString(), static_cast<int>(*first),
                                                                 oo.value(u"outputName").toString(),
                                                                 oo.value(u"deviceName").toString(),
                                                                 oo.value(u"card").toString()});
            }
            prefs.audioPatch.emplace(p.key(), std::move(project));
        }
    }
    const QJsonValue confirm = root.value(u"confirmDelete");
    if (!confirm.isUndefined()) {
        if (!confirm.isBool())
            return invalid(QStringLiteral("confirmDelete"));
        prefs.confirmDelete = confirm.toBool();
    }
    const QJsonValue lockSeek = root.value(u"lockSeekBarInShowMode"); // facultatif (6b)
    if (!lockSeek.isUndefined()) {
        if (!lockSeek.isBool())
            return invalid(QStringLiteral("lockSeekBarInShowMode"));
        prefs.lockSeekBarInShowMode = lockSeek.toBool();
    }
    const QJsonValue increment = root.value(u"numberIncrement");
    if (!increment.isUndefined()) {
        const auto n = jsonInteger(increment);
        if (!n || *n < 1 || *n > 1000)
            return invalid(QStringLiteral("numberIncrement"));
        prefs.numberIncrement = static_cast<int>(*n);
    }
    const QJsonValue folders = root.value(u"lastFolders"); // facultatif (0.3.1)
    if (!folders.isUndefined()) {
        const QJsonValue project = folders.toObject().value(u"project"), media = folders.toObject().value(u"media");
        if (!folders.isObject() || !(project.isUndefined() || project.isString()) || !(media.isUndefined() || media.isString()))
            return invalid(QStringLiteral("lastFolders"));
        prefs.lastProjectFolder = project.toString();
        prefs.lastMediaFolder = media.toString();
    }
    const QJsonValue recent = root.value(u"recentProjects"); // facultatif (0.3.1)
    if (!recent.isUndefined()) {
        if (!recent.isArray())
            return invalid(QStringLiteral("recentProjects"));
        for (const QJsonValue& v : recent.toArray()) {
            if (!v.isString() || v.toString().isEmpty())
                return invalid(QStringLiteral("recentProjects"));
            if (!prefs.recentProjects.contains(v.toString()) && prefs.recentProjects.size() < kMaxRecentProjects)
                prefs.recentProjects << v.toString();
        }
    }
    const QJsonValue corrections = root.value(u"latencyCorrections"); // facultatif (0.3.1)
    if (!corrections.isUndefined()) {
        if (!corrections.isObject())
            return invalid(QStringLiteral("latencyCorrections"));
        const QJsonObject o = corrections.toObject();
        for (auto it = o.begin(); it != o.end(); ++it) {
            const auto n = jsonInteger(it.value());
            if (it.key().isEmpty() || !n || *n < -Preferences::kMaxLatencyCorrectionUs || *n > Preferences::kMaxLatencyCorrectionUs)
                return invalid(QStringLiteral("latencyCorrections"));
            prefs.latencyCorrectionsUs[it.key()] = *n;
        }
    }
    const QJsonValue panicFade = root.value(u"panicFadeMs"); // facultatif (0.3.1)
    if (!panicFade.isUndefined()) {
        const auto n = jsonInteger(panicFade);
        if (!n || *n < 0 || *n > 10000)
            return invalid(QStringLiteral("panicFadeMs"));
        prefs.panicFadeMs = static_cast<int>(*n);
    }
    const QJsonValue password = root.value(u"showModePassword");
    if (!password.isUndefined()) {
        if (!password.isObject())
            return invalid(QStringLiteral("showModePassword"));
        auto salt = base64(password.toObject(), QStringLiteral("salt"));
        auto hash = base64(password.toObject(), QStringLiteral("hash"));
        if (!salt || !hash || salt.value().isEmpty() || hash.value().size() != 32)
            return invalid(QStringLiteral("showModePassword"));
        prefs.showModePassword = PasswordHash{salt.value(), hash.value()};
    }
    return prefs;
}

PreferencesStore::PreferencesStore(QString path) : m_path(std::move(path)) {}

QString PreferencesStore::defaultPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
           + QStringLiteral("/cueba-libre/preferences.json");
}

Preferences PreferencesStore::load()
{
    m_problem.reset();
    QFile file(m_path);
    if (!file.exists())
        return {};
    if (!file.open(QIODevice::ReadOnly)) {
        m_problem = Error{ErrorCode::IoError, QStringLiteral("Préférences illisibles (« %1 » : %2) : valeurs par défaut "
                                                             "utilisées.")
                                                  .arg(m_path, file.errorString())};
        return {};
    }
    const QByteArray data = file.readAll();
    auto parsed = parsePreferences(data);
    if (!parsed) {
        m_problem = parsed.error();
        return {};
    }
    m_loadedVersion = static_cast<int>(jsonInteger(QJsonDocument::fromJson(data).object().value(u"formatVersion")).value_or(0));
    return parsed.value();
}

Result<void> PreferencesStore::save(const Preferences& prefs)
{
    if (m_problem)
        return Error{ErrorCode::InvalidState,
                     QStringLiteral("Préférences non enregistrées : le fichier existant n'a pas pu être lu et n'est pas "
                                    "écrasé (« %1 »).")
                         .arg(m_path)};
    if (!QDir().mkpath(QFileInfo(m_path).absolutePath()))
        return Error{ErrorCode::IoError, QStringLiteral("Impossible de créer le dossier des préférences.")};
    // Première écriture dans un format plus récent que le fichier lu : copie de l'original d'abord,
    // jamais écrasée ensuite (même principe que les projets).
    if (const QString backup = backupPath(); !backup.isEmpty() && QFileInfo::exists(m_path) && !QFileInfo::exists(backup) &&
                                             !QFile::copy(m_path, backup))
        return Error{ErrorCode::IoError,
                     QStringLiteral("Copie de sécurité « %1 » impossible : préférences non enregistrées.").arg(backup)};
    if (auto r = writeFileAtomically(m_path, serializePreferences(prefs)); !r)
        return r;
    m_loadedVersion = kPreferencesFormatVersion; // le fichier est désormais au format courant
    return {};
}

void noteRecentProject(Preferences& prefs, const QString& path)
{
    prefs.recentProjects.removeAll(path);
    prefs.recentProjects.prepend(path);
    while (prefs.recentProjects.size() > kMaxRecentProjects)
        prefs.recentProjects.removeLast();
    prefs.lastProjectFolder = QFileInfo(path).absolutePath();
}

} // namespace cueba
