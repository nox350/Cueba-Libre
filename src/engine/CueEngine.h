#pragma once

#include "core/Clock.h"
#include "engine/CueExecutor.h"
#include "model/Project.h"
#include "scheduler/Scheduler.h"

#include <QString>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cueba {

enum class CueRunState { Idle, PreWait, Running, PostWait, Paused };

struct EngineEvent {
    enum class Type {
        PreWaitStarted,  // pré-attente commencée
        Started,         // action de la cue commencée
        Finished,        // action terminée normalement
        PostWaitStarted, // post-attente avant la continuation (Auto-Continue / Auto-Follow)
        Stopped,        // arrêtée (STOP, cue Arrêter, arrêt d'un parent)
        Skipped,        // désactivée : non exécutée
        Ignored,        // déjà en cours : nouveau déclenchement ignoré
        Warning,
        Error,          // non exécutée (cue invalide, type inconnu…)
        Panic,          // procédure d'urgence exécutée (cue nulle)
        Paused,         // mise en pause (échéances suspendues)
        Resumed,        // reprise après une pause
    };
    Type type;
    CueId cue;
    ClockTime at; // temps logique de l'événement
    QString message;
};

// Moteur d'exécution des cues. Mono-thread et déterministe : il n'avance que lorsque son
// propriétaire appelle tick() (ou une commande d'exploitation), selon l'horloge injectée.
// Indépendant de l'affichage et des moteurs de sortie. Les gestionnaires d'événements ne
// doivent pas rappeler le moteur.
class CueEngine {
public:
    CueEngine(const IClock& clock, std::shared_ptr<const ExecutorRegistry> executors);
    ~CueEngine();
    CueEngine(const CueEngine&) = delete;
    CueEngine& operator=(const CueEngine&) = delete;

    // Projet utilisé pour les déclenchements suivants. Les cues en cours conservent la copie
    // figée avec laquelle elles ont démarré.
    void setProject(std::shared_ptr<const Project> project);
    void setEventHandler(std::function<void(const EngineEvent&)> handler);

    // Tête de lecture : cue déclenchée par GO.
    void setPlayhead(CueId cue);
    CueId playhead() const { return m_playhead; }

    // Déclenche la cue de la tête de lecture puis avance celle-ci à la cue suivante du même
    // conteneur, après la chaîne de continuation déclenchée (aucune s'il n'y en a plus).
    // Erreur si aucune tête de lecture.
    Result<void> go();
    // Déclenche une cue sans déplacer la tête de lecture.
    void start(CueId cue);
    void stop(CueId cue);  // la cue et ses descendants seulement
    void stopAll();
    // Pause : la cue et ses descendants ; leurs échéances (pré-attente, durée, post-attente,
    // continuation) sont suspendues avec leur temps restant ; un média se met en pause. Reprise :
    // tout repart d'où il était. Sans effet sur une cue inactive ou déjà dans l'état demandé.
    void pause(CueId cue);
    void resume(CueId cue);
    void pauseAll();
    void resumeAll();
    // Redémarre une cue depuis le début : arrêt (s'il y a lieu) puis nouveau déclenchement.
    void restart(CueId cue);
    // Étape 6b. Actions d'exploitation, comme GO ou STOP : le projet n'est pas modifié (le Début
    // enregistré non plus) et elles restent permises en Mode Spectacle.
    // Déplacement dans une cue en cours ou en pause (position à partir du Début, passe en cours).
    Result<void> seek(CueId cue, Duration position);
    // « Lancer à… » : déclenche une cue Audio arrêtée à une position (pré-attente et continuation
    // comme un déclenchement ordinaire ; la tête de lecture ne bouge pas).
    Result<void> startAt(CueId cue, MediaPoint at);
    // Relance une cue en échec à la position notée lors de l'échec, moins « before » (borné au
    // Début). Jamais automatique.
    Result<void> restartAtFailure(CueId cue, Duration before = Duration(0));
    // Position notée au dernier échec de chaque cue (session seulement) ; oubliée quand la cue
    // est relancée, modifiée ou supprimée, ou quand un autre projet est chargé.
    const std::unordered_map<CueId, MediaPoint>& failurePoints() const { return m_failures; }
    // Procédure d'urgence : arrête toutes les cues et retire toutes les tâches programmées
    // (continuations, arrêts différés…) ; les médias baissent en « fade » (0 : coupure immédiate).
    // Un second PANIC pendant ce fondu coupe tout aussitôt (0.3.1, décision de l'auteur).
    // Événement Panic.
    void panic(Duration fade = Duration(0));
    void tick();           // traite tout ce qui est dû à l'instant courant de l'horloge

    std::optional<ClockTime> nextWakeup() const { return m_scheduler.nextDue(); }
    CueRunState state(CueId cue) const;
    size_t activeCount() const { return m_byCue.size(); }
    // État de chaque cue active (pré-attente ou en cours).
    std::vector<std::pair<CueId, CueRunState>> activeStates() const;

    static constexpr int kMaxTriggerDepth = 64;
    static constexpr size_t kMaxTasksPerTick = 100000;

private:
    // K47 : préparation (préchargement des médias) de tout ce qu'un GO sur « first » lancera au
    // même moment ou en chaîne : la cue, le contenu de ses groupes (parallèle : toutes ; séquentiel :
    // la première), puis les sœurs que ses enchaînements lancent. Au plus kMaxPreparedPerGo cues.
    void prepareGoSet(CueId first);
    static constexpr size_t kMaxPreparedPerGo = 8;

    using RunId = std::uint64_t;
    class Record;
    friend class Record;

    bool trigger(CueId cue, const std::shared_ptr<const Project>& project, RunId parent,
                 std::optional<MediaPoint> start = std::nullopt);
    QString labelOf(CueId cue) const;
    void beginAction(RunId id);
    void requestEnd(RunId id, EngineEvent::Type outcome);
    void endRun(RunId id, EngineEvent::Type outcome);
    void stopChildren(RunId id);
    void cancelTasks(Record& rec);
    void removeRun(RunId id, ChildOutcome outcome, std::optional<EngineEvent::Type> event);
    void continueAfter(RunId id);
    void emitEvent(EngineEvent::Type type, CueId cue, const QString& message = {});
    void pump();
    void stopNow(CueId cue);
    void setPaused(RunId id, bool paused);
    void stopAllNow();
    Record* find(RunId id) const;

    const IClock& m_clock;
    std::shared_ptr<const ExecutorRegistry> m_executors;
    std::shared_ptr<const Project> m_project;
    std::function<void(const EngineEvent&)> m_handler;
    Scheduler m_scheduler;
    std::map<RunId, std::unique_ptr<Record>> m_runs;
    std::unordered_map<CueId, RunId> m_byCue;
    CueId m_playhead;
    std::unordered_map<CueId, MediaPoint> m_failures;
    ClockTime m_now{};
    std::optional<ClockTime> m_panicFadeEnd; // fondu de PANIC en cours jusqu'à cet instant
    RunId m_nextRun = 1;
    int m_depth = 0;
};

} // namespace cueba
