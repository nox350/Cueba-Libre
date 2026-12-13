#include "AudioEngine.h"

#include "SourceReader.h"
#include "core/ClockText.h"
#include "log/Log.h"
#include "rt/ClockFilter.h"
#include "rt/Mixer.h"

#include <QDebug>
#include <QFileInfo>
#include <QStringList>

#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cmath>
#include <deque>
#include <limits>
#include <map>
#include <mutex>
#include <thread>

namespace cueba::audio {

namespace {

FadeCurve toCurve(FadeShape s)
{
    switch (s) {
    case FadeShape::Linear: return FadeCurve::Linear;
    case FadeShape::EqualPower: return FadeCurve::EqualPower;
    case FadeShape::SCurve: return FadeCurve::SCurve;
    }
    return FadeCurve::EqualPower;
}

} // namespace

// ---- Sortie ouverte -------------------------------------------------------------------------

struct OutputDevice {
    QString id;
    QString description; // nom lisible, relevé à l'ouverture (sinon celui du patch, sinon l'identifiant)
    QString patchName;   // dernier nom connu, donné par le patch (sortie absente : K42)
    int channels = 2;
    // Mixeur courant. Remplacé (neuf) à chaque réouverture après une perte : aucune ancienne voix
    // ne peut repartir d'elle-même. Les instances gardent le mixeur sur lequel elles jouent.
    std::shared_ptr<Mixer> mixer;
    int handle = -1;
    bool lost = false;
    StreamStatus status;
    // Couple (trame, instant d'horloge) relevé au début de chaque rendu, publié sans verrou.
    std::atomic<std::uint64_t> seq{0};
    std::atomic<std::uint64_t> pairFrame{0};
    std::atomic<std::int64_t> pairTimeUs{0};
    std::atomic<std::uint64_t> renders{0};
    // Synchronisation entre cartes : horloge filtrée (écrite par le temps réel seulement), publiée
    // champ par champ sous le compteur « clockSeq » (impair : écriture en cours).
    ClockFilter filter;
    std::atomic<std::uint64_t> clockSeq{0};
    std::atomic<bool> clockValid{false}, clockSettled{false};
    std::atomic<std::uint64_t> clockFrame{0};
    std::atomic<double> clockTimeUs{0.0}, clockUsPerFrame{0.0}, clockNominal{0.0};
    // Retard entre le début d'un rendu et la sortie de sa première trame : annoncé par le système
    // (−1 : inconnu), et correction réglée par l'utilisateur pour cette carte.
    std::atomic<std::int64_t> reportedLatencyUs{-1};
    std::atomic<std::int64_t> correctionUs{0};
    std::int64_t latencyUs() const
    {
        return std::max<std::int64_t>(reportedLatencyUs.load(), 0) + correctionUs.load();
    }
    ClockFilter::State clockState() const
    {
        ClockFilter::State st;
        for (int tries = 0; tries < 100; ++tries) {
            const std::uint64_t a = clockSeq.load(std::memory_order_acquire);
            if (a & 1)
                continue;
            st.valid = clockValid.load(std::memory_order_relaxed);
            st.settled = clockSettled.load(std::memory_order_relaxed);
            st.frame = clockFrame.load(std::memory_order_relaxed);
            st.timeUs = clockTimeUs.load(std::memory_order_relaxed);
            st.usPerFrame = clockUsPerFrame.load(std::memory_order_relaxed);
            st.nominalUsPerFrame = clockNominal.load(std::memory_order_relaxed);
            if (clockSeq.load(std::memory_order_acquire) == a)
                return st;
        }
        return {}; // jamais vu : invalide, l'appelant se rabat sur la paire brute
    }
    // Vumètres : crête depuis la dernière lecture et écrêtages cumulés, par canal. Relevés par le
    // thread de contrôle sur le mixeur (jamais par le temps réel), lus par l'interface.
    std::array<std::atomic<float>, kMaxChannels> meterPeak{};
    std::array<std::atomic<std::uint64_t>, kMaxChannels> meterClips{};
    std::array<std::uint64_t, kMaxChannels> lastClip{}; // thread de contrôle ; remis à zéro avec un mixeur neuf
    // Mesures réelles (étape 8, P2 et N11), remises à zéro à chaque ouverture. Écrites par le temps
    // réel sans verrou (atomiques), lues par le thread de contrôle et l'interface.
    std::atomic<std::uint64_t> lateRenders{0};
    std::atomic<std::int64_t> maxRenderUs{0};
    std::atomic<std::uint64_t> voiceUnderruns{0}; // thread de contrôle
    std::atomic<std::uint64_t> firstFrame{0};
    std::atomic<std::int64_t> firstTimeUs{0};     // 0 : aucun rendu encore

    struct Renderer final : IRenderer {
        OutputDevice* device = nullptr;
        const IClock* clock = nullptr;
        Mixer* mixer = nullptr; // fixé avant l'ouverture du flux
        int rate = 48000;
        std::int64_t lastUs = 0; // temps réel seulement
        std::int64_t systemPeriodUs = 0; // fixé avant le premier rendu (setSystemPeriod)
        void setSystemPeriod(std::chrono::microseconds period) noexcept override
        {
            systemPeriodUs = period.count();
            lastUs = 0; // nouveau flux : pas d'écart avec le dernier appel de l'ancien
        }
        void render(float* out, std::uint32_t frames) noexcept override
        {
            const std::int64_t t = std::chrono::duration_cast<std::chrono::microseconds>(clock->now().time_since_epoch()).count();
            const std::uint64_t frame = mixer->framePosition();
            device->seq.fetch_add(1, std::memory_order_release);
            device->pairFrame.store(frame, std::memory_order_relaxed);
            device->pairTimeUs.store(t, std::memory_order_relaxed);
            device->seq.fetch_add(1, std::memory_order_release);
            device->filter.update(frame, t);
            const ClockFilter::State st = device->filter.state();
            device->clockSeq.fetch_add(1, std::memory_order_release);
            device->clockValid.store(st.valid, std::memory_order_relaxed);
            device->clockSettled.store(st.settled, std::memory_order_relaxed);
            device->clockFrame.store(st.frame, std::memory_order_relaxed);
            device->clockTimeUs.store(st.timeUs, std::memory_order_relaxed);
            device->clockUsPerFrame.store(st.usPerFrame, std::memory_order_relaxed);
            device->clockNominal.store(st.nominalUsPerFrame, std::memory_order_relaxed);
            device->clockSeq.fetch_add(1, std::memory_order_release);
            // Mesures (sans allocation ni verrou) : appel en retard, première paire trame/instant.
            // En retard : plus de 1,5 période après le précédent, la période étant la plus longue
            // des deux, celle de l'appel ou celle du système (K40 : WASAPI appelle par rafales).
            const std::int64_t periodUs = std::max(static_cast<std::int64_t>(frames) * 1000000 / rate, systemPeriodUs);
            if (lastUs != 0 && t - lastUs > periodUs + periodUs / 2)
                device->lateRenders.fetch_add(1, std::memory_order_relaxed);
            lastUs = t;
            if (device->firstTimeUs.load(std::memory_order_relaxed) == 0) {
                device->firstFrame.store(frame, std::memory_order_relaxed);
                device->firstTimeUs.store(t, std::memory_order_release);
            }
            mixer->render(out, frames);
            device->renders.fetch_add(1, std::memory_order_relaxed);
            const std::int64_t took = std::chrono::duration_cast<std::chrono::microseconds>(clock->now().time_since_epoch()).count() - t;
            if (took > device->maxRenderUs.load(std::memory_order_relaxed))
                device->maxRenderUs.store(took, std::memory_order_relaxed);
        }
    };
    Renderer renderer;

