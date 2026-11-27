#include "Inspector.h"
#include "commands/ListCommands.h"
#include "project/ProjectFormat.h"
#include "support/ModelHelpers.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTableWidget>
#include <QDoubleSpinBox>
#include <QtTest>

using namespace cueba;
using namespace cueba::test;
using namespace cueba::ui;
using namespace std::chrono_literals;

namespace {

struct Bench {
    std::shared_ptr<CueTypeRegistry> types = createBuiltinCueTypeRegistry();
    CueListId list = CueListId::generate();
    CueId memo, wait, group, child, stop, alien;
    std::unique_ptr<CommandDispatcher> dispatcher;
    std::shared_ptr<InspectorSectionRegistry> sections = std::make_shared<InspectorSectionRegistry>();
    std::unique_ptr<Inspector> inspector;

    explicit Bench(std::function<void(CueTypeRegistry&, InspectorSectionRegistry&)> extend = {})
    {
        registerBuiltinSections(*sections);
        if (extend)
            extend(*types, *sections);
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("Inspecteur"), types);
        if (!b.addCueList(list, QStringLiteral("L")).ok())
            qFatal("liste");
        const auto L = ContainerRef::list(list);
        memo = addCue(b, makeCue(*types, cuetype::Memo, "1", "Mémo"), L);
        wait = addCue(b, makeCue(*types, cuetype::Wait, "2"), L);
        group = addCue(b, makeCue(*types, cuetype::Group, "3"), L);
        child = addCue(b, makeCue(*types, cuetype::Memo, "3.1"), ContainerRef::group(group));
        stop = addCue(b, makeCue(*types, cuetype::Stop, "4"), L);
        Cue unknown(CueId::generate(), QStringLiteral("future.laser"), std::make_unique<UnknownParams>());
        alien = addCue(b, std::move(unknown), L);
        dispatcher = std::make_unique<CommandDispatcher>(std::move(b).build());
        inspector = std::make_unique<Inspector>(*dispatcher, sections);
    }
    template <typename W> W* field(const char* name) const
    {
        auto* w = inspector->findChild<W*>(QString::fromLatin1(name));
        if (!w)
            qFatal("champ %s introuvable", name);
        return w;
    }
    // Saisie validée comme par l'opérateur (texte modifié puis fin d'édition).
    void type(const char* name, const QString& text) const
    {
        auto* e = field<QLineEdit>(name);
        e->setText(text);
        e->setModified(true);
        emit e->editingFinished();
    }
    void show(CueId id) { inspector->showCues({id}, id); }
    const Cue& cue(CueId id) const { return *dispatcher->project().findCue(id); }
};

// Type et section définis uniquement ici : l'inspecteur n'est pas modifié pour les accueillir.
struct ProbeParams final : CueParamsBase<ProbeParams> {
    friend bool operator==(const ProbeParams&, const ProbeParams&) = default;
};
class ProbeType final : public ICueType {
public:
    CueTypeId id() const override { return QStringLiteral("test.probe"); }
    CueCategory category() const override { return CueCategory::Control; }
    QString displayName() const override { return QStringLiteral("Sonde"); }
    std::unique_ptr<CueParams> createParams() const override { return std::make_unique<ProbeParams>(); }
    Result<std::unique_ptr<CueParams>> readParams(const QJsonObject&) const override
    {
        return std::unique_ptr<CueParams>(std::make_unique<ProbeParams>());
    }
    QJsonObject writeParams(const CueParams&) const override { return {}; }
};
class ProbeSection final : public InspectorSection {
public:
    ProbeSection(Submit submit, QWidget* parent) : InspectorSection(QStringLiteral("Sonde"), std::move(submit), parent)
    {
        setObjectName(QStringLiteral("probeSection"));
    }
    void load(const Project&, const Cue&) override { ++loads; }
    int loads = 0;
};

} // namespace

