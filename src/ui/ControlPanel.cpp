#include "ControlPanel.h"

#include "SeekBar.h"
#include "Theme.h"

#include <QAction>
#include <QComboBox>
#include <QHBoxLayout>
#include <QEvent>
#include <QLabel>
#include <QLineEdit>
#include <QFontDatabase>
#include <QPushButton>
#include <QSignalBlocker>
#include <QResizeEvent>
#include <QToolButton>
#include <QVBoxLayout>

namespace cueba::ui {

namespace {

QToolButton* bigButton(QAction* action, const QString& objectName, unsigned color, int width, QWidget* parent)
{
    auto* b = new QToolButton(parent);
    b->setObjectName(objectName);
    b->setDefaultAction(action);
    b->setToolButtonStyle(Qt::ToolButtonTextOnly);
    b->setMinimumSize(width, 56);
    b->setStyleSheet(QStringLiteral("QToolButton { font-size: 16px; font-weight: bold; border-radius: 6px; "
                                    "border: 2px solid #%1; background: #%2; color: white; padding: 4px 10px; }"
                                    "QToolButton:disabled { border-color: #3a3d45; background: #24262c; color: #6b707a; }"
                                    "QToolButton:pressed { background: #%1; }")
                         .arg(color, 6, 16, QLatin1Char('0'))
                         .arg(QColor(color).darker(220).rgb() & 0xffffff, 6, 16, QLatin1Char('0')));
    return b;
}

} // namespace

ControlPanel::ControlPanel(const Actions& actions, QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("controlPanel"));
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(bigButton(actions.go, QStringLiteral("goButton"), theme::kAccent, 140, this));
    buttons->addWidget(bigButton(actions.stop, QStringLiteral("stopButton"), theme::kMuted, 90, this));
    buttons->addWidget(bigButton(actions.stopAll, QStringLiteral("stopAllButton"), theme::kWaiting, 110, this));
    buttons->addWidget(bigButton(actions.panic, QStringLiteral("panicButton"), theme::kShow, 110, this));
    if (actions.pauseTarget && actions.pauseAll) {
        buttons->addSpacing(16);
        buttons->addWidget(bigButton(actions.pauseTarget, QStringLiteral("pauseTargetButton"), theme::kMuted, 150, this));
        buttons->addWidget(bigButton(actions.pauseAll, QStringLiteral("pauseAllButton"), theme::kMuted, 150, this));
    }
    buttons->addSpacing(16);
    buttons->addWidget(bigButton(actions.previous, QStringLiteral("previousButton"), theme::kMuted, 90, this));
    buttons->addWidget(bigButton(actions.next, QStringLiteral("nextButton"), theme::kMuted, 90, this));
    buttons->addStretch(1);
    // Vumètres généraux, à droite des boutons, toujours visibles.
    m_resetPeaks = actions.resetPeaks;
    m_outputArea = new QWidget(this);
    m_outputArea->setObjectName(QStringLiteral("outputMeters"));
    auto* outputs = new QHBoxLayout(m_outputArea);
    outputs->setContentsMargins(0, 0, 0, 0);
    m_noOutput = new QLabel(QStringLiteral("Aucune sortie ouverte"), m_outputArea);
    outputs->addWidget(m_noOutput);
    buttons->addWidget(m_outputArea);
    auto* reset = new QToolButton(this);
    reset->setObjectName(QStringLiteral("resetPeaksButton"));
    reset->setDefaultAction(actions.resetPeaks);
    buttons->addWidget(reset);

    m_next = new QLabel(this);
    m_next->setObjectName(QStringLiteral("nextCueLabel"));
    m_next->setStyleSheet(QStringLiteral("font-size: 15px; font-weight: bold;"));
    m_running = new QLabel(this);
    m_running->setObjectName(QStringLiteral("runningLabel"));
    m_error = new QLabel(this);
    m_error->setObjectName(QStringLiteral("lastErrorLabel"));
    m_error->setStyleSheet(QStringLiteral("color: #%1;").arg(theme::kFailure, 6, 16, QLatin1Char('0')));
    // Une seule ligne, tronquée par « … » : un message long ne déborde jamais sur les boutons
    // (constaté en P3-1). Le texte complet est dans l'infobulle et dans le journal.
    m_error->setWordWrap(false);
    m_error->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto* info = new QHBoxLayout;
    info->addWidget(m_next, 2);
    info->addWidget(m_running, 1);
    info->addWidget(m_error, 3);