    // Trame du périphérique qui sera jouée à l'instant « at » (même horloge que le moteur de cues).
    std::uint64_t frameAt(ClockTime at, int rate) const
    {
        std::uint64_t frame = 0;
        std::int64_t t = 0;
        for (int tries = 0; tries < 100; ++tries) {
            const std::uint64_t a = seq.load(std::memory_order_acquire);
            if (a & 1)
                continue;
            frame = pairFrame.load(std::memory_order_relaxed);
            t = pairTimeUs.load(std::memory_order_relaxed);
            if (seq.load(std::memory_order_acquire) == a)
                break;
        }
        if (t == 0)
            return mixer->framePosition(); // aucun rendu encore : dès que possible
        const std::int64_t atUs = std::chrono::duration_cast<std::chrono::microseconds>(at.time_since_epoch()).count();
        const std::int64_t delta = (atUs - t) * rate / 1000000;
        return delta <= 0 ? frame : frame + static_cast<std::uint64_t>(delta);
    }
};

// ---- Source chargée ------------------------------------------------------------------------

struct Source {
    InstanceId id = 0;
    AudioSourceSpec spec;
    OutputDevice* device = nullptr;
    std::shared_ptr<Mixer> mixer; // celui de la voix
    int voice = -1; // écrit une fois, sous sourcesMutex (lu par le thread de contrôle sous ce verrou)
    int sourceChannels = 0;
    std::unique_ptr<SourceReader> reader;
    std::unique_ptr<SpscRing> ring;
    std::atomic<bool> endOfStream{false};
    std::vector<float> matrix;       // source × sortie (stable pendant la lecture)
    int outputFirst = 0, outputCount = 0; // canaux du périphérique de la sortie logique (routage par défaut)
    std::vector<float> decodeBuffer; // thread de décodage
    std::atomic<PlaybackState> state{PlaybackState::Unloaded};
    std::atomic<std::int64_t> delivered{0}; // trames écrites dans l'anneau
    // Débuts des passes récentes (copie de SourceReader::passStarts, publiée par le décodage) :
    // l'instantané en déduit la passe réellement jouée et la position dans celle-ci.
    mutable std::mutex passMutex;
    std::vector<std::pair<int, std::int64_t>> passStarts{{0, 0}};
    int publishedLoop = 0; // thread de décodage seulement
    std::atomic<float> meterPeak{0.0f};       // vumètre de la cue (voir OutputDevice::meterPeak)
    std::uint64_t seenUnderruns = 0;          // thread de contrôle : sous-alimentations déjà comptées
    std::uint64_t loggedUnderruns = 0;        // thread de contrôle : déjà dites au journal (K41)
    std::optional<int> underrunLogTick;       // thread de contrôle : tour de la dernière ligne (K41)
    std::atomic<std::uint64_t> meterClips{0}; // relevés où la crête de la voix dépassait 0 dBFS
    std::atomic<bool> decoding{false};      // inscrite auprès du thread de décodage
    std::atomic<bool> voiceDone{false};     // la voix a fini (Ended / Stopped) ou n'existe pas
    std::atomic<bool> retired{false};       // l'instance (le handle) a été détruite
    // Saut (étape 6b) : la source a cédé sa voix à une source neuve (même instance). Ses
    // événements ne concernent plus la cue : ils sont tus.
    std::atomic<bool> handedOff{false};
    // Source née d'un saut : trame du périphérique au moment de la demande (latence au journal,
    // mesurée en trames : le thread de contrôle ne lit pas l'horloge).
    std::optional<std::uint64_t> seekFrame;
    MediaTime seekFrom{0}, seekTo{0};
    std::optional<MediaTime> duration;
    // Synchronisation entre cartes (correction de dérive), décidée au chargement : plusieurs
    // sorties ouvertes. Le reste est au thread de décodage, sauf startedFrame (contrôle).
    bool driftCorrection = false;
    std::atomic<bool> started{false};
    std::atomic<std::uint64_t> startedFrame{0}; // trame du périphérique de la trame 0 de l'anneau
    std::atomic<bool> driftBroken{false};       // pause, sous-alimentation : plus de boucle fermée
    std::deque<std::pair<std::int64_t, double>> nominalAt{{0, 0.0}}; // (trame de l'anneau, trames nominales)
    // Instant d'écoute prévu de la trame 0 de l'anneau (µs) : celui du départ commun quand il a
    // été appliqué (écrit par le thread propriétaire avant le départ), sinon mesuré au premier
    // réglage. NaN : pas encore connu.
    std::atomic<double> plannedHeardUs{std::numeric_limits<double>::quiet_NaN()};
    std::uint64_t nextDriftStep = 0; // trame de la carte du prochain réglage
    std::atomic<double> driftErrorFrames{0.0}; // dernier écart mesuré (journal)
    std::atomic<double> driftRatio{1.0};       // dernier rapport appliqué (journal)
    mutable std::mutex errorMutex;
    std::optional<Error> error;

    void fail(Error e)
    {
        std::lock_guard lock(errorMutex);
        error = std::move(e);
        state = PlaybackState::Error;
    }
};

// ---- Moteur --------------------------------------------------------------------------------

struct AudioEngine::Impl {
    std::unique_ptr<IAudioBackend> backend;
    const IClock& clock;
    Config config;

    mutable std::mutex devicesMutex; // sorties et patch (jamais pris par le temps réel)
    std::map<QString, std::unique_ptr<OutputDevice>> outputs;
    // Sorties remplacées par un nouveau patch : gardées, car des sources peuvent encore les désigner.
    std::vector<std::unique_ptr<OutputDevice>> replacedOutputs;
    AudioPatch patch;
    double masterDb = 0.0;
    std::map<QString, std::int64_t> latencyCorrections; // µs, par identifiant de périphérique (devicesMutex)

    mutable std::mutex sourcesMutex; // liste des sources (contrôle, décodage, propriétaire)
    std::vector<std::shared_ptr<Source>> sources;
    std::atomic<InstanceId> nextId{1};

    std::mutex eventsMutex;
    std::vector<PlaybackEvent> pending;
    std::map<int, std::function<void(const PlaybackEvent&)>> subscribers;
    int nextSubscriber = 1;

    std::atomic<bool> running{true};
    std::thread control, decoder;
    std::atomic<std::thread::id> owner{};

    // Ordres groupés (K47), thread propriétaire seulement : profondeur d'imbrication, mixeurs mis
    // en attente (Hold) à libérer à la fin du groupe, et trame retenue pour chaque (sortie,
    // instant) : deux départs au même instant visent exactement la même trame, même si la paire
    // trame/instant de la sortie a changé entre les deux.
    int startGroupDepth = 0;
    std::vector<std::shared_ptr<Mixer>> heldMixers;
    struct GroupFrame {
        const OutputDevice* device;
        ClockTime at;
        std::uint64_t frame;
        double planned; // instant d'écoute commun (NaN : pas de départ commun)
    };
    std::vector<GroupFrame> groupFrames;
    std::vector<std::pair<ClockTime, double>> groupHeard; // instant d'écoute commun (plusieurs cartes)

    Impl(std::unique_ptr<IAudioBackend> b, const IClock& c, Config cfg) : backend(std::move(b)), clock(c), config(cfg) {}

    void checkOwner()
    {
        std::thread::id expected{};
        const auto self = std::this_thread::get_id();
        if (!owner.compare_exchange_strong(expected, self))
            assert(expected == self && "AudioEngine : un seul thread propriétaire (moteur de cues)");
    }

    // Sortie qui compte pour la synchronisation entre cartes : ouverte, et reliée par le patch
    // actuel. Une carte qui n'est plus dans le patch reste ouverte (ses cues en cours finissent),
    // mais ne retarde plus les départs (Mac réel, 2026-12-13 : sortie déplacée des haut-parleurs
    // vers un casque Bluetooth, chaque GO attendait le casque, 0,22 s, sur une seule carte jouée).
    bool synchronized(const OutputDevice& o) const
    {
        return o.handle >= 0 && !o.lost && o.mixer
               && std::any_of(patch.begin(), patch.end(), [&](const AudioPatchEntry& e) { return e.devicePersistentId == o.id; });
    }

    // Synchronisation entre cartes : active dès que deux cartes du patch au moins sont ouvertes.
    bool multiDevice() const
    {
        std::lock_guard lock(devicesMutex);
        int open = 0;
        for (const auto& [id, o] : outputs)
            if (synchronized(*o))
                ++open;
        return open >= 2;
    }

    // Instant d'écoute commun (µs) des départs prévus à « at » dans ce groupe : assez loin pour
    // que chaque sortie ouverte puisse encore placer la trame voulue (sa période et son retard
    // compris), le même pour toutes. Calculé une fois par instant et par groupe.
    double commonHeardUs(ClockTime at)
    {
        for (const auto& h : groupHeard)
            if (h.first == at)
                return h.second;
        double heard = double(std::chrono::duration_cast<std::chrono::microseconds>(at.time_since_epoch()).count());
        QStringList detail;
        {
            std::lock_guard lock(devicesMutex);
            for (const auto& [id, o] : outputs) {
                if (!synchronized(*o))
                    continue;
                const ClockFilter::State st = o->clockState();
                if (!st.valid)
                    continue;
                const double periodFrames =
                    std::max<double>(config.periodFrames, double(o->renderer.systemPeriodUs) * config.sampleRate / 1e6);
                const double earliest = st.timeOfFrame(o->mixer->framePosition()) + 2.0 * periodFrames * st.usPerFrame
                                        + double(o->latencyUs()) + kCommonStartMarginUs;
                heard = std::max(heard, earliest);
                detail << QStringLiteral("« %1 » %2 ms (système %3, correction %4)")
                              .arg(o->description)
                              .arg(double(o->latencyUs()) / 1000.0, 0, 'f', 2)
                              .arg(o->reportedLatencyUs.load() < 0 ? QStringLiteral("inconnu")
                                                                   : QString::number(double(o->reportedLatencyUs.load()) / 1000.0, 'f', 2))
                              .arg(double(o->correctionUs.load()) / 1000.0, 0, 'f', 2);
            }
        }
        const double nowUs = double(std::chrono::duration_cast<std::chrono::microseconds>(clock.now().time_since_epoch()).count());
        groupHeard.emplace_back(at, heard);
        qCInfo(lcAudio).noquote() << QStringLiteral("Départ commun entre cartes : écoute prévue dans %1 ms ; retards : %2")
                                         .arg((heard - nowUs) / 1000.0, 0, 'f', 2)
                                         .arg(detail.join(QStringLiteral(", ")));
        return heard;
    }
    static constexpr double kCommonStartMarginUs = 2000.0;

