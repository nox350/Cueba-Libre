#include "TestAudioFiles.h"
#include "audio/AudioEngine.h"
#include "support/LogCapture.h"
#include "support/ManualClock.h"

#include <QTemporaryDir>
#include <QtTest>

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
        const int h = nextHandle++;
        outputs[h] = {c, r, makeStatus(StreamState::Running)};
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
    return {AudioOutputId{QString::fromUtf8(output)}, QString::fromUtf8(dev), first, count};
}

} // namespace

class TstAudioEngine : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    QString m_tone; // 0,5 s, 48 kHz, stéréo, 440 / 660 Hz, amplitude 0,5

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
