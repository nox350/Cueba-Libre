#include "CueTreeModel.h"
#include "MainWindow.h"
#include "TimeText.h"
#include "support/LargeProject.h"

#include <QAbstractItemDelegate>
#include <QElapsedTimer>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTreeView>
#include <QtTest>

using namespace cueba;
using namespace cueba::ui;
using namespace std::chrono_literals;

namespace {

QAction* action(MainWindow& w, const QString& name)
{
    auto* a = w.findChild<QAction*>(name);
    if (!a)
        qFatal("action %s introuvable", qPrintable(name));
    return a;
}

const Cue* cueByNumber(const MainWindow& w, const QString& number)
{
    auto n = CueNumber::parse(number);
    return n.ok() ? const_cast<MainWindow&>(w).dispatcher().project().findByNumber(n.value()) : nullptr;
}

// QObject::isSignalConnected est protégée : on la nomme depuis une classe dérivée (accès légal).
struct SignalPeek : QObject {
    static bool connected(const QObject* o, const QMetaMethod& signal)
    {
        return (o->*(&SignalPeek::isSignalConnected))(signal);
    }
};

void setWaitDuration(MainWindow& w, CueId id, const QString& text)
{
    QVERIFY(w.cueModel()->setData(w.cueModel()->indexOf(id, CueTreeModel::Action), text));
}

} // namespace

class TstMainWindow : public QObject {
    Q_OBJECT
private slots:
    void titleShowsProjectAndModifiedState()
    {
        MainWindow w;
        QVERIFY(w.windowTitle().endsWith(QStringLiteral("— Cueba - Libre")));
        QVERIFY(w.windowTitle().startsWith(QStringLiteral("Sans titre")));
        QVERIFY(!w.isWindowModified());
        QVERIFY(w.createCue(cuetype::Memo).ok());
        QVERIFY(w.isWindowModified());
    }

    void everyMenuActionHasARealAction()
    {
        // E2 : aucun élément de menu visible sans action branchée.
        MainWindow w;
        const QMetaMethod triggered = QMetaMethod::fromSignal(&QAction::triggered);
        int count = 0;
        for (QAction* menuAction : w.menuBar()->actions()) {
            QVERIFY(menuAction->menu());
            QVERIFY2(!menuAction->menu()->actions().isEmpty(), qPrintable(menuAction->text()));
            for (QAction* a : menuAction->menu()->actions()) {
                if (a->isSeparator())
                    continue;
                ++count;
                QVERIFY2(SignalPeek::connected(a, triggered), qPrintable(a->text()));
            }
        }
        QCOMPARE(count, 20); // Fichier 5, Édition 3, Cue 8, Exécution 4
    }

