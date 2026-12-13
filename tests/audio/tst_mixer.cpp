#include "audio/rt/ClockFilter.h"
#include "audio/rt/Mixer.h"

#include <QtTest>

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <new>
#include <thread>
#include <vector>

// Compteur d'allocations global (critère N3) : actif seulement pendant les appels à render().
namespace {
std::atomic<bool> g_counting{false};
std::atomic<std::uint64_t> g_allocations{0};
} // namespace

void* operator new(std::size_t n)
{
    if (g_counting.load(std::memory_order_relaxed))
        g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n ? n : 1))
        return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

using namespace cueba::audio;

namespace {

constexpr int kRate = 48000;

// Source de test : un anneau rempli d'une suite connue, et son indicateur de fin.
struct Source {
    SpscRing ring;
    std::atomic<bool> eos{false};
    int channels;
    explicit Source(int ch, size_t frames = 1 << 16) : ring(frames * static_cast<size_t>(ch)), channels(ch) {}
    void push(const std::vector<float>& interleaved) { QCOMPARE(ring.write(interleaved.data(), interleaved.size()), interleaved.size()); }
    void pushConstant(float value, size_t frames) { push(std::vector<float>(frames * static_cast<size_t>(channels), value)); }
};

struct Bench {
    Mixer mixer;
    std::vector<float> out;
    explicit Bench(int outCh = 2, int voices = 8) : mixer(Mixer::Config{outCh, kRate, voices, 8192, 256}) {}
    int add(Source& s, std::uint64_t startFrame = 0, std::uint32_t fadeIn = 0, FadeCurve curve = FadeCurve::Linear)
    {
        const int v = mixer.allocateVoice();
        MixerCommand setup;
        setup.type = MixerCommand::Type::Setup;
        setup.voice = v;
        setup.ring = &s.ring;
        setup.endOfStream = &s.eos;
        setup.sourceChannels = s.channels;
        mixer.post(setup);
        MixerCommand start;
        start.type = MixerCommand::Type::Start;
        start.voice = v;
        start.frame = startFrame;
        start.frames = fadeIn;
        start.curve = curve;
        mixer.post(start);
        return v;
    }
    void post(MixerCommand::Type type, int voice, std::uint32_t frames = 0, float gain = 1.0f, FadeCurve curve = FadeCurve::Linear)
    {
        MixerCommand c;
        c.type = type;
        c.voice = voice;
        c.frames = frames;
        c.gain = gain;
        c.curve = curve;
        mixer.post(c);
    }
    // Rend n trames et renvoie le tampon (entrelacé).
    const std::vector<float>& render(std::uint32_t n)
    {
        out.assign(static_cast<size_t>(n) * static_cast<size_t>(mixer.config().outputChannels), -99.0f);
        mixer.render(out.data(), n);
        return out;
    }
    std::vector<MixerEvent> events()
    {
        std::vector<MixerEvent> e;
        MixerEvent x;
        while (mixer.pollEvent(x))
            e.push_back(x);
        return e;
    }
    float at(std::uint32_t frame, int ch) const { return out[frame * static_cast<size_t>(mixer.config().outputChannels) + static_cast<size_t>(ch)]; }
};

bool near(float a, float b, float eps = 1e-6f) { return std::fabs(a - b) <= eps; }

} // namespace

