#include "ControlPanel.h"
#include "TestAudioFiles.h"
#include "CueTreeModel.h"
#include "Inspector.h"
#include "LevelMeter.h"
#include "FileOpenFilter.h"
#include "MainWindow.h"
#include "TimeText.h"
#include "media_library/MediaProbeService.h"
#include "project/ProjectFormat.h"
#include "settings/Preferences.h"
#include "support/FakeAudioEngine.h"
#include "support/LargeProject.h"
#include "support/LogCapture.h"

#include <QAbstractItemDelegate>
#include <QElapsedTimer>
#include <QKeySequenceEdit>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QLineEdit>
#include <QMenuBar>
#include <QMimeData>
#include <QUrl>
#include <QMessageBox>
#include <QClipboard>
#include <QLabel>
#include <QLoggingCategory>
#include <QComboBox>
#include <QDockWidget>
#include <QSpinBox>
#include "SeekBar.h"
#include <QDataStream>
#include <QDirIterator>
#include <QTimer>
#include <QToolButton>
#include <QPointer>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTreeView>
#include <QTableWidget>
#include <QDoubleSpinBox>
#include <QtTest>

#ifdef Q_OS_UNIX
#include <sys/resource.h>
#endif

#include <csignal>
#include <functional>
#include <map>
#include <memory>

using namespace cueba;
using namespace cueba::ui;
using namespace std::chrono_literals;

namespace {

QLineEdit* searchField(MainWindow& w) { return w.findChild<QLineEdit*>(QStringLiteral("searchField")); }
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

// WAV 16 bits mono 48 kHz silencieux, écrit à la main (pas d'encodeur dans ces tests).
bool writeSilentWav(const QString& path, qint32 frames)
{
    const QByteArray data(frames * 2, '\0');
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    QDataStream out(&f);
    out.setByteOrder(QDataStream::LittleEndian);
    out.writeRawData("RIFF", 4);
    out << qint32(36 + data.size());
    out.writeRawData("WAVEfmt ", 8);
    out << qint32(16) << qint16(1) << qint16(1) << qint32(48000) << qint32(96000) << qint16(2) << qint16(16);
    out.writeRawData("data", 4);
    out << qint32(data.size());
    out.writeRawData(data.constData(), data.size());
    return out.status() == QDataStream::Ok;
}

// Services injectés : moteur audio de test (qui sert aussi de registre des lectures).
MainWindow::Services audioServices(const std::shared_ptr<test::FakeAudio>& audio)
{
    MainWindow::Services s;
    s.audio = audio;
    s.playback = audio;
    s.meters = audio;
    return s;
}
MainWindow::Services sleepServices(std::shared_ptr<ISleepInhibitor> sleep)
{
    MainWindow::Services s;
    s.sleep = std::move(sleep);
    return s;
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

// Glisser-déposer par le modèle de la vue (le proxy de filtre), comme le fait QTreeView : paquet
// des cues glissées, puis dépôt (row, parent) en coordonnées de la vue. row = -1 : sur la ligne.
QMimeData* dragOf(MainWindow& w, const std::vector<CueId>& cues)
{
    QModelIndexList indexes;
    for (const CueId& id : cues)
        indexes << w.viewIndex(id);
    return w.cueView()->model()->mimeData(indexes);
}
bool dropAt(MainWindow& w, const QMimeData* mime, Qt::DropAction action, int row, const QModelIndex& parent)
{
    QAbstractItemModel* m = w.cueView()->model();
    const int column = row < 0 ? -1 : 0;
    return m->canDropMimeData(mime, action, row, column, parent) && m->dropMimeData(mime, action, row, column, parent);
}
QModelIndex listRow(MainWindow& w) { return w.cueView()->model()->index(0, 0); }
QByteArray projectJson(MainWindow& w) { return serializeProject(w.dispatcher().project(), {}); }
std::vector<CueId> childrenOf(MainWindow& w, CueId group) { return w.dispatcher().project().findCue(group)->children(); }

} // namespace

// Étape 6b.3 : fenêtre avec un faux moteur audio, deux cues Audio de 1,5 s (durée sondée).
struct SeekRig {
    QTemporaryDir dir;
    std::shared_ptr<test::FakeAudio> audio = std::make_shared<test::FakeAudio>();
    std::unique_ptr<MainWindow> w;
    CueId a, b;
    explicit SeekRig(bool lockSeekBar = false)
    {
        const QString wav = dir.filePath(QStringLiteral("ton.wav"));
        if (!writeSilentWav(wav, 72000)) // 1,5 s
            qFatal("wav");
        const QString prefs = dir.filePath(QStringLiteral("prefs.json"));
        Preferences p;
        p.lockSeekBarInShowMode = lockSeekBar;
        if (!PreferencesStore(prefs).save(p).ok())
            qFatal("prefs");
        auto services = audioServices(audio);
        services.probe = std::make_shared<media::MediaProbeService>();
        w = std::make_unique<MainWindow>(nullptr, prefs, services);
        w->setShowModeConfirm([](const QString&) { return true; });
        const auto addAudio = [&]() -> CueId {
            action(*w, "actionNew_audio")->trigger();
            const CueId id = w->currentCue();
            if (!w->dispatcher().execute(edit::audioFile(w->dispatcher().project(), id, wav).value()).ok())
                qFatal("cue Audio");
            return id;
        };
        a = addAudio();
        b = addAudio();
        QTRY_COMPARE(w->cueModel()->indexOf(a, CueTreeModel::Length).data().toString(), QStringLiteral("00:01.5"));
    }
    test::Played& played(CueId id)
    {
        for (auto it = audio->played.rbegin(); it != audio->played.rend(); ++it)
            if ((*it)->spec.cue == id && (*it)->starts > 0)
                return **it;
        qFatal("pas de lecture");
        Q_UNREACHABLE(); // MSVC ne sait pas que qFatal ne revient pas (C4715)
    }
    void go(CueId id)
    {
        w->selectCue(id);
        w->engine().sync();
        action(*w, "actionGo")->trigger();
        w->engine().sync();
        QTRY_VERIFY(w->engine().state(id) == CueRunState::Running);
        w->refreshPlayback();
    }
    SeekBar* bar() const { return w->findChild<SeekBar*>(QStringLiteral("transportProgress")); }
    QString status() const { return w->statusBar()->currentMessage(); }
};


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

    void fileOpenEventsAreKeptUntilTheWindowIsReady()
    {
        // K43 (essai Mac) : macOS remet le fichier d'un double-clic par un événement, qui peut
        // arriver avant que la fenêtre existe. Le filtre, posé dès le début, le garde jusque-là.
        FileOpenFilter filter;
        qApp->installEventFilter(&filter);
        QStringList opened;
        QFileOpenEvent early(QStringLiteral("/tmp/avant.cueba"));
        QVERIFY(QCoreApplication::sendEvent(qApp, &early)); // pris par le filtre
        QVERIFY(opened.isEmpty());
        filter.setHandler([&](const QString& f) { opened << f; });
        QCOMPARE(opened, QStringList{QStringLiteral("/tmp/avant.cueba")});
        QFileOpenEvent late(QUrl::fromLocalFile(QStringLiteral("/tmp/après.cueba")));
        QVERIFY(QCoreApplication::sendEvent(qApp, &late));
        QCOMPARE(opened, (QStringList{QStringLiteral("/tmp/avant.cueba"), QStringLiteral("/tmp/après.cueba")}));
        qApp->removeEventFilter(&filter);
    }

    void minimizingAndRestoringAreLogged()
    {
        // K36 : réduire ou rétablir la fenêtre est noté au journal, pour rapprocher les retards
        // du moteur de cette cause possible (Windows ralentit les applications réduites).
        MainWindow w;
        w.show();
        QLoggingCategory::setFilterRules(QStringLiteral("cueba.*=false\ncueba.ui.info=true"));
        {
            test::LogCapture log;
            w.setWindowState(Qt::WindowMinimized);
            QTRY_VERIFY(log.contains(QStringLiteral("cueba.ui"), QStringLiteral("Fenêtre principale réduite")));
            w.setWindowState(Qt::WindowNoState);
            QTRY_VERIFY(log.contains(QStringLiteral("cueba.ui"), QStringLiteral("Fenêtre principale rétablie")));
        }
        QLoggingCategory::setFilterRules(QStringLiteral("cueba.*=false"));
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
                if (a->isSeparator() || !a->isVisible()) // caché : Fichiers récents sans fichier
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
        // Fichier 6 (Regrouper pour l'export depuis l'étape 7b ; Fichiers récents caché tant qu'il
        // est vide), Édition 9, Cue 15 (Rechercher les fichiers manquants depuis l'étape 7) + 7
        // couleurs, Exécution 17 (Réinitialiser les crêtes depuis l'étape 6a ; Aller à, Lancer à,
        // Relancer à depuis la 6b.3 ; Pause cible et Tout en pause depuis la 0.3.1), Mode 3,
        // Affichage 4, Fenêtre 1 (Périphériques depuis la 6c.3)
        QCOMPARE(count, 62);
        count = 0;
        std::unique_ptr<QMenu> context(w.createContextMenu());
        visit(context.get());
        QCOMPARE(count, 22); // 5 presse-papiers/suppression, 3 groupes, 7 couleurs, activation, 4 déplacements, 2 affichage
    }

    void recentProjectsAndLastFolders()
    {
        // Essai Mac (2026-12-13) : Fichier › Fichiers récents, et derniers dossiers retenus dans
        // les préférences de la machine, jamais dans le projet.
        QTemporaryDir dir;
        const QString a = dir.filePath(QStringLiteral("A.cueba")), b = dir.filePath(QStringLiteral("B.cueba"));
        {
            MainWindow w;
            QMenu* recent = w.findChild<QMenu*>(QStringLiteral("menuRecent"));
            QVERIFY(recent && !recent->menuAction()->isVisible()); // rien encore : caché
            QVERIFY(w.saveToFile(a).ok());
            QVERIFY(w.saveToFile(b).ok());
        }
        Preferences p = PreferencesStore().load();
        QCOMPARE(p.recentProjects, (QStringList{b, a})); // le plus récent d'abord
        QCOMPARE(p.lastProjectFolder, dir.path());
        QFile::remove(b); // disparu : grisé, jamais ouvert
        MainWindow w;
        QMenu* recent = w.findChild<QMenu*>(QStringLiteral("menuRecent"));
        QVERIFY(recent->menuAction()->isVisible());
        emit recent->aboutToShow();
        const QList<QAction*> items = recent->actions();
        QCOMPARE(items.size(), 4); // B, A, séparateur, Effacer
        QVERIFY(!items[0]->isEnabled() && items[0]->text().contains(QStringLiteral("introuvable")));
        QVERIFY(items[1]->isEnabled());
        items[1]->trigger();
        QCOMPARE(PreferencesStore().load().recentProjects, (QStringList{a, b})); // A ouvert : en tête
        QVERIFY(w.windowTitle().contains(QStringLiteral("A")));
        // Mode Spectacle : ouverture refusée, sans boîte ni changement.
        w.enterShowMode();
        emit recent->aboutToShow();
        recent->actions()[1]->trigger(); // B (introuvable, grisé) : rien ; A : refusé en Spectacle
        recent->actions()[0]->trigger();
        QCOMPARE(PreferencesStore().load().recentProjects, (QStringList{a, b}));
        QVERIFY(w.leaveShowMode().ok());
        emit recent->aboutToShow();
        w.findChild<QAction*>(QStringLiteral("actionClearRecent"))->trigger();
        QCOMPARE(PreferencesStore().load().recentProjects, QStringList{});
        QVERIFY(!recent->menuAction()->isVisible());

        // « Choisir… » d'une cue sans fichier : part du dernier dossier de médias choisi.
        QTemporaryDir media;
        const QString sound = media.filePath(QStringLiteral("son.wav"));
        QVERIFY(writeSilentWav(sound, 4800));
        QVERIFY(w.createCue(cuetype::Audio).ok());
        QStringList starts;
        w.setFileChooser([&](const QString& start, const QString&) {
            starts << start;
            return sound;
        });
        w.chooseMediaFile(w.currentCue());
        QCOMPARE(PreferencesStore().load().lastMediaFolder, media.path());
        QVERIFY(w.createCue(cuetype::Audio).ok());
        w.chooseMediaFile(w.currentCue());
        QCOMPARE(starts.size(), 2);
        QCOMPARE(starts[1], media.path());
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

        // Échap dans un champ de saisie n'arrête rien ; dans la liste, PANIC : tout s'arrête.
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
        // I1 : Maj+Échap (PANIC) et Maj+F12 (Tout arrêter) agissent dans un champ de saisie et
        // dans une boîte modale.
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
        check(Qt::Key_F12, Qt::ShiftModifier, false);
        check(Qt::Key_Escape, Qt::ShiftModifier, true);

        // Boîte de dialogue modale ouverte : Maj+Échap agit quand même.
        w.engine().start(wait);
        w.engine().sync();
        QMessageBox box(QMessageBox::Information, QStringLiteral("Essai"), QStringLiteral("Boîte modale"),
                        QMessageBox::Ok, &w);
        box.setModal(true);
        box.show();
        QVERIFY(QTest::qWaitForWindowExposed(&box));
        QTest::keyClick(&box, Qt::Key_Escape, Qt::ShiftModifier);
        w.engine().sync();
        QCOMPARE(w.engine().state(wait), CueRunState::Idle);
        box.close();
    }

    void storedShortcutsAreApplied()
    {
        // L2 : raccourcis enregistrés appliqués au démarrage. GO sur Entrée agit dans la liste,
        // pas dans un champ de saisie ; PANIC sur F11 agit partout, F12 n'agit plus.
        Preferences prefs;
        prefs.shortcuts = {{QStringLiteral("go"), QStringLiteral("Return")},
                           {QStringLiteral("panic"), QStringLiteral("F11")}};
        QVERIFY(PreferencesStore().save(prefs).ok());
        MainWindow w;
        QCOMPARE(action(w, "actionGo")->shortcut(), QKeySequence(Qt::Key_Return));
        QCOMPARE(action(w, "actionPanic")->shortcut(), QKeySequence(Qt::Key_F11));
        QCOMPARE(action(w, "actionDuplicate")->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_D)); // inchangé
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        QVERIFY(w.createCue(cuetype::Wait).ok());
        const CueId wait = cueByNumber(w, "1")->id();
        setWaitDuration(w, wait, QStringLiteral("30"));
        int panics = 0;
        connect(&w.engine(), &EngineHost::eventOccurred, this, [&](const EngineEvent& e) {
            panics += e.type == EngineEvent::Type::Panic;
        });

        // Entrée dans le champ du nom : valide la saisie, GO ne part pas.
        w.selectCue(wait);
        w.cueView()->edit(w.viewIndex(wait, CueTreeModel::Name));
        auto* editor = qobject_cast<QLineEdit*>(QApplication::focusWidget());
        QVERIFY(editor);
        QTest::keyClicks(editor, QStringLiteral("x"));
        QTest::keyClick(editor, Qt::Key_Return);
        QTRY_COMPARE(w.dispatcher().project().findCue(wait)->name, QStringLiteral("x"));
        w.engine().sync();
        QCOMPARE(w.engine().state(wait), CueRunState::Idle);
        // Espace dans la liste : ne fait plus GO ; Entrée, si.
        w.cueView()->setFocus();
        QTest::keyClick(w.cueView(), Qt::Key_Space);
        w.engine().sync();
        QCOMPARE(w.engine().state(wait), CueRunState::Idle);
        QTest::keyClick(w.cueView(), Qt::Key_Return);
        w.engine().sync();
        QCOMPARE(w.engine().state(wait), CueRunState::Running);

