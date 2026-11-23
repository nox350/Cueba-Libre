#pragma once

// Regrouper pour l'export (phase 3, étape 7b ; cahier des charges §10, « paquet de projet ») :
// le projet et tous ses médias dans un seul dossier, transportable.
//
//   MonSpectacle/
//     MonSpectacle.cueba            chemins de médias tous relatifs
//     Rapport de regroupement.txt   copiés, renommés, introuvables (aucun chemin de la machine)
//     medias/Sons/ medias/Vidéos/ medias/Images/   créés seulement quand utiles
//
// Le rangement suit le genre du média reconnu par son contenu (bibliothèque multimédia) ; à
// défaut (fichier introuvable), celui que lit le type de la cue. Le projet en mémoire n'est
// jamais modifié : ce n'est pas une commande, il n'y a rien à annuler.
//
// Deux temps : planBundle (rapide, sans copie : noms, contrôles du système de fichiers de
// destination, espace libre) puis runBundle (copie, dans le fil de l'appelant ; l'interface le
// lance dans un fil à part). La copie se fait dans un dossier temporaire du même dossier parent,
// renommé seulement à la fin : une annulation ou une erreur ne laisse rien.
//
// Rien ne vient des préférences de la machine (mot de passe du Mode Spectacle, patch audio) :
// seul le projet est écrit.

#include "core/Result.h"
#include "model/CueType.h"
#include "model/Project.h"

#include <QDateTime>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>
#include <map>
#include <optional>
#include <vector>

namespace cueba {

// Contraintes du système de fichiers de destination (type donné par QStorageInfo).
struct FileSystemRules {
    QString type;                      // « ext4 », « vfat », « exfat »…
    QString label;                     // nom lisible : « FAT32 », « exFAT », « NTFS »… ; vide si sans contrainte
    bool windowsNames = false;         // caractères " * / : < > ? \ | et de contrôle interdits ; pas de point ni d'espace final
    std::optional<qint64> maxFileSize; // FAT32 : 4 Gio moins un octet
    static FileSystemRules forType(const QString& type);
};

struct BundleFile {
    QString source;       // chemin absolu sur cette machine (jamais écrit dans le paquet)
    QString target;       // chemin relatif dans le paquet (« medias/Sons/pluie (2).wav »)
    QString originalName; // nom du fichier d'origine
    QString renameReason; // vide si le nom est gardé
    qint64 size = 0;
};

struct BundleMissing {
    QString originalName;
    QString target; // emplacement attendu dans le paquet (la cue y pointe, signalée introuvable)
    QStringList cues; // « 3 « Orage » »
};

struct BundleTarget {
    QString destination;                // dossier final, absolu : nouveau, ou vide
    FileSystemRules rules;
    std::optional<qint64> bytesAvailable; // espace libre du disque de destination (inconnu : non vérifié)
};

struct BundlePlan {
    QString projectName;
    QString destination;
    QString projectFile; // nom du fichier de projet dans le paquet
    std::vector<BundleFile> files;
    std::vector<BundleMissing> missing;
    std::map<QString, QString> targets; // chemin absolu d'origine → chemin relatif dans le paquet
    qint64 totalBytes = 0;
    std::optional<qint64> bytesAvailable; // espace libre relevé au moment du plan
    FileSystemRules rules;
    QStringList blocking; // raisons qui empêchent la copie (message clair avant de commencer)
    int renamedCount() const;
};

// Taille lisible en français (« 1,2 Go », « 350,0 Mo »), en puissances de 1024.
QString formatDataSize(qint64 bytes);

inline constexpr char16_t kBundleReportName[] = u"Rapport de regroupement.txt";

// kinds : genre reconnu par le contenu, par chemin absolu (absent : déduit du type de la cue).
BundlePlan planBundle(const Project& project, const std::map<QString, MediaKind>& kinds, const BundleTarget& target);

// Le projet tel qu'il sera écrit dans le paquet : tous les médias à leur place relative.
QByteArray bundleProjectJson(const Project& project, const BundlePlan& plan);

// Rapport de fin, écrit dans le paquet : noms et chemins relatifs seulement.
QString bundleReportText(const BundlePlan& plan, const QDateTime& when);

struct BundleControl {
    std::atomic<bool> cancel{false};
    // Des cues jouent : la copie passe en priorité basse (processeur et disque), sans retour arrière.
    std::atomic<bool> lowPriority{false};
    int progressIntervalMs = 100; // écart minimal entre deux appels de progress (tests : 0)
};

struct BundleProgress {
    qint64 done = 0;  // octets copiés puis relus
    qint64 total = 0; // deux fois la taille des médias (copie, puis relecture)
    QString file;     // nom du fichier en cours
};

struct BundleOutcome {
    bool cancelled = false;
    QString projectPath; // fichier de projet du paquet (vide si annulé)
    QString report;      // texte du rapport
};

// Copie chaque média en calculant son empreinte SHA-256 pendant la lecture (une seule lecture de
// la source), force la copie sur le disque, puis la relit et compare. Appelle progress au plus
// toutes les progressIntervalMs, dans le fil de l'appelant, et une dernière fois à la fin.
Result<BundleOutcome> runBundle(const BundlePlan& plan, const QByteArray& projectJson, BundleControl& control,
                                const std::function<void(const BundleProgress&)>& progress = {});

} // namespace cueba