class TstMixer : public QObject {
    Q_OBJECT
private slots:
    void ringWrapsAndKeepsOrder()
    {
        SpscRing r(10);
        QCOMPARE(r.capacity(), size_t(16));
        std::vector<float> a(12), b(12);
        for (int i = 0; i < 12; ++i)
            a[size_t(i)] = float(i);
        QCOMPARE(r.write(a.data(), 12), size_t(12));
        QCOMPARE(r.read(b.data(), 8), size_t(8));
        QCOMPARE(r.write(a.data(), 12), size_t(12)); // passe le bord
        QCOMPARE(r.writable(), size_t(0));
        QCOMPARE(r.write(a.data(), 1), size_t(0)); // plein : rien n'est écrasé
        std::vector<float> c(16);
        QCOMPARE(r.read(c.data(), 16), size_t(16));
        for (int i = 0; i < 4; ++i)
            QCOMPARE(c[size_t(i)], float(8 + i));
        for (int i = 0; i < 12; ++i)
            QCOMPARE(c[size_t(4 + i)], float(i));
        QCOMPARE(r.read(c.data(), 1), size_t(0));

        SpscQueue<MixerEvent> q(3);
        QCOMPARE(q.capacity(), size_t(4));
        MixerEvent e;
        for (int i = 0; i < 4; ++i) {
            e.voice = i;
            QVERIFY(q.push(e));
        }
        QVERIFY(!q.push(e));
        for (int i = 0; i < 4; ++i) {
            QVERIFY(q.pop(e));
            QCOMPARE(e.voice, i);
        }
        QVERIFY(!q.pop(e));
    }

    void ringUnderConcurrentLoad()
    {
        // Producteur et consommateur sur deux threads : l'ordre et les valeurs sont conservés.
        SpscRing r(1024);
        constexpr int kTotal = 2'000'000;
        std::thread producer([&] {
            float buf[37];
            int next = 0;
            while (next < kTotal) {
                const int n = std::min(37, kTotal - next);
                for (int i = 0; i < n; ++i)
                    buf[i] = float(next + i);
                const size_t w = r.write(buf, size_t(n));
                next += int(w);
                if (w == 0)
                    std::this_thread::yield();
            }
        });
        float buf[53];
        int expected = 0;
        bool ordered = true;
        while (expected < kTotal) {
            const size_t got = r.read(buf, 53);
            for (size_t i = 0; i < got; ++i)
                ordered = ordered && buf[i] == float(expected++);
            if (got == 0)
                std::this_thread::yield();
        }
        producer.join();
        QVERIFY(ordered);
    }

    void identityGainBalanceAndMaster()
    {
        Bench b;
        Source s(2);
        s.pushConstant(0.5f, 4096);
        const int v = b.add(s);
        b.render(64);
        QVERIFY(near(b.at(0, 0), 0.5f) && near(b.at(63, 1), 0.5f));
        b.post(MixerCommand::Type::Level, v, 0, 0.5f);
        b.render(64);
        QVERIFY(near(b.at(10, 0), 0.25f));
        // Balance tout à droite : gauche muette, droite intacte.
        b.post(MixerCommand::Type::Balance, v, 0, 1.0f);
        b.render(64);
        QVERIFY(near(b.at(10, 0), 0.0f));
        QVERIFY(near(b.at(10, 1), 0.25f));
        // Niveau général −6,02 dB (×0,5) avec une rampe de 100 trames : valeur intermédiaire puis finale.
        b.post(MixerCommand::Type::Balance, v, 0, 0.0f);
        MixerCommand m;
        m.type = MixerCommand::Type::Master;
        m.gain = dbToGain(-6.0206);
        m.frames = 100;
        b.mixer.post(m);
        b.render(200);
        QVERIFY(near(b.at(49, 0), 0.25f * (1.0f - 0.5f * 50.0f / 100.0f), 1e-4f));
        QVERIFY(near(b.at(150, 0), 0.125f, 1e-4f));
    }

    void routingMatrix()
    {
        Bench b(4);
        Source mono(1);
        mono.pushConstant(1.0f, 1024);
        const int v = b.add(mono);
        b.render(16);
        for (int o = 0; o < 4; ++o) // mono par défaut : sur toutes les sorties
            QVERIFY(near(b.at(5, o), 1.0f));
        const float matrix[4] = {0.0f, 0.0f, 0.5f, 0.0f}; // seulement la sortie 2, à −6 dB
        MixerCommand r;
        r.type = MixerCommand::Type::Routing;
        r.voice = v;
        r.matrix = matrix;
        b.mixer.post(r);
        b.render(16);
        QVERIFY(near(b.at(5, 0), 0.0f) && near(b.at(5, 1), 0.0f) && near(b.at(5, 2), 0.5f) && near(b.at(5, 3), 0.0f));

        // Stéréo inversée (gauche → droite, droite → gauche).
        Bench c;
        Source st(2);
        st.push({0.1f, 0.9f, 0.1f, 0.9f});
        const int w = c.add(st);
        const float swap[4] = {0.0f, 1.0f, 1.0f, 0.0f};
        r.voice = w;
        r.matrix = swap;
        c.mixer.post(r);
        c.render(2);
        QVERIFY(near(c.at(0, 0), 0.9f) && near(c.at(0, 1), 0.1f));
    }