    // Cible du transport : ce que les commandes de transport (étape 6b) viseront. Elle n'est
    // jamais remplacée en silence : choix explicite, ou GO quand aucune cible ne joue.
    m_targetTitle = new QLabel(this);
    m_targetTitle->setObjectName(QStringLiteral("transportTargetLabel"));
    m_targetTitle->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: bold;"));
    m_targetTitle->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_targetTimes = new QLabel(this);
    m_targetTimes->setObjectName(QStringLiteral("transportTimesLabel"));
    // Police à chasse fixe du système (macOS n'a pas de famille « monospace » : Qt la cherchait
    // au démarrage, 60 à 90 ms perdues d'après les journaux du Mac).
    QFont times = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    times.setPixelSize(16);
    m_targetTimes->setFont(times);
    // Barre de la cible, qui sert aussi à s'y déplacer (6b) ; cadenas (Mode Spectacle, préférence) ;
    // « Aller à » ; « Relancer à… » après un échec.
    m_targetBar = new SeekBar(this);
    connect(m_targetBar, &SeekBar::seekStarted, this, [this] { m_gestureCue = m_targetCue; });
    connect(m_targetBar, &SeekBar::seekRequested, this, [this](Duration position) {
        const QString cue = std::exchange(m_gestureCue, {});
        if (m_seekLock && m_unlockSeek->isChecked()) {
            m_unlockSeek->defaultAction()->setChecked(false); // un seul saut, puis verrouillée de nouveau
            updateSeekLock();
        }
        emit seekRequested(cue, position);
    });
    connect(m_targetBar, &SeekBar::lockedClick, this, &ControlPanel::lockedSeekClick);
    connect(m_targetBar, &SeekBar::seekCancelled, this, [this] {
        m_gestureCue.clear();
        emit seekCancelled();
    });
    // Cadenas : une action réelle de la fenêtre (règle I2), cochable, portée par le bouton.
    QAction* unlock = actions.unlockSeekBar ? actions.unlockSeekBar : new QAction(this);
    unlock->setCheckable(true);
    unlock->setText(QStringLiteral("Barre verrouillée"));
    unlock->setToolTip(QStringLiteral("Barre de saut verrouillée (Mode Spectacle) : cliquez pour la déverrouiller le "
                                      "temps d'un seul saut"));
    connect(unlock, &QAction::triggered, this, [this] { updateSeekLock(); });
    m_unlockSeek = new QToolButton(this);
    m_unlockSeek->setObjectName(QStringLiteral("transportSeekUnlock"));
    m_unlockSeek->setDefaultAction(unlock);
    m_unlockSeek->setVisible(false);
    m_goTo = new QLineEdit(this);
    m_goTo->setObjectName(QStringLiteral("transportGoTo"));
    m_goTo->setPlaceholderText(QStringLiteral("Aller à (mm:ss.t)"));
    m_goTo->setToolTip(QStringLiteral("Position dans la passe en cours de la cible, à partir de son Début (01:23.4, 83.4)"));
    m_goTo->setMaximumWidth(130);
    m_goTo->installEventFilter(this);
    connect(m_goTo, &QLineEdit::textEdited, this, [this] {
        if (m_gestureCue.isEmpty())
            m_gestureCue = m_targetCue;
    });
    connect(m_goTo, &QLineEdit::returnPressed, this, &ControlPanel::submitGoTo);
    m_goToButton = new QPushButton(QStringLiteral("Aller"), this);
    m_goToButton->setObjectName(QStringLiteral("transportGoToButton"));
    connect(m_goToButton, &QPushButton::clicked, this, &ControlPanel::submitGoTo);
    m_restart = new QToolButton(this);
    m_restart->setObjectName(QStringLiteral("transportRestartButton"));
    if (actions.restartAtFailure) {
        m_restart->setDefaultAction(actions.restartAtFailure);
        const auto follow = [this, a = actions.restartAtFailure] { m_restart->setVisible(a->isEnabled()); };
        connect(actions.restartAtFailure, &QAction::changed, this, follow);
        follow();
    } else {
        m_restart->setVisible(false);
    }
    m_targetChoice = new QComboBox(this);
    m_targetChoice->setObjectName(QStringLiteral("transportTargetChoice"));
    m_targetChoice->setToolTip(QStringLiteral("Cible du transport parmi les cues en cours"));
    m_targetChoice->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    connect(m_targetChoice, &QComboBox::activated, this, [this](int i) {
        if (const QString id = m_targetChoice->itemData(i).toString(); !id.isEmpty())
            emit targetChosen(id);
    });
    auto* targetRow = new QHBoxLayout;
    m_targetCaption = new QLabel(this);
    m_targetCaption->setObjectName(QStringLiteral("transportCaptionLabel"));
    targetRow->addWidget(m_targetCaption);
    targetRow->addWidget(m_targetTitle, 3);
    targetRow->addWidget(m_targetTimes, 3);
    m_targetMeter = new LevelMeter(Qt::Horizontal, this);
    m_targetMeter->setObjectName(QStringLiteral("transportMeter"));
    m_targetMeter->setFixedWidth(160);
    connect(m_targetMeter, &LevelMeter::clipResetRequested, this, [this] { m_resetPeaks->trigger(); });
    targetRow->addWidget(m_targetMeter);
    targetRow->addWidget(m_targetChoice, 1);

