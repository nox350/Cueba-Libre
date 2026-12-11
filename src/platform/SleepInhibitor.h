#pragma once

// Blocage de la mise en veille du système pendant le Mode Spectacle (étape 6a). Constat du
// 2026-11-23 : la machine de développement se met en veille S3 toutes les heures, et la sortie
// USB disparaît à chaque réveil. Une machine de spectacle ne doit pas s'endormir.

#include "core/Result.h"

#include <QString>

#include <functional>
#include <memory>

namespace cueba {

class ISleepInhibitor {
public:
    virtual ~ISleepInhibitor() = default;
    // Demande asynchrone : « done » est appelé plus tard, dans le thread appelant (boucle Qt),
    // avec le refus du système s'il y en a un. Un release() avant la réponse l'annule.
    virtual void acquire(const QString& reason, std::function<void(Result<void>)> done) = 0;
    virtual void release() = 0;
    virtual bool isActive() const = 0; // le système a accordé le blocage, et il n'est pas relâché
};

// Le blocage propre au système sur lequel l'application tourne (un seul fichier par système) :
// - Linux : createLogindSleepInhibitor() ci-dessous ;
// - Windows : SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED),
//   ni veille ni extinction de l'écran ; relâché par ES_CONTINUOUS seul, et par le système si
//   l'application se termine ;
// - macOS : assertion IOKit « PreventUserIdleDisplaySleep » (ni veille ni extinction de l'écran),
//   relâchée par IOPMAssertionRelease, et par le système si l'application se termine.
std::unique_ptr<ISleepInhibitor> createSystemSleepInhibitor();

#ifdef Q_OS_LINUX
// Linux : verrou « sleep:idle » en mode « block » auprès de systemd-logind (D-Bus système,
// org.freedesktop.login1.Manager.Inhibit). Le verrou est un descripteur de fichier : le fermer
// le relâche, et le système le relâche aussi si l'application se termine.
std::unique_ptr<ISleepInhibitor> createLogindSleepInhibitor();
#endif

} // namespace cueba
