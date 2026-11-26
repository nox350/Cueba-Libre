#include "PreferencesDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QtTest>

using namespace cueba;
using namespace cueba::ui;

namespace {
struct Recorder {
    int calls = 0;
    Preferences prefs;
    std::optional<PasswordChange> password;
    std::optional<Error> refuse;
    PreferencesDialog::Apply apply()
    {
        return [this](const Preferences& p, const std::optional<PasswordChange>& pw) -> Result<void> {
            ++calls;
            prefs = p;
            password = pw;
            if (refuse)
                return *refuse;
            return {};
        };
    }
};
template <typename T>
T* field(QWidget& w, const QString& name)
{
    auto* f = w.findChild<T*>(name);
    if (!f)
        qFatal("champ absent : %s", qPrintable(name));
    return f;
}
} // namespace

class TstPreferencesDialog : public QObject {
    Q_OBJECT
private slots:
    void fieldsComeFromPreferences()
    {
        Preferences prefs;
        prefs.confirmDelete = false;
        prefs.numberIncrement = 10;
        prefs.shortcuts = {{QStringLiteral("go"), QStringLiteral("Return")}};
        Recorder rec;
        PreferencesDialog d(prefs, resolveShortcuts(prefs.shortcuts), rec.apply());
        QVERIFY(!field<QCheckBox>(d, "prefConfirmDelete")->isChecked());
        QCOMPARE(field<QSpinBox>(d, "prefNumberIncrement")->value(), 10);
        QCOMPARE(field<QKeySequenceEdit>(d, "shortcut_go")->keySequence(), QKeySequence(Qt::Key_Return));
        QCOMPARE(field<QKeySequenceEdit>(d, "shortcut_panic")->keySequence(), QKeySequence(Qt::Key_F12));
        QVERIFY(d.okButton()->isEnabled());
        // Sans mot de passe : ni « actuel », ni « retirer ».
        QVERIFY(!d.findChild<QLineEdit*>(QStringLiteral("currentPassword")));
        QVERIFY(!d.findChild<QCheckBox*>(QStringLiteral("removePassword")));
        QVERIFY(!d.passwordChange());

        // Valider sans rien changer : mêmes préférences, aucun changement de mot de passe.
        d.accept();
        QCOMPARE(d.result(), int(QDialog::Accepted));
        QCOMPARE(rec.calls, 1);
        QCOMPARE(rec.prefs, prefs);
        QVERIFY(!rec.password);
    }

    void keyCaptureAndConflicts()
    {
        Recorder rec;
        PreferencesDialog d(Preferences{}, defaultShortcuts(), rec.apply());
        d.show();
        QVERIFY(QTest::qWaitForWindowExposed(&d));
        // Saisie réelle d'une touche dans l'éditeur de GO.
        auto* go = field<QKeySequenceEdit>(d, "shortcut_go");
        go->setFocus();
        QTest::keyClick(go, Qt::Key_D, Qt::ControlModifier); // déjà pris par Dupliquer
        QTRY_COMPARE(d.shortcuts().at(QStringLiteral("go")), QList<QKeySequence>{QKeySequence(Qt::CTRL | Qt::Key_D)});
        QVERIFY(!d.okButton()->isEnabled());
        auto* problems = field<QLabel>(d, "preferencesProblems");
        QVERIFY(problems->text().contains(QStringLiteral("« Dupliquer »")));
        d.accept(); // refusé sans appeler apply
        QCOMPARE(rec.calls, 0);
        QVERIFY(d.isVisible());

        // « Par défaut » sur la ligne : conflit résolu.
        field<QPushButton>(d, "resetShortcut_go")->click();
        QCOMPARE(d.shortcuts().at(QStringLiteral("go")), defaultShortcuts().at(QStringLiteral("go")));
        QVERIFY(d.okButton()->isEnabled());
        QVERIFY(problems->isHidden());

        // « Aucun » sur PANIC : refusé (sortie de secours) ; tout rétablir.
        field<QPushButton>(d, "clearShortcut_panic")->click();
        QVERIFY(!d.okButton()->isEnabled());
        d.setShortcut(QStringLiteral("next"), {QKeySequence(Qt::Key_Down)});
        field<QPushButton>(d, "resetAllShortcuts")->click();
        QCOMPARE(d.shortcuts(), defaultShortcuts());
        QVERIFY(d.okButton()->isEnabled());
        QVERIFY(d.preferences().shortcuts.empty());

        // Les autres touches d'une entrée sont gardées quand la principale change.
        const QList<QKeySequence> cut = defaultShortcuts().at(QStringLiteral("cut"));
        if (cut.size() > 1) {
            auto* edit = field<QKeySequenceEdit>(d, "shortcut_cut");
            edit->setFocus();
            QTest::keyClick(edit, Qt::Key_X, Qt::ControlModifier | Qt::AltModifier);
            QTRY_COMPARE(d.shortcuts().at(QStringLiteral("cut")).size(), cut.size());
            QCOMPARE(d.shortcuts().at(QStringLiteral("cut")).front(), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_X));
            QCOMPARE(d.shortcuts().at(QStringLiteral("cut")).mid(1), cut.mid(1));
        }