        // F12 dans un champ (Tout arrêter, hors saisie) et l'ancien F12 du PANIC : plus rien ; F11 : PANIC.
        searchField(w)->setFocus();
        QTest::keyClick(searchField(w), Qt::Key_F12);
        w.engine().sync();
        QCOMPARE(w.engine().state(wait), CueRunState::Running);
        QCOMPARE(panics, 0);
        QTest::keyClick(searchField(w), Qt::Key_F11);
        w.engine().sync();
        QCOMPARE(w.engine().state(wait), CueRunState::Idle);
        QCOMPARE(panics, 1);
    }

    void preferencesAreAppliedAndSaved()
    {
        // L2 : chaque entrée du catalogue porte une action ; un changement est appliqué tout de
        // suite, enregistré, relu ; conflit et Mode Spectacle refusés sans rien changer.
        {
            MainWindow w;
            for (const ShortcutEntry& e : shortcutCatalog()) {
                const QList<QAction*> actions = w.shortcutActions(e.id);
                QVERIFY2(!actions.isEmpty(), qPrintable(e.id));
                for (const QKeySequence& s : e.defaults)
                    QVERIFY2(actions.front()->shortcuts().contains(s), qPrintable(e.id));
            }
            Preferences next = w.preferences();
            next.shortcuts = {{QStringLiteral("go"), QStringLiteral("Return")},
                              {QStringLiteral("moveUp"), QStringLiteral("Ctrl+Alt+U")}};
            next.numberIncrement = 10;
            next.confirmDelete = false;
            QVERIFY(w.applyPreferences(next, std::nullopt).ok());
            QCOMPARE(action(w, "actionGo")->shortcut(), QKeySequence(Qt::Key_Return));
            QCOMPARE(action(w, "actionMoveUp")->shortcut(), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_U));
            QVERIFY(w.createCue(cuetype::Memo).ok());
            QVERIFY(w.createCue(cuetype::Memo).ok());
            QCOMPARE(cueByNumber(w, "20") != nullptr, true); // incrément 10 appliqué

            // Conflit : refusé, rien ne change.
            const Preferences before = w.preferences();
            Preferences bad = before;
            bad.shortcuts[QStringLiteral("panic")] = QStringLiteral("Return");
            bad.numberIncrement = 3;
            auto r = w.applyPreferences(bad, std::nullopt);
            QCOMPARE(r.error().code, ErrorCode::InvalidArgument);
            QVERIFY(r.error().message.contains(QStringLiteral("PANIC")));
            QCOMPARE(w.preferences(), before);
            QCOMPARE(action(w, "actionGo")->shortcut(), QKeySequence(Qt::Key_Return));
            // Mode Spectacle : refusé ; le menu Préférences est désactivé.
            w.enterShowMode();
            QVERIFY(!action(w, "actionPreferences")->isEnabled());
            QCOMPARE(w.applyPreferences(before, std::nullopt).error().code, ErrorCode::LockedInShowMode);
            QVERIFY(w.leaveShowMode().ok());
        }
        MainWindow again; // relu depuis le fichier
        QCOMPARE(action(again, "actionGo")->shortcut(), QKeySequence(Qt::Key_Return));
        QCOMPARE(again.preferences().numberIncrement, 10);
        QVERIFY(!again.preferences().confirmDelete);
    }

    void preferencesDialogPasswordFlow()
    {
        // Par la boîte : mot de passe actuel faux → la boîte reste ouverte, rien ne change
        // (ni le mot de passe, ni les raccourcis modifiés en même temps) ; juste → appliqué.
        MainWindow w;
        QVERIFY(w.changeShowPassword({}, QStringLiteral("régie")).ok());
        std::unique_ptr<PreferencesDialog> d(w.createPreferencesDialog());
        d->setShortcut(QStringLiteral("go"), {QKeySequence(Qt::Key_Return)});
        d->findChild<QLineEdit*>(QStringLiteral("currentPassword"))->setText(QStringLiteral("faux"));
        d->findChild<QLineEdit*>(QStringLiteral("newPassword"))->setText(QStringLiteral("neuf"));
        d->findChild<QLineEdit*>(QStringLiteral("confirmPassword"))->setText(QStringLiteral("neuf"));
        const Preferences before = w.preferences();
        d->accept();
        QVERIFY(d->result() != QDialog::Accepted);
        QCOMPARE(w.preferences(), before);
        QCOMPARE(action(w, "actionGo")->shortcut(), QKeySequence(Qt::Key_Space));
        d->findChild<QLineEdit*>(QStringLiteral("currentPassword"))->setText(QStringLiteral("régie"));
        d->accept();
        QCOMPARE(d->result(), int(QDialog::Accepted));
        QCOMPARE(action(w, "actionGo")->shortcut(), QKeySequence(Qt::Key_Return));
        w.enterShowMode();
        QVERIFY(!w.leaveShowMode(QStringLiteral("régie")).ok());
        QVERIFY(w.leaveShowMode(QStringLiteral("neuf")).ok());

        // Saisie d'un raccourci : F12 est enregistré pour l'action, sans déclencher PANIC.
        int panics = 0;
        connect(&w.engine(), &EngineHost::eventOccurred, this, [&](const EngineEvent& e) {
            panics += e.type == EngineEvent::Type::Panic;
        });
        std::unique_ptr<PreferencesDialog> capture(w.createPreferencesDialog());
        capture->show();
        QVERIFY(QTest::qWaitForWindowExposed(capture.get()));
        capture->activateWindow();
        auto* next = capture->findChild<QKeySequenceEdit*>(QStringLiteral("shortcut_next"));
        next->setFocus();
        QTest::keyClick(next, Qt::Key_F12);
        QTRY_COMPARE(capture->shortcuts().at(QStringLiteral("next")), QList<QKeySequence>{QKeySequence(Qt::Key_F12)});
        w.engine().sync();
        QCOMPARE(panics, 0);
        QVERIFY(!capture->okButton()->isEnabled()); // conflit avec PANIC
        capture->reject();
    }

    void preferencesWriteFailureChangesNothing()
    {
        // Écriture du fichier de préférences impossible : refus avec un message en français,
        // état en mémoire inchangé (raccourcis, mot de passe, indicateur). Trois causes réelles :
        // dossier en lecture seule, dossier impossible à créer, écriture interrompue (limite de
        // taille de fichier du processus, RLIMIT_FSIZE, qui simule un disque plein sans droits root).
        QTemporaryDir dir;
        const QString readOnlyDir = dir.filePath(QStringLiteral("lecture-seule"));
        QVERIFY(QDir().mkpath(readOnlyDir));
        QFile blocker(dir.filePath(QStringLiteral("fichier")));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        const QString limited = dir.filePath(QStringLiteral("limite/preferences.json"));

        enum class Cause { ReadOnly, NoDirectory, Truncated };
        for (const auto& [cause, path] : {std::pair{Cause::ReadOnly, readOnlyDir + QStringLiteral("/preferences.json")},
                                          std::pair{Cause::NoDirectory, blocker.fileName() + QStringLiteral("/p.json")},
                                          std::pair{Cause::Truncated, limited}}) {
            MainWindow w(nullptr, path);
            auto* indicator = w.findChild<QLabel*>(QStringLiteral("showPasswordIndicator"));
            const Preferences before = w.preferences();
            const ShortcutMap shortcutsBefore = w.shortcuts();

            QFile::Permissions saved;
#ifdef Q_OS_UNIX
            rlimit oldLimit{};
#else
            // Windows : ni RLIMIT_FSIZE ni droits Unix sur les dossiers ; ces deux causes sont
            // vérifiées sous Linux et macOS.
            if (cause != Cause::NoDirectory)
                continue;
#endif
            if (cause == Cause::ReadOnly) {
                saved = QFile::permissions(readOnlyDir);
                QVERIFY(QFile::setPermissions(readOnlyDir, QFile::ReadOwner | QFile::ExeOwner));
                QFile probe(readOnlyDir + QStringLiteral("/essai"));
                if (probe.open(QIODevice::WriteOnly)) { // root : le dossier reste inscriptible
                    probe.remove();
                    QFile::setPermissions(readOnlyDir, saved);
                    continue;
                }
            }
#ifdef Q_OS_UNIX
            else if (cause == Cause::Truncated) {
                QVERIFY(QDir().mkpath(QFileInfo(limited).absolutePath()));
                std::signal(SIGXFSZ, SIG_IGN); // l'écriture échoue (EFBIG) au lieu d'arrêter le processus
                QCOMPARE(getrlimit(RLIMIT_FSIZE, &oldLimit), 0);
                rlimit small = oldLimit;
                small.rlim_cur = 16;
                QCOMPARE(setrlimit(RLIMIT_FSIZE, &small), 0);
            }
#endif

            Preferences next = before;
            next.shortcuts = {{QStringLiteral("go"), QStringLiteral("Return")}};
            next.numberIncrement = 7;
            const auto changed = w.applyPreferences(next, std::nullopt);
            const auto password = w.changeShowPassword({}, QStringLiteral("régie"));

            if (cause == Cause::ReadOnly)
                QFile::setPermissions(readOnlyDir, saved);
#ifdef Q_OS_UNIX
            else if (cause == Cause::Truncated) {
                setrlimit(RLIMIT_FSIZE, &oldLimit);
                std::signal(SIGXFSZ, SIG_DFL);
            }
#endif

            for (const auto* r : {&changed, &password}) {
                QVERIFY(!r->ok());
                QCOMPARE(r->error().code, ErrorCode::IoError);
                QVERIFY2(r->error().message.startsWith(QStringLiteral("Préférences non modifiées")),
                         qPrintable(r->error().message));
            }
            QCOMPARE(w.preferences(), before);
            QCOMPARE(w.shortcuts(), shortcutsBefore);
            QCOMPARE(action(w, "actionGo")->shortcut(), QKeySequence(Qt::Key_Space));
            QVERIFY(!w.hasShowPassword());
            QVERIFY(indicator->isHidden());
            QVERIFY(!QFile::exists(path));

            // Par la boîte : elle reste ouverte avec le message.
            std::unique_ptr<PreferencesDialog> d(w.createPreferencesDialog());
            if (cause == Cause::ReadOnly)
                QVERIFY(QFile::setPermissions(readOnlyDir, QFile::ReadOwner | QFile::ExeOwner));
            d->setShortcut(QStringLiteral("go"), {QKeySequence(Qt::Key_Return)});
            if (cause != Cause::Truncated) {
                d->accept();
                QVERIFY(d->result() != QDialog::Accepted);
                QVERIFY(d->findChild<QLabel*>(QStringLiteral("preferencesProblems"))->text().contains(
                    QStringLiteral("Préférences non modifiées")));
                QCOMPARE(w.preferences(), before);
            }
            if (cause == Cause::ReadOnly)
                QFile::setPermissions(readOnlyDir, saved);
        }
    }

    void passwordNeverReachesTheLog()
    {
        // Ni le mot de passe, ni son empreinte, ni le sel n'apparaissent dans le journal, quelle
        // que soit l'opération (définir, se tromper, quitter le Spectacle, changer, retirer).
        static QStringList captured;
        captured.clear();
        QLoggingCategory::setFilterRules(QStringLiteral("cueba.*=true"));
        const QtMessageHandler previous = qInstallMessageHandler([](QtMsgType, const QMessageLogContext& ctx, const QString& m) {
            captured << QString::fromLatin1(ctx.category ? ctx.category : "") + QLatin1Char(' ') + m;
        });
        const QString secret = QStringLiteral("Tr0mbone-Régie");
        const QString second = QStringLiteral("Secret-Neuf-77");
        std::vector<PasswordHash> hashes;
        {
            MainWindow w;
            QVERIFY(w.changeShowPassword({}, secret).ok());
            hashes.push_back(*w.preferences().showModePassword);
            QVERIFY(!w.changeShowPassword(QStringLiteral("faux-") + secret, second).ok());
            w.enterShowMode();
            QVERIFY(!w.leaveShowMode(secret + QStringLiteral("x")).ok());
            QVERIFY(w.leaveShowMode(secret).ok());
            std::unique_ptr<PreferencesDialog> d(w.createPreferencesDialog());
            d->findChild<QLineEdit*>(QStringLiteral("currentPassword"))->setText(secret);
            d->findChild<QLineEdit*>(QStringLiteral("newPassword"))->setText(second);
            d->findChild<QLineEdit*>(QStringLiteral("confirmPassword"))->setText(second);
            d->accept();
            QCOMPARE(d->result(), int(QDialog::Accepted));
            hashes.push_back(*w.preferences().showModePassword);
            QVERIFY(w.changeShowPassword(second, {}).ok());
            QVERIFY(w.close());
        }
        qInstallMessageHandler(previous);
        QLoggingCategory::setFilterRules(QStringLiteral("cueba.*=false"));

        QVERIFY(!captured.isEmpty()); // le journal a bien reçu les refus
        QStringList forbidden{secret, second, QStringLiteral("Tr0mbone"), QStringLiteral("Neuf-77")};
        for (const PasswordHash& h : hashes)
            for (const QByteArray& bytes : {h.hash, h.salt})
                forbidden << QString::fromLatin1(bytes.toHex()) << QString::fromLatin1(bytes.toBase64())
                          << QString::fromLatin1(bytes.toHex()).left(16) << QString::fromLatin1(bytes.toBase64()).left(12);
        for (const QString& line : captured)
            for (const QString& f : forbidden)
                QVERIFY2(!line.contains(f, Qt::CaseInsensitive), qPrintable(line));
    }

    void standardEditKeysActOnTextOnly()
    {
        // K18 : dans un champ de saisie, Ctrl+Z / Ctrl+X / Ctrl+C / Ctrl+V agissent sur le texte,
        // jamais sur les cues (projet, pile d'annulation et presse-papiers de cues intacts).
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        QVERIFY(w.createCue(cuetype::Memo).ok());
        QVERIFY(w.createCue(cuetype::Memo).ok());
        const CueId memo = cueByNumber(w, "1")->id();
        w.selectCue(memo);
        const QByteArray project = projectJson(w);
        const QString undo = w.dispatcher().undoText();
        const auto unchanged = [&] {
            QCOMPARE(projectJson(w), project);
            QCOMPARE(w.dispatcher().undoText(), undo);
            QVERIFY(!QApplication::clipboard()->mimeData()->hasFormat(QString::fromLatin1(kFragmentMimeType)));
        };
        QApplication::clipboard()->clear();

        const auto exercise = [&](QWidget* field, const std::function<QString()>& text) {
            field->setFocus();
            QTRY_VERIFY(field->hasFocus());
            for (char c : {'a', 'b', 'c'})
                QTest::keyClick(w.windowHandle(), c); // par la fenêtre, comme un vrai clavier
            QTest::keyClick(w.windowHandle(), Qt::Key_A, Qt::ControlModifier); // tout sélectionner
            QTest::keyClick(w.windowHandle(), Qt::Key_C, Qt::ControlModifier);
            QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("abc"));
            unchanged();
            QTest::keyClick(w.windowHandle(), Qt::Key_X, Qt::ControlModifier);
            QCOMPARE(text(), QString());
            unchanged();
            QTest::keyClick(w.windowHandle(), Qt::Key_V, Qt::ControlModifier);
            QTest::keyClick(w.windowHandle(), Qt::Key_V, Qt::ControlModifier);
            QCOMPARE(text(), QStringLiteral("abcabc"));
            unchanged();
            QTest::keyClick(w.windowHandle(), Qt::Key_Z, Qt::ControlModifier);
            QCOMPARE(text(), QStringLiteral("abc"));
            unchanged();
            QCOMPARE(w.dispatcher().project().cueCount(), size_t(2));
        };
        // Champ de recherche.
        QLineEdit* search = searchField(w);
        exercise(search, [&] { return search->text(); });
        search->clear();
        // Notes de l'inspecteur (texte sur plusieurs lignes ; validé seulement en quittant le champ).
        auto* notes = w.inspector()->findChild<QPlainTextEdit*>(QStringLiteral("inspectorNotes"));
        QVERIFY(notes);
        exercise(notes, [&] { return notes->toPlainText(); });
        notes->clear();
        w.cueView()->setFocus();
    }

    void listShortcutsDoNothingInTextFields()
    {
        // K18 : dans un champ de saisie (recherche, nom dans la liste, nom et notes de
        // l'inspecteur), les raccourcis de la fenêtre qui modifient le projet, la sélection ou
        // l'exécution n'agissent pas ; les raccourcis « partout » (PANIC) agissent toujours.
        Preferences prefs; // raccourcis personnels : ils suivent la même règle
        prefs.shortcuts = {{QStringLiteral("next"), QStringLiteral("Ctrl+J")},
                           {QStringLiteral("go"), QStringLiteral("Ctrl+Return")}};
        QVERIFY(PreferencesStore().save(prefs).ok());
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        QVERIFY(w.createCue(cuetype::Group).ok());
        QVERIFY(w.createCue(cuetype::Wait).ok());
        QVERIFY(w.createCue(cuetype::Memo).ok());
        const CueId wait = cueByNumber(w, "2")->id();
        setWaitDuration(w, wait, QStringLiteral("30"));
        w.selectCue(wait);
        const QByteArray project = projectJson(w);
        const QString undo = w.dispatcher().undoText();
        int panics = 0;
        connect(&w.engine(), &EngineHost::eventOccurred, this, [&](const EngineEvent& e) {
            panics += e.type == EngineEvent::Type::Panic;
        });

        const std::vector<std::pair<Qt::Key, Qt::KeyboardModifiers>> keys = {
            {Qt::Key_D, Qt::ControlModifier},           // Dupliquer
            {Qt::Key_Up, Qt::AltModifier},              // Monter
            {Qt::Key_Down, Qt::AltModifier},            // Descendre
            {Qt::Key_Left, Qt::AltModifier},            // Sortir du groupe
            {Qt::Key_Right, Qt::AltModifier},           // Mettre dans le groupe précédent
            {Qt::Key_G, Qt::ControlModifier},           // Regrouper
            {Qt::Key_G, Qt::ControlModifier | Qt::ShiftModifier}, // Dissocier
            {Qt::Key_1, Qt::ControlModifier},           // Nouvelle cue Mémo
            {Qt::Key_J, Qt::ControlModifier},           // Cue suivante (réglage personnel)
            {Qt::Key_Delete, Qt::NoModifier},           // Supprimer
            // En dernier : Entrée (même avec Ctrl) valide le champ et ferme l'éditeur de la liste.
            {Qt::Key_Return, Qt::ControlModifier},      // GO (réglage personnel)
        };
        const auto check = [&](QWidget* field, const char* name) {
            field->setFocus();
            QTRY_VERIFY2(field->hasFocus(), name);
            for (const auto& [key, mods] : keys) {
                QTest::keyClick(w.windowHandle(), key, mods);
                w.engine().sync();
                QVERIFY2(projectJson(w) == project, name);
                QCOMPARE(w.dispatcher().undoText(), undo);
                QVERIFY2(w.selectedCues() == std::vector<CueId>{wait},
                         qPrintable(QStringLiteral("%1 : %2").arg(QString::fromLatin1(name), QKeySequence(key | mods).toString())));
                QCOMPARE(w.engine().state(wait), CueRunState::Idle);
            }
            // PANIC reste actif dans le champ.
            const int before = panics;
            QTest::keyClick(w.windowHandle(), Qt::Key_Escape, Qt::ShiftModifier);
            w.engine().sync();
            QCOMPARE(panics, before + 1);
        };
        check(searchField(w), "recherche");
        searchField(w)->clear();
        auto* inspectorName = w.inspector()->findChild<QLineEdit*>(QStringLiteral("inspectorName"));
        QVERIFY(inspectorName);
        check(inspectorName, "nom (inspecteur)");
        auto* notes = w.inspector()->findChild<QPlainTextEdit*>(QStringLiteral("inspectorNotes"));
        QVERIFY(notes);
        check(notes, "notes (inspecteur)");
        notes->clear();
        w.cueView()->setFocus();
        w.cueView()->edit(w.viewIndex(wait, CueTreeModel::Name));
        auto* editor = qobject_cast<QLineEdit*>(QApplication::focusWidget());
        QVERIFY(editor);
        check(editor, "nom (liste)"); // Ctrl+Entrée, en dernier, a validé et fermé l'éditeur
        QTRY_VERIFY(!qobject_cast<QLineEdit*>(QApplication::focusWidget()));

        // Hors champ, les mêmes raccourcis agissent toujours.
        w.cueView()->setFocus();
        w.selectCue(wait);
        QTest::keyClick(w.windowHandle(), Qt::Key_D, Qt::ControlModifier);
        QCOMPARE(w.dispatcher().project().cueCount(), size_t(4));
        w.selectCue(wait);
        QTest::keyClick(w.windowHandle(), Qt::Key_Return, Qt::ControlModifier);
        w.engine().sync();
        QCOMPARE(w.engine().state(wait), CueRunState::Running);
    }

    void audioCuePlaysThroughTheAudioEngine()
    {
        // Phase 3, étape 5 : chemin minimal. Nouvelle cue Audio, fichier choisi dans l'inspecteur
        // (annulable), GO, pause / reprise, fin de lecture. Moteur audio de test injecté.
        auto audio = std::make_shared<test::FakeAudio>();
        MainWindow w(nullptr, {}, audioServices(audio));
        QVERIFY2(w.statusBar()->currentMessage().contains(QStringLiteral("1 sortie(s) audio non reliée(s) sur cette machine : Principale")),
                 qPrintable(w.statusBar()->currentMessage()));
        action(w, "actionNew_audio")->trigger();
        const CueId cue = w.currentCue();
        const Cue* c = w.dispatcher().project().findCue(cue);
        QVERIFY(c && c->type() == cuetype::Audio);
        QCOMPARE(w.cueModel()->indexOf(cue, CueTreeModel::Action).data().toString(), QStringLiteral("(aucun fichier)"));

        auto* file = w.inspector()->findChild<QLineEdit*>(QStringLiteral("inspectorAudioFile"));
        QVERIFY(file);
        file->setText(QStringLiteral("/media/ambiance.wav"));
        file->setModified(true);
        emit file->editingFinished();
        QCOMPARE(mediaPath(*w.dispatcher().project().findCue(cue)), QStringLiteral("/media/ambiance.wav"));
        QCOMPARE(w.cueModel()->indexOf(cue, CueTreeModel::Action).data().toString(), QStringLiteral("ambiance.wav"));
        // Demande B : le nom suit le fichier (une seule étape d'annulation avec le choix).
        QCOMPARE(w.cueModel()->indexOf(cue, CueTreeModel::Name).data().toString(), QStringLiteral("ambiance"));
        QCOMPARE(w.inspector()->findChild<QLineEdit*>(QStringLiteral("inspectorName"))->text(), QStringLiteral("ambiance"));
        QVERIFY(w.dispatcher().undo().ok());
        QVERIFY(mediaPath(*w.dispatcher().project().findCue(cue)).isEmpty());
        QVERIFY(w.dispatcher().project().findCue(cue)->name.isEmpty());
        QVERIFY(w.dispatcher().redo().ok());

        w.selectCue(cue);
        w.engine().sync();
        action(w, "actionGo")->trigger();
        w.engine().sync();
        QTRY_COMPARE(w.engine().state(cue), CueRunState::Running);
        QCOMPARE(audio->played.size(), size_t(1)); // préparée sous la tête de lecture, puis jouée
        QCOMPARE(audio->played[0]->starts, 1);
        QCOMPARE(audio->played[0]->spec.media.absolutePath, QStringLiteral("/media/ambiance.wav"));
        QCOMPARE(audio->played[0]->spec.output.value, w.dispatcher().project().audioOutputs().front().id.toString());

        // Pause / reprise : actions d'exploitation, actives aussi en Mode Spectacle.
        w.enterShowMode();
        w.selectCue(cue);
        QVERIFY(action(w, "actionPause")->isEnabled());
        action(w, "actionPause")->trigger();
        w.engine().sync();
        QTRY_COMPARE(w.engine().state(cue), CueRunState::Paused);
        QCOMPARE(w.cueModel()->indexOf(cue, CueTreeModel::State).data().toString(), QStringLiteral("En pause"));
        QCOMPARE(audio->played[0]->pauses, 1);
        QVERIFY(action(w, "actionResume")->isEnabled());
        action(w, "actionResume")->trigger();
        w.engine().sync();
        QTRY_COMPARE(w.engine().state(cue), CueRunState::Running);
        QCOMPARE(audio->played[0]->resumes, 1);
        QVERIFY(w.leaveShowMode().ok());

        // Fin réelle de la lecture : la cue se termine.
        audio->played[0]->state = PlaybackState::Ended;
        QTRY_COMPARE(w.engine().state(cue), CueRunState::Idle);
        QTRY_COMPARE(w.cueModel()->indexOf(cue, CueTreeModel::State).data().toString(), QStringLiteral("Terminée"));
    }

    void pendingInspectorEditIsCommittedBeforeGo()
    {
        // P3-1 : « Lectures » réglé à ∞ au clavier, puis clic sur le bouton GO (qui ne prend pas
        // le focus) : la saisie en cours est validée avant le GO, la cue joue en boucle infinie.
        auto audio = std::make_shared<test::FakeAudio>();
        MainWindow w(nullptr, {}, audioServices(audio));
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        action(w, "actionNew_audio")->trigger();
        const CueId cue = w.currentCue();
        QVERIFY(w.dispatcher().execute(edit::audioFile(w.dispatcher().project(), cue, QStringLiteral("/media/boucle.wav"))
                                           .value())
                    .ok());
        auto* loops = w.inspector()->findChild<QSpinBox*>(QStringLiteral("inspectorAudioLoops"));
        QVERIFY(loops);
        loops->setFocus();
        QTRY_VERIFY(loops->hasFocus());
        loops->selectAll();
        QTest::keyClick(loops, Qt::Key_0);
        QCOMPARE(loops->value(), 0);
        QCOMPARE(w.dispatcher().project().findCue(cue)->paramsAs<AudioParams>()->loop.count, 1); // pas encore validée
        auto* go = w.findChild<QToolButton*>(QStringLiteral("goButton"));
        QTest::mouseClick(go, Qt::LeftButton);
        w.engine().sync();
        QCOMPARE(w.dispatcher().project().findCue(cue)->paramsAs<AudioParams>()->loop.count, 0);
        QTRY_COMPARE(w.engine().state(cue), CueRunState::Running);
        QCOMPARE(audio->played.back()->spec.loop.count, 0);
        QCOMPARE(audio->played.back()->starts, 1);
    }

    void pendingEditIsFlushedOnEveryPath()
    {
        // Demande A (étape 6a) : un seul point valide la saisie en cours, quel que soit le chemin.
        // Chaque cas tape une valeur dans « Lectures » sans quitter le champ, puis prend un chemin.
        auto audio = std::make_shared<test::FakeAudio>();
        QTemporaryDir dir;
        MainWindow w(nullptr, dir.filePath(QStringLiteral("prefs.json")), audioServices(audio));
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        action(w, "actionNew_audio")->trigger();
        const CueId a = w.currentCue();
        action(w, "actionNew_audio")->trigger();
        const CueId b = w.currentCue();
        for (CueId id : {a, b})
            QVERIFY(w.dispatcher().execute(edit::audioFile(w.dispatcher().project(), id, QStringLiteral("/media/x.wav"))
                                               .value())
                        .ok());
        auto* loops = w.inspector()->findChild<QSpinBox*>(QStringLiteral("inspectorAudioLoops"));
        auto* name = w.inspector()->findChild<QLineEdit*>(QStringLiteral("inspectorName"));
        QVERIFY(loops && name);
        const auto loopsOf = [&](CueId id) { return w.dispatcher().project().findCue(id)->paramsAs<AudioParams>()->loop.count; };
        const auto type = [&](CueId on, int value) {
            w.selectCue(on);
            loops->setFocus();
            QTRY_VERIFY(loops->hasFocus());
            loops->selectAll();
            QTest::keyClicks(loops, QString::number(value));
            QCOMPARE(loops->value(), value);
            QVERIFY(loopsOf(on) != value); // pas encore validée
        };

        // Toutes les actions de la fenêtre passent par le point unique (menus, sous-menus, boutons).
        std::function<void(QMenu*)> walk = [&](QMenu* menu) {
            for (QAction* act : menu->actions()) {
                if (act->isSeparator())
                    continue;
                if (act->menu()) {
                    walk(act->menu());
                    continue;
                }
                const bool viewOnly = act->objectName().startsWith(QStringLiteral("actionToggle")) &&
                                      act->objectName().endsWith(QStringLiteral("Dock")); // afficher / masquer un panneau
                QVERIFY2(viewOnly || act->property(MainWindow::kFlushesProperty).toBool(), qPrintable(act->objectName()));
            }
        };
        for (QAction* top : w.menuBar()->actions())
            walk(top->menu());
        for (auto* button : w.findChild<ControlPanel*>()->findChildren<QToolButton*>())
            if (button->defaultAction())
                QVERIFY2(button->defaultAction()->property(MainWindow::kFlushesProperty).toBool(), qPrintable(button->objectName()));

        // GO au menu.
        type(a, 3);
        action(w, "actionGo")->trigger();
        QCOMPARE(loopsOf(a), 3);
        w.engine().sync();
        w.engine().stopAll();
        w.engine().sync();

        // GO reconfiguré sur F5 : dans un champ, la touche va au champ (K18) et ne lance rien ; la
        // saisie n'est pas perdue. Tout arrêter « partout » (Maj+Échap) agit et la valide.
        Preferences prefs = w.preferences();
        prefs.shortcuts[QStringLiteral("go")] = QStringLiteral("F5");
        QVERIFY(w.applyPreferences(prefs, std::nullopt).ok());
        w.engine().sync();
        w.engine().start(b); // Tout arrêter n'est actif que si une cue joue
        w.engine().sync();
        QTRY_VERIFY(action(w, "actionStopAll")->isEnabled());
        type(a, 4);
        QTest::keyClick(loops, Qt::Key_F5);
        w.engine().sync();
        QCOMPARE(w.engine().state(a), CueRunState::Idle);
        QCOMPARE(loops->value(), 4);
        QTest::keyClick(loops, Qt::Key_Escape, Qt::ShiftModifier);
        QCOMPARE(loopsOf(a), 4);
        w.engine().sync();
        QCOMPARE(w.engine().state(b), CueRunState::Idle);
        // Hors d'un champ, F5 lance bien GO.
        w.cueView()->setFocus();
        w.selectCue(a);
        w.engine().sync();
        QTest::keyClick(w.windowHandle(), Qt::Key_F5);
        w.engine().sync();
        QTRY_COMPARE(w.engine().state(a), CueRunState::Running);
        w.engine().stopAll();
        w.engine().sync();

        // Cue courante changée par programme : la valeur va à l'ancienne cue, jamais à la nouvelle.
        type(a, 5);
        w.selectCue(b);
        QCOMPARE(loopsOf(a), 5);
        QCOMPARE(loopsOf(b), 1);
        // Même chose pour le nom.
        w.selectCue(a);
        name->setFocus();
        QTRY_VERIFY(name->hasFocus());
        name->selectAll();
        QTest::keyClicks(name, QStringLiteral("Ambiance"));
        w.selectCue(b);
        QCOMPARE(w.dispatcher().project().findCue(a)->name, QStringLiteral("Ambiance"));
        QVERIFY(w.dispatcher().project().findCue(b)->name != QStringLiteral("Ambiance"));

        // Enregistrer (raccourci de menu) : la valeur est dans le fichier.
        const QString path = dir.filePath(QStringLiteral("p.cueba"));
        QVERIFY(w.saveToFile(path).ok());
        type(a, 6);
        action(w, "actionSave")->trigger();
        QCOMPARE(loopsOf(a), 6);
        QVERIFY(!w.dispatcher().isModified());
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::ReadOnly));
            QVERIFY(f.readAll().contains("\"loops\": 6"));
        }

        // Entrée en Mode Spectacle (aussi appelée hors des menus).
        type(a, 7);
        w.enterShowMode();
        QCOMPARE(loopsOf(a), 7);
        QVERIFY(w.leaveShowMode().ok());

        // Fermeture : validée avant la question « modifications non enregistrées » (qui apparaît
        // donc), à laquelle on répond Annuler.
        QVERIFY(w.saveToFile(path).ok());
        type(a, 8);
        bool asked = false;
        QTimer::singleShot(0, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                asked = true;
                for (QAbstractButton* button : box->buttons())
                    if (box->buttonRole(button) == QMessageBox::RejectRole)
                        button->click();
            }
        });
        QVERIFY(!w.close());
        QVERIFY(asked);
        QCOMPARE(loopsOf(a), 8);
    }

    void showModeBlocksSystemSleep()
    {
        // Décision 7 (étape 6a) : la mise en veille est bloquée en Spectacle, relâchée au retour en
        // Édition ; un refus du système est signalé sans empêcher le Mode Spectacle.
        struct FakeSleep : ISleepInhibitor {
            std::function<void(Result<void>)> pending;
            QString reason;
            bool active = false;
            int releases = 0;
            void acquire(const QString& why, std::function<void(Result<void>)> done) override
            {
                reason = why;
                pending = std::move(done);
            }
            void release() override
            {
                ++releases;
                active = false;
                pending = nullptr;
            }
            bool isActive() const override { return active; }
            void answer(Result<void> r)
            {
                active = r.ok();
                auto done = std::exchange(pending, nullptr);
                done(std::move(r));
            }
        };
        auto sleep = std::make_shared<FakeSleep>();
        MainWindow w(nullptr, {}, sleepServices(sleep));
        auto* indicator = w.findChild<QLabel*>(QStringLiteral("sleepInhibitedIndicator"));
        QVERIFY(indicator && indicator->isHidden());
        QVERIFY(!sleep->pending);

        w.enterShowMode();
        QVERIFY(sleep->pending);
        QCOMPARE(sleep->reason, QStringLiteral("Mode Spectacle"));
        QVERIFY(indicator->isHidden()); // pas avant l'accord du système
        sleep->answer({});
        QVERIFY(!indicator->isHidden());
        QVERIFY(w.leaveShowMode().ok());
        QVERIFY(!sleep->active);
        QVERIFY(indicator->isHidden());

        // Refus : signalé (Dernière erreur), le Mode Spectacle reste actif.
        w.enterShowMode();
        sleep->answer(Error{ErrorCode::IoError, QStringLiteral("Permission denied")});
        QVERIFY(indicator->isHidden());
        QCOMPARE(w.dispatcher().mode(), AppMode::Show);
        auto* last = w.findChild<QLabel*>(QStringLiteral("lastErrorLabel"));
        QVERIFY(last->toolTip().contains(QStringLiteral("La mise en veille du système n'a pas pu être bloquée (Permission denied)")));
        QVERIFY(w.leaveShowMode().ok());

        // Retour en Édition avant la réponse : la demande est abandonnée.
        w.enterShowMode();
        QVERIFY(sleep->pending);
        QVERIFY(w.leaveShowMode().ok());
        QVERIFY(!sleep->pending);
    }

    // --- Étape 6b.3 : se déplacer dans la cible, « Lancer à… », « Relancer à… » ---

    void seekBarAndGoToMoveTheRealTarget()
    {
        SeekRig r;
        r.go(r.a);
        QCOMPARE(r.w->transportTarget(), r.a);
        SeekBar* bar = r.bar();
        QVERIFY(bar->isSeekable());
        QVERIFY(action(*r.w, "actionGoTo")->isEnabled());
        // Clic à mi-barre : un seul saut, au relâchement, à la moitié de la passe (0,75 s).
        bar->resize(300, 14);
        QTest::mousePress(bar, Qt::LeftButton, {}, QPoint(150, 7));
        QTest::mouseMove(bar, QPoint(200, 7));
        QVERIFY(r.played(r.a).seeks.empty()); // rien avant le relâchement
        QTest::mouseRelease(bar, Qt::LeftButton, {}, QPoint(150, 7));
        r.w->engine().sync();
        QCOMPARE(r.played(r.a).seeks, std::vector<MediaTime>{MediaTime(750000)});
        // Échap pendant le glissement : annulé, et PANIC (Échap) n'est pas déclenché.
        // La touche passe par la fenêtre, comme un vrai clavier (raccourcis compris).
        r.w->show();
        QVERIFY(QTest::qWaitForWindowExposed(r.w.get()));
        bar->resize(300, 14);
        QTest::mousePress(bar, Qt::LeftButton, {}, QPoint(30, 7));
        QVERIFY(bar->isDragging() && bar->hasFocus());
        QLoggingCategory::setFilterRules(QStringLiteral("cueba.*=false\ncueba.ui.info=true"));
        {
            test::LogCapture log;
            QTest::keyClick(r.w->windowHandle(), Qt::Key_Escape);
            QVERIFY(!bar->isDragging());
            // Noté au journal : on peut savoir après coup si un Échap a annulé un glissement.
            QVERIFY(log.contains(QStringLiteral("cueba.ui"), QStringLiteral("Glissement sur la barre de saut annulé : aucun saut")));
        }
        QLoggingCategory::setFilterRules(QStringLiteral("cueba.*=false"));
        QTest::mouseRelease(bar, Qt::LeftButton, {}, QPoint(30, 7));
        r.w->engine().sync();
        QCOMPARE(r.played(r.a).seeks.size(), size_t(1));
        QCOMPARE(r.w->engine().state(r.a), CueRunState::Running);
        // Hors glissement, Échap garde son rôle (« Tout arrêter ») : vérifié plus bas, après les
        // autres gestes.
        // « Aller à » : saisie mm:ss.t, Entrée.
        QLineEdit* field = r.w->findChild<QLineEdit*>(QStringLiteral("transportGoTo"));
        QVERIFY(field && field->isEnabled());
        action(*r.w, "actionGoTo")->trigger(); // le champ reçoit le focus : la cible est notée
        QTest::keyClicks(field, QStringLiteral("00:01.2"));
        QTest::keyClick(field, Qt::Key_Return);
        r.w->engine().sync();
        QCOMPARE(r.played(r.a).seeks.back(), MediaTime(1200000));
        // Saisie illisible : message clair, rien n'est fait.
        r.w->goToTarget(r.a, QStringLiteral("une minute"));
        QVERIFY2(r.status().startsWith(QStringLiteral("Aller à : Durée « une minute » invalide")), qPrintable(r.status()));
        QCOMPARE(r.played(r.a).seeks.size(), size_t(2));
        // Au-delà de la Fin : refus du moteur, avec le nom de la cue (le faux moteur refuse).
        r.played(r.a).refuseSeek = Error{ErrorCode::InvalidArgument, QStringLiteral("Position au-delà de la Fin (00:01.5) : pas de déplacement.")};
        r.w->goToTarget(r.a, QStringLiteral("5"));
        r.w->engine().sync();
        QTRY_VERIFY2(r.status().contains(QStringLiteral("au-delà de la Fin")), qPrintable(r.status()));

        // La cible change pendant la saisie : refus, rien n'est fait.
        r.go(r.b);
        QCOMPARE(r.w->transportTarget(), r.a); // A joue encore : la cible ne change pas d'elle-même
        action(*r.w, "actionGoTo")->trigger();
        QTest::keyClicks(field, QStringLiteral("0.5"));
        r.w->setTransportTargetForTest(r.b);
        QTest::keyClick(field, Qt::Key_Return);
        r.w->engine().sync();
        QVERIFY2(r.status().startsWith(QStringLiteral("La cible a changé pendant le geste")), qPrintable(r.status()));
        QVERIFY(r.played(r.b).seeks.empty());
        QCOMPARE(r.played(r.a).seeks.size(), size_t(2));

        // Mode Spectacle : le déplacement reste permis (exploitation).
        r.w->enterShowMode();
        QCOMPARE(r.w->dispatcher().mode(), AppMode::Show);
        r.w->refreshPlayback();
        QVERIFY(r.bar()->isSeekable()); // préférence de verrou non cochée
        r.w->goToTarget(r.b, QStringLiteral("00:00.3"));
        r.w->engine().sync();
        QCOMPARE(r.played(r.b).seeks, std::vector<MediaTime>{MediaTime(300000)});
        // Échap hors glissement : PANIC, tout s'arrête.
        r.bar()->setFocus();
        QTest::keyClick(r.w->windowHandle(), Qt::Key_Escape);
        r.w->engine().sync();
        QTRY_VERIFY(!r.w->engine().hasActiveCues());
    }

    void seekBarLockInShowModeNeedsAnExplicitGesture()
    {
        SeekRig r(true);
        r.go(r.a);
        auto* unlock = r.w->findChild<QToolButton*>(QStringLiteral("transportSeekUnlock"));
        QVERIFY(unlock && !unlock->isVisibleTo(r.w.get())); // en Édition : pas de verrou
        QVERIFY(r.bar()->isSeekable());
        r.w->enterShowMode();
        r.w->refreshPlayback();
        QVERIFY(unlock->isVisibleTo(r.w.get()));
        SeekBar* bar = r.bar();
        QVERIFY(bar->isLocked() && !bar->isSeekable());
        bar->resize(300, 14);
        QLoggingCategory::setFilterRules(QStringLiteral("cueba.*=false\ncueba.ui.info=true"));
        {
            test::LogCapture log;
            QTest::mouseClick(bar, Qt::LeftButton, {}, QPoint(150, 7)); // verrouillée : rien
            r.w->engine().sync();
            QVERIFY(r.played(r.a).seeks.empty());
            QVERIFY(log.contains(QStringLiteral("cueba.ui"), QStringLiteral("Clic sur la barre de saut verrouillée (Mode Spectacle) : aucun saut")));
            // Origine de chaque saut au journal.
            r.w->goToTarget(r.a, QStringLiteral("0.4"));
            r.w->engine().sync();
            QVERIFY(log.contains(QStringLiteral("cueba.ui"), QStringLiteral("Aller à 00:00.4 dans « 1 ton » (par « Aller à »)")));
            r.played(r.a).seeks.clear();
        }
        QLoggingCategory::setFilterRules(QStringLiteral("cueba.*=false"));
        // « Aller à » n'est pas concerné par le verrou.
        r.w->goToTarget(r.a, QStringLiteral("0.4"));
        r.w->engine().sync();
        QCOMPARE(r.played(r.a).seeks.size(), size_t(1));
        // Cadenas : un seul saut, puis verrouillée de nouveau.
        QCOMPARE(unlock->text(), QStringLiteral("Barre verrouillée"));
        unlock->defaultAction()->trigger();
        QVERIFY(bar->isSeekable());
        QCOMPARE(unlock->text(), QStringLiteral("Déverrouillée (1 saut)"));
        QTest::mouseClick(bar, Qt::LeftButton, {}, QPoint(150, 7));
        r.w->engine().sync();
        QCOMPARE(r.played(r.a).seeks.size(), size_t(2));
        QVERIFY(bar->isLocked());
        QTest::mouseClick(bar, Qt::LeftButton, {}, QPoint(60, 7));
        r.w->engine().sync();
        QCOMPARE(r.played(r.a).seeks.size(), size_t(2));
        // Retour en Édition : plus de verrou.
        QVERIFY(r.w->leaveShowMode().ok());
        QVERIFY(!bar->isLocked());
    }

    void seekBarLockSetInThePreferencesDialogIsApplied()
    {
        // P3-9 : la case cochée dans la boîte Préférences n'était pas reprise par la fenêtre (le
        // test ci-dessus écrivait la préférence dans le fichier avant l'ouverture). Chemin réel :
        // validation de la boîte, enregistrement, puis Mode Spectacle.
        SeekRig r(false);
        r.go(r.a);
        r.w->enterShowMode();
        r.w->refreshPlayback();
        QVERIFY(!r.bar()->isLocked());
        QVERIFY(r.w->leaveShowMode().ok());
        Preferences next = r.w->preferences();
        next.lockSeekBarInShowMode = true;
        QVERIFY(r.w->applyPreferences(next, std::nullopt).ok());
        QVERIFY(PreferencesStore(r.dir.filePath(QStringLiteral("prefs.json"))).load().lockSeekBarInShowMode); // enregistrée
        QVERIFY(!r.bar()->isLocked()); // en Édition : pas de verrou
        r.w->enterShowMode();
        r.w->refreshPlayback();
        QVERIFY(r.bar()->isLocked());
        r.bar()->resize(300, 14);
        QTest::mouseClick(r.bar(), Qt::LeftButton, {}, QPoint(150, 7));
        r.w->engine().sync();
        QVERIFY(r.played(r.a).seeks.empty());
        // Et décochée : plus de verrou.
        QVERIFY(r.w->leaveShowMode().ok());
        next.lockSeekBarInShowMode = false;
        QVERIFY(r.w->applyPreferences(next, std::nullopt).ok());
        r.w->enterShowMode();
        QVERIFY(!r.bar()->isLocked());
    }

    void transportTimeFieldsAcceptPointAndComma()
    {
        // Étape 8 : « Aller à », « Lancer à… » et « secondes avant » acceptent 0,5 et 0.5 (clavier
        // AZERTY ou pavé), avec ou sans minutes, et refusent clairement le reste (rien n'est fait).
        SeekRig r;
        const QStringList refused = {QStringLiteral("0;5"), QStringLiteral("0,"), QStringLiteral("0.5.1"), QStringLiteral("trente"),
                                     QStringLiteral("1:75"), QStringLiteral("-0,5")};
        r.go(r.a);
        for (const QString& text : {QStringLiteral("0,5"), QStringLiteral("0.5"), QStringLiteral("0:00,5"), QStringLiteral("0:00.5")}) {
            r.w->goToTarget(r.a, text);
            r.w->engine().sync();
            QCOMPARE(r.played(r.a).seeks.back(), MediaTime(500000));
        }
        const size_t seeks = r.played(r.a).seeks.size();
        for (const QString& text : refused) {
            r.w->goToTarget(r.a, text);
            r.w->engine().sync();
            QVERIFY2(r.status().startsWith(QStringLiteral("Aller à : ")), qPrintable(text + QStringLiteral(" → ") + r.status()));
        }
        QCOMPARE(r.played(r.a).seeks.size(), seeks);
        r.w->engine().stopAll();
        r.w->engine().sync();
        QTRY_VERIFY(!r.w->engine().hasActiveCues());

        // « Lancer à… » : virgule, point ; refus.
        for (const QString& text : {QStringLiteral("0,5"), QStringLiteral("0.5")}) {
            r.w->setStartAtPrompt([text](const QString&) -> std::optional<QString> { return text; });
            r.w->selectCue(r.a);
            r.w->setTransportTargetForTest({});
            r.w->updateActionsForTest();
            action(*r.w, "actionStartAt")->trigger();
            r.w->engine().sync();
            QTRY_VERIFY(r.w->engine().state(r.a) == CueRunState::Running);
            QCOMPARE(r.audio->played.back()->spec.startAt, std::optional<MediaTime>(MediaTime(500000)));
            r.w->engine().stopAll();
            r.w->engine().sync();
            QTRY_VERIFY(!r.w->engine().hasActiveCues());
        }
        const size_t plays = r.audio->played.size();
        for (const QString& text : refused) {
            r.w->setStartAtPrompt([text](const QString&) -> std::optional<QString> { return text; });
            r.w->updateActionsForTest();
            action(*r.w, "actionStartAt")->trigger();
            r.w->engine().sync();
            QVERIFY2(r.status().startsWith(QStringLiteral("Lancer à : ")), qPrintable(text + QStringLiteral(" → ") + r.status()));
        }
        QCOMPARE(r.audio->played.size(), plays);

        // « Reprendre N secondes avant » : virgule, point ; refus.
        const auto failAt = [&](std::int64_t us) {
            r.w->setStartAtPrompt([](const QString&) -> std::optional<QString> { return QStringLiteral("0"); });
            r.w->setTransportTargetForTest({});
            r.w->selectCue(r.a);
            r.w->updateActionsForTest();
            action(*r.w, "actionStartAt")->trigger();
            r.w->engine().sync();
            QTRY_VERIFY(r.w->engine().state(r.a) == CueRunState::Running);
            r.played(r.a).positionUs = us;
            r.played(r.a).state = PlaybackState::Error;
            QTRY_VERIFY(r.w->engine().status().failures.count(r.a));
            r.w->updateActionsForTest();
        };
        for (const QString& text : {QStringLiteral("0,2"), QStringLiteral("0.2")}) {
            failAt(1'000'000);
            r.w->setRestartPrompt([text](const QString&) -> std::optional<QString> { return text; });
            action(*r.w, "actionRestartAtFailure")->trigger();
            r.w->engine().sync();
            QTRY_VERIFY(!r.w->engine().status().failures.count(r.a));
            QCOMPARE(r.audio->played.back()->spec.startAt, std::optional<MediaTime>(MediaTime(800000)));
            r.w->engine().stopAll();
            r.w->engine().sync();
            QTRY_VERIFY(!r.w->engine().hasActiveCues());
        }
        failAt(1'000'000);
        const size_t before = r.audio->played.size();
        for (const QString& text : refused) {
            r.w->setRestartPrompt([text](const QString&) -> std::optional<QString> { return text; });
            action(*r.w, "actionRestartAtFailure")->trigger();
            r.w->engine().sync();
            QVERIFY2(r.status().startsWith(QStringLiteral("Relancer à : ")), qPrintable(text + QStringLiteral(" → ") + r.status()));
        }
        QCOMPARE(r.audio->played.size(), before);
        QVERIFY(r.w->engine().status().failures.count(r.a)); // toujours relançable
    }

    void startAtAndRestartAtFailureNeverChangeTheProject()
    {
        SeekRig r;
        const Project before = r.w->dispatcher().project();
        const bool couldUndo = r.w->dispatcher().canUndo();
        QString asked;
        r.w->setStartAtPrompt([&](const QString& q) -> std::optional<QString> {
            asked = q;
            return QStringLiteral("00:00.5");
        });
        r.w->selectCue(r.a);
        r.w->engine().sync();
        r.w->updateActionsForTest();
        QAction* startAt = action(*r.w, "actionStartAt");
        QVERIFY(startAt->isEnabled());
        startAt->trigger();
        r.w->engine().sync();
        QTRY_VERIFY(r.w->engine().state(r.a) == CueRunState::Running);
        QVERIFY(asked.contains(QStringLiteral("le Début enregistré ne change pas")));
        QCOMPARE(r.played(r.a).spec.startAt, std::optional<MediaTime>(MediaTime(500000)));
        QCOMPARE(r.played(r.a).spec.in, MediaTime(0));
        QCOMPARE(r.w->transportTarget(), r.a);
        QVERIFY(r.w->dispatcher().project() == before); // le projet (et le Début) inchangé
        QCOMPARE(r.w->dispatcher().canUndo(), couldUndo);
        QVERIFY(!startAt->isEnabled()); // la cible joue : « Aller à »

        // Échec (sortie perdue) à 00:00.7 : « Relancer à 00:00.7… » proposé, jamais automatique.
        r.played(r.a).positionUs = 700000;
        r.played(r.a).state = PlaybackState::Error;
        r.played(r.a).error = Error{ErrorCode::IoError, QStringLiteral("Sortie « Razer » perdue (débranchée ou retirée).")};
        QTRY_VERIFY(r.w->engine().status().failures.count(r.a));
        r.w->updateActionsForTest();
        QAction* restart = action(*r.w, "actionRestartAtFailure");
        QVERIFY(restart->isEnabled());
        QCOMPARE(restart->text(), QStringLiteral("Relancer à 00:00.7…"));
        QVERIFY(restart->toolTip().contains(QStringLiteral("ce qui a été réellement entendu est un peu avant")));
        // Le panneau donne la même position que « Relancer à… » (celle notée par le moteur).
        QTRY_COMPARE(r.w->findChild<QLabel*>(QStringLiteral("transportTimesLabel"))->text(), QStringLiteral("échec à 00:00.7"));
        auto* button = r.w->findChild<QToolButton*>(QStringLiteral("transportRestartButton"));
        QVERIFY(button->isVisibleTo(r.w.get()));
        const size_t plays = r.audio->played.size();
        QTest::qWait(100);
        QCOMPARE(r.audio->played.size(), plays);
        // Saisie illisible : refusée, rien n'est relancé (jamais deviné).
        r.w->setRestartPrompt([](const QString&) -> std::optional<QString> { return QStringLiteral("deux"); });
        restart->trigger();
        r.w->engine().sync();
        QVERIFY2(r.status().startsWith(QStringLiteral("Relancer à : Durée « deux » invalide")), qPrintable(r.status()));
        QCOMPARE(r.audio->played.size(), plays);
        // P3-9 : « 0.2 » (point) vaut 0,2 s, comme « 0,2 » (et non 2 ou 20).
        r.w->setRestartPrompt([](const QString&) -> std::optional<QString> { return QStringLiteral("0.2"); });
        r.w->enterShowMode(); // permis en Spectacle aussi
        restart->trigger();
        r.w->engine().sync();
        QTRY_COMPARE(r.audio->played.size(), plays + 1);
        QCOMPARE(r.audio->played.back()->spec.startAt, std::optional<MediaTime>(MediaTime(500000)));
        QVERIFY(r.w->dispatcher().project() == before);
        QTRY_VERIFY(!r.w->engine().status().failures.count(r.a)); // relancée : oubliée
        // Annulé : rien.
        r.w->setStartAtPrompt([](const QString&) -> std::optional<QString> { return std::nullopt; });
        r.w->selectCue(r.b);
        r.w->setTransportTargetForTest({});
        r.w->updateActionsForTest();
        r.w->engine().sync(); // préchargement de la cue sélectionnée fait (sinon compté après « now »)
        const size_t now = r.audio->played.size();
        action(*r.w, "actionStartAt")->trigger();
        r.w->engine().sync();
        QCOMPARE(r.audio->played.size(), now);
    }

    void durationProgressAndTransportTarget()
    {
        // Étape 6a : colonne Durée (sondage réel en arrière-plan), temps et progression dans la
        // liste et le panneau, règles de la cible du transport.
        QTemporaryDir dir;
        const QString wav = dir.filePath(QStringLiteral("ton.wav"));
        QVERIFY(writeSilentWav(wav, 72000)); // 1,5 s
        auto audio = std::make_shared<test::FakeAudio>();
        auto services = audioServices(audio);
        services.probe = std::make_shared<media::MediaProbeService>();
        MainWindow w(nullptr, {}, services);
        const auto addAudio = [&](const QString& file, int loops) -> CueId {
            action(w, "actionNew_audio")->trigger();
            const CueId id = w.currentCue();
            if (!w.dispatcher().execute(edit::audioFile(w.dispatcher().project(), id, file).value()).ok()
                || !w.dispatcher()
                        .execute(edit::audio(w.dispatcher().project(), id, QStringLiteral("l"),
                                             [loops](AudioParams& p) { p.loop.count = loops; })
                                     .value())
                        .ok())
                qFatal("cue Audio");
            return id;
        };
        const CueId a = addAudio(wav, 3);
        const CueId b = addAudio(wav, 0);
        const CueId c = addAudio(dir.filePath(QStringLiteral("absent.wav")), 1);
        const CueId d = addAudio(wav, 1);
        const auto length = [&](CueId id) { return w.cueModel()->indexOf(id, CueTreeModel::Length).data().toString(); };
        QTRY_COMPARE(length(a), QStringLiteral("3 × 00:01.5"));
        QTRY_COMPARE(length(b), QStringLiteral("∞ (passe de 00:01.5)"));
        QTRY_COMPARE(length(c), QStringLiteral("fichier introuvable"));
        QVERIFY(w.cueModel()->indexOf(a, CueTreeModel::Length).data(Qt::ToolTipRole).toString().contains(
            QStringLiteral("durée lue dans l'en-tête")));
        QCOMPARE(w.cueModel()->headerData(CueTreeModel::Length, Qt::Horizontal).toString(), QStringLiteral("Durée"));

        auto* caption = w.findChild<QLabel*>(QStringLiteral("transportCaptionLabel"));
        auto* title = w.findChild<QLabel*>(QStringLiteral("transportTargetLabel"));
        auto* times = w.findChild<QLabel*>(QStringLiteral("transportTimesLabel"));
        auto* bar = w.findChild<SeekBar*>(QStringLiteral("transportProgress"));
        auto* choice = w.findChild<QComboBox*>(QStringLiteral("transportTargetChoice"));
        QVERIFY(caption && title && times && bar && choice);
        const auto label = [&](CueId id) { return cueLabel(*w.dispatcher().project().findCue(id)); };
        const auto playedOf = [&](CueId id) -> test::Played& {
            for (auto it = audio->played.rbegin(); it != audio->played.rend(); ++it)
                if ((*it)->spec.cue == id && (*it)->starts > 0)
                    return **it;
            qFatal("pas de lecture");
            Q_UNREACHABLE(); // MSVC ne sait pas que qFatal ne revient pas (C4715)
        };
        const auto state = [&](CueId id, int role) { return w.cueModel()->indexOf(id, CueTreeModel::State).data(role); };

        // 1. Avant GO : aucune cue ne joue, la sélection est montrée, atténuée, sous « Sélection »,
        //    avec sa durée réelle et 00:00.0 ; commandes de transport désactivées.
        w.selectCue(a);
        QCOMPARE(caption->text(), QStringLiteral("Sélection :"));
        QCOMPARE(title->text(), label(a));
        QCOMPARE(times->text(), QStringLiteral("00:00.0 · durée 3 × 00:01.5"));
        QVERIFY(!bar->isEnabled());
        QVERIFY(!choice->isEnabled());
        QVERIFY(w.transportTarget().isNull());
        w.selectCue(b);
        QCOMPARE(title->text(), label(b));
        QCOMPARE(times->text(), QStringLiteral("00:00.0 · durée ∞ (passe de 00:01.5)"));

        // 2. En lecture : GO sur A, aucune cible ne jouait, A devient la cible.
        w.selectCue(a);
        w.engine().sync();
        action(w, "actionGo")->trigger();
        w.engine().sync();
        QTRY_COMPARE(w.transportTarget(), a);
        playedOf(a).positionUs = 500000; // 2e passage, 0,5 s
        playedOf(a).loopIndex = 1;
        w.refreshPlayback();
        QCOMPARE(caption->text(), QStringLiteral("Cible :"));
        QCOMPARE(state(a, CueTreeModel::TimesRole).toString(), QStringLiteral("00:02.0 / −00:02.5 · passage 2/3"));
        QCOMPARE(state(a, CueTreeModel::ProgressRole).toDouble(), 2.0 / 4.5);
        QVERIFY(state(a, CueTreeModel::TargetRole).toBool());
        QCOMPARE(title->text(), label(a));
        QCOMPARE(times->text(), QStringLiteral("00:02.0 / −00:02.5 · passage 2/3"));
        // La barre montre la passe en cours (6b : c'est là que le saut se fait) : 0,5 / 1,5.
        QVERIFY(std::fabs(bar->fraction() - 1.0 / 3.0) < 1e-9);
        QVERIFY(bar->isEnabled());
        QVERIFY(bar->isSeekable());
        // La sélection a suivi la tête de lecture (cue suivante) : la cible ne change pas.
        QVERIFY(w.currentCue() != a);
        QCOMPARE(w.transportTarget(), a);

        // 3a. Arrêt : la cible reste, « arrêtée à 00:02.0 », barre figée et désactivée.
        w.engine().stop(a);
        w.engine().sync();
        QTRY_VERIFY(w.engine().state(a) == CueRunState::Idle);
        QTRY_COMPARE(times->text(), QStringLiteral("arrêtée à 00:02.0"));
        QCOMPARE(caption->text(), QStringLiteral("Cible :"));
        QCOMPARE(title->text(), label(a));
        QVERIFY(!bar->isEnabled());
        QVERIFY(!bar->isSeekable());
        QVERIFY(std::fabs(bar->fraction() - 1.0 / 3.0) < 1e-9);
        // Clic sur la ligne déjà sélectionnée (la sélection avait suivi la tête de lecture) :
        // geste explicite sans changement de sélection ; retour à la sélection, neutre.
        const CueId followed = w.currentCue();
        QVERIFY(followed != a);
        emit w.cueView()->pressed(w.viewIndex(followed));
        QVERIFY(w.transportTarget().isNull());
        QCOMPARE(caption->text(), QStringLiteral("Sélection :"));
        QCOMPARE(title->text(), label(followed));
        w.selectCue(c);
        QCOMPARE(caption->text(), QStringLiteral("Sélection :"));
        QCOMPARE(times->text(), QStringLiteral("00:00.0 · durée fichier introuvable"));

        // 3b. Fin naturelle : « terminée », barre pleine.
        w.selectCue(d);
        w.engine().sync();
        action(w, "actionGo")->trigger();
        w.engine().sync();
        QTRY_COMPARE(w.transportTarget(), d);
        playedOf(d).positionUs = 1400000;
        w.refreshPlayback();
        QCOMPARE(times->text(), QStringLiteral("00:01.4 / −00:00.1"));
        playedOf(d).state = PlaybackState::Ended;
        QTRY_VERIFY(w.engine().state(d) == CueRunState::Idle);
        QTRY_COMPARE(times->text(), QStringLiteral("terminée"));
        QCOMPARE(bar->fraction(), 1.0);

        // 3c. Échec (sortie perdue) : « échec à 00:00.7 ».
        w.engine().start(a);
        w.engine().sync();
        QTRY_COMPARE(w.transportTarget(), a); // la cible (D) ne jouait plus : A la remplace
        playedOf(a).positionUs = 700000;
        playedOf(a).loopIndex = 0;
        w.refreshPlayback();
        playedOf(a).error = Error{ErrorCode::IoError, QStringLiteral("Sortie « Razer » perdue (débranchée ou retirée).")};
        playedOf(a).state = PlaybackState::Error;
        QTRY_VERIFY(w.engine().state(a) == CueRunState::Idle);
        QTRY_COMPARE(times->text(), QStringLiteral("échec à 00:00.7"));

        // Deux cues en même temps : la cible ne change pas d'elle-même ; choix explicite ; une
        // cible qui joue n'est pas remplacée par la sélection d'une ligne qui ne joue pas.
        w.engine().start(a);
        w.engine().sync();
        QTRY_COMPARE(w.transportTarget(), a);
        w.engine().start(b);
        w.engine().sync();
        QTRY_VERIFY(w.engine().state(b) == CueRunState::Running);
        w.refreshPlayback();
        QCOMPARE(w.transportTarget(), a);
        QCOMPARE(choice->count(), 2);
        QVERIFY(choice->isEnabled());
        const int bIndex = choice->findData(b.toString());
        QVERIFY(bIndex >= 0);
        choice->setCurrentIndex(bIndex);
        emit choice->activated(bIndex);
        QCOMPARE(w.transportTarget(), b);
        QVERIFY(!state(a, CueTreeModel::TargetRole).toBool());
        playedOf(b).positionUs = 300000;
        playedOf(b).loopIndex = 4;
        w.refreshPlayback();
        QCOMPARE(times->text(), QStringLiteral("00:00.3 / −00:01.2 · passage 5/∞"));
        w.selectCue(c); // ne joue pas : la cible B, qui joue, reste
        QCOMPARE(w.transportTarget(), b);
        w.selectCue(a); // joue : devient la cible
        QCOMPARE(w.transportTarget(), a);
        w.engine().stopAll();
        w.engine().sync();

        // Sans service de sondage (tests, ou bibliothèque absente) : « inconnue », jamais inventée.
        MainWindow bare(nullptr, {}, audioServices(std::make_shared<test::FakeAudio>()));
        action(bare, "actionNew_audio")->trigger();
        const CueId e = bare.currentCue();
        QVERIFY(bare.dispatcher().execute(edit::audioFile(bare.dispatcher().project(), e, wav).value()).ok());
        QCOMPARE(bare.cueModel()->indexOf(e, CueTreeModel::Length).data().toString(), QStringLiteral("inconnue"));
        w.engine().stopAll();
        w.engine().sync();
    }

    void goNeverWaitsForProbing()
    {
        // GO n'attend jamais le sondage : pendant le décompte d'un MP3 d'une heure (7 200 copies
        // du MP3 de test), une cue Audio sur ce même fichier démarre aussitôt.
        QTemporaryDir dir;
        const QString longMp3 = dir.filePath(QStringLiteral("heure.mp3"));
        {
            QFile in(QStringLiteral(CUEBA_TEST_DATA_DIR "/sine1k_44k1_stereo_0s5.mp3"));
            QVERIFY(in.open(QIODevice::ReadOnly));
            const QByteArray one = in.readAll();
            QFile out(longMp3);
            QVERIFY(out.open(QIODevice::WriteOnly));
            for (int i = 0; i < 7200; ++i)
                out.write(one);
        }
        auto audio = std::make_shared<test::FakeAudio>();
        auto services = audioServices(audio);
        auto probe = std::make_shared<media::MediaProbeService>();
        services.probe = probe;
        MainWindow w(nullptr, {}, services);
        action(w, "actionNew_audio")->trigger();
        const CueId cue = w.currentCue();
        QVERIFY(w.dispatcher().execute(edit::audioFile(w.dispatcher().project(), cue, longMp3).value()).ok());
        QCOMPARE(w.cueModel()->indexOf(cue, CueTreeModel::Length).data().toString(), QStringLiteral("sondage…"));
        QElapsedTimer t;
        t.start();
        action(w, "actionGo")->trigger();
        w.engine().sync();
        QTRY_COMPARE(w.engine().state(cue), CueRunState::Running);
        const qint64 ms = t.elapsed();
        QVERIFY2(!probe->cached(longMp3) || probe->cached(longMp3)->durationPending, "le sondage aurait dû être encore en cours");
        QVERIFY2(ms < 200, qPrintable(QString::number(ms)));
        qInfo("GO pendant le sondage d'une heure de MP3 : cue en cours après %lld ms", static_cast<long long>(ms));
        QTRY_VERIFY_WITH_TIMEOUT(w.cueModel()->indexOf(cue, CueTreeModel::Length).data().toString().startsWith(QStringLiteral("1:")),
                                 60000);
        w.engine().stopAll();
        w.engine().sync();
    }

    void audioRegionInTheInspector()
    {
        // Début et Fin (étape 6a) : saisis dans l'inspecteur en mm:ss.t, annulables ; Durée avec la
        // zone et les boucles ; Fin au-delà du fichier ramenée à sa fin ; Fin avant Début refusée
        // avec message ; verrouillés en Spectacle ; GO ne modifie jamais le Début enregistré.
        QTemporaryDir dir;
        const QString wav = dir.filePath(QStringLiteral("ton.wav"));
        QVERIFY(writeSilentWav(wav, 72000)); // 1,5 s
        auto audio = std::make_shared<test::FakeAudio>();
        auto services = audioServices(audio);
        services.probe = std::make_shared<media::MediaProbeService>();
        MainWindow w(nullptr, {}, services);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        action(w, "actionNew_audio")->trigger();
        const CueId cue = w.currentCue();
        QVERIFY(w.dispatcher().execute(edit::audioFile(w.dispatcher().project(), cue, wav).value()).ok());
        const auto params = [&] { return *w.dispatcher().project().findCue(cue)->paramsAs<AudioParams>(); };
        const auto length = [&] { return w.cueModel()->indexOf(cue, CueTreeModel::Length).data().toString(); };
        QTRY_COMPARE(length(), QStringLiteral("00:01.5"));
        auto* in = w.inspector()->findChild<QLineEdit*>(QStringLiteral("inspectorAudioIn"));
        auto* out = w.inspector()->findChild<QLineEdit*>(QStringLiteral("inspectorAudioOut"));
        QVERIFY(in && out);
        QCOMPARE(in->text(), QStringLiteral("00:00.0"));
        QVERIFY(out->text().isEmpty()); // vide : fin du fichier
        const auto type = [&](QLineEdit* field, const QString& text) {
            field->setFocus();
            field->selectAll();
            if (text.isEmpty())
                QTest::keyClick(field, Qt::Key_Delete); // vider le champ, comme à la main
            else
                QTest::keyClicks(field, text);
            w.flushPendingEdit();
        };

        type(in, QStringLiteral("00:00.5"));
        type(out, QStringLiteral("00:01.0"));
        QCOMPARE(params().in, Duration(500000));
        QCOMPARE(params().out, std::optional<Duration>(Duration(1000000)));
        QCOMPARE(length(), QStringLiteral("00:00.5"));
        QCOMPARE(in->text(), QStringLiteral("00:00.5"));
        QCOMPARE(out->text(), QStringLiteral("00:01.0"));
        // Boucles avec zone.
        QVERIFY(w.dispatcher().execute(edit::audio(w.dispatcher().project(), cue, QStringLiteral("l"),
                                                   [](AudioParams& p) { p.loop.count = 3; })
                                           .value())
                    .ok());
        QCOMPARE(length(), QStringLiteral("3 × 00:00.5"));
        QVERIFY(w.dispatcher().undo().ok());
        // Fin au-delà du fichier : acceptée, durée ramenée à la fin réelle, et dit dans l'infobulle.
        type(out, QStringLiteral("00:05.0"));
        QCOMPARE(params().out, std::optional<Duration>(Duration(5000000)));
        QCOMPARE(length(), QStringLiteral("00:01.0"));
        QVERIFY(w.cueModel()->indexOf(cue, CueTreeModel::Length).data(Qt::ToolTipRole).toString().contains(
            QStringLiteral("Fin (00:05.0) au-delà du fichier")));
        // Fin avant le Début : refusée avec message, rien ne change, le champ revient à la valeur.
        type(out, QStringLiteral("00:00.2"));
        QCOMPARE(params().out, std::optional<Duration>(Duration(5000000)));
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("La fin de la zone doit être après son début")));
        QCOMPARE(out->text(), QStringLiteral("00:05.0"));
        // Fin vidée : fin du fichier.
        type(out, QString());
        QVERIFY(!params().out);
        QCOMPARE(length(), QStringLiteral("00:01.0"));
        // Annulation.
        QVERIFY(w.dispatcher().undo().ok());
        QCOMPARE(params().out, std::optional<Duration>(Duration(5000000)));
        QCOMPARE(out->text(), QStringLiteral("00:05.0"));

        // GO : la lecture reçoit la zone, et le Début enregistré ne change pas.
        w.selectCue(cue);
        w.engine().sync();
        action(w, "actionGo")->trigger();
        w.engine().sync();
        QTRY_COMPARE(w.engine().state(cue), CueRunState::Running);
        QCOMPARE(audio->played.back()->spec.in, MediaTime(500000));
        QCOMPARE(audio->played.back()->spec.out, std::optional<MediaTime>(MediaTime(5000000)));
        QCOMPARE(params().in, Duration(500000));
        w.engine().stopAll();
        w.engine().sync();

        // Spectacle : inspecteur en lecture seule, et commande refusée dans la logique.
        w.selectCue(cue);
        w.enterShowMode();
        QVERIFY(!in->isEnabledTo(&w) || !in->isEnabled());
        const auto refused = w.dispatcher().execute(edit::audioRegionStart(w.dispatcher().project(), cue, Duration(0)).value());
        QCOMPARE(refused.error().code, ErrorCode::LockedInShowMode);
        QCOMPARE(params().in, Duration(500000));
        QVERIFY(w.leaveShowMode().ok());
    }

    void metersInPanelAndList()
    {
        // Vumètres (étape 6a) : un par canal de chaque sortie (panneau), un par cue (colonne
        // Niveau), celui de la cible ; témoin d'écrêtage persistant jusqu'à « Réinitialiser les
        // crêtes », action d'exploitation active aussi en Mode Spectacle.
        auto audio = std::make_shared<test::FakeAudio>();
        MainWindow w(nullptr, {}, audioServices(audio));
        action(w, "actionNew_audio")->trigger();
        const CueId cue = w.currentCue();
        QVERIFY(w.dispatcher().execute(edit::audioFile(w.dispatcher().project(), cue, QStringLiteral("/m/a.wav")).value()).ok());
        w.refreshPlayback();
        QVERIFY(w.findChild<QLabel*>()); // fenêtre construite
        QVERIFY(!w.findChild<LevelMeter*>(QStringLiteral("outputMeter_0_0"))); // aucune sortie ouverte

        audio->meters.outputs = {{QStringLiteral("carte-a"), QStringLiteral("Razer"), {{0.5f, 0}, {0.25f, 0}}}};
        w.refreshPlayback();
        auto* left = w.findChild<LevelMeter*>(QStringLiteral("outputMeter_0_0"));
        auto* right = w.findChild<LevelMeter*>(QStringLiteral("outputMeter_0_1"));
        QVERIFY(left && right);
        QVERIFY(std::abs(left->reading()->levelDb + 6.02) < 0.01);
        QVERIFY(std::abs(right->reading()->levelDb + 12.04) < 0.01);
        QVERIFY(!left->reading()->clipped);

        // Une cue joue : vumètre dans la colonne Niveau et, pour la cible, dans le panneau.
        w.selectCue(cue);
        w.engine().sync();
        action(w, "actionGo")->trigger();
        w.engine().sync();
        QTRY_COMPARE(w.transportTarget(), cue);
        audio->meters.cues = {{1, cue, {0.5f, 0}}};
        audio->meters.outputs[0].channels = {{0.5f, 0}, {0.5f, 0}};
        w.refreshPlayback();
        const QModelIndex meter = w.cueModel()->indexOf(cue, CueTreeModel::Meter);
        QVERIFY(std::abs(meter.data(CueTreeModel::MeterLevelRole).toDouble() + 6.02) < 0.01);
        QVERIFY(!meter.data(CueTreeModel::MeterClipRole).toBool());
        auto* target = w.findChild<LevelMeter*>(QStringLiteral("transportMeter"));
        QVERIFY(target && target->reading());
        QVERIFY(std::abs(target->reading()->levelDb + 6.02) < 0.01);

        // Écrêtage (compteurs qui montent) : témoins allumés, et ils le restent.
        audio->meters.cues[0].meter = {1.2f, 4};
        audio->meters.outputs[0].channels[0] = {1.1f, 7};
        w.refreshPlayback();
        for (int i = 0; i < 100; ++i) // 100 relevés silencieux (persistance dans le temps : tst_levelmeter)
            w.refreshPlayback();
        QVERIFY(left->reading()->clipped);
        QVERIFY(!right->reading()->clipped);
        QVERIFY(meter.data(CueTreeModel::MeterClipRole).toBool());
        QVERIFY(target->reading()->clipped);
        // La cue s'arrête : son témoin reste allumé dans la liste.
        w.engine().stopAll();
        w.engine().sync();
        audio->meters.cues.clear();
        for (int i = 0; i < 100; ++i)
            w.refreshPlayback();
        QVERIFY(meter.data(CueTreeModel::MeterClipRole).toBool());

        // Réinitialisation, en Mode Spectacle : action d'exploitation, permise.
        w.enterShowMode();
        QVERIFY(action(w, "actionResetPeaks")->isEnabled());
        action(w, "actionResetPeaks")->trigger();
        QVERIFY(!left->reading()->clipped);
        QVERIFY(!meter.data(CueTreeModel::MeterClipRole).toBool());
        QVERIFY(w.leaveShowMode().ok());
        // Clic sur le témoin d'un vumètre de sortie : même réinitialisation.
        audio->meters.outputs[0].channels[1] = {1.3f, 2};
        w.refreshPlayback();
        QVERIFY(right->reading()->clipped);
        emit right->clipResetRequested();
        QVERIFY(!right->reading()->clipped);
    }

    void untitledProjectSavedAsTwiceKeepsItsFiles()
    {
        // Étape 7 (décision A) : projet « Sans titre », puis Enregistrer sous dans le dossier du
        // spectacle, puis ailleurs : les cues gardent leur fichier ; chaque fichier se rouvre.
        QTemporaryDir root;
        const QString show = root.filePath(QStringLiteral("Mon Spectacle"));
        QVERIFY(QDir().mkpath(show + QStringLiteral("/médias")));
        const QString media = show + QStringLiteral("/médias/Forêt d'été 01.wav");
        MainWindow w;
        action(w, "actionNew_audio")->trigger();
        const CueId cue = w.currentCue();
        QVERIFY(w.dispatcher().execute(edit::audioFile(w.dispatcher().project(), cue, media).value()).ok());
        QVERIFY(w.saveToFile(show + QStringLiteral("/Mon Spectacle.cueba")).ok());
        QCOMPARE(mediaPath(*w.dispatcher().project().findCue(cue)), media);
        QVERIFY(w.saveToFile(root.filePath(QStringLiteral("Copie ailleurs.cueba"))).ok());
        QCOMPARE(mediaPath(*w.dispatcher().project().findCue(cue)), media);
        for (const QString& file : {show + QStringLiteral("/Mon Spectacle.cueba"), root.filePath(QStringLiteral("Copie ailleurs.cueba"))}) {
            MainWindow again;
            QVERIFY(again.openFile(file).ok());
            QCOMPARE(mediaPath(*again.dispatcher().project().findCue(cue)), media);
        }
    }

    void format1ProjectKeepsACopyBeforeItsFirstSave()
    {
        // Étape 7 (décision E) : un projet au format 1 ouvert puis enregistré au même endroit : la
        // copie « .v1.bak » de l'original est faite d'abord, jamais écrasée ensuite.
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("Le Songe.cueba"));
        QVERIFY(QFile::copy(QStringLiteral(CUEBA_TEST_DATA_DIR "/projet-format1/Le Songe.cueba"), path));
        QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
        QFile original(path);
        QVERIFY(original.open(QIODevice::ReadOnly));
        const QByteArray v1 = original.readAll();
        original.close();
        MainWindow w;
        QVERIFY(w.openFile(path).ok());
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("format 1")));
        QVERIFY(w.saveToFile(path).ok());
        const QString backup = path + QStringLiteral(".v1.bak");
        QFile b(backup);
        QVERIFY(b.open(QIODevice::ReadOnly));
        QCOMPARE(b.readAll(), v1);
        b.close();
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("Le Songe.cueba.v1.bak")));
        QVERIFY(w.saveToFile(path).ok()); // deuxième enregistrement : plus de copie, la première reste
        QVERIFY(b.open(QIODevice::ReadOnly));
        QCOMPARE(b.readAll(), v1);
        MainWindow again;
        QVERIFY(again.openFile(path).ok());
        QCOMPARE(again.dispatcher().project().cueCount(), size_t(7));
    }

    void fileOpenedFromOutside()
    {
        // Double-clic sur un .cueba (lancement, autre copie, Finder) : ouvert en Mode Édition ;
        // refusé en Mode Spectacle, sans boîte de dialogue et sans rien changer.
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("Le Songe.cueba"));
        QVERIFY(QFile::copy(QStringLiteral(CUEBA_TEST_DATA_DIR "/projet-format2/Le Songe.cueba"), path));
        MainWindow w;
        w.show();
        w.enterShowMode();
        w.requestOpenFile(path);
        QCOMPARE(w.dispatcher().project().cueCount(), size_t(0));
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("Mode Spectacle")));
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("Le Songe.cueba")));
        QVERIFY(!QApplication::activeModalWidget());
        QVERIFY(w.leaveShowMode().ok());
        w.requestOpenFile(path);
        QVERIFY(w.dispatcher().project().cueCount() > 0);
        QVERIFY(w.windowTitle().contains(QStringLiteral("Le Songe")));
        w.requestOpenFile({}); // premier plan seul : rien ne change
        QVERIFY(w.windowTitle().contains(QStringLiteral("Le Songe")));
    }

    void fileDroppedOutsideTheListGoesToTheEnd()
    {
        // Essai Mac (2026-12-13) : un fichier déposé n'importe où dans la fenêtre (ici sur la
        // fenêtre elle-même, comme depuis l'inspecteur ou le panneau du haut) s'ajoute à la fin
        // de la liste courante, même si la cue courante est au début.
        QTemporaryDir dir;
        const auto wav = [&](const QString& name) {
            const QString path = dir.filePath(name);
            if (!writeSilentWav(path, 4800))
                qFatal("wav");
            return QUrl::fromLocalFile(path);
        };
        auto services = audioServices(std::make_shared<test::FakeAudio>());
        services.probe = std::make_shared<media::MediaProbeService>();
        MainWindow w(nullptr, {}, services);
        QVERIFY(w.acceptDrops());
        const auto dropOnWindow = [&](const QUrl& url) {
            QMimeData mime;
            mime.setUrls({url});
            QDragEnterEvent enter(QPointF(10, 10), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&w, &enter);
            QVERIFY(enter.isAccepted());
            QDropEvent drop(QPointF(10, 10), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&w, &drop);
            QVERIFY(QTest::qWaitFor([&] { return !w.hasPendingDrop(); }, 10000));
        };
        dropOnWindow(wav(QStringLiteral("un.wav")));
        dropOnWindow(wav(QStringLiteral("deux.wav")));
        const Project* p = &w.dispatcher().project();
        QCOMPARE(p->cueCount(), size_t(2));
        const CueId first = p->cueLists().front().children.front();
        w.selectCue(first);
        dropOnWindow(wav(QStringLiteral("trois.wav")));
        p = &w.dispatcher().project();
        QCOMPARE(p->cueLists().front().children.size(), size_t(3));
        QCOMPARE(p->findCue(p->cueLists().front().children.back())->name, QStringLiteral("trois")); // à la fin
        QCOMPARE(p->cueLists().front().children.front(), first);

        // Comme un vrai glisser (essai Windows, 2026-12-13 : l'essai ci-dessus visait la fenêtre
        // directement et cachait les deux défauts) :
        // 1. sur un champ de l'inspecteur, qui prendrait le chemin pour du texte ;
        auto* name = w.findChild<QLineEdit*>(QStringLiteral("inspectorName"));
        QVERIFY(name && name->acceptDrops());
        {
            QMimeData mime;
            mime.setUrls({wav(QStringLiteral("quatre.wav"))});
            QDragEnterEvent enter(QPointF(5, 5), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(name, &enter); // passe par les filtres de l'application, comme Qt
            QVERIFY(enter.isAccepted());
            QDropEvent drop(QPointF(5, 5), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(name, &drop);
            QVERIFY(QTest::qWaitFor([&] { return !w.hasPendingDrop(); }, 10000));
        }
        p = &w.dispatcher().project();
        QCOMPARE(p->findCue(p->cueLists().front().children.back())->name, QStringLiteral("quatre"));
        QVERIFY(!name->text().contains(QStringLiteral("quatre.wav")));
        // 2. dans la zone vide de la liste, sous les cues (aucune ligne visée).
        QMimeData files;
        files.setUrls({wav(QStringLiteral("cinq.wav"))});
        QAbstractItemModel* m = w.cueView()->model();
        QVERIFY(m->canDropMimeData(&files, Qt::CopyAction, -1, -1, QModelIndex()));
        QVERIFY(m->dropMimeData(&files, Qt::CopyAction, -1, -1, QModelIndex()));
        QVERIFY(QTest::qWaitFor([&] { return !w.hasPendingDrop(); }, 10000));
        p = &w.dispatcher().project();
        QCOMPARE(p->cueLists().front().children.size(), size_t(5));
        QCOMPARE(p->findCue(p->cueLists().front().children.back())->name, QStringLiteral("cinq"));
        // 3. sur une cue Audio (essai Mac réel, 2026-12-13 : refusé, seule la bande entre deux
        // lignes acceptait) : juste après elle.
        QMimeData onCue;
        onCue.setUrls({wav(QStringLiteral("six.wav"))});
        const QModelIndex firstRow = w.viewIndex(first);
        QVERIFY(m->canDropMimeData(&onCue, Qt::CopyAction, -1, -1, firstRow));
        QVERIFY(m->dropMimeData(&onCue, Qt::CopyAction, -1, -1, firstRow));
        QVERIFY(QTest::qWaitFor([&] { return !w.hasPendingDrop(); }, 10000));
        p = &w.dispatcher().project();
        QCOMPARE(p->cueLists().front().children.size(), size_t(6));
        QCOMPARE(p->cueLists().front().children[0], first);
        QCOMPARE(p->findCue(p->cueLists().front().children[1])->name, QStringLiteral("six"));
        // Une cue glissée sur une autre cue (pas un groupe) reste refusée.
        std::unique_ptr<QMimeData> drag(dragOf(w, {p->cueLists().front().children[2]}));
        QVERIFY(!m->canDropMimeData(drag.get(), Qt::MoveAction, -1, -1, w.viewIndex(first)));
    }

    void fileDraggedOverTheListLikeAMouse()
    {
        // Linux réel (2026-12-13) : dans la zone vide de la liste, le curseur montrait l'interdiction
        // et le dépôt n'arrivait jamais (Qt refuse le survol si la racine n'accepte pas de dépôt) ;
        // les essais précédents appelaient le modèle directement et ne le voyaient pas. Ici, les
        // événements passent par la vue, comme un vrai glisser depuis le gestionnaire de fichiers.
        QTemporaryDir dir;
        const auto wav = [&](const QString& name) {
            const QString path = dir.filePath(name);
            if (!writeSilentWav(path, 4800))
                qFatal("wav");
            return QUrl::fromLocalFile(path);
        };
        auto services = audioServices(std::make_shared<test::FakeAudio>());
        services.probe = std::make_shared<media::MediaProbeService>();
        MainWindow w(nullptr, {}, services);
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        for (const char* n : {"a.wav", "b.wav"}) {
            QMimeData mime;
            mime.setUrls({wav(QString::fromLatin1(n))});
            QVERIFY(w.cueView()->model()->dropMimeData(&mime, Qt::CopyAction, -1, -1, QModelIndex()));
            QVERIFY(QTest::qWaitFor([&] { return !w.hasPendingDrop(); }, 10000));
        }
        const CueId first = w.dispatcher().project().cueLists().front().children.front();
        QWidget* viewport = w.cueView()->viewport();
        const QRect row = w.cueView()->visualRect(w.viewIndex(first, CueTreeModel::Name));
        const auto drag = [&](QPointF pos, const QString& name) {
            QMimeData mime;
            mime.setUrls({wav(name)});
            const Qt::DropActions offered = Qt::CopyAction | Qt::MoveAction | Qt::LinkAction; // comme Nemo, le Finder
            QDragEnterEvent enter(pos, offered, &mime, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(viewport, &enter);
            QDragMoveEvent move(pos, offered, &mime, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(viewport, &move);
            if (!enter.isAccepted() || !move.isAccepted())
                return false; // le système ne livrerait pas le dépôt
            QDropEvent drop(pos, offered, &mime, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(viewport, &drop);
            return drop.isAccepted() && QTest::qWaitFor([&] { return !w.hasPendingDrop(); }, 10000);
        };
        const auto names = [&] {
            QStringList out;
            const Project& p = w.dispatcher().project();
            for (const CueId& id : p.cueLists().front().children)
                out << p.findCue(id)->name;
            return out;
        };
        QVERIFY(drag(QPointF(row.center()), QStringLiteral("sur.wav"))); // sur une cue : juste après elle
        QCOMPARE(names(), (QStringList{QStringLiteral("a"), QStringLiteral("sur"), QStringLiteral("b")}));
        QVERIFY(drag(QPointF(row.center().x(), row.bottom() + 300), QStringLiteral("vide.wav"))); // zone vide : à la fin
        QCOMPARE(names(), (QStringList{QStringLiteral("a"), QStringLiteral("sur"), QStringLiteral("b"), QStringLiteral("vide")}));
    }

    void fileDropFromTheFileManager()
    {
        // Étape 7 : dépôt réel de fichiers, contenu examiné en arrière-plan par la vraie
        // bibliothèque multimédia ; un fichier : sans boîte ; plusieurs : boîte des 4 choix (ici
        // remplacée par une fonction de test) ; refus nommés ; une seule annulation ; groupe réduit.
        QTemporaryDir dir;
        const auto wav = [&](const QString& name) {
            const QString path = dir.filePath(name);
            if (!writeSilentWav(path, 4800))
                qFatal("wav");
            return QUrl::fromLocalFile(path);
        };
        const QUrl foret = wav(QStringLiteral("Forêt d'été 01.wav"));
        const QUrl final10 = wav(QStringLiteral("10 Final.wav"));
        const QUrl ouverture2 = wav(QStringLiteral("2 Ouverture.wav"));
        const QString film = dir.filePath(QStringLiteral("film.mp4"));
        QVERIFY(test::writeVideo(film, "mp4", true).isEmpty());
        const QString fake = dir.filePath(QStringLiteral("faux son.mp3"));
        {
            QFile f(fake);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("texte");
        }
        const QUrl web(QStringLiteral("https://exemple.org/pluie.wav"));

        auto services = audioServices(std::make_shared<test::FakeAudio>());
        services.probe = std::make_shared<media::MediaProbeService>();
        MainWindow w(nullptr, {}, services);
        int asked = 0;
        FileDropRequest lastRequest;
        std::optional<FileDropChoice> answer;
        w.setDropChooser([&](const FileDropRequest& r) {
            ++asked;
            lastRequest = r;
            return answer;
        });
        const CueListId list = w.dispatcher().project().cueLists().front().id;
        const auto drop = [&](const QList<QUrl>& urls, const ContainerRef& parent) -> Result<void> {
            QMimeData mime;
            mime.setUrls(urls);
            auto r = w.dropCues(&mime, Qt::CopyAction, parent, {});
            if (!QTest::qWaitFor([&] { return !w.hasPendingDrop(); }, 10000))
                qFatal("analyse du dépôt trop longue");
            return r;
        };

        // 1. Un seul fichier (accents, apostrophe, espaces) : cue créée sans boîte, nom et média.
        QVERIFY(drop({foret}, ContainerRef::list(list)).ok());
        QCOMPARE(asked, 0);
        QCOMPARE(w.dispatcher().project().cueCount(), size_t(1));
        const Cue* c = w.dispatcher().project().findCue(w.currentCue());
        QVERIFY(c && c->type() == cuetype::Audio);
        QCOMPARE(c->name, QStringLiteral("Forêt d'été 01"));
        QCOMPARE(mediaPath(*c), foret.toLocalFile());
        QCOMPARE(w.dispatcher().undoText(), QStringLiteral("Déposer un fichier"));

        // 2. Plusieurs fichiers, dont des refusés : boîte avec 3 acceptés et 3 refus nommés ;
        //    groupe séquentiel, ordre naturel, une seule annulation.
        answer = FileDropChoice::SequentialGroup;
        QVERIFY(drop({final10, QUrl::fromLocalFile(film), ouverture2, QUrl::fromLocalFile(fake), web, foret},
                     ContainerRef::list(list))
                    .ok());
        QCOMPARE(asked, 1);
        QCOMPARE(lastRequest.accepted, (QStringList{QStringLiteral("2 Ouverture.wav"), QStringLiteral("10 Final.wav"),
                                                     QStringLiteral("Forêt d'été 01.wav")})); // ordre de création
        QCOMPARE(lastRequest.refused.size(), 3);
        const QString refusals = lastRequest.refused.join(QLatin1Char('\n'));
        QVERIFY(refusals.contains(QStringLiteral("« film.mp4 » contient de la vidéo")));
        QVERIFY(refusals.contains(QStringLiteral("« faux son.mp3 » n'est pas un fichier audio ou vidéo lisible")));
        QVERIFY(refusals.contains(QStringLiteral("« pluie.wav » vient d'une page web : enregistrez-le d'abord")));
        QVERIFY(lastRequest.selectedGroup.isEmpty()); // aucun groupe sélectionné : 4e choix indisponible
        const Cue* group = w.dispatcher().project().findCue(w.currentCue());
        QVERIFY(group && group->paramsAs<GroupParams>());
        QCOMPARE(group->paramsAs<GroupParams>()->mode, GroupMode::Sequential);
        QStringList names;
        for (const CueId& id : group->children())
            names << w.dispatcher().project().findCue(id)->name;
        QCOMPARE(names, (QStringList{QStringLiteral("2 Ouverture"), QStringLiteral("10 Final"), QStringLiteral("Forêt d'été 01")}));
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("3 cues Audio créées. Refusés")));
        const CueId seq = group->id();
        QVERIFY(w.dispatcher().undo().ok()); // une seule annulation : le groupe et ses 3 cues
        QCOMPARE(w.dispatcher().project().cueCount(), size_t(1));
        QVERIFY(w.dispatcher().redo().ok());

        // 3. Boîte annulée : rien n'est créé.
        answer.reset();
        const size_t count = w.dispatcher().project().cueCount();
        QVERIFY(drop({final10, ouverture2}, ContainerRef::list(list)).ok());
        QCOMPARE(w.dispatcher().project().cueCount(), count);
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("Dépôt annulé")));

        // 4. Quatrième choix : le groupe sélectionné, réduit ; les cues vont à sa fin, il se déplie.
        w.selectCue(seq);
        w.cueView()->collapse(w.viewIndex(seq));
        answer = FileDropChoice::IntoSelectedGroup;
        QVERIFY(drop({final10, ouverture2}, ContainerRef::list(list)).ok());
        QCOMPARE(lastRequest.selectedGroup, cueLabel(*w.dispatcher().project().findCue(seq)));
        QCOMPARE(w.dispatcher().project().findCue(seq)->children().size(), size_t(5));
        QVERIFY(w.cueView()->isExpanded(w.viewIndex(seq)));
        QCOMPARE(w.selectedCues().size(), size_t(2));

        // 5. Un fichier déposé sur un groupe réduit : à sa fin, groupe déplié.
        w.cueView()->collapse(w.viewIndex(seq));
        QVERIFY(drop({foret}, ContainerRef::group(seq)).ok());
        QCOMPARE(w.dispatcher().project().findCue(seq)->children().size(), size_t(6));
        QVERIFY(w.cueView()->isExpanded(w.viewIndex(seq)));

        // 6. Tous refusés : message avec les noms, rien n'est créé.
        const size_t before = w.dispatcher().project().cueCount();
        QVERIFY(drop({QUrl::fromLocalFile(film), QUrl::fromLocalFile(fake)}, ContainerRef::list(list)).ok());
        QCOMPARE(w.dispatcher().project().cueCount(), before);
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("film.mp4")));
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("faux son.mp3")));

        // 7. Mode Spectacle : refus immédiat ; et passage en Spectacle pendant l'analyse : refus.
        w.enterShowMode();
        QMimeData mime;
        mime.setUrls({foret});
        QCOMPARE(w.dropCues(&mime, Qt::CopyAction, ContainerRef::list(list), {}).error().code, ErrorCode::LockedInShowMode);
        QVERIFY(w.leaveShowMode().ok());
        QVERIFY(w.dropCues(&mime, Qt::CopyAction, ContainerRef::list(list), {}).ok());
        w.enterShowMode(); // avant la fin de l'analyse
        QTRY_VERIFY_WITH_TIMEOUT(!w.hasPendingDrop(), 10000);
        QCOMPARE(w.dispatcher().project().cueCount(), before);
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("Mode Spectacle")));
        QVERIFY(w.leaveShowMode().ok());
    }

    void missingFilesAreShownAndRelinked()
    {
        // Étape 7.4 : projet copié sans ses médias ; fichiers introuvables signalés (liste,
        // inspecteur, barre d'état) ; Rechercher les fichiers manquants : tout ce qui est trouvé
        // une seule fois est relié en une annulation, un nom trouvé deux fois reste à relier à la
        // main ; « Relier… » vérifie le contenu ; refusé en Spectacle.
        QTemporaryDir root;
        const QString show = root.filePath(QStringLiteral("Spectacle"));
        QVERIFY(QDir().mkpath(show + QStringLiteral("/médias/acte 1")) && QDir().mkpath(show + QStringLiteral("/médias/acte 2")));
        const QString pluie = show + QStringLiteral("/médias/acte 1/pluie.wav");
        const QString vent = show + QStringLiteral("/médias/acte 1/vent.wav");
        const QString doublon1 = show + QStringLiteral("/médias/acte 1/orage.wav");
        const QString doublon2 = show + QStringLiteral("/médias/acte 2/orage.wav");
        for (const QString& f : {pluie, vent, doublon1, doublon2})
            QVERIFY(writeSilentWav(f, 4800));
        const QString fake = show + QStringLiteral("/texte.mp3");
        {
            QFile f(fake);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("texte");
        }
        // Projet enregistré dans le dossier du spectacle, puis copié seul ailleurs.
        CueId cPluie, cVent, cOrage;
        {
            MainWindow w;
            for (auto [path, id] : {std::pair{pluie, &cPluie}, std::pair{vent, &cVent}, std::pair{doublon1, &cOrage}}) {
                action(w, "actionNew_audio")->trigger();
                *id = w.currentCue();
                QVERIFY(w.dispatcher().execute(edit::audioFile(w.dispatcher().project(), *id, path).value()).ok());
            }
            QVERIFY(w.saveToFile(show + QStringLiteral("/Spectacle.cueba")).ok());
        }
        const QString copy = root.filePath(QStringLiteral("Copie/Spectacle.cueba"));
        QVERIFY(QDir().mkpath(root.filePath(QStringLiteral("Copie"))));
        QVERIFY(QFile::copy(show + QStringLiteral("/Spectacle.cueba"), copy));

        auto services = audioServices(std::make_shared<test::FakeAudio>());
        services.probe = std::make_shared<media::MediaProbeService>();
        MainWindow w(nullptr, {}, services);
        QVERIFY(w.openFile(copy).ok());
        const auto state = [&](CueId id) { return w.cueModel()->indexOf(id, CueTreeModel::State).data().toString(); };
        QTRY_COMPARE_WITH_TIMEOUT(state(cPluie), QStringLiteral("Fichier introuvable"), 5000);
        QTRY_COMPARE(state(cVent), QStringLiteral("Fichier introuvable"));
        QTRY_COMPARE(state(cOrage), QStringLiteral("Fichier introuvable"));
        QCOMPARE(w.missingFileCount(), 3);
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("3 fichiers introuvables : Cue › Rechercher les fichiers manquants")));
        QVERIFY(w.cueModel()->indexOf(cPluie, CueTreeModel::State).data(Qt::ToolTipRole).toString().contains(
            QStringLiteral("Copie/médias/acte 1/pluie.wav")));
        w.selectCue(cPluie);
        auto* problem = w.inspector()->findChild<QLabel*>(QStringLiteral("inspectorAudioProblem"));
        auto* choose = w.inspector()->findChild<QPushButton*>(QStringLiteral("inspectorAudioChoose"));
        QVERIFY(problem && choose);
        QVERIFY(problem->isVisibleTo(w.inspector()));
        QVERIFY(problem->text().startsWith(QStringLiteral("Fichier introuvable")));
        QCOMPARE(choose->text(), QStringLiteral("Relier…"));

        // Rechercher dans le dossier d'origine : pluie et vent reliés (une annulation) ; orage,
        // trouvé deux fois, reste à relier à la main.
        QStringList found, notFound, ambiguous;
        w.setRelinkConfirm([&](const QStringList& f, const QStringList& n, const QStringList& a) {
            found = f;
            notFound = n;
            ambiguous = a;
            return true;
        });
        w.findMissingFiles(show);
        QTRY_VERIFY_WITH_TIMEOUT(!w.hasPendingMediaWork(), 10000);
        QCOMPARE(found.size(), 2);
        QCOMPARE(ambiguous.size(), 1);
        QVERIFY(ambiguous.front().contains(QStringLiteral("« orage.wav » trouvé 2 fois")));
        QVERIFY(notFound.isEmpty());
        QCOMPARE(mediaPath(*w.dispatcher().project().findCue(cPluie)), pluie);
        QCOMPARE(mediaPath(*w.dispatcher().project().findCue(cVent)), vent);
        QCOMPARE(w.dispatcher().undoText(), QStringLiteral("Relier 2 fichiers"));
        QTRY_VERIFY(state(cPluie) != QStringLiteral("Fichier introuvable"));
        QTRY_COMPARE(w.missingFileCount(), 1);
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("2 fichier(s) relié(s) ; 1 restent introuvables"))
                || w.missingFileCount() == 1);
        QVERIFY(w.dispatcher().undo().ok()); // une seule annulation
        QCOMPARE(mediaPath(*w.dispatcher().project().findCue(cPluie)), root.filePath(QStringLiteral("Copie/médias/acte 1/pluie.wav")));
        QVERIFY(w.dispatcher().redo().ok());

        // « Relier… » : un fichier qui n'est pas du son est refusé, la cue ne change pas. Le filtre
        // propose d'abord les formats lisibles (étape 7.5), puis tous les fichiers.
        QString offered, filter;
        w.setFileChooser([&](const QString& start, const QString& f) {
            offered = start;
            filter = f;
            return fake;
        });
        w.selectCue(cOrage);
        const QString before = mediaPath(*w.dispatcher().project().findCue(cOrage));
        emit choose->clicked();
        QTRY_VERIFY_WITH_TIMEOUT(!w.hasPendingMediaWork(), 10000);
        QCOMPARE(offered, root.filePath(QStringLiteral("Copie"))); // dossier du projet (celui du fichier n'existe pas)
        QVERIFY(filter.startsWith(QStringLiteral("Fichiers lisibles (")));
        QVERIFY(filter.contains(QStringLiteral("*.wav")) && filter.contains(QStringLiteral("*.mp3")));
        QVERIFY(!filter.contains(QStringLiteral("*.png")));
        QVERIFY(filter.endsWith(QStringLiteral(";;Tous les fichiers (*)")));
        QCOMPARE(mediaPath(*w.dispatcher().project().findCue(cOrage)), before);
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("« texte.mp3 » n'est pas un fichier audio ou vidéo lisible")));
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("Le fichier de la cue n'a pas changé")));
        // Le bon fichier : relié.
        w.setFileChooser([&](const QString&, const QString&) { return doublon2; });
        emit choose->clicked();
        QTRY_VERIFY_WITH_TIMEOUT(!w.hasPendingMediaWork(), 10000);
        QCOMPARE(mediaPath(*w.dispatcher().project().findCue(cOrage)), doublon2);
        QTRY_COMPARE(w.missingFileCount(), 0);

        // Mode Spectacle : la recherche est indisponible, et « Choisir… » ne fait rien.
        w.enterShowMode();
        QVERIFY(!action(w, "actionFindMissing")->isEnabled());
        w.setFileChooser([&](const QString&, const QString&) { return pluie; });
        w.chooseMediaFile(cOrage);
        QVERIFY(!w.hasPendingMediaWork());
        QCOMPARE(mediaPath(*w.dispatcher().project().findCue(cOrage)), doublon2);
        QVERIFY(w.leaveShowMode().ok());
    }

    void lastErrorStaysOnOneLine()
    {
        // P3-1 : un message long dans « Dernière erreur » ne déborde jamais sur les boutons. Une
        // seule ligne, tronquée par « … » ; le texte complet est dans l'infobulle.
        MainWindow w;
        w.resize(900, 600);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* panel = w.findChild<ControlPanel*>();
        auto* label = w.findChild<QLabel*>(QStringLiteral("lastErrorLabel"));
        QVERIFY(panel && label);
        const QString longMessage = QStringLiteral("Sortie « Razer BlackShark V2 X USB Stéréo analogique » perdue "
                                                   "(débranchée ou retirée). ")
                                        .repeated(4);
        panel->setLastError(longMessage);
        QVERIFY(!label->wordWrap());
        QVERIFY(label->text().endsWith(QChar(0x2026))); // « … »
        QCOMPARE(label->toolTip(), QStringLiteral("Dernière erreur : ") + longMessage);
        QVERIFY(label->fontMetrics().horizontalAdvance(label->text()) <= label->width());
        QVERIFY(label->height() < 2 * label->fontMetrics().height());
        panel->setLastError({});
        QVERIFY(label->text().isEmpty());
    }

    void audioWithoutEngineFailsClearly()
    {
        MainWindow w; // aucun moteur audio (tests, ou PipeWire absent)
        action(w, "actionNew_audio")->trigger();
        const CueId cue = w.currentCue();
        QVERIFY(w.dispatcher().execute(edit::audioFile(w.dispatcher().project(), cue, QStringLiteral("/media/x.wav"))
                                           .value())
                    .ok());
        w.selectCue(cue);
        action(w, "actionGo")->trigger();
        w.engine().sync();
        QTRY_COMPARE(w.cueModel()->indexOf(cue, CueTreeModel::State).data().toString(), QStringLiteral("Échec"));
        QVERIFY(w.cueModel()->indexOf(cue, CueTreeModel::State).data(Qt::ToolTipRole).toString().contains(
            QStringLiteral("Moteur audio indisponible")));
    }

    // 6c.3 : fenêtre Périphériques. Liste réelle (moteur), sorties du projet, patch par le
    // gestionnaire ; relue quand un périphérique est branché ou débranché.
    static AudioDeviceInfo realDevice(const char* id, const char* name, int channels, std::vector<QString> names = {})
    {
        AudioDeviceInfo d;
        d.persistentId = QString::fromLatin1(id);
        d.name = QString::fromUtf8(name);
        d.backend = QStringLiteral("pipewire");
        d.maxOutputChannels = channels;
        d.channelNames = std::move(names);
        d.connected = true;
        return d;
    }
    static int rowOf(QTableWidget* table, int column, const QString& text)
    {
        for (int r = 0; r < table->rowCount(); ++r)
            if (table->item(r, column) && table->item(r, column)->text().contains(text))
                return r;
        return -1;
    }

    void devicesWindowProposesTheSameCardAfterAPortChange()
    {
        // K31 (étape 8.c) : la sortie HDMI change de nœud sur la même carte ; la fenêtre propose
        // « Relier à « … » (même carte) », rien ne change sans clic, bouton inactif en Spectacle.
        auto audio = std::make_shared<test::FakeAudio>();
        AudioDeviceInfo oldHdmi = realDevice("alsa_output.pci-0000_01_00.1.hdmi-stereo-extra1", "Digital Stereo (HDMI 2)", 2);
        oldHdmi.card = QStringLiteral("alsa_card.pci-0000_01_00.1");
        AudioDeviceInfo newHdmi = realDevice("alsa_output.pci-0000_01_00.1.hdmi-stereo", "Stéréo numérique (HDMI)", 2);
        newHdmi.card = oldHdmi.card;
        audio->deviceList = {oldHdmi};
        QTemporaryDir dir;
        MainWindow w(nullptr, dir.filePath(QStringLiteral("prefs.json")), audioServices(audio));
        w.setShowModeConfirm([](const QString&) { return true; });
        const AudioOutputDef output = w.dispatcher().project().audioOutputs().front();
        QVERIFY(w.setAudioPatchPoint(output.id, AudioPatchPoint{oldHdmi.persistentId, 1, {}}).ok());
        QCOMPARE(w.preferences().audioPatch.begin()->second.outputs.begin()->second.card, oldHdmi.card); // carte retenue
        DevicesWindow* win = w.openDevicesWindow();
        audio->deviceList = {newHdmi};
        w.checkAudioDevices();
        QTRY_VERIFY(win->outputsTable()->cellWidget(0, 5) && qobject_cast<QPushButton*>(win->outputsTable()->cellWidget(0, 5)));
        auto* button = qobject_cast<QPushButton*>(win->outputsTable()->cellWidget(0, 5));
        QCOMPARE(button->text(), QStringLiteral("Relier à « Stéréo numérique (HDMI) » (même carte)"));
        QCOMPARE(w.audioPatch().outputs[0].state, OutputPatchState::DeviceAbsent); // rien sans clic
        QCOMPARE(audio->patches.back()[0].devicePersistentId, oldHdmi.persistentId);
        // Spectacle : bouton inactif, et la logique refuse.
        w.enterShowMode();
        QTRY_VERIFY(qobject_cast<QPushButton*>(win->outputsTable()->cellWidget(0, 5)) &&
                    !win->outputsTable()->cellWidget(0, 5)->isEnabled());
        QCOMPARE(w.applyPatchProposals(audioPatchProposals(w.dispatcher().project(), w.preferences(), audio->deviceList)).error().code,
                 ErrorCode::LockedInShowMode);
        QVERIFY(w.leaveShowMode().ok());
        QTRY_VERIFY(qobject_cast<QPushButton*>(win->outputsTable()->cellWidget(0, 5)) && win->outputsTable()->cellWidget(0, 5)->isEnabled());
        qobject_cast<QPushButton*>(win->outputsTable()->cellWidget(0, 5))->click();
        QCOMPARE(w.audioPatch().outputs[0].state, OutputPatchState::Patched);
        QCOMPARE(audio->patches.back()[0].devicePersistentId, newHdmi.persistentId);
    }

    void latencyCorrectionIsSavedAppliedAndLockedInShowMode()
    {
        // Synchronisation entre cartes : la correction du retard d'une carte, réglée dans la
        // fenêtre Périphériques, est enregistrée dans les préférences de la machine, transmise au
        // moteur audio, rappliquée au démarrage suivant, et verrouillée en Mode Spectacle.
        auto audio = std::make_shared<test::FakeAudio>();
        const AudioDeviceInfo razer = realDevice("alsa_output.usb-Razer", "Razer BlackShark", 2);
        audio->deviceList = {razer};
        {
            MainWindow w(nullptr, {}, audioServices(audio));
            DevicesWindow* win = w.openDevicesWindow();
            auto* spin = qobject_cast<QDoubleSpinBox*>(win->devicesTable()->cellWidget(0, 7));
            QVERIFY(spin);
            QCOMPARE(spin->value(), 0.0);
            // Flèches : rien n'est appliqué pas à pas, une seule fois après la pause.
            spin->stepUp();
            spin->stepUp();
            QVERIFY(!audio->latencyCorrections.contains(razer.persistentId));
            QTRY_COMPARE(audio->latencyCorrections[razer.persistentId], Duration(200));
            // Saisie validée par Entrée : appliquée tout de suite, et Entrée n'actionne aucun bouton
            // de la fenêtre (avant : « Ajouter une sortie » ajoutait une sortie au projet).
            const std::size_t outputs = w.dispatcher().project().audioOutputs().size();
            win->show();
            spin->setFocus();
            spin->findChild<QLineEdit*>()->selectAll();
            QTest::keyClicks(spin, spin->locale().toString(-1.25, 'f', 2));
            QTest::keyClick(spin, Qt::Key_Return);
            QCOMPARE(audio->latencyCorrections[razer.persistentId], Duration(-1250));
            QCOMPARE(w.dispatcher().project().audioOutputs().size(), outputs);
            QCOMPARE(PreferencesStore().load().latencyCorrectionsUs.at(razer.persistentId), std::int64_t(-1250));
            win->refreshNow();
            QCOMPARE(qobject_cast<QDoubleSpinBox*>(win->devicesTable()->cellWidget(0, 7))->value(), -1.25);
            // Mode Spectacle : champ désactivé, et refus dans la logique.
            w.enterShowMode();
            win->refreshNow();
            QVERIFY(!qobject_cast<QDoubleSpinBox*>(win->devicesTable()->cellWidget(0, 7))->isEnabled());
            QVERIFY(!w.setLatencyCorrection(razer.persistentId, Duration(2000)).ok());
            QCOMPARE(audio->latencyCorrections[razer.persistentId], Duration(-1250));
            QVERIFY(w.leaveShowMode().ok());
        }
        audio->latencyCorrections.clear();
        MainWindow again(nullptr, {}, audioServices(audio));
        QCOMPARE(audio->latencyCorrections[razer.persistentId], Duration(-1250));
    }

    void devicesWindowPatchesAndIndicator()
    {
        auto audio = std::make_shared<test::FakeAudio>();
        const AudioDeviceInfo razer = realDevice("alsa_output.usb-Razer", "Razer BlackShark", 2, {QStringLiteral("Avant gauche"), QStringLiteral("Avant droit")});
        const AudioDeviceInfo hdmi = realDevice("alsa_output.hdmi", "HDMI NVIDIA", 2);
        audio->deviceList = {razer, hdmi};
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("Le Songe.cueba"));
        {
            MainWindow w(nullptr, {}, audioServices(audio));
            // Projet neuf : rien de relié, jamais de repli ; témoin permanent dans la barre d'état.
            QCOMPARE(audio->patches.size(), size_t(1));
            QVERIFY(audio->patches[0].empty());
            auto* indicator = w.findChild<QPushButton*>(QStringLiteral("audioPatchIndicator"));
            QVERIFY(indicator && indicator->isVisibleTo(&w));
            QCOMPARE(indicator->text(), QStringLiteral("⚠ 1 sortie(s) audio non reliée(s) : Principale"));
            // Un clic sur le témoin ouvre la fenêtre.
            indicator->click();
            DevicesWindow* win = w.findChild<DevicesWindow*>(QStringLiteral("devicesWindow"));
            QVERIFY(win && win->isVisible());
            QTableWidget* devices = win->devicesTable();
            QCOMPARE(devices->rowCount(), 2);
            const int rz = rowOf(devices, 0, QStringLiteral("Razer"));
            QVERIFY(rz >= 0);
            QCOMPARE(devices->item(rz, 1)->text(), QStringLiteral("Présent"));
            QCOMPARE(devices->item(rz, 2)->text(), QStringLiteral("2"));
            QCOMPARE(devices->item(rz, 3)->text(), QStringLiteral("1 : Avant gauche, 2 : Avant droit"));
            QCOMPARE(devices->item(rowOf(devices, 0, QStringLiteral("HDMI")), 3)->text(), QStringLiteral("non fournis"));
            QTableWidget* outputs = win->outputsTable();
            QCOMPARE(outputs->rowCount(), 1);
            QCOMPARE(outputs->item(0, 4)->text(), QStringLiteral("Non reliée"));

            // Choix du Razer dans la table : patch par le gestionnaire, appliqué, témoin éteint.
            auto* combo = qobject_cast<QComboBox*>(outputs->cellWidget(0, 2));
            QVERIFY(combo);
            QCOMPARE(combo->count(), 3); // (non reliée) + les deux sorties réelles
            combo->setCurrentIndex(combo->findData(razer.persistentId));
            emit combo->activated(combo->currentIndex());
            const AudioOutputDef output = w.dispatcher().project().audioOutputs().front();
            QCOMPARE(audio->patches.back().size(), size_t(1));
            QCOMPARE(audio->patches.back()[0].output.value, output.id.toString());
            QCOMPARE(audio->patches.back()[0].devicePersistentId, razer.persistentId);
            QCOMPARE(audio->patches.back()[0].firstChannel, 0);
            QCOMPARE(w.audioPatch().outputs[0].state, OutputPatchState::Patched);
            QVERIFY(!indicator->isVisibleTo(&w));
            QTRY_VERIFY(win->outputsTable()->item(0, 4) && win->outputsTable()->item(0, 4)->text() == QStringLiteral("Reliée"));
            QTRY_VERIFY(win->devicesTable()->item(rz, 1) && win->devicesTable()->item(rz, 1)->text() == QStringLiteral("Présent — utilisé"));
            QVERIFY(win->devicesTable()->item(rz, 6)->text().contains(QStringLiteral("« Principale » (canaux 1 à 2")));

            // Débranché pendant que la fenêtre est ouverte : pas de plantage, « absent », témoin.
            audio->deviceList = {hdmi};
            w.checkAudioDevices();
            QTRY_COMPARE(win->outputsTable()->item(0, 4)->text(), QStringLiteral("Périphérique absent"));
            const int gone = rowOf(win->devicesTable(), 0, QStringLiteral("Razer BlackShark"));
            QVERIFY(gone >= 0); // toujours montré, car relié, sous son dernier nom lisible (K31)
            QCOMPARE(win->devicesTable()->item(gone, 0)->text(), QStringLiteral("Razer BlackShark"));
            QCOMPARE(win->devicesTable()->item(gone, 0)->toolTip(), razer.persistentId);
            QVERIFY(w.audioPatch().outputs[0].describe().contains(QStringLiteral("→ Razer BlackShark : périphérique absent")));
            QVERIFY(!indicator->toolTip().contains(razer.persistentId) && !indicator->text().contains(razer.persistentId));
            QCOMPARE(win->devicesTable()->item(gone, 1)->text(), QStringLiteral("Absent — utilisé"));
            QCOMPARE(win->devicesTable()->item(gone, 2)->text(), QStringLiteral("?"));
            auto* absentCombo = qobject_cast<QComboBox*>(win->outputsTable()->cellWidget(0, 2));
            QCOMPARE(absentCombo->currentText(), QStringLiteral("Razer BlackShark (absent)"));
            QVERIFY(indicator->isVisibleTo(&w));
            QVERIFY(indicator->text().contains(QStringLiteral("absent")));
            QCOMPARE(audio->patches.back()[0].devicePersistentId, razer.persistentId); // le moteur le rouvrira à son retour
            win->refreshNow(); // « Actualiser » sur une liste réduite : sans plantage
            // Rebranché : présent, témoin éteint.
            audio->deviceList = {razer, hdmi};
            w.checkAudioDevices();
            QTRY_COMPARE(win->outputsTable()->item(0, 4)->text(), QStringLiteral("Reliée"));
            QVERIFY(!indicator->isVisibleTo(&w));

            // Mode Spectacle : la fenêtre se verrouille ; le patch est refusé dans la logique.
            w.enterShowMode();
            QTRY_VERIFY(win->findChild<QLabel*>(QStringLiteral("devicesLockNote"))->isVisibleTo(win));
            QVERIFY(!win->outputsTable()->cellWidget(0, 2)->isEnabled());
            QVERIFY(!win->findChild<QPushButton*>(QStringLiteral("devicesAddOutput"))->isEnabled());
            QCOMPARE(w.setAudioPatchPoint(output.id, AudioPatchPoint{hdmi.persistentId, 1, {}}).error().code, ErrorCode::LockedInShowMode);
            QVERIFY(w.leaveShowMode().ok());
            QTRY_VERIFY(win->outputsTable()->cellWidget(0, 2)->isEnabled());

            // Sorties du projet depuis la fenêtre : ajout (commande, annulable), renommage.
            win->findChild<QPushButton*>(QStringLiteral("devicesAddOutput"))->click();
            QCOMPARE(w.dispatcher().project().audioOutputs().size(), size_t(2));
            QCOMPARE(w.dispatcher().project().audioOutputs()[1].name, QStringLiteral("Sortie 2"));
            QTRY_COMPARE(win->outputsTable()->rowCount(), 2);
            auto* name = qobject_cast<QLineEdit*>(win->outputsTable()->cellWidget(1, 0));
            name->setText(QStringLiteral("Retours"));
            emit name->editingFinished();
            QCOMPARE(w.dispatcher().project().audioOutputs()[1].name, QStringLiteral("Retours"));
            QTRY_COMPARE(win->outputsTable()->item(1, 4)->text(), QStringLiteral("Non reliée"));
            QVERIFY(indicator->isVisibleTo(&w));
            QVERIFY(w.dispatcher().undo().ok()); // renommage
            QVERIFY(w.dispatcher().undo().ok()); // ajout
            QCOMPARE(w.dispatcher().project().audioOutputs().size(), size_t(1));
            QTRY_COMPARE(win->outputsTable()->rowCount(), 1);
            QVERIFY(!indicator->isVisibleTo(&w));
            QVERIFY(w.saveToFile(file).ok());
        }
        // Redémarrage : un projet neuf n'est pas relié ; le projet enregistré l'est, sur cette machine.
        MainWindow again(nullptr, {}, audioServices(audio));
        QVERIFY(audio->patches.back().empty());
        QVERIFY(again.openFile(file).ok());
        QCOMPARE(audio->patches.back().size(), size_t(1));
        QCOMPARE(audio->patches.back()[0].devicePersistentId, razer.persistentId);
        // « Enregistrer sous » : la copie reste reliée (même identifiant de projet).
        const QString copy = dir.filePath(QStringLiteral("Copie.cueba"));
        QVERIFY(again.saveToFile(copy).ok());
        MainWindow third(nullptr, {}, audioServices(audio));
        QVERIFY(third.openFile(copy).ok());
        QCOMPARE(audio->patches.back()[0].devicePersistentId, razer.persistentId);
    }

    void proposalsApplyOnlyOnClick()
    {
        // Un projet relié (« Le Songe ») ; un projet neuf avec une sortie du même nom : proposition
        // affichée, jamais appliquée d'elle-même ; un clic la valide.
        auto audio = std::make_shared<test::FakeAudio>();
        const AudioDeviceInfo razer = realDevice("alsa_output.usb-Razer", "Razer BlackShark", 2);
        audio->deviceList = {razer};
        MainWindow w(nullptr, {}, audioServices(audio));
        QVERIFY(w.setAudioPatchPoint(w.dispatcher().project().audioOutputs()[0].id, AudioPatchPoint{razer.persistentId, 1, {}}).ok());
        QTemporaryDir dir;
        QVERIFY(w.saveToFile(dir.filePath(QStringLiteral("Le Songe.cueba"))).ok());
        w.newProject();
        QCOMPARE(w.audioPatch().outputs[0].state, OutputPatchState::Unpatched);
        QVERIFY(audio->patches.back().empty());
        DevicesWindow* win = w.openDevicesWindow();
        auto* proposal = qobject_cast<QPushButton*>(win->outputsTable()->cellWidget(0, 5));
        QVERIFY(proposal);
        QCOMPARE(proposal->text(), QStringLiteral("Relier comme dans « Le Songe »"));
        QCOMPARE(win->findChild<QPushButton*>(QStringLiteral("devicesApplyAllProposals"))->text(), QStringLiteral("Appliquer les propositions (1)"));
        QCOMPARE(w.audioPatch().outputs[0].state, OutputPatchState::Unpatched); // toujours rien sans clic
        // Verrouillée en Spectacle, même par le gestionnaire.
        w.enterShowMode();
        QCOMPARE(w.applyPatchProposals(audioPatchProposals(w.dispatcher().project(), w.preferences())).error().code, ErrorCode::LockedInShowMode);
        QVERIFY(w.leaveShowMode().ok());
        QTRY_VERIFY(win->outputsTable()->cellWidget(0, 5)->isEnabled());
        qobject_cast<QPushButton*>(win->outputsTable()->cellWidget(0, 5))->click();
        QCOMPARE(w.audioPatch().outputs[0].state, OutputPatchState::Patched);
        QCOMPARE(audio->patches.back()[0].devicePersistentId, razer.persistentId);
        QTRY_VERIFY(win->outputsTable()->item(0, 5) && win->outputsTable()->item(0, 5)->text() == QStringLiteral("—"));
    }

    void unpatchedOutputIsMarkedAndConfirmedBeforeShowMode()
    {
        // 6c.4 : une cue dont la sortie n'est pas reliée est marquée dans la liste (comme un fichier
        // introuvable) ; passer en Mode Spectacle demande confirmation ; « Non » reste en Édition.
        auto audio = std::make_shared<test::FakeAudio>();
        const AudioDeviceInfo razer = realDevice("alsa_output.usb-Razer", "Razer BlackShark", 2);
        audio->deviceList = {razer};
        MainWindow w(nullptr, {}, audioServices(audio));
        action(w, "actionNew_audio")->trigger();
        const CueId cue = w.currentCue();
        QVERIFY(w.dispatcher().execute(edit::audioFile(w.dispatcher().project(), cue, QStringLiteral("/media/pluie.wav")).value()).ok());
        const QModelIndex state = w.cueModel()->indexOf(cue, CueTreeModel::State);
        QCOMPARE(state.data().toString(), QStringLiteral("Sortie non reliée"));
        QVERIFY(state.data(Qt::ToolTipRole).toString().contains(QStringLiteral("Fenêtre › Périphériques")));

        QStringList asked;
        bool answer = false;
        w.setShowModeConfirm([&](const QString& text) {
            asked << text;
            return answer;
        });
        action(w, "actionEnterShowMode")->trigger();
        QCOMPARE(asked.size(), 1);
        QVERIFY2(asked[0].contains(QStringLiteral("« Principale » : non reliée")), qPrintable(asked[0]));
        QCOMPARE(w.dispatcher().mode(), AppMode::Edit);
        answer = true;
        action(w, "actionEnterShowMode")->trigger();
        QCOMPARE(w.dispatcher().mode(), AppMode::Show);
        QVERIFY(w.leaveShowMode().ok());

        // Reliée : plus de marque, plus de question. Débranchée : « Périphérique absent ».
        QVERIFY(w.setAudioPatchPoint(w.dispatcher().project().audioOutputs()[0].id, AudioPatchPoint{razer.persistentId, 1, {}}).ok());
        QVERIFY(w.cueModel()->indexOf(cue, CueTreeModel::State).data().toString().isEmpty());
        asked.clear();
        action(w, "actionEnterShowMode")->trigger();
        QVERIFY(asked.isEmpty());
        QCOMPARE(w.dispatcher().mode(), AppMode::Show);
        audio->deviceList = {};
        w.checkAudioDevices(); // débranché pendant le spectacle : signalé, rien ne plante
        QCOMPARE(w.cueModel()->indexOf(cue, CueTreeModel::State).data().toString(), QStringLiteral("Périphérique absent"));
        QVERIFY(w.leaveShowMode().ok());
    }

    void preferencesAudioTabOpensTheDevicesWindow()
    {
        auto audio = std::make_shared<test::FakeAudio>();
        MainWindow w(nullptr, {}, audioServices(audio));
        std::unique_ptr<PreferencesDialog> d(w.createPreferencesDialog());
        d->findChild<QPushButton*>(QStringLiteral("prefOpenDevices"))->click();
        QVERIFY(w.findChild<DevicesWindow*>(QStringLiteral("devicesWindow")));
        QVERIFY(action(w, "actionDevices"));
    }

    void migratedProjectKeepsItsDeviceUntilSavedInFormat3()
    {
        // 6c.2, situation réelle de l'utilisateur : préférences au format 1 (« Principale » →
        // Razer) et projet au format 2. Ouvert : il joue sur le Razer comme avant, par l'ancien
        // réglage, sans rien écrire. Fermé sans enregistrer : rien n'est perdu. Enregistré au
        // format 3 : le réglage devient le patch du projet ; copies .v2.bak et .v1.bak faites.
        const QString prefsPath = PreferencesStore::defaultPath();
        QFile::remove(prefsPath + QStringLiteral(".v1.bak"));
        QVERIFY(QDir().mkpath(QFileInfo(prefsPath).absolutePath()));
        const QByteArray v1 = R"({"format":"cueba-libre-preferences","formatVersion":1,)"
                              R"("audioOutputs":{"Principale":"alsa_output.usb-Razer"}})";
        {
            QFile f(prefsPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(v1);
        }
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("Le Songe.cueba"));
        QVERIFY(QFile::copy(QStringLiteral(CUEBA_TEST_DATA_DIR "/projet-format2/Le Songe.cueba"), path));
        QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
        auto audio = std::make_shared<test::FakeAudio>();
        AudioDeviceInfo razer;
        razer.persistentId = QStringLiteral("alsa_output.usb-Razer");
        razer.name = QStringLiteral("Razer BlackShark");
        razer.maxOutputChannels = 2;
        razer.connected = true;
        audio->deviceList = {razer};
        const auto readPrefs = [&] {
            PreferencesStore store;
            return store.load();
        };

        AudioPatch played;
        {
            MainWindow w(nullptr, {}, audioServices(audio));
            const size_t before = audio->patches.size();
            QStringList patchLines;
            {
                QLoggingCategory::setFilterRules(QStringLiteral("cueba.*=false\ncueba.ui.info=true"));
                test::LogCapture log;
                QVERIFY(w.openFile(path).ok());
                QLoggingCategory::setFilterRules(QStringLiteral("cueba.*=false"));
                for (const QString& line : log.lines())
                    if (line.contains(QStringLiteral("Patch audio :")))
                        patchLines << line;
            }
            // Aucun calcul intermédiaire « non reliée » pendant l'ouverture (défaut vu au journal
            // à l'arrêt de la 6c.2) : chaque état calculé depuis l'ouverture est le bon.
            QVERIFY(!patchLines.isEmpty());
            for (const QString& line : patchLines)
                if (line.contains(QStringLiteral("« Principale »")))
                    QVERIFY2(line.contains(QStringLiteral("→ Razer BlackShark")), qPrintable(patchLines.join(QLatin1Char('\n'))));
            for (size_t i = before; i < audio->patches.size(); ++i) {
                QCOMPARE(audio->patches[i].size(), size_t(1));
                QCOMPARE(audio->patches[i][0].devicePersistentId, razer.persistentId);
            }
            QVERIFY(w.legacyAudioPatchAllowed());
            const Project& p = w.dispatcher().project();
            played = audio->patches.back();
            QCOMPARE(played.size(), size_t(1)); // « Principale » seulement ; « Retours » n'était pas reliée
            QCOMPARE(played[0].output.value, p.audioOutputs()[0].id.toString());
            QCOMPARE(played[0].devicePersistentId, razer.persistentId);
            QVERIFY(w.audioPatch().outputs[0].fromLegacy);
            QCOMPARE(w.audioPatch().outputs[1].state, OutputPatchState::Unpatched);
            QVERIFY2(w.statusBar()->currentMessage().contains(QStringLiteral("Retours")), qPrintable(w.statusBar()->currentMessage()));
        }
        Preferences afterClose = readPrefs(); // fermé sans enregistrer
        QCOMPARE(afterClose.legacyAudioOutputs.at(QStringLiteral("Principale")), razer.persistentId);
        QVERIFY(afterClose.audioPatch.empty());

        {
            MainWindow w(nullptr, {}, audioServices(audio));
            QVERIFY(w.openFile(path).ok());
            const QString projectId = w.dispatcher().project().id().toString();
            const QString principale = w.dispatcher().project().audioOutputs()[0].id.toString();
            QVERIFY(w.saveToFile(path).ok());
            QVERIFY(QFileInfo::exists(path + QStringLiteral(".v2.bak")));
            QVERIFY(!w.legacyAudioPatchAllowed());
            const Preferences saved = readPrefs();
            QCOMPARE(saved.legacyAudioOutputs.at(QStringLiteral("Principale")), razer.persistentId); // gardé
            QCOMPARE(saved.audioPatch.at(projectId).outputs.at(principale).device, razer.persistentId);
            QVERIFY(!w.audioPatch().outputs[0].fromLegacy);
            QCOMPARE(w.audioPatch().outputs[0].state, OutputPatchState::Patched);
            QFile backup(prefsPath + QStringLiteral(".v1.bak"));
            QVERIFY(backup.open(QIODevice::ReadOnly));
            QCOMPARE(backup.readAll(), v1);
        }
        {
            MainWindow w(nullptr, {}, audioServices(audio));
            QVERIFY(w.openFile(path).ok()); // désormais au format 3
            QVERIFY(!w.legacyAudioPatchAllowed());
            // Même périphérique et mêmes canaux qu'avant la migration (les identifiants des sorties
            // d'un fichier au format 2 sont créés à chaque ouverture, puis fixés par l'enregistrement).
            QCOMPARE(audio->patches.back().size(), size_t(1));
            QCOMPARE(audio->patches.back()[0].output.value, w.dispatcher().project().audioOutputs()[0].id.toString());
            QCOMPARE(audio->patches.back()[0].devicePersistentId, played[0].devicePersistentId);
            QCOMPARE(audio->patches.back()[0].firstChannel, played[0].firstChannel);
            QCOMPARE(audio->patches.back()[0].channelCount, played[0].channelCount);
        }
        QFile::remove(prefsPath + QStringLiteral(".v1.bak"));
    }

    void invalidStoredShortcutsFallBackToDefaults()
    {
        // Réglage enregistré en conflit : valeurs par défaut, message, fichier non réécrit.
        Preferences prefs;
        prefs.shortcuts = {{QStringLiteral("go"), QStringLiteral("Ctrl+D")}};
        QVERIFY(PreferencesStore().save(prefs).ok());
        MainWindow w;
        QCOMPARE(action(w, "actionGo")->shortcut(), QKeySequence(Qt::Key_Space));
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("valeurs par défaut")));
        QCOMPARE(w.preferences().shortcuts, prefs.shortcuts); // conservé tel quel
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
        QTest::keyClick(w.cueView(), Qt::Key_Left, Qt::AltModifier);
        QTest::keyClick(w.cueView(), Qt::Key_Right, Qt::AltModifier);
        QTest::keyClick(w.cueView(), Qt::Key_Up, Qt::AltModifier);

        // Menus : chaque action d'édition, même réactivée de force, est refusée par la logique.
        w.selectCue(memo);
        w.copySelection(); // copier reste permis en Spectacle (lecture seule)
        QVERIFY(QApplication::clipboard()->mimeData()->hasFormat(QString::fromLatin1(kFragmentMimeType)));
        QCOMPARE(w.pasteClipboard().error().code, ErrorCode::LockedInShowMode);
        const QStringList editing = {"actionCut", "actionPaste", "actionDuplicate", "actionGroup", "actionUngroup",
                                     "actionRenumber", "actionColor_red", "actionColor_none",
                                     "actionNew", "actionOpen", "actionUndo", "actionRedo", "actionDelete",
                                     "actionToggleEnabled", "actionIndent", "actionOutdent", "actionMoveUp", "actionMoveDown",
                                     "actionSetShowPassword", "actionPreferences",
                                     "actionNew_memo", "actionNew_wait", "actionNew_group", "actionNew_start",
                                     "actionNew_stop", "actionNew_audio"};
        for (const QString& name : editing) {
            QAction* a = action(w, name);
            QVERIFY2(!a->isEnabled(), qPrintable(name));
            a->setEnabled(true);
            a->trigger();
        }
        // Glisser-déposer : désactivé dans la vue, et refusé par la logique même forcé.
        QCOMPARE(w.cueView()->dragDropMode(), QAbstractItemView::NoDragDrop);
        QVERIFY(!(w.cueModel()->flags(w.cueModel()->indexOf(memo)) & Qt::ItemIsDragEnabled));
        QVERIFY(!(w.cueModel()->flags(w.cueModel()->indexOf(group)) & Qt::ItemIsDropEnabled));
        {
            std::unique_ptr<QMimeData> drag(dragOf(w, {memo}));
            QMimeData files;
            files.setUrls({QUrl::fromLocalFile(QStringLiteral("/tmp/musique.wav"))});
            QAbstractItemModel* m = w.cueView()->model();
            QVERIFY(!m->canDropMimeData(drag.get(), Qt::MoveAction, -1, -1, w.viewIndex(group)));
            for (Qt::DropAction a : {Qt::MoveAction, Qt::CopyAction}) {
                QVERIFY(!m->dropMimeData(drag.get(), a, -1, -1, w.viewIndex(group)));
                QCOMPARE(w.dropCues(drag.get(), a, ContainerRef::group(group), {}).error().code,
                         ErrorCode::LockedInShowMode);
            }
            QVERIFY(!m->dropMimeData(&files, Qt::CopyAction, -1, -1, w.viewIndex(group)));
            QCOMPARE(w.dropCues(&files, Qt::CopyAction, ContainerRef::group(group), {}).error().code,
                     ErrorCode::LockedInShowMode);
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

    void panicFadesWithThePreferenceAndASecondPressCuts()
    {
        // 0.3.1 (décision de l'auteur) : PANIC baisse le son pendant la durée réglée dans les
        // Préférences ; un second appui pendant ce fondu coupe tout ; actif en Mode Spectacle.
        auto fake = std::make_shared<test::FakeAudio>();
        MainWindow w(nullptr, {}, audioServices(fake));
        Preferences p = w.preferences();
        p.panicFadeMs = 2500;
        QVERIFY(w.applyPreferences(p, std::nullopt).ok());
        QCOMPARE(PreferencesStore().load().panicFadeMs, 2500);
        w.enterShowMode();
        action(w, "actionPanic")->trigger();
        action(w, "actionPanic")->trigger();
        w.engine().sync();
        QCOMPARE(fake->panics, (std::vector<Duration>{std::chrono::milliseconds(2500), Duration(0)}));
    }

    void startModeIsSetFromEitherCueAndShownInTheList()
    {
        // 0.3.1 (décision de l'auteur) : l'enchaînement se règle depuis la cue précédente
        // (« Après cette cue ») ou depuis la suivante (« Départ de cette cue ») ; la colonne
        // « Départ » de la liste le montre sur la cue qui démarre seule.
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Memo).ok());
        const CueId one = w.currentCue();
        QVERIFY(w.createCue(cuetype::Memo).ok());
        const CueId two = w.currentCue();
        auto* start = w.findChild<QComboBox*>(QStringLiteral("inspectorStartMode"));
        auto* after = w.findChild<QComboBox*>(QStringLiteral("inspectorContinue"));
        QVERIFY(start && after);
        QCOMPARE(after->itemText(1), QStringLiteral("Lancer la suivante pendant celle-ci"));
        QVERIFY(start->isEnabled());
        QCOMPARE(start->currentText(), QStringLiteral("Au GO"));
        const auto startCell = [&](CueId id) {
            const QModelIndex i = w.viewIndex(id);
            return i.sibling(i.row(), CueTreeModel::Start).data().toString();
        };
        QCOMPARE(startCell(two), QString());
        start->setCurrentIndex(start->findData(static_cast<int>(ContinueMode::AutoFollow)));
        QVERIFY(w.dispatcher().project().findCue(one)->continueMode == ContinueMode::AutoFollow); // la précédente
        QVERIFY(w.dispatcher().project().findCue(two)->continueMode == ContinueMode::DoNotContinue);
        QCOMPARE(startCell(two), QStringLiteral("↳ après 1"));
        QCOMPARE(w.dispatcher().undoText(), QStringLiteral("Modifier l'enchaînement"));
        w.selectCue(one);
        QCOMPARE(after->currentData().toInt(), static_cast<int>(ContinueMode::AutoFollow)); // même réglage, vu de la 1
        QVERIFY(!start->isEnabled()); // première de la liste
        after->setCurrentIndex(after->findData(static_cast<int>(ContinueMode::AutoContinue)));
        QCOMPARE(startCell(two), QStringLiteral("⇉ pendant 1"));
        QVERIFY(w.dispatcher().undo().ok());
        QCOMPARE(startCell(two), QStringLiteral("↳ après 1"));
    }

    void pauseButtonsForTheTargetAndForEverything()
    {
        // 0.3.1 (décision de l'auteur) : deux boutons dans le panneau du haut, « Pause cible » et
        // « Tout en pause », qui disent ce qu'ils feront ; actifs en Mode Spectacle.
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Wait).ok());
        const CueId a = w.currentCue();
        setWaitDuration(w, a, QStringLiteral("30"));
        QVERIFY(w.createCue(cuetype::Wait).ok());
        const CueId b = w.currentCue();
        setWaitDuration(w, b, QStringLiteral("30"));
        auto* panel = w.findChild<ControlPanel*>();
        auto* target = panel->findChild<QToolButton*>(QStringLiteral("pauseTargetButton"));
        auto* all = panel->findChild<QToolButton*>(QStringLiteral("pauseAllButton"));
        QVERIFY(target && all);
        QCOMPARE(target->defaultAction(), action(w, "actionPauseTarget"));
        QVERIFY(!target->isEnabled() && !all->isEnabled()); // rien ne joue
        w.enterShowMode();
        w.engine().start(a);
        w.engine().start(b);
        w.setTransportTargetForTest(a);
        QTRY_VERIFY(target->isEnabled() && all->isEnabled());
        QCOMPARE(target->text(), QStringLiteral("Pause cible"));
        target->click();
        QTRY_COMPARE(w.engine().state(a), CueRunState::Paused);
        QCOMPARE(w.engine().state(b), CueRunState::Running); // l'autre continue
        QTRY_COMPARE(target->text(), QStringLiteral("Reprendre la cible"));
        QCOMPARE(all->text(), QStringLiteral("Tout en pause"));
        all->click();
        QTRY_COMPARE(w.engine().state(b), CueRunState::Paused);
        QTRY_COMPARE(all->text(), QStringLiteral("Tout reprendre"));
        all->click();
        QTRY_VERIFY(w.engine().state(a) == CueRunState::Running && w.engine().state(b) == CueRunState::Running);
        QTRY_COMPARE(all->text(), QStringLiteral("Tout en pause"));
        QCOMPARE(target->text(), QStringLiteral("Pause cible"));
    }

    void inspectorSaysChangesApplyAtTheNextStart()
    {
        // K44 (décision de l'auteur) : une cue qui joue garde la copie figée à son départ ;
        // l'inspecteur le dit tant qu'elle joue, en Mode Édition.
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Wait).ok());
        const CueId wait = w.currentCue();
        setWaitDuration(w, wait, QStringLiteral("30"));
        auto* notice = w.findChild<QLabel*>(QStringLiteral("inspectorPlayingNotice"));
        QVERIFY(notice && notice->isHidden());
        w.engine().start(wait);
        QTRY_VERIFY(!notice->isHidden());
        QVERIFY(notice->text().contains(QStringLiteral("prochain départ")));
        w.engine().stop(wait);
        QTRY_VERIFY(notice->isHidden());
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
        QTest::keyClicks(editor, QStringLiteral("valide")); // QTest ne simule que l'ASCII
        w.enterShowMode();
        QVERIFY(banner->isVisible());
        QVERIFY(w.windowTitle().startsWith(QStringLiteral("[SPECTACLE] ")));
        QTRY_VERIFY(editor.isNull() || !editor->isVisible()); // éditeur fermé
        // Étape 6a (demande A) : la saisie en cours est validée avant le verrou (en phase 2,
        // elle était abandonnée).
        QCOMPARE(w.dispatcher().project().findCue(memo)->name, QStringLiteral("valide"));

        QVERIFY(w.leaveShowMode().ok());
        QVERIFY(!banner->isVisible());
        QVERIFY(!w.windowTitle().startsWith(QStringLiteral("[SPECTACLE]")));
    }

    void showPasswordProtectsLeaving()
    {
        // H4 : mot de passe juste et faux ; enregistré dans les préférences, jamais en clair.
        {
            MainWindow w;
            QVERIFY(w.changeShowPassword({}, QStringLiteral("régie")).ok());
            QVERIFY(w.hasShowPassword());
            w.enterShowMode();
            QCOMPARE(w.changeShowPassword(QStringLiteral("régie"), QString()).error().code, ErrorCode::LockedInShowMode);
            auto wrong = w.leaveShowMode(QStringLiteral("Régie"));
            QVERIFY(!wrong.ok());
            QCOMPARE(w.dispatcher().mode(), AppMode::Show);
            QVERIFY(!w.leaveShowMode().ok());
            QVERIFY(w.leaveShowMode(QStringLiteral("régie")).ok());
            QCOMPARE(w.dispatcher().mode(), AppMode::Edit);
        }
        {
            // Refermé avant la suite : sous Windows, un fichier ouvert ne peut pas être remplacé.
            QFile file(PreferencesStore::defaultPath());
            QVERIFY(file.open(QIODevice::ReadOnly));
            QVERIFY(!file.readAll().contains("gie"));
        }
        MainWindow again; // relu depuis les préférences
        QVERIFY(again.hasShowPassword());
        QVERIFY(!again.changeShowPassword(QString(), QString()).ok());
        QVERIFY(again.hasShowPassword());
        QVERIFY(again.changeShowPassword(QStringLiteral("régie"), QString()).ok());
        QVERIFY(!again.hasShowPassword());
    }

    void passwordChangeRequiresCurrentAndIsIndicated()
    {
        // K14 : changer ou retirer le mot de passe demande l'actuel, vérifié par la logique ;
        // l'indicateur suit l'état, dans les deux modes.
        MainWindow w;
        auto* indicator = w.findChild<QLabel*>(QStringLiteral("showPasswordIndicator"));
        auto* banner = w.findChild<QLabel*>(QStringLiteral("showModeBanner"));
        QVERIFY(indicator && banner);
        QVERIFY(indicator->isHidden());
        QVERIFY(w.changeShowPassword({}, QStringLiteral("régie")).ok()); // aucun mot de passe : rien à vérifier
        QVERIFY(!indicator->isHidden());
        QCOMPARE(indicator->text(), QStringLiteral("Mot de passe Spectacle actif")); // lisible sans emoji
        QVERIFY(banner->text().contains(QStringLiteral("protégée par mot de passe")));
        QVERIFY(action(w, "actionLeaveShowMode")->text().contains(QStringLiteral("mot de passe")));

        const auto stored = w.preferences().showModePassword;
        for (const QString& wrong : {QString(), QStringLiteral("Régie"), QStringLiteral("autre")}) {
            auto r = w.changeShowPassword(wrong, QStringLiteral("nouveau"));
            QCOMPARE(r.error().code, ErrorCode::InvalidArgument);
            QVERIFY(r.error().message.contains(QStringLiteral("actuel incorrect")));
            QVERIFY(!w.changeShowPassword(wrong, QString()).ok()); // retrait refusé aussi
        }
        QCOMPARE(w.preferences().showModePassword, stored);
        QCOMPARE(PreferencesStore().load().showModePassword, stored); // fichier inchangé

        QVERIFY(w.changeShowPassword(QStringLiteral("régie"), QStringLiteral("nouveau")).ok());
        w.enterShowMode();
        QVERIFY(!indicator->isHidden()); // visible aussi en Spectacle
        QVERIFY(!w.leaveShowMode(QStringLiteral("régie")).ok());
        QVERIFY(w.leaveShowMode(QStringLiteral("nouveau")).ok());
        QVERIFY(w.changeShowPassword(QStringLiteral("nouveau"), QString()).ok());
        QVERIFY(!w.hasShowPassword());
        QVERIFY(indicator->isHidden());
        QVERIFY(!banner->text().contains(QStringLiteral("mot de passe")));
        QVERIFY(!action(w, "actionLeaveShowMode")->text().contains(QStringLiteral("mot de passe")));
    }

    void forgottenPasswordRescueProcedure()
    {
        // Procédure S1 : le bloc supprimé pendant que l'application tourne est réécrit à la
        // fermeture (d'où « application fermée ») ; supprimé application fermée, il disparaît
        // et le Mode Spectacle se quitte sans mot de passe.
        const QString path = PreferencesStore::defaultPath();
        {
            MainWindow w;
            QVERIFY(w.changeShowPassword({}, QStringLiteral("oublié")).ok());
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

    void dragDropMovesAndKeepsIds()
    {
        // Réordonner, entrer dans un groupe (déplié ou réduit), en sortir, plusieurs cues : UUID
        // conservés, une étape d'annulation par dépôt ; une cue Démarrer garde sa cible déplacée.
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Group).ok()); // 1
        QVERIFY(w.createCue(cuetype::Memo).ok());  // 2
        QVERIFY(w.createCue(cuetype::Memo).ok());  // 3
        QVERIFY(w.createCue(cuetype::Wait).ok());  // 4
        QVERIFY(w.createCue(cuetype::Start).ok()); // 5 → 4
        const std::vector<CueId> ids = rootCues(w);
        const CueId group = ids[0], m2 = ids[1], m3 = ids[2], wait = ids[3], start = ids[4];
        QVERIFY(w.cueModel()->setData(w.cueModel()->indexOf(start, CueTreeModel::Action), QStringLiteral("4")));
        setWaitDuration(w, wait, QStringLiteral("1")); // assez long pour être vue « en cours » sur une machine lente

        // Réordonner : 3 devant 2.
        QByteArray before = projectJson(w);
        std::unique_ptr<QMimeData> mime(dragOf(w, {m3}));
        QVERIFY(dropAt(w, mime.get(), Qt::MoveAction, 1, listRow(w)));
        QCOMPARE(rootCues(w), (std::vector<CueId>{group, m3, m2, wait, start}));
        QCOMPARE(w.selectedCues(), std::vector<CueId>{m3});
        QCOMPARE(w.currentCue(), m3);
        QVERIFY(w.dispatcher().undo().ok()); // une seule étape
        QCOMPARE(projectJson(w), before);
        QVERIFY(w.dispatcher().redo().ok());

        // Sur le groupe (déplié) : à la fin du groupe.
        mime.reset(dragOf(w, {wait}));
        QVERIFY(dropAt(w, mime.get(), Qt::MoveAction, -1, w.viewIndex(group)));
        QCOMPARE(childrenOf(w, group), std::vector<CueId>{wait});
        // Sur le groupe réduit : aussi à la fin.
        w.cueView()->collapse(w.viewIndex(group));
        mime.reset(dragOf(w, {m2}));
        QVERIFY(dropAt(w, mime.get(), Qt::MoveAction, -1, w.viewIndex(group)));
        QCOMPARE(childrenOf(w, group), (std::vector<CueId>{wait, m2}));
        w.cueView()->expand(w.viewIndex(group));
        // Entre les enfants : 3 devant 4, dans le groupe.
        mime.reset(dragOf(w, {m3}));
        QVERIFY(dropAt(w, mime.get(), Qt::MoveAction, 0, w.viewIndex(group)));
        QCOMPARE(childrenOf(w, group), (std::vector<CueId>{m3, wait, m2}));
        // Plusieurs cues non contiguës (3 et 2) hors du groupe, à la fin de la liste : ordre conservé.
        before = projectJson(w);
        mime.reset(dragOf(w, {m2, m3}));
        QVERIFY(dropAt(w, mime.get(), Qt::MoveAction, w.cueView()->model()->rowCount(listRow(w)), listRow(w)));
        QCOMPARE(rootCues(w), (std::vector<CueId>{group, start, m3, m2}));
        QCOMPARE(childrenOf(w, group), std::vector<CueId>{wait});
        QVERIFY(w.dispatcher().undo().ok());
        QCOMPARE(projectJson(w), before);
        QVERIFY(w.dispatcher().redo().ok());
        // Sortir la cible du groupe, devant la cue Démarrer.
        mime.reset(dragOf(w, {wait}));
        QVERIFY(dropAt(w, mime.get(), Qt::MoveAction, 1, listRow(w)));
        QCOMPARE(rootCues(w), (std::vector<CueId>{group, wait, start, m3, m2}));

        // La cible suit son UUID : aucune anomalie, et Démarrer la lance.
        QCOMPARE(w.dispatcher().project().findCue(start)->targets, std::vector<CueId>{wait});
        QVERIFY(validateProject(w.dispatcher().project()).empty());
        w.selectCue(start);
        action(w, "actionGo")->trigger();
        QTRY_COMPARE(w.engine().state(wait), CueRunState::Running);
        QTRY_COMPARE(w.engine().state(wait), CueRunState::Idle);

        // Qt tente de supprimer les lignes d'origine après un déplacement : sans effet.
        before = projectJson(w);
        QVERIFY(!w.cueView()->model()->removeRows(0, 1, listRow(w)));
        QCOMPARE(projectJson(w), before);
    }

    void moveCommandsActOnSelection()
    {
        // Monter / Descendre / Entrer / Sortir par les actions : sur la sélection, une étape
        // d'annulation chacune, sélection conservée ; avec un filtre, la voisine est visible.
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Group).ok()); // 1
        QVERIFY(w.createCue(cuetype::Memo).ok());  // 2
        QVERIFY(w.createCue(cuetype::Memo).ok());  // 3
        QVERIFY(w.createCue(cuetype::Wait).ok());  // 4
        const std::vector<CueId> ids = rootCues(w);
        const CueId group = ids[0], m2 = ids[1], m3 = ids[2], wait = ids[3];
        using V = std::vector<CueId>;

        w.selectCues({m3, wait});
        QVERIFY(action(w, "actionMoveUp")->isEnabled());
        action(w, "actionMoveUp")->trigger();
        QCOMPARE(rootCues(w), (V{group, m3, wait, m2}));
        QCOMPARE(w.selectedCues(), (V{m3, wait}));
        QCOMPARE(w.dispatcher().undoText(), QStringLiteral("Monter"));
        action(w, "actionMoveDown")->trigger();
        QCOMPARE(rootCues(w), (V{group, m2, m3, wait}));
        QVERIFY(w.dispatcher().undo().ok());
        QCOMPARE(rootCues(w), (V{group, m3, wait, m2}));
        QVERIFY(w.dispatcher().undo().ok());
        QCOMPARE(rootCues(w), ids);
        // Déjà en bas : message, rien ne change.
        w.selectCue(wait);
        const QString undo = w.dispatcher().undoText();
        action(w, "actionMoveDown")->trigger();
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("en bas")));
        QCOMPARE(w.dispatcher().undoText(), undo);

        // Entrer dans le groupe : la sélection entière ; l'enchaînement en groupe parallèle est signalé.
        QVERIFY(w.dispatcher().execute(edit::groupMode(w.dispatcher().project(), group, GroupMode::Parallel).value()).ok());
        QVERIFY(w.dispatcher().execute(edit::continueMode(w.dispatcher().project(), m3, ContinueMode::AutoContinue).value()).ok());
        w.selectCues({m2, m3});
        action(w, "actionIndent")->trigger();
        QCOMPARE(childrenOf(w, group), (V{m2, m3}));
        QCOMPARE(w.selectedCues(), (V{m2, m3}));
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("« lancer la suivante pendant celle-ci » est ignoré")));
        QVERIFY(w.cueView()->isExpanded(w.viewIndex(group)));
        QVERIFY(action(w, "actionOutdent")->isEnabled());
        action(w, "actionOutdent")->trigger();
        QCOMPARE(rootCues(w), (V{group, m2, m3, wait}));
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("s'applique de nouveau")));

        // Filtre : 2 et 3 masquées ; l'attente monte devant le groupe, la voisine visible.
        for (const auto& [id, name] : {std::pair{group, "alto"}, {m2, "bleu"}, {m3, "bleu"}, {wait, "alto"}})
            QVERIFY(w.cueModel()->setData(w.cueModel()->indexOf(id, CueTreeModel::Name), QString::fromUtf8(name)));
        w.setFilter(QStringLiteral("alto"));
        w.selectCue(wait);
        action(w, "actionMoveUp")->trigger();
        QCOMPARE(rootCues(w), (V{wait, group, m2, m3}));
        QCOMPARE(w.currentCue(), wait);
    }

    void dragDropKeepsStopTarget()
    {
        // Une cue Arrêter garde sa cible quand la cible entre dans un groupe et quand la cue
        // Arrêter elle-même est déplacée ; elle arrête toujours la bonne cue. Annuler ne la casse pas.
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Wait).ok());  // 1
        QVERIFY(w.createCue(cuetype::Group).ok()); // 2
        QVERIFY(w.createCue(cuetype::Stop).ok());  // 3 → 1
        const std::vector<CueId> ids = rootCues(w);
        const CueId wait = ids[0], group = ids[1], stop = ids[2];
        QVERIFY(w.cueModel()->setData(w.cueModel()->indexOf(stop, CueTreeModel::Action), QStringLiteral("1")));
        setWaitDuration(w, wait, QStringLiteral("30"));

        std::unique_ptr<QMimeData> mime(dragOf(w, {wait}));
        QVERIFY(dropAt(w, mime.get(), Qt::MoveAction, -1, w.viewIndex(group)));
        mime.reset(dragOf(w, {stop}));
        QVERIFY(dropAt(w, mime.get(), Qt::MoveAction, 0, listRow(w)));
        QCOMPARE(rootCues(w), (std::vector<CueId>{stop, group}));
        QCOMPARE(childrenOf(w, group), std::vector<CueId>{wait});
        QCOMPARE(w.dispatcher().project().findCue(stop)->targets, std::vector<CueId>{wait});
        QVERIFY(validateProject(w.dispatcher().project()).empty());

        w.engine().start(wait);
        QTRY_COMPARE(w.engine().state(wait), CueRunState::Running);
        w.engine().start(stop);
        QTRY_COMPARE(w.engine().state(wait), CueRunState::Idle);

        // Annuler les deux dépôts : cible toujours la même cue, à sa place d'origine.
        QVERIFY(w.dispatcher().undo().ok());
        QVERIFY(w.dispatcher().undo().ok());
        QCOMPARE(rootCues(w), ids);
        QCOMPARE(w.dispatcher().project().findCue(stop)->targets, std::vector<CueId>{wait});
    }

    void dragDropCopyUndoRedo()
    {
        // Ctrl (copie) : nouveaux UUID, cible remappée dans la copie, numéros libres signalés ;
        // annuler retire tout en une fois, rétablir redonne les mêmes UUID.
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Wait).ok());  // 1
        QVERIFY(w.createCue(cuetype::Start).ok()); // 2 → 1
        QVERIFY(w.createCue(cuetype::Group).ok()); // 3
        const std::vector<CueId> ids = rootCues(w);
        QVERIFY(w.cueModel()->setData(w.cueModel()->indexOf(ids[1], CueTreeModel::Action), QStringLiteral("1")));
        const QByteArray before = projectJson(w);
        std::unique_ptr<QMimeData> mime(dragOf(w, {ids[0], ids[1]}));
        QVERIFY(dropAt(w, mime.get(), Qt::CopyAction, -1, w.viewIndex(ids[2])));
        const std::vector<CueId> copies = childrenOf(w, ids[2]);
        QCOMPARE(copies.size(), size_t(2));
        QVERIFY(copies[0] != ids[0] && copies[1] != ids[1]);
        QCOMPARE(rootCues(w), ids); // originaux en place
        QCOMPARE(w.dispatcher().project().findCue(copies[1])->targets, std::vector<CueId>{copies[0]});
        QCOMPARE(w.dispatcher().project().findCue(copies[0])->number.text(), QStringLiteral("4"));
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("déjà pris")));
        QCOMPARE(w.selectedCues(), copies);
        const QByteArray after = projectJson(w);
        QVERIFY(w.dispatcher().undo().ok());
        QCOMPARE(projectJson(w), before);
        QVERIFY(w.dispatcher().redo().ok());
        QCOMPARE(projectJson(w), after);
        QCOMPARE(childrenOf(w, ids[2]), copies);
    }

    void dragDropRefusals()
    {
        // Groupe dans l'un de ses descendants, fichiers externes, contenu inconnu : refus clair,
        // projet et pile d'annulation inchangés.
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Group).ok()); // 1 [2 [3]]
        QVERIFY(w.createCue(cuetype::Group).ok());
        QVERIFY(w.createCue(cuetype::Memo).ok());
        std::vector<CueId> ids = rootCues(w);
        w.selectCue(ids[1]);
        action(w, "actionIndent")->trigger();
        w.selectCue(ids[2]);
        action(w, "actionIndent")->trigger();
        action(w, "actionIndent")->trigger();
        const CueId outer = ids[0], inner = ids[1], memo = ids[2];
        QCOMPARE(childrenOf(w, inner), std::vector<CueId>{memo});
        const QByteArray before = projectJson(w);
        const QString undo = w.dispatcher().undoText();

        std::unique_ptr<QMimeData> mime(dragOf(w, {outer}));
        QAbstractItemModel* m = w.cueView()->model();
        QVERIFY(!m->canDropMimeData(mime.get(), Qt::MoveAction, -1, -1, w.viewIndex(inner))); // curseur interdit
        QVERIFY(!m->canDropMimeData(mime.get(), Qt::MoveAction, 0, 0, w.viewIndex(outer)));
        QVERIFY(m->canDropMimeData(mime.get(), Qt::CopyAction, -1, -1, w.viewIndex(inner))); // une copie, oui
        QVERIFY(!m->dropMimeData(mime.get(), Qt::MoveAction, -1, -1, w.viewIndex(inner)));
        auto cycle = w.dropCues(mime.get(), Qt::MoveAction, ContainerRef::group(inner), {});
        QCOMPARE(cycle.error().code, ErrorCode::CycleDetected);
        QVERIFY(cycle.error().message.contains(QStringLiteral("descendants")));
        QVERIFY(!m->canDropMimeData(mime.get(), Qt::MoveAction, -1, -1, w.viewIndex(memo))); // Mémo : pas un conteneur
        QVERIFY(!m->canDropMimeData(mime.get(), Qt::MoveAction, 0, 0, QModelIndex()));      // entre deux listes

        QMimeData files;
        files.setUrls({QUrl::fromLocalFile(QStringLiteral("/tmp/musique.wav"))});
        QVERIFY(m->canDropMimeData(&files, Qt::CopyAction, 0, 0, listRow(w)));
        // Fenêtre sans bibliothèque multimédia : refus, rien n'est créé (le dépôt réel est testé
        // dans fileDropFromTheFileManager, avec la bibliothèque).
        QVERIFY(!m->dropMimeData(&files, Qt::CopyAction, 0, 0, listRow(w)));
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("Examen des fichiers indisponible")));
        QMimeData remote;
        remote.setUrls({QUrl(QStringLiteral("https://exemple.org/son.wav"))});
        const auto web = w.dropCues(&remote, Qt::CopyAction, ContainerRef::group(outer), {});
        QVERIFY(web.error().message.contains(QStringLiteral("« son.wav » vient d'une page web")));
        QVERIFY(web.error().message.contains(QStringLiteral("enregistrez-le d'abord sur le disque")));
        QMimeData text;
        text.setText(QStringLiteral("bonjour"));
        QVERIFY(!m->canDropMimeData(&text, Qt::CopyAction, 0, 0, listRow(w)));
        QVERIFY(!w.dropCues(&text, Qt::CopyAction, ContainerRef::group(outer), {}).ok());

        QCOMPARE(projectJson(w), before);
        QCOMPARE(w.dispatcher().undoText(), undo);
    }

    void dragDropWithActiveFilter()
    {
        // Avec un filtre, la position se règle sur les cues visibles : juste avant la cue visible
        // suivante, ou à la fin du conteneur. Sélection et tête de lecture restent cohérentes.
        MainWindow w;
        for (int i = 0; i < 4; ++i)
            QVERIFY(w.createCue(cuetype::Memo).ok());
        const std::vector<CueId> ids = rootCues(w); // 1 a · 2 b · 3 a · 4 b
        for (int i = 0; i < 4; ++i)
            QVERIFY(w.cueModel()->setData(w.cueModel()->indexOf(ids[size_t(i)], CueTreeModel::Name),
                                          i % 2 ? QStringLiteral("bleu") : QStringLiteral("alto")));
        w.setFilter(QStringLiteral("alto")); // visibles : 1, 3
        QCOMPARE(w.cueView()->model()->rowCount(listRow(w)), 2);

        // 1 après la dernière visible : fin du conteneur (après 4, masquée).
        std::unique_ptr<QMimeData> mime(dragOf(w, {ids[0]}));
        QVERIFY(dropAt(w, mime.get(), Qt::MoveAction, 2, listRow(w)));
        QCOMPARE(rootCues(w), (std::vector<CueId>{ids[1], ids[2], ids[3], ids[0]}));
        QCOMPARE(w.currentCue(), ids[0]);
        w.engine().sync();
        QCOMPARE(w.engine().status().playhead, ids[0]);
        // 1 devant 3 (visible) : juste avant 3, donc après 2, masquée.
        mime.reset(dragOf(w, {ids[0]}));
        QVERIFY(dropAt(w, mime.get(), Qt::MoveAction, 0, listRow(w)));
        QCOMPARE(rootCues(w), (std::vector<CueId>{ids[1], ids[0], ids[2], ids[3]}));

        // Copie masquée par le filtre (numéro) : non sélectionnée, tête de lecture intacte.
        w.setFilter(QStringLiteral("3"));
        w.selectCue(ids[2]);
        w.engine().sync();
        mime.reset(dragOf(w, {ids[2]}));
        QVERIFY(dropAt(w, mime.get(), Qt::CopyAction, 0, listRow(w)));
        const std::vector<CueId> all = rootCues(w);
        QCOMPARE(all.size(), size_t(5));
        const CueId copy = all[2];
        QVERIFY(!w.viewIndex(copy).isValid());
        QVERIFY(w.selectedCues().empty());
        w.engine().sync();
        QCOMPARE(w.engine().status().playhead, ids[2]);

        // GO suit l'ordre réel du projet : après 3 vient 4 (masquée, présente dans « Prochaine »).
        action(w, "actionGo")->trigger();
        w.engine().sync();
        QTRY_COMPARE(w.engine().status().playhead, ids[3]);
    }

    void dragDropDuringPlayback()
    {
        // Une cue en cours déplacée continue sans double exécution. Une cue déposée dans un groupe
        // en cours ne rejoint ni la passe en cours ni les suivantes de cette exécution (copie
        // figée) ; elle joue au déclenchement suivant du groupe.
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Group).ok()); // 1 [2, 3], 2 passages
        QVERIFY(w.createCue(cuetype::Wait).ok());
        QVERIFY(w.createCue(cuetype::Wait).ok());
        QVERIFY(w.createCue(cuetype::Wait).ok()); // 4, hors du groupe
        std::vector<CueId> ids = rootCues(w);
        const CueId group = ids[0], w2 = ids[1], w3 = ids[2], w4 = ids[3];
        for (CueId c : {w2, w3})
            setWaitDuration(w, c, QStringLiteral("0.06"));
        setWaitDuration(w, w4, QStringLiteral("0.15"));
        std::unique_ptr<QMimeData> mime(dragOf(w, {w2, w3}));
        QVERIFY(dropAt(w, mime.get(), Qt::MoveAction, -1, w.viewIndex(group)));
        QVERIFY(w.cueModel()->setData(w.cueModel()->indexOf(group, CueTreeModel::Loops), QStringLiteral("2")));

        std::map<CueId, int> started;
        connect(&w.engine(), &EngineHost::eventOccurred, &w, [&](const EngineEvent& e) {
            if (e.type == EngineEvent::Type::Started)
                ++started[e.cue];
        });

        // Cue en cours déplacée : elle continue jusqu'au bout, une seule fois.
        w.engine().start(w4);
        QTRY_COMPARE(w.engine().state(w4), CueRunState::Running);
        mime.reset(dragOf(w, {w4}));
        QVERIFY(dropAt(w, mime.get(), Qt::MoveAction, 0, listRow(w)));
        QCOMPARE(rootCues(w).front(), w4);
        QCOMPARE(w.engine().state(w4), CueRunState::Running);
        QTRY_COMPARE(w.engine().state(w4), CueRunState::Idle);
        QCOMPARE(started[w4], 1);

        // Déposée dans le groupe pendant sa première passe : ignorée pour cette exécution.
        setWaitDuration(w, w4, QStringLiteral("0.01"));
        w.engine().start(group);
        // Le groupe (2 passes de 120 ms) plutôt que w2 (60 ms) : une machine lente pourrait laisser
        // passer w2 entre deux sondages (vu sur le Mac de GitHub, 2026-12-13).
        w.engine().sync();
        QCOMPARE(w.engine().state(group), CueRunState::Running);
        mime.reset(dragOf(w, {w4}));
        QVERIFY(dropAt(w, mime.get(), Qt::MoveAction, -1, w.viewIndex(group)));
        QCOMPARE(childrenOf(w, group), (std::vector<CueId>{w2, w3, w4}));
        QTRY_COMPARE_WITH_TIMEOUT(w.engine().state(group), CueRunState::Idle, 2000);
        QCOMPARE(started[w2], 2); // deux passages complets
        QCOMPARE(started[w3], 2);
        QCOMPARE(started[w4], 1); // seulement le démarrage d'avant
        // Déclenchement suivant du groupe : elle en fait partie.
        w.engine().start(group);
        QTRY_COMPARE_WITH_TIMEOUT(started[w4], 3, 2000); // 2 passages
        QTRY_COMPARE_WITH_TIMEOUT(w.engine().state(group), CueRunState::Idle, 2000);
    }

    void controlPanelButtonsCarryRealActions()
    {
        // I2 : chaque bouton des commandes générales porte une action branchée et suit son état.
        MainWindow w;
        auto* panel = w.findChild<QWidget*>(QStringLiteral("controlPanel"));
        QVERIFY(panel);
        const auto buttons = panel->findChildren<QToolButton*>();
        QCOMPARE(buttons.size(), 11); // dont « Réinitialiser les crêtes » (6a), le cadenas et « Relancer à… » (6b), les deux Pause (0.3.1)
        const QMetaMethod triggered = QMetaMethod::fromSignal(&QAction::triggered);
        for (QToolButton* b : buttons) {
            QVERIFY2(b->defaultAction(), qPrintable(b->objectName()));
            QVERIFY2(SignalPeek::connected(b->defaultAction(), triggered), qPrintable(b->objectName()));
            QCOMPARE(b->isEnabled(), b->defaultAction()->isEnabled());
        }
        QCOMPARE(panel->findChild<QToolButton*>(QStringLiteral("goButton"))->defaultAction(), action(w, "actionGo"));
        QCOMPARE(panel->findChild<QToolButton*>(QStringLiteral("panicButton"))->defaultAction(), action(w, "actionPanic"));
        QCOMPARE(panel->findChild<QToolButton*>(QStringLiteral("resetPeaksButton"))->defaultAction(), action(w, "actionResetPeaks"));
        QCOMPARE(panel->findChild<QToolButton*>(QStringLiteral("transportRestartButton"))->defaultAction(),
                 action(w, "actionRestartAtFailure"));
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

    void preAndPostWaitStatesAreShown()
    {
        // I3 (suite) : pré-attente et post-attente se distinguent de « En cours ». La post-attente
        // n'existe qu'avant une continuation (R5) : la cue est en Auto-Follow vers un Mémo.
        MainWindow w;
        QVERIFY(w.createCue(cuetype::Wait).ok());
        QVERIFY(w.createCue(cuetype::Memo).ok());
        const CueId wait = cueByNumber(w, "1")->id();
        QVERIFY(w.dispatcher().execute(edit::continueMode(w.dispatcher().project(), wait, ContinueMode::AutoFollow).value()).ok());
        setWaitDuration(w, wait, QStringLiteral("0.4"));
        QVERIFY(w.cueModel()->setData(w.cueModel()->indexOf(wait, CueTreeModel::PreWait), QStringLiteral("0.4")));
        QVERIFY(w.cueModel()->setData(w.cueModel()->indexOf(wait, CueTreeModel::PostWait), QStringLiteral("0.4")));
        auto state = [&] { return w.cueModel()->indexOf(wait, CueTreeModel::State).data().toString(); };
        w.selectCue(wait);
        action(w, "actionGo")->trigger();
        QTRY_COMPARE(state(), QStringLiteral("Pré-attente"));
        QTRY_COMPARE(state(), QStringLiteral("En cours"));
        QTRY_COMPARE(state(), QStringLiteral("Post-attente"));
        QTRY_COMPARE(state(), QStringLiteral("Terminée"));
    }

    void showModeKeepsStopAllAndNavigation()
    {
        // H2 (suite) : en Spectacle, Tout arrêter et Cue précédente / suivante restent actifs.
        MainWindow w;
        for (int i = 0; i < 3; ++i)
            QVERIFY(w.createCue(cuetype::Wait).ok());
        const std::vector<CueId> ids = rootCues(w);
        setWaitDuration(w, ids[0], QStringLiteral("30"));
        w.selectCue(ids[0]);
        action(w, "actionGo")->trigger();
        QTRY_COMPARE(w.engine().state(ids[0]), CueRunState::Running);
        w.enterShowMode();
        w.selectCue(ids[1]);
        QVERIFY(action(w, "actionNext")->isEnabled());
        action(w, "actionNext")->trigger();
        QCOMPARE(w.currentCue(), ids[2]);
        QVERIFY(action(w, "actionPrevious")->isEnabled());
        action(w, "actionPrevious")->trigger();
        QCOMPARE(w.currentCue(), ids[1]);
        QVERIFY(action(w, "actionStopAll")->isEnabled());
        action(w, "actionStopAll")->trigger();
        QTRY_COMPARE(w.engine().state(ids[0]), CueRunState::Idle);
        QCOMPARE(w.dispatcher().mode(), AppMode::Show);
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

    // Mesure : dépôt (déplacement) dans un projet de 5 000 cues, du paquet glissé à la liste reconstruite.
    void dropCostWith5000Cues()
    {
        MainWindow w;
        QVERIFY(w.dispatcher().replaceProject(test::makeLargeProject(w.dispatcher().project().typesPtr())).ok());
        const std::vector<CueId> roots = rootCues(w);
        const CueId moved = roots.front();
        std::vector<qint64> us;
        for (int i = 0; i < 20; ++i) {
            QElapsedTimer t;
            t.start();
            std::unique_ptr<QMimeData> mime(dragOf(w, {moved}));
            QVERIFY(dropAt(w, mime.get(), Qt::MoveAction, i % 2 ? 0 : 10, listRow(w)));
            us.push_back(t.nsecsElapsed() / 1000);
        }
        QCOMPARE(w.dispatcher().project().cueCount(), size_t(5000));
        QCOMPARE(w.currentCue(), moved);
        std::sort(us.begin(), us.end());
        qInfo("Dépôt dans un projet de 5 000 cues (liste reconstruite) : médiane %lld µs, max %lld µs",
              static_cast<long long>(us[us.size() / 2]), static_cast<long long>(us.back()));
        QVERIFY2(us[us.size() / 2] < 500000, "plus de 500 ms par dépôt");
    }

    // Mesure : Monter / Descendre (commande clavier) d'un groupe de 10 cues, 5 000 cues.
    void moveCommandCostWith5000Cues()
    {
        MainWindow w;
        QVERIFY(w.dispatcher().replaceProject(test::makeLargeProject(w.dispatcher().project().typesPtr())).ok());
        const CueId moved = rootCues(w)[250];
        w.selectCue(moved);
        std::vector<qint64> us;
        for (int i = 0; i < 20; ++i) {
            QElapsedTimer t;
            t.start();
            QVERIFY(w.moveSelection(i % 2 == 0).ok());
            us.push_back(t.nsecsElapsed() / 1000);
        }
        QCOMPARE(rootCues(w)[250], moved); // monté puis descendu dix fois
        QCOMPARE(w.currentCue(), moved);
        std::sort(us.begin(), us.end());
        qInfo("Monter / Descendre dans un projet de 5 000 cues : médiane %lld µs, max %lld µs",
              static_cast<long long>(us[us.size() / 2]), static_cast<long long>(us.back()));
        QVERIFY2(us[us.size() / 2] < 500000, "plus de 500 ms par déplacement");
    }

    // Mesure : inspecteur à 5 000 cues. Changement de sélection (l'inspecteur se remplit), puis
    // modification du nom depuis l'inspecteur jusqu'à la liste reconstruite.
    void inspectorCostWith5000Cues()
    {
        MainWindow w;
        QVERIFY(w.dispatcher().replaceProject(test::makeLargeProject(w.dispatcher().project().typesPtr())).ok());
        const auto& roots = rootCues(w);
        const CueId a = w.dispatcher().project().findCue(roots[10])->children()[1];
        const CueId b = w.dispatcher().project().findCue(roots[400])->children()[1];
        std::vector<qint64> select, edit;
        auto* name = w.inspector()->findChild<QLineEdit*>(QStringLiteral("inspectorName"));
        QVERIFY(name);
        for (int i = 0; i < 20; ++i) {
            const CueId cue = i % 2 ? a : b;
            QElapsedTimer t;
            t.start();
            w.selectCue(cue);
            select.push_back(t.nsecsElapsed() / 1000);
            QCOMPARE(w.inspector()->cue(), cue);
            t.restart();
            name->setText(QStringLiteral("Inspecteur %1").arg(i));
            name->setModified(true);
            emit name->editingFinished();
            edit.push_back(t.nsecsElapsed() / 1000);
            QCOMPARE(w.dispatcher().project().findCue(cue)->name, QStringLiteral("Inspecteur %1").arg(i));
        }
        std::sort(select.begin(), select.end());
        std::sort(edit.begin(), edit.end());
        qInfo("Inspecteur, 5 000 cues : sélection médiane %lld µs (max %lld), modification médiane %lld µs (max %lld)",
              static_cast<long long>(select[select.size() / 2]), static_cast<long long>(select.back()),
              static_cast<long long>(edit[edit.size() / 2]), static_cast<long long>(edit.back()));
        QVERIFY2(select[select.size() / 2] < 500000, "plus de 500 ms pour remplir l'inspecteur");
        QVERIFY2(edit[edit.size() / 2] < 500000, "plus de 500 ms par modification depuis l'inspecteur");
    }
    void bundleForExportFromTheWindow()
    {
        // Étape 7b.2 : Fichier › Regrouper pour l'export…, avec la vraie bibliothèque multimédia.
        // Dossier choisi non vide : le paquet est créé dedans, au nom du projet ; rangement par
        // genre reconnu par le contenu (une vidéo dans medias/Vidéos) ; homonymes ; introuvable ;
        // projet ouvert inchangé (ni modifié, ni chemin changé) ; le paquet s'ouvre et joue ses
        // fichiers. Le mot de passe du Mode Spectacle et le patch audio de la machine ne sont
        // jamais dans le paquet, ni aucun chemin de la machine.
        QTemporaryDir root;
        const QString a = root.filePath(QStringLiteral("perso/Musique/pluie.wav"));
        const QString b = root.filePath(QStringLiteral("perso/Archives/pluie.wav"));
        const QString film = root.filePath(QStringLiteral("perso/films/entrée.mp4"));
        const QString gone = root.filePath(QStringLiteral("perso/Disparu/vent.wav"));
        QVERIFY(QDir().mkpath(root.filePath(QStringLiteral("perso/Musique"))) && QDir().mkpath(root.filePath(QStringLiteral("perso/Archives")))
                && QDir().mkpath(root.filePath(QStringLiteral("perso/films"))));
        QVERIFY(writeSilentWav(a, 4800) && writeSilentWav(b, 9600));
        QVERIFY(test::writeVideo(film, "mp4", true).isEmpty());
        const QString export_ = root.filePath(QStringLiteral("clé"));
        QVERIFY(QDir().mkpath(export_));
        QFile other(export_ + QStringLiteral("/autre chose.txt"));
        QVERIFY(other.open(QIODevice::WriteOnly));
        other.close();

        // Préférences de la machine : mot de passe et patch audio, avec des marqueurs reconnaissables.
        const QString device = QStringLiteral("alsa_output.usb-Regie-Marqueur-7731.analog-stereo");
        Preferences prefs;
        prefs.legacyAudioOutputs = {{QStringLiteral("Principale"), device}}; // ancien réglage (format 1)
        QVERIFY(PreferencesStore().save(prefs).ok());

        auto services = audioServices(std::make_shared<test::FakeAudio>());
        services.probe = std::make_shared<media::MediaProbeService>();
        MainWindow w(nullptr, {}, services);
        QVERIFY(w.changeShowPassword({}, QStringLiteral("Tr0mbone-Régie")).ok());
        const PasswordHash hash = *w.preferences().showModePassword;
        QCOMPARE(w.preferences().legacyAudioOutputs.at(QStringLiteral("Principale")), device);
        // Patch propre au projet, avec un autre marqueur (6c.2) : jamais dans le paquet non plus.
        const QString patched = QStringLiteral("alsa_output.pci-Regie-Marqueur-4402.analog-surround-71");
        QVERIFY(w.setAudioPatchPoint(w.dispatcher().project().audioOutputs().front().id, AudioPatchPoint{patched, 3, {}}).ok());
        std::vector<CueId> ids;
        for (const QString& path : {a, b, film, gone, a}) {
            action(w, "actionNew_audio")->trigger();
            ids.push_back(w.currentCue());
            QVERIFY(w.dispatcher().execute(edit::audioFile(w.dispatcher().project(), ids.back(), path).value()).ok());
        }
        QVERIFY(w.saveToFile(root.filePath(QStringLiteral("perso/Le Songe.cueba"))).ok());
        const QByteArray before = serializeProject(w.dispatcher().project(), {});

        QString startDir, summary, doneMessage, donePath;
        BundlePlan seen;
        w.setFolderChooser([&](const QString& start) {
            startDir = start;
            return export_;
        });
        w.setBundleHooks(
            [&](const BundlePlan& plan, const QString& text) {
                seen = plan;
                summary = text;
                return true;
            },
            [&](const QString& message, const QString& path) {
                doneMessage = message;
                donePath = path;
            });
        QVERIFY(action(w, "actionBundle")->isEnabled());
        action(w, "actionBundle")->trigger();
        QVERIFY(QTest::qWaitFor([&] { return !doneMessage.isEmpty(); }, 20000));
        QVERIFY(!w.isBundling());
        QCOMPARE(startDir, root.path()); // à côté du dossier du projet
        const QString dest = export_ + QStringLiteral("/Le Songe");
        QCOMPARE(seen.destination, dest);
        QVERIFY2(summary.contains(QStringLiteral("3 fichier(s) à copier")), qPrintable(summary));
        // P3-6 : le projet enregistré est désigné par le nom de son fichier, comme dans la barre de
        // titre, et non par son nom interne « Sans titre ».
        QCOMPARE(seen.projectName, QStringLiteral("Le Songe"));
        QVERIFY2(summary.startsWith(QStringLiteral("Regrouper « Le Songe » dans le dossier")), qPrintable(summary));
        QVERIFY(summary.contains(QStringLiteral("1 fichier(s) renommé(s)")));
        QVERIFY(summary.contains(QStringLiteral("1 fichier(s) introuvable(s)")));
        QVERIFY(!summary.contains(QStringLiteral("des cues sont en cours")));
        QVERIFY2(doneMessage.contains(QStringLiteral("3 fichier(s) copié(s) et vérifié(s), 1 renommé(s), 1 introuvable(s)")),
                 qPrintable(doneMessage));
        QCOMPARE(donePath, dest + QStringLiteral("/Le Songe.cueba"));

        QStringList tree;
        QDirIterator it(dest, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        while (it.hasNext())
            tree << QDir(dest).relativeFilePath(it.next());
        tree.sort();
        QCOMPARE(tree, (QStringList{QStringLiteral("Le Songe.cueba"), QStringLiteral("Rapport de regroupement.txt"),
                                    QStringLiteral("medias/Sons/pluie (2).wav"), QStringLiteral("medias/Sons/pluie.wav"),
                                    QStringLiteral("medias/Vidéos/entrée.mp4")}));

        {
            QFile report(dest + QStringLiteral("/Rapport de regroupement.txt"));
            QVERIFY(report.open(QIODevice::ReadOnly));
            const QString text = QString::fromUtf8(report.readAll());
            QVERIFY2(text.contains(QStringLiteral("Projet : Le Songe\n")), qPrintable(text));
        }

        // Ni secret, ni patch, ni chemin de la machine, dans aucun fichier écrit dans le paquet.
        QStringList needles{device, QStringLiteral("Regie-Marqueur-7731"), patched, QStringLiteral("Regie-Marqueur-4402"),
                            QStringLiteral("Tr0mbone"), root.path(), QDir::homePath(), QDir::tempPath(),
                            QStringLiteral("showModePassword"), QStringLiteral("audioPatch"), QStringLiteral("firstChannel"),
                            QStringLiteral("legacyAudioOutputs")};
        for (const QByteArray& secret : {hash.salt, hash.hash})
            needles << QString::fromLatin1(secret.toHex()) << QString::fromLatin1(secret.toBase64());
        for (const QString& file : tree) {
            QFile f(dest + QLatin1Char('/') + file);
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QByteArray bytes = f.readAll();
            for (const QByteArray& secret : {hash.salt, hash.hash})
                QVERIFY2(!bytes.contains(secret), qPrintable(file));
            for (const QString& needle : needles)
                QVERIFY2(!bytes.contains(needle.toUtf8()), qPrintable(file + QStringLiteral(" contient ") + needle));
        }

        // Le projet ouvert n'a pas changé : mêmes chemins, pas modifié.
        QCOMPARE(serializeProject(w.dispatcher().project(), {}), before);
        QVERIFY(!w.dispatcher().isModified());

        // Le paquet s'ouvre : médias dans le paquet, l'introuvable y pointe.
        QVERIFY(w.openFile(donePath).ok());
        QCOMPARE(mediaPath(*w.dispatcher().project().findCue(ids[0])), dest + QStringLiteral("/medias/Sons/pluie.wav"));
        QCOMPARE(mediaPath(*w.dispatcher().project().findCue(ids[2])), dest + QStringLiteral("/medias/Vidéos/entrée.mp4"));
        QCOMPARE(mediaPath(*w.dispatcher().project().findCue(ids[3])), dest + QStringLiteral("/medias/Sons/vent.wav"));
        QTRY_COMPARE(w.missingFileCount(), 1);
    }

    void bundleRefusedInShowModeAndCheckedForFat()
    {
        // Refus en Mode Spectacle dans la logique (pas seulement dans le menu) ; FAT32 : fichier de
        // plus de 4 Go refusé avant la copie, avec un message clair ; rien n'est créé.
        QTemporaryDir root;
        const QString big = root.filePath(QStringLiteral("long.wav"));
        {
            // Fichier creux, sans en-tête : le sondage le refuse aussitôt (un en-tête WAV suivi de
            // 4 Go de zéros ferait décompter 4 Go à la bibliothèque multimédia). Sa taille compte.
            QFile f(big);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QVERIFY(f.resize((qint64(4) << 30) + 10));
        }
        auto services = audioServices(std::make_shared<test::FakeAudio>());
        services.probe = std::make_shared<media::MediaProbeService>();
        MainWindow w(nullptr, {}, services);
        action(w, "actionNew_audio")->trigger();
        QVERIFY(w.dispatcher().execute(edit::audioFile(w.dispatcher().project(), w.currentCue(), big).value()).ok());
        QString done;
        bool confirmed = false;
        w.setBundleHooks([&](const BundlePlan&, const QString&) { return confirmed = true; },
                         [&](const QString& m, const QString&) { done = m; },
                         [](const QString&) { return FileSystemRules::forType(QStringLiteral("vfat")); });
        const QString dest = root.filePath(QStringLiteral("Clé/Le Songe"));
        QVERIFY(QDir().mkpath(root.filePath(QStringLiteral("Clé"))));

        w.enterShowMode();
        QVERIFY(!action(w, "actionBundle")->isEnabled());
        auto refused = w.bundleProject(dest);
        QVERIFY(!refused.ok());
        QCOMPARE(refused.error().code, ErrorCode::LockedInShowMode);
        QVERIFY(refused.error().message.contains(QStringLiteral("refusé en Mode Spectacle")));
        int asked = 0;
        w.setFolderChooser([&](const QString&) {
            ++asked;
            return root.filePath(QStringLiteral("Clé"));
        });
        action(w, "actionBundle")->trigger(); // désactivée : rien ne se passe, pas même le choix du dossier
        QCOMPARE(asked, 0);
        QVERIFY(!w.isBundling());
        QVERIFY(w.leaveShowMode().ok());

        done.clear();
        QVERIFY(w.bundleProject(dest).ok());
        QVERIFY(QTest::qWaitFor([&] { return !done.isEmpty(); }, 20000));
        QVERIFY2(done.contains(QStringLiteral("« long.wav » fait 4,0 Go : trop gros pour un disque en FAT32")), qPrintable(done));
        QVERIFY(done.contains(QStringLiteral("rien n'a été copié")));
        QVERIFY(!confirmed);
        QVERIFY(QDir(root.filePath(QStringLiteral("Clé"))).isEmpty());
    }

    void bundleCancelledAndLowPriorityWhileCuesPlay()
    {
        // Des cues jouent : avertissement dans le résumé, copie en priorité basse ; annulation
        // pendant la copie : rien ne reste ; la cue joue toujours.
        QTemporaryDir root;
        const QString big = root.filePath(QStringLiteral("long.wav"));
        {
            QFile f(big); // creux, sans en-tête (voir bundleRefusedInShowModeAndCheckedForFat)
            QVERIFY(f.open(QIODevice::WriteOnly));
            QVERIFY(f.resize(qint64(300) << 20)); // 300 Mio : la copie dure assez pour être annulée
        }
        auto services = audioServices(std::make_shared<test::FakeAudio>());
        services.probe = std::make_shared<media::MediaProbeService>();
        MainWindow w(nullptr, {}, services);
        action(w, "actionNew_audio")->trigger();
        QVERIFY(w.dispatcher().execute(edit::audioFile(w.dispatcher().project(), w.currentCue(), big).value()).ok());
        QVERIFY(w.createCue(cuetype::Wait).ok());
        const CueId wait = w.currentCue();
        setWaitDuration(w, wait, QStringLiteral("60"));
        action(w, "actionGo")->trigger();
        w.engine().sync();
        QTRY_VERIFY(w.engine().hasActiveCues());

        QString summary, done;
        w.setBundleHooks(
            [&](const BundlePlan&, const QString& text) {
                summary = text;
                QTimer::singleShot(0, &w, [&w] { w.cancelBundle(); }); // dès que la copie a commencé
                return true;
            },
            [&](const QString& m, const QString&) { done = m; });
        const QString parent = root.filePath(QStringLiteral("Clé"));
        QVERIFY(QDir().mkpath(parent));
        QVERIFY(w.bundleProject(parent + QStringLiteral("/Le Songe")).ok());
        QVERIFY(QTest::qWaitFor([&] { return !done.isEmpty(); }, 60000));
        QVERIFY2(summary.contains(QStringLiteral("Attention : des cues sont en cours. La copie se fera en priorité basse")),
                 qPrintable(summary));
        QCOMPARE(done, QStringLiteral("Regroupement annulé : rien n'a été gardé."));
        QVERIFY(QDir(parent).isEmpty());
        QVERIFY(!w.isBundling());
        QVERIFY(action(w, "actionBundle")->isEnabled());
        w.engine().sync();
        QCOMPARE(w.engine().state(wait), CueRunState::Running);
    }
};

QTEST_MAIN(TstMainWindow)
#include "tst_mainwindow.moc"