    void fadeCurvesAreExact()
    {
        for (FadeCurve curve : {FadeCurve::Linear, FadeCurve::EqualPower, FadeCurve::SCurve}) {
            Bench b;
            Source s(2);
            s.pushConstant(1.0f, 1024);
            b.add(s, 0, 100, curve);
            b.render(200);
            for (std::uint32_t f : {0u, 25u, 50u, 75u, 99u})
                QVERIFY2(near(b.at(f, 0), fadeInGain(curve, float(f) / 100.0f), 1e-5f), qPrintable(QString::number(f)));
            QVERIFY(near(b.at(150, 1), 1.0f));
        }
        QVERIFY(near(fadeInGain(FadeCurve::EqualPower, 0.5f), std::sqrt(0.5f), 1e-6f));
        QVERIFY(near(fadeInGain(FadeCurve::SCurve, 0.5f), 0.5f));
        QVERIFY(near(fadeInGain(FadeCurve::Linear, 0.25f), 0.25f));
    }

    void startsAtTheRequestedFrame()
    {
        Bench b;
        Source s(2);
        s.pushConstant(0.5f, 4096);
        b.add(s, 300);
        b.render(256);
        for (std::uint32_t f = 0; f < 256; ++f)
            QVERIFY(near(b.at(f, 0), 0.0f));
        QVERIFY(b.events().empty());
        b.render(256);
        QVERIFY(near(b.at(43, 0), 0.0f));  // trame 299
        QVERIFY(near(b.at(44, 0), 0.5f));  // trame 300
        const auto e = b.events();
        QCOMPARE(e.size(), size_t(1));
        QCOMPARE(e[0].type, MixerEvent::Type::Started);
        QCOMPARE(e[0].frame, std::uint64_t(300));
        QCOMPARE(b.mixer.framePosition(), std::uint64_t(512));
    }

    void heldOrdersApplyTogetherInOneRender()
    {
        // K47 : deux départs d'un même GO, avec un rendu entre les deux ordres. Sans Hold, le
        // second partirait un tampon plus tard ; avec Hold/Release, au même échantillon. Idem
        // pour deux pauses et deux reprises. Aucune allocation dans render().
        Bench b(2);
        Source left(1), right(1);
        left.pushConstant(0.25f, 8192);
        right.pushConstant(0.5f, 8192);
        b.out.reserve(1024 * 2); // tampon de l'essai : alloué avant le comptage
        g_allocations = 0;
        g_counting = true;
        b.post(MixerCommand::Type::Hold, -1);
        const int l = b.add(left, 0);
        b.render(256); // rendu entre les deux départs : rien ne part encore
        g_counting = false;
        QVERIFY(b.events().empty());
        for (std::uint32_t f = 0; f < 256; ++f)
            QVERIFY(near(b.at(f, 0), 0.0f) && near(b.at(f, 1), 0.0f));
        const int r = b.add(right, 0);
        b.post(MixerCommand::Type::Release, -1);
        g_counting = true;
        b.render(256);
        g_counting = false;
        auto e = b.events();
        QCOMPARE(e.size(), size_t(2));
        QCOMPARE(e[0].type, MixerEvent::Type::Started);
        QCOMPARE(e[1].type, MixerEvent::Type::Started);
        QCOMPARE(e[0].frame, std::uint64_t(256));
        QCOMPARE(e[1].frame, e[0].frame);
        // Les deux sources jouent ensemble dès la première trame (mono : sur les deux canaux).
        QVERIFY(near(b.at(0, 0), 0.75f));
        QVERIFY(near(b.at(255, 1), 0.75f));

        // Pauses puis reprises groupées : même trame pour les deux voix.
        b.post(MixerCommand::Type::Hold, -1);
        b.post(MixerCommand::Type::Pause, l);
        b.render(256);
        b.post(MixerCommand::Type::Pause, r);
        b.post(MixerCommand::Type::Release, -1);
        b.render(512);
        e = b.events();
        QCOMPARE(e.size(), size_t(2));
        QCOMPARE(e[0].type, MixerEvent::Type::Paused);
        QCOMPARE(e[1].frame, e[0].frame);
        const size_t leftLeft = left.ring.readable(), rightLeft = right.ring.readable();
        QCOMPARE(leftLeft, rightLeft); // exactement autant consommé de part et d'autre
        b.post(MixerCommand::Type::Hold, -1);
        b.post(MixerCommand::Type::Resume, l);
        b.render(256);
        b.post(MixerCommand::Type::Resume, r);
        b.post(MixerCommand::Type::Release, -1);
        b.render(512);
        e = b.events();
        QCOMPARE(e.size(), size_t(2));
        QCOMPARE(e[0].type, MixerEvent::Type::Resumed);
        QCOMPARE(e[1].frame, e[0].frame);
        QCOMPARE(left.ring.readable(), right.ring.readable());
        QCOMPARE(g_allocations.load(), std::uint64_t(0));
    }

