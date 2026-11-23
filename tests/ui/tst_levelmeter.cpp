#include "LevelMeter.h"

#include <QtTest>

using namespace cueba::ui;

// Logique d'affichage des vumètres (étape 6a) : dBFS, montée, retombée, crête maintenue,
// témoin d'écrêtage persistant.
class TstLevelMeter : public QObject {
    Q_OBJECT
private slots:
    void decibels()
    {
        QCOMPARE(PeakMeter::toDb(1.0f), 0.0);
        QVERIFY(std::abs(PeakMeter::toDb(0.5f) + 6.0206) < 1e-3);
        QCOMPARE(PeakMeter::toDb(0.0f), -60.0);
        QCOMPARE(PeakMeter::toDb(0.0001f), -60.0); // −80 dBFS : plancher de l'échelle
        QVERIFY(PeakMeter::toDb(2.0f) > 6.0);       // au-delà de 0 : affiché plein, témoin allumé
    }

    void riseFallAndHold()
    {
        PeakMeter m;
        QVERIFY(m.atRest());
        m.feed(0.5f, 0, 0.033); // montée instantanée
        QVERIFY(std::abs(m.reading().levelDb + 6.02) < 0.01);
        QVERIFY(std::abs(m.reading().holdDb + 6.02) < 0.01);
        // Silence : le niveau retombe de 20 dB/s ; la crête reste 1,5 s.
        for (int i = 0; i < 30; ++i) // 1,0 s
            m.feed(0.0f, 0, 1.0 / 30);
        QVERIFY2(std::abs(m.reading().levelDb + 26.02) < 0.1, qPrintable(QString::number(m.reading().levelDb)));
        QVERIFY(std::abs(m.reading().holdDb + 6.02) < 0.01);
        for (int i = 0; i < 30; ++i) // 2,0 s : la crête maintenue a commencé à retomber
            m.feed(0.0f, 0, 1.0 / 30);
        QVERIFY(m.reading().holdDb < -6.5);
        QVERIFY(m.reading().holdDb >= m.reading().levelDb);
        for (int i = 0; i < 300; ++i)
            m.feed(0.0f, 0, 1.0 / 30);
        QVERIFY(m.atRest());
        QVERIFY(!m.reading().clipped);
    }

    void clipStaysUntilReset()
    {
        PeakMeter m;
        m.feed(0.9f, 0, 0.033);
        QVERIFY(!m.reading().clipped);
        // Le compteur augmente alors que la crête relevée est sous 0 dBFS (l'écrêtage a eu lieu
        // entre deux relevés) : le témoin s'allume quand même.
        m.feed(0.9f, 3, 0.033);
        QVERIFY(m.reading().clipped);
        for (int i = 0; i < 300; ++i)
            m.feed(0.0f, 3, 1.0 / 30); // longtemps après : toujours allumé
        QVERIFY(m.reading().clipped);
        QVERIFY(!m.atRest() || m.reading().clipped);
        m.resetClip();
        QVERIFY(!m.reading().clipped);
        m.feed(0.2f, 3, 0.033); // compteur inchangé : pas de nouvel écrêtage
        QVERIFY(!m.reading().clipped);
        m.feed(0.2f, 0, 0.033); // compteur qui repart de zéro (mixeur neuf) : pas d'écrêtage
        QVERIFY(!m.reading().clipped);
        m.feed(1.5f, 0, 0.033); // crête au-delà de 0 dBFS
        QVERIFY(m.reading().clipped);
    }
};

QTEST_GUILESS_MAIN(TstLevelMeter)
#include "tst_levelmeter.moc"
