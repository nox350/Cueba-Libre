#pragma once

// Mixeur temps réel d'un périphérique de sortie. Ce fichier n'inclut rien de Qt et n'utilise
// aucun verrou : il est compilé dans la cible cueba_audio_rt, qui ne voit pas Qt.
//
// Partage des rôles :
//  - thread de contrôle (un seul) : allocateVoice / releaseVoice, post(commande), pollEvent ;
//  - thread de décodage : remplit les anneaux des voix ;
//  - thread temps réel (rappel du périphérique) : render(), et rien d'autre.
// Tout est alloué dans le constructeur. render() n'alloue rien, ne prend aucun verrou, n'appelle
// aucune fonction système (vérifié par tst_mixer : compteur d'allocations à zéro).

#include "SpscQueue.h"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace cueba::audio {

inline constexpr int kMaxChannels = 32;

enum class FadeCurve : std::uint8_t {
    Linear,     // gain proportionnel au temps
    EqualPower, // sinus / cosinus : puissance constante dans un fondu enchaîné
    SCurve,     // lissage en S (début et fin doux)
};

// Gain d'un fondu d'entrée à l'instant t ∈ [0, 1] (un fondu de sortie utilise 1 − t).
float fadeInGain(FadeCurve curve, float t);
inline float dbToGain(double db) { return db <= -144.0 ? 0.0f : static_cast<float>(std::pow(10.0, db / 20.0)); }

// Durée des micro-fondus de pause et de reprise (évite les clics).
inline constexpr double kPauseFadeSeconds = 0.005;
// Micro-fondu d'un saut (étape 6b) : baisse de la voix qui cède, puis montée de celle qui reprend.
inline constexpr double kSeekFadeSeconds = 0.005;

struct MixerCommand {
    enum class Type : std::uint8_t {
        Setup,       // voice, ring, endOfStream, sourceChannels : source de la voix (avant Start)
        Routing,     // voice, matrix : copie de la matrice [source × sortie] (gains linéaires)
        Start,       // voice, frame (absolue), frames (fondu d'entrée), curve
        Stop,        // voice, frames (fondu de sortie, 0 = immédiat), curve
        Pause,       // voice (micro-fondu)
        Resume,      // voice (micro-fondu)
        Level,       // voice, gain (linéaire), frames (rampe)
        Balance,     // voice, gain = balance (−1 gauche … +1 droite), frames (rampe)
        Master,      // gain (linéaire), frames (rampe)
        StopAll,     // frames (fondu de sortie de toutes les voix ; 0 = coupure immédiate)
        // Saut (étape 6b) : « voice » cède la place à « target » (Setup fait, prête). La voix qui
        // cède baisse en « frames » trames puis se tait (événement Stopped) ; « target » reprend
        // l'état de son gain (niveau, balance, fondu en cours) et monte en « frames » trames, à la
        // trame exacte où l'autre se tait. En pause : « target » attend en pause, sans son.
        Handover,
        // Ordres groupés (K47) : après Hold, les ordres reçus sont mis de côté ; Release les
        // applique tous, dans l'ordre, au début du même rendu. Deux cues lancées (ou mises en
        // pause, reprises, arrêtées) par une même action partent donc au même échantillon, même
        // si un rendu a eu lieu entre leurs deux ordres.
        Hold,
        Release,
    };
    Type type{};
    std::int32_t voice = -1;
    std::uint64_t frame = 0;
    std::uint32_t frames = 0;
    float gain = 1.0f;
    FadeCurve curve = FadeCurve::Linear;
    std::int32_t sourceChannels = 0;
    SpscRing* ring = nullptr;
    const std::atomic<bool>* endOfStream = nullptr;
    const float* matrix = nullptr; // sourceChannels × outputChannels, lu au moment du traitement
    std::int32_t target = -1;      // Handover : voix qui prend la suite
};

struct MixerEvent {
    enum class Type : std::uint8_t {
        Started, // premier échantillon joué à la trame « frame »
        Ended,   // source épuisée (fin normale) à la trame « frame »
        Stopped, // arrêt (STOP, fin du fondu de sortie, StopAll) à la trame « frame »
        Paused,  // fin du micro-fondu de pause
        Resumed,
    };
    Type type{};
    std::int32_t voice = -1;
    std::uint64_t frame = 0;
};

