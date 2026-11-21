#pragma once

#include "core/Result.h"

#include <QString>

namespace cueba {

class ModelMutator;

// Commande de modification du projet (annulable). Les opérations d'exploitation (GO, STOP,
// niveaux en direct…) ne sont pas des commandes : elles s'adressent au moteur et ne modifient
// pas le projet.
class ICommand {
public:
    virtual ~ICommand() = default;
    virtual QString text() const = 0; // libellé pour « Annuler … » (français)
    // apply et revert ne doivent laisser aucune modification partielle en cas d'erreur.
    virtual Result<void> apply(ModelMutator& model) = 0;
    virtual Result<void> revert(ModelMutator& model) = 0;
    // Fusionne « next » (déjà appliquée) dans cette commande ; renvoie vrai si la fusion a eu lieu.
    virtual bool mergeWith(const ICommand& next) { (void)next; return false; }
};

} // namespace cueba