class TstInspector : public QObject {
    Q_OBJECT
private slots:
    void commonFieldsEditAndUndo()
    {
        // I5 : chaque propriété commune passe par une commande annulable.
        Bench b;
        b.show(b.memo);
        QCOMPARE(b.field<QLineEdit>("inspectorName")->text(), QStringLiteral("Mémo"));
        b.type("inspectorNumber", QStringLiteral("10"));
        b.type("inspectorName", QStringLiteral("Entrée d'Ève — « été »"));
        b.field<QComboBox>("inspectorColor")->setCurrentIndex(1); // Rouge
        b.field<QCheckBox>("inspectorEnabled")->setChecked(false);
        b.type("inspectorPreWait", QStringLiteral("1,5"));
        b.type("inspectorPostWait", QStringLiteral("2"));
        b.field<QComboBox>("inspectorContinue")->setCurrentIndex(2); // Auto-Follow
        b.type("inspectorDescription", QStringLiteral("Description"));
        auto* notes = b.field<QPlainTextEdit>("inspectorNotes");
        notes->setPlainText(QStringLiteral("Atten"));
        notes->setPlainText(QStringLiteral("Attendre le noir"));
        b.inspector->flush();

        const Cue& c = b.cue(b.memo);
        QCOMPARE(c.number.text(), QStringLiteral("10"));
        QCOMPARE(c.name, QStringLiteral("Entrée d'Ève — « été »"));
        QVERIFY(c.color == CueColor::Red);
        QVERIFY(!c.enabled);
        QCOMPARE(c.preWait, Duration(1500ms));
        QCOMPARE(c.postWait, Duration(2s));
        QVERIFY(c.continueMode == ContinueMode::AutoFollow);
        QCOMPARE(c.description, QStringLiteral("Description"));
        QCOMPARE(c.notes, QStringLiteral("Attendre le noir"));
        QVERIFY(b.field<QLabel>("inspectorContinueRule")->text().contains(QStringLiteral("à la fin")));

        int steps = 0;
        while (b.dispatcher->canUndo()) {
            QVERIFY(b.dispatcher->undo().ok());
            ++steps;
        }
        QCOMPARE(steps, 9); // une étape par champ, notes comprises
        QCOMPARE(b.cue(b.memo).name, QStringLiteral("Mémo"));
        QCOMPARE(b.field<QLineEdit>("inspectorName")->text(), QStringLiteral("Mémo")); // l'inspecteur suit
    }

    void invalidInputIsRefusedAndRestored()
    {
        Bench b;
        b.show(b.wait);
        QSignalSpy failed(b.inspector.get(), &Inspector::editFailed);
        b.type("inspectorNumber", QStringLiteral("1")); // déjà utilisé
        b.type("inspectorPreWait", QStringLiteral("deux secondes"));
        QCOMPARE(failed.count(), 2);
        QCOMPARE(b.field<QLineEdit>("inspectorNumber")->text(), QStringLiteral("2"));
        QCOMPARE(b.field<QLineEdit>("inspectorPreWait")->text(), QStringLiteral("0"));
        QVERIFY(!b.dispatcher->canUndo());
    }

