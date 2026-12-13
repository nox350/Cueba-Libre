#pragma once

// Exécuteur des cues Audio (phase 3). Il ne dépend que de l'interface IAudioEngine (media_api) :
// le moteur de cues ne connaît ni la sortie audio réelle ni le décodage.

#include "engine/CueExecutor.h"
#include "media_api/IAudioEngine.h"
#include "model/BuiltinCueTypes.h"

#include <memory>
#include <vector>

namespace cueba {

// Description de lecture d'une cue Audio, d'après ses paramètres.
AudioSourceSpec audioSpecFor(const Cue& cue, const AudioParams& params);

class AudioExecutor final : public ICueExecutor {
public:
    // audio nul : chaque cue Audio échoue avec un message clair (moteur audio indisponible).
    explicit AudioExecutor(std::shared_ptr<IAudioEngine> audio) : m_audio(std::move(audio)) {}

    std::unique_ptr<ICueRun> createRun(RunContext& context) const override;
    // Préchargement de la cue qui partira au prochain GO (au plus kMaxPrepared instances).
    void prepare(const Cue& cue, const Project& project) const override;
    void panic(Duration fade) const override;
    void beginGroup() const override;
    void endGroup() const override;

    IAudioEngine* audio() const { return m_audio.get(); }
    // Instance préchargée pour cette cue, si ses paramètres n'ont pas changé depuis.
    std::unique_ptr<IPlaybackInstance> takePrepared(const Cue& cue) const;
    size_t preparedCount() const { return m_prepared.size(); }

    static constexpr size_t kMaxPrepared = 16; // deux GO d'avance de 8 cues (CueEngine::kMaxPreparedPerGo)
    static constexpr Duration kPollInterval{10000}; // relevé de l'état de la lecture : 10 ms
    static constexpr Duration kPositionLogInterval{5000000}; // position au journal : toutes les 5 s (6b)

private:
    struct Prepared {
        CueId cue;
        AudioParams params;
        std::unique_ptr<IPlaybackInstance> instance;
    };
    std::shared_ptr<IAudioEngine> m_audio;
    // Le moteur de cues est mono-thread : le cache n'est touché que par son thread.
    mutable std::vector<Prepared> m_prepared;
};

} // namespace cueba