    void clockFilterTracksRateAndPhaseThroughJitter()
    {
        // Synchronisation entre cartes : une carte 50 ppm trop rapide, rendus de 256 trames dont
        // l'instant relevé varie de ±300 µs (ordonnancement). Après une minute, la vitesse est
        // connue au ppm près et l'instant de n'importe quelle trame à 50 µs près. Un saut de
        // 100 ms (flux suspendu) fait repartir la phase sans perdre la vitesse.
        const double trueRatio = 1.0 + 50e-6;
        const double usPerFrame = 1e6 / (48000.0 * trueRatio);
        ClockFilter f(48000);
        std::uint32_t lcg = 12345;
        const auto jitter = [&] {
            lcg = lcg * 1664525u + 1013904223u;
            return (double(lcg >> 8) / double(1u << 24) - 0.5) * 600.0;
        };
        std::uint64_t frame = 0;
        for (; frame < 48000ull * 60; frame += 256)
            f.update(frame, std::llround(1e6 + double(frame) * usPerFrame + jitter()));
        QVERIFY(f.settled());
        QVERIFY2(std::fabs(f.ratio() - trueRatio) < 1e-6, qPrintable(QString::number((f.ratio() - trueRatio) * 1e6)));
        const double phaseError = f.timeOfFrame(frame) - (1e6 + double(frame) * usPerFrame);
        QVERIFY2(std::fabs(phaseError) < 50.0, qPrintable(QString::number(phaseError)));
        // Saut : 100 ms de plus que prévu.
        f.update(frame, std::llround(1e6 + double(frame) * usPerFrame + 100000.0));
        QCOMPARE(f.resyncs(), std::uint64_t(1));
        QVERIFY(std::fabs(f.ratio() - trueRatio) < 1e-6);
        QVERIFY(std::fabs(f.timeOfFrame(frame) - (1e6 + double(frame) * usPerFrame + 100000.0)) < 1.0);
    }