    // Tout ordre d'une instance passe par ici : dans un groupe, le mixeur reçoit d'abord Hold.
    void post(const std::shared_ptr<Mixer>& mixer, const MixerCommand& c)
    {
        if (startGroupDepth > 0 && std::find(heldMixers.begin(), heldMixers.end(), mixer) == heldMixers.end()) {
            MixerCommand hold;
            hold.type = MixerCommand::Type::Hold;
            mixer->post(hold);
            heldMixers.push_back(mixer);
        }
        mixer->post(c);
    }

    // Trame de départ d'un start(at) ; dans un groupe, la même pour une même sortie et un même instant.
    std::uint64_t startFrame(const OutputDevice& device, ClockTime at, std::atomic<double>& plannedHeardUs)
    {
        if (startGroupDepth == 0)
            return device.frameAt(at, config.sampleRate);
        for (const auto& g : groupFrames)
            if (g.device == &device && g.at == at) {
                plannedHeardUs.store(g.planned, std::memory_order_relaxed);
                return g.frame;
            }
        std::uint64_t frame = device.frameAt(at, config.sampleRate);
        double planned = std::numeric_limits<double>::quiet_NaN();
        // Plusieurs cartes : chaque carte vise la trame qui sortira à l'instant d'écoute commun,
        // son retard compris (horloge filtrée de la carte).
        const ClockFilter::State st = device.clockState();
        if (st.valid && multiDevice()) {
            if (!st.settled)
                qCWarning(lcAudio).noquote() << QStringLiteral("Départ commun : l'horloge de « %1 » n'est pas encore établie (sortie "
                                                               "ouverte depuis moins de 10 s) : alignement approximatif, corrigé "
                                                               "ensuite en quelques dizaines de secondes")
                                                    .arg(device.description);
            const double heard = commonHeardUs(at);
            const double f = std::round(st.frameAt(heard - double(device.latencyUs())));
            const std::uint64_t next = device.mixer->framePosition();
            if (f >= double(next)) {
                frame = static_cast<std::uint64_t>(f);
                planned = heard;
            } else
                qCWarning(lcAudio).noquote() << QStringLiteral("Départ commun : « %1 » ne peut plus être aligné (%2 trames trop tard)")
                                                    .arg(device.description)
                                                    .arg(double(next) - f, 0, 'f', 0);
        }
        groupFrames.push_back({&device, at, frame, planned});
        plannedHeardUs.store(planned, std::memory_order_relaxed);
        return frame;
    }

    PlaybackSnapshot snapshotOf(const Source& s)
    {
        PlaybackSnapshot snap;
        snap.id = s.id;
        snap.cue = s.spec.cue;
        snap.state = s.state.load();
        snap.duration = s.duration;
        snap.levelDb = s.spec.levelDb;
        if (s.ring && s.sourceChannels > 0) {
            // Trames réellement passées au mixeur depuis le démarrage (ou le positionnement), puis
            // passe qui les contient : position dans la passe, à partir du début de la zone.
            const auto inRing = static_cast<std::int64_t>(s.ring->readable()) / s.sourceChannels;
            const std::int64_t played = std::max<std::int64_t>(s.delivered.load() - inRing, 0);
            std::lock_guard lock(s.passMutex);
            auto pass = s.passStarts.front();
            for (const auto& p : s.passStarts)
                if (p.second <= played)
                    pass = p;
            snap.loopIndex = pass.first;
            snap.position = MediaTime(std::max<std::int64_t>(played - pass.second, 0) * 1000000 / config.sampleRate);
        }
        {
            std::lock_guard lock(s.errorMutex);
            snap.error = s.error;
        }
        return snap;
    }

    AudioDeviceDiagnostics diagnosticsOf(const OutputDevice& o) const
    {
        AudioDeviceDiagnostics x;
        x.persistentId = o.id;
        x.sampleRate = config.sampleRate;
        x.bufferFrames = config.periodFrames;
        x.renders = o.renders.load(std::memory_order_relaxed);
        x.lateRenders = o.lateRenders.load(std::memory_order_relaxed);
        x.voiceUnderruns = o.voiceUnderruns.load(std::memory_order_relaxed);
        if (const std::int64_t l = o.reportedLatencyUs.load(); l >= 0)
            x.reportedLatency = Duration(l);
        const double periodUs = double(config.periodFrames) * 1e6 / config.sampleRate;
        x.maxRenderLoad = double(o.maxRenderUs.load(std::memory_order_relaxed)) / periodUs;
        const std::int64_t t0 = o.firstTimeUs.load(std::memory_order_acquire);
        if (t0 != 0) {
            std::uint64_t frame = 0;
            std::int64_t t = 0;
            for (int tries = 0; tries < 100; ++tries) {
                const std::uint64_t a = o.seq.load(std::memory_order_acquire);
                if (a & 1)
                    continue;
                frame = o.pairFrame.load(std::memory_order_relaxed);
                t = o.pairTimeUs.load(std::memory_order_relaxed);
                if (o.seq.load(std::memory_order_acquire) == a)
                    break;
            }
            x.measuredOver = Duration(t - t0);
            if (t - t0 >= 10000000) // 10 s au moins
                x.measuredRate = double(frame - o.firstFrame.load(std::memory_order_relaxed)) * 1e6 / double(t - t0);
        }
        return x;
    }

    // Journal des mesures (étape 8, P2 et N11), une ligne par sortie ouverte, chaque minute.
    void logDiagnostics()
    {
        std::lock_guard lock(devicesMutex);
        for (const auto& [id, o] : outputs) {
            if (o->handle < 0 || o->lost)
                continue;
            const AudioDeviceDiagnostics x = diagnosticsOf(*o);
            const QString rate = x.measuredRate
                                     ? QStringLiteral("%1 Hz (%2 ppm par rapport à l'horloge du système, sur %3 s)")
                                           .arg(*x.measuredRate, 0, 'f', 3)
                                           .arg((*x.measuredRate / config.sampleRate - 1.0) * 1e6, 0, 'f', 2)
                                           .arg(x.measuredOver.count() / 1000000)
                                     : QStringLiteral("mesure en cours");
            qCInfo(lcAudio).noquote() << QStringLiteral("Mesures « %1 » : %2 rendus, %3 en retard (> 1,5 période), charge max %4 %, "
                                                        "%5 sous-alimentation(s) de voix, fréquence réelle %6")
                                             .arg(o->description)
                                             .arg(x.renders)
                                             .arg(x.lateRenders)
                                             .arg(x.maxRenderLoad * 100.0, 0, 'f', 1)
                                             .arg(x.voiceUnderruns)
                                             .arg(rate);
        }
        // Synchronisation entre cartes : vitesse filtrée de chaque sortie, retards, et horloges
        // communes reconnues (aucune dérive relative mesurable).
        std::vector<std::pair<QString, ClockFilter::State>> clocks;
        for (const auto& [id, o] : outputs)
            if (o->handle >= 0 && !o->lost)
                if (const ClockFilter::State st = o->clockState(); st.settled)
                    clocks.emplace_back(o->description, st);
        if (clocks.size() < 2)
            return;
        QStringList parts;
        for (const auto& [name, st] : clocks)
            parts << QStringLiteral("« %1 » %2 ppm").arg(name).arg((st.ratio() - 1.0) * 1e6, 0, 'f', 2);
        // Écart relatif : la différence de vitesse entre deux cartes, corrigée par le rééchantillonnage.
        // Mesure filtrée, à quelques ppm près. Sous PipeWire, toutes les sorties suivent l'horloge du
        // graphe (PipeWire rééchantillonne lui-même les cartes secondaires) : l'écart y est voisin de 0.
        for (size_t i = 1; i < clocks.size(); ++i)
            parts << QStringLiteral("« %1 » par rapport à « %2 » : %3 ppm")
                         .arg(clocks[i].first, clocks[0].first)
                         .arg((clocks[i].second.ratio() / clocks[0].second.ratio() - 1.0) * 1e6, 0, 'f', 2);
        qCInfo(lcAudio).noquote() << QStringLiteral("Synchronisation entre cartes : ") + parts.join(QStringLiteral(" ; "));
        std::lock_guard sl(sourcesMutex);
        for (const auto& src : sources)
            if (src->driftCorrection && !src->voiceDone && src->device)
                qCInfo(lcAudio).noquote() << QStringLiteral("Dérive de « %1 » sur « %2 » : rapport %3, écart %4 ms%5")
                                                 .arg(QFileInfo(src->spec.media.absolutePath).fileName(), src->device->description)
                                                 .arg(src->driftRatio.load(), 0, 'f', 7)
                                                 .arg(src->driftErrorFrames.load() * 1000.0 / config.sampleRate, 0, 'f', 3)
                                                 .arg(src->driftBroken ? QStringLiteral(" (boucle ouverte : pause ou sous-alimentation)") : QString());
    }

