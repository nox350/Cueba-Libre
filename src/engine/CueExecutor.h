#pragma once

#include "core/Clock.h"
#include "core/Result.h"
#include "model/Project.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>

namespace cueba {

// Position dans une cue à média (étape 6b) : dans la passe « pass » (0 = première), à partir du
// Début de la cue.
struct MediaPoint {
    Duration position{0};
    int pass = 0;
    friend bool operator==(const MediaPoint&, const MediaPoint&) = default;
};

// Services offerts par le moteur à une cue en cours d'exécution. « now() » est le temps
// logique : l'instant prévu de l'événement en cours, pour que les enchaînements ne dérivent pas.
class RunContext {
public:
    using TaskId = std::uint64_t;
    virtual ~RunContext() = default;
    virtual const Cue& cue() const = 0;
    virtual const Project& project() const = 0; // copie figée au déclenchement
    virtual ClockTime now() const = 0;
    // Tâche différée, annulée automatiquement si la cue s'arrête avant.
    virtual TaskId schedule(Duration delay, std::function<void()> task) = 0;
    virtual void cancel(TaskId id) = 0;
    // L'action de la cue est terminée (traité de façon différée, au même instant logique).
    virtual void finish() = 0;
    // Le déroulement de la cue est interrompu : elle se termine à l'état arrêté (Stopped),
    // de façon différée au même instant logique. Sert aux groupes dont un enfant a été arrêté.
    virtual void interrupt() = 0;
    // Démarre un enfant (groupes). Faux si l'enfant n'a pas démarré (désactivé, invalide,
    // déjà en cours) ; ICueRun::onChildEnded est appelé à la fin de chaque enfant démarré.
    virtual bool startChild(CueId child) = 0;
    // Nombre d'enfants de cette cue encore actifs (en cours ou en post-attente).
    virtual size_t activeChildren() const = 0;
    // Déclenche une cue indépendante (Démarrer), sans lien de parenté.
    virtual void trigger(CueId target) = 0;
    // Arrête une cue et ses descendants (Arrêter), de façon différée au même instant logique.
    virtual void stop(CueId target) = 0;
    virtual void warn(const QString& message) = 0;
    // Échec de l'action (fichier illisible, sortie perdue…) : la cue se termine en erreur, avec
    // ce message, de façon différée au même instant logique.
    virtual void fail(const QString& message) = 0;
    // Échec d'une cue à média, avec la position remise au périphérique à cet instant (ce qui a
    // été réellement entendu est un peu avant : latence du périphérique et tampons). Le moteur
    // la retient pour « Relancer à… » (étape 6b).
    virtual void failAt(const QString& message, MediaPoint where)
    {
        (void)where;
        fail(message);
    }
    // « Lancer à… » ou relance après un échec (étape 6b) : position de départ demandée pour cette
    // exécution (vide : depuis le Début). Le Début enregistré n'est jamais modifié.
    virtual std::optional<MediaPoint> startPoint() const { return std::nullopt; }
};

// Issue d'un enfant, telle que vue par son parent.
enum class ChildOutcome {
    Finished, // action terminée normalement
    Stopped,  // arrêté de l'extérieur (STOP, cue Arrêter) ou interrompu
};

// Ce que fait le moteur de la continuation (Auto-Continue / Auto-Follow) des enfants d'une cue.
enum class ChildContinuation {
    Own,             // chaque enfant suit sa propre continuation
    FollowByDefault, // un enfant sans continuation se comporte comme en Auto-Follow (groupe séquentiel)
    Ignore,          // continuation des enfants ignorée (groupe parallèle)
};

// État d'exécution d'une cue, créé à chaque déclenchement.
class ICueRun {
public:
    virtual ~ICueRun() = default;
    virtual void start() = 0;
    virtual ChildContinuation childContinuation() const { return ChildContinuation::Own; }
    // Appelé à la fin de chaque enfant démarré, sauf si le parent est lui-même en train de finir
    // ou d'être arrêté.
    virtual void onChildEnded(CueId child, ChildOutcome outcome)
    {
        (void)child;
        (void)outcome;
    }
    // Pause et reprise de l'action (les échéances programmées par la cue sont suspendues par le
    // moteur lui-même, avec leur temps restant). Rien à faire pour une cue sans média.
    virtual void pause() {}
    virtual void resume() {}
    // Déplacement dans la cue en cours ou en pause (étape 6b), à partir du Début, dans la passe
    // en cours. Refusé par une cue sans média.
    virtual Result<void> seek(Duration position)
    {
        (void)position;
        return Error{ErrorCode::InvalidState, QStringLiteral("Cette cue n'a pas de média : pas de déplacement.")};
    }
};

class ICueExecutor {
public:
    virtual ~ICueExecutor() = default;
    virtual std::unique_ptr<ICueRun> createRun(RunContext& context) const = 0;
    // La cue vient sous la tête de lecture : l'exécuteur peut la préparer (préchargement).
    virtual void prepare(const Cue& cue, const Project& project) const
    {
        (void)cue;
        (void)project;
    }
    // PANIC : faire taire tout ce que cet exécuteur fait sortir (médias), en « fade » (0 : coupure
    // immédiate, qui interrompt aussi un fondu de PANIC en cours).
    virtual void panic(Duration fade) const { (void)fade; }
    // Ordres groupés (K47) : le moteur encadre chaque action (GO, pause, reprise…) ; ce que
    // l'exécuteur fait faire aux médias entre les deux est appliqué d'un bloc (même échantillon).
    virtual void beginGroup() const {}
    virtual void endGroup() const {}
};

class ExecutorRegistry {
public:
    bool add(const CueTypeId& type, std::unique_ptr<ICueExecutor> executor);
    const ICueExecutor* find(const CueTypeId& type) const;
    void forEach(const std::function<void(const ICueExecutor&)>& fn) const
    {
        for (const auto& [type, e] : m_executors)
            fn(*e);
    }

private:
    std::unordered_map<QString, std::unique_ptr<ICueExecutor>> m_executors;
};

class IAudioEngine;

// Exécuteurs des types intégrés : Mémo, Attente, Groupe, Démarrer, Arrêter, et Audio (phase 3).
// audio nul : les cues Audio échouent avec un message clair (moteur audio indisponible).
std::shared_ptr<ExecutorRegistry> createBuiltinExecutorRegistry(std::shared_ptr<IAudioEngine> audio = {});
void registerBuiltinExecutors(ExecutorRegistry& registry, std::shared_ptr<IAudioEngine> audio = {});

} // namespace cueba
