#pragma once

#include "core/Result.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <cstdint>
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

// Patch audio de cette machine (phase 3, étape 6c) : où joue une sortie logique d'un projet.
struct AudioPatchPoint {
    QString device;       // identifiant persistant du périphérique (nœud PipeWire)
    int firstChannel = 1; // premier canal physique, à partir de 1 ; la sortie occupe un bloc contigu
    QString outputName;   // nom de la sortie au moment du réglage (propositions entre projets)
    QString deviceName = {}; // nom lisible du périphérique, retenu tant qu'il est présent (montré pendant une absence)
    QString card = {};       // carte physique (K31), retenue tant qu'il est présent : proposition « même carte »
    friend bool operator==(const AudioPatchPoint&, const AudioPatchPoint&) = default;
};
struct ProjectAudioPatch {
    QString projectName;                           // nom au moment du réglage (propositions)
    std::map<QString, AudioPatchPoint> outputs;    // identifiant de la sortie logique → point
    friend bool operator==(const ProjectAudioPatch&, const ProjectAudioPatch&) = default;
};

// Préférences de la machine (jamais dans le projet).
struct Preferences {
    // Raccourcis modifiés, par identifiant d'action stable (« go », « panic »…), au format
    // portable de QKeySequence. Une action absente garde son raccourci par défaut.
    std::map<QString, QString> shortcuts;
    QByteArray windowGeometry; // QMainWindow::saveGeometry
    QByteArray windowState;    // QMainWindow::saveState (panneaux)
    bool confirmDelete = true; // confirmation avant de supprimer des cues (les cues en cours : toujours)
    // Étape 6b : en Mode Spectacle, la barre de saut du panneau ne répond pas tant qu'elle n'a pas
    // été déverrouillée (cadenas, pour un seul saut). Le champ « Aller à » n'est pas concerné.
    bool lockSeekBarInShowMode = false;
    int numberIncrement = 1;   // écart entre les numéros automatiques des nouvelles cues (1 à 1000)
    // PANIC (0.3.1) : durée du fondu du premier appui, en millisecondes (0 : coupure immédiate ;
    // 10 000 au plus) ; un second appui pendant le fondu coupe tout.
    int panicFadeMs = 1000;
    std::optional<PasswordHash> showModePassword;
    // Patch audio, par projet (identifiant du projet → sorties). Format 2 des préférences.
    std::map<QString, ProjectAudioPatch> audioPatch;
    // Ancien réglage (format 1 des préférences, avant la 6c) : nom de sortie → périphérique, pour
    // tous les projets. Gardé tel quel : il relie encore les projets migrés des formats 1 et 2 tant
    // qu'ils n'ont pas été enregistrés au format 3 (voir hardware/AudioPatch). Jamais modifié.
    std::map<QString, QString> legacyAudioOutputs;
    // Derniers dossiers utilisés (essai Mac, 2026-12-13) : projets (ouvrir, enregistrer sous) et
    // médias (« Choisir… »). Vides : aucun encore.
    QString lastProjectFolder;
    QString lastMediaFolder;
    // Projets récents, le plus récent d'abord, sans doublon, kMaxRecentProjects au plus.
    QStringList recentProjects;
    // Synchronisation entre cartes : correction du retard annoncé par le système, par carte
    // (identifiant persistant → µs, de −1 s à +1 s), mesurée par l'utilisateur. Clé facultative.
    std::map<QString, std::int64_t> latencyCorrectionsUs;
    static constexpr std::int64_t kMaxLatencyCorrectionUs = 1000000;
    friend bool operator==(const Preferences&, const Preferences&) = default;
};

inline constexpr int kMaxRecentProjects = 10;
// Met « path » en tête des projets récents (sans doublon, liste bornée) et retient son dossier.
void noteRecentProject(Preferences& prefs, const QString& path);

// 2 (phase 3, étape 6c) : patch audio par projet (« audioPatch »). Le format 1 est lu ; avant le
// premier enregistrement au format 2, une copie « preferences.json.v1.bak » est faite, jamais écrasée.
inline constexpr int kPreferencesFormatVersion = 2;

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
    // Copie de sécurité faite avant la première écriture dans le format courant (vide : aucune).
    QString backupPath() const { return m_loadedVersion > 0 && m_loadedVersion < kPreferencesFormatVersion
                                            ? QStringLiteral("%1.v%2.bak").arg(m_path).arg(m_loadedVersion) : QString(); }

private:
    QString m_path;
    std::optional<Error> m_problem;
    int m_loadedVersion = 0; // version du fichier lu (0 : aucun fichier)
};

} // namespace cueba