    void queueEvent(PlaybackEvent::Type type, const Source& s)
    {
        std::lock_guard lock(eventsMutex);
        pending.push_back({type, snapshotOf(s)});
    }

    // Ouvre (ou rouvre) une sortie avec un mixeur neuf. devicesMutex tenu.
    Result<void> openOutputLocked(OutputDevice& o)
    {
        Mixer::Config mc;
        mc.outputChannels = o.channels;
        mc.sampleRate = config.sampleRate;
        mc.maxVoices = config.maxVoicesPerDevice;
        auto mixer = std::make_shared<Mixer>(mc);
        MixerCommand master;
        master.type = MixerCommand::Type::Master;
        master.gain = dbToGain(masterDb);
        mixer->post(master); // personne d'autre ne connaît encore ce mixeur
        o.mixer = mixer;
        o.lastClip.fill(0);
        o.description = o.patchName.isEmpty() ? o.id : o.patchName;
        for (const AudioDeviceInfo& info : backend->devices())
            if (info.persistentId == o.id && !info.name.isEmpty())
                o.description = info.name;
        o.renderer.device = &o;
        o.renderer.clock = &clock;
        o.renderer.rate = config.sampleRate;
        o.renderer.lastUs = 0;
        o.lateRenders = 0;
        o.maxRenderUs = 0;
        o.voiceUnderruns = 0;
        o.firstTimeUs = 0;
        o.renders = 0;
        o.renderer.mixer = mixer.get();
        o.seq = 0;
        o.pairTimeUs = 0;
        o.filter = ClockFilter(config.sampleRate);
        {
            const auto c = latencyCorrections.find(o.id);
            o.correctionUs = c == latencyCorrections.end() ? 0 : c->second;
        }
        o.clockSeq = 0;
        o.clockValid = false;
        o.clockSettled = false;
        o.reportedLatencyUs = -1;
        auto handle = backend->openOutput({o.id, o.channels, config.sampleRate, config.periodFrames}, &o.renderer);
        if (!handle.ok()) {
            o.lost = true;
            if (handle.error().code == ErrorCode::NotFound) // le backend ne connaît que l'identifiant
                return Error{ErrorCode::NotFound, QStringLiteral("Sortie « %1 » absente.").arg(o.description)};
            return handle.error();
        }
        o.handle = handle.value();
        o.lost = false;
        if (const auto latency = backend->outputLatency(o.handle))
            o.reportedLatencyUs = latency->count();
        return {};
    }

    int tick = 0; // tours du thread de contrôle (environ 2 ms chacun)

    void controlLoop()
    {
        while (running) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            // Événements des mixeurs (un seul consommateur : ce thread).
            std::vector<std::shared_ptr<Mixer>> mixers;
            {
                std::lock_guard lock(devicesMutex);
                for (auto& [id, o] : outputs)
                    if (o->mixer)
                        mixers.push_back(o->mixer);
            }
            for (const auto& m : mixers) {
                MixerEvent e;
                while (m->pollEvent(e))
                    onMixerEvent(*m, e);
            }
            collectMeters();
            if (++tick % 25 == 0) // toutes les 50 ms
                watchOutputs();
            if (tick % 30000 == 0) // chaque minute environ
                logDiagnostics();
            dropFinished();
        }
    }

    static void raise(std::atomic<float>& target, float value)
    {
        float current = target.load(std::memory_order_relaxed);
        while (value > current && !target.compare_exchange_weak(current, value, std::memory_order_relaxed)) {
        }
    }

    // Vumètres : crêtes prises sur les mixeurs (un seul preneur : ce thread), accumulées jusqu'à
    // la lecture par l'interface.
    void collectMeters()
    {
        {
            std::lock_guard lock(devicesMutex);
            for (auto& [id, o] : outputs) {
                if (!o->mixer || o->lost)
                    continue;
                for (int ch = 0; ch < std::min(o->channels, kMaxChannels); ++ch) {
                    const auto c = static_cast<size_t>(ch);
                    raise(o->meterPeak[c], o->mixer->takeOutputPeak(ch));
                    const std::uint64_t clips = o->mixer->clipCount(ch);
                    if (clips > o->lastClip[c])
                        o->meterClips[c].fetch_add(clips - o->lastClip[c], std::memory_order_relaxed);
                    o->lastClip[c] = clips;
                }
            }
        }
        QStringList underrunLines; // écrites après le verrou
        std::unique_lock lock(sourcesMutex);
        for (auto& s : sources) {
            if (!s->mixer || s->voice < 0 || s->voiceDone)
                continue;
            // Sous-alimentations de la voix (décodage en retard) : ajoutées au compteur de sa sortie,
            // et dites au journal dès qu'elles se produisent (K41), au plus une ligne par seconde
            // et par voix ; le bilan « Mesures » de la sortie garde le total.
            const std::uint64_t under = s->mixer->underruns(s->voice);
            if (under > s->seenUnderruns && s->device) {
                s->driftBroken = true; // trames de l'anneau décalées des trames de la carte
                s->device->voiceUnderruns.fetch_add(under - s->seenUnderruns, std::memory_order_relaxed);
                s->seenUnderruns = under;
                if (!s->underrunLogTick || tick - *s->underrunLogTick >= kUnderrunLogTicks) {
                    underrunLines << QStringLiteral("Sous-alimentation de « %1 » sur « %2 » (décodage en retard) : %3 rendu(s) "
                                                    "incomplet(s) depuis la ligne précédente")
                                         .arg(QFileInfo(s->spec.media.absolutePath).fileName(), s->device->description)
                                         .arg(under - s->loggedUnderruns);
                    s->loggedUnderruns = under;
                    s->underrunLogTick = tick;
                }
            }
            const float peak = s->mixer->takeVoicePeak(s->voice);
            raise(s->meterPeak, peak);
            if (peak > 1.0f)
                s->meterClips.fetch_add(1, std::memory_order_relaxed);
        }
        lock.unlock();
        for (const QString& line : underrunLines)
            qCWarning(lcAudio).noquote() << line;
    }
    static constexpr int kUnderrunLogTicks = 500; // environ une seconde

    void onMixerEvent(const Mixer& m, const MixerEvent& e)
    {
        std::shared_ptr<Source> s;
        {
            std::lock_guard lock(sourcesMutex);
            for (auto& x : sources)
                if (x->mixer.get() == &m && x->voice == e.voice && !x->voiceDone)
                    s = x;
        }
        if (!s)
            return;
        if (s->handedOff) { // voix cédée par un saut : elle se tait, sans rien dire à la cue
            if (e.type == MixerEvent::Type::Ended || e.type == MixerEvent::Type::Stopped) {
                s->decoding = false;
                s->mixer->releaseVoice(s->voice);
                s->voiceDone = true;
            }
            return;
        }
        switch (e.type) {
        case MixerEvent::Type::Started:
            if (s->state == PlaybackState::Ready)
                s->state = PlaybackState::Running;
            s->startedFrame.store(e.frame, std::memory_order_relaxed);
            s->started.store(true, std::memory_order_release);
            if (s->seekFrame) {
                const double ms = e.frame > *s->seekFrame ? double(e.frame - *s->seekFrame) * 1000.0 / config.sampleRate : 0.0;
                qCInfo(lcAudio).noquote() << QStringLiteral("Saut de %1 à %2 : premier échantillon remis à « %3 » %4 ms après "
                                                            "la demande (latence du périphérique en plus)")
                                                 .arg(formatClock(s->seekFrom), formatClock(s->seekTo), s->device->description)
                                                 .arg(ms, 0, 'f', 1);
                s->seekFrame.reset();
            }
            queueEvent(PlaybackEvent::Type::StateChanged, *s);
            break;
        case MixerEvent::Type::Ended:
        case MixerEvent::Type::Stopped:
            if (s->state != PlaybackState::Error)
                s->state = e.type == MixerEvent::Type::Ended ? PlaybackState::Ended : PlaybackState::Stopped;
            s->decoding = false;
            s->mixer->releaseVoice(s->voice);
            s->voiceDone = true;
            queueEvent(e.type == MixerEvent::Type::Ended ? PlaybackEvent::Type::Ended : PlaybackEvent::Type::StateChanged, *s);
            break;
        case MixerEvent::Type::Paused:
            s->driftBroken = true; // la carte avance, l'anneau non : la correspondance est perdue
            queueEvent(PlaybackEvent::Type::StateChanged, *s);
            break;
        case MixerEvent::Type::Resumed: queueEvent(PlaybackEvent::Type::StateChanged, *s); break;
        }
    }

