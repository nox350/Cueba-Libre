#include "Mixer.h"

#include <algorithm>
#include <cmath>

namespace cueba::audio {

float fadeInGain(FadeCurve curve, float t)
{
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    switch (curve) {
    case FadeCurve::Linear: return t;
    case FadeCurve::EqualPower: return std::sin(t * 1.57079632679f);
    case FadeCurve::SCurve: return t * t * (3.0f - 2.0f * t);
    }
    return t;
}

void Mixer::Ramp::set(float to, std::uint32_t frames)
{
    target = to;
    if (frames == 0) {
        value = to;
        remaining = 0;
        step = 0.0f;
    } else {
        remaining = frames;
        step = (to - value) / static_cast<float>(frames);
    }
}

float Mixer::Ramp::next()
{
    if (remaining > 0) {
        value += step;
        if (--remaining == 0)
            value = target;
    }
    return value;
}

Mixer::Mixer(const Config& config)
    : m_config(config),
      m_allocated(new std::atomic<bool>[static_cast<size_t>(config.maxVoices)]),
      m_commands(static_cast<size_t>(config.queueCapacity)),
      m_events(static_cast<size_t>(config.queueCapacity)),
      m_pauseFadeFrames(static_cast<std::uint32_t>(std::lround(kPauseFadeSeconds * config.sampleRate)))
{
    for (int i = 0; i < config.maxVoices; ++i)
        m_allocated[static_cast<size_t>(i)].store(false);
    m_voices.reserve(static_cast<size_t>(config.maxVoices));
    for (int i = 0; i < config.maxVoices; ++i) {
        auto v = std::make_unique<Voice>();
        v->matrix.assign(static_cast<size_t>(kMaxChannels * kMaxChannels), 0.0f);
        v->scratch.assign(static_cast<size_t>(config.maxFramesPerRender) * kMaxChannels, 0.0f);
        m_voices.push_back(std::move(v));
    }
}

int Mixer::allocateVoice()
{
    for (int i = 0; i < m_config.maxVoices; ++i) {
        bool expected = false;
        if (m_allocated[static_cast<size_t>(i)].compare_exchange_strong(expected, true))
            return i;
    }
    return -1;
}

void Mixer::releaseVoice(int voice)
{
    if (voice >= 0 && voice < m_config.maxVoices)
        m_allocated[static_cast<size_t>(voice)].store(false);
}

float Mixer::takeOutputPeak(int channel)
{
    return channel >= 0 && channel < kMaxChannels ? m_outputPeaks[static_cast<size_t>(channel)].exchange(0.0f) : 0.0f;
}

std::uint64_t Mixer::clipCount(int channel) const
{
    return channel >= 0 && channel < kMaxChannels ? m_clips[static_cast<size_t>(channel)].load() : 0;
}

float Mixer::takeVoicePeak(int voice)
{
    return voice >= 0 && voice < m_config.maxVoices ? m_voices[static_cast<size_t>(voice)]->peak.exchange(0.0f) : 0.0f;
}

std::uint64_t Mixer::underruns(int voice) const
{
    return voice >= 0 && voice < m_config.maxVoices ? m_voices[static_cast<size_t>(voice)]->underruns.load() : 0;
}

void Mixer::pushEvent(MixerEvent::Type type, int voice, std::uint64_t frame)
{
    MixerEvent e;
    e.type = type;
    e.voice = voice;
    e.frame = frame;
    if (!m_events.push(e))
        m_droppedEvents.fetch_add(1, std::memory_order_relaxed);
}

void Mixer::apply(const MixerCommand& c, std::uint64_t bufferStart)
{
    if (c.type == MixerCommand::Type::Master) {
        m_master.set(c.gain, c.frames);
        return;
    }
    if (c.type == MixerCommand::Type::StopAll) {
        for (int i = 0; i < m_config.maxVoices; ++i) {
            MixerCommand stop = c;
            stop.type = MixerCommand::Type::Stop;
            stop.voice = i;
            apply(stop, bufferStart);
        }
        return;
    }
    if (c.voice < 0 || c.voice >= m_config.maxVoices)
        return;
    Voice& v = *m_voices[static_cast<size_t>(c.voice)];
    const int outCh = m_config.outputChannels;
    switch (c.type) {
    case MixerCommand::Type::Setup:
        v.state = State::Ready;
        v.ring = c.ring;
        v.endOfStream = c.endOfStream;
        v.sourceChannels = std::clamp(c.sourceChannels, 1, kMaxChannels);
        // Routage par défaut : canal source n → canal de sortie n (une source mono va partout).
        std::fill(v.matrix.begin(), v.matrix.end(), 0.0f);
        for (int s = 0; s < v.sourceChannels; ++s)
            for (int o = 0; o < outCh; ++o)
                if (v.sourceChannels == 1 || s == o)
                    v.matrix[static_cast<size_t>(s * kMaxChannels + o)] = 1.0f;
        v.level.set(1.0f, 0);
        v.balance.set(0.0f, 0);
        v.fadeFrames = v.fadePos = 0;
        v.fadingOut = false;
        v.currentFade = 1.0f;
        v.peak.store(0.0f);
        v.underruns.store(0);
        break;
    case MixerCommand::Type::Routing:
        if (c.matrix)
            for (int s = 0; s < v.sourceChannels; ++s)
                for (int o = 0; o < outCh; ++o)
                    v.matrix[static_cast<size_t>(s * kMaxChannels + o)] = c.matrix[s * outCh + o];
        break;
    case MixerCommand::Type::Start:
        if (v.state == State::Ready) {
            v.startFrame = c.frame;
            v.currentFade = 0.0f;
            beginFade(v, c.frames, c.curve, false);
            v.state = State::Waiting;
        }
        break;
    case MixerCommand::Type::Stop:
        if (v.state == State::Idle)
            break;
        if (c.frames == 0 || v.state == State::Ready || v.state == State::Waiting || v.state == State::Paused) {
            v.state = State::Idle;
            pushEvent(MixerEvent::Type::Stopped, c.voice, bufferStart);
        } else {
            beginFade(v, c.frames, c.curve, true);
            v.state = State::Stopping;
        }
        break;
    case MixerCommand::Type::Pause:
        if (v.state == State::Playing || v.state == State::Resuming) {
            beginFade(v, m_pauseFadeFrames, FadeCurve::Linear, true);
            v.state = State::Pausing;
        }
        break;
    case MixerCommand::Type::Resume:
        if (v.state == State::Paused || v.state == State::Pausing) {
            if (v.state == State::Paused)
                v.currentFade = 0.0f;
            beginFade(v, m_pauseFadeFrames, FadeCurve::Linear, false);
            v.state = State::Resuming;
        }
        break;
    case MixerCommand::Type::Level: v.level.set(c.gain, c.frames); break;
    case MixerCommand::Type::Balance: v.balance.set(std::clamp(c.gain, -1.0f, 1.0f), c.frames); break;
    default: break;
    }
}

// Début d'un fondu : il part du gain réellement atteint (aucun saut, même si un autre fondu
// était en cours), vers 0 (sortie) ou 1 (entrée).
void Mixer::beginFade(Voice& v, std::uint32_t frames, FadeCurve curve, bool out)
{
    v.fadeFrom = v.currentFade;
    v.fadeFrames = frames;
    v.fadePos = 0;
    v.fadeCurve = curve;
    v.fadingOut = out;
    if (frames == 0)
        v.currentFade = out ? 0.0f : 1.0f;
}

// Gain de fondu de la trame courante, puis avance d'une trame.
float Mixer::envelope(Voice& v)
{
    if (v.fadeFrames == 0)
        return v.currentFade;
    const float t = static_cast<float>(v.fadePos) / static_cast<float>(v.fadeFrames);
    const float g = v.fadingOut ? v.fadeFrom * fadeInGain(v.fadeCurve, 1.0f - t)
                                : v.fadeFrom + (1.0f - v.fadeFrom) * fadeInGain(v.fadeCurve, t);
    if (v.fadePos < v.fadeFrames)
        ++v.fadePos;
    v.currentFade = g;
    return g;
}

void Mixer::mixVoice(Voice& v, int index, float* out, std::uint32_t frames, std::uint64_t bufferStart)
{
    if (v.state == State::Idle || v.state == State::Ready || v.state == State::Paused)
        return;
    std::uint32_t offset = 0;
    if (v.state == State::Waiting) {
        if (v.startFrame >= bufferStart + frames)
            return;
        offset = v.startFrame > bufferStart ? static_cast<std::uint32_t>(v.startFrame - bufferStart) : 0;
        v.state = State::Playing;
        pushEvent(MixerEvent::Type::Started, index, bufferStart + offset);
    }
    const int src = v.sourceChannels;
    const int outCh = m_config.outputChannels;
    std::uint32_t want = frames - offset;
    // Pendant un fondu de sortie (pause, arrêt), on ne lit pas au-delà de sa fin : les
    // échantillons suivants restent dans l'anneau (reprise exacte après une pause).
    const bool closing = v.state == State::Pausing || v.state == State::Stopping;
    if (closing)
        want = std::min(want, v.fadeFrames - v.fadePos);
    const size_t got = v.ring ? v.ring->read(v.scratch.data(), static_cast<size_t>(want) * static_cast<size_t>(src)) : 0;
    const auto gotFrames = static_cast<std::uint32_t>(got / static_cast<size_t>(src));
    float peak = 0.0f;
    for (std::uint32_t f = 0; f < gotFrames; ++f) {
        const float g = v.level.next() * envelope(v);
        const float b = v.balance.next();
        const float left = b > 0.0f ? 1.0f - b : 1.0f;
        const float right = b < 0.0f ? 1.0f + b : 1.0f;
        float* frame = out + static_cast<size_t>(offset + f) * static_cast<size_t>(outCh);
        const float* in = v.scratch.data() + static_cast<size_t>(f) * static_cast<size_t>(src);
        for (int s = 0; s < src; ++s) {
            float x = in[s] * g;
            if (src >= 2)
                x *= s == 0 ? left : (s == 1 ? right : 1.0f);
            const float ax = std::fabs(x);
            peak = ax > peak ? ax : peak;
            const float* row = v.matrix.data() + static_cast<size_t>(s * kMaxChannels);
            for (int o = 0; o < outCh; ++o)
                frame[o] += x * row[o];
        }
        // Fin d'un fondu de reprise : lecture normale.
        if (v.state == State::Resuming && v.fadePos >= v.fadeFrames) {
            v.fadeFrames = 0;
            v.currentFade = 1.0f;
            v.state = State::Playing;
            pushEvent(MixerEvent::Type::Resumed, index, bufferStart + offset + f + 1);
        } else if (v.state == State::Playing && v.fadeFrames > 0 && !v.fadingOut && v.fadePos >= v.fadeFrames) {
            v.fadeFrames = 0; // fondu d'entrée terminé
            v.currentFade = 1.0f;
        }
    }
    if (peak > v.peak.load(std::memory_order_relaxed))
        v.peak.store(peak, std::memory_order_relaxed);
    const std::uint64_t endFrame = bufferStart + offset + gotFrames;
    if (closing && v.fadePos >= v.fadeFrames) {
        if (v.state == State::Pausing) {
            v.state = State::Paused;
            pushEvent(MixerEvent::Type::Paused, index, endFrame);
        } else {
            v.state = State::Idle;
            pushEvent(MixerEvent::Type::Stopped, index, endFrame);
        }
        return;
    }
    const bool finished = v.endOfStream && v.endOfStream->load(std::memory_order_acquire) && v.ring->readable() == 0;
    if (finished) {
        v.state = State::Idle;
        pushEvent(MixerEvent::Type::Ended, index, endFrame);
    } else if (gotFrames < want) {
        v.underruns.fetch_add(1, std::memory_order_relaxed); // silence : le décodage n'a pas suivi
    }
}

void Mixer::render(float* out, std::uint32_t frames) noexcept
{
    const std::uint64_t bufferStart = m_position.load(std::memory_order_relaxed);
    frames = std::min(frames, static_cast<std::uint32_t>(m_config.maxFramesPerRender));
    MixerCommand c;
    while (m_commands.pop(c))
        apply(c, bufferStart);
    const int outCh = m_config.outputChannels;
    std::fill(out, out + static_cast<size_t>(frames) * static_cast<size_t>(outCh), 0.0f);
    for (int i = 0; i < m_config.maxVoices; ++i)
        mixVoice(*m_voices[static_cast<size_t>(i)], i, out, frames, bufferStart);
    float peaks[kMaxChannels] = {};
    std::uint64_t clips[kMaxChannels] = {};
    for (std::uint32_t f = 0; f < frames; ++f) {
        const float g = m_master.next();
        float* frame = out + static_cast<size_t>(f) * static_cast<size_t>(outCh);
        for (int o = 0; o < outCh; ++o) {
            const float x = frame[o] * g;
            frame[o] = x;
            const float ax = std::fabs(x);
            peaks[o] = ax > peaks[o] ? ax : peaks[o];
            clips[o] += ax > 1.0f ? 1 : 0;
        }
    }
    for (int o = 0; o < outCh; ++o) {
        auto& p = m_outputPeaks[static_cast<size_t>(o)];
        if (peaks[o] > p.load(std::memory_order_relaxed))
            p.store(peaks[o], std::memory_order_relaxed);
        if (clips[o])
            m_clips[static_cast<size_t>(o)].fetch_add(clips[o], std::memory_order_relaxed);
    }
    m_position.store(bufferStart + frames, std::memory_order_release);
}

} // namespace cueba::audio
