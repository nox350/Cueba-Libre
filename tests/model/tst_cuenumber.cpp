#include "model/CueNumber.h"

#include <QtTest>

#include <algorithm>
#include <random>
#include <vector>

using namespace cueba;

namespace {
CueNumber num(const char* text)
{
    auto r = CueNumber::parse(QString::fromUtf8(text));
    if (!r.ok())
        qFatal("numéro de test invalide : %s", text);
    return r.value();
}
} // namespace

class TstCueNumber : public QObject {
    Q_OBJECT
private slots:
    void acceptsValid_data()
    {
        QTest::addColumn<QString>("input");
        QTest::addColumn<QString>("expected");
        QTest::newRow("entier") << "1" << "1";
        QTest::newRow("deux niveaux") << "1.1" << "1.1";
        QTest::newRow("trois niveaux") << "1.2.1" << "1.2.1";
        QTest::newRow("suffixe lettre") << "1a" << "1a";
        QTest::newRow("lettre puis chiffre") << "A.3" << "A.3";
        QTest::newRow("mixte") << "12b.4" << "12b.4";
        QTest::newRow("vide") << "" << "";
        QTest::newRow("espaces seuls") << "   " << "";
        QTest::newRow("espaces autour") << "  2.5 " << "2.5";
        QTest::newRow("zéro") << "0" << "0";
    }
    void acceptsValid()
    {
        QFETCH(QString, input);
        QFETCH(QString, expected);
        const auto r = CueNumber::parse(input);
        QVERIFY2(r.ok(), qPrintable(input));
        QCOMPARE(r.value().text(), expected);
    }

    void rejectsInvalid_data()
    {
        QTest::addColumn<QString>("input");
        QTest::newRow("point final") << "1.";
        QTest::newRow("point initial") << ".1";
        QTest::newRow("double point") << "1..2";
        QTest::newRow("espace interne") << "1 a";
        QTest::newRow("tiret") << "1-2";
        QTest::newRow("barre") << "1/2";
        QTest::newRow("accent") << "é";
        QTest::newRow("point seul") << ".";
    }
    void rejectsInvalid()
    {
        QFETCH(QString, input);
        const auto r = CueNumber::parse(input);
        QVERIFY2(!r.ok(), qPrintable(input));
        QCOMPARE(r.error().code, ErrorCode::InvalidArgument);
        QVERIFY(r.error().message.contains(QStringLiteral("invalide")));
    }

    void naturalOrder()
    {
        const std::vector<const char*> expected = {"1", "1.1", "1.2", "1.10", "1a", "2", "10", "A", "a.2", "B"};
        std::vector<CueNumber> sorted;
        for (const char* t : expected)
            sorted.push_back(num(t));
        std::vector<CueNumber> shuffled = sorted;
        std::mt19937 rng(12345);
        for (int round = 0; round < 50; ++round) {
            std::shuffle(shuffled.begin(), shuffled.end(), rng);
            std::sort(shuffled.begin(), shuffled.end());
            QCOMPARE(shuffled, sorted);
        }
    }

    void numericSegmentsAreNotLexicographic()
    {
        QVERIFY(num("1.9") < num("1.10"));
        QVERIFY(num("9") < num("10"));
        QVERIFY(num("2") < num("10"));
        QVERIFY(num("99999999999999999999") < num("100000000000000000000"));
    }

    void emptySortsFirst()
    {
        QVERIFY(CueNumber() < num("0"));
        QVERIFY(CueNumber() == CueNumber());
    }

    void orderIsTotalAndDeterministic()
    {
        // Les équivalences « naturelles » (casse, zéros non significatifs) sont départagées par le texte.
        const std::vector<CueNumber> set = {num("1a"), num("1A"), num("01"), num("1"), num("A"), num("a"), num("1.01"), num("1.1")};
        for (const auto& x : set) {
            for (const auto& y : set) {
                const auto xy = x <=> y;
                const auto yx = y <=> x;
                QCOMPARE(xy == 0, x == y);                 // égalité seulement si texte identique
                QCOMPARE(xy < 0, yx > 0);                  // antisymétrie
                for (const auto& z : set)
                    if (x < y && y < z)
                        QVERIFY(x < z);                    // transitivité
            }
        }
    }

    void uniquenessIgnoresCase()
    {
        QCOMPARE(num("1A").uniquenessKey(), num("1a").uniquenessKey());
        QVERIFY(num("1A") != num("1a"));
        QVERIFY(num("1").uniquenessKey() != num("01").uniquenessKey());
    }
};

QTEST_GUILESS_MAIN(TstCueNumber)
#include "tst_cuenumber.moc"