    // Sorties perdues (les cues qui y jouent passent en erreur) et sorties revenues (rouvertes
    // avec un mixeur neuf ; les cues ne reprennent pas d'elles-mêmes).
    void watchOutputs()
    {
        const std::vector<DeviceEvent> events = backend->takeDeviceEvents();
        std::vector<std::pair<OutputDevice*, QString>> lostNow;
        const auto lose = [&](OutputDevice& o) {
            o.lost = true;
            lostNow.emplace_back(&o, o.status.error.isEmpty()
                                         ? QStringLiteral("Sortie « %1 » perdue (débranchée ou retirée).").arg(o.description)
                                         : o.status.error);
            // Détail technique (identifiant du nœud, texte du système) : journal seulement.
            qCWarning(lcAudio).noquote() << QStringLiteral("Sortie « %1 » perdue (%2)").arg(o.description, o.id)
                                         << (o.status.detail.isEmpty() ? QString() : QStringLiteral("— ") + o.status.detail);
            // Le flux est fermé tout de suite, avant que les sources de ses voix soient libérées :
            // la fermeture attend la fin du rendu en cours, et plus aucun rendu ne suit. Un système
            // peut continuer d'appeler le rendu d'une sortie qu'il a pourtant déclarée arrêtée
            // (CoreAudio, casque Bluetooth éteint : plantage sur Mac réel, 2026-12-13).
            if (o.handle >= 0) {
                if (o.status.state != StreamState::Lost && o.status.state != StreamState::Error)
                    o.status.state = StreamState::Lost; // perte annoncée par la liste des périphériques
                backend->closeOutput(o.handle);
                o.handle = -1;
            }
        };
        {
            std::lock_guard lock(devicesMutex);
            for (auto& [id, o] : outputs) {
                if (o->handle < 0)
                    continue;
                o->status = backend->status(o->handle);
                if (!o->lost && (o->status.state == StreamState::Lost || o->status.state == StreamState::Error))
                    lose(*o);
                // Le retard annoncé peut changer (taille de tampon du système changée en cours de route).
                if (const auto latency = backend->outputLatency(o->handle))
                    o->reportedLatencyUs = latency->count();
            }
            for (const DeviceEvent& ev : events) {
                const auto it = outputs.find(ev.deviceId);
                if (it == outputs.end())
                    continue;
                OutputDevice& o = *it->second;
                if (ev.type == DeviceEvent::Type::Removed && !o.lost) {
                    lose(o);
                } else if (ev.type == DeviceEvent::Type::Added && o.lost) {
                    if (o.handle >= 0)
                        backend->closeOutput(o.handle);
                    o.handle = -1;
                    if (auto r = openOutputLocked(o); r.ok())
                        qCInfo(lcAudio).noquote() << QStringLiteral("Sortie « %1 » revenue : rouverte (mixeur neuf, aucune "
                                                                    "cue ne reprend d'elle-même)").arg(o.description);
                    else
                        qCWarning(lcAudio).noquote()
                            << QStringLiteral("Sortie « %1 » revenue, réouverture impossible : %2").arg(o.description, r.error().message);
                }
            }
        }
        for (const auto& [o, message] : lostNow) {
            std::lock_guard lock(sourcesMutex);
            for (auto& s : sources)
                if (s->device == o && !s->voiceDone) {
                    s->decoding = false;
                    s->voiceDone = true; // le mixeur perdu ne rend plus rien : la voix ne reviendra pas
                    if (s->handedOff)
                        continue; // voix cédée par un saut : la source qui l'a remplacée porte l'échec
                    s->fail(Error{ErrorCode::IoError, message});
                    queueEvent(PlaybackEvent::Type::Error, *s);
                }
        }
    }

    void dropFinished()
    {
        std::lock_guard lock(sourcesMutex);
        std::erase_if(sources, [](const std::shared_ptr<Source>& s) { return s->retired && s->voiceDone; });
    }

    void decodeLoop()
    {
        while (running) {
            std::vector<std::shared_ptr<Source>> work;
            {
                std::lock_guard lock(sourcesMutex);
                for (auto& s : sources)
                    if (s->decoding)
                        work.push_back(s);
            }
            bool busy = false;
            for (auto& s : work)
                busy = fill(*s) || busy;
            if (!busy)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }

    // Correction de dérive d'une source (thread de décodage), environ toutes les 100 ms. La trame
    // n de l'anneau est jouée à la trame startedFrame + n de la carte (ni pause ni sous-
    // alimentation depuis le départ) ; l'horloge filtrée de la carte donne son instant. Le contenu
    // doit avancer exactement à la vitesse nominale de l'horloge du système, la même pour toutes
    // les cartes : l'écart (en trames nominales) règle le rapport du rééchantillonneur, autour de
    // la vitesse mesurée de la carte. Constante de temps de 10 s (l'anneau a 2 s d'avance).
    void driftStep(Source& s)
    {
        // Rythme compté en trames de la carte (le thread de décodage ne lit pas l'horloge).
        const std::uint64_t position = s.mixer->framePosition();
        if (position < s.nextDriftStep)
            return;
        s.nextDriftStep = position + static_cast<std::uint64_t>(config.sampleRate / 10);
        const ClockFilter::State st = s.device->clockState();
        if (!st.valid)
            return;
        double ratio = st.ratio();
        if (s.started.load(std::memory_order_acquire) && !s.driftBroken && st.settled) {
            const std::uint64_t f0 = s.startedFrame.load(std::memory_order_relaxed);
            if (position > f0) {
                const auto played = static_cast<std::int64_t>(position - f0);
                while (s.nominalAt.size() > 1 && s.nominalAt[1].first <= played)
                    s.nominalAt.pop_front();
                const auto& a = s.nominalAt.front();
                double nominal = a.second;
                if (s.nominalAt.size() > 1 && a.first <= played) {
                    const auto& b = s.nominalAt[1];
                    nominal += (b.second - a.second) * double(played - a.first) / double(b.first - a.first);
                }
                // Instant d'écoute de la trame jouée maintenant, avec le retard actuel de la carte.
                const double heardUs = st.timeOfFrame(position) + double(s.device->latencyUs());
                double planned = s.plannedHeardUs.load(std::memory_order_relaxed);
                if (std::isnan(planned)) { // départ hors d'un départ commun : la référence est mesurée
                    planned = heardUs - nominal * 1e6 / config.sampleRate;
                    s.plannedHeardUs.store(planned, std::memory_order_relaxed);
                }
                // Contenu qui devrait s'entendre maintenant, d'après l'instant d'écoute commun.
                const double expected = (heardUs - planned) * config.sampleRate / 1e6;
                const double error = nominal - expected; // > 0 : contenu en avance
                s.driftErrorFrames.store(error, std::memory_order_relaxed);
                ratio *= 1.0 + std::clamp(error / (config.sampleRate * kDriftTimeConstantS), -kMaxCorrection, kMaxCorrection);
            }
        }
        s.reader->setRateRatio(ratio);
        s.driftRatio.store(s.reader->rateRatio(), std::memory_order_relaxed);
    }
    static constexpr double kDriftTimeConstantS = 20.0;
    static constexpr double kMaxCorrection = 200e-6; // au-delà de la vitesse mesurée : 200 ppm au plus

    static void publishPasses(Source& s)
    {
        std::lock_guard lock(s.passMutex);
        s.passStarts.assign(s.reader->passStarts().begin(), s.reader->passStarts().end());
    }

    // Remplit l'anneau d'une source ; vrai si quelque chose a été décodé.
    bool fill(Source& s)
    {
        if (!s.reader || s.endOfStream)
            return false;
        const auto ch = static_cast<size_t>(s.sourceChannels);
        // Seulement des trames entières (le mixeur lit des trames).
        const size_t room = s.ring->writable() / ch;
        const size_t chunk = std::min<size_t>(room, 4096);
        if (chunk < 256 && !s.reader->finished())
            return false;
        if (s.driftCorrection)
            driftStep(s);
        const size_t n = s.reader->read(s.decodeBuffer.data(), chunk);
        if (n)
            s.ring->write(s.decodeBuffer.data(), n * ch);
        s.delivered += static_cast<std::int64_t>(n);
        if (s.driftCorrection && n)
            s.nominalAt.emplace_back(s.delivered.load(), s.reader->nominalEmitted());
        if (s.reader->loopIndex() != s.publishedLoop) {
            s.publishedLoop = s.reader->loopIndex();
            publishPasses(s);
        }
        if (s.reader->finished()) {
            if (s.reader->error())
                s.fail(*s.reader->error());
            s.endOfStream.store(true, std::memory_order_release);
        }
        return n > 0;
    }
};

// ---- Instance de lecture (handle remis au moteur de cues) ----------------------------------

namespace {

class AudioInstance final : public IPlaybackInstance {
public:
    AudioInstance(AudioEngine::Impl& e, std::shared_ptr<Source> s) : m_e(e), m_s(std::move(s)) {}
    ~AudioInstance() override
    {
        // Une voix encore active est arrêtée immédiatement, sauf si elle est déjà en fondu de
        // sortie (STOP avec fondu : il va jusqu'au bout) ; la source est libérée quand la voix a fini.
        const PlaybackState st = m_s->state;
        if (!m_s->voiceDone && m_s->voice >= 0 && st != PlaybackState::Fading && st != PlaybackState::Stopping)
            post(MixerCommand::Type::Stop, 0);
        if (m_s->voice < 0)
            m_s->voiceDone = true;
        m_s->decoding = false;
        m_s->retired = true;
    }

