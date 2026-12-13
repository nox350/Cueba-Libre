#include "Inspector.h"

#include "CueIcons.h"
#include "PlaybackText.h"
#include "Theme.h"
#include "TimeText.h"
#include "commands/OutputCommands.h"
#include "model/BuiltinCueTypes.h"
#include "model/Continuation.h"
#include "model/Validation.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include "DecimalSpinBox.h"

#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QHeaderView>
#include <QLocale>

#include <cmath>
#include <QTableWidget>
#include <QVBoxLayout>

namespace cueba::ui {

InspectorSection::InspectorSection(const QString& title, Submit submit, QWidget* parent)
    : QGroupBox(title, parent), m_submit(std::move(submit))
{
}

InspectorSection* InspectorSectionRegistry::create(const CueTypeId& type, InspectorSection::Submit submit,
                                                   QWidget* parent) const
{
    const auto it = m_factories.find(type);
    return it == m_factories.end() ? nullptr : it->second(std::move(submit), parent);
}

namespace {

// ---- Sections des types intégrés ----

class WaitSection final : public InspectorSection {
public:
    WaitSection(Submit submit, QWidget* parent) : InspectorSection(QStringLiteral("Attente"), std::move(submit), parent)
    {
        auto* form = new QFormLayout(this);
        m_duration = new QLineEdit(this);
        m_duration->setObjectName(QStringLiteral("inspectorWaitDuration"));
        m_duration->setPlaceholderText(QStringLiteral("secondes, ou m:ss"));
        form->addRow(QStringLiteral("Durée :"), m_duration);
        connect(m_duration, &QLineEdit::editingFinished, this, [this] {
            if (m_loading || !m_project || !m_duration->isModified())
                return;
            m_duration->setModified(false);
            auto d = parseDuration(m_duration->text());
            m_submit(d ? edit::waitDuration(*m_project, m_cue, d.value()) : edit::CommandResult(d.error()));
        });
    }
    void load(const Project& p, const Cue& cue) override
    {
        m_project = &p;
        m_cue = cue.id();
        if (!m_duration->hasFocus() || !m_duration->isModified())
            m_duration->setText(formatDuration(cue.paramsAs<WaitParams>()->duration));
    }

private:
    QLineEdit* m_duration;
    const Project* m_project = nullptr;
    CueId m_cue;
};

class GroupSection final : public InspectorSection {
public:
    GroupSection(Submit submit, QWidget* parent) : InspectorSection(QStringLiteral("Groupe"), std::move(submit), parent)
    {
        auto* form = new QFormLayout(this);
        m_mode = new QComboBox(this);
        m_mode->setObjectName(QStringLiteral("inspectorGroupMode"));
        m_mode->addItem(QStringLiteral("Séquentiel"), static_cast<int>(GroupMode::Sequential));
        m_mode->addItem(QStringLiteral("Parallèle"), static_cast<int>(GroupMode::Parallel));
        m_loops = new QSpinBox(this);
        m_loops->setObjectName(QStringLiteral("inspectorGroupLoops"));
        m_loops->setRange(0, 100000);
        m_loops->setSpecialValueText(QStringLiteral("∞ (infini)"));
        m_help = new QLabel(this);
        m_help->setWordWrap(true);
        form->addRow(QStringLiteral("Mode :"), m_mode);
        form->addRow(QStringLiteral("Passages :"), m_loops);
        form->addRow(m_help);
        connect(m_mode, &QComboBox::currentIndexChanged, this, [this] {
            if (!m_loading && m_project)
                m_submit(edit::groupMode(*m_project, m_cue, static_cast<GroupMode>(m_mode->currentData().toInt())));
        });
        connect(m_loops, &QSpinBox::editingFinished, this, [this] {
            if (!m_loading && m_project && m_loops->value() != m_current)
                m_submit(edit::groupLoop(*m_project, m_cue, LoopConfig{m_loops->value()}));
        });
    }
    void load(const Project& p, const Cue& cue) override
    {
        m_loading = true;
        m_project = &p;
        m_cue = cue.id();
        const auto* g = cue.paramsAs<GroupParams>();
        m_mode->setCurrentIndex(g->mode == GroupMode::Parallel ? 1 : 0);
        m_current = g->loop.count;
        if (!m_loops->hasFocus())
            m_loops->setValue(g->loop.count);
        m_help->setText(g->mode == GroupMode::Sequential
                            ? QStringLiteral("Les enfants s'enchaînent ; un enfant sans enchaînement suit le précédent à sa fin.")
                            : QStringLiteral("Tous les enfants démarrent ensemble ; leur enchaînement est ignoré."));
        m_loading = false;
    }

private:
    QComboBox* m_mode;
    QSpinBox* m_loops;
    QLabel* m_help;
    const Project* m_project = nullptr;
    CueId m_cue;
    int m_current = 1;
};

// Gain d'un point de la matrice : « -6 », « −6,5 », « 0 dB » ; vide : point éteint (nullopt).
Result<std::optional<double>> parseRouteGain(QString text)
{
    text = text.trimmed();
    if (text.isEmpty())
        return std::optional<double>{};
    text.replace(QChar(0x2212), QLatin1Char('-')).replace(QLatin1Char(','), QLatin1Char('.'));
    if (text.endsWith(QStringLiteral("dB"), Qt::CaseInsensitive))
        text.chop(2);
    bool ok = false;
    const double v = text.trimmed().toDouble(&ok);
    if (!ok)
        return Error{ErrorCode::InvalidArgument,
                     QStringLiteral("Gain de routage illisible : « %1 ». Écrivez un nombre de dB (de -60 à +6), ou laissez la case "
                                    "vide pour couper ce point.")
                         .arg(text)};
    return std::optional<double>(v);
}

QString routeGainText(double db)
{
    return QLocale(QLocale::French).toString(db, 'f', db == std::round(db) ? 0 : 1);
}

// Cue Audio : fichier, niveau, boucles, fondus. L'inspecteur ne lit jamais le fichier : il en
// garde seulement le chemin (le moteur audio le lit au chargement).
class AudioSection final : public InspectorSection {
public:
    AudioSection(Submit submit, QWidget* parent) : InspectorSection(QStringLiteral("Audio"), std::move(submit), parent)
    {
        auto* form = new QFormLayout(this);
        m_file = new QLineEdit(this);
        m_file->setObjectName(QStringLiteral("inspectorAudioFile"));
        m_file->setPlaceholderText(QStringLiteral("Chemin du fichier audio"));
        auto* choose = new QPushButton(QStringLiteral("Choisir…"), this);
        choose->setObjectName(QStringLiteral("inspectorAudioChoose"));
        m_choose = choose;
        m_problem = new QLabel(this);
        m_problem->setObjectName(QStringLiteral("inspectorAudioProblem"));
        m_problem->setWordWrap(true);
        m_problem->setStyleSheet(QStringLiteral("color: #%1;").arg(theme::kFailure, 6, 16, QLatin1Char('0')));
        m_problem->hide();
        auto* fileRow = new QHBoxLayout;
        fileRow->addWidget(m_file, 1);
        fileRow->addWidget(choose);
        m_level = new DecimalSpinBox(this); // virgule ou point décimal
        m_level->setObjectName(QStringLiteral("inspectorAudioLevel"));
        m_level->setRange(-96.0, 12.0);
        m_level->setSingleStep(0.5);
        m_level->setDecimals(1);
        m_level->setSuffix(QStringLiteral(" dB"));
        m_loops = new QSpinBox(this);
        m_loops->setObjectName(QStringLiteral("inspectorAudioLoops"));
        m_loops->setRange(0, 100000);
        m_loops->setSpecialValueText(QStringLiteral("∞ (infini)"));
        // Zone lue dans le fichier (réglage d'édition ; « Lancer à… », en exploitation, ne la
        // modifie jamais).
        m_in = new QLineEdit(this);
        m_in->setObjectName(QStringLiteral("inspectorAudioIn"));
        m_in->setPlaceholderText(QStringLiteral("mm:ss.t (début du fichier)"));
        m_out = new QLineEdit(this);
        m_out->setObjectName(QStringLiteral("inspectorAudioOut"));
        m_out->setPlaceholderText(QStringLiteral("mm:ss.t (vide : fin du fichier)"));
        m_fadeIn = new QLineEdit(this);
        m_fadeIn->setObjectName(QStringLiteral("inspectorAudioFadeIn"));
        m_fadeIn->setPlaceholderText(QStringLiteral("secondes"));
        m_fadeOut = new QLineEdit(this);
        m_fadeOut->setObjectName(QStringLiteral("inspectorAudioFadeOut"));
        m_fadeOut->setPlaceholderText(QStringLiteral("secondes (fin de la cue, STOP, Tout arrêter)"));
        // Sortie logique du projet et matrice (6c.4). Le patch de la machine se règle dans
        // Fenêtre › Périphériques.
        m_output = new QComboBox(this);
        m_output->setObjectName(QStringLiteral("inspectorAudioOutput"));
        m_routingMode = new QLabel(this);
        m_routingMode->setObjectName(QStringLiteral("inspectorAudioRoutingMode"));
        m_routingMode->setWordWrap(true);
        m_routing = new QTableWidget(this);
        m_routing->setObjectName(QStringLiteral("inspectorAudioRouting"));
        m_routing->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        m_routing->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        m_routing->setToolTip(QStringLiteral("Ligne : canal du fichier. Colonne : canal de la sortie. Case : gain en dB (-60 à +6) ; "
                                             "vide : rien sur ce point."));
        m_routing->setMaximumHeight(180);
        auto* direct = new QPushButton(QStringLiteral("Direct"), this);
        direct->setObjectName(QStringLiteral("inspectorAudioRoutingDirect"));
        direct->setToolTip(QStringLiteral("Revenir au routage direct : canal n du fichier vers le canal n de la sortie "
                                          "(un fichier mono va sur tous les canaux)."));
        m_direct = direct;
        form->addRow(QStringLiteral("Fichier :"), fileRow);
        form->addRow(m_problem);
        form->addRow(QStringLiteral("Début :"), m_in);
        form->addRow(QStringLiteral("Fin :"), m_out);
        form->addRow(QStringLiteral("Niveau :"), m_level);
        form->addRow(QStringLiteral("Lectures :"), m_loops);
        form->addRow(QStringLiteral("Fondu d'entrée :"), m_fadeIn);
        form->addRow(QStringLiteral("Fondu de sortie :"), m_fadeOut);
        form->addRow(QStringLiteral("Sortie :"), m_output);
        auto* routingRow = new QHBoxLayout;
        routingRow->addWidget(direct);
        routingRow->addStretch(1);
        form->addRow(QStringLiteral("Routage :"), routingRow);
        form->addRow(m_routingMode);
        form->addRow(m_routing);
        connect(m_output, &QComboBox::activated, this, [this] {
            if (m_loading || !m_project)
                return;
            m_submit(edit::audioOutput(*m_project, m_cue, AudioOutputDefId::fromString(m_output->currentData().toString())));
        });
        connect(direct, &QPushButton::clicked, this, [this] {
            if (m_project && !m_routingValues.empty())
                m_submit(edit::audioRouting(*m_project, m_cue, {}));
        });
        connect(m_routing, &QTableWidget::itemChanged, this, [this](QTableWidgetItem*) {
            if (m_loading || !m_project)
                return;
            // Toute la grille devient la matrice de la cue (en partant du direct si elle l'était).
            std::vector<AudioRoute> routing;
            for (int r = 0; r < m_routing->rowCount(); ++r)
                for (int c = 0; c < m_routing->columnCount(); ++c) {
                    const QTableWidgetItem* item = m_routing->item(r, c);
                    auto gain = parseRouteGain(item ? item->text() : QString());
                    if (!gain) {
                        m_submit(edit::CommandResult(gain.error()));
                        fillRouting(); // la grille revient à l'état enregistré
                        return;
                    }
                    if (gain.value())
                        routing.push_back({r + 1, c + 1, *gain.value()});
                }
            m_submit(edit::audioRouting(*m_project, m_cue, std::move(routing)));
        });

        connect(m_file, &QLineEdit::editingFinished, this, [this] {
            if (m_loading || !m_project || !m_file->isModified())
                return;
            m_file->setModified(false);
            setFile(m_file->text().trimmed());
        });
        // La fenêtre ouvre la boîte (formats lisibles) et vérifie le contenu avant d'enregistrer.
        connect(choose, &QPushButton::clicked, this, [this] {
            if (m_project)
                emit mediaFileRequested(m_cue);
        });
        connect(m_level, &QDoubleSpinBox::editingFinished, this, [this] {
            if (m_loading || !m_project || m_level->value() == m_currentLevel)
                return;
            const double db = m_level->value();
            m_submit(edit::audio(*m_project, m_cue, QStringLiteral("Modifier le niveau"), [db](AudioParams& a) { a.levelDb = db; }));
        });
        connect(m_loops, &QSpinBox::editingFinished, this, [this] {
            if (m_loading || !m_project || m_loops->value() == m_currentLoops)
                return;
            const int n = m_loops->value();
            m_submit(edit::audio(*m_project, m_cue, QStringLiteral("Modifier les lectures"), [n](AudioParams& a) { a.loop.count = n; }));
        });
        const auto fade = [this](QLineEdit* field, bool in) {
            connect(field, &QLineEdit::editingFinished, this, [this, field, in] {
                if (m_loading || !m_project || !field->isModified())
                    return;
                field->setModified(false);
                auto d = parseDuration(field->text());
                if (!d) {
                    m_submit(edit::CommandResult(d.error()));
                    return;
                }
                const Duration v = d.value();
                m_submit(edit::audio(*m_project, m_cue, in ? QStringLiteral("Modifier le fondu d'entrée")
                                                           : QStringLiteral("Modifier le fondu de sortie"),
                                     [v, in](AudioParams& a) { (in ? a.fadeIn : a.fadeOut) = v; }));
            });
        };
        fade(m_fadeIn, true);
        fade(m_fadeOut, false);
        connect(m_in, &QLineEdit::editingFinished, this, [this] {
            if (m_loading || !m_project || !m_in->isModified())
                return;
            m_in->setModified(false);
            auto d = parseDuration(m_in->text());
            m_submit(d ? edit::audioRegionStart(*m_project, m_cue, d.value()) : edit::CommandResult(d.error()));
        });
        connect(m_out, &QLineEdit::editingFinished, this, [this] {
            if (m_loading || !m_project || !m_out->isModified())
                return;
            m_out->setModified(false);
            if (m_out->text().trimmed().isEmpty()) {
                m_submit(edit::audioRegionEnd(*m_project, m_cue, std::nullopt)); // fin réelle du fichier
                return;
            }
            auto d = parseDuration(m_out->text());
            m_submit(d ? edit::audioRegionEnd(*m_project, m_cue, d.value()) : edit::CommandResult(d.error()));
        });
    }
    void load(const Project& p, const Cue& cue) override
    {
        m_loading = true;
        m_project = &p;
        m_cue = cue.id();
        const auto* a = cue.paramsAs<AudioParams>();
        if (!m_file->hasFocus() || !m_file->isModified())
            m_file->setText(mediaPath(cue));
        m_currentLevel = a->levelDb;
        if (!m_level->hasFocus())
            m_level->setValue(a->levelDb);
        m_currentLoops = a->loop.count;
        if (!m_loops->hasFocus())
            m_loops->setValue(a->loop.count);
        if (!m_in->hasFocus() || !m_in->isModified())
            m_in->setText(formatClock(a->in));
        if (!m_out->hasFocus() || !m_out->isModified())
            m_out->setText(a->out ? formatClock(*a->out) : QString());
        if (!m_fadeIn->hasFocus() || !m_fadeIn->isModified())
            m_fadeIn->setText(formatDuration(a->fadeIn));
        if (!m_fadeOut->hasFocus() || !m_fadeOut->isModified())
            m_fadeOut->setText(formatDuration(a->fadeOut));
        m_output->clear();
        for (const AudioOutputDef& o : p.audioOutputs())
            m_output->addItem(QStringLiteral("%1 (%2 canal(aux))").arg(o.name).arg(o.channels), o.id.toString());
        const AudioOutputDef* output = p.findAudioOutput(a->output);
        if (!output)
            m_output->addItem(QStringLiteral("(aucune)"), QString());
        m_output->setCurrentIndex(std::max(0, m_output->findData(output ? output->id.toString() : QString())));
        m_outputChannels = output ? output->channels : 0;
        m_routingValues = a->routing;
        fillRouting();
        m_loading = false;
    }

