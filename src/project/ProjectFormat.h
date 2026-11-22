#pragma once

#include "core/Result.h"
#include "model/Fragment.h"
#include "model/Project.h"

#include <QByteArray>
#include <QString>

#include <memory>

namespace cueba {

// Format de projet JSON v1 (voir docs/ARCHITECTURE.md §5).
inline constexpr int kProjectFormatVersion = 1;
inline constexpr char16_t kProjectFormatName[] = u"cueba-libre-project";
inline constexpr char16_t kProjectFileExtension[] = u"cueba";

// projectDir : dossier du fichier projet, utilisé pour rendre les chemins de médias relatifs.
// Vide : tous les chemins sont écrits en absolu.
QByteArray serializeProject(const Project& project, const QString& projectDir);

// Refuse les fichiers qui ne sont pas des projets, les versions futures, les structures
// incohérentes (cue absente ou référencée deux fois, cue orpheline). Les types de cues
// inconnus sont conservés tels quels.
Result<Project> deserializeProject(const QByteArray& data, std::shared_ptr<const CueTypeRegistry> types,
                                   const QString& projectDir);

// Fragment de cues (copier-coller, glisser-déposer) : même écriture des cues que le projet.
inline constexpr int kFragmentFormatVersion = 1;
inline constexpr char16_t kFragmentFormatName[] = u"cueba-libre-cues";
inline constexpr char kFragmentMimeType[] = "application/x-cueba-libre-cues+json";
QByteArray serializeCueFragment(const CueFragment& fragment, const CueTypeRegistry& types, const QString& projectDir);
// Refuse un contenu qui n'est pas un fragment, une version future, une structure incohérente.
Result<CueFragment> deserializeCueFragment(const QByteArray& data, const CueTypeRegistry& types,
                                           const QString& projectDir);

// Écrit d'abord un fichier temporaire du même dossier, le force sur le disque, puis le renomme
// atomiquement : le fichier cible est soit l'ancien, soit le nouveau complet, jamais partiel.
Result<void> writeFileAtomically(const QString& path, const QByteArray& data);

Result<void> saveProjectFile(const Project& project, const QString& filePath);
Result<Project> loadProjectFile(const QString& filePath, std::shared_ptr<const CueTypeRegistry> types);

} // namespace cueba