        // Valider : seuls les écarts sont transmis.
        d.setShortcut(QStringLiteral("go"), {QKeySequence(Qt::Key_Return)});
        d.accept();
        QCOMPARE(rec.calls, 1);
        QCOMPARE(rec.prefs.shortcuts.at(QStringLiteral("go")), QStringLiteral("Return"));
    }

    void audioTab()
    {
        // Sans moteur audio : liste désactivée, message clair.
        Recorder rec;
        PreferencesDialog none(Preferences{}, defaultShortcuts(), rec.apply());
        QVERIFY(!field<QComboBox>(none, "prefAudioOutput")->isEnabled());
        QVERIFY(field<QLabel>(none, "prefAudioHelp")->text().contains(QStringLiteral("indisponible")));
        // Sortie choisie auparavant mais absente aujourd'hui : gardée, et signalée. Le choix ne
        // touche que le patch de la première sortie du projet ouvert, et seulement s'il change.
        Preferences prefs;
        prefs.audioPatch[QStringLiteral("projet")].outputs[QStringLiteral("sortie")] =
            AudioPatchPoint{QStringLiteral("alsa_output.debranchee"), 1, QStringLiteral("Principale")};
        const AudioPatchChoice choice{QStringLiteral("projet"), QStringLiteral("Le Songe"), QStringLiteral("sortie"),
                                      QStringLiteral("Principale"), QStringLiteral("alsa_output.debranchee"), false};
        AudioDeviceInfo present;
        present.persistentId = QStringLiteral("alsa_output.presente");
        present.name = QStringLiteral("Présente");
        present.maxOutputChannels = 2;
        PreferencesDialog d(prefs, defaultShortcuts(), rec.apply(), nullptr, std::vector<AudioDeviceInfo>{present}, choice);
        auto* combo = field<QComboBox>(d, "prefAudioOutput");
        QCOMPARE(combo->count(), 3);
        QVERIFY(combo->currentText().contains(QStringLiteral("(absente)")));
        QVERIFY(d.preferences() == prefs); // rien de changé
        combo->setCurrentIndex(combo->findData(present.persistentId));
        QCOMPARE(d.preferences().audioPatch.at(QStringLiteral("projet")).outputs.at(QStringLiteral("sortie")).device, present.persistentId);
        combo->setCurrentIndex(0); // « (aucune) »
        QVERIFY(!d.preferences().audioPatch.at(QStringLiteral("projet")).outputs.count(QStringLiteral("sortie")));
        // Sans sortie dans le projet : liste désactivée.
        PreferencesDialog noOutput(Preferences{}, defaultShortcuts(), rec.apply(), nullptr, std::vector<AudioDeviceInfo>{present});
        QVERIFY(!field<QComboBox>(noOutput, "prefAudioOutput")->isEnabled());
    }

    void passwordSection()
    {
        Preferences prefs;
        prefs.showModePassword = makePasswordHash(QStringLiteral("régie"));
        Recorder rec;
        PreferencesDialog d(prefs, defaultShortcuts(), rec.apply());
        d.setPage(PreferencesDialog::Page::ShowMode);
        auto* current = field<QLineEdit>(d, "currentPassword");
        auto* fresh = field<QLineEdit>(d, "newPassword");
        auto* confirm = field<QLineEdit>(d, "confirmPassword");
        QCOMPARE(current->echoMode(), QLineEdit::Password);
        QVERIFY(field<QLabel>(d, "passwordState")->text().startsWith(QStringLiteral("Mot de passe Spectacle actif")));

        // Confirmation différente : OK désactivé.
        fresh->setText(QStringLiteral("nouveau"));
        confirm->setText(QStringLiteral("nouvea"));
        QVERIFY(!d.okButton()->isEnabled());
        confirm->setText(QStringLiteral("nouveau"));
        QVERIFY(d.okButton()->isEnabled());
        current->setText(QStringLiteral("régie"));
        QCOMPARE(d.passwordChange()->current, QStringLiteral("régie"));
        QCOMPARE(d.passwordChange()->newPassword, QStringLiteral("nouveau"));

        // Refus par la logique : la boîte reste ouverte, avec le message.
        rec.refuse = Error{ErrorCode::InvalidArgument, QStringLiteral("Mot de passe actuel incorrect")};
        d.accept();
        QCOMPARE(rec.calls, 1);
        QVERIFY(d.result() != QDialog::Accepted);
        QVERIFY(field<QLabel>(d, "preferencesProblems")->text().contains(QStringLiteral("incorrect")));

        // Retirer : le nouveau mot de passe est ignoré.
        rec.refuse.reset();
        field<QCheckBox>(d, "removePassword")->setChecked(true);
        QVERIFY(!fresh->isEnabled());
        confirm->setText(QStringLiteral("x")); // ignoré
        QVERIFY(d.okButton()->isEnabled());
        d.accept();
        QCOMPARE(d.result(), int(QDialog::Accepted));
        QCOMPARE(rec.password->current, QStringLiteral("régie"));
        QVERIFY(rec.password->newPassword.isEmpty());
    }
};

QTEST_MAIN(TstPreferencesDialog)
#include "tst_preferencesdialog.moc"
