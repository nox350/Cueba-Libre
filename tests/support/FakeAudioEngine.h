#pragma once

// Moteur audio de test : enregistre les appels ; l'état de lecture est piloté par le test.
// N'existe que dans les tests, jamais dans l'application, et n'est jamais présenté comme un
// périphérique réel.

#include "media_api/IAudioEngine.h"

#include <atomic>
#include <memory>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

namespace cueba::test {

struct Played {
    AudioSourceSpec spec;
    PlaybackState state = PlaybackState::Unloaded;
    std::optional<Error> error;
    ClockTime startedAt{};
    int loads = 0, starts = 0, pauses = 0, resumes = 0;
    std::vector<std::pair<StopMode, Duration>> stops;
    std::atomic<bool> destroyed{false};
    // Position dans la passe et passe jouée, pilotées par le test (registre active()).
    std::atomic<std::int64_t> positionUs{0};
    std::atomic<int> loopIndex{0};
    std::vector<MediaTime> seeks;     // déplacements demandés (étape 6b)
    std::optional<Error> refuseSeek;  // refus à renvoyer au prochain déplacement
    const int* groupDepth = nullptr;  // FakeAudio::groupDepth
    int startDepth = -1;              // profondeur des ordres groupés au start()
};

class FakeInstance final : public IPlaybackInstance {
public:
    explicit FakeInstance(std::shared_ptr<Played> p) : m_p(std::move(p)) {}
    ~FakeInstance() override { m_p->destroyed = true; }
    InstanceId id() const override { return 1; }
    Result<void> load() override
    {
        ++m_p->loads;
        if (m_p->state == PlaybackState::Unloaded)
            m_p->state = PlaybackState::Ready;
        return {};
    }
    Result<void> start(ClockTime at) override
    {
        // Comme le vrai moteur : seule une instance prête (ou non chargée) démarre.
        if (m_p->state == PlaybackState::Error)
            return m_p->error.value_or(Error{ErrorCode::IoError, QStringLiteral("échec")});
        if (m_p->state != PlaybackState::Unloaded && m_p->state != PlaybackState::Ready)
            return Error{ErrorCode::InvalidState, QStringLiteral("La lecture a déjà commencé.")};
        ++m_p->starts;
        m_p->startedAt = at;
        m_p->startDepth = m_p->groupDepth ? *m_p->groupDepth : -1;
        m_p->state = PlaybackState::Running;
        return {};
    }
    void pause() override
    {
        ++m_p->pauses;
        if (m_p->state == PlaybackState::Running) // comme le vrai moteur
            m_p->state = PlaybackState::Paused;
    }
    void resume() override
    {
        ++m_p->resumes;
        if (m_p->state == PlaybackState::Paused)
            m_p->state = PlaybackState::Running;
    }
    void stop(StopMode mode, Duration fade) override { m_p->stops.emplace_back(mode, fade); }
    Result<void> seek(MediaTime position) override
    {
        if (m_p->refuseSeek)
            return *std::exchange(m_p->refuseSeek, std::nullopt);
        m_p->seeks.push_back(position);
        m_p->positionUs = position.count();
        return {};
    }
    void setLevel(double, Duration) override {}
    void setLoop(PlaybackLoop) override {}
    PlaybackSnapshot snapshot() const override
    {
        PlaybackSnapshot s;
        s.state = m_p->state;
        s.error = m_p->error;
        s.position = MediaTime(m_p->positionUs.load());
        s.loopIndex = m_p->loopIndex.load();
        return s;
    }

private:
    std::shared_ptr<Played> m_p;
};

class FakeAudio final : public IAudioEngine, public IPlaybackRegistry, public IAudioMeters {
public:
    mutable std::mutex mutex; // createInstance (thread du moteur) contre active() (interface)
    std::vector<std::shared_ptr<Played>> played;
    std::vector<AudioDeviceInfo> deviceList; // ce que devices() renvoie
    std::vector<AudioPatch> patches;         // patchs reçus
    std::optional<Error> refuse;
    std::vector<Duration> panics;
    int groupDepth = 0;  // ordres groupés en cours (imbrication)
    int groupsEnded = 0; // groupes refermés (niveau extérieur)
    void beginStartGroup() override { ++groupDepth; }
    std::map<QString, Duration> latencyCorrections;
    void setLatencyCorrection(const QString& deviceId, Duration correction) override { latencyCorrections[deviceId] = correction; }
    void endStartGroup() override
    {
        if (--groupDepth == 0)
            ++groupsEnded;
    }
    std::vector<AudioDeviceInfo> devices() const override { return deviceList; }
    Result<void> applyPatch(const AudioPatch& patch) override
    {
        patches.push_back(patch);
        return {};
    }
    Result<std::unique_ptr<IPlaybackInstance>> createInstance(const AudioSourceSpec& spec) override
    {
        if (refuse)
            return *refuse;
        auto p = std::make_shared<Played>();
        p->spec = spec;
        p->groupDepth = &groupDepth;
        std::lock_guard lock(mutex);
        played.push_back(p);
        return std::unique_ptr<IPlaybackInstance>(std::make_unique<FakeInstance>(p));
    }
    void setMasterLevel(double) override {}
    void panic(Duration fade) override { panics.push_back(fade); }
    AudioDiagnostics diagnostics() const override { return {}; }

    // Registre : instances vivantes, avec la position pilotée par le test.
    std::vector<PlaybackSnapshot> active() const override
    {
        std::lock_guard lock(mutex);
        std::vector<PlaybackSnapshot> list;
        InstanceId id = 0;
        for (const auto& p : played) {
            ++id;
            if (p->destroyed)
                continue;
            PlaybackSnapshot s;
            s.id = id;
            s.cue = p->spec.cue;
            s.state = p->state;
            s.position = MediaTime(p->positionUs.load());
            s.loopIndex = p->loopIndex.load();
            list.push_back(s);
        }
        return list;
    }
    IPlaybackInstance* find(InstanceId) override { return nullptr; }

    // Vumètres pilotés par le test : renvoyés tels quels, puis crêtes remises à zéro (comme le
    // vrai moteur ; les compteurs d'écrêtage ne décroissent jamais).
    AudioMeters meters;
    AudioMeters takeMeters() override
    {
        std::lock_guard lock(mutex);
        AudioMeters m = meters;
        for (auto& o : meters.outputs)
            for (auto& c : o.channels)
                c.peak = 0.0f;
        for (auto& c : meters.cues)
            c.meter.peak = 0.0f;
        return m;
    }
    Subscription subscribe(std::function<void(const PlaybackEvent&)>) override { return {}; }
};

} // namespace cueba::test
