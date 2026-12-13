#include "ShortcutCatalog.h"

#include <QtTest>

#include <set>

using namespace cueba::ui;

namespace {
QList<QKeySequence> seq(const QString& portable) { return QKeySequence::listFromString(portable, QKeySequence::PortableText); }
bool mentions(const QStringList& problems, const QString& text)
{
    for (const QString& p : problems)
        if (p.contains(text))
            return true;
    return false;
}
} // namespace

class TstShortcuts : public QObject {
    Q_OBJECT
private slots:
    void catalogIsConsistent()
    {
        // Identifiants uniques ; valeurs par défaut valides et sans conflit (Linux).
        std::set<QString> ids;
        for (const ShortcutEntry& e : shortcutCatalog()) {
            QVERIFY2(ids.insert(e.id).second, qPrintable(e.id));
            QVERIFY(!e.label.isEmpty() && !e.category.isEmpty());
            QCOMPARE(findShortcut(e.id), &e);
        }
        QVERIFY(!findShortcut(QStringLiteral("inconnu")));
        const QStringList problems = validateShortcuts(defaultShortcuts());
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QLatin1Char('\n'))));
        // Valeurs par défaut documentées.
        const ShortcutMap d = defaultShortcuts();
        QCOMPARE(d.at(QStringLiteral("go")), seq(QStringLiteral("Space")));
        QCOMPARE(d.at(QStringLiteral("stopAll")), seq(QStringLiteral("F12")));
        QCOMPARE(d.at(QStringLiteral("stopAllAnywhere")), seq(QStringLiteral("Shift+F12")));
        QCOMPARE(d.at(QStringLiteral("panicOutsideInput")), seq(QStringLiteral("Esc")));
        QCOMPARE(d.at(QStringLiteral("panic")), seq(QStringLiteral("Shift+Esc")));
        QCOMPARE(d.at(QStringLiteral("moveUp")), seq(QStringLiteral("Alt+Up")));
        QCOMPARE(d.at(QStringLiteral("moveDown")), seq(QStringLiteral("Alt+Down")));
        // Utilisables sur un clavier AZERTY (Ctrl+[ et Ctrl+] y demandent AltGr).
        QCOMPARE(d.at(QStringLiteral("enterGroup")), seq(QStringLiteral("Alt+Right")));
        QCOMPARE(d.at(QStringLiteral("leaveGroup")), seq(QStringLiteral("Alt+Left")));
        QCOMPARE(findShortcut(QStringLiteral("panic"))->scope, ShortcutScope::Anywhere);
        QCOMPARE(findShortcut(QStringLiteral("go"))->scope, ShortcutScope::Window);
    }

    void resolveAndStore()
    {
        // Valeur enregistrée appliquée ; vide = aucun raccourci ; identifiant inconnu ignoré mais conservé.
        const std::map<QString, QString> stored{{QStringLiteral("go"), QStringLiteral("Return")},
                                                {QStringLiteral("next"), QStringLiteral("Down; Ctrl+J")},
                                                {QStringLiteral("stop"), QString()},
                                                {QStringLiteral("futureAction"), QStringLiteral("Ctrl+K")}};
        ShortcutMap map = resolveShortcuts(stored);
        QVERIFY(!map.contains(QStringLiteral("futureAction")));
        QCOMPARE(map.at(QStringLiteral("go")), seq(QStringLiteral("Return")));
        QCOMPARE(map.at(QStringLiteral("next")).size(), 2);
        QVERIFY(map.at(QStringLiteral("stop")).isEmpty());
        QCOMPARE(map.at(QStringLiteral("panic")), defaultShortcuts().at(QStringLiteral("panic")));

        // Seuls les écarts sont enregistrés ; revenir à la valeur par défaut retire l'entrée.
        map[QStringLiteral("go")] = defaultShortcuts().at(QStringLiteral("go"));
        map[QStringLiteral("panic")] = seq(QStringLiteral("F11"));
        const std::map<QString, QString> out = storeShortcuts(map, stored);
        QCOMPARE(out, (std::map<QString, QString>{{QStringLiteral("futureAction"), QStringLiteral("Ctrl+K")},
                                                  {QStringLiteral("next"), QStringLiteral("Down; Ctrl+J")},
                                                  {QStringLiteral("panic"), QStringLiteral("F11")}}));
        QVERIFY(storeShortcuts(defaultShortcuts(), {}).empty());
        // Aller-retour : relu à l'identique.
        QCOMPARE(resolveShortcuts(out), map);
    }

    void conflictsAreReported()
    {
        // Fenêtre / fenêtre.
        ShortcutMap map = defaultShortcuts();
        map[QStringLiteral("go")] = seq(QStringLiteral("Ctrl+D"));
        QStringList problems = validateShortcuts(map);
        QCOMPARE(problems.size(), 1);
        QVERIFY(problems[0].contains(QStringLiteral("« GO »")));
        QVERIFY(problems[0].contains(QStringLiteral("« Dupliquer »")));
        // Fenêtre / partout.
        map = defaultShortcuts();
        map[QStringLiteral("next")] = seq(QStringLiteral("Shift+Esc"));
        problems = validateShortcuts(map);
        QCOMPARE(problems.size(), 1);
        QVERIFY(problems[0].contains(QStringLiteral("PANIC")));
        // Préfixe d'une séquence à plusieurs accords : ambigu, donc conflit.
        map = defaultShortcuts();
        map[QStringLiteral("previous")] = seq(QStringLiteral("Ctrl+D, P"));
        QCOMPARE(validateShortcuts(map).size(), 1);
        // Deux fois la même séquence dans une entrée.
        map = defaultShortcuts();
        map[QStringLiteral("next")] = seq(QStringLiteral("Down; Down"));
        QVERIFY(mentions(validateShortcuts(map), QStringLiteral("deux fois")));
    }

    void anywhereRules()
    {
        // Partout : jamais une touche imprimable seule (y compris avec Maj), une seule touche.
        for (const QString& key : {QStringLiteral("P"), QStringLiteral("Space"), QStringLiteral("Shift+P"),
                                   QStringLiteral("1")}) {
            ShortcutMap map = defaultShortcuts();
            map[QStringLiteral("panic")] = seq(key);
            QVERIFY2(mentions(validateShortcuts(map), QStringLiteral("empêcherait de saisir")), qPrintable(key));
        }
        for (const QString& key : {QStringLiteral("F11"), QStringLiteral("Ctrl+P"), QStringLiteral("Alt+Space"),
                                   QStringLiteral("Pause")}) {
            ShortcutMap map = defaultShortcuts();
            map[QStringLiteral("panic")] = seq(key);
            QVERIFY2(validateShortcuts(map).isEmpty(), qPrintable(key));
        }
        ShortcutMap map = defaultShortcuts();
        map[QStringLiteral("panic")] = seq(QStringLiteral("Ctrl+K, Ctrl+P"));
        QVERIFY(mentions(validateShortcuts(map), QStringLiteral("une seule touche")));
        // Une touche imprimable reste permise en portée fenêtre (protégée dans les champs de saisie).
        map = defaultShortcuts();
        map[QStringLiteral("go")] = seq(QStringLiteral("G"));
        QVERIFY(validateShortcuts(map).isEmpty());
    }

    void requiredAndUnreadable()
    {
        for (const QString& id : {QStringLiteral("panic"), QStringLiteral("stopAllAnywhere")}) {
            ShortcutMap map = defaultShortcuts();
            map[id].clear();
            QVERIFY(mentions(validateShortcuts(map), QStringLiteral("sortie de secours")));
        }
        ShortcutMap map = defaultShortcuts();
        map[QStringLiteral("go")].clear(); // permis : GO reste au bouton et au menu
        QVERIFY(validateShortcuts(map).isEmpty());
        map = resolveShortcuts({{QStringLiteral("go"), QStringLiteral("Ctrl+Truc")}});
        QVERIFY(mentions(validateShortcuts(map), QStringLiteral("illisible")));
    }
};

QTEST_MAIN(TstShortcuts)
#include "tst_shortcuts.moc"