    auto* layout = new QVBoxLayout(this);
    layout->addLayout(buttons);
    layout->addLayout(info);
    layout->addLayout(targetRow);
    auto* seekRow = new QHBoxLayout;
    seekRow->addWidget(m_unlockSeek);
    seekRow->addWidget(m_targetBar, 1);
    seekRow->addWidget(m_goTo);
    seekRow->addWidget(m_goToButton);
    seekRow->addWidget(m_restart);
    layout->addLayout(seekRow);
    setNextCue({});
    setRunningCount(0);
    setLastError({});
    setTarget(std::nullopt);
    setTargetChoices({}, {});
}

void ControlPanel::setTarget(const std::optional<TargetView>& view)
{
    const bool selection = view && view->kind == TargetView::Kind::Selection;
    const bool live = view && !selection && view->outcome.isEmpty();
    m_targetCaption->setText(selection ? QStringLiteral("Sélection :") : QStringLiteral("Cible :"));
    // Sélection (aucune cue ne joue) : atténuée, pour ne jamais la confondre avec une cible.
    const QString muted = QStringLiteral("color: #%1;").arg(theme::kMuted, 6, 16, QLatin1Char('0'));
    m_targetTitle->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: bold;") + (live ? QString() : muted));
    m_targetTimes->setStyleSheet(live ? QString() : muted);
    m_targetCue = view && !selection ? view->cueId : QString();
    const bool seekable = live && view->passLength.has_value();
    m_targetBar->setSeekLength(seekable ? view->passLength : std::nullopt);
    m_goTo->setEnabled(seekable);
    m_goToButton->setEnabled(seekable);
    if (!view) {
        m_targetTitle->setText(QStringLiteral("aucune"));
        m_targetTitle->setToolTip({});
        m_targetTimes->clear();
        m_targetBar->setFraction(-1.0);
        m_targetBar->setEnabled(false);
        return;
    }
    m_targetTitle->setText(view->title);
    m_targetTitle->setToolTip(view->title);
    QString times = view->outcome.isEmpty() ? view->times : view->outcome;
    if (view->paused)
        times = QStringLiteral("En pause · %1").arg(times);
    m_targetTimes->setText(times);
    m_targetTimes->setToolTip(view->times);
    m_targetBar->setEnabled(live); // commandes de transport actives seulement sur une cible qui joue
    // La barre montre la passe en cours quand elle est connue (là où le saut se fait).
    m_targetBar->setFraction(view->passFraction >= 0 ? view->passFraction : view->fraction);
    m_targetBar->setColor(view->paused || !live ? (live ? theme::kWaiting : theme::kMuted) : theme::kRunning);
}

void ControlPanel::setSeekLock(bool active)
{
    if (active == m_seekLock)
        return;
    m_seekLock = active;
    m_unlockSeek->defaultAction()->setChecked(false);
    updateSeekLock();
}

void ControlPanel::updateSeekLock()
{
    m_unlockSeek->setVisible(m_seekLock);
    const bool locked = m_seekLock && !m_unlockSeek->isChecked();
    m_unlockSeek->defaultAction()->setText(locked ? QStringLiteral("Barre verrouillée") : QStringLiteral("Déverrouillée (1 saut)"));
    m_targetBar->setLocked(locked);
}

void ControlPanel::submitGoTo()
{
    const QString text = m_goTo->text().trimmed();
    if (text.isEmpty())
        return;
    const QString cue = m_gestureCue.isEmpty() ? m_targetCue : std::exchange(m_gestureCue, {});
    m_goTo->clear();
    emit goToRequested(cue, text);
}

bool ControlPanel::eventFilter(QObject* watched, QEvent* event)
{
    // La cible est notée quand l'opérateur commence à saisir (et non quand il valide).
    if (watched == m_goTo && event->type() == QEvent::FocusIn && m_gestureCue.isEmpty())
        m_gestureCue = m_targetCue;
    if (watched == m_goTo && event->type() == QEvent::FocusOut && m_goTo->text().isEmpty())
        m_gestureCue.clear();
    return QWidget::eventFilter(watched, event);
}

