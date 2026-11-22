#pragma once

#include "core/Result.h"

#include <QByteArray>
#include <QString>

#include <map>
#include <optional>

namespace cueba {

// Empreinte d'un mot de passe : SHA-256 salé et itéré. Protège la sortie du Mode Spectacle
// contre une manipulation ACCIDENTELLE ; ce n'est pas une sécurité forte (le fichier de
// préférences est lisible par l'utilisateur, et l'application elle-même n'est pas chiffrée).
struct PasswordHash {
    QByteArray salt;
    QByteArray hash;
    friend bool operator==(const PasswordHash&, const PasswordHash&) = default;
};
PasswordHash makePasswordHash(const QString& password);
bool verifyPassword(const QString& password, const PasswordHash& stored);

// Préférences de la machine (jamais dans le projet).
struct Preferences {
    // Raccourcis modifiés, par identifiant d'action stable (« go », « panic »…), au format
    // portable de QKeySequence. Une action absente garde son raccourci par défaut.
    std::map<QString, QString> shortcuts;
    QByteArray windowGeometry; // QMainWindow::saveGeometry
    QByteArray windowState;    // QMainWindow::saveState (panneaux)
    bool confirmDelete = true; // confirmation avant de supprimer des cues (les cues en cours : toujours)
    int numberIncrement = 1;   // écart entre les numéros automatiques des nouvelles cues (1 à 1000)
    std::optional<PasswordHash> showModePassword;
    // Patch audio de cette machine : sortie logique du projet (« Principale »…) → identifiant
    // persistant du périphérique (nœud PipeWire). Phase 3 : seule « Principale » est utilisée.
    std::map<QString, QString> audioOutputs;
    friend bool operator==(const Preferences&, const Preferences&) = default;
};

inline constexpr int kPreferencesFormatVersion = 1;

QByteArray serializePreferences(const Preferences& prefs);
// Refuse une version future et tout contenu invalide (message en français).
Result<Preferences> parsePreferences(const QByteArray& data);

// Fichier de préférences : $XDG_CONFIG_HOME/cueba-libre/preferences.json par défaut.
// Un fichier illisible ou d'une version future n'est jamais écrasé : les valeurs par défaut
// sont utilisées, le problème est signalé, et l'enregistrement est refusé pour la session.
class PreferencesStore {
public:
    explicit PreferencesStore(QString path = defaultPath());
    static QString defaultPath();

    // Absent : valeurs par défaut, sans problème. Illisible : valeurs par défaut et problème.
    Preferences load();
    const std::optional<Error>& problem() const { return m_problem; }
    bool canSave() const { return !m_problem.has_value(); }
    Result<void> save(const Preferences& prefs);
    const QString& path() const { return m_path; }

private:
    QString m_path;
    std::optional<Error> m_problem;
};

} // namespace cueba
