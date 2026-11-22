#include "CueTreeModel.h"
#include "Inspector.h"
#include "MainWindow.h"
#include "TimeText.h"
#include "project/ProjectFormat.h"
#include "support/LargeProject.h"

#include <QAbstractItemDelegate>
#include <QElapsedTimer>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QClipboard>
#include <QLabel>
#include <QLoggingCategory>
#include <QDockWidget>
#include <QToolButton>
#include <QPointer>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTreeView>
#include <QtTest>

#include <functional>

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

// Répond « Oui » à la prochaine boîte de question modale (confirmation de suppression).
void acceptNextQuestion()
{
    QTimer::singleShot(0, [] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
            box->button(QMessageBox::Yes)->click();
    });
}

std::vector<CueId> rootCues(MainWindow& w) { return w.dispatcher().project().cueLists().front().children; }

// Procédure de secours S1 (TESTING.md), appliquée comme dans un éditeur de texte : supprime les
// lignes de « "showModePassword": { » à la ligne « }, » qui la referme. Renvoie le nombre de lignes.
int removePasswordBlock(const QString& path)
{
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly))
        return -1;
    QByteArray edited;
    int removed = 0;
    bool inBlock = false;
    for (const QByteArray& line : in.readAll().split('\n')) {
        if (!inBlock && line.trimmed().startsWith("\"showModePassword\": {"))
            inBlock = true;
        if (inBlock) {
            ++removed;
            inBlock = line.trimmed() != "},";
            continue;
        }
        edited += line + '\n';
    }
    in.close();
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(edited) != edited.size())
        return -1;
    return removed;
}

void setWaitDuration(MainWindow& w, CueId id, const QString& text)
{
    QVERIFY(w.cueModel()->setData(w.cueModel()->indexOf(id, CueTreeModel::Action), text));
}

} // namespace

