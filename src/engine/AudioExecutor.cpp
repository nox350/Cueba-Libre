#include "engine/AudioExecutor.h"
#include "log/Log.h"

namespace cueba {

namespace {

QString outputLabel(const Project& p, AudioOutputDefId id)
{
    const AudioOutputDef* o = p.findAudioOutput(id);
    return o ? o->name : QStringLiteral("(aucune)");
}


FadeShape toShape(AudioFadeShape s)
{
    switch (s) {
    case AudioFadeShape::Linear: return FadeShape::Linear;
    case AudioFadeShape::EqualPower: return FadeShape::EqualPower;
    case AudioFadeShape::SCurve: return FadeShape::SCurve;
    }
    return FadeShape::EqualPower;
}

class AudioRun final : public ICueRun {
public:
    AudioRun(RunContext& c, const AudioExecutor& e) : m_c(c), m_e(e) {}

    ~AudioRun() override
    {
        // STOP, Tout arrêter, arrêt d'un parent : fondu de sortie de la cue (immédiat s'il est
        // nul). Le fondu continue dans le moteur audio après la fin de la cue.
        if (m_instance && !m_done)
            m_instance->stop(StopMode::Fade, Duration(0));
    }

    void start() override
    {
        IAudioEngine* audio = m_e.audio();
        if (!audio) {
            m_c.fail(QStringLiteral("Moteur audio indisponible : aucune cue Audio ne peut jouer (PipeWire absent ?)."));
            return;
        }
        const auto* params = m_c.cue().paramsAs<AudioParams>();
        if (!params) {
            m_c.fail(QStringLiteral("Paramètres de cue Audio illisibles."));
            return;
        }
        m_instance = m_e.takePrepared(m_c.cue());
        if (!m_instance) {
            auto created = audio->createInstance(audioSpecFor(m_c.cue(), *params));
            if (!created.ok()) {
                // Le moteur ne connaît que l'identifiant : le message nomme la sortie.
                m_c.fail(created.error().code == ErrorCode::NotFound
                             ? QStringLiteral("Sortie « %1 » non reliée sur cette machine : rien n'a été joué.")
                                   .arg(outputLabel(m_c.project(), params->output))
                             : created.error().message);
                return;
            }
            m_instance = std::move(created).value();
        }
        if (auto r = m_instance->start(m_c.now()); !r.ok()) {
            m_done = true;
            m_c.fail(r.error().message);
            return;
        }
        // Réglages réellement joués, pour relire le journal après coup (P3-1).
        qCInfo(lcEngine).noquote() << QStringLiteral("Cue « %1 » : lecture de « %2 », lectures %3, niveau %4 dB, sortie « %5 »")
                                          .arg(cueLabel(m_c.cue()), mediaPath(m_c.cue()),
                                               params->loop.count == 0 ? QStringLiteral("∞") : QString::number(params->loop.count),
                                               QString::number(params->levelDb, 'f', 1),
                                               outputLabel(m_c.project(), params->output));
        poll();
    }

    void pause() override
    {
        if (m_instance)
            m_instance->pause();
    }
    void resume() override
    {
        if (m_instance)
            m_instance->resume();
    }

private:
    // Relevé périodique de l'état réel de la lecture (les tâches sont suspendues en pause).
    void poll()
    {
        const PlaybackSnapshot s = m_instance->snapshot();
        switch (s.state) {
        case PlaybackState::Ended:
            m_done = true;
            m_c.finish();
            return;
        case PlaybackState::Error:
            m_done = true;
            m_c.fail(s.error ? s.error->message : QStringLiteral("Erreur de lecture audio."));
            return;
        case PlaybackState::Stopped:
            m_done = true; // arrêtée par le moteur audio (PANIC) : la cue s'arrête aussi
            m_c.interrupt();
            return;
        default: m_c.schedule(AudioExecutor::kPollInterval, [this] { poll(); }); return;
        }
    }

    RunContext& m_c;
    const AudioExecutor& m_e;
    std::unique_ptr<IPlaybackInstance> m_instance;
    bool m_done = false;
};

} // namespace

AudioSourceSpec audioSpecFor(const Cue& cue, const AudioParams& p)
{
    AudioSourceSpec s;
    s.cue = cue.id();
    s.media.absolutePath = mediaPath(cue);
    s.in = MediaTime(p.in.count());
    if (p.out)
        s.out = MediaTime(p.out->count());
    s.loop.count = p.loop.count;
    // Sortie logique par identifiant ; jamais de repli vers une autre sortie (6c).
    s.output = AudioOutputId{p.output.isNull() ? QString() : p.output.toString()};
    for (const AudioRoute& r : p.routing) // canaux numérotés à partir de 1 dans le modèle
        s.routing.push_back({r.from - 1, s.output, r.to - 1, r.gainDb});
    s.levelDb = p.levelDb;
    s.balance = p.balance;
    s.fadeIn = p.fadeIn;
    s.fadeOut = p.fadeOut;
    s.fadeShape = toShape(p.fadeShape);
    return s;
}

std::unique_ptr<ICueRun> AudioExecutor::createRun(RunContext& context) const
{
    return std::make_unique<AudioRun>(context, *this);
}

void AudioExecutor::prepare(const Cue& cue, const Project&) const
{
    const auto* params = cue.paramsAs<AudioParams>();
    if (!m_audio || !params || mediaPath(cue).isEmpty())
        return;
    for (const Prepared& p : m_prepared)
        if (p.cue == cue.id() && p.params == *params && p.instance->snapshot().state == PlaybackState::Ready)
            return; // déjà prête
    std::erase_if(m_prepared, [&](const Prepared& p) { return p.cue == cue.id(); });
    auto created = m_audio->createInstance(audioSpecFor(cue, *params));
    if (!created.ok() || !created.value()->load().ok())
        return; // l'erreur sera signalée au GO, avec son message
    m_prepared.push_back({cue.id(), *params, std::move(created).value()});
    if (m_prepared.size() > kMaxPrepared)
        m_prepared.erase(m_prepared.begin());
}

std::unique_ptr<IPlaybackInstance> AudioExecutor::takePrepared(const Cue& cue) const
{
    const auto* params = cue.paramsAs<AudioParams>();
    for (auto it = m_prepared.begin(); it != m_prepared.end(); ++it)
        if (it->cue == cue.id()) {
            std::unique_ptr<IPlaybackInstance> instance;
            // Paramètres changés, ou instance qui n'est plus prête (sortie perdue pendant
            // l'attente, P3-1) : elle est abandonnée, la cue en crée une neuve.
            if (params && it->params == *params && it->instance->snapshot().state == PlaybackState::Ready)
                instance = std::move(it->instance);
            m_prepared.erase(it);
            return instance;
        }
    return nullptr;
}

void AudioExecutor::panic() const
{
    m_prepared.clear();
    if (m_audio)
        m_audio->panic(Duration(0));
}

} // namespace cueba