    void setMediaInfo(const std::optional<MediaFileInfo>& info) override
    {
        QString problem;
        if (info && info->status == MediaFileInfo::Status::Missing)
            problem = QStringLiteral("Fichier introuvable : « %1 ». « Relier… » pour choisir le bon fichier, ou "
                                     "Cue › Rechercher les fichiers manquants….")
                          .arg(info->path);
        else if (info && info->status == MediaFileInfo::Status::Unreadable)
            problem = info->error;
        else if (info && info->kind != MediaFileInfo::Kind::Audio && info->kind != MediaFileInfo::Kind::Unknown)
            problem = QStringLiteral("Ce fichier n'est pas un fichier audio : choisissez-en un autre.");
        m_problem->setText(problem);
        m_problem->setVisible(!problem.isEmpty());
        m_choose->setText(info && info->status == MediaFileInfo::Status::Missing ? QStringLiteral("Relier…")
                                                                                   : QStringLiteral("Choisir…"));
        const int channels = info && info->channels > 0 ? info->channels : 0;
        if (channels != m_sourceChannels) {
            m_sourceChannels = channels;
            const bool loading = m_loading;
            m_loading = true;
            fillRouting();
            m_loading = loading;
        }
    }

private:
    // Grille de la matrice : une ligne par canal du fichier (inconnu : 2, ou le plus grand canal
    // de la matrice), une colonne par canal de la sortie. Direct : valeurs effectives en gris.
    void fillRouting()
    {
        const bool loading = m_loading;
        m_loading = true;
        int rows = m_sourceChannels > 0 ? m_sourceChannels : 2;
        for (const AudioRoute& r : m_routingValues)
            rows = std::max(rows, r.from);
        const int columns = m_outputChannels;
        m_routing->clear();
        m_routing->setRowCount(columns > 0 ? rows : 0);
        m_routing->setColumnCount(columns);
        QStringList rowNames, columnNames;
        for (int r = 0; r < rows; ++r)
            rowNames << QStringLiteral("Fichier %1").arg(r + 1);
        for (int c = 0; c < columns; ++c)
            columnNames << QStringLiteral("Sortie %1").arg(c + 1);
        m_routing->setVerticalHeaderLabels(rowNames);
        m_routing->setHorizontalHeaderLabels(columnNames);
        const bool direct = m_routingValues.empty();
        const bool mono = m_sourceChannels == 1;
        for (int r = 0; r < m_routing->rowCount(); ++r)
            for (int c = 0; c < columns; ++c) {
                auto* item = new QTableWidgetItem;
                item->setTextAlignment(Qt::AlignCenter);
                if (direct) {
                    if (mono ? r == 0 : r == c) {
                        item->setText(routeGainText(0.0));
                        item->setForeground(QColor(theme::kMuted));
                    }
                } else {
                    for (const AudioRoute& route : m_routingValues)
                        if (route.from == r + 1 && route.to == c + 1)
                            item->setText(routeGainText(route.gainDb));
                }
                m_routing->setItem(r, c, item);
            }
        m_direct->setEnabled(!direct);
        m_routingMode->setText(columns == 0 ? QStringLiteral("Choisissez d'abord une sortie.")
                               : direct    ? QStringLiteral("Direct : canal n du fichier vers le canal n de la sortie (un fichier "
                                                            "mono va sur tous les canaux). Modifiez une case pour personnaliser.")
                                           : QStringLiteral("Matrice personnalisée (%1 point(s)).").arg(m_routingValues.size()));
        if (direct && mono) // mono : tous les canaux de la sortie
            for (int c = 1; c < columns; ++c) {
                m_routing->item(0, c)->setText(routeGainText(0.0));
                m_routing->item(0, c)->setForeground(QColor(theme::kMuted));
            }
        m_loading = loading;
    }

