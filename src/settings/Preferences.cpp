#include "settings/Preferences.h"

#include "core/AtomicFile.h"
#include "core/JsonUtil.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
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
        {QStringLiteral("numberIncrement"), prefs.numberIncrement},
    };
    if (!prefs.audioOutputs.empty()) {
        QJsonObject outputs;
        for (const auto& [output, device] : prefs.audioOutputs)
            outputs.insert(output, device);
        root.insert(QStringLiteral("audioOutputs"), outputs);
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
    const QJsonValue outputs = root.value(u"audioOutputs");
    if (!outputs.isUndefined()) {
        if (!outputs.isObject())
            return invalid(QStringLiteral("audioOutputs"));
        const QJsonObject o = outputs.toObject();
        for (auto it = o.begin(); it != o.end(); ++it) {
            if (!it.value().isString())
                return invalid(QStringLiteral("sortie audio « %1 »").arg(it.key()));
            prefs.audioOutputs.emplace(it.key(), it.value().toString());
        }
    }
    const QJsonValue confirm = root.value(u"confirmDelete");
    if (!confirm.isUndefined()) {
        if (!confirm.isBool())
            return invalid(QStringLiteral("confirmDelete"));
        prefs.confirmDelete = confirm.toBool();
    }
    const QJsonValue increment = root.value(u"numberIncrement");
    if (!increment.isUndefined()) {
        const auto n = jsonInteger(increment);
        if (!n || *n < 1 || *n > 1000)
            return invalid(QStringLiteral("numberIncrement"));
        prefs.numberIncrement = static_cast<int>(*n);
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
    auto parsed = parsePreferences(file.readAll());
    if (!parsed) {
        m_problem = parsed.error();
        return {};
    }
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
    return writeFileAtomically(m_path, serializePreferences(prefs));
}

} // namespace cueba
