#pragma once

// Moteur audio : implémente IAudioEngine (media_api) au-dessus d'un IAudioBackend.
//
// Threads :
//  - « thread propriétaire » : celui du moteur de cues. Il est le SEUL à appeler les méthodes de
//    IAudioEngine et de IPlaybackInstance qui modifient la lecture (création, chargement,
//    démarrage, arrêt, niveaux, pause, PANIC) : il est l'unique producteur des files de
//    commandes des mixeurs. Le premier appel fixe ce thread ; un autre thread déclenche une
//    assertion en développement ;
//  - thread de contrôle (interne) : événements des mixeurs, état des flux, apparitions et
//    disparitions de sorties, réouverture ;
//  - thread de décodage (interne) : remplit les anneaux des sources chargées ;
//  - thread temps réel (backend) : Mixer::render, rien d'autre.
// devices(), diagnostics() et applyPatch() (qui ne parle qu'à des mixeurs neufs) peuvent être
// appelés depuis n'importe quel thread.

#include "IAudioBackend.h"
#include "core/Clock.h"
#include "media_api/IAudioEngine.h"

#include <memory>

namespace cueba::audio {

class AudioEngine final : public IAudioEngine, public IPlaybackRegistry, public IAudioMeters {
public:
    struct Config {
        int sampleRate = 48000;
        int periodFrames = 256;   // décision du 2026-11-22 (à revoir après une nouvelle mesure P2)
        int maxVoicesPerDevice = 64;
        double bufferSeconds = 2.0; // décodage d'avance par source
    };

    // clock : la même horloge que le moteur de cues (les instants de start() en viennent).
    AudioEngine(std::unique_ptr<IAudioBackend> backend, const IClock& clock, Config config);
    AudioEngine(std::unique_ptr<IAudioBackend> backend, const IClock& clock)
        : AudioEngine(std::move(backend), clock, Config{})
    {
    }
    ~AudioEngine() override;

    // IAudioEngine
    std::vector<AudioDeviceInfo> devices() const override;
    Result<void> applyPatch(const AudioPatch& patch) override;
    Result<std::unique_ptr<IPlaybackInstance>> createInstance(const AudioSourceSpec& spec) override;
    void setMasterLevel(double db) override;
    void panic(Duration fade) override;
    AudioDiagnostics diagnostics() const override;
    void beginStartGroup() override;
    void setLatencyCorrection(const QString& deviceId, Duration correction) override;
    void endStartGroup() override;

    // IPlaybackRegistry. Les événements sont livrés par deliverPendingEvents(), à appeler depuis
    // le thread propriétaire (l'exécuteur des cues audio le fait à chaque relevé).
    std::vector<PlaybackSnapshot> active() const override;
    IPlaybackInstance* find(InstanceId id) override;
    Subscription subscribe(std::function<void(const PlaybackEvent&)> handler) override;
    void deliverPendingEvents();

    // IAudioMeters (vumètres) : un seul lecteur, n'importe quel thread.
    AudioMeters takeMeters() override;

    // État d'un flux de sortie ouvert (diagnostic, tests) ; vide si la sortie n'est pas ouverte.
    std::optional<StreamStatus> outputStatus(const QString& deviceId) const;
    // Écrit tout de suite la ligne de mesures de chaque sortie (sinon : chaque minute). Tests.
    void logDiagnosticsForTest();
    const Config& config() const;

    struct Impl; // public pour l'implémentation des instances (AudioEngine.cpp), opaque ailleurs

private:
    std::unique_ptr<Impl> d;
};

} // namespace cueba::audio