    void setFile(const QString& path)
    {
        m_submit(edit::audioFile(*m_project, m_cue, path)); // le nom suit, s'il n'a pas été modifié à la main
    }
    QLineEdit* m_file;
    QPushButton* m_choose;
    QLabel* m_problem;
    QDoubleSpinBox* m_level;
    QSpinBox* m_loops;
    QLineEdit* m_in;
    QLineEdit* m_out;
    QLineEdit* m_fadeIn;
    QLineEdit* m_fadeOut;
    QComboBox* m_output;
    QLabel* m_routingMode;
    QTableWidget* m_routing;
    QPushButton* m_direct;
    std::vector<AudioRoute> m_routingValues;
    int m_outputChannels = 0;
    int m_sourceChannels = 0; // 0 : inconnu (fichier pas encore sondé)
    const Project* m_project = nullptr;
    CueId m_cue;
    double m_currentLevel = 0.0;
    int m_currentLoops = 1;
};

class TargetsSection final : public InspectorSection {
public:
    TargetsSection(Submit submit, QWidget* parent) : InspectorSection(QStringLiteral("Cibles"), std::move(submit), parent)
    {
        auto* layout = new QVBoxLayout(this);
        m_list = new QListWidget(this);
        m_list->setObjectName(QStringLiteral("inspectorTargets"));
        m_list->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_list->setMaximumHeight(120);
        m_number = new QLineEdit(this);
        m_number->setObjectName(QStringLiteral("inspectorTargetNumber"));
        m_number->setPlaceholderText(QStringLiteral("Numéro de la cue à cibler"));
        auto* add = new QPushButton(QStringLiteral("Ajouter"), this);
        add->setObjectName(QStringLiteral("inspectorAddTarget"));
        auto* remove = new QPushButton(QStringLiteral("Retirer"), this);
        remove->setObjectName(QStringLiteral("inspectorRemoveTarget"));
        auto* row = new QHBoxLayout;
        row->addWidget(m_number, 1);
        row->addWidget(add);
        row->addWidget(remove);
        layout->addWidget(m_list);
        layout->addLayout(row);
        connect(add, &QPushButton::clicked, this, &TargetsSection::addTarget);
        connect(m_number, &QLineEdit::returnPressed, this, &TargetsSection::addTarget);
        connect(remove, &QPushButton::clicked, this, [this] {
            if (!m_project)
                return;
            std::vector<CueId> kept = m_targets;
            for (QListWidgetItem* item : m_list->selectedItems())
                std::erase(kept, CueId::fromString(item->data(Qt::UserRole).toString()));
            if (kept != m_targets)
                m_submit(edit::targets(*m_project, m_cue, std::move(kept)));
        });
    }
    void load(const Project& p, const Cue& cue) override
    {
        m_project = &p;
        m_cue = cue.id();
        m_targets = cue.targets;
        m_list->clear();
        for (const CueId& t : cue.targets) {
            const Cue* target = p.findCue(t);
            auto* item = new QListWidgetItem(target ? cueLabel(*target) : QStringLiteral("(cible introuvable)"), m_list);
            item->setData(Qt::UserRole, t.toString());
            if (target)
                item->setIcon(cueTypeIcon(target->type()));
        }
    }

private:
    void addTarget()
    {
        if (!m_project)
            return;
        const QString text = m_number->text().trimmed();
        auto number = CueNumber::parse(text);
        const Cue* target = number.ok() && !number.value().isEmpty() ? m_project->findByNumber(number.value()) : nullptr;
        if (!target) {
            m_submit(Error{ErrorCode::NotFound, QStringLiteral("Aucune cue ne porte le numéro « %1 ».").arg(text)});
            return;
        }
        std::vector<CueId> targets = m_targets;
        if (std::find(targets.begin(), targets.end(), target->id()) != targets.end())
            return;
        targets.push_back(target->id());
        m_number->clear();
        m_submit(edit::targets(*m_project, m_cue, std::move(targets)));
    }