    InstanceId id() const override { return m_s->id; }

    Result<void> load() override
    {
        m_e.checkOwner();
        if (m_s->state != PlaybackState::Unloaded)
            return {};
        return prepare(*m_s, m_s->spec.startAt, m_s->spec.startPass, m_e.config.sampleRate / 2);
    }

    // Bornes d'une position dans la zone : de 0 (le Début) à la Fin, ou à la fin réelle du
    // fichier, exclue. Message sans conclusion (« : pas de déplacement », « : rien n'a été joué »).
    static std::optional<QString> outOfBounds(const Source& s, MediaTime position)
    {
        if (position < MediaTime(0))
            return QStringLiteral("Position avant le Début");
        std::optional<MediaTime> end = s.spec.out;
        if (s.duration && (!end || *end > *s.duration))
            end = *s.duration;
        if (end && position >= *end - s.spec.in)
            return QStringLiteral("Position au-delà de la Fin (%1)").arg(formatClock(*end - s.spec.in));
        return std::nullopt;
    }

    // Ouvre le fichier, remplit l'anneau (« preload » trames au moins), réserve et prépare la
    // voix. at : position de départ dans la zone (saut), avec la passe « loop ».
    Result<void> prepare(Source& s, std::optional<MediaTime> at, int loop, int preload)
    {
        s.state = PlaybackState::Loading;
        s.reader = std::make_unique<SourceReader>();
        s.driftCorrection = m_e.multiDevice();
        auto info = s.reader->open(s.spec.media.absolutePath, m_e.config.sampleRate, s.driftCorrection);
        if (!info.ok()) {
            s.fail(info.error());
            return info.error();
        }
        s.duration = info.value().duration;
        s.sourceChannels = s.reader->channels();
        s.reader->setRegion(s.spec.in, s.spec.out, s.spec.loop.count);
        s.reader->setEndFade(s.spec.fadeOut, toCurve(s.spec.fadeShape)); // K46 : fin naturelle fondue
        if (at)
            if (const auto bad = outOfBounds(s, *at)) {
                const Error e{ErrorCode::InvalidArgument, *bad + QStringLiteral(" : rien n'a été joué.")};
                s.fail(e);
                return e;
            }
        if (at) {
            s.reader->setLoopIndex(loop);
            if (auto r = s.reader->seek(*at); !r.ok()) {
                s.fail(r.error());
                return r.error();
            }
            s.publishedLoop = s.reader->loopIndex();
            AudioEngine::Impl::publishPasses(s);
        }
        const size_t frames = static_cast<size_t>(m_e.config.bufferSeconds * m_e.config.sampleRate);
        s.ring = std::make_unique<SpscRing>(frames * static_cast<size_t>(s.sourceChannels));
        s.decodeBuffer.assign(4096 * static_cast<size_t>(s.sourceChannels), 0.0f);
        // Préchargement : l'anneau est rempli avant le démarrage (une demi-seconde au moins ; un
        // saut se contente de moins, la suite arrive par le thread de décodage).
        while (s.delivered < preload && !s.endOfStream)
            if (!m_e.fill(s))
                break;
        if (s.state == PlaybackState::Error) {
            std::lock_guard lock(s.errorMutex);
            return *s.error;
        }
        {
            // Sous le verrou des sources : le thread de contrôle lit « voice » (vumètres, événements).
            const int voice = s.mixer->allocateVoice();
            std::lock_guard lock(m_e.sourcesMutex);
            s.voice = voice;
        }
        if (s.voice < 0) {
            const Error e{ErrorCode::InvalidState, QStringLiteral("Trop de cues audio en même temps sur « %1 ».").arg(s.device->id)};
            s.fail(e);
            return e;
        }
        MixerCommand setup;
        setup.type = MixerCommand::Type::Setup;
        setup.voice = s.voice;
        setup.ring = s.ring.get();
        setup.endOfStream = &s.endOfStream;
        setup.sourceChannels = s.sourceChannels;
        m_e.post(s.mixer, setup);
        // Routage par défaut vers la sortie logique (connu seulement maintenant : canaux de la
        // source) : canal n → n-ième canal de la sortie ; une source mono va sur tous ses canaux.
        if (s.spec.routing.empty()) {
            const int devCh = s.device->channels;
            s.matrix.assign(static_cast<size_t>(kMaxChannels * devCh), 0.0f);
            for (int src = 0; src < s.sourceChannels && src < kMaxChannels; ++src)
                for (int k = 0; k < s.outputCount; ++k)
                    if ((s.sourceChannels == 1 || src == k) && s.outputFirst + k < devCh)
                        s.matrix[static_cast<size_t>(src * devCh + s.outputFirst + k)] = 1.0f;
        }
        if (!s.matrix.empty()) {
            MixerCommand r;
            r.type = MixerCommand::Type::Routing;
            r.voice = s.voice;
            r.matrix = s.matrix.data();
            m_e.post(s.mixer, r);
        }
        post(MixerCommand::Type::Level, 0, dbToGain(s.spec.levelDb));
        post(MixerCommand::Type::Balance, 0, static_cast<float>(s.spec.balance));
        s.decoding = true;
        s.state = PlaybackState::Ready;
        return {};
    }

    Result<void> start(ClockTime at) override
    {
        m_e.checkOwner();
        if (m_s->state == PlaybackState::Unloaded)
            if (auto r = load(); !r.ok())
                return r;
        if (m_s->state == PlaybackState::Error) {
            std::lock_guard lock(m_s->errorMutex); // l'échec reçu pendant l'attente (sortie perdue…)
            return m_s->error.value_or(Error{ErrorCode::IoError, QStringLiteral("Erreur de lecture audio.")});
        }
        if (m_s->state != PlaybackState::Ready)
            return Error{ErrorCode::InvalidState, QStringLiteral("La lecture a déjà commencé.")};
        MixerCommand c;
        c.type = MixerCommand::Type::Start;
        c.voice = m_s->voice;
        c.frame = m_e.startFrame(*m_s->device, at, m_s->plannedHeardUs);
        c.frames = frames(m_s->spec.fadeIn);
        c.curve = toCurve(m_s->spec.fadeShape);
        m_e.post(m_s->mixer, c);
        return {};
    }

    void pause() override
    {
        m_e.checkOwner();
        if (m_s->state == PlaybackState::Running) {
            post(MixerCommand::Type::Pause, 0);
            m_s->state = PlaybackState::Paused;
            m_e.queueEvent(PlaybackEvent::Type::StateChanged, *m_s);
        }
    }

    void resume() override
    {
        m_e.checkOwner();
        if (m_s->state == PlaybackState::Paused) {
            post(MixerCommand::Type::Resume, 0);
            m_s->state = PlaybackState::Running;
            m_e.queueEvent(PlaybackEvent::Type::StateChanged, *m_s);
        }
    }

