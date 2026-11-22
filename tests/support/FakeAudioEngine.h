#pragma once

// Moteur audio de test : enregistre les appels ; l'état de lecture est piloté par le test.
// N'existe que dans les tests, jamais dans l'application, et n'est jamais présenté comme un
// périphérique réel.

#include "media_api/IAudioEngine.h"

#include <memory>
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
    bool destroyed = false;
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
        m_p->state = PlaybackState::Running;
        return {};
    }
    void pause() override { ++m_p->pauses; }
    void resume() override { ++m_p->resumes; }
    void stop(StopMode mode, Duration fade) override { m_p->stops.emplace_back(mode, fade); }
    Result<void> seek(MediaTime) override { return {}; }
    void setLevel(double, Duration) override {}
    void setLoop(PlaybackLoop) override {}
    PlaybackSnapshot snapshot() const override
    {
        PlaybackSnapshot s;
        s.state = m_p->state;
        s.error = m_p->error;
        return s;
    }

private:
    std::shared_ptr<Played> m_p;
};

class FakeAudio final : public IAudioEngine {
public:
    std::vector<std::shared_ptr<Played>> played;
    std::vector<AudioDeviceInfo> deviceList; // ce que devices() renvoie
    std::vector<AudioPatch> patches;         // patchs reçus
    std::optional<Error> refuse;
    std::vector<Duration> panics;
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
        played.push_back(p);
        return std::unique_ptr<IPlaybackInstance>(std::make_unique<FakeInstance>(p));
    }
    void setMasterLevel(double) override {}
    void panic(Duration fade) override { panics.push_back(fade); }
    AudioDiagnostics diagnostics() const override { return {}; }
};

} // namespace cueba::test