    QListWidget* m_list;
    QLineEdit* m_number;
    const Project* m_project = nullptr;
    CueId m_cue;
    std::vector<CueId> m_targets;
};

template <typename S>
InspectorSectionRegistry::Factory factory()
{
    return [](InspectorSection::Submit submit, QWidget* parent) { return new S(std::move(submit), parent); };
}

QLineEdit* lineEdit(const QString& name, QWidget* parent)
{
    auto* e = new QLineEdit(parent);
    e->setObjectName(name);
    return e;
}

} // namespace

void registerBuiltinSections(InspectorSectionRegistry& registry)
{
    registry.add(cuetype::Wait, factory<WaitSection>());
    registry.add(cuetype::Group, factory<GroupSection>());
    registry.add(cuetype::Start, factory<TargetsSection>());
    registry.add(cuetype::Stop, factory<TargetsSection>());
    registry.add(cuetype::Audio, factory<AudioSection>());
}

// ---- Inspecteur ----

void Inspector::setPlaying(bool playing) { m_playingNotice->setVisible(playing); }

Inspector::Inspector(CommandDispatcher& dispatcher, std::shared_ptr<const InspectorSectionRegistry> sections,
                     QWidget* parent)
    : QWidget(parent), m_dispatcher(dispatcher), m_sections(std::move(sections))
{
    setObjectName(QStringLiteral("inspector"));
    m_pages = new QStackedWidget(this);
    m_message = new QLabel(this);
    m_message->setObjectName(QStringLiteral("inspectorMessage"));
    m_message->setAlignment(Qt::AlignCenter);
    m_message->setWordWrap(true);
    m_pages->addWidget(m_message);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    m_content = new QWidget(scroll);
    auto* column = new QVBoxLayout(m_content);

    m_type = new QLabel(m_content);
    m_type->setObjectName(QStringLiteral("inspectorType"));
    m_type->setStyleSheet(QStringLiteral("font-weight: bold; font-size: 14px;"));
    m_issues = new QLabel(m_content);
    m_issues->setObjectName(QStringLiteral("inspectorIssues"));
    m_issues->setWordWrap(true);
    m_issues->setStyleSheet(QStringLiteral("color: #dc3c3c;"));
    m_playingNotice = new QLabel(QStringLiteral("Cette cue joue : les changements s'appliqueront à son prochain départ."), m_content);
    m_playingNotice->setObjectName(QStringLiteral("inspectorPlayingNotice"));
    m_playingNotice->setWordWrap(true);
    m_playingNotice->setVisible(false);
    column->addWidget(m_type);
    column->addWidget(m_issues);
    column->addWidget(m_playingNotice);

    auto* general = new QGroupBox(QStringLiteral("Général"), m_content);
    auto* gform = new QFormLayout(general);
    m_number = lineEdit(QStringLiteral("inspectorNumber"), general);
    m_name = lineEdit(QStringLiteral("inspectorName"), general);
    m_color = new QComboBox(general);
    m_color->setObjectName(QStringLiteral("inspectorColor"));
    for (CueColor c : kAllCueColors)
        m_color->addItem(colorChip(c), cueColorName(c), static_cast<int>(c));
    m_enabled = new QCheckBox(QStringLiteral("Activée"), general);
    m_enabled->setObjectName(QStringLiteral("inspectorEnabled"));
    gform->addRow(QStringLiteral("Numéro :"), m_number);
    gform->addRow(QStringLiteral("Nom :"), m_name);
    gform->addRow(QStringLiteral("Couleur :"), m_color);
    gform->addRow(m_enabled);
    column->addWidget(general);

    auto* timing = new QGroupBox(QStringLiteral("Minutage et enchaînement"), m_content);
    auto* tform = new QFormLayout(timing);
    m_preWait = lineEdit(QStringLiteral("inspectorPreWait"), timing);
    m_postWait = lineEdit(QStringLiteral("inspectorPostWait"), timing);
    m_continue = new QComboBox(timing);
    m_continue->setObjectName(QStringLiteral("inspectorContinue"));
    // Libellés choisis par l'auteur (0.3.1, proposition A), les mêmes vus des deux cues.
    m_continue->addItem(QStringLiteral("Attendre un GO"), static_cast<int>(ContinueMode::DoNotContinue));
    m_continue->addItem(QStringLiteral("Lancer la suivante pendant celle-ci"), static_cast<int>(ContinueMode::AutoContinue));
    m_continue->addItem(QStringLiteral("Lancer la suivante à la fin de celle-ci"), static_cast<int>(ContinueMode::AutoFollow));
    m_startMode = new QComboBox(timing);
    m_startMode->setObjectName(QStringLiteral("inspectorStartMode"));
    m_startMode->addItem(QStringLiteral("Au GO"), static_cast<int>(ContinueMode::DoNotContinue));
    m_startMode->addItem(QStringLiteral("Pendant la précédente (après sa post-attente)"), static_cast<int>(ContinueMode::AutoContinue));
    m_startMode->addItem(QStringLiteral("À la fin de la précédente"), static_cast<int>(ContinueMode::AutoFollow));
    m_continueRule = new QLabel(timing);
    m_continueRule->setObjectName(QStringLiteral("inspectorContinueRule"));
    m_continueRule->setWordWrap(true);
    tform->addRow(QStringLiteral("Pré-attente :"), m_preWait);
    tform->addRow(QStringLiteral("Post-attente :"), m_postWait);
    tform->addRow(QStringLiteral("Départ de cette cue :"), m_startMode);
    tform->addRow(QStringLiteral("Après cette cue :"), m_continue);
    tform->addRow(m_continueRule);
    column->addWidget(timing);

    m_sectionHost = new QVBoxLayout;
    column->addLayout(m_sectionHost);

    auto* notes = new QGroupBox(QStringLiteral("Notes"), m_content);
    auto* nform = new QFormLayout(notes);
    m_description = lineEdit(QStringLiteral("inspectorDescription"), notes);
    m_notes = new QPlainTextEdit(notes);
    m_notes->setObjectName(QStringLiteral("inspectorNotes"));
    m_notes->setMinimumHeight(80);
    nform->addRow(QStringLiteral("Description :"), m_description);
    nform->addRow(QStringLiteral("Notes :"), m_notes);
    column->addWidget(notes);
    column->addStretch(1);

    scroll->setWidget(m_content);
    m_pages->addWidget(scroll);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_pages);