class Mixer {
public:
    struct Config {
        int outputChannels = 2;
        int sampleRate = 48000;
        int maxVoices = 64;
        int maxFramesPerRender = 8192;
        int queueCapacity = 4096;
    };

    explicit Mixer(const Config& config);
    Mixer(const Mixer&) = delete;
    Mixer& operator=(const Mixer&) = delete;

    const Config& config() const { return m_config; }

    // Réserve une voix libre (−1 si toutes sont prises) ; sans verrou, depuis n'importe quel
    // thread. Une voix est rendue par releaseVoice après son événement Ended ou Stopped.
    int allocateVoice();
    void releaseVoice(int voice);
    // Un seul thread producteur des commandes (le thread du moteur de cues), un seul thread
    // consommateur des événements (le thread de contrôle audio).
    bool post(const MixerCommand& command) { return m_commands.push(command); }
    bool pollEvent(MixerEvent& event) { return m_events.pop(event); }

    // --- Thread temps réel ---
    // Mixe « frames » trames entrelacées dans out (outputChannels canaux). frames ≤ maxFramesPerRender.
    void render(float* out, std::uint32_t frames) noexcept;

    // --- Mesures, lisibles depuis n'importe quel thread ---
    std::uint64_t framePosition() const { return m_position.load(std::memory_order_acquire); }
    float takeOutputPeak(int channel); // crête depuis la dernière lecture (remise à zéro)
    std::uint64_t clipCount(int channel) const;
    float takeVoicePeak(int voice);
    std::uint64_t underruns(int voice) const;
    std::uint64_t droppedEvents() const { return m_droppedEvents.load(std::memory_order_relaxed); }

private:
    enum class State : std::uint8_t { Idle, Ready, Waiting, Playing, Pausing, Paused, Resuming, Stopping, HandingOff };

    struct Ramp {
        float value = 1.0f, target = 1.0f, step = 0.0f;
        std::uint32_t remaining = 0;
        void set(float to, std::uint32_t frames);
        float next();
        void skip(std::uint32_t frames); // avance de « frames » trames sans rien produire
    };

    struct Voice {
        State state = State::Idle;
        SpscRing* ring = nullptr;
        const std::atomic<bool>* endOfStream = nullptr;
        int sourceChannels = 0;
        std::vector<float> matrix; // kMaxChannels × kMaxChannels, préalloué
        std::uint64_t startFrame = 0;
        Ramp level, balance;
        Ramp handoff; // gain de saut (1 hors saut) : baisse de la voix qui cède, montée de celle qui reprend
        // Fondu en cours (entrée, sortie, pause, reprise) : t de 0 à 1 sur « fadeFrames ».
        std::uint32_t fadeFrames = 0, fadePos = 0;
        FadeCurve fadeCurve = FadeCurve::Linear;
        bool fadingOut = false;
        float fadeFrom = 0.0f;     // gain au début du fondu en cours
        float currentFade = 1.0f;  // dernier gain de fondu appliqué
        std::vector<float> scratch; // maxFramesPerRender × kMaxChannels, préalloué
        std::atomic<float> peak{0.0f};
        std::atomic<std::uint64_t> underruns{0};
    };

    void apply(const MixerCommand& c, std::uint64_t bufferStart);
    void pushEvent(MixerEvent::Type type, int voice, std::uint64_t frame);
    void mixVoice(Voice& v, int index, float* out, std::uint32_t frames, std::uint64_t bufferStart);
    float envelope(Voice& v);
    void beginFade(Voice& v, std::uint32_t frames, FadeCurve curve, bool out);
    void handOver(Voice& from, int fromIndex, Voice& to, int toIndex, std::uint32_t frames, std::uint64_t bufferStart);

    Config m_config;
    std::vector<std::unique_ptr<Voice>> m_voices;
    std::unique_ptr<std::atomic<bool>[]> m_allocated;
    SpscQueue<MixerCommand> m_commands;
    SpscQueue<MixerEvent> m_events;
    Ramp m_master;
    std::atomic<std::uint64_t> m_position{0};
    std::array<std::atomic<float>, kMaxChannels> m_outputPeaks{};
    std::array<std::atomic<std::uint64_t>, kMaxChannels> m_clips{};
    std::atomic<std::uint64_t> m_droppedEvents{0};
    std::uint32_t m_pauseFadeFrames;
    bool m_holding = false;                // temps réel seulement
    std::vector<MixerCommand> m_held;      // préalloué (queueCapacity)
};

} // namespace cueba::audio
