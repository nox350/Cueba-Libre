#include "audio/PipeWireBackend.h"

#include <spa/param/audio/raw.h>

#include <QtTest>

using namespace cueba::audio;

// P3-7 (6c) : le canal n du flux est le canal physique n du périphérique, quel que soit l'ordre de
// ses positions (pas de remixage par PipeWire). Sans serveur PipeWire.
class TstChannelPositions : public QObject {
    Q_OBJECT
private slots:
    void streamTakesTheDevicePositions()
    {
        // Périphérique rangé FL, FR, RL, RR, FC, LFE, SL, SR (sortie virtuelle de P3-7).
        const std::vector<QString> device{"FL", "FR", "RL", "RR", "FC", "LFE", "SL", "SR"};
        const auto p = streamChannelPositions(device, 8);
        const std::vector<std::uint32_t> expected{SPA_AUDIO_CHANNEL_FL, SPA_AUDIO_CHANNEL_FR, SPA_AUDIO_CHANNEL_RL,
                                                  SPA_AUDIO_CHANNEL_RR, SPA_AUDIO_CHANNEL_FC, SPA_AUDIO_CHANNEL_LFE,
                                                  SPA_AUDIO_CHANNEL_SL, SPA_AUDIO_CHANNEL_SR};
        QCOMPARE(p, expected);
        // Interface professionnelle : canaux auxiliaires.
        const auto aux = streamChannelPositions({"AUX0", "AUX1", "AUX2", "AUX3"}, 4);
        QCOMPARE(aux, (std::vector<std::uint32_t>{SPA_AUDIO_CHANNEL_AUX0, SPA_AUDIO_CHANNEL_AUX1, SPA_AUDIO_CHANNEL_AUX2,
                                                  SPA_AUDIO_CHANNEL_AUX3}));
        // Stéréo et mono ordinaires.
        QCOMPARE(streamChannelPositions({"FL", "FR"}, 2), (std::vector<std::uint32_t>{SPA_AUDIO_CHANNEL_FL, SPA_AUDIO_CHANNEL_FR}));
        QCOMPARE(streamChannelPositions({"MONO"}, 1), (std::vector<std::uint32_t>{SPA_AUDIO_CHANNEL_MONO}));
    }

    void unknownMissingOrDuplicatedPositionsBecomeDistinctAux()
    {
        // Nom inconnu, position en double, plus de canaux demandés que de positions : AUX distincts,
        // jamais un rôle de haut-parleur inventé, jamais deux canaux sur la même position.
        const auto p = streamChannelPositions({"FL", "FL", "XYZ"}, 4);
        QCOMPARE(p.size(), size_t(4));
        QCOMPARE(p[0], std::uint32_t(SPA_AUDIO_CHANNEL_FL));
        QCOMPARE(p[1], std::uint32_t(SPA_AUDIO_CHANNEL_AUX0 + 1));
        QCOMPARE(p[2], std::uint32_t(SPA_AUDIO_CHANNEL_AUX0 + 2));
        QCOMPARE(p[3], std::uint32_t(SPA_AUDIO_CHANNEL_AUX0 + 3));
        const auto clash = streamChannelPositions({"AUX1", "XYZ"}, 2); // AUX1 déjà pris : le suivant libre
        QCOMPARE(clash, (std::vector<std::uint32_t>{SPA_AUDIO_CHANNEL_AUX0 + 1, SPA_AUDIO_CHANNEL_AUX0 + 2}));
        // Aucune position connue du périphérique : disposition d'avant (mono ; 7.1 puis AUX).
        QCOMPARE(streamChannelPositions({}, 1), (std::vector<std::uint32_t>{SPA_AUDIO_CHANNEL_MONO}));
        const auto old = streamChannelPositions({}, 10);
        QCOMPARE(old[2], std::uint32_t(SPA_AUDIO_CHANNEL_FC));
        QCOMPARE(old[8], std::uint32_t(SPA_AUDIO_CHANNEL_AUX0));
    }
};

QTEST_GUILESS_MAIN(TstChannelPositions)
#include "tst_channelpositions.moc"