void ControlPanel::setOutputMeters(const std::vector<OutputMeterView>& outputs)
{
    QStringList names;
    std::vector<size_t> counts;
    for (const auto& o : outputs) {
        names << o.name;
        counts.push_back(o.channels.size());
    }
    bool same = names == m_outputNames && counts.size() == m_outputMeters.size();
    for (size_t i = 0; same && i < counts.size(); ++i)
        same = counts[i] == m_outputMeters[i].size();
    if (!same) { // sorties ouvertes ou fermées : les barres sont reconstruites
        m_outputMeters.clear(); // les barres appartiennent à leur groupe, supprimé ci-dessous
        const auto toDelete = m_outputArea->findChildren<QWidget*>(QStringLiteral("outputMeterGroup"), Qt::FindDirectChildrenOnly);
        for (QWidget* w : toDelete)
            delete w;
        auto* layout = static_cast<QHBoxLayout*>(m_outputArea->layout());
        for (size_t i = 0; i < outputs.size(); ++i) {
            auto* group = new QWidget(m_outputArea);
            group->setObjectName(QStringLiteral("outputMeterGroup"));
            auto* v = new QVBoxLayout(group);
            v->setContentsMargins(4, 0, 4, 0);
            v->setSpacing(2);
            auto* bars = new QHBoxLayout;
            bars->setSpacing(2);
            std::vector<LevelMeter*> meters;
            for (size_t c = 0; c < outputs[i].channels.size(); ++c) {
                auto* m = new LevelMeter(Qt::Vertical, group);
                m->setObjectName(QStringLiteral("outputMeter_%1_%2").arg(i).arg(c));
                m->setFixedSize(12, 64);
                connect(m, &LevelMeter::clipResetRequested, this, [this] { m_resetPeaks->trigger(); });
                bars->addWidget(m);
                meters.push_back(m);
            }
            v->addLayout(bars);
            auto* name = new QLabel(group);
            name->setText(name->fontMetrics().elidedText(outputs[i].name, Qt::ElideRight, 90));
            name->setToolTip(outputs[i].name);
            name->setStyleSheet(QStringLiteral("font-size: 10px;"));
            v->addWidget(name);
            layout->addWidget(group);
            m_outputMeters.push_back(std::move(meters));
        }
        m_outputNames = names;
        m_noOutput->setVisible(outputs.empty());
    }
    for (size_t i = 0; i < outputs.size(); ++i)
        for (size_t c = 0; c < outputs[i].channels.size(); ++c)
            m_outputMeters[i][c]->setReading(outputs[i].channels[c]);
}

void ControlPanel::setTargetMeter(const std::optional<MeterReading>& reading)
{
    m_targetMeter->setReading(reading);
}

void ControlPanel::setTargetChoices(const std::vector<std::pair<QString, QString>>& choices, const QString& current)
{
    const QSignalBlocker block(m_targetChoice);
    m_targetChoice->clear();
    if (choices.empty())
        m_targetChoice->addItem(QStringLiteral("(aucune cue en cours)"));
    for (const auto& [id, label] : choices)
        m_targetChoice->addItem(label, id);
    const int i = m_targetChoice->findData(current);
    m_targetChoice->setCurrentIndex(i < 0 ? 0 : i);
    m_targetChoice->setEnabled(!choices.empty());
}

void ControlPanel::setNextCue(const QString& text)
{
    m_next->setText(text.isEmpty() ? QStringLiteral("Prochaine : aucune") : QStringLiteral("Prochaine : %1").arg(text));
}

void ControlPanel::setRunningCount(int count)
{
    m_running->setText(count == 0 ? QStringLiteral("Aucune cue en cours")
                                  : count == 1 ? QStringLiteral("1 cue en cours")
                                               : QStringLiteral("%1 cues en cours").arg(count));
}

void ControlPanel::setLastError(const QString& message)
{
    m_errorText = message.isEmpty() ? QString() : QStringLiteral("Dernière erreur : %1").arg(message);
    m_error->setToolTip(m_errorText);
    updateErrorText();
}

void ControlPanel::updateErrorText()
{
    m_error->setText(m_error->fontMetrics().elidedText(m_errorText, Qt::ElideRight, std::max(m_error->width(), 40)));
}

void ControlPanel::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    updateErrorText();
}

} // namespace cueba::ui
