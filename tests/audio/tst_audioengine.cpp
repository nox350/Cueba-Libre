#include "TestAudioFiles.h"
#include "audio/AudioEngine.h"
#include "support/LogCapture.h"
#include "support/ManualClock.h"

#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <map>
#include <mutex>

using namespace cueba;
using namespace cueba::audio;

namespace {

StreamStatus makeStatus(StreamState state, const QString& error = {})
{
    StreamStatus st;
    st.state = state;
    st.error = error;
    st.scheduling = QStringLiteral("test");
    return st;
}

// Backend de test : sorties déclarées par le test, rendu piloté par le test (il joue le rôle du
// thread temps réel). N'existe que dans les tests ; jamais présenté comme un périphérique.
class TestBackend final : public IAudioBackend {
public:
    struct Out {
        OutputConfig config;
        IRenderer* renderer = nullptr;
        StreamStatus status;
    };
    std::mutex mutex;
    std::vector<AudioDeviceInfo> list;
    std::map<int, Out> outputs;
    std::vector<DeviceEvent> events;
    int nextHandle = 1;
    std::atomic<int> opens{0};
    std::chrono::microseconds systemPeriod{0}; // période annoncée au rendu à l'ouverture (0 : aucune)
    std::map<QString, std::chrono::microseconds> latencies; // retard « annoncé » par sortie (synchronisation entre cartes)
    std::optional<std::chrono::microseconds> outputLatency(int handle) override
    {
        std::lock_guard l(mutex);
        const auto it = outputs.find(handle);
        if (it == outputs.end())
            return std::nullopt;
        const auto latency = latencies.find(it->second.config.deviceId);
        return latency == latencies.end() ? std::nullopt : std::optional(latency->second);
    }

    QString name() const override { return QStringLiteral("test"); }
    std::vector<AudioDeviceInfo> devices() override
    {
        std::lock_guard l(mutex);
        return list;
    }
    Result<int> openOutput(const OutputConfig& c, IRenderer* r) override
    {
        std::lock_guard l(mutex);
        ++opens;
        if (std::none_of(list.begin(), list.end(), [&](const AudioDeviceInfo& d) { return d.persistentId == c.deviceId; }))
            return Error{ErrorCode::NotFound, QStringLiteral("Sortie « %1 » absente.").arg(c.deviceId)}; // comme les vrais backends
        const int h = nextHandle++;
        outputs[h] = {c, r, makeStatus(StreamState::Running)};
        if (systemPeriod.count() > 0)
            r->setSystemPeriod(systemPeriod);
        return h;
    }
    void closeOutput(int h) override
    {
        std::lock_guard l(mutex);
        outputs.erase(h);
    }
    StreamStatus status(int h) override
    {
        std::lock_guard l(mutex);
        const auto it = outputs.find(h);
        return it == outputs.end() ? makeStatus(StreamState::Error, QStringLiteral("inconnu")) : it->second.status;
    }
    std::vector<DeviceEvent> takeDeviceEvents() override
    {
        std::lock_guard l(mutex);
        return std::exchange(events, {});
    }
    // Rendu d'un tampon sur la dernière sortie ouverte vers deviceId.
    std::vector<float> render(const QString& deviceId, std::uint32_t frames)
    {
        IRenderer* r = nullptr;
        int ch = 0;
        {
            std::lock_guard l(mutex);
            for (auto& [h, o] : outputs)
                if (o.config.deviceId == deviceId) {
                    r = o.renderer;
                    ch = o.config.channels;
                }
        }
        std::vector<float> out(static_cast<size_t>(frames) * static_cast<size_t>(ch), 0.0f);
        if (r)
            r->render(out.data(), frames);
        return out;
    }
    void lose(const QString& deviceId)
    {
        std::lock_guard l(mutex);
        for (auto& [h, o] : outputs)
            if (o.config.deviceId == deviceId)
                o.status = makeStatus(StreamState::Lost);
        events.push_back({DeviceEvent::Type::Removed, deviceId, 0});
    }
    void comeBack(const QString& deviceId)
    {
        std::lock_guard l(mutex);
        events.push_back({DeviceEvent::Type::Added, deviceId, 0});
    }
};

AudioDeviceInfo device(const char* id, int channels)
{
    AudioDeviceInfo d;
    d.persistentId = QString::fromLatin1(id);
    d.name = QStringLiteral("Nom lisible de %1").arg(d.persistentId); // différent de l'identifiant
    d.backend = QStringLiteral("test");
    d.maxOutputChannels = channels;
    d.connected = true;
    return d;
}

AudioPatchEntry entry(const char* output, const char* dev, int first, int count)
{
    return {AudioOutputId{QString::fromUtf8(output)}, QString::fromUtf8(dev), first, count, {}};
}

} // namespace

class TstAudioEngine : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    QString m_tone; // 0,5 s, 48 kHz, stéréo, 440 / 660 Hz, amplitude 0,5
    QString m_long; // 3 s, même contenu (sauts, étape 6b)

    // Échantillon « frame » du fichier (canal 0 : 440 Hz, canal 1 : 660 Hz, amplitude 0,5).
    static float sine(int channel, std::int64_t frame)
    {
        return 0.5f * float(std::sin(2 * M_PI * (channel == 0 ? 440.0 : 660.0) * double(frame) / 48000.0));
    }
    // Plus longue suite de trames où tous les canaux sont sous −60 dBFS, dans [from, to[.
    static long longestSilence(const std::vector<float>& out, int channels, size_t from, size_t to)
    {
        long best = 0, run = 0;
        for (size_t f = from; f < to && (f + 1) * size_t(channels) <= out.size(); ++f) {
            bool quiet = true;
            for (int c = 0; c < channels; ++c)
                quiet = quiet && std::fabs(out[f * size_t(channels) + size_t(c)]) < 0.001f;
            run = quiet ? run + 1 : 0;
            best = std::max(best, run);
        }
        return best;
    }
    // Plus grand saut d'un échantillon au suivant (clic), dans [from, to[.
    static float largestStep(const std::vector<float>& out, int channels, size_t from, size_t to)
    {
        float best = 0;
        for (size_t f = std::max<size_t>(from, 1); f < to && (f + 1) * size_t(channels) <= out.size(); ++f)
            for (int c = 0; c < channels; ++c)
                best = std::max(best, std::fabs(out[f * size_t(channels) + size_t(c)] - out[(f - 1) * size_t(channels) + size_t(c)]));
        return best;
    }

    struct Rig {
        TestBackend* backend;
        test::ManualClock clock;
        std::unique_ptr<AudioEngine> engine;
        Rig()
        {
            auto b = std::make_unique<TestBackend>();
            backend = b.get();
            backend->list = {device("carte-a", 2), device("carte-b", 4)};
            engine = std::make_unique<AudioEngine>(std::move(b), clock);
        }
        AudioSourceSpec spec(const QString& path) const
        {
            AudioSourceSpec s;
            s.cue = CueId::generate();
            s.media.absolutePath = path;
            s.fadeShape = FadeShape::Linear;
            s.output = AudioOutputId{QStringLiteral("Principale")}; // toujours explicite (6c : aucun repli)
            return s;
        }
        // Rend jusqu'à ce que la condition soit vraie (le thread de contrôle tourne à côté).
        template <typename F>
        bool renderUntil(const char* dev, F done, int maxBuffers = 2000, std::vector<float>* sink = nullptr)
        {
            for (int i = 0; i < maxBuffers; ++i) {
                // 240 trames = 5 000 µs exactement : l'horloge du test avance sans arrondi.
                auto out = backend->render(QString::fromLatin1(dev), 240);
                if (sink)
                    sink->insert(sink->end(), out.begin(), out.end());
                clock.advance(Duration(5000));
                if (done())
                    return true;
                if (i % 8 == 0)
                    QTest::qWait(1);
            }
            return false;
        }
    };