    void stop(StopMode mode, Duration fade) override
    {
        m_e.checkOwner();
        const PlaybackState st = m_s->state;
        if (m_s->voice < 0 || m_s->voiceDone || st == PlaybackState::Stopped || st == PlaybackState::Ended ||
            st == PlaybackState::Error)
            return;
        // Fondu déjà en cours (STOP, PANIC en fondu) : il va jusqu'au bout ; seule une coupure
        // immédiate l'interrompt (sinon l'arrêt des cues qui suit un PANIC en fondu le couperait).
        if ((st == PlaybackState::Fading || st == PlaybackState::Stopping) && mode != StopMode::Immediate)
            return;
        const Duration f = mode == StopMode::Immediate ? Duration(0) : (fade.count() > 0 ? fade : m_s->spec.fadeOut);
        MixerCommand c;
        c.type = MixerCommand::Type::Stop;
        c.voice = m_s->voice;
        c.frames = frames(f);
        c.curve = toCurve(m_s->spec.fadeShape);
        m_e.post(m_s->mixer, c);
        m_s->state = f.count() > 0 ? PlaybackState::Fading : PlaybackState::Stopping;
    }

    Result<void> seek(MediaTime position) override
    {
        m_e.checkOwner();
        const PlaybackState st = m_s->state;
        if (st == PlaybackState::Fading || st == PlaybackState::Stopping)
            return Error{ErrorCode::InvalidState, QStringLiteral("La cue s'arrête : pas de déplacement.")};
        if (st != PlaybackState::Ready && st != PlaybackState::Running && st != PlaybackState::Paused)
            return Error{ErrorCode::InvalidState, QStringLiteral("La cue ne joue pas : pas de déplacement.")};
        if (const auto bad = outOfBounds(*m_s, position))
            return Error{ErrorCode::InvalidArgument, *bad + QStringLiteral(" : pas de déplacement.")};
        if (st == PlaybackState::Ready)
            return seekBeforeStart(position);
        return seekWhilePlaying(position, st == PlaybackState::Paused);
    }

    void setLevel(double db, Duration ramp) override
    {
        m_e.checkOwner();
        m_s->spec.levelDb = db;
        if (m_s->voice >= 0 && !m_s->voiceDone)
            post(MixerCommand::Type::Level, frames(ramp), dbToGain(db));
    }

    void setLoop(PlaybackLoop loop) override
    {
        m_e.checkOwner();
        if (m_s->state == PlaybackState::Unloaded)
            m_s->spec.loop = loop; // après le chargement : sans effet (lecture déjà préparée)
    }

    PlaybackSnapshot snapshot() const override { return m_e.snapshotOf(*m_s); }

private:
    // Avant le démarrage : la voix ne lit pas encore l'anneau, on repositionne la source.
    Result<void> seekBeforeStart(MediaTime position)
    {
        m_s->decoding = false;
        std::this_thread::sleep_for(std::chrono::milliseconds(10)); // le thread de décodage lâche la source
        if (auto r = m_s->reader->seek(position); !r.ok())
            return r;
        m_s->ring->reset();
        m_s->delivered = 0;
        m_s->publishedLoop = m_s->reader->loopIndex();
        AudioEngine::Impl::publishPasses(*m_s);
        m_s->endOfStream = false;
        m_s->decoding = true;
        return {};
    }

    // Pendant la lecture ou la pause (étape 6b) : une source neuve, sur le même périphérique et le
    // même mixeur, avec le même spec (sortie, matrice, niveau, balance, fondus), est préparée à la
    // position demandée dans la passe en cours ; le mixeur lui passe la main (Handover). L'instance
    // garde son identifiant : transport, vumètres et progression suivent la même cue.
    Result<void> seekWhilePlaying(MediaTime position, bool paused)
    {
        Source& old = *m_s;
        if (old.voice < 0 || old.voiceDone || !old.device || old.device->lost || old.mixer != old.device->mixer)
            return Error{ErrorCode::InvalidState, QStringLiteral("La sortie de la cue n'est plus disponible : pas de déplacement.")};
        const PlaybackSnapshot before = m_e.snapshotOf(old);
        auto n = std::make_shared<Source>();
        n->id = old.id;
        n->spec = old.spec;
        n->device = old.device;
        n->mixer = old.mixer;
        n->outputFirst = old.outputFirst;
        n->outputCount = old.outputCount;
        n->matrix = old.matrix; // matrice explicite (vide : recalculée au chargement, à l'identique)
        n->seekFrom = before.position;
        n->seekTo = position;
        n->seekFrame = old.device->frameAt(m_e.clock.now(), m_e.config.sampleRate);
        if (auto r = prepare(*n, position, before.loopIndex, m_e.config.sampleRate / 10); !r.ok()) {
            if (n->voice >= 0)
                n->mixer->releaseVoice(n->voice);
            return Error{r.error().code, QStringLiteral("Déplacement impossible : %1").arg(r.error().message)};
        }
        MixerCommand h;
        h.type = MixerCommand::Type::Handover;
        h.voice = old.voice;
        h.target = n->voice;
        h.frames = static_cast<std::uint32_t>(std::lround(kSeekFadeSeconds * m_e.config.sampleRate));
        n->state = paused ? PlaybackState::Paused : PlaybackState::Running;
        {
            std::lock_guard lock(m_e.sourcesMutex);
            old.handedOff = true;
            old.retired = true;
            old.decoding = false;
            m_e.sources.push_back(n);
        }
        m_e.post(n->mixer, h);
        if (paused) {
            n->seekFrame.reset(); // aucun son avant RESUME
            qCInfo(lcAudio).noquote() << QStringLiteral("Saut de %1 à %2, en pause (rien n'est joué avant la reprise)")
                                             .arg(formatClock(before.position), formatClock(position));
        }
        m_s = std::move(n);
        m_e.queueEvent(PlaybackEvent::Type::StateChanged, *m_s);
        return {};
    }

    std::uint32_t frames(Duration d) const
    {
        return static_cast<std::uint32_t>(std::max<std::int64_t>(d.count(), 0) * m_e.config.sampleRate / 1000000);
    }
    void post(MixerCommand::Type type, std::uint32_t frames, float gain = 1.0f)
    {
        MixerCommand c;
        c.type = type;
        c.voice = m_s->voice;
        c.frames = frames;
        c.gain = gain;
        m_e.post(m_s->mixer, c);
    }