    void timeFieldsAcceptPointAndCommaAndRefuseTheRest()
    {
        // Étape 8 (P3-9 : « 2.0 » ignoré dans une case) : chaque champ de temps de l'inspecteur
        // accepte la virgule et le point décimaux (clavier AZERTY : 30,5 ; pavé : 30.5), avec ou
        // sans minutes, et refuse clairement le reste (message, champ remis, rien d'enregistré).
        auto types = createBuiltinCueTypeRegistry();
        const AudioOutputDef out{AudioOutputDefId::generate(), QStringLiteral("Principale"), 2};
        ProjectBuilder pb(ProjectId::generate(), QStringLiteral("P"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(pb.addCueList(list, QStringLiteral("L")).ok() && pb.addAudioOutput(out).ok());
        Cue c = makeCue(*types, cuetype::Audio, "1", "Pluie");
        c.media = MediaRef{QStringLiteral("/media/pluie.wav"), std::nullopt, std::nullopt};
        c.paramsAs<AudioParams>()->output = out.id;
        const CueId audio = addCue(pb, std::move(c), ContainerRef::list(list));
        const CueId wait = addCue(pb, makeCue(*types, cuetype::Wait, "2"), ContainerRef::list(list));
        CommandDispatcher d(std::move(pb).build());
        auto sections = std::make_shared<InspectorSectionRegistry>();
        registerBuiltinSections(*sections);
        Inspector inspector(d, sections);
        QSignalSpy failed(&inspector, &Inspector::editFailed);
        const auto type = [&](const char* name, const QString& text) {
            auto* e = inspector.findChild<QLineEdit*>(QString::fromLatin1(name));
            if (!e)
                qFatal("champ %s introuvable", name);
            e->setText(text);
            e->setModified(true);
            emit e->editingFinished();
            return e;
        };
        const auto& p = [&]() -> const AudioParams& { return *d.project().findCue(audio)->paramsAs<AudioParams>(); };
        struct Field {
            const char* name;
            CueId cue;
            std::function<Duration()> value;
        };
        // Début et Fin se contraignent l'un l'autre (Fin après le Début) : l'autre est remis à
        // zéro (Début) ou vidé (Fin = fin du fichier) avant chaque série.
        const auto resetZone = [&] {
            type("inspectorAudioOut", QString());
            type("inspectorAudioIn", QStringLiteral("0"));
        };
        const std::vector<Field> fields = {
            {"inspectorAudioIn", audio, [&] { return p().in; }},
            {"inspectorAudioOut", audio, [&] { return p().out.value_or(Duration(-1)); }},
            {"inspectorAudioFadeIn", audio, [&] { return p().fadeIn; }},
            {"inspectorAudioFadeOut", audio, [&] { return p().fadeOut; }},
            {"inspectorPreWait", audio, [&] { return d.project().findCue(audio)->preWait; }},
            {"inspectorPostWait", audio, [&] { return d.project().findCue(audio)->postWait; }},
            {"inspectorWaitDuration", wait, [&] { return d.project().findCue(wait)->paramsAs<WaitParams>()->duration; }},
        };
        const QStringList refused = {QStringLiteral("30;5"), QStringLiteral("30,"), QStringLiteral("30.5.1"), QStringLiteral("30,5,1"),
                                     QStringLiteral("trente"), QStringLiteral("3O,5"), QStringLiteral("1:75"), QStringLiteral("-30,5")};
        for (const Field& f : fields) {
            inspector.showCues({audio}, audio);
            resetZone();
            inspector.showCues({f.cue}, f.cue);
            // Fin : au-delà du Début (0) ; le Début ne peut pas dépasser une Fin : aucune n'est réglée.
            for (const auto& [text, want] : {std::pair{QStringLiteral("30.5"), Duration(30500000)}, std::pair{QStringLiteral("12,25"), Duration(12250000)},
                                             std::pair{QStringLiteral("1:02,5"), Duration(62500000)}, std::pair{QStringLiteral("1:02.75"), Duration(62750000)},
                                             std::pair{QStringLiteral("30,5"), Duration(30500000)}}) {
                const qsizetype before = failed.count();
                type(f.name, text);
                QVERIFY2(failed.count() == before, qPrintable(QStringLiteral("%1 : « %2 » refusé").arg(QLatin1String(f.name), text)));
                QVERIFY2(f.value() == want, qPrintable(QStringLiteral("%1 : « %2 » → %3 µs").arg(QLatin1String(f.name), text).arg(f.value().count())));
            }
            for (const QString& text : refused) {
                const qsizetype before = failed.count();
                auto* e = type(f.name, text);
                QVERIFY2(failed.count() == before + 1, qPrintable(QStringLiteral("%1 : « %2 » accepté").arg(QLatin1String(f.name), text)));
                QVERIFY(!failed.last().at(0).toString().isEmpty());
                QCOMPARE(f.value(), Duration(30500000)); // inchangé
                QVERIFY2(e->text() != text, qPrintable(QLatin1String(f.name))); // champ remis
            }
        }
    }

    void levelAcceptsPointAndComma()
    {
        // Niveau (dB) : case numérique ; au clavier français, la virgule et le point décimaux.
        const QLocale previous;
        QLocale::setDefault(QLocale(QLocale::French, QLocale::France));
        auto types = createBuiltinCueTypeRegistry();
        const AudioOutputDef out{AudioOutputDefId::generate(), QStringLiteral("Principale"), 2};
        ProjectBuilder pb(ProjectId::generate(), QStringLiteral("P"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(pb.addCueList(list, QStringLiteral("L")).ok() && pb.addAudioOutput(out).ok());
        Cue c = makeCue(*types, cuetype::Audio, "1", "Pluie");
        c.media = MediaRef{QStringLiteral("/media/pluie.wav"), std::nullopt, std::nullopt};
        c.paramsAs<AudioParams>()->output = out.id;
        const CueId audio = addCue(pb, std::move(c), ContainerRef::list(list));
        CommandDispatcher d(std::move(pb).build());
        auto sections = std::make_shared<InspectorSectionRegistry>();
        registerBuiltinSections(*sections);
        Inspector inspector(d, sections);
        inspector.showCues({audio}, audio);
        auto* level = inspector.findChild<QDoubleSpinBox*>(QStringLiteral("inspectorAudioLevel"));
        QVERIFY(level);
        for (const auto& [text, want] : {std::pair{QStringLiteral("-6.5"), -6.5}, std::pair{QStringLiteral("-3,5"), -3.5}}) {
            auto* edit = level->findChild<QLineEdit*>();
            QVERIFY(edit);
            edit->selectAll();
            QTest::keyClicks(level, text);
            emit level->editingFinished();
            QVERIFY2(std::fabs(d.project().findCue(audio)->paramsAs<AudioParams>()->levelDb - want) < 1e-9,
                     qPrintable(QStringLiteral("« %1 » → %2 dB").arg(text).arg(d.project().findCue(audio)->paramsAs<AudioParams>()->levelDb)));
        }
        QLocale::setDefault(previous);
    }

    void typeSections()
    {
        Bench b;
        b.show(b.wait);
        b.type("inspectorWaitDuration", QStringLiteral("1:05"));
        QCOMPARE(b.cue(b.wait).paramsAs<WaitParams>()->duration, Duration(65s));

        b.show(b.group);
        QVERIFY(!b.inspector->findChild<QLineEdit*>(QStringLiteral("inspectorWaitDuration")));
        b.field<QComboBox>("inspectorGroupMode")->setCurrentIndex(1);
        QVERIFY(b.cue(b.group).paramsAs<GroupParams>()->mode == GroupMode::Parallel);
        auto* loops = b.field<QSpinBox>("inspectorGroupLoops");
        loops->setValue(0);
        emit loops->editingFinished();
        QVERIFY(b.cue(b.group).paramsAs<GroupParams>()->loop.isInfinite());

        b.show(b.child); // règle d'enchaînement dans un groupe parallèle
        QVERIFY(b.field<QLabel>("inspectorContinueRule")->text().contains(QStringLiteral("parallèle")));

        b.show(b.stop);
        b.field<QLineEdit>("inspectorTargetNumber")->setText(QStringLiteral("2"));
        b.field<QPushButton>("inspectorAddTarget")->click();
        b.field<QLineEdit>("inspectorTargetNumber")->setText(QStringLiteral("3.1"));
        emit b.field<QLineEdit>("inspectorTargetNumber")->returnPressed();
        QCOMPARE(b.cue(b.stop).targets, (std::vector<CueId>{b.wait, b.child}));
        auto* list = b.field<QListWidget>("inspectorTargets");
        QCOMPARE(list->count(), 2);
        list->item(0)->setSelected(true);
        b.field<QPushButton>("inspectorRemoveTarget")->click();
        QCOMPARE(b.cue(b.stop).targets, std::vector<CueId>{b.child});
        QSignalSpy failed(b.inspector.get(), &Inspector::editFailed);
        b.field<QLineEdit>("inspectorTargetNumber")->setText(QStringLiteral("99"));
        b.field<QPushButton>("inspectorAddTarget")->click();
        QCOMPARE(failed.count(), 1);
    }

    void sectionRegistryIsExtensible()
    {
        Bench b([](CueTypeRegistry& types, InspectorSectionRegistry& sections) {
            QVERIFY(types.add(std::make_unique<ProbeType>()).ok());
            sections.add(QStringLiteral("test.probe"), [](InspectorSection::Submit s, QWidget* parent) {
                return new ProbeSection(std::move(s), parent);
            });
        });
        auto probe = makeCue(*b.types, QStringLiteral("test.probe"), "9");
        const CueId id = probe.id();
        QVERIFY(b.dispatcher->execute(std::make_unique<CreateCueCommand>(std::move(probe), ContainerRef::list(b.list))).ok());
        b.show(id);
        auto* section = dynamic_cast<ProbeSection*>(b.inspector->findChild<InspectorSection*>(QStringLiteral("probeSection")));
        QVERIFY(section);
        QVERIFY(section->loads >= 1);
    }

    void selectionStatesAndUnknownType()
    {
        Bench b;
        b.inspector->showCues({b.memo, b.wait}, b.memo);
        QVERIFY(b.field<QLabel>("inspectorMessage")->text().startsWith(QStringLiteral("2 cues")));
        b.inspector->showCues({}, {});
        QVERIFY(b.field<QLabel>("inspectorMessage")->text().startsWith(QStringLiteral("Aucune")));
        b.show(b.alien);
        QVERIFY(b.field<QLabel>("inspectorType")->text().contains(QStringLiteral("inconnu")));
        QVERIFY(!b.field<QLineEdit>("inspectorName")->isEnabled()); // lecture seule
    }

    void continueRuleFollowsContainer()
    {
        // La règle affichée suit le conteneur après un déplacement (même UUID) et après un
        // changement de mode du groupe, séquentiel ↔ parallèle.
        Bench b;
        CommandDispatcher& d = *b.dispatcher;
        QVERIFY(d.execute(edit::continueMode(d.project(), b.memo, ContinueMode::AutoContinue).value()).ok());
        b.show(b.memo);
        auto* rule = b.field<QLabel>("inspectorContinueRule");
        const QString inList = rule->text();
        QVERIFY(inList.contains(QStringLiteral("début de l'action")));
        QVERIFY(!inList.contains(QStringLiteral("parallèle")));

        // Dans le groupe 3 (séquentiel) : même règle, l'inspecteur montre toujours la cue déplacée.
        QVERIFY(d.execute(edit::move(d.project(), {b.memo}, ContainerRef::group(b.group), {}).value().command).ok());
        QCOMPARE(b.field<QLineEdit>("inspectorNumber")->text(), QStringLiteral("1"));
        QCOMPARE(rule->text(), inList);
        // Le groupe passe en parallèle : l'enchaînement est ignoré.
        QVERIFY(d.execute(edit::groupMode(d.project(), b.group, GroupMode::Parallel).value()).ok());
        QVERIFY(rule->text().contains(QStringLiteral("Dans un groupe parallèle")));
        // Retour en séquentiel, puis sortie du groupe parallèle (avec la remarque du déplacement).
        QVERIFY(d.execute(edit::groupMode(d.project(), b.group, GroupMode::Sequential).value()).ok());
        QCOMPARE(rule->text(), inList);
        QVERIFY(d.execute(edit::groupMode(d.project(), b.group, GroupMode::Parallel).value()).ok());
        ListEdit out = edit::move(d.project(), {b.memo}, ContainerRef::list(b.list), {}).value();
        QCOMPARE(out.notes.size(), 1);
        QVERIFY(d.execute(std::move(out.command)).ok());
        QCOMPARE(rule->text(), inList);
        // Annuler : de retour dans le groupe parallèle, règle à jour.
        QVERIFY(d.undo().ok());
        QVERIFY(rule->text().contains(QStringLiteral("Dans un groupe parallèle")));
    }

    void audioOutputAndRoutingGrid()
    {
        // 6c.4 : sortie de la cue (sorties du projet) et matrice : une ligne par canal du fichier,
        // une colonne par canal de la sortie ; direct en gris ; une case modifiée rend la matrice
        // explicite ; gain hors limites refusé avec un message, grille remise ; « Direct ».
        auto types = createBuiltinCueTypeRegistry();
        const AudioOutputDef facade{AudioOutputDefId::generate(), QStringLiteral("Façade"), 2};
        const AudioOutputDef multi{AudioOutputDefId::generate(), QStringLiteral("Multi 8"), 8};
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("P"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(b.addCueList(list, QStringLiteral("L")).ok() && b.addAudioOutput(facade).ok() && b.addAudioOutput(multi).ok());
        Cue c = makeCue(*types, cuetype::Audio, "1", "Pluie");
        c.media = MediaRef{QStringLiteral("/media/pluie.wav"), std::nullopt, std::nullopt};
        c.paramsAs<AudioParams>()->output = facade.id;
        const CueId id = addCue(b, std::move(c), ContainerRef::list(list));
        CommandDispatcher d(std::move(b).build());
        auto sections = std::make_shared<InspectorSectionRegistry>();
        registerBuiltinSections(*sections);
        Inspector inspector(d, sections);
        int channels = 2;
        inspector.setMediaInfoProvider([&](const QString& path) {
            MediaFileInfo info;
            info.path = path;
            info.status = MediaFileInfo::Status::Ready;
            info.kind = MediaFileInfo::Kind::Audio;
            info.channels = channels;
            return std::optional<MediaFileInfo>(info);
        });
        QStringList errors;
        connect(&inspector, &Inspector::editFailed, this, [&](const QString& m) { errors << m; });
        inspector.showCues({id}, id);
        auto* output = inspector.findChild<QComboBox*>(QStringLiteral("inspectorAudioOutput"));
        auto* grid = inspector.findChild<QTableWidget*>(QStringLiteral("inspectorAudioRouting"));
        auto* direct = inspector.findChild<QPushButton*>(QStringLiteral("inspectorAudioRoutingDirect"));
        QVERIFY(output && grid && direct);
        QCOMPARE(output->count(), 2);
        QCOMPARE(output->currentText(), QStringLiteral("Façade (2 canal(aux))"));
        QCOMPARE(grid->rowCount(), 2);
        QCOMPARE(grid->columnCount(), 2);
        QCOMPARE(grid->item(0, 0)->text(), QStringLiteral("0")); // direct
        QCOMPARE(grid->item(1, 1)->text(), QStringLiteral("0"));
        QVERIFY(grid->item(0, 1)->text().isEmpty());
        QVERIFY(!direct->isEnabled());

        // Sortie de 8 canaux : 8 colonnes.
        output->setCurrentIndex(1);
        emit output->activated(1);
        QCOMPARE(d.project().findCue(id)->paramsAs<AudioParams>()->output, multi.id);
        inspector.showCues({id}, id);
        QCOMPARE(grid->columnCount(), 8);

        // Une case modifiée : la matrice devient explicite (direct + la case).
        grid->item(0, 4)->setText(QStringLiteral("−6,5"));
        const std::vector<AudioRoute> expected{{1, 1, 0.0}, {1, 5, -6.5}, {2, 2, 0.0}};
        QCOMPARE(d.project().findCue(id)->paramsAs<AudioParams>()->routing, expected);
        inspector.showCues({id}, id);
        QCOMPARE(grid->item(0, 4)->text(), QStringLiteral("-6,5"));
        QVERIFY(direct->isEnabled());
        // Case vidée : point retiré.
        grid->item(0, 0)->setText(QString());
        QCOMPARE(d.project().findCue(id)->paramsAs<AudioParams>()->routing, (std::vector<AudioRoute>{{1, 5, -6.5}, {2, 2, 0.0}}));
        inspector.showCues({id}, id);
        // Hors limites (+7 dB) ou illisible : refusé avec un message, rien ne change, grille remise.
        const auto before = d.project().findCue(id)->paramsAs<AudioParams>()->routing;
        grid->item(1, 1)->setText(QStringLiteral("7"));
        QVERIFY2(!errors.isEmpty() && errors.back().contains(QStringLiteral("-60 … +6 dB")), qPrintable(errors.join('|')));
        QCOMPARE(d.project().findCue(id)->paramsAs<AudioParams>()->routing, before);
        grid->item(1, 1)->setText(QStringLiteral("fort"));
        QVERIFY(errors.back().contains(QStringLiteral("illisible")));
        QCOMPARE(d.project().findCue(id)->paramsAs<AudioParams>()->routing, before);
        QCOMPARE(grid->item(1, 1)->text(), QStringLiteral("0")); // remise à l'état enregistré
        // « Direct » : matrice vide.
        direct->click();
        QVERIFY(d.project().findCue(id)->paramsAs<AudioParams>()->routing.empty());
        // Fichier mono : une ligne, tous les canaux en direct.
        channels = 1;
        inspector.showCues({id}, id);
        QCOMPARE(grid->rowCount(), 1);
        for (int col = 0; col < grid->columnCount(); ++col)
            QCOMPARE(grid->item(0, col)->text(), QStringLiteral("0"));
        // Retour vers « Façade » (2 canaux) refusé tant qu'une matrice irait au-delà : message.
        grid->item(0, 7)->setText(QStringLiteral("-3"));
        QCOMPARE(d.project().findCue(id)->paramsAs<AudioParams>()->routing.size(), size_t(8));
        inspector.showCues({id}, id);
        output->setCurrentIndex(0);
        emit output->activated(0);
        QVERIFY(errors.back().contains(QStringLiteral("ne tient pas")));
        QCOMPARE(d.project().findCue(id)->paramsAs<AudioParams>()->output, multi.id);
    }

    void showModeIsReadOnlyAndLocked()
    {
        // H1 (voie de l'inspecteur) : lecture seule, et une saisie forcée est refusée par la logique.
        Bench b;
        b.show(b.memo);
        const QByteArray before = serializeProject(b.dispatcher->project(), {});
        b.dispatcher->setMode(AppMode::Show);
        b.inspector->setReadOnly(true);
        QVERIFY(!b.field<QLineEdit>("inspectorName")->isEnabled());
        QSignalSpy failed(b.inspector.get(), &Inspector::editFailed);
        b.type("inspectorName", QStringLiteral("forcé"));
        b.field<QComboBox>("inspectorColor")->setCurrentIndex(3);
        b.field<QCheckBox>("inspectorEnabled")->setChecked(false);
        QCOMPARE(failed.count(), 3);
        QVERIFY(failed.at(0).at(0).toString().contains(QStringLiteral("Mode Spectacle")));
        QCOMPARE(serializeProject(b.dispatcher->project(), {}), before);
        QCOMPARE(b.field<QLineEdit>("inspectorName")->text(), QStringLiteral("Mémo")); // champ restauré
    }
};

QTEST_MAIN(TstInspector)
#include "tst_inspector.moc"