class TstMainWindow : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        // Jamais les préférences réelles de l'utilisateur.
        QStandardPaths::setTestModeEnabled(true);
        // Le journal de l'application est vérifié par tst_log : pas de bruit ici.
        QLoggingCategory::setFilterRules(QStringLiteral("cueba.*=false"));
    }
    void init() { QFile::remove(PreferencesStore::defaultPath()); }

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
        // E2 / I2 : aucun élément de menu visible sans action branchée, sous-menus et menu
        // contextuel compris.
        MainWindow w;
        const QMetaMethod triggered = QMetaMethod::fromSignal(&QAction::triggered);
        int count = 0;
        std::function<void(QMenu*)> visit = [&](QMenu* menu) {
            QVERIFY2(!menu->actions().isEmpty(), qPrintable(menu->title()));
            for (QAction* a : menu->actions()) {
                if (a->isSeparator())
                    continue;
                if (a->menu()) {
                    visit(a->menu());
                    continue;
                }
                ++count;
                QVERIFY2(SignalPeek::connected(a, triggered), qPrintable(a->text()));
            }
        };
        for (QAction* menuAction : w.menuBar()->actions()) {
            QVERIFY(menuAction->menu());
            visit(menuAction->menu());
        }
        // Fichier 5, Édition 8, Cue 11 + 7 couleurs, Exécution 6, Mode 3, Affichage 4
        QCOMPARE(count, 44);
        count = 0;
        std::unique_ptr<QMenu> context(w.createContextMenu());
        visit(context.get());
        QCOMPARE(count, 20); // 5 presse-papiers/suppression, 3 groupes, 7 couleurs, activation, 2 groupes, 2 affichage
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
        const QModelIndex nameIndex = w.viewIndex(wait, CueTreeModel::Name);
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
        w.cueView()->edit(w.viewIndex(wait, CueTreeModel::Name));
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
            w.cueView()->edit(w.viewIndex(wait, CueTreeModel::Name));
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

    void showModeLocksEveryEditingPath()
    {
        // H1 : chaque voie d'édition est refusée, projet identique octet pour octet.
        QTemporaryDir dir;
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QVERIFY(w.createCue(cuetype::Group).ok());
        QVERIFY(w.createCue(cuetype::Memo).ok());
        QVERIFY(w.createCue(cuetype::Stop).ok());
        const CueId group = cueByNumber(w, "1")->id();
        const CueId memo = cueByNumber(w, "2")->id();
        const CueId stop = cueByNumber(w, "3")->id();
        QVERIFY(w.cueModel()->setData(w.cueModel()->indexOf(stop, CueTreeModel::Action), QStringLiteral("2")));
        const QString other = dir.filePath(QStringLiteral("autre.cueba"));
        QVERIFY(w.saveToFile(other).ok());
        w.selectCue(memo);
        const QByteArray before = serializeProject(w.dispatcher().project(), {});

        w.enterShowMode();
        QCOMPARE(w.dispatcher().mode(), AppMode::Show);
        QCOMPARE(w.cueView()->editTriggers(), QAbstractItemView::NoEditTriggers);

        // Édition directe dans la liste (le modèle transmet au dispatcher, qui refuse).
        QSignalSpy failed(w.cueModel(), &CueTreeModel::editFailed);
        for (int column : {CueTreeModel::Number, CueTreeModel::Name, CueTreeModel::PreWait, CueTreeModel::PostWait})
            QVERIFY(!w.cueModel()->setData(w.cueModel()->indexOf(memo, column), QStringLiteral("9")));
        QVERIFY(!w.cueModel()->setData(w.cueModel()->indexOf(group, CueTreeModel::Action), QStringLiteral("Parallèle")));
        QCOMPARE(failed.count(), 5);
        QVERIFY(failed.at(0).at(0).toString().contains(QStringLiteral("Mode Spectacle")));

        // Opérations publiques.
        QCOMPARE(w.createCue(cuetype::Memo).error().code, ErrorCode::LockedInShowMode);
        QCOMPARE(w.deleteCues({memo}, ReferencePolicy::Clear).error().code, ErrorCode::LockedInShowMode);
        QCOMPARE(w.openFile(other).error().code, ErrorCode::LockedInShowMode);
        w.newProject();
        QCOMPARE(w.currentFile(), other);

        // Raccourcis clavier d'édition dans la liste.
        w.cueView()->setFocus();
        QTest::keyClick(w.cueView(), Qt::Key_Delete);
        QTest::keyClick(w.cueView(), Qt::Key_1, Qt::ControlModifier);
        QTest::keyClick(w.cueView(), Qt::Key_Z, Qt::ControlModifier);
        QTest::keyClick(w.cueView(), Qt::Key_BracketLeft, Qt::ControlModifier);

        // Menus : chaque action d'édition, même réactivée de force, est refusée par la logique.
        w.selectCue(memo);
        w.copySelection(); // copier reste permis en Spectacle (lecture seule)
        QVERIFY(QApplication::clipboard()->mimeData()->hasFormat(QString::fromLatin1(kFragmentMimeType)));
        QCOMPARE(w.pasteClipboard().error().code, ErrorCode::LockedInShowMode);
        const QStringList editing = {"actionCut", "actionPaste", "actionDuplicate", "actionGroup", "actionUngroup",
                                     "actionRenumber", "actionColor_red", "actionColor_none",
                                     "actionNew", "actionOpen", "actionUndo", "actionRedo", "actionDelete",
                                     "actionToggleEnabled", "actionIndent", "actionOutdent", "actionSetShowPassword",
                                     "actionNew_memo", "actionNew_wait", "actionNew_group", "actionNew_start",
                                     "actionNew_stop"};
        for (const QString& name : editing) {
            QAction* a = action(w, name);
            QVERIFY2(!a->isEnabled(), qPrintable(name));
            a->setEnabled(true);
            a->trigger();
        }
        QCOMPARE(serializeProject(w.dispatcher().project(), {}), before);
        QCOMPARE(w.dispatcher().project().findCue(stop)->targets, std::vector<CueId>{memo});
        QVERIFY(!w.hasShowPassword());
    }

    void operationsStayActiveInShowMode()
    {
        // H2 et H3 : GO, STOP, Tout arrêter, PANIC, Enregistrer ; changer de mode n'arrête rien.
        QTemporaryDir dir;
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Wait).ok());
        QVERIFY(w.createCue(cuetype::Wait).ok());
        const CueId first = cueByNumber(w, "1")->id();
        const CueId second = cueByNumber(w, "2")->id();
        setWaitDuration(w, first, QStringLiteral("30"));
        setWaitDuration(w, second, QStringLiteral("30"));
        w.selectCue(first);
        action(w, "actionGo")->trigger();
        QTRY_COMPARE(w.engine().state(first), CueRunState::Running);

        w.enterShowMode();
        w.engine().sync();
        QCOMPARE(w.engine().state(first), CueRunState::Running); // pas d'arrêt au changement de mode
        QTRY_COMPARE(w.currentCue(), second);
        QVERIFY(action(w, "actionGo")->isEnabled());
        action(w, "actionGo")->trigger();
        QTRY_COMPARE(w.engine().state(second), CueRunState::Running);
        w.selectCue(first);
        QVERIFY(action(w, "actionStop")->isEnabled());
        action(w, "actionStop")->trigger();
        QTRY_COMPARE(w.engine().state(first), CueRunState::Idle);
        QVERIFY(w.saveToFile(dir.filePath(QStringLiteral("spectacle.cueba"))).ok());

        QVERIFY(w.leaveShowMode().ok());
        w.engine().sync();
        QCOMPARE(w.engine().state(second), CueRunState::Running);
        w.enterShowMode();
        action(w, "actionPanic")->trigger();
        QTRY_COMPARE(w.engine().state(second), CueRunState::Idle);
    }

    void showModeIsVisibleAndClosesEditors()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        QVERIFY(w.createCue(cuetype::Memo).ok());
        const CueId memo = cueByNumber(w, "1")->id();
        auto* banner = w.findChild<QLabel*>(QStringLiteral("showModeBanner"));
        QVERIFY(banner && !banner->isVisible());

        w.cueView()->edit(w.viewIndex(memo, CueTreeModel::Name));
        QPointer<QLineEdit> editor = qobject_cast<QLineEdit*>(QApplication::focusWidget());
        QVERIFY(editor);
        QTest::keyClicks(editor, QStringLiteral("abandon")); // QTest ne simule que l'ASCII
        w.enterShowMode();
        QVERIFY(banner->isVisible());
        QVERIFY(w.windowTitle().startsWith(QStringLiteral("[SPECTACLE] ")));
        QTRY_VERIFY(editor.isNull() || !editor->isVisible()); // éditeur fermé
        QCOMPARE(w.dispatcher().project().findCue(memo)->name, QString()); // saisie abandonnée, rien d'appliqué

        QVERIFY(w.leaveShowMode().ok());
        QVERIFY(!banner->isVisible());
        QVERIFY(!w.windowTitle().startsWith(QStringLiteral("[SPECTACLE]")));
    }

    void showPasswordProtectsLeaving()
    {
        // H4 : mot de passe juste et faux ; enregistré dans les préférences, jamais en clair.
        {
            MainWindow w;
            QVERIFY(w.setShowPassword(QStringLiteral("régie")).ok());
            QVERIFY(w.hasShowPassword());
            w.enterShowMode();
            QCOMPARE(w.setShowPassword(QString()).error().code, ErrorCode::LockedInShowMode);
            auto wrong = w.leaveShowMode(QStringLiteral("Régie"));
            QVERIFY(!wrong.ok());
            QCOMPARE(w.dispatcher().mode(), AppMode::Show);
            QVERIFY(!w.leaveShowMode().ok());
            QVERIFY(w.leaveShowMode(QStringLiteral("régie")).ok());
            QCOMPARE(w.dispatcher().mode(), AppMode::Edit);
        }
        QFile file(PreferencesStore::defaultPath());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(!file.readAll().contains("gie"));
        MainWindow again; // relu depuis les préférences
        QVERIFY(again.hasShowPassword());
        QVERIFY(again.setShowPassword(QString()).ok());
        QVERIFY(!again.hasShowPassword());
    }

    void forgottenPasswordRescueProcedure()
    {
        // Procédure S1 : le bloc supprimé pendant que l'application tourne est réécrit à la
        // fermeture (d'où « application fermée ») ; supprimé application fermée, il disparaît
        // et le Mode Spectacle se quitte sans mot de passe.
        const QString path = PreferencesStore::defaultPath();
        {
            MainWindow w;
            QVERIFY(w.setShowPassword(QStringLiteral("oublié")).ok());
            QCOMPARE(removePasswordBlock(path), 4);
            QVERIFY(w.close());
        }
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::ReadOnly));
            QVERIFY(f.readAll().contains("showModePassword"));
        }
        QCOMPARE(removePasswordBlock(path), 4); // application fermée
        MainWindow w;
        QVERIFY(!w.hasShowPassword());
        w.enterShowMode();
        QCOMPARE(w.dispatcher().mode(), AppMode::Show);
        QVERIFY(w.leaveShowMode().ok());
        QCOMPARE(w.dispatcher().mode(), AppMode::Edit);
    }

    void controlPanelButtonsCarryRealActions()
    {
        // I2 : chaque bouton des commandes générales porte une action branchée et suit son état.
        MainWindow w;
        auto* panel = w.findChild<QWidget*>(QStringLiteral("controlPanel"));
        QVERIFY(panel);
        const auto buttons = panel->findChildren<QToolButton*>();
        QCOMPARE(buttons.size(), 6);
        const QMetaMethod triggered = QMetaMethod::fromSignal(&QAction::triggered);
        for (QToolButton* b : buttons) {
            QVERIFY2(b->defaultAction(), qPrintable(b->objectName()));
            QVERIFY2(SignalPeek::connected(b->defaultAction(), triggered), qPrintable(b->objectName()));
            QCOMPARE(b->isEnabled(), b->defaultAction()->isEnabled());
        }
        QCOMPARE(panel->findChild<QToolButton*>(QStringLiteral("goButton"))->defaultAction(), action(w, "actionGo"));
        QCOMPARE(panel->findChild<QToolButton*>(QStringLiteral("panicButton"))->defaultAction(), action(w, "actionPanic"));
    }

    void previousNextSkipDisabledCues()
    {
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Memo).ok());
        QVERIFY(w.createCue(cuetype::Memo).ok());
        QVERIFY(w.createCue(cuetype::Memo).ok());
        const CueId one = cueByNumber(w, "1")->id();
        const CueId two = cueByNumber(w, "2")->id();
        const CueId three = cueByNumber(w, "3")->id();
        w.selectCue(two);
        action(w, "actionToggleEnabled")->trigger();
        w.selectCue(one);
        auto* next = w.findChild<QLabel*>(QStringLiteral("nextCueLabel"));
        QTRY_VERIFY(next->text().endsWith(QStringLiteral("1")));
        action(w, "actionNext")->trigger();
        QCOMPARE(w.currentCue(), three);
        QVERIFY(!action(w, "actionNext")->isEnabled());
        action(w, "actionPrevious")->trigger();
        QCOMPARE(w.currentCue(), one);
        QVERIFY(!action(w, "actionPrevious")->isEnabled());
        w.cueView()->selectionModel()->clear();
        QVERIFY(action(w, "actionNext")->isEnabled());
        action(w, "actionNext")->trigger();
        QCOMPARE(w.currentCue(), one);
        // Utilisables en Mode Spectacle.
        w.enterShowMode();
        QVERIFY(action(w, "actionNext")->isEnabled());
    }

    void outcomesAndPlayheadAreShown()
    {
        // I3 : terminée, arrêtée, échec (avec message), et marque de la prochaine cue.
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Memo).ok());
        QVERIFY(w.createCue(cuetype::Wait).ok());
        QVERIFY(w.createCue(cuetype::Stop).ok());
        const CueId memo = cueByNumber(w, "1")->id();
        const CueId wait = cueByNumber(w, "2")->id();
        const CueId stop = cueByNumber(w, "3")->id();
        setWaitDuration(w, wait, QStringLiteral("30"));
        QVERIFY(w.cueModel()->setData(w.cueModel()->indexOf(stop, CueTreeModel::Action), QStringLiteral("1")));
        QVERIFY(w.deleteCues({memo}, ReferencePolicy::Keep).ok()); // cible cassée : la cue 3 échouera
        auto state = [&](CueId id) { return w.cueModel()->indexOf(id, CueTreeModel::State).data().toString(); };

        w.selectCue(wait);
        QTRY_VERIFY(!w.cueModel()->indexOf(wait, CueTreeModel::Number).data(Qt::DecorationRole).isNull());
        QVERIFY(!w.cueModel()->indexOf(wait, CueTreeModel::Type).data(Qt::DecorationRole).isNull());
        action(w, "actionGo")->trigger();
        QTRY_COMPARE(state(wait), QStringLiteral("En cours"));
        QTRY_VERIFY(w.cueModel()->indexOf(wait, CueTreeModel::Number).data(Qt::DecorationRole).isNull());
        QTRY_COMPARE(w.currentCue(), stop);
        action(w, "actionGo")->trigger(); // cible absente : échec
        QTRY_COMPARE(state(stop), QStringLiteral("Échec"));
        QVERIFY(w.cueModel()->indexOf(stop, CueTreeModel::State).data(Qt::ToolTipRole).toString().startsWith(QStringLiteral("Échec")));
        QVERIFY(!w.findChild<QLabel*>(QStringLiteral("lastErrorLabel"))->text().isEmpty());
        QCOMPARE(w.findChild<QLabel*>(QStringLiteral("runningLabel"))->text(), QStringLiteral("1 cue en cours"));
        action(w, "actionStopAll")->trigger();
        QTRY_COMPARE(state(wait), QStringLiteral("Arrêtée"));
        QVERIFY(w.createCue(cuetype::Memo).ok());
        const CueId memo2 = w.currentCue();
        action(w, "actionGo")->trigger();
        QTRY_COMPARE(state(memo2), QStringLiteral("Terminée"));
    }

    void panelLayoutIsRestored()
    {
        // L3 : la disposition des panneaux est enregistrée à la fermeture et restaurée.
        {
            MainWindow w;
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            auto* dock = w.findChild<QDockWidget*>(QStringLiteral("controlDock"));
            QVERIFY(dock && dock->isVisible());
            dock->hide();
            QVERIFY(w.close());
            QVERIFY(!w.preferences().windowState.isEmpty());
        }
        MainWindow again;
        again.show();
        QVERIFY(QTest::qWaitForWindowExposed(&again));
        QVERIFY(!again.findChild<QDockWidget*>(QStringLiteral("controlDock"))->isVisible());
        QVERIFY(!action(again, "actionToggleControlDock")->isChecked());
    }

    void listOperationsFromTheWindow()
    {
        // I4 : copier/coller, dupliquer, couper, regrouper/dissocier, renuméroter, couleur, activation.
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        for (int i = 0; i < 3; ++i)
            QVERIFY(w.createCue(cuetype::Memo).ok());
        const std::vector<CueId> base = rootCues(w);
        w.selectCues({base[0], base[1]});
        w.copySelection();
        w.selectCue(base[2]);
        QVERIFY(w.pasteClipboard().ok());
        QCOMPARE(rootCues(w).size(), size_t(5));
        QCOMPARE(w.selectedCues().size(), size_t(2)); // les copies sont sélectionnées
        QCOMPARE(w.dispatcher().project().findCue(rootCues(w)[3])->number.text(), QStringLiteral("4"));
        action(w, "actionUndo")->trigger();
        QCOMPARE(rootCues(w), base);

        w.selectCue(base[0]);
        QVERIFY(w.duplicateSelection().ok());
        QCOMPARE(rootCues(w).size(), size_t(4));
        action(w, "actionUndo")->trigger();

        w.selectCues({base[0], base[2]});
        QVERIFY(w.groupSelection().ok());
        const CueId group = w.currentCue();
        QCOMPARE(w.dispatcher().project().findCue(group)->children(), (std::vector<CueId>{base[0], base[2]}));
        QVERIFY(action(w, "actionUngroup")->isEnabled());
        QVERIFY(w.ungroupCurrent(ReferencePolicy::Keep).ok());
        QCOMPARE(rootCues(w), (std::vector<CueId>{base[0], base[2], base[1]})); // enfants à la place du groupe
        action(w, "actionUndo")->trigger();
        action(w, "actionUndo")->trigger();
        QCOMPARE(rootCues(w), base);

        w.selectCues(base);
        QVERIFY(w.renumberSelection(10, 10).ok());
        QCOMPARE(w.dispatcher().project().findCue(base[2])->number.text(), QStringLiteral("30"));
        action(w, "actionColor_blue")->trigger();
        QVERIFY(w.dispatcher().project().findCue(base[1])->color == CueColor::Blue);
        QVERIFY(!w.cueModel()->indexOf(base[1], CueTreeModel::Name).data(Qt::DecorationRole).isNull());
        action(w, "actionToggleEnabled")->trigger(); // toutes activées → toutes désactivées
        for (const CueId& id : base)
            QVERIFY(!w.dispatcher().project().findCue(id)->enabled);
        action(w, "actionUndo")->trigger(); // une seule étape d'annulation
        for (const CueId& id : base)
            QVERIFY(w.dispatcher().project().findCue(id)->enabled);

        w.selectCue(base[1]);
        acceptNextQuestion();
        action(w, "actionCut")->trigger();
        QCOMPARE(rootCues(w).size(), size_t(2));
        w.selectCue(base[2]);
        QVERIFY(w.pasteClipboard().ok());
        QCOMPARE(w.dispatcher().project().findCue(rootCues(w)[2])->number.text(), QStringLiteral("20")); // numéro libre gardé
    }

    void filterSearchAndType()
    {
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Memo).ok());  // 1
        QVERIFY(w.createCue(cuetype::Wait).ok());  // 2
        QVERIFY(w.createCue(cuetype::Group).ok()); // 3
        QVERIFY(w.createCue(cuetype::Memo).ok());  // 4, dans le groupe ensuite
        const std::vector<CueId> ids = rootCues(w);
        QVERIFY(w.cueModel()->setData(w.cueModel()->indexOf(ids[0], CueTreeModel::Name), QStringLiteral("Été indien")));
        QVERIFY(w.cueModel()->setData(w.cueModel()->indexOf(ids[3], CueTreeModel::Name), QStringLiteral("Entrée")));
        setWaitDuration(w, ids[1], QStringLiteral("30"));
        w.selectCue(ids[3]);
        action(w, "actionIndent")->trigger(); // 4 dans le groupe 3

        // Pas de normalisation des accents ; casse ignorée.
        w.setFilter(QStringLiteral("ete"));
        QVERIFY(!w.viewIndex(ids[0]).isValid());
        w.setFilter(QStringLiteral("ÉTÉ"));
        QVERIFY(w.viewIndex(ids[0]).isValid());
        QVERIFY(!w.viewIndex(ids[1]).isValid());
        // Le groupe qui contient une cue retenue reste affiché (et développé).
        w.setFilter(QStringLiteral("entrée"));
        QVERIFY(w.viewIndex(ids[2]).isValid());
        QVERIFY(w.viewIndex(ids[3]).isValid());
        QVERIFY(w.cueView()->isExpanded(w.viewIndex(ids[2])));
        // Par numéro, et par type.
        w.setFilter(QStringLiteral("2"));
        QVERIFY(w.viewIndex(ids[1]).isValid() && !w.viewIndex(ids[0]).isValid());
        w.setFilter({}, cuetype::Memo);
        QVERIFY(w.viewIndex(ids[0]).isValid() && !w.viewIndex(ids[1]).isValid());

        // GO suit l'ordre réel du projet : la cue 2, masquée, part au GO suivant.
        w.selectCue(ids[0]);
        action(w, "actionGo")->trigger();
        QTRY_COMPARE(w.engine().status().playhead, ids[1]);
        QTRY_VERIFY(w.findChild<QLabel*>(QStringLiteral("nextCueLabel"))->text().endsWith(QStringLiteral("2")));
        QVERIFY(action(w, "actionGo")->isEnabled());
        action(w, "actionGo")->trigger();
        QTRY_COMPARE(w.engine().state(ids[1]), CueRunState::Running);

        w.setFilter({});
        QVERIFY(w.viewIndex(ids[1]).isValid());
        w.engine().stopAll();
    }

    void filterCostWith5000Cues()
    {
        // M2 : filtre à 5 000 cues (le seuil de 50 ms vaut pour la version Release, voir TESTING.md).
        MainWindow w;
        QVERIFY(w.dispatcher().replaceProject(test::makeLargeProject(w.dispatcher().project().typesPtr())).ok());
        std::vector<qint64> us;
        for (int i = 0; i < 10; ++i) {
            QElapsedTimer t;
            t.start();
            w.setFilter(i % 2 ? QStringLiteral("réglage") : QStringLiteral("12.3"));
            us.push_back(t.nsecsElapsed() / 1000);
        }
        std::sort(us.begin(), us.end());
        qInfo("Filtre sur 5 000 cues : médiane %lld µs, max %lld µs", static_cast<long long>(us[us.size() / 2]),
              static_cast<long long>(us.back()));
        QVERIFY2(us[us.size() / 2] < 500000, "plus de 500 ms par filtrage");
    }

    void inspectorFollowsSelectionAndMode()
    {
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Memo).ok());
        QVERIFY(w.createCue(cuetype::Wait).ok());
        const CueId memo = cueByNumber(w, "1")->id();
        const CueId wait = cueByNumber(w, "2")->id();
        QCOMPARE(w.inspector()->cue(), wait);
        w.selectCue(memo);
        QCOMPARE(w.inspector()->cue(), memo);
        auto* name = w.inspector()->findChild<QLineEdit*>(QStringLiteral("inspectorName"));
        name->setText(QStringLiteral("Depuis l'inspecteur"));
        name->setModified(true);
        emit name->editingFinished();
        QCOMPARE(w.cueModel()->indexOf(memo, CueTreeModel::Name).data().toString(), QStringLiteral("Depuis l'inspecteur"));
        QCOMPARE(w.currentCue(), memo); // la sélection reste sur la cue modifiée
        w.selectCues({memo, wait});
        QCOMPARE(w.inspector()->cue(), CueId());
        w.selectCue(memo);
        w.enterShowMode();
        QVERIFY(!name->isEnabled());
        QVERIFY(w.leaveShowMode().ok());
        QVERIFY(name->isEnabled());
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