    void stopWithFadeAndImmediate()
    {
        Bench b;
        Source s(2);
        s.pushConstant(1.0f, 4096);
        const int v = b.add(s);
        b.render(100);
        b.events();
        b.post(MixerCommand::Type::Stop, v, 50);
        const size_t before = s.ring.readable();
        b.render(100);
        QVERIFY(near(b.at(0, 0), 1.0f));
        QVERIFY(near(b.at(25, 0), 0.5f, 1e-5f));
        QVERIFY(near(b.at(60, 0), 0.0f));
        QCOMPARE(before - s.ring.readable(), size_t(50 * 2)); // rien n'est lu après la fin du fondu
        auto e = b.events();
        QCOMPARE(e.size(), size_t(1));
        QCOMPARE(e[0].type, MixerEvent::Type::Stopped);
        QCOMPARE(e[0].frame, std::uint64_t(150));
        b.mixer.releaseVoice(v);

        // Arrêt immédiat ; et STOP pendant un fondu d'entrée part du gain atteint (aucun saut).
        Source s2(2);
        s2.pushConstant(1.0f, 4096);
        const int w = b.add(s2, b.mixer.framePosition(), 100);
        b.render(40); // fondu d'entrée : dernier gain appliqué 0,39 (trame 39)
        b.post(MixerCommand::Type::Stop, w, 100);
        b.render(10);
        QVERIFY(near(b.at(0, 0), 0.39f, 1e-5f)); // le fondu de sortie part de là : aucun saut
        QVERIFY(b.at(1, 0) < 0.39f);
        b.post(MixerCommand::Type::Stop, w, 0);
        b.render(10);
        QVERIFY(near(b.at(0, 0), 0.0f));
        e = b.events();
        QCOMPARE(e.back().type, MixerEvent::Type::Stopped);
    }

    void pauseResumeContinuesExactly()
    {
        // La source est une rampe 0, 1, 2… : après la reprise, la lecture repart exactement
        // à l'échantillon suivant ; rien n'est consommé pendant la pause ; fondus de 5 ms.
        Bench b(1);
        Source s(1);
        std::vector<float> ramp(20000);
        for (size_t i = 0; i < ramp.size(); ++i)
            ramp[i] = float(i);
        s.push(ramp);
        const int v = b.add(s);
        b.render(1000);
        b.post(MixerCommand::Type::Pause, v);
        b.render(1000);
        const std::uint32_t fade = std::uint32_t(std::lround(kPauseFadeSeconds * kRate)); // 240
        QVERIFY(near(b.at(0, 0), 1000.0f));
        QVERIFY(b.at(fade / 2, 0) < float(1000 + fade / 2));
        QVERIFY(near(b.at(fade + 10, 0), 0.0f));
        auto e = b.events();
        QCOMPARE(e.back().type, MixerEvent::Type::Paused);
        QCOMPARE(e.back().frame, std::uint64_t(1000 + fade));
        const size_t readable = s.ring.readable();
        b.render(1000);
        QCOMPARE(s.ring.readable(), readable); // pause : rien n'est consommé
        b.post(MixerCommand::Type::Resume, v);
        b.render(1000);
        QVERIFY(near(b.at(0, 0), 0.0f)); // le fondu de reprise part de zéro
        QVERIFY(near(b.at(fade + 5, 0), float(1000 + fade + fade + 5))); // suite exacte de la rampe
        e = b.events();
        QCOMPARE(e.back().type, MixerEvent::Type::Resumed);
    }

    void endUnderrunPeaksAndClips()
    {
        Bench b;
        Source s(2);
        s.pushConstant(0.25f, 300);
        s.eos = true;
        b.add(s);
        b.render(256);
        QVERIFY(b.events().size() == 1); // Started
        b.render(256);
        const auto e = b.events();
        QCOMPARE(e.size(), size_t(1));
        QCOMPARE(e[0].type, MixerEvent::Type::Ended);
        QCOMPARE(e[0].frame, std::uint64_t(300)); // fin exacte
        QVERIFY(near(b.at(43, 0), 0.25f) && near(b.at(44, 0), 0.0f));

        // Sous-alimentation : source vide sans fin déclarée → silence compté, la voix continue.
        Bench c;
        Source empty(2);
        const int v = c.add(empty);
        c.render(128);
        c.render(128);
        QCOMPARE(c.mixer.underruns(v), std::uint64_t(2));
        QVERIFY(c.events().size() == 1);

        // Crêtes et écrêtage, après le niveau général.
        Bench d;
        Source loud(2);
        loud.pushConstant(1.5f, 100);
        d.add(loud);
        d.render(100);
        QVERIFY(near(d.mixer.takeOutputPeak(0), 1.5f));
        QCOMPARE(d.mixer.takeOutputPeak(0), 0.0f); // remise à zéro à la lecture
        QCOMPARE(d.mixer.clipCount(1), std::uint64_t(100));
    }