    void createAndEditWithUndo()
    {
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Memo).ok());
        QVERIFY(w.createCue(cuetype::Wait).ok());
        const Cue* memo = cueByNumber(w, "1");
        const Cue* wait = cueByNumber(w, "2");
        QVERIFY(memo && wait);
        QCOMPARE(w.currentCue(), wait->id()); // la nouvelle cue est sélectionnée
        const CueId memoId = memo->id();

        const QString accented = QStringLiteral("Entrée d'Ève — « été » ½ 🔥");
        QVERIFY(w.cueModel()->setData(w.cueModel()->indexOf(memoId, CueTreeModel::Name), accented));
        QCOMPARE(w.dispatcher().project().findCue(memoId)->name, accented);
        QCOMPARE(w.cueModel()->indexOf(memoId, CueTreeModel::Name).data().toString(), accented);
        QCOMPARE(w.currentCue(), wait->id()); // la sélection survit à la reconstruction

        action(w, "actionUndo")->trigger();
        QCOMPARE(w.dispatcher().project().findCue(memoId)->name, QString());
        action(w, "actionRedo")->trigger();
        QCOMPARE(w.dispatcher().project().findCue(memoId)->name, accented);
    }

    void invalidEditsAreRefusedWithMessage()
    {
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Memo).ok());
        QVERIFY(w.createCue(cuetype::Wait).ok());
        const CueId wait = cueByNumber(w, "2")->id();
        QSignalSpy failed(w.cueModel(), &CueTreeModel::editFailed);
        QVERIFY(!w.cueModel()->setData(w.cueModel()->indexOf(wait, CueTreeModel::Number), QStringLiteral("1")));
        QVERIFY(!w.cueModel()->setData(w.cueModel()->indexOf(wait, CueTreeModel::Action), QStringLiteral("deux")));
        QVERIFY(!w.cueModel()->setData(w.cueModel()->indexOf(wait, CueTreeModel::PreWait), QStringLiteral("-1")));
        QCOMPARE(failed.count(), 3);
        QVERIFY(!w.statusBar()->currentMessage().isEmpty());
        QCOMPARE(w.dispatcher().project().findCue(wait)->number.text(), QStringLiteral("2"));
        QVERIFY(!w.cueModel()->flags(w.cueModel()->indexOf(wait, CueTreeModel::Type)).testFlag(Qt::ItemIsEditable));
    }

    void durationText()
    {
        QCOMPARE(formatDuration(1500ms), QStringLiteral("1,5"));
        QCOMPARE(formatDuration(65250ms), QStringLiteral("1:05,25"));
        QCOMPARE(formatDuration(3600s), QStringLiteral("1:00:00"));
        QCOMPARE(parseDuration(QStringLiteral("1,5")).value(), Duration(1500ms));
        QCOMPARE(parseDuration(QStringLiteral("1.5 s")).value(), Duration(1500ms));
        QCOMPARE(parseDuration(QStringLiteral("1:05,25")).value(), Duration(65250ms));
        QCOMPARE(parseDuration(QStringLiteral("")).value(), Duration(0));
        QVERIFY(!parseDuration(QStringLiteral("1:75")).ok());
        QVERIFY(!parseDuration(QStringLiteral("99999999999999")).ok());
        QVERIFY(!parseDuration(QStringLiteral("abc")).ok());
    }

    void spaceGoesOnlyOutsideTextFields()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        QVERIFY(w.createCue(cuetype::Wait).ok());
        const CueId wait = cueByNumber(w, "1")->id();
        setWaitDuration(w, wait, QStringLiteral("30"));

        // Dans le champ de saisie du nom : l'espace s'écrit, GO ne part pas ; Échap annule la saisie.
        const QModelIndex nameIndex = w.cueModel()->indexOf(wait, CueTreeModel::Name);
        w.cueView()->setCurrentIndex(nameIndex);
        w.cueView()->edit(nameIndex);
        auto* editor = qobject_cast<QLineEdit*>(QApplication::focusWidget());
        QVERIFY(editor);
        QTest::keyClicks(editor, QStringLiteral("a"));
        QTest::keyClick(editor, Qt::Key_Space);
        QTest::keyClicks(editor, QStringLiteral("b"));
        QCOMPARE(editor->text(), QStringLiteral("a b"));
        w.engine().sync();
        QCOMPARE(w.engine().state(wait), CueRunState::Idle);
        QTest::keyClick(editor, Qt::Key_Return); // validation différée par le délégué Qt
        QTRY_COMPARE(w.dispatcher().project().findCue(wait)->name, QStringLiteral("a b"));

        // Dans la liste : l'espace fait GO.
        w.cueView()->setFocus();
        QTest::keyClick(w.cueView(), Qt::Key_Space);
        w.engine().sync();
        QCOMPARE(w.engine().state(wait), CueRunState::Running);

        // Échap dans un champ de saisie n'arrête rien ; dans la liste, il arrête tout.
        w.cueView()->edit(w.cueModel()->indexOf(wait, CueTreeModel::Name));
        editor = qobject_cast<QLineEdit*>(QApplication::focusWidget());
        QVERIFY(editor);
        QTest::keyClick(editor, Qt::Key_Escape);
        w.engine().sync();
        QCOMPARE(w.engine().state(wait), CueRunState::Running);
        w.cueView()->setFocus();
        QTest::keyClick(w.cueView(), Qt::Key_Escape);
        w.engine().sync();
        QCOMPARE(w.engine().state(wait), CueRunState::Idle);
    }

    void globalStopAndPanicWorkEverywhere()
    {
        // I1 : Maj+Échap et F12 agissent dans un champ de saisie et dans une boîte modale.
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        QVERIFY(w.createCue(cuetype::Wait).ok());
        const CueId wait = cueByNumber(w, "1")->id();
        setWaitDuration(w, wait, QStringLiteral("30"));
        std::vector<EngineEvent> events;
        connect(&w.engine(), &EngineHost::eventOccurred, this, [&](const EngineEvent& e) { events.push_back(e); });
        auto panics = [&] {
            return std::count_if(events.begin(), events.end(),
                                 [](const EngineEvent& e) { return e.type == EngineEvent::Type::Panic; });
        };

        const auto check = [&](Qt::Key key, Qt::KeyboardModifiers mods, bool panic) {
            w.engine().start(wait);
            w.engine().sync();
            QCOMPARE(w.engine().state(wait), CueRunState::Running);
            w.cueView()->edit(w.cueModel()->indexOf(wait, CueTreeModel::Name));
            auto* editor = qobject_cast<QLineEdit*>(QApplication::focusWidget());
            QVERIFY(editor);
            QTest::keyClicks(editor, QStringLiteral("texte")); // saisie réelle (setText ne la marque pas)
            const auto before = panics();
            QTest::keyClick(editor, key, mods);
            w.engine().sync();
            QCOMPARE(w.engine().state(wait), CueRunState::Idle);
            QCOMPARE(editor->text(), QStringLiteral("texte")); // la saisie n'est pas touchée
            QCOMPARE(panics() - before, panic ? 1 : 0);
            QTest::keyClick(editor, Qt::Key_Escape); // annule la saisie
        };
        check(Qt::Key_Escape, Qt::ShiftModifier, false);
        check(Qt::Key_F12, Qt::NoModifier, true);

        // Boîte de dialogue modale ouverte : F12 agit quand même.
        w.engine().start(wait);
        w.engine().sync();
        QMessageBox box(QMessageBox::Information, QStringLiteral("Essai"), QStringLiteral("Boîte modale"),
                        QMessageBox::Ok, &w);
        box.setModal(true);
        box.show();
        QVERIFY(QTest::qWaitForWindowExposed(&box));
        QTest::keyClick(&box, Qt::Key_F12);
        w.engine().sync();
        QCOMPARE(w.engine().state(wait), CueRunState::Idle);
        box.close();
    }

    void goAdvancesSelectionAndStops()
    {
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Wait).ok());
        QVERIFY(w.createCue(cuetype::Memo).ok());
        const CueId first = cueByNumber(w, "1")->id();
        const CueId second = cueByNumber(w, "2")->id();
        setWaitDuration(w, first, QStringLiteral("30"));
        w.selectCue(first);
        action(w, "actionGo")->trigger();
        QTRY_COMPARE(w.currentCue(), second);
        QTRY_COMPARE(w.engine().state(first), CueRunState::Running);
        QTRY_COMPARE(w.cueModel()->indexOf(first, CueTreeModel::State).data().toString(), QStringLiteral("En cours"));
        QVERIFY(action(w, "actionStopAll")->isEnabled());

        action(w, "actionGo")->trigger(); // dernière cue : la sélection se vide
        QTRY_COMPARE(w.currentCue(), CueId());
        QVERIFY(!action(w, "actionGo")->isEnabled());

        w.selectCue(first);
        QVERIFY(action(w, "actionStop")->isEnabled());
        action(w, "actionStop")->trigger();
        QTRY_COMPARE(w.engine().state(first), CueRunState::Idle);
        QTRY_VERIFY(!action(w, "actionStopAll")->isEnabled());
    }

    void groupsIndentOutdentAndMode()
    {
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Group).ok());
        QVERIFY(w.createCue(cuetype::Memo).ok());
        const CueId group = cueByNumber(w, "1")->id();
        const CueId memo = cueByNumber(w, "2")->id();
        QVERIFY(action(w, "actionIndent")->isEnabled());
        QVERIFY(!action(w, "actionOutdent")->isEnabled());
        action(w, "actionIndent")->trigger();
        const Project& p = w.dispatcher().project();
        QCOMPARE(p.locationOf(memo)->parent, ContainerRef::group(group));
        QCOMPARE(w.currentCue(), memo);
        QVERIFY(action(w, "actionOutdent")->isEnabled());
        action(w, "actionOutdent")->trigger();
        QVERIFY(w.dispatcher().project().locationOf(memo)->parent.isList());
        QCOMPARE(w.dispatcher().project().locationOf(memo)->index, 1);

        QVERIFY(w.cueModel()->setData(w.cueModel()->indexOf(group, CueTreeModel::Action), QStringLiteral("Parallèle")));
        QCOMPARE(w.dispatcher().project().findCue(group)->paramsAs<GroupParams>()->mode, GroupMode::Parallel);
        QVERIFY(w.cueModel()->setData(w.cueModel()->indexOf(group, CueTreeModel::Loops), QStringLiteral("∞")));
        QVERIFY(w.dispatcher().project().findCue(group)->paramsAs<GroupParams>()->loop.isInfinite());
    }

    void targetsDisableAndDelete()
    {
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Memo).ok());
        QVERIFY(w.createCue(cuetype::Stop).ok());
        const CueId memo = cueByNumber(w, "1")->id();
        const CueId stop = cueByNumber(w, "2")->id();
        QVERIFY(w.cueModel()->setData(w.cueModel()->indexOf(stop, CueTreeModel::Action), QStringLiteral("1")));
        QCOMPARE(w.dispatcher().project().findCue(stop)->targets, std::vector<CueId>{memo});
        QVERIFY(!w.cueModel()->setData(w.cueModel()->indexOf(stop, CueTreeModel::Action), QStringLiteral("9")));

        w.selectCue(memo);
        action(w, "actionToggleEnabled")->trigger();
        QVERIFY(!w.dispatcher().project().findCue(memo)->enabled);
        QCOMPARE(w.cueModel()->indexOf(memo, CueTreeModel::State).data().toString(), QStringLiteral("Désactivée"));

        QVERIFY(w.deleteCues({memo}, ReferencePolicy::Clear).ok());
        QVERIFY(!w.dispatcher().project().findCue(memo));
        QVERIFY(w.dispatcher().project().findCue(stop)->targets.empty());
        action(w, "actionUndo")->trigger();
        QCOMPARE(w.dispatcher().project().findCue(stop)->targets, std::vector<CueId>{memo});
    }

    void deletingRunningCueStopsIt()
    {
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Group).ok());
        const CueId group = cueByNumber(w, "1")->id();
        QVERIFY(w.createCue(cuetype::Wait).ok());
        const CueId wait = cueByNumber(w, "2")->id();
        setWaitDuration(w, wait, QStringLiteral("30"));
        action(w, "actionIndent")->trigger(); // l'attente dans le groupe
        w.selectCue(group);                   // la cue suivante après le groupe, hors du groupe
        QVERIFY(w.createCue(cuetype::Wait).ok());
        const CueId other = cueByNumber(w, "3")->id();
        setWaitDuration(w, other, QStringLiteral("30"));
        std::vector<EngineEvent> events;
        connect(&w.engine(), &EngineHost::eventOccurred, this, [&](const EngineEvent& e) { events.push_back(e); });

        // Mode Spectacle : suppression refusée, rien n'est arrêté.
        w.engine().start(group);
        w.engine().start(other);
        w.engine().sync();
        QCOMPARE(w.engine().state(wait), CueRunState::Running);
        w.dispatcher().setMode(AppMode::Show);
        auto refused = w.deleteCues({group}, ReferencePolicy::Keep);
        QVERIFY(!refused.ok());
        QCOMPARE(refused.error().code, ErrorCode::LockedInShowMode);
        w.engine().sync();
        QCOMPARE(w.engine().state(wait), CueRunState::Running);
        w.dispatcher().setMode(AppMode::Edit);

        // Édition : le groupe et sa cue en cours sont arrêtés puis supprimés ; l'autre cue continue.
        QVERIFY(w.deleteCues({group}, ReferencePolicy::Keep).ok());
        w.engine().sync();
        QCOMPARE(w.engine().state(group), CueRunState::Idle);
        QCOMPARE(w.engine().state(wait), CueRunState::Idle);
        QCOMPARE(w.engine().state(other), CueRunState::Running);
        auto stopped = [&](CueId id) {
            return std::count_if(events.begin(), events.end(), [&](const EngineEvent& e) {
                return e.type == EngineEvent::Type::Stopped && e.cue == id;
            });
        };
        QCOMPARE(stopped(group), 1);
        QCOMPARE(stopped(wait), 1);

        // Annuler la suppression ne relance rien.
        action(w, "actionUndo")->trigger();
        QVERIFY(w.dispatcher().project().findCue(wait));
        w.engine().sync();
        QCOMPARE(w.engine().state(wait), CueRunState::Idle);
        w.engine().stopAll();
    }

    void saveOpenAndNew()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("Répétition générale.cueba"));
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Group).ok());
        QVERIFY(w.createCue(cuetype::Wait).ok());
        QVERIFY(w.saveToFile(path).ok());
        QVERIFY(!w.isWindowModified());
        QVERIFY(w.windowTitle().startsWith(QStringLiteral("Répétition générale")));

        w.newProject();
        QCOMPARE(w.dispatcher().project().cueCount(), size_t(0));
        QVERIFY(w.currentFile().isEmpty());
        QVERIFY(!w.dispatcher().canUndo());

        QVERIFY(w.openFile(path).ok());
        QCOMPARE(w.dispatcher().project().cueCount(), size_t(2));
        QCOMPARE(w.currentFile(), path);
        QVERIFY(!w.isWindowModified());

        const QString broken = dir.filePath(QStringLiteral("cassé.cueba"));
        QFile f(broken);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{ pas du json");
        f.close();
        auto r = w.openFile(broken);
        QVERIFY(!r.ok());
        QCOMPARE(w.currentFile(), path); // le projet ouvert n'est pas touché
        QCOMPARE(w.dispatcher().project().cueCount(), size_t(2));
    }

    // Mesure : modification d'une cue dans un projet de 5 000 cues, jusqu'à la liste reconstruite
    // (copie du projet, transmission au moteur, reconstruction du modèle, sélection restaurée).
    void editCostWith5000Cues()
    {
        MainWindow w;
        auto types = createBuiltinCueTypeRegistry();
        QVERIFY(w.dispatcher().replaceProject(test::makeLargeProject(w.dispatcher().project().typesPtr())).ok());
        QCOMPARE(w.dispatcher().project().cueCount(), size_t(5000));
        const CueId target = w.dispatcher().project().cueLists().front().children.front();
        w.selectCue(target);
        std::vector<qint64> us;
        for (int i = 0; i < 20; ++i) {
            QElapsedTimer t;
            t.start();
            QVERIFY(w.cueModel()->setData(w.cueModel()->indexOf(target, CueTreeModel::Name), QStringLiteral("Nom %1").arg(i)));
            us.push_back(t.nsecsElapsed() / 1000);
        }
        QCOMPARE(w.currentCue(), target);
        std::sort(us.begin(), us.end());
        qInfo("Modification dans un projet de 5 000 cues (liste reconstruite) : médiane %lld µs, max %lld µs",
              static_cast<long long>(us[us.size() / 2]), static_cast<long long>(us.back()));
        QVERIFY2(us[us.size() / 2] < 500000, "plus de 500 ms par modification");
    }
};

QTEST_MAIN(TstMainWindow)
#include "tst_mainwindow.moc"