    // Champs : chaque validation produit une commande (fusionnée pour la saisie continue).
    connect(m_number, &QLineEdit::editingFinished, this,
            [this] { commitText(m_number, [this](const Project& p, const QString& t) { return edit::number(p, m_cue, t); }); });
    connect(m_name, &QLineEdit::editingFinished, this,
            [this] { commitText(m_name, [this](const Project& p, const QString& t) { return edit::name(p, m_cue, t); }); });
    connect(m_description, &QLineEdit::editingFinished, this, [this] {
        commitText(m_description, [this](const Project& p, const QString& t) { return edit::description(p, m_cue, t); });
    });
    auto durationField = [this](QLineEdit* field, bool pre) {
        connect(field, &QLineEdit::editingFinished, this, [this, field, pre] {
            commitText(field, [this, pre](const Project& p, const QString& t) -> edit::CommandResult {
                auto d = parseDuration(t);
                if (!d)
                    return d.error();
                return pre ? edit::preWait(p, m_cue, d.value()) : edit::postWait(p, m_cue, d.value());
            });
        });
    };
    durationField(m_preWait, true);
    durationField(m_postWait, false);
    connect(m_color, &QComboBox::currentIndexChanged, this, [this] {
        if (!m_loading)
            submit(edit::color(m_dispatcher.project(), m_cue, static_cast<CueColor>(m_color->currentData().toInt())));
    });
    connect(m_enabled, &QCheckBox::toggled, this, [this](bool on) {
        if (!m_loading)
            submit(edit::enabled(m_dispatcher.project(), m_cue, on));
    });
    connect(m_continue, &QComboBox::currentIndexChanged, this, [this] {
        if (!m_loading)
            submit(edit::continueMode(m_dispatcher.project(), m_cue,
                                      static_cast<ContinueMode>(m_continue->currentData().toInt())));
    });
    // « Départ de cette cue » : change l'enchaînement de la cue précédente (le moteur ne connaît
    // que celui-là) ; une seule étape d'annulation, nommée comme l'autre réglage.
    connect(m_startMode, &QComboBox::currentIndexChanged, this, [this] {
        if (!m_loading && !m_startFrom.isNull())
            submit(edit::continueMode(m_dispatcher.project(), m_startFrom,
                                      static_cast<ContinueMode>(m_startMode->currentData().toInt())));
    });
    // Notes : validées après une courte pause de frappe, en une seule étape d'annulation.
    m_notesTimer.setSingleShot(true);
    m_notesTimer.setInterval(500);
    connect(m_notes, &QPlainTextEdit::textChanged, this, [this] {
        if (!m_loading)
            m_notesTimer.start();
    });
    connect(&m_notesTimer, &QTimer::timeout, this, &Inspector::flush);
    // Toute modification du projet (y compris annuler/rétablir) est reflétée aussitôt.
    connect(&m_dispatcher, &CommandDispatcher::projectChanged, this, &Inspector::refresh);