    void stopAllFadesEveryVoice()
    {
        Bench b;
        Source a(2), c(2);
        a.pushConstant(0.5f, 4096);
        c.pushConstant(0.25f, 4096);
        b.add(a);
        b.add(c);
        b.render(64);
        b.events();
        MixerCommand all;
        all.type = MixerCommand::Type::StopAll;
        all.frames = 32;
        b.mixer.post(all);
        b.render(64);
        QVERIFY(near(b.at(0, 0), 0.75f));
        QVERIFY(near(b.at(40, 0), 0.0f));
        const auto e = b.events();
        QCOMPARE(e.size(), size_t(2));
        QVERIFY(e[0].type == MixerEvent::Type::Stopped && e[1].type == MixerEvent::Type::Stopped);
    }

    // --- Saut (étape 6b) : Handover ---

    // Voix prête (Setup fait, pas de Start) : celle qui reprend après un saut.
    static int ready(Bench& b, Source& s)
    {
        const int v = b.mixer.allocateVoice();
        MixerCommand setup;
        setup.type = MixerCommand::Type::Setup;
        setup.voice = v;
        setup.ring = &s.ring;
        setup.endOfStream = &s.eos;
        setup.sourceChannels = s.channels;
        b.mixer.post(setup);
        return v;
    }
    static void handover(Bench& b, int from, int to, std::uint32_t frames)
    {
        MixerCommand h;
        h.type = MixerCommand::Type::Handover;
        h.voice = from;
        h.target = to;
        h.frames = frames;
        b.mixer.post(h);
    }
    static std::vector<float> ramp(float base, size_t n)
    {
        std::vector<float> r(n);
        for (size_t i = 0; i < n; ++i)
            r[i] = base + float(i);
        return r;
    }

    void handoverIsContinuousAndSampleExact()
    {
        // A (rampe 0, 1, 2…) cède à B (rampe 100 000, 100 001…) : A baisse sur 240 trames, B
        // commence à la trame exacte où A se tait et monte sur 240 trames ; ensuite B pur ; A ne
        // lit pas au-delà de sa baisse.
        Bench b(1);
        Source a(1), c(1);
        a.push(ramp(0.0f, 20000));
        c.push(ramp(100000.0f, 20000));
        const int va = b.add(a);
        b.render(1000);
        (void)b.events();
        const int vc = ready(b, c);
        handover(b, va, vc, 240);
        b.render(1000);
        for (std::uint32_t f = 0; f < 240; ++f) {
            const float gain = 1.0f - float(f + 1) / 240.0f; // rampe linéaire vers 0
            QVERIFY2(near(b.at(f, 0), float(1000 + f) * gain, 0.05f), qPrintable(QStringLiteral("A, trame %1 : %2").arg(f).arg(b.at(f, 0))));
        }
        for (std::uint32_t f = 240; f < 480; ++f) {
            const float gain = float(f - 240 + 1) / 240.0f;
            QVERIFY2(near(b.at(f, 0), float(100000 + f - 240) * gain, 1.0f), qPrintable(QStringLiteral("B, trame %1 : %2").arg(f).arg(b.at(f, 0))));
        }
        for (std::uint32_t f = 480; f < 1000; ++f)
            QVERIFY(near(b.at(f, 0), float(100000 + f - 240)));
        QCOMPARE(a.ring.readable(), size_t(20000 - 1000 - 240)); // A : rien lu après la baisse
        const auto e = b.events();
        QCOMPARE(e.size(), size_t(2));
        bool stoppedA = false, startedB = false;
        for (const MixerEvent& x : e) {
            stoppedA = stoppedA || (x.voice == va && x.type == MixerEvent::Type::Stopped && x.frame == 1240);
            startedB = startedB || (x.voice == vc && x.type == MixerEvent::Type::Started && x.frame == 1240);
        }
        QVERIFY(stoppedA && startedB);
    }

