#pragma once

#include "core/Result.h"
#include "model/Cue.h"

#include <QJsonObject>

#include <memory>
#include <vector>

namespace cueba {

class Project;
struct ValidationIssue;

enum class CueCategory { Media, Control, Group, External };

// Descripteur d'un type de cue. Ajouter un type = enregistrer un descripteur ici et un
// exécuteur dans le moteur ; aucune modification du cœur n'est nécessaire.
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
};

class CueTypeRegistry {
public:
    Result<void> add(std::unique_ptr<ICueType> type);
    const ICueType* find(const CueTypeId& id) const;
    std::vector<const ICueType*> types() const;

    // Crée une cue neuve (UUID généré, paramètres par défaut) d'un type enregistré.
    Result<Cue> createCue(const CueTypeId& id) const;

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