    AudioEngine::Impl& m_e;
    std::shared_ptr<Source> m_s;
};

} // namespace

// ---- AudioEngine ----------------------------------------------------------------------------

AudioEngine::AudioEngine(std::unique_ptr<IAudioBackend> backend, const IClock& clock, Config config)
    : d(std::make_unique<Impl>(std::move(backend), clock, config))
{
    d->control = std::thread([this] { d->controlLoop(); });
    d->decoder = std::thread([this] { d->decodeLoop(); });
}

AudioEngine::~AudioEngine()
{
    d->running = false;
    d->control.join();
    d->decoder.join();
    std::lock_guard lock(d->devicesMutex);
    for (auto& [id, o] : d->outputs)
        if (o->handle >= 0)
            d->backend->closeOutput(o->handle);
}

const AudioEngine::Config& AudioEngine::config() const { return d->config; }

std::vector<AudioDeviceInfo> AudioEngine::devices() const { return d->backend->devices(); }

Result<void> AudioEngine::applyPatch(const AudioPatch& patch)
{
    std::lock_guard lock(d->devicesMutex);
    std::map<QString, int> channels;
    std::map<QString, QString> names;
    for (const auto& e : patch) {
        channels[e.devicePersistentId] = std::max({channels[e.devicePersistentId], e.firstChannel + e.channelCount, 2});
        if (!e.deviceName.isEmpty())
            names[e.devicePersistentId] = e.deviceName;
    }
    QStringList errors;
    for (const auto& [id, ch] : channels) {
        auto& o = d->outputs[id];
        if (o && o->channels >= ch && !o->lost)
            continue;
        if (o) {
            if (o->handle >= 0)
                d->backend->closeOutput(o->handle);
            o->handle = -1;
            o->lost = true;
            d->replacedOutputs.push_back(std::move(o));
        }
        o = std::make_unique<OutputDevice>();
        o->id = id;
        o->patchName = names[id];
        o->channels = ch;
        if (auto r = d->openOutputLocked(*o); !r.ok())
            errors << r.error().message;
    }
    d->patch = patch;
    if (!errors.isEmpty())
        return Error{ErrorCode::IoError, errors.join(QLatin1Char(' '))};
    return {};
}

Result<std::unique_ptr<IPlaybackInstance>> AudioEngine::createInstance(const AudioSourceSpec& spec)
{
    d->checkOwner();
    auto s = std::make_shared<Source>();
    s->id = d->nextId++;
    s->spec = spec;
    {
        std::lock_guard lock(d->devicesMutex);
        // Sorties visées : celles du routage, sinon la sortie de la cue. Jamais de repli vers une
        // autre sortie (étape 6c) : une cue sans sortie, ou dont la sortie n'est pas reliée, échoue.
        std::vector<AudioOutputId> wanted;
        for (const auto& g : spec.routing)
            if (std::find(wanted.begin(), wanted.end(), g.output) == wanted.end())
                wanted.push_back(g.output);
        if (wanted.empty() && !spec.output.value.isEmpty())
            wanted.push_back(spec.output);
        if (wanted.empty())
            return Error{ErrorCode::InvalidArgument, QStringLiteral("La cue n'a pas de sortie audio : rien n'a été joué.")};
        const AudioPatchEntry* first = nullptr;
        for (const auto& w : wanted) {
            const auto it = std::find_if(d->patch.begin(), d->patch.end(), [&](const AudioPatchEntry& e) { return e.output == w; });
            if (it == d->patch.end())
                return Error{ErrorCode::NotFound,
                             QStringLiteral("Sortie audio « %1 » non reliée sur cette machine : rien n'a été joué.").arg(w.value)};
            if (first && it->devicePersistentId != first->devicePersistentId)
                return Error{ErrorCode::InvalidArgument,
                             QStringLiteral("Une cue ne peut viser qu'un seul périphérique : « %1 » et « %2 » sont sur deux "
                                            "périphériques différents.")
                                 .arg(first->output.value, it->output.value)};
            first = first ? first : &*it;
        }
        OutputDevice& o = *d->outputs.at(first->devicePersistentId);
        if (o.lost)
            return Error{ErrorCode::IoError, QStringLiteral("Sortie « %1 » absente ou perdue.").arg(o.description)};
        s->device = &o;
        s->mixer = o.mixer;
        s->outputFirst = first->firstChannel;
        s->outputCount = first->channelCount;
        // Matrice source × canaux du périphérique (le nombre de canaux de la source est inconnu
        // avant le chargement : on prévoit le maximum).
        if (!spec.routing.empty()) {
            s->matrix.assign(static_cast<size_t>(kMaxChannels * o.channels), 0.0f);
            for (const auto& g : spec.routing) {
                const auto it = std::find_if(d->patch.begin(), d->patch.end(), [&](const AudioPatchEntry& e) { return e.output == g.output; });
                const int devCh = it->firstChannel + g.outputChannel;
                if (g.sourceChannel >= 0 && g.sourceChannel < kMaxChannels && devCh >= 0 && devCh < o.channels &&
                    g.outputChannel < it->channelCount)
                    s->matrix[static_cast<size_t>(g.sourceChannel * o.channels + devCh)] = dbToGain(g.gainDb);
            }
        }
    }
    {
        std::lock_guard lock(d->sourcesMutex);
        d->sources.push_back(s);
    }
    return std::unique_ptr<IPlaybackInstance>(std::make_unique<AudioInstance>(*d, s));
}

void AudioEngine::setMasterLevel(double db)
{
    d->checkOwner();
    std::lock_guard lock(d->devicesMutex);
    d->masterDb = db;
    for (auto& [id, o] : d->outputs)
        if (o->mixer) {
            MixerCommand c;
            c.type = MixerCommand::Type::Master;
            c.gain = dbToGain(db);
            c.frames = static_cast<std::uint32_t>(d->config.sampleRate / 100); // rampe de 10 ms
            o->mixer->post(c);
        }
}

void AudioEngine::panic(Duration fade)
{
    d->checkOwner();
    {
        // Les instances le savent : un STOP qui suit ne relance pas un autre fondu (voir stop()).
        std::lock_guard lock(d->sourcesMutex);
        for (auto& s : d->sources)
            if (s->voice >= 0 && !s->voiceDone && s->state != PlaybackState::Stopped && s->state != PlaybackState::Ended
                && s->state != PlaybackState::Error)
                s->state = fade > Duration(0) && (s->state == PlaybackState::Running || s->state == PlaybackState::Fading)
                               ? PlaybackState::Fading
                               : PlaybackState::Stopping;
    }
    std::lock_guard lock(d->devicesMutex);
    for (auto& [id, o] : d->outputs)
        if (o->mixer) {
            MixerCommand c;
            c.type = MixerCommand::Type::StopAll;
            c.frames = static_cast<std::uint32_t>(std::max<std::int64_t>(fade.count(), 0) * d->config.sampleRate / 1000000);
            o->mixer->post(c);
        }
}

void AudioEngine::setLatencyCorrection(const QString& deviceId, Duration correction)
{
    std::lock_guard lock(d->devicesMutex);
    d->latencyCorrections[deviceId] = correction.count();
    for (auto& [id, o] : d->outputs)
        if (id == deviceId)
            o->correctionUs = correction.count();
    for (auto& o : d->replacedOutputs)
        if (o->id == deviceId)
            o->correctionUs = correction.count();
}

void AudioEngine::beginStartGroup()
{
    d->checkOwner();
    ++d->startGroupDepth;
}

void AudioEngine::endStartGroup()
{
    d->checkOwner();
    if (d->startGroupDepth == 0 || --d->startGroupDepth > 0)
        return;
    MixerCommand c;
    c.type = MixerCommand::Type::Release;
    for (const auto& mixer : d->heldMixers)
        if (!mixer->post(c)) // file pleine (4096 ordres en attente : sortie arrêtée ?)
            qCWarning(lcAudio) << "Ordres groupés : libération perdue, file du mixeur pleine.";
    d->heldMixers.clear();
    d->groupFrames.clear();
    d->groupHeard.clear();
}

void AudioEngine::logDiagnosticsForTest() { d->logDiagnostics(); }

AudioDiagnostics AudioEngine::diagnostics() const
{
    AudioDiagnostics diag;
    std::lock_guard lock(d->devicesMutex);
    for (const auto& [id, o] : d->outputs)
        diag.devices.push_back(d->diagnosticsOf(*o));
    return diag;
}

std::optional<StreamStatus> AudioEngine::outputStatus(const QString& deviceId) const
{
    std::lock_guard lock(d->devicesMutex);
    const auto it = d->outputs.find(deviceId);
    if (it == d->outputs.end())
        return std::nullopt;
    if (it->second->handle < 0) // perdue (flux fermé) : son dernier état ; jamais ouverte : rien
        return it->second->lost && it->second->status.state != StreamState::Starting ? std::optional(it->second->status)
                                                                                     : std::nullopt;
    return d->backend->status(it->second->handle);
}

AudioMeters AudioEngine::takeMeters()
{
    AudioMeters m;
    {
        std::lock_guard lock(d->devicesMutex);
        for (auto& [id, o] : d->outputs) {
            if (!o->mixer || o->lost || o->handle < 0)
                continue;
            AudioOutputMeters out;
            out.deviceId = o->id;
            out.name = o->description;
            for (int ch = 0; ch < std::min(o->channels, kMaxChannels); ++ch) {
                const auto c = static_cast<size_t>(ch);
                out.channels.push_back({o->meterPeak[c].exchange(0.0f), o->meterClips[c].load()});
            }
            m.outputs.push_back(std::move(out));
        }
    }
    std::lock_guard lock(d->sourcesMutex);
    for (auto& s : d->sources)
        if (!s->retired && s->voice >= 0 && !s->voiceDone)
            m.cues.push_back({s->id, s->spec.cue, {s->meterPeak.exchange(0.0f), s->meterClips.load()}});
    return m;
}

std::vector<PlaybackSnapshot> AudioEngine::active() const
{
    std::vector<PlaybackSnapshot> list;
    std::lock_guard lock(d->sourcesMutex);
    for (const auto& s : d->sources)
        if (!s->retired)
            list.push_back(d->snapshotOf(*s));
    return list;
}

IPlaybackInstance* AudioEngine::find(InstanceId)
{
    // Les instances appartiennent aux exécuteurs de cues (unique_ptr) : le transport déporté
    // (phase 4) passera par un accès dédié. Rien n'est renvoyé pour l'instant.
    return nullptr;
}

Subscription AudioEngine::subscribe(std::function<void(const PlaybackEvent&)> handler)
{
    std::lock_guard lock(d->eventsMutex);
    const int key = d->nextSubscriber++;
    d->subscribers[key] = std::move(handler);
    return Subscription([this, key] {
        std::lock_guard l(d->eventsMutex);
        d->subscribers.erase(key);
    });
}

void AudioEngine::deliverPendingEvents()
{
    std::vector<PlaybackEvent> events;
    std::vector<std::function<void(const PlaybackEvent&)>> handlers;
    {
        std::lock_guard lock(d->eventsMutex);
        events.swap(d->pending);
        for (const auto& [k, h] : d->subscribers)
            handlers.push_back(h);
    }
    for (const auto& e : events)
        for (const auto& h : handlers)
            h(e);
}

} // namespace cueba::audio