private slots:
    void initTestCase()
    {
        m_tone = m_dir.filePath(QStringLiteral("tone.wav"));
        test::ToneSpec t{m_tone, "wav", "pcm_f32le", 48000, 2, 24000, {440.0, 660.0}, 0.5};
        QVERIFY(test::writeTones(t).isEmpty());
        m_long = m_dir.filePath(QStringLiteral("long.wav"));
        test::ToneSpec l{m_long, "wav", "pcm_f32le", 48000, 2, 144000, {440.0, 660.0}, 0.5};
        QVERIFY(test::writeTones(l).isEmpty());
    }

    void playsToTheEndExactly()
    {
        // Chargement, démarrage, lecture complète, fin normale ; contenu identique à la source.
        Rig r;
        QCOMPARE(r.engine->createInstance(r.spec(m_tone)).error().code, ErrorCode::NotFound); // aucun patch
        QVERIFY(r.engine->applyPatch({entry("Principale", "carte-a", 0, 2)}).ok());
        auto inst = r.engine->createInstance(r.spec(m_tone));
        QVERIFY(inst.ok());
        auto& p = *inst.value();
        QVERIFY(p.load().ok());
        QCOMPARE(p.snapshot().state, PlaybackState::Ready);
        QCOMPARE(p.snapshot().duration, std::optional<MediaTime>(MediaTime(500000)));
        QVERIFY(p.start(r.clock.now()).ok());
        std::vector<float> out;
        QVERIFY(r.renderUntil("carte-a", [&] { return p.snapshot().state == PlaybackState::Ended; }, 2000, &out));
        // Trames non nulles = 24 000 (fin exacte), et la première est celle de la source.
        size_t first = out.size(), last = 0;
        for (size_t i = 0; i < out.size(); i += 2)
            if (out[i] != 0.0f || out[i + 1] != 0.0f) {
                first = std::min(first, i / 2);
                last = i / 2;
            }
        QVERIFY(first < out.size());
        QVERIFY2(last - first + 1 >= 23999 && last - first + 1 <= 24000, qPrintable(QString::number(last - first + 1)));
        // Le sinus vaut 0 à la trame 0 de la source : la première trame non nulle est la trame 1.
        QVERIFY(std::abs(out[(first + 9) * 2] - 0.5f * float(std::sin(2 * M_PI * 440.0 * 10 / 48000))) < 1e-5f);
        QVERIFY(!p.snapshot().error);
    }

    void naturalEndOfAShortenedCueIsFaded()
    {
        // K46 (essai Mac) : le fondu de sortie s'entend aussi à la fin naturelle d'une cue
        // raccourcie (Fin réglée), sans rien couper : la fin reste exacte.
        Rig r;
        QVERIFY(r.engine->applyPatch({entry("Principale", "carte-a", 0, 2)}).ok());
        AudioSourceSpec spec = r.spec(m_tone);
        spec.out = MediaTime(250000);    // 12 000 trames sur 24 000
        spec.fadeOut = Duration(100000); // 4 800 trames, linéaire
        auto inst = r.engine->createInstance(spec);
        QVERIFY(inst.ok());
        auto& p = *inst.value();
        QVERIFY(p.load().ok());
        QVERIFY(p.start(r.clock.now()).ok());
        std::vector<float> out;
        QVERIFY(r.renderUntil("carte-a", [&] { return p.snapshot().state == PlaybackState::Ended; }, 2000, &out));
        size_t first = out.size();
        for (size_t i = 0; i < out.size(); i += 2)
            if (out[i] != 0.0f) {
                first = i / 2;
                break;
            }
        QVERIFY(first < out.size());
        const size_t end = first - 1 + 12000; // la trame 0 de la source (sinus nul) est juste avant « first »
        QVERIFY(end * 2 <= out.size());
        const auto peak = [&](size_t from, size_t to) {
            float m = 0;
            for (size_t f = from; f < to; ++f)
                m = std::max(m, std::fabs(out[f * 2]));
            return m;
        };
        QVERIFY2(peak(end - 4800 - 2400, end - 4800) > 0.45f, "avant le fondu : pleine amplitude");
        const float middle = peak(end - 2400 - 120, end - 2400 + 120);
        QVERIFY2(middle > 0.2f && middle < 0.3f, qPrintable(QString::number(middle)));
        QVERIFY2(peak(end - 240, end) < 0.03f, "fin du fondu : presque muet");
        QCOMPARE(peak(end, out.size() / 2), 0.0f); // rien après la Fin
        QVERIFY(!p.snapshot().error);
    }

    void stopPauseResumeAndLevel()
    {
        Rig r;
        QVERIFY(r.engine->applyPatch({entry("Principale", "carte-a", 0, 2)}).ok());
        auto spec = r.spec(m_tone);
        spec.loop.count = 0; // infini : la fin ne viendra pas d'elle-même
        spec.fadeOut = Duration(50000);
        auto p = std::move(r.engine->createInstance(spec)).value();
        QVERIFY(p->start(r.clock.now()).ok()); // charge d'abord
        QVERIFY(r.renderUntil("carte-a", [&] { return p->snapshot().state == PlaybackState::Running; }));
        // Niveau −6,02 dB : crête divisée par deux.
        p->setLevel(-6.0206, Duration(0));
        std::vector<float> out;
        r.renderUntil("carte-a", [] { return false; }, 40, &out);
        float peak = 0;
        for (float x : out)
            peak = std::max(peak, std::fabs(x));
        QVERIFY2(std::abs(peak - 0.25f) < 0.01f, qPrintable(QString::number(peak)));
        // Pause : silence après le micro-fondu ; reprise : le son revient.
        p->pause();
        QCOMPARE(p->snapshot().state, PlaybackState::Paused);
        out.clear();
        r.renderUntil("carte-a", [] { return false; }, 20, &out);
        QVERIFY(std::all_of(out.end() - 512, out.end(), [](float x) { return x == 0.0f; }));
        p->resume();
        out.clear();
        r.renderUntil("carte-a", [] { return false; }, 20, &out);
        QVERIFY(std::any_of(out.end() - 512, out.end(), [](float x) { return x != 0.0f; }));
        // STOP en mode fondu : fondu de sortie de la cue (50 ms), puis arrêt.
        p->stop(StopMode::Fade, Duration(0));
        QCOMPARE(p->snapshot().state, PlaybackState::Fading);
        QVERIFY(r.renderUntil("carte-a", [&] { return p->snapshot().state == PlaybackState::Stopped; }));
    }

    void neverFallsBackToAnotherOutput()
    {
        // 6c : une cue sans sortie, ou dont la sortie n'est pas reliée, échoue avec un message ;
        // elle n'est jamais jouée sur une autre sortie du patch, et aucune voix n'est créée.
        Rig r;
        QVERIFY(r.engine->applyPatch({entry("Façade", "carte-a", 0, 2)}).ok());
        auto none = r.spec(m_tone);
        none.output = AudioOutputId{};
        auto refused = r.engine->createInstance(none);
        QCOMPARE(refused.error().code, ErrorCode::InvalidArgument);
        QVERIFY2(refused.error().message.contains(QStringLiteral("rien n'a été joué")), qPrintable(refused.error().message));
        auto other = r.spec(m_tone);
        other.output = AudioOutputId{QStringLiteral("Retours")};
        refused = r.engine->createInstance(other);
        QCOMPARE(refused.error().code, ErrorCode::NotFound);
        QVERIFY2(refused.error().message.contains(QStringLiteral("non reliée sur cette machine")), qPrintable(refused.error().message));
        auto routed = r.spec(m_tone);
        routed.output = AudioOutputId{QStringLiteral("Façade")};
        routed.routing = {{0, AudioOutputId{QStringLiteral("Retours")}, 0, 0.0}}; // la matrice vise une sortie non reliée
        QCOMPARE(r.engine->createInstance(routed).error().code, ErrorCode::NotFound);
        std::vector<float> out;
        r.renderUntil("carte-a", [] { return false; }, 10, &out);
        QVERIFY(std::all_of(out.begin(), out.end(), [](float v) { return v == 0.0f; })); // silence sur la sortie reliée
    }

    void routingToChannelsOfALogicalOutput()
    {
        // « Retours » = canaux 2 et 3 de carte-b : la source y va, rien sur 0 et 1.
        Rig r;
        QVERIFY(r.engine->applyPatch({entry("Façade", "carte-b", 0, 2), entry("Retours", "carte-b", 2, 2)}).ok());
        auto spec = r.spec(m_tone);
        spec.routing = {{0, AudioOutputId{QStringLiteral("Retours")}, 0, 0.0}, {1, AudioOutputId{QStringLiteral("Retours")}, 1, 0.0}};
        auto p = std::move(r.engine->createInstance(spec)).value();
        QVERIFY(p->start(r.clock.now()).ok());
        std::vector<float> out;
        r.renderUntil("carte-b", [] { return false; }, 40, &out);
        float peaks[4] = {};
        for (size_t i = 0; i < out.size(); ++i)
            peaks[i % 4] = std::max(peaks[i % 4], std::fabs(out[i]));
        QCOMPARE(peaks[0], 0.0f);
        QCOMPARE(peaks[1], 0.0f);
        QVERIFY(peaks[2] > 0.49f && peaks[3] > 0.49f);

        // Sans routage explicite, vers la sortie logique « Retours » : canaux 2 et 3 seulement.
        auto byName = r.spec(m_tone);
        byName.output = AudioOutputId{QStringLiteral("Retours")};
        auto q = std::move(r.engine->createInstance(byName)).value();
        p.reset(); // la première cue s'arrête
        QVERIFY(q->start(r.clock.now()).ok());
        out.clear();
        r.renderUntil("carte-b", [] { return false; }, 60, &out);
        float tail[4] = {};
        for (size_t i = out.size() / 2; i < out.size(); ++i) // seconde moitié : la première cue est arrêtée
            tail[i % 4] = std::max(tail[i % 4], std::fabs(out[i]));
        QCOMPARE(tail[0], 0.0f);
        QCOMPARE(tail[1], 0.0f);
        QVERIFY(tail[2] > 0.49f && tail[3] > 0.49f);

        // Une cue sur deux périphériques : refusée (décision du 2026-11-22).
        QVERIFY(r.engine->applyPatch({entry("Façade", "carte-a", 0, 2), entry("Retours", "carte-b", 2, 2)}).ok());
        spec.routing.push_back({0, AudioOutputId{QStringLiteral("Façade")}, 0, 0.0});
        auto refused = r.engine->createInstance(spec);
        QCOMPARE(refused.error().code, ErrorCode::InvalidArgument);
        QVERIFY(refused.error().message.contains(QStringLiteral("un seul périphérique")));
    }

    void startsAtTheRequestedInstant()
    {
        // start(maintenant + 10 ms) : la première trame jouée est 480 trames après la trame courante.
        Rig r;
        QVERIFY(r.engine->applyPatch({entry("Principale", "carte-a", 0, 2)}).ok());
        auto p = std::move(r.engine->createInstance(r.spec(m_tone))).value();
        QVERIFY(p->load().ok());
        std::vector<float> out;
        r.renderUntil("carte-a", [] { return false; }, 4, &out); // 960 trames de silence
        QVERIFY(p->start(r.clock.now() + Duration(10000)).ok());
        const size_t before = out.size() / 2;
        r.renderUntil("carte-a", [] { return false; }, 8, &out);
        size_t first = 0;
        for (size_t i = before; i < out.size() / 2; ++i)
            if (out[i * 2] != 0.0f || out[i * 2 + 1] != 0.0f) {
                first = i;
                break;
            }
        // Le premier échantillon d'un sinus vaut 0 : la première trame non nulle est la suivante.
        QCOMPARE(long(first) - long(before), 480L + 1);
    }

    void startsOfOneGroupShareTheSameSampleEvenAcrossARender()
    {
        // K47 (6 ms d'écart mesurés sur un vrai Mac) : deux cues du même fichier lancées par le
        // même GO, avec un rendu de la sortie entre les deux start(). Dans un groupe d'ordres,
        // elles partent au même échantillon : la sortie vaut exactement deux fois le fichier dès
        // la première trame.
        Rig r;
        QVERIFY(r.engine->applyPatch({entry("Principale", "carte-a", 0, 2)}).ok());
        auto p1 = std::move(r.engine->createInstance(r.spec(m_tone))).value();
        auto p2 = std::move(r.engine->createInstance(r.spec(m_tone))).value();
        QVERIFY(p1->load().ok());
        QVERIFY(p2->load().ok());
        std::vector<float> out;
        r.renderUntil("carte-a", [] { return false; }, 4, &out);
        const ClockTime at = r.clock.now(); // instant logique commun aux deux départs
        r.engine->beginStartGroup();
        QVERIFY(p1->start(at).ok());
        r.renderUntil("carte-a", [] { return false; }, 1, &out); // un tampon passe entre les deux
        QVERIFY(p2->start(at).ok());
        r.engine->endStartGroup();
        const size_t before = out.size() / 2;
        r.renderUntil("carte-a", [] { return false; }, 8, &out);
        size_t first = 0;
        for (size_t i = 0; i < out.size() / 2; ++i)
            if (out[i * 2] != 0.0f || out[i * 2 + 1] != 0.0f) {
                first = i;
                break;
            }
        QVERIFY(first >= before); // rien avant la libération du groupe
        // Le premier échantillon d'un sinus vaut 0 : la trame first − 1 est le début du fichier.
        const size_t start = first - 1;
        float worst = 0.0f;
        for (size_t k = 0; k < 1200; ++k)
            for (int ch = 0; ch < 2; ++ch)
                worst = std::max(worst, std::fabs(out[(start + k) * 2 + size_t(ch)] - 2.0f * sine(ch, std::int64_t(k))));
        QVERIFY2(worst < 1e-4f, qPrintable(QString::number(worst)));
    }

    // Fichier « rampe » : 4 s en float 32 bits, stéréo, la valeur monte de −0,4 à +0,4 : chaque
    // trame dit sa position (au rééchantillonneur près, sans effet loin du saut de bouclage).
    static void writeRamp(const QString& path)
    {
        constexpr int frames = 4 * 48000;
        QByteArray data;
        data.reserve(frames * 8);
        for (int i = 0; i < frames; ++i) {
            const float v = float(double(i) / frames * 0.8 - 0.4);
            data.append(reinterpret_cast<const char*>(&v), 4).append(reinterpret_cast<const char*>(&v), 4);
        }
        const auto u32 = [](quint32 x) { return QByteArray(reinterpret_cast<const char*>(&x), 4); };
        const auto u16 = [](quint16 x) { return QByteArray(reinterpret_cast<const char*>(&x), 2); };
        QByteArray wav = "RIFF" + u32(quint32(36 + data.size())) + "WAVEfmt " + u32(16) + u16(3) + u16(2) + u32(48000)
                         + u32(48000 * 8) + u16(8) + u16(32) + "data" + u32(quint32(data.size())) + data;
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        QCOMPARE(f.write(wav), qint64(wav.size()));
    }

    void twoCardsStartTogetherAndStayAligned()
    {
        // Synchronisation entre cartes, cartes simulées : « carte-b » va 100 ppm plus vite que
        // « carte-a » et annonce 11 ms de retard contre 3 ms. Les deux cues d'un même GO doivent
        // faire entendre le même échantillon au même instant, au départ et une minute plus tard
        // (sans correction : 8 ms d'écart au départ, puis 6 ms de dérive par minute).
        const QString ramp = m_dir.filePath(QStringLiteral("ramp.wav"));
        writeRamp(ramp);
        Rig r;
        r.backend->latencies = {{QStringLiteral("carte-a"), std::chrono::microseconds(3000)},
                                {QStringLiteral("carte-b"), std::chrono::microseconds(11000)}};
        QVERIFY(r.engine->applyPatch({entry("A", "carte-a", 0, 2), entry("B", "carte-b", 0, 2)}).ok());
        struct Card {
            const char* id;
            double periodUs, latencyUs, next;
            std::vector<std::pair<double, float>> heard; // (instant d'écoute, canal 0), fenêtres seulement
        };
        Card a{"carte-a", 5000.0, 3000.0, 1e6, {}};
        Card b{"carte-b", 5000.0 / (1.0 + 100e-6), 11000.0, 1e6 + 1234.0, {}};
        std::vector<std::pair<double, double>> windows; // [début, fin[ des instants d'écoute gardés
        int renders = 0;
        const auto run = [&](double untilUs) {
            while (std::min(a.next, b.next) < untilUs) {
                Card& c = a.next <= b.next ? a : b;
                r.clock.set(ClockTime(Duration(std::llround(c.next))));
                const auto out = r.backend->render(QString::fromLatin1(c.id), 240);
                for (int j = 0; j < 240; ++j) {
                    const double t = c.next + j * c.periodUs / 240.0 + c.latencyUs;
                    for (const auto& w : windows)
                        if (t >= w.first && t < w.second)
                            c.heard.emplace_back(t, out[size_t(j) * (out.size() / 240)]);
                }
                c.next += c.periodUs;
                if (++renders % 8 == 0)
                    QTest::qWait(1); // le thread de décodage remplit les anneaux
            }
        };
        run(6e6); // horloges filtrées établies
        AudioSourceSpec sa = r.spec(ramp), sb = r.spec(ramp);
        sa.output = AudioOutputId{QStringLiteral("A")};
        sb.output = AudioOutputId{QStringLiteral("B")};
        sa.loop.count = sb.loop.count = 0; // en boucle
        auto pa = std::move(r.engine->createInstance(sa)).value();
        auto pb = std::move(r.engine->createInstance(sb)).value();
        QVERIFY(pa->load().ok());
        QVERIFY(pb->load().ok());
        const ClockTime at = r.clock.now();
        r.engine->beginStartGroup();
        QVERIFY(pa->start(at).ok());
        QVERIFY(pb->start(at).ok());
        r.engine->endStartGroup();
        // Instant d'écoute du départ : première trame non nulle de « carte-a ».
        windows = {{0.0, 1e12}};
        run(r.clock.now().time_since_epoch().count() + 200000.0);
        double startUs = 0.0;
        for (const auto& [t, v] : a.heard)
            if (v != 0.0f) {
                startUs = t;
                break;
            }
        QVERIFY(startUs > 0.0);
        // Fenêtres au milieu de la rampe (loin du saut de bouclage) : 1,5 s puis 61,5 s après.
        windows = {{startUs + 1.5e6, startUs + 1.55e6}, {startUs + 61.5e6, startUs + 61.55e6}};
        a.heard.clear();
        b.heard.clear();
        run(startUs + 62e6);
        const auto positionAt = [](const Card& c, double t) -> std::optional<double> {
            for (size_t i = 1; i < c.heard.size(); ++i)
                if (c.heard[i - 1].first <= t && t < c.heard[i].first) {
                    const auto& [t0, v0] = c.heard[i - 1];
                    const auto& [t1, v1] = c.heard[i];
                    const double v = v0 + (v1 - v0) * (t - t0) / (t1 - t0);
                    return (v + 0.4) / 0.8 * 4 * 48000;
                }
            return std::nullopt;
        };
        r.engine->logDiagnosticsForTest();
        for (const double t : {startUs + 1.52e6, startUs + 61.52e6}) {
            const auto heardA = positionAt(a, t), heardB = positionAt(b, t);
            QVERIFY(heardA && heardB);
            const double offset = *heardA - *heardB; // en trames
            qInfo().noquote() << QStringLiteral("à %1 s : écart %2 trame(s)").arg((t - startUs) / 1e6, 0, 'f', 2).arg(offset, 0, 'f', 3);
            QVERIFY2(std::fabs(offset) < 2.0, qPrintable(QString::number(offset)));
        }
    }

    void cardOutOfThePatchNoLongerDelaysTheStart()
    {
        // Mac réel (2026-12-13) : la sortie a été déplacée des haut-parleurs vers un casque
        // Bluetooth ; les haut-parleurs restaient ouverts et chaque GO attendait le casque (0,22 s)
        // comme s'il fallait synchroniser deux cartes. Seules les cartes du patch comptent.
        const QString ramp = m_dir.filePath(QStringLiteral("ramp.wav"));
        writeRamp(ramp);
        Rig r;
        r.backend->latencies = {{QStringLiteral("carte-a"), std::chrono::microseconds(3000)},
                                {QStringLiteral("carte-b"), std::chrono::microseconds(200000)}};
        QVERIFY(r.engine->applyPatch({entry("A", "carte-a", 0, 2), entry("B", "carte-b", 0, 2)}).ok());
        double next[2] = {1e6, 1e6 + 1234.0};
        const char* ids[2] = {"carte-a", "carte-b"};
        std::vector<std::pair<double, float>> heardA;
        int renders = 0;
        const auto run = [&](double untilUs, bool keep) {
            while (std::min(next[0], next[1]) < untilUs) {
                const int c = next[0] <= next[1] ? 0 : 1;
                r.clock.set(ClockTime(Duration(std::llround(next[c]))));
                const auto out = r.backend->render(QString::fromLatin1(ids[c]), 240);
                if (c == 0 && keep)
                    for (int j = 0; j < 240; ++j)
                        heardA.emplace_back(next[0] + j * 5000.0 / 240.0 + 3000.0, out[size_t(j) * (out.size() / 240)]);
                next[c] += 5000.0;
                if (++renders % 8 == 0)
                    QTest::qWait(1);
            }
        };
        // Délai entre l'ordre et le premier échantillon entendu sur « carte-a ».
        const auto startDelayMs = [&]() -> double {
            AudioSourceSpec sa = r.spec(ramp);
            sa.output = AudioOutputId{QStringLiteral("A")};
            auto pa = std::move(r.engine->createInstance(sa)).value();
            if (!pa->load().ok())
                return -1.0;
            heardA.clear();
            const double atUs = double(r.clock.now().time_since_epoch().count());
            r.engine->beginStartGroup();
            const bool started = pa->start(r.clock.now()).ok();
            r.engine->endStartGroup();
            if (!started)
                return -1.0;
            run(atUs + 400000.0, true);
            for (const auto& [t, v] : heardA)
                if (v != 0.0f)
                    return (t - atUs) / 1000.0;
            return -1.0;
        };
        run(12e6, false); // horloges filtrées établies (10 s)
        const double both = startDelayMs();
        QVERIFY2(both >= 200.0, qPrintable(QString::number(both))); // deux cartes du patch : on attend la plus lente
        QVERIFY(r.engine->applyPatch({entry("A", "carte-a", 0, 2)}).ok()); // « carte-b » reste ouverte, hors du patch
        run(next[0] + 500000.0, false);
        const double alone = startDelayMs();
        QVERIFY2(alone > 0.0 && alone < 30.0, qPrintable(QString::number(alone)));
    }

    void snapshotGivesPositionWithinThePlayedPass()
    {
        // Étape 6a (progression) : la position est donnée dans la passe réellement jouée (et non
        // décodée, qui a de l'avance), à partir du début de la zone ; elle est figée en pause.
        Rig r;
        QVERIFY(r.engine->applyPatch({entry("Principale", "carte-a", 0, 2)}).ok());
        auto spec = r.spec(m_tone); // 0,5 s
        spec.loop.count = 0;
        auto p = std::move(r.engine->createInstance(spec)).value();
        QVERIFY(p->start(r.clock.now()).ok());
        MediaTime last{0};
        int lastPass = 0;
        bool sawPass2 = false;
        QVERIFY(r.renderUntil("carte-a", [&]() -> bool {
            const auto snap = p->snapshot();
            if (snap.loopIndex < lastPass || (snap.loopIndex == lastPass && snap.position < last))
                qFatal("position qui recule");
            if (snap.loopIndex > lastPass) {
                // Passage observé au plus un tampon (240 trames = 5 ms) après la jonction.
                if (snap.position >= MediaTime(5000))
                    qFatal("jonction de passe mal placée : %lld µs", static_cast<long long>(snap.position.count()));
                if (snap.loopIndex == 2)
                    sawPass2 = true;
            }
            if (snap.position >= MediaTime(500000))
                qFatal("position au-delà de la passe");
            last = snap.position;
            lastPass = snap.loopIndex;
            return snap.loopIndex == 2 && snap.position > MediaTime(100000);
        }));
        QVERIFY(sawPass2);
        // Pause : la position ne bouge plus.
        p->pause();
        (void)r.renderUntil("carte-a", [] { return false; }, 10);
        const auto frozen = p->snapshot();
        (void)r.renderUntil("carte-a", [] { return false; }, 20);
        QCOMPARE(p->snapshot().position, frozen.position);
        QCOMPARE(p->snapshot().loopIndex, 2);
        p->stop(StopMode::Immediate, Duration(0));
    }

    void metersGivePeaksAndClipsOfOutputsAndCues()
    {
        // Vumètres (étape 6a) : crête de chaque canal de sortie et de chaque cue, écrêtages
        // cumulés ; une lecture remet les crêtes à zéro, jamais le compte des écrêtages.
        Rig r;
        QVERIFY(r.engine->applyPatch({entry("Principale", "carte-a", 0, 2)}).ok());
        auto spec = r.spec(m_tone); // amplitude 0,5 sur les deux canaux (−6 dBFS)
        spec.loop.count = 0;
        auto p = std::move(r.engine->createInstance(spec)).value();
        QVERIFY(p->start(r.clock.now()).ok());
        QVERIFY(r.renderUntil("carte-a", [&] { return p->snapshot().state == PlaybackState::Running; }));
        // Accumule les lectures (chacune remet les crêtes à zéro) pendant quelques rendus.
        const auto gather = [&](int buffers) {
            AudioMeters total;
            for (int i = 0; i < buffers; ++i) {
                (void)r.renderUntil("carte-a", [] { return false; }, 1);
                QTest::qWait(3); // le thread de contrôle relève toutes les 2 ms
                AudioMeters m = r.engine->takeMeters();
                if (total.outputs.empty())
                    total = m;
                for (size_t o = 0; o < m.outputs.size() && o < total.outputs.size(); ++o)
                    for (size_t c = 0; c < m.outputs[o].channels.size(); ++c) {
                        auto& t = total.outputs[o].channels[c];
                        t.peak = std::max(t.peak, m.outputs[o].channels[c].peak);
                        t.clips = m.outputs[o].channels[c].clips;
                    }
                for (const auto& cm : m.cues)
                    for (auto& tc : total.cues)
                        if (tc.instance == cm.instance) {
                            tc.meter.peak = std::max(tc.meter.peak, cm.meter.peak);
                            tc.meter.clips = cm.meter.clips;
                        }
                if (total.cues.empty())
                    total.cues = m.cues;
            }
            return total;
        };
        AudioMeters m = gather(40);
        QCOMPARE(m.outputs.size(), size_t(1));
        QCOMPARE(m.outputs[0].deviceId, QStringLiteral("carte-a"));
        QCOMPARE(m.outputs[0].name, QStringLiteral("Nom lisible de carte-a"));
        QCOMPARE(m.outputs[0].channels.size(), size_t(2));
        for (const auto& ch : m.outputs[0].channels) {
            QVERIFY2(std::abs(ch.peak - 0.5f) < 0.01f, qPrintable(QString::number(ch.peak)));
            QCOMPARE(ch.clips, std::uint64_t(0));
        }
        QCOMPARE(m.cues.size(), size_t(1));
        QCOMPARE(m.cues[0].cue, spec.cue);
        QVERIFY2(std::abs(m.cues[0].meter.peak - 0.5f) < 0.01f, qPrintable(QString::number(m.cues[0].meter.peak)));
        QCOMPARE(m.cues[0].meter.clips, std::uint64_t(0));

        // +12 dB : crête 2,0 (au-delà de 0 dBFS) ; la sortie et la cue écrêtent.
        p->setLevel(12.0, Duration(0));
        m = gather(40);
        QVERIFY2(m.outputs[0].channels[0].peak > 1.9f, qPrintable(QString::number(m.outputs[0].channels[0].peak)));
        QVERIFY(m.outputs[0].channels[0].clips > 0);
        QVERIFY(m.cues[0].meter.clips > 0);
        const auto clips = m.outputs[0].channels[0].clips;
        // Retour à 0 dB, puis une lecture sans rendu : crêtes à zéro, écrêtages conservés.
        p->setLevel(0.0, Duration(0));
        (void)gather(10);
        QTest::qWait(10);
        m = r.engine->takeMeters();
        (void)r.engine->takeMeters();
        m = r.engine->takeMeters();
        QCOMPARE(m.outputs[0].channels[0].peak, 0.0f);
        QVERIFY(m.outputs[0].channels[0].clips >= clips);
        QVERIFY(m.cues[0].meter.clips > 0);
        p->stop(StopMode::Immediate, Duration(0));
    }

    void lostOutputStopsItsCuesAndComesBackEmpty()
    {
        Rig r;
        QVERIFY(r.engine->applyPatch({entry("Principale", "carte-a", 0, 2)}).ok());
        auto spec = r.spec(m_tone);
        spec.loop.count = 0;
        auto p = std::move(r.engine->createInstance(spec)).value();
        QVERIFY(p->start(r.clock.now()).ok());
        QVERIFY(r.renderUntil("carte-a", [&] { return p->snapshot().state == PlaybackState::Running; }));
        test::LogCapture log;
        auto waiting = std::move(r.engine->createInstance(spec)).value(); // préparée, pas démarrée
        QVERIFY(waiting->load().ok());
        const int opens = r.backend->opens.load();
        r.backend->lose(QStringLiteral("carte-a"));
        QTRY_COMPARE(p->snapshot().state, PlaybackState::Error);
        // P3-1 : l'instance en attente échoue aussi ; la démarrer renvoie la vraie cause.
        QTRY_COMPARE(waiting->snapshot().state, PlaybackState::Error);
        const auto refused = waiting->start(r.clock.now());
        QVERIFY(!refused.ok());
        QCOMPARE(refused.error().message, QStringLiteral("Sortie « Nom lisible de carte-a » perdue (débranchée ou retirée)."));
        // Journal : catégorie cueba.audio, nom lisible et identifiant (constat de la nuit du 22 au 23).
        QVERIFY2(log.contains(QStringLiteral("cueba.audio"), QStringLiteral("Sortie « Nom lisible de carte-a » perdue (carte-a)")),
                 qPrintable(log.lines().join(QLatin1Char('\n'))));
        // Message en français avec le nom lisible de la sortie, jamais l'identifiant technique.
        QCOMPARE(p->snapshot().error->message, QStringLiteral("Sortie « Nom lisible de carte-a » perdue (débranchée ou retirée)."));
        QVERIFY(!r.engine->createInstance(r.spec(m_tone)).ok()); // sortie perdue : refus clair
        // Retour : flux rouvert avec un mixeur neuf, silencieux ; l'ancienne cue reste arrêtée.
        r.backend->comeBack(QStringLiteral("carte-a"));
        QTRY_COMPARE(r.backend->opens.load(), opens + 1);
        QVERIFY(log.contains(QStringLiteral("cueba.audio"), QStringLiteral("Sortie « Nom lisible de carte-a » revenue : rouverte")));
        std::vector<float> out;
        r.renderUntil("carte-a", [] { return false; }, 20, &out);
        QVERIFY(std::all_of(out.begin(), out.end(), [](float x) { return x == 0.0f; }));
        QCOMPARE(p->snapshot().state, PlaybackState::Error);
        auto again = r.engine->createInstance(r.spec(m_tone));
        QVERIFY(again.ok());
        QVERIFY(again.value()->start(r.clock.now()).ok());
        QVERIFY(r.renderUntil("carte-a", [&] { return again.value()->snapshot().state == PlaybackState::Running; }));
    }

    // --- Étape 6b : déplacement dans une cue en cours ---

    void seekWhilePlayingIsSampleExactQuietAndKeepsTheInstance()
    {
        // Saut de ~0,2 s à 1,5 s pendant la lecture. Mesuré sur le rendu : l'ancienne voix baisse
        // sur 240 trames (5 ms), la nouvelle commence à la trame suivante, exactement à 1,5 s, et
        // monte sur 240 trames ; ensuite, le fichier à l'échantillon près. Silence (−60 dBFS) et
        // plus grand saut d'échantillon mesurés : ≤ 30 ms, aucun clic. Même instance, aucune fin.
        Rig r;
        QVERIFY(r.engine->applyPatch({entry("Principale", "carte-a", 0, 2)}).ok());
        auto p = std::move(r.engine->createInstance(r.spec(m_long))).value();
        std::vector<PlaybackEvent> events;
        auto sub = r.engine->subscribe([&](const PlaybackEvent& e) { events.push_back(e); });
        QVERIFY(p->start(r.clock.now()).ok());
        std::vector<float> out;
        QVERIFY(r.renderUntil("carte-a", [&] { return p->snapshot().position > MediaTime(200000); }, 2000, &out));
        const InstanceId id = p->id();
        test::LogCapture log;
        QVERIFY(p->seek(MediaTime(1500000)).ok());
        QCOMPARE(p->snapshot().state, PlaybackState::Running);
        QCOMPARE(p->id(), id);
        const size_t junction = out.size() / 2; // le saut s'applique au début du tampon suivant
        r.renderUntil("carte-a", [] { return false; }, 20, &out);
        // Nouvelle voix : trame 1,5 s × 48 000 = 72 000 du fichier, à junction + 240.
        for (size_t k = 0; k < 240; ++k)
            for (int c = 0; c < 2; ++c) {
                const float want = sine(c, 72000 + std::int64_t(k)) * float(k + 1) / 240.0f;
                const float got = out[(junction + 240 + k) * 2 + size_t(c)];
                // + reste de l'ancienne voix : nul à partir de junction + 240.
                QVERIFY2(std::fabs(got - want) < 1e-5f, qPrintable(QStringLiteral("montée, trame %1 : %2 au lieu de %3").arg(k).arg(got).arg(want)));
            }
        for (size_t k = 240; k < 2000; ++k)
            for (int c = 0; c < 2; ++c)
                QVERIFY2(std::fabs(out[(junction + 240 + k) * 2 + size_t(c)] - sine(c, 72000 + std::int64_t(k))) < 1e-5f,
                         qPrintable(QStringLiteral("trame %1").arg(k)));
        const long silence = longestSilence(out, 2, junction - 240, junction + 1000);
        const float step = largestStep(out, 2, junction - 240, junction + 1000);
        qInfo().noquote() << QStringLiteral("Saut : silence le plus long %1 trame(s) (%2 ms), plus grand saut d'échantillon %3")
                                 .arg(silence).arg(silence / 48.0, 0, 'f', 2).arg(step);
        QVERIFY2(silence <= 1440, qPrintable(QString::number(silence))); // 30 ms
        QVERIFY2(step < 0.05f, qPrintable(QString::number(step)));        // pente maximale du signal : 0,043
        // Position : 1,5 s plus ce qui a été joué depuis ; une seule instance active.
        const auto snap = p->snapshot();
        QVERIFY2(snap.position >= MediaTime(1500000) && snap.position < MediaTime(1700000), qPrintable(QString::number(snap.position.count())));
        QCOMPARE(r.engine->active().size(), size_t(1));
        QTRY_VERIFY(log.contains(QStringLiteral("cueba.audio"), QStringLiteral("Saut de 00:00.")));
        QVERIFY(log.contains(QStringLiteral("cueba.audio"), QStringLiteral("à 00:01.5 : premier échantillon remis à « Nom lisible de carte-a »")));
        // Aucune fin ni arrêt annoncé à la cue pour la voix qui a cédé.
        r.engine->deliverPendingEvents();
        for (const PlaybackEvent& e : events)
            QVERIFY(e.type != PlaybackEvent::Type::Ended && e.snapshot.state != PlaybackState::Stopped);
        p->stop(StopMode::Immediate, Duration(0));
        QVERIFY(r.renderUntil("carte-a", [&] { return p->snapshot().state == PlaybackState::Stopped; }));
    }

    void seekWhilePausedThenResume()
    {
        // En pause : la position change tout de suite, rien ne joue ; la reprise part de là.
        Rig r;
        QVERIFY(r.engine->applyPatch({entry("Principale", "carte-a", 0, 2)}).ok());
        auto p = std::move(r.engine->createInstance(r.spec(m_long))).value();
        QVERIFY(p->start(r.clock.now()).ok());
        // L'état « en cours » arrive par le fil de contrôle, parfois après la position (Mac lent
        // de GitHub, 2026-12-13) : on attend les deux, sinon la pause ne s'appliquerait pas.
        QVERIFY(r.renderUntil("carte-a", [&] {
            return p->snapshot().position > MediaTime(100000) && p->snapshot().state == PlaybackState::Running;
        }));
        p->pause();
        r.renderUntil("carte-a", [] { return false; }, 4);
        QVERIFY(p->seek(MediaTime(2000000)).ok());
        QCOMPARE(p->snapshot().state, PlaybackState::Paused);
        QCOMPARE(p->snapshot().position, MediaTime(2000000));
        std::vector<float> out;
        r.renderUntil("carte-a", [] { return false; }, 20, &out);
        QVERIFY(std::all_of(out.begin(), out.end(), [](float x) { return x == 0.0f; }));
        QCOMPARE(p->snapshot().position, MediaTime(2000000));
        // Un second saut en pause : pareil.
        QVERIFY(p->seek(MediaTime(1000000)).ok());
        QCOMPARE(p->snapshot().position, MediaTime(1000000));
        out.clear();
        p->resume();
        r.renderUntil("carte-a", [] { return false; }, 10, &out);
        // Après le micro-fondu de reprise (240 trames) : le fichier depuis 1 s, exactement.
        size_t first = 0;
        while (first < out.size() / 2 && out[first * 2] == 0.0f && out[first * 2 + 1] == 0.0f)
            ++first;
        --first; // à 1 s pile, la sinusoïde vaut 0 sur les deux canaux : la reprise commence une trame avant
        for (size_t k = 300; k < 1500; ++k)
            QVERIFY2(std::fabs(out[(first + k) * 2] - sine(0, 48000 + std::int64_t(k))) < 1e-5f, qPrintable(QStringLiteral("trame %1").arg(k)));
        QCOMPARE(p->snapshot().state, PlaybackState::Running);
    }

    void seekInAnInfiniteLoopKeepsThePass()
    {
        // Boucle infinie : le saut se fait dans la passe en cours, qui est gardée ; les passes
        // suivantes viennent normalement.
        Rig r;
        QVERIFY(r.engine->applyPatch({entry("Principale", "carte-a", 0, 2)}).ok());
        auto spec = r.spec(m_tone); // 0,5 s
        spec.loop.count = 0;
        auto p = std::move(r.engine->createInstance(spec)).value();
        QVERIFY(p->start(r.clock.now()).ok());
        QVERIFY(r.renderUntil("carte-a", [&] { return p->snapshot().loopIndex == 2 && p->snapshot().position > MediaTime(50000); }));
        QVERIFY(p->seek(MediaTime(400000)).ok());
        QCOMPARE(p->snapshot().loopIndex, 2);
        QCOMPARE(p->snapshot().position, MediaTime(400000));
        QVERIFY(r.renderUntil("carte-a", [&] { return p->snapshot().loopIndex == 3; }));
        QVERIFY(r.renderUntil("carte-a", [&] { return p->snapshot().loopIndex == 4; }));
        // Boucle de 3 passes : un saut dans la 2ᵉ ne rend pas de passe en plus.
        auto three = r.spec(m_tone);
        three.loop.count = 3;
        auto q = std::move(r.engine->createInstance(three)).value();
        p.reset();
        QVERIFY(q->start(r.clock.now()).ok());
        QVERIFY(r.renderUntil("carte-a", [&] { return q->snapshot().loopIndex == 1 && q->snapshot().position > MediaTime(50000); }));
        QVERIFY(q->seek(MediaTime(100000)).ok());
        QCOMPARE(q->snapshot().loopIndex, 1);
        QVERIFY(r.renderUntil("carte-a", [&] { return q->snapshot().state == PlaybackState::Ended; }));
        QCOMPARE(q->snapshot().loopIndex, 2);
    }

    void seekIsRefusedOutOfBoundsAndWhileStopping()
    {
        Rig r;
        QVERIFY(r.engine->applyPatch({entry("Principale", "carte-a", 0, 2)}).ok());
        auto spec = r.spec(m_long);
        spec.in = MediaTime(500000);  // Début 0,5 s
        spec.out = MediaTime(2500000); // Fin 2,5 s : zone de 2 s
        spec.fadeOut = Duration(200000);
        auto p = std::move(r.engine->createInstance(spec)).value();
        QVERIFY(p->start(r.clock.now()).ok());
        QVERIFY(r.renderUntil("carte-a", [&] { return p->snapshot().state == PlaybackState::Running; }));
        auto beyond = p->seek(MediaTime(2000000));
        QVERIFY(!beyond.ok());
        QCOMPARE(beyond.error().message, QStringLiteral("Position au-delà de la Fin (00:02.0) : pas de déplacement."));
        auto before = p->seek(MediaTime(-1));
        QVERIFY(!before.ok());
        QCOMPARE(before.error().message, QStringLiteral("Position avant le Début : pas de déplacement."));
        QCOMPARE(p->snapshot().state, PlaybackState::Running); // la cue continue
        QVERIFY(p->seek(MediaTime(1999000)).ok());              // juste avant la Fin : accepté
        p->stop(StopMode::Fade, Duration(0));
        auto stopping = p->seek(MediaTime(100000));
        QVERIFY(!stopping.ok());
        QCOMPARE(stopping.error().message, QStringLiteral("La cue s'arrête : pas de déplacement."));
        QVERIFY(r.renderUntil("carte-a", [&] { return p->snapshot().state == PlaybackState::Stopped; }));
        QCOMPARE(p->seek(MediaTime(100000)).error().message, QStringLiteral("La cue ne joue pas : pas de déplacement."));
    }

    void seekDuringFadeInContinuesTheFade()
    {
        // Fondu d'entrée de 400 ms : un saut à 100 ms ne le recommence pas ; il continue dans le temps.
        Rig r;
        QVERIFY(r.engine->applyPatch({entry("Principale", "carte-a", 0, 2)}).ok());
        auto spec = r.spec(m_long);
        spec.fadeIn = Duration(400000);
        auto p = std::move(r.engine->createInstance(spec)).value();
        QVERIFY(p->start(r.clock.now()).ok());
        std::vector<float> out;
        QVERIFY(r.renderUntil("carte-a", [&] { return p->snapshot().position >= MediaTime(100000); }, 2000, &out));
        const size_t started = [&] {
            size_t f = 0;
            while (f < out.size() / 2 && out[f * 2] == 0.0f && out[f * 2 + 1] == 0.0f)
                ++f;
            return f;
        }();
        const size_t junction = out.size() / 2;
        QVERIFY(p->seek(MediaTime(2000000)).ok());
        r.renderUntil("carte-a", [] { return false; }, 40, &out);
        // 50 ms après la fin de la montée du saut : le gain est celui du fondu (linéaire, celui du
        // banc) à ce moment-là, et non celui d'un fondu recommencé.
        const size_t at = junction + 480 + 2400;
        const double t = double(at - started) / 19200.0; // 400 ms = 19 200 trames
        float peak = 0;
        for (size_t f = at; f < at + 120; ++f)
            peak = std::max(peak, std::fabs(out[f * 2]));
        QVERIFY2(t < 1.0 && std::fabs(peak - 0.5f * float(t)) < 0.01f,
                 qPrintable(QStringLiteral("t %1, crête %2").arg(t).arg(peak)));
    }

    void seekKeepsTheOutputAndItsRouting()
    {
        // 6c : la cue routée vers « Retours » (canaux 2 et 3 de carte-b) y reste après un saut ;
        // rien sur les canaux 0 et 1.
        Rig r;
        QVERIFY(r.engine->applyPatch({entry("Façade", "carte-b", 0, 2), entry("Retours", "carte-b", 2, 2)}).ok());
        auto spec = r.spec(m_long);
        spec.output = AudioOutputId{QStringLiteral("Retours")};
        spec.routing = {{0, AudioOutputId{QStringLiteral("Retours")}, 1, 0.0}, {1, AudioOutputId{QStringLiteral("Retours")}, 0, -6.0206}};
        auto p = std::move(r.engine->createInstance(spec)).value();
        QVERIFY(p->start(r.clock.now()).ok());
        QVERIFY(r.renderUntil("carte-b", [&] { return p->snapshot().position > MediaTime(100000); }));
        QVERIFY(p->seek(MediaTime(2000000)).ok());
        std::vector<float> out;
        r.renderUntil("carte-b", [] { return false; }, 40, &out);
        float peaks[4] = {};
        for (size_t i = 0; i < out.size(); ++i)
            peaks[i % 4] = std::max(peaks[i % 4], std::fabs(out[i]));
        QCOMPARE(peaks[0], 0.0f);
        QCOMPARE(peaks[1], 0.0f);
        QVERIFY2(std::fabs(peaks[3] - 0.5f) < 0.01f && std::fabs(peaks[2] - 0.25f) < 0.01f, qPrintable(QStringLiteral("%1 %2").arg(peaks[2]).arg(peaks[3])));
    }

    void seekAfterALostOutputIsRefusedAndErrorKeepsItsPosition()
    {
        // Sortie perdue : la cue est en échec, sa position (celle remise au périphérique) est
        // gardée ; un saut est refusé. Revenue : une nouvelle instance se lance et se déplace.
        Rig r;
        QVERIFY(r.engine->applyPatch({entry("Principale", "carte-a", 0, 2)}).ok());
        auto p = std::move(r.engine->createInstance(r.spec(m_long))).value();
        QVERIFY(p->start(r.clock.now()).ok());
        QVERIFY(r.renderUntil("carte-a", [&] { return p->snapshot().position > MediaTime(300000); }));
        r.backend->lose(QStringLiteral("carte-a"));
        QTRY_COMPARE(p->snapshot().state, PlaybackState::Error);
        const MediaTime at = p->snapshot().position;
        QVERIFY2(at >= MediaTime(300000) && at < MediaTime(400000), qPrintable(QString::number(at.count())));
        QCOMPARE(p->seek(MediaTime(100000)).error().message, QStringLiteral("La cue ne joue pas : pas de déplacement."));
        r.backend->comeBack(QStringLiteral("carte-a"));
        QTRY_VERIFY(r.engine->createInstance(r.spec(m_long)).ok());
        auto again = std::move(r.engine->createInstance(r.spec(m_long))).value();
        QVERIFY(again->load().ok());
        QVERIFY(again->seek(at).ok()); // relance à la position de l'échec (avant le démarrage)
        QVERIFY(again->start(r.clock.now()).ok());
        QVERIFY(r.renderUntil("carte-a", [&] { return again->snapshot().state == PlaybackState::Running; }));
        QVERIFY(again->seek(MediaTime(2000000)).ok());
        QVERIFY(again->snapshot().position >= MediaTime(2000000));
    }

    void lostOutputIsClosedBeforeItsSourcesAreReleased()
    {
        // Mac réel (2026-12-13) : casque Bluetooth éteint pendant la lecture. CoreAudio annonce la
        // sortie arrêtée mais continue d'appeler le rendu ; le moteur avait déjà libéré les sources
        // de ses voix : le mixeur lisait de la mémoire libérée (plantage). Le flux perdu doit être
        // fermé (rendu terminé, plus aucun appel) avant que la cue passe en échec.
        Rig r;
        QVERIFY(r.engine->applyPatch({entry("Principale", "carte-a", 0, 2)}).ok());
        auto p = std::move(r.engine->createInstance(r.spec(m_long))).value();
        QVERIFY(p->start(r.clock.now()).ok());
        QVERIFY(r.renderUntil("carte-a", [&] { return p->snapshot().state == PlaybackState::Running; }));
        const auto openCount = [&] {
            std::lock_guard l(r.backend->mutex);
            return std::count_if(r.backend->outputs.begin(), r.backend->outputs.end(),
                                 [](const auto& o) { return o.second.config.deviceId == QStringLiteral("carte-a"); });
        };
        QCOMPARE(openCount(), 1);
        r.backend->lose(QStringLiteral("carte-a"));
        QTRY_COMPARE(p->snapshot().state, PlaybackState::Error);
        QCOMPARE(openCount(), 0); // fermé avant l'échec de la cue, donc avant toute libération
        QCOMPARE(r.engine->outputStatus(QStringLiteral("carte-a"))->state, StreamState::Lost);
        p.reset(); // l'instance libérée : la source peut l'être aussi
        for (int i = 0; i < 20; ++i)
            r.backend->render(QStringLiteral("carte-a"), 480); // le « système » insiste : plus de rendu
        r.backend->comeBack(QStringLiteral("carte-a"));
        QTRY_COMPARE(openCount(), 1);
        auto again = std::move(r.engine->createInstance(r.spec(m_tone))).value();
        QVERIFY(again->start(r.clock.now()).ok());
        QVERIFY(r.renderUntil("carte-a", [&] { return again->snapshot().state == PlaybackState::Running; }));
    }

    void absentOutputIsNamedByThePatch()
    {
        // K42 (Windows réel, 2026-12-12) : une sortie absente à l'ouverture était désignée par
        // l'identifiant du système (« {0.0.0.00000000}.{d685…} »). Le patch donne son dernier nom.
        Rig r;
        AudioPatchEntry absent = entry("Principale", "carte-z", 0, 2);
        absent.deviceName = QStringLiteral("Casque (Realtek)");
        auto applied = r.engine->applyPatch({absent});
        QVERIFY(!applied.ok());
        QCOMPARE(applied.error().message, QStringLiteral("Sortie « Casque (Realtek) » absente."));
        // Une cue vers cette sortie échoue en la nommant de même.
        QString failure;
        if (auto created = r.engine->createInstance(r.spec(m_tone)); !created.ok())
            failure = created.error().message;
        else if (auto loaded = created.value()->load(); !loaded.ok())
            failure = loaded.error().message;
        else if (auto started = created.value()->start(r.clock.now()); !started.ok())
            failure = started.error().message;
        QCOMPARE(failure, QStringLiteral("Sortie « Casque (Realtek) » absente ou perdue."));
        // Sans nom connu (ancien réglage) : l'identifiant, faute de mieux.
        Rig bare;
        QCOMPARE(bare.engine->applyPatch({entry("Principale", "carte-z", 0, 2)}).error().message,
                 QStringLiteral("Sortie « carte-z » absente."));
    }

    void burstsOfTheSystemPeriodAreNotLate()
    {
        // K40 (Windows réel, 2026-12-12) : WASAPI partagé travaille par blocs de 10 ms que
        // miniaudio découpe en appels de 256 trames (5,3 ms) : deux appels collés, puis 10 ms
        // d'attente. Comparés à la période des appels, la moitié passait pour « en retard ».
        // Comparés à la période du système (annoncée par le backend), aucun ; un vrai trou si.
        Rig r;
        r.backend->systemPeriod = std::chrono::microseconds(10000);
        QVERIFY(r.engine->applyPatch({entry("Principale", "carte-a", 0, 2)}).ok());
        for (int i = 0; i < 200; ++i) {
            (void)r.backend->render(QStringLiteral("carte-a"), 256);
            (void)r.backend->render(QStringLiteral("carte-a"), 256);
            r.clock.advance(Duration(10000));
        }
        AudioDeviceDiagnostics d = r.engine->diagnostics().devices.at(0);
        QVERIFY(d.renders >= 400);
        QCOMPARE(d.lateRenders, std::uint64_t(0));
        r.clock.advance(Duration(10000)); // 20 ms sans appel : deux périodes du système
        (void)r.backend->render(QStringLiteral("carte-a"), 256);
        d = r.engine->diagnostics().devices.at(0);
        QCOMPARE(d.lateRenders, std::uint64_t(1));
    }

    void realCountersForP2AndDrift()
    {
        // Étape 8 (P2, N11) : compteurs réels par sortie. Avec l'horloge du test, chaque tampon de
        // 240 trames dure exactement 5 ms : aucun appel en retard, fréquence mesurée 48 000 Hz.
        // Un trou de 20 ms entre deux appels : un appel en retard. Un anneau de décodage minuscule
        // face à de gros tampons : sous-alimentations de la voix, comptées pour sa sortie.
        Rig r;
        QVERIFY(r.engine->applyPatch({entry("Principale", "carte-a", 0, 2)}).ok());
        auto spec = r.spec(m_tone);
        spec.loop.count = 0;
        auto p = std::move(r.engine->createInstance(spec)).value();
        QVERIFY(p->start(r.clock.now()).ok());
        (void)r.renderUntil("carte-a", [] { return false; }, 2400); // 12 s
        AudioDeviceDiagnostics d = r.engine->diagnostics().devices.at(0);
        QCOMPARE(d.lateRenders, std::uint64_t(0));
        QVERIFY(d.renders >= 2400);
        QVERIFY(d.measuredRate.has_value());
        QVERIFY2(std::fabs(*d.measuredRate - 48000.0) < 0.01, qPrintable(QString::number(*d.measuredRate, 'f', 4)));
        QVERIFY(d.measuredOver >= Duration(11000000));
        {
            // Journal : une ligne par sortie ouverte (appelée ici directement).
            test::LogCapture log;
            r.engine->logDiagnosticsForTest();
            QVERIFY2(log.contains(QStringLiteral("cueba.audio"), QStringLiteral("Mesures « Nom lisible de carte-a » : ")),
                     qPrintable(log.lines().join(QLatin1Char('\n'))));
            QVERIFY(log.contains(QStringLiteral("cueba.audio"), QStringLiteral("0 en retard (> 1,5 période)")));
            QVERIFY(log.contains(QStringLiteral("cueba.audio"), QStringLiteral("fréquence réelle 48000.000 Hz (0.00 ppm")));
        }
        // Un trou de 20 ms : un appel en retard, et la fréquence mesurée baisse (le trou compte :
        // une mesure de dérive n'est fiable qu'avec 0 appel en retard).
        r.clock.advance(Duration(20000));
        (void)r.backend->render(QStringLiteral("carte-a"), 240);
        d = r.engine->diagnostics().devices.at(0);
        QCOMPARE(d.lateRenders, std::uint64_t(1));
        QVERIFY(*d.measuredRate < 48000.0);
        p.reset();

        // Sous-alimentations : anneau de 10 ms, tampons de 4 096 trames.
        auto b = std::make_unique<TestBackend>();
        TestBackend* backend = b.get();
        backend->list = {device("carte-a", 2)};
        test::ManualClock clock;
        AudioEngine::Config config;
        config.bufferSeconds = 0.01;
        AudioEngine engine(std::move(b), clock, config);
        QVERIFY(engine.applyPatch({entry("Principale", "carte-a", 0, 2)}).ok());
        test::LogCapture log;
        auto q = std::move(engine.createInstance(r.spec(m_long))).value();
        QVERIFY(q->start(clock.now()).ok());
        for (int i = 0; i < 20; ++i) {
            (void)backend->render(QStringLiteral("carte-a"), 4096);
            clock.advance(Duration(85333));
        }
        QTRY_VERIFY(engine.diagnostics().devices.at(0).voiceUnderruns > 0);
        // K41 : dit au journal dès que cela se produit (heure, fichier, sortie), une ligne par
        // seconde au plus : ici, 20 rendus en moins d'une seconde donnent une seule ligne.
        QTRY_VERIFY(log.contains(QStringLiteral("cueba.audio"),
                                 QStringLiteral("Sous-alimentation de « long.wav » sur « Nom lisible de carte-a » (décodage en retard) : ")));
        const auto lines = log.lines().filter(QStringLiteral("Sous-alimentation de « long.wav »"));
        QCOMPARE(lines.size(), 1);
    }

    void panicWithFadeIsNotCutByTheStopsThatFollowAndASecondPanicCuts()
    {
        // 0.3.1 (décision de l'auteur) : PANIC en fondu. L'arrêt des cues qui suit aussitôt (fondu
        // de sortie de la cue, ici nul) ne coupe pas ce fondu ; un PANIC sans fondu, si.
        Rig r;
        QVERIFY(r.engine->applyPatch({entry("Principale", "carte-a", 0, 2)}).ok());
        auto spec = r.spec(m_long);
        spec.loop.count = 0;
        auto a = std::move(r.engine->createInstance(spec)).value();
        QVERIFY(a->start(r.clock.now()).ok());
        QVERIFY(r.renderUntil("carte-a", [&] { return a->snapshot().state == PlaybackState::Running; }));
        std::vector<float> out;
        r.renderUntil("carte-a", [] { return false; }, 4, &out);
        const size_t before = out.size() / 2;
        r.engine->panic(Duration(200000)); // 9 600 trames
        a->stop(StopMode::Fade, Duration(0)); // ce que fait la fin de la cue juste après
        r.renderUntil("carte-a", [] { return false; }, 20, &out); // 4 800 trames : mi-fondu
        const auto peak = [&](size_t from, size_t to) {
            float m = 0;
            for (size_t f = from; f < to && f * 2 < out.size(); ++f)
                m = std::max(m, std::fabs(out[f * 2]));
            return m;
        };
        QVERIFY2(peak(before + 2000, before + 2600) > 0.1f, "le fondu continue (pas de coupure par le STOP)");
        QVERIFY(a->snapshot().state == PlaybackState::Fading);
        const size_t cut = out.size() / 2;
        r.engine->panic(Duration(0)); // second appui
        r.renderUntil("carte-a", [] { return false; }, 4, &out);
        QCOMPARE(peak(cut + 240, out.size() / 2), 0.0f); // coupé dès le rendu suivant
        QVERIFY(r.renderUntil("carte-a", [&] { return a->snapshot().state == PlaybackState::Stopped; }));
    }

    void panicAndErrors()
    {
        Rig r;
        QVERIFY(r.engine->applyPatch({entry("Principale", "carte-a", 0, 2)}).ok());
        auto spec = r.spec(m_tone);
        spec.loop.count = 0;
        auto a = std::move(r.engine->createInstance(spec)).value();
        auto b = std::move(r.engine->createInstance(spec)).value();
        QVERIFY(a->start(r.clock.now()).ok() && b->start(r.clock.now()).ok());
        QVERIFY(r.renderUntil("carte-a", [&] { return b->snapshot().state == PlaybackState::Running; }));
        r.engine->panic(Duration(0));
        QVERIFY(r.renderUntil("carte-a", [&] {
            return a->snapshot().state == PlaybackState::Stopped && b->snapshot().state == PlaybackState::Stopped;
        }));
        // Fichier absent : erreur claire au chargement.
        auto missing = std::move(r.engine->createInstance(r.spec(m_dir.filePath(QStringLiteral("absent.wav"))))).value();
        const auto loaded = missing->load();
        QVERIFY(!loaded.ok());
        QVERIFY(loaded.error().message.startsWith(QStringLiteral("Lecture de « ")));
        QCOMPARE(missing->snapshot().state, PlaybackState::Error);
        // Instances détruites : la liste active se vide.
        a.reset();
        b.reset();
        missing.reset();
        QTRY_VERIFY(r.engine->active().empty());
    }
};

QTEST_GUILESS_MAIN(TstAudioEngine)
#include "tst_audioengine.moc"