    showCues({}, {});
}

void Inspector::commitText(QLineEdit* field,
                           const std::function<edit::CommandResult(const Project&, const QString&)>& make)
{
    if (m_loading || !field->isModified())
        return;
    field->setModified(false);
    submit(make(m_dispatcher.project(), field->text()));
}

void Inspector::flush()
{
    // Champ en cours de saisie : le quitter émet editingFinished, et sa section valide la
    // valeur pour la cue qu'elle affiche encore.
    if (QWidget* focus = QApplication::focusWidget(); focus && isAncestorOf(focus))
        focus->clearFocus();
    if (!m_notesTimer.isActive() && m_cue.isNull())
        return;
    m_notesTimer.stop();
    const Cue* cue = m_dispatcher.project().findCue(m_cue);
    if (cue && cue->notes != m_notes->toPlainText())
        submit(edit::notes(m_dispatcher.project(), m_cue, m_notes->toPlainText()));
}

void Inspector::submit(edit::CommandResult command)
{
    if (!command.ok()) {
        emit editFailed(command.error().message);
        refresh();
        return;
    }
    if (auto r = m_dispatcher.execute(std::move(command).value()); !r.ok()) {
        emit editFailed(r.error().message);
        refresh();
    }
}

void Inspector::showCues(const std::vector<CueId>& selection, CueId current)
{
    if (current != m_cue && m_notesTimer.isActive())
        flush(); // la saisie des notes en attente va à la cue qu'elle concerne
    m_multiple = selection.size() > 1;
    if (m_multiple) {
        m_cue = {};
        m_message->setText(QStringLiteral("%1 cues sélectionnées.\nCouleur et activation : menu Cue ou clic droit.")
                               .arg(selection.size()));
        m_pages->setCurrentIndex(0);
        return;
    }
    m_cue = current;
    refresh();
}

