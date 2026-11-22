#pragma once

#include "core/Clock.h"
#include "model/Project.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>

namespace cueba {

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
    // PANIC : couper immédiatement tout ce que cet exécuteur fait sortir (médias).
    virtual void panic() const {}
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