    void handoverKeepsLevelBalanceAndFadeIn()
    {
        // A : niveau 0,5, balance à droite (0,5), fondu d'entrée linéaire de 2 000 trames, à mi-
        // chemin au moment du saut. B continue exactement : même niveau, même balance, le fondu
        // reprend où il en était (et non de zéro).
        Bench b(2);
        Source a(2), c(2);
        a.pushConstant(1.0f, 20000);
        c.pushConstant(1.0f, 20000);
        const int va = b.add(a, 0, 2000);
        b.post(MixerCommand::Type::Level, va, 0, 0.5f);
        b.post(MixerCommand::Type::Balance, va, 0, 0.5f);
        b.render(1000);
        const int vc = ready(b, c);
        handover(b, va, vc, 240);
        b.render(1000);
        // Trame 1500 du mixeur = trame 260 du tampon (B seul, sa montée finie à 480 → on regarde
        // après 480) : trame 1600, fondu d'entrée à 1600/2000.
        const float fade = 1600.0f / 2000.0f;
        QVERIFY2(near(b.at(600, 0), 0.5f * fade * 0.5f, 1e-3f), qPrintable(QString::number(b.at(600, 0))));
        QVERIFY2(near(b.at(600, 1), 0.5f * fade, 1e-3f), qPrintable(QString::number(b.at(600, 1))));
    }

    void handoverWhilePausedWaitsSilently()
    {
        // En pause : B attend en pause ; aucun son ; RESUME part de la nouvelle position, avec son
        // micro-fondu. Pendant le micro-fondu de pause : il va à son terme, puis A se tait.
        Bench b(1);
        Source a(1), c(1);
        a.push(ramp(0.0f, 20000));
        c.push(ramp(100000.0f, 20000));
        const int va = b.add(a);
        b.render(1000);
        b.post(MixerCommand::Type::Pause, va);
        b.render(1000);
        (void)b.events();
        const int vc = ready(b, c);
        handover(b, va, vc, 240);
        b.render(1000);
        for (std::uint32_t f = 0; f < 1000; ++f)
            QVERIFY(near(b.at(f, 0), 0.0f));
        QCOMPARE(c.ring.readable(), size_t(20000)); // rien consommé en pause
        b.post(MixerCommand::Type::Resume, vc);
        b.render(1000);
        const std::uint32_t fade = std::uint32_t(std::lround(kPauseFadeSeconds * kRate));
        QVERIFY(near(b.at(fade + 5, 0), float(100000 + fade + 5)));

        // Saut pendant le micro-fondu de pause : la voix qui cède finit son fondu (aucun clic),
        // l'autre attend en pause.
        Bench b2(1);
        Source a2(1), c2(1);
        a2.pushConstant(1.0f, 20000);
        c2.pushConstant(1.0f, 20000);
        const int va2 = b2.add(a2);
        b2.render(1000);
        b2.post(MixerCommand::Type::Pause, va2);
        const int vc2 = ready(b2, c2);
        handover(b2, va2, vc2, 240);
        b2.render(1000);
        QVERIFY(b2.at(0, 0) > 0.9f);          // le fondu de pause commence
        QVERIFY(near(b2.at(fade + 1, 0), 0.0f)); // et finit
        QVERIFY(near(b2.at(999, 0), 0.0f));
        QCOMPARE(c2.ring.readable(), size_t(20000));
    }