void Inspector::setReadOnly(bool readOnly)
{
    m_readOnly = readOnly;
    m_content->setEnabled(!readOnly);
}

void Inspector::refresh()
{
    if (m_multiple)
        return; // sélection multiple : message seulement
    const Project& p = m_dispatcher.project();
    const Cue* cue = p.findCue(m_cue);
    if (!cue) {
        m_message->setText(QStringLiteral("Aucune cue sélectionnée."));
        m_pages->setCurrentIndex(0);
        return;
    }
    m_loading = true;
    m_pages->setCurrentIndex(1);
    const ICueType* type = p.types().find(cue->type());
    m_type->setText(type ? type->displayName() : QStringLiteral("Type inconnu « %1 »").arg(cue->type()));

    QStringList issues;
    for (const ValidationIssue& issue : validateCue(p, *cue))
        issues << issue.message;
    m_issues->setText(issues.join(QLatin1Char('\n')));
    m_issues->setVisible(!issues.isEmpty());

    auto setText = [](QLineEdit* field, const QString& text) {
        if (!field->hasFocus() || !field->isModified()) {
            field->setText(text);
            field->setModified(false);
        }
    };
    setText(m_number, cue->number.text());
    setText(m_name, cue->name);
    setText(m_preWait, formatDuration(cue->preWait));
    setText(m_postWait, formatDuration(cue->postWait));
    setText(m_description, cue->description);
    m_color->setCurrentIndex(m_color->findData(static_cast<int>(cue->color)));
    m_enabled->setChecked(cue->enabled);
    m_continue->setCurrentIndex(m_continue->findData(static_cast<int>(cue->continueMode)));
    // Départ de cette cue : l'enchaînement de la précédente (sœur qui démarre la plus proche).
    const auto from = previousStarter(p, cue->id());
    const Cue* previous = from ? p.findCue(*from) : nullptr;
    m_startFrom = previous ? previous->id() : CueId();
    m_startMode->setCurrentIndex(m_startMode->findData(static_cast<int>(previous ? previous->continueMode : ContinueMode::DoNotContinue)));
    m_startMode->setToolTip(previous ? QStringLiteral("Règle l'enchaînement de la cue précédente, « %1 ».").arg(cueLabel(*previous))
                                     : QStringLiteral("Première cue de sa liste ou de son groupe : elle démarre au GO, ou avec son groupe."));
    m_startMode->setEnabled(previous != nullptr);
    if (!m_notes->hasFocus() && m_notes->toPlainText() != cue->notes)
        m_notes->setPlainText(cue->notes);

    // Règle d'enchaînement affichée, selon le conteneur (ARCHITECTURE §4.5).
    QString rule;
    switch (cue->continueMode) {
    case ContinueMode::DoNotContinue: rule = QStringLiteral("La cue suivante attend un GO."); break;
    case ContinueMode::AutoContinue:
        rule = QStringLiteral("La cue suivante part au début de l'action de celle-ci, plus la post-attente.");
        break;
    case ContinueMode::AutoFollow:
        rule = QStringLiteral("La cue suivante part à la fin de celle-ci, plus la post-attente.");
        break;
    }
    if (const auto loc = p.locationOf(cue->id()); loc && !loc->parent.isList()) {
        const auto* g = p.findCue(loc->parent.groupId())->paramsAs<GroupParams>();
        if (g && g->mode == GroupMode::Parallel)
            rule += QStringLiteral(" Dans un groupe parallèle, l'enchaînement est ignoré quand le groupe lance ses cues.");
        else if (g && cue->continueMode == ContinueMode::DoNotContinue)
            rule = QStringLiteral("Dans un groupe séquentiel, la cue suivante part à la fin de celle-ci, plus la "
                                  "post-attente.");
    }
    m_continueRule->setText(rule);

    // Section du type : recréée quand le type change, sinon rechargée.
    if (cue->type() != m_sectionType || (!m_section && type)) {
        delete m_section;
        m_section = m_sections->create(cue->type(), [this](edit::CommandResult c) { submit(std::move(c)); }, m_content);
        m_sectionType = cue->type();
        if (m_section) {
            m_sectionHost->addWidget(m_section);
            connect(m_section, &InspectorSection::mediaFileRequested, this, &Inspector::mediaFileRequested);
        }
    }
    if (m_section) {
        m_section->load(p, *cue);
        const QString file = mediaPath(*cue);
        m_section->setMediaInfo(file.isEmpty() || !m_mediaInfo ? std::nullopt : m_mediaInfo(file));
    }
    // Type inconnu : rien n'est modifiable, pour ne pas réécrire une cue que ce logiciel ne comprend pas.
    m_content->setEnabled(!m_readOnly && type != nullptr);
    m_loading = false;
}

} // namespace cueba::ui
