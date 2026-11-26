#pragma once

#include "core/Result.h"
#include "model/Cue.h"

#include <QJsonObject>

#include <map>
#include <memory>
#include <vector>

namespace cueba {

class Project;
struct ValidationIssue;

enum class CueCategory { Media, Control, Group, External };

// Descripteur d'un type de cue. Ajouter un type = enregistrer un descripteur ici et un
// exécuteur dans le moteur ; aucune modification du cœur n'est nécessaire.
// Genre d'un média, reconnu par son contenu (voir MediaFileInfo::Kind dans media_api).
enum class MediaKind { Audio, Video, Image };

class ICueType {
public:
    virtual ~ICueType() = default;
    virtual CueTypeId id() const = 0;
    virtual CueCategory category() const = 0;
    virtual QString displayName() const = 0;          // nom affiché (français)
    virtual bool isContainer() const { return false; } // peut avoir des enfants
    virtual bool usesTargets() const { return false; } // utilise Cue::targets
    virtual bool triggersTargets() const { return false; } // démarrer la cue démarre ses cibles
    virtual std::unique_ptr<CueParams> createParams() const = 0;
    virtual Result<std::unique_ptr<CueParams>> readParams(const QJsonObject& json) const = 0;
    virtual QJsonObject writeParams(const CueParams& params) const = 0;
    // Contrôles propres au type, ajoutés à la validation générique.
    virtual void validate(const Cue&, const Project&, std::vector<ValidationIssue>&) const {}
    // Création depuis un fichier déposé ou choisi : le genre du média est reconnu par son contenu
    // (bibliothèque multimédia), jamais par son extension ; le type dit s'il le lit.
    virtual bool acceptsMedia(MediaKind /*kind*/) const { return false; }
    // Cue neuve créée dans ce projet : réglages qui dépendent du projet (sortie audio par défaut…).
    virtual void prepareNewCue(Cue& /*cue*/, const Project& /*project*/) const {}
    // Sorties audio logiques du projet utilisées par ces paramètres, et leur remplacement
    // (collage entre projets, suppression d'une sortie). Aucune par défaut.
    virtual std::vector<AudioOutputDefId> audioOutputsUsed(const CueParams& /*params*/) const { return {}; }
    virtual void remapAudioOutputs(CueParams& /*params*/, const std::map<AudioOutputDefId, AudioOutputDefId>& /*map*/) const {}
    // Associe le fichier à une cue neuve de ce type (appelée seulement si acceptsMedia).
    virtual Result<void> assignMediaFile(Cue& /*cue*/, const QString& path) const
    {
        return Error{ErrorCode::InvalidArgument,
                     QStringLiteral("Ce type de cue ne lit pas de fichier : « %1 ».").arg(path)};
    }
};

class CueTypeRegistry {
public:
    Result<void> add(std::unique_ptr<ICueType> type);
    const ICueType* find(const CueTypeId& id) const;
    std::vector<const ICueType*> types() const;
    // Premier type enregistré qui lit ce genre de média, ou nul.
    const ICueType* typeForMedia(MediaKind kind) const;

    // Crée une cue neuve (UUID généré, paramètres par défaut) d'un type enregistré.
    Result<Cue> createCue(const CueTypeId& id) const;
    // Idem, préparée pour ce projet (ICueType::prepareNewCue : sortie audio par défaut…).
    Result<Cue> createCue(const CueTypeId& id, const Project& project) const;

private:
    std::vector<std::unique_ptr<ICueType>> m_types;
};

// Paramètres conservés tels quels pour un type inconnu (version plus récente, module absent).
// « raw » contient l'objet JSON complet de la cue lu dans le fichier.
struct UnknownParams final : CueParamsBase<UnknownParams> {
    QJsonObject raw;
    friend bool operator==(const UnknownParams&, const UnknownParams&) = default;
};

} // namespace cueba