    void handoverDuringStopOrAfterEnd()
    {
        // STOP avec fondu en cours : la voix qui reprend ne joue pas (Stopped), l'arrêt continue.
        Bench b(1);
        Source a(1), c(1);
        a.pushConstant(1.0f, 20000);
        c.pushConstant(1.0f, 20000);
        const int va = b.add(a);
        b.render(500);
        b.post(MixerCommand::Type::Stop, va, 480);
        const int vc = ready(b, c);
        handover(b, va, vc, 240);
        b.render(1000);
        QVERIFY(near(b.at(999, 0), 0.0f));
        QCOMPARE(c.ring.readable(), size_t(20000));
        bool stoppedC = false;
        for (const MixerEvent& x : b.events())
            stoppedC = stoppedC || (x.voice == vc && x.type == MixerEvent::Type::Stopped);
        QVERIFY(stoppedC);

        // A finie juste avant le saut (fin pas encore connue du moteur) : B part tout de suite,
        // avec la seule montée du saut.
        Bench b2(1);
        Source a2(1), c2(1);
        a2.pushConstant(1.0f, 300);
        a2.eos = true;
        c2.pushConstant(1.0f, 20000);
        const int va2 = b2.add(a2);
        b2.render(500);
        const int vc2 = ready(b2, c2);
        handover(b2, va2, vc2, 240);
        b2.render(500);
        QVERIFY(near(b2.at(0, 0), 1.0f / 240.0f, 1e-4f));
        QVERIFY(near(b2.at(300, 0), 1.0f));
    }

    void renderNeverAllocates()
    {
        // N3 : toutes les fonctions actives (8 voix, fondus, rampes, routage, pause, arrêts, fins),
        // aucune allocation pendant render().
        Bench b(8, 10); // 8 voix jouent, 2 de plus pour les sauts
        std::vector<std::unique_ptr<Source>> sources;
        for (int i = 0; i < 8; ++i) {
            sources.push_back(std::make_unique<Source>(2));
            sources.back()->pushConstant(0.1f, 30000);
            b.add(*sources.back(), std::uint64_t(i * 100), 200, FadeCurve(i % 3));
        }
        const float matrix[16] = {1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0};
        std::vector<float> out(8192 * 8);
        std::vector<std::unique_ptr<Source>> handoverSources;
        handoverSources.reserve(2);
        g_allocations = 0;
        for (int round = 0; round < 50; ++round) {
            MixerCommand c;
            c.voice = round % 8;
            c.type = round % 5 == 0 ? MixerCommand::Type::Pause
                     : round % 5 == 1 ? MixerCommand::Type::Resume
                     : round % 5 == 2 ? MixerCommand::Type::Level
                     : round % 5 == 3 ? MixerCommand::Type::Routing
                                      : MixerCommand::Type::Balance;
            c.gain = 0.7f;
            c.frames = 64;
            c.matrix = matrix;
            b.mixer.post(c);
            if (round == 40) {
                sources[0]->eos = true;
                b.post(MixerCommand::Type::Stop, 1, 100);
            }
            if (round == 20 || round == 30) { // saut : une voix cède à une voix prête (Handover)
                const int v = handoverSources.size() < 2 ? b.mixer.allocateVoice() : -1;
                if (v >= 0) {
                    handoverSources.push_back(std::make_unique<Source>(2));
                    handoverSources.back()->pushConstant(0.2f, 30000);
                    MixerCommand setup;
                    setup.type = MixerCommand::Type::Setup;
                    setup.voice = v;
                    setup.ring = &handoverSources.back()->ring;
                    setup.endOfStream = &handoverSources.back()->eos;
                    setup.sourceChannels = 2;
                    b.mixer.post(setup);
                    MixerCommand h;
                    h.type = MixerCommand::Type::Handover;
                    h.voice = round == 20 ? 2 : 3;
                    h.target = v;
                    h.frames = 240;
                    b.mixer.post(h);
                }
            }
            g_counting = true;
            b.mixer.render(out.data(), 512);
            g_counting = false;
            MixerEvent e;
            while (b.mixer.pollEvent(e)) {
            }
        }
        QCOMPARE(g_allocations.load(), std::uint64_t(0));
        QCOMPARE(handoverSources.size(), size_t(2)); // les deux sauts ont eu lieu pendant le décompte
        // La voix 2 était en pause au premier saut (la voix qui reprend attend en pause, rien de
        // consommé) ; la voix 3 jouait au second : la voix qui a repris a joué.
        QCOMPARE(handoverSources[0]->ring.readable(), size_t(60000));
        QVERIFY(handoverSources[1]->ring.readable() < size_t(60000));
    }
};

QTEST_GUILESS_MAIN(TstMixer)
#include "tst_mixer.moc"
