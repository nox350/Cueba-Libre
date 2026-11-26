#pragma once

#include "core/AtomicFile.h" // writeFileAtomically, utilisée pour le projet
#include "core/Result.h"
#include "model/Fragment.h"
#include "model/Project.h"

#include <QByteArray>
#include <QString>

#include <map>
#include <memory>

namespace cueba {

// Format de projet JSON (voir docs/ARCHITECTURE.md §5).
// 2 (phase 3, étape 7) : le fichier d'une cue Audio est sa référence de média (chemin relatif au
// dossier du projet quand le média s'y trouve) ; le format 1 est lu et repris.
// 3 (phase 3, étape 6c) : sorties audio logiques du projet (« audioOutputs » : identifiant, nom,
// nombre de canaux) ; une cue Audio vise sa sortie par identifiant et porte sa matrice
// (« routing »). Les formats 1 et 2 sont lus et repris (chaque nom de sortie devient une sortie).
inline constexpr int kProjectFormatVersion = 3;
inline constexpr char16_t kProjectFormatName[] = u"cueba-libre-project";
inline constexpr char16_t kProjectFileExtension[] = u"cueba";

// Chemin absolu d'un média → chemin absolu à écrire à sa place (regroupement pour l'export).
using MediaRemap = std::map<QString, QString>;

// projectDir : dossier du fichier projet, utilisé pour rendre les chemins de médias relatifs.
// Vide : tous les chemins sont écrits en absolu. mediaRemap (facultatif) : les médias qui y
// figurent sont écrits à leur nouvel emplacement ; le projet en mémoire n'est pas modifié.
QByteArray serializeProject(const Project& project, const QString& projectDir, const MediaRemap* mediaRemap = nullptr);

// Refuse les fichiers qui ne sont pas des projets, les versions futures, les structures
// incohérentes (cue absente ou référencée deux fois, cue orpheline). Les types de cues
// inconnus sont conservés tels quels.
Result<Project> deserializeProject(const QByteArray& data, std::shared_ptr<const CueTypeRegistry> types,
                                   const QString& projectDir);

// Fragment de cues (copier-coller, glisser-déposer) : même écriture des cues que le projet.
inline constexpr int kFragmentFormatVersion = 3; // 2 : comme le projet (étape 7) ; 3 : sorties audio (6c)
inline constexpr char16_t kFragmentFormatName[] = u"cueba-libre-cues";
inline constexpr char kFragmentMimeType[] = "application/x-cueba-libre-cues+json";
QByteArray serializeCueFragment(const CueFragment& fragment, const CueTypeRegistry& types, const QString& projectDir);
// Refuse un contenu qui n'est pas un fragment, une version future, une structure incohérente.
Result<CueFragment> deserializeCueFragment(const QByteArray& data, const CueTypeRegistry& types,
                                           const QString& projectDir);

Result<void> saveProjectFile(const Project& project, const QString& filePath);
// formatVersion (facultatif) : reçoit la version du fichier lu (une version ancienne est reprise
// en mémoire ; voir backupBeforeMigratedSave).
Result<Project> loadProjectFile(const QString& filePath, std::shared_ptr<const CueTypeRegistry> types,
                                int* formatVersion = nullptr);
// Avant le premier enregistrement d'un projet lu dans un format plus ancien, au même endroit :
// copie de l'original en « <fichier>.v<N>.bak », jamais écrasée si elle existe déjà. Renvoie le
// chemin de la copie (vide si aucune n'était nécessaire).
Result<QString> backupBeforeMigratedSave(const QString& filePath, int oldFormatVersion);

} // namespace cueba
