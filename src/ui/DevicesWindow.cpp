#include "DevicesWindow.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <set>

namespace cueba::ui {

namespace {

constexpr int kCorrectionSettleMs = 600; // pause des flèches avant d'appliquer la correction

QTableWidgetItem* textItem(const QString& text, const QString& tip = {})
{
    auto* item = new QTableWidgetItem(text);
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    if (!tip.isEmpty())
        item->setToolTip(tip);
    return item;
}

QString channelRange(int first, int count)
{
    return count == 1 ? QStringLiteral("canal %1").arg(first) : QStringLiteral("canaux %1 à %2").arg(first).arg(first + count - 1);
}

QString stateText(OutputPatchState s)
{
    switch (s) {
    case OutputPatchState::Patched: return QStringLiteral("Reliée");
    case OutputPatchState::DeviceAbsent: return QStringLiteral("Périphérique absent");
    case OutputPatchState::NotEnoughChannels: return QStringLiteral("Canaux insuffisants");
    case OutputPatchState::Unpatched: return QStringLiteral("Non reliée");
    }
    return {};
}

} // namespace

DevicesWindow::DevicesWindow(Context context, QWidget* parent) : QDialog(parent), m_c(std::move(context))
{
    setObjectName(QStringLiteral("devicesWindow"));
    setWindowTitle(QStringLiteral("Périphériques — Cueba - Libre"));
    setModal(false);
    resize(980, 620);
    auto* layout = new QVBoxLayout(this);

    auto* devicesBox = new QGroupBox(QStringLiteral("Périphériques audio de cette machine"), this);
    auto* devicesLayout = new QVBoxLayout(devicesBox);
    m_devices = new QTableWidget(0, DevColumnCount, devicesBox);
    m_devices->setObjectName(QStringLiteral("devicesTable"));
    m_devices->setHorizontalHeaderLabels({QStringLiteral("Périphérique"), QStringLiteral("État"), QStringLiteral("Canaux"),
                                          QStringLiteral("Noms des canaux"), QStringLiteral("Format en cours"),
                                          QStringLiteral("Décrochages"), QStringLiteral("Utilisé par ce projet"),
                                          QStringLiteral("Correction du retard")});
    m_devices->horizontalHeaderItem(DevCorrection)
        ->setToolTip(QStringLiteral("Synchronisation entre cartes : retard à ajouter à celui annoncé par le système (négatif : à "
                                    "retirer), mesuré en enregistrant les cartes ensemble. Sans effet avec une seule carte."));
    m_devices->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_devices->horizontalHeader()->setStretchLastSection(true);
    m_devices->verticalHeader()->setVisible(false);
    m_devices->setSelectionMode(QAbstractItemView::NoSelection);
    devicesLayout->addWidget(m_devices);
    auto* devicesHelp = new QLabel(QStringLiteral("Liste réelle du système (PipeWire), relue d'elle-même quand un périphérique est "
                                                  "branché ou débranché. « Format en cours » et « Décrochages » ne concernent que les "
                                                  "périphériques ouverts par Cueba - Libre."),
                                   devicesBox);
    devicesHelp->setWordWrap(true);
    devicesLayout->addWidget(devicesHelp);
    layout->addWidget(devicesBox, 1);

    auto* outputsBox = new QGroupBox(QStringLiteral("Sorties audio du projet et patch de cette machine"), this);
    auto* outputsLayout = new QVBoxLayout(outputsBox);
    m_outputs = new QTableWidget(0, OutColumnCount, outputsBox);
    m_outputs->setObjectName(QStringLiteral("outputsTable"));
    m_outputs->setHorizontalHeaderLabels({QStringLiteral("Sortie"), QStringLiteral("Canaux"), QStringLiteral("Périphérique"),
                                          QStringLiteral("Premier canal"), QStringLiteral("État"), QStringLiteral("Proposition")});
    m_outputs->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_outputs->horizontalHeader()->setStretchLastSection(true);
    m_outputs->verticalHeader()->setVisible(false);
    m_outputs->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_outputs->setSelectionMode(QAbstractItemView::SingleSelection);
    outputsLayout->addWidget(m_outputs);
    auto* outputsHelp = new QLabel(QStringLiteral("Les sorties appartiennent au projet (nom et nombre de canaux). Le périphérique et le "
                                                  "premier canal sont propres à cette machine et ne sont jamais écrits dans le projet. "
                                                  "Une sortie occupe des canaux qui se suivent. Une sortie non reliée ne joue nulle "
                                                  "part : ses cues échouent."),
                                   outputsBox);
    outputsHelp->setWordWrap(true);
    outputsLayout->addWidget(outputsHelp);
    auto* buttons = new QHBoxLayout;
    m_add = new QPushButton(QStringLiteral("Ajouter une sortie"), outputsBox);
    m_add->setObjectName(QStringLiteral("devicesAddOutput"));
    m_remove = new QPushButton(QStringLiteral("Supprimer la sortie…"), outputsBox);
    m_remove->setObjectName(QStringLiteral("devicesRemoveOutput"));
    m_applyAll = new QPushButton(outputsBox);
    m_applyAll->setObjectName(QStringLiteral("devicesApplyAllProposals"));
    buttons->addWidget(m_add);
    buttons->addWidget(m_remove);
    buttons->addStretch(1);
    buttons->addWidget(m_applyAll);
    outputsLayout->addLayout(buttons);
    layout->addWidget(outputsBox, 1);
    connect(m_add, &QPushButton::clicked, this, &DevicesWindow::addOutput);
    connect(m_remove, &QPushButton::clicked, this, &DevicesWindow::removeOutput);
    connect(m_applyAll, &QPushButton::clicked, this, [this] { report(m_c.applyProposals(m_c.proposals())); });

    m_lockNote = new QLabel(QStringLiteral("Mode Spectacle : patch et sorties verrouillés (consultation seulement)."), this);
    m_lockNote->setObjectName(QStringLiteral("devicesLockNote"));
    m_lockNote->setStyleSheet(QStringLiteral("color: #b45309; font-weight: bold;"));
    layout->addWidget(m_lockNote);
    m_message = new QLabel(this);
    m_message->setObjectName(QStringLiteral("devicesMessage"));
    m_message->setWordWrap(true);
    m_message->setStyleSheet(QStringLiteral("color: #b91c1c;"));
    layout->addWidget(m_message);

    auto* bottom = new QDialogButtonBox(QDialogButtonBox::Close, this);
    bottom->button(QDialogButtonBox::Close)->setText(QStringLiteral("Fermer"));
    auto* refreshButton = bottom->addButton(QStringLiteral("Actualiser"), QDialogButtonBox::ActionRole);
    refreshButton->setObjectName(QStringLiteral("devicesRefresh"));
    connect(refreshButton, &QPushButton::clicked, this, &DevicesWindow::refresh);
    connect(bottom, &QDialogButtonBox::rejected, this, &QDialog::close);
    layout->addWidget(bottom);
    refreshNow();
}

void DevicesWindow::refresh()
{
    // Toujours différé et regroupé : une modification faite depuis un widget de la table ne le
    // détruit jamais pendant son propre signal ; plusieurs demandes donnent un seul remplissage.
    if (m_refreshPending)
        return;
    m_refreshPending = true;
    QTimer::singleShot(0, this, &DevicesWindow::refreshNow);
}

void DevicesWindow::keyPressEvent(QKeyEvent* event)
{
    // Entrée valide le champ en cours (correction du retard, etc.) et rien d'autre : sans cela,
    // QDialog l'envoie au bouton par défaut (« Ajouter une sortie »). Un bouton qui a le focus
    // traite Entrée lui-même, avant ce passage.
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        event->accept();
        return;
    }
    QDialog::keyPressEvent(event);
}

void DevicesWindow::refreshNow()
{
    m_refreshPending = false;
    m_filling = true;
    const bool locked = m_c.locked();
    m_lockNote->setVisible(locked);
    fillDevices();
    fillOutputs();
    const auto proposals = m_c.proposals();
    m_applyAll->setText(QStringLiteral("Appliquer les propositions (%1)").arg(proposals.size()));
    m_applyAll->setEnabled(!locked && !proposals.empty());
    m_add->setEnabled(!locked);
    m_remove->setEnabled(!locked && !m_c.project().audioOutputs().empty());
    m_filling = false;
}

void DevicesWindow::fillDevices()
{
    const std::vector<AudioDeviceInfo> devices = m_c.devices();
    const AudioDiagnostics diagnostics = m_c.diagnostics();
    const PatchResolution& patch = m_c.patch();
    const Project& project = m_c.project();

    struct Row {
        QString id;
        const AudioDeviceInfo* info = nullptr;
    };
    std::vector<Row> rows;
    std::set<QString> seen;
    for (const AudioDeviceInfo& d : devices)
        if (seen.insert(d.persistentId).second)
            rows.push_back({d.persistentId, &d});
    for (const OutputPatchStatus& s : patch.outputs) // reliés mais absents de la liste : montrés aussi
        if (s.point && seen.insert(s.point->device).second)
            rows.push_back({s.point->device, nullptr});

    m_devices->setRowCount(static_cast<int>(rows.size()));
    const QLocale fr(QLocale::French);
    for (int r = 0; r < static_cast<int>(rows.size()); ++r) {
        const Row& row = rows[static_cast<size_t>(r)];
        QStringList users;
        for (const OutputPatchStatus& s : patch.outputs)
            if (s.point && s.point->device == row.id)
                users << QStringLiteral("« %1 » (%2, %3 cue(s))")
                             .arg(s.outputName, channelRange(s.point->firstChannel, s.channels))
                             .arg(cuesUsingAudioOutput(project, s.output).size());
        const bool present = row.info && row.info->connected;
        QString state = present ? QStringLiteral("Présent") : QStringLiteral("Absent");
        if (!users.isEmpty())
            state += QStringLiteral(" — utilisé");
        auto* stateItem = textItem(state);
        if (!present)
            stateItem->setForeground(QColor(0xb9, 0x1c, 0x1c));
        QString name = row.info && !row.info->name.isEmpty() ? row.info->name : QString();
        for (const OutputPatchStatus& s : patch.outputs) // absent : dernier nom lisible connu (K31)
            if (name.isEmpty() && s.point && s.point->device == row.id && !s.deviceName.isEmpty())
                name = s.deviceName;
        m_devices->setItem(r, DevName, textItem(name.isEmpty() ? row.id : name, row.id));
        m_devices->setItem(r, DevState, stateItem);
        m_devices->setItem(r, DevChannels, textItem(row.info ? QString::number(row.info->maxOutputChannels) : QStringLiteral("?")));
        m_devices->setItem(r, DevChannelNames,
                           textItem(row.info && !row.info->channelNames.empty()
                                        ? [&] {
                                              QStringList names;
                                              for (size_t i = 0; i < row.info->channelNames.size(); ++i)
                                                  names << QStringLiteral("%1 : %2").arg(i + 1).arg(row.info->channelNames[i]);
                                              return names.join(QStringLiteral(", "));
                                          }()
                                        : QStringLiteral("non fournis")));
        QString format = QStringLiteral("—");
        QString xruns = QStringLiteral("—");
        for (const AudioDeviceDiagnostics& d : diagnostics.devices)
            if (d.persistentId == row.id) {
                format = QStringLiteral("%1 Hz, tampon de %2 trames").arg(fr.toString(d.sampleRate)).arg(d.bufferFrames);
                if (d.reportedLatency)
                    format += QStringLiteral(", latence %1 ms").arg(fr.toString(double(d.reportedLatency->count()) / 1000.0, 'f', 1));
                // Compteurs réels (étape 8) : appels en retard et voix sous-alimentées.
                xruns = QStringLiteral("%1 en retard · %2 sous-alim.").arg(d.lateRenders).arg(d.voiceUnderruns);
            }
        m_devices->setItem(r, DevFormat, textItem(format));
        m_devices->setItem(r, DevXruns, textItem(xruns));
        m_devices->setItem(r, DevUsedBy, textItem(users.isEmpty() ? QStringLiteral("—") : users.join(QStringLiteral(" ; "))));
        // Correction du retard : le champ en cours de saisie n'est jamais remplacé.
        auto* spin = qobject_cast<QDoubleSpinBox*>(m_devices->cellWidget(r, DevCorrection));
        if (!spin || spin->property("device").toString() != row.id) {
            spin = new QDoubleSpinBox(m_devices);
            spin->setObjectName(QStringLiteral("latencyCorrection"));
            spin->setProperty("device", row.id);
            spin->setRange(-1000.0, 1000.0);
            spin->setDecimals(2);
            spin->setSingleStep(0.1);
            spin->setSuffix(QStringLiteral(" ms"));
            spin->setKeyboardTracking(false);
            // Appliquée à la fin de la saisie (Entrée, sortie du champ) ou après une pause des
            // flèches et de la molette : une seule application, pas une par pas de 0,1 ms.
            auto* settle = new QTimer(spin);
            settle->setSingleShot(true);
            settle->setInterval(kCorrectionSettleMs);
            const auto apply = [this, spin, settle] {
                settle->stop();
                if (m_filling || !m_c.setLatencyCorrection)
                    return;
                const QString device = spin->property("device").toString();
                const Duration value(std::llround(spin->value() * 1000.0));
                if (m_c.latencyCorrection && m_c.latencyCorrection(device) == value)
                    return;
                report(m_c.setLatencyCorrection(device, value));
            };
            connect(spin, &QDoubleSpinBox::valueChanged, settle, [this, settle] {
                if (!m_filling)
                    settle->start();
            });
            connect(settle, &QTimer::timeout, this, apply);
            connect(spin, &QDoubleSpinBox::editingFinished, this, apply);
            m_devices->setCellWidget(r, DevCorrection, spin);
        }
        if (!spin->hasFocus() && m_c.latencyCorrection)
            spin->setValue(double(m_c.latencyCorrection(row.id).count()) / 1000.0);
        spin->setEnabled(!m_c.locked());
    }
}

void DevicesWindow::fillOutputs()
{
    const std::vector<AudioDeviceInfo> devices = m_c.devices();
    const PatchResolution& patch = m_c.patch();
    const std::vector<PatchProposal> proposals = m_c.proposals();
    const bool locked = m_c.locked();
    const int row0 = m_outputs->currentRow();
    m_outputs->clearContents();
    m_outputs->setRowCount(static_cast<int>(patch.outputs.size()));
    for (int r = 0; r < static_cast<int>(patch.outputs.size()); ++r) {
        const OutputPatchStatus& s = patch.outputs[static_cast<size_t>(r)];
        const AudioOutputDefId id = s.output;

        auto* name = new QLineEdit(s.outputName, m_outputs);
        name->setObjectName(QStringLiteral("outputName"));
        name->setEnabled(!locked);
        connect(name, &QLineEdit::editingFinished, this, [this, id, name] {
            const AudioOutputDef* def = m_c.project().findAudioOutput(id);
            if (def && name->text().trimmed() != def->name)
                report(m_c.submit(edit::renameAudioOutput(m_c.project(), id, name->text())));
        });
        m_outputs->setCellWidget(r, OutName, name);

        auto* channels = new QSpinBox(m_outputs);
        channels->setObjectName(QStringLiteral("outputChannels"));
        channels->setRange(1, kMaxAudioChannels);
        channels->setValue(s.channels);
        channels->setEnabled(!locked);
        connect(channels, &QSpinBox::editingFinished, this, [this, id, channels] {
            const AudioOutputDef* def = m_c.project().findAudioOutput(id);
            if (def && channels->value() != def->channels)
                report(m_c.submit(edit::audioOutputChannels(m_c.project(), id, channels->value())));
        });
        m_outputs->setCellWidget(r, OutChannels, channels);

        auto* first = new QSpinBox(m_outputs);
        first->setObjectName(QStringLiteral("outputFirstChannel"));
        first->setRange(1, 256);
        first->setValue(s.point ? s.point->firstChannel : 1);
        first->setEnabled(!locked && s.point.has_value());

        auto* device = new QComboBox(m_outputs);
        device->setObjectName(QStringLiteral("outputDevice"));
        device->addItem(QStringLiteral("(non reliée)"), QString());
        bool found = !s.point;
        for (const AudioDeviceInfo& d : devices) {
            device->addItem(QStringLiteral("%1 — %2 canaux%3")
                                .arg(d.name.isEmpty() ? d.persistentId : d.name)
                                .arg(d.maxOutputChannels)
                                .arg(d.connected ? QString() : QStringLiteral(" (absent)")),
                            d.persistentId);
            found = found || (s.point && d.persistentId == s.point->device);
        }
        if (!found) // choisi auparavant, absent aujourd'hui : gardé et signalé
            device->addItem(QStringLiteral("%1 (absent)").arg(s.deviceName.isEmpty() ? s.point->device : s.deviceName), s.point->device);
        device->setCurrentIndex(std::max(0, device->findData(s.point ? s.point->device : QString())));
        device->setEnabled(!locked);
        connect(device, &QComboBox::activated, this, [this, id, device, first] {
            const QString chosen = device->currentData().toString();
            report(m_c.setPoint(id, chosen.isEmpty() ? std::nullopt
                                                     : std::optional<AudioPatchPoint>(AudioPatchPoint{chosen, first->value(), {}})));
        });
        connect(first, &QSpinBox::editingFinished, this, [this, id, device, first] {
            const QString chosen = device->currentData().toString();
            const auto& outputs = m_c.patch().outputs;
            const auto current = std::find_if(outputs.begin(), outputs.end(), [&](const OutputPatchStatus& o) { return o.output == id; });
            if (!chosen.isEmpty() && current != outputs.end() && current->point && current->point->firstChannel != first->value())
                report(m_c.setPoint(id, AudioPatchPoint{chosen, first->value(), {}}));
        });
        m_outputs->setCellWidget(r, OutDevice, device);
        m_outputs->setCellWidget(r, OutFirst, first);

        auto* state = textItem(stateText(s.state) + (s.fromLegacy ? QStringLiteral(" (ancien réglage)") : QString()), s.describe());
        if (s.state != OutputPatchState::Patched)
            state->setForeground(QColor(0xb9, 0x1c, 0x1c));
        m_outputs->setItem(r, OutState, state);

        const auto proposal = std::find_if(proposals.begin(), proposals.end(), [&](const PatchProposal& p) { return p.output == id; });
        if (proposal != proposals.end()) {
            const PatchProposal p = *proposal;
            auto* button = new QPushButton(p.label(), m_outputs);
            button->setObjectName(QStringLiteral("outputProposal"));
            button->setToolTip(QStringLiteral("Proposition, appliquée seulement si vous cliquez : périphérique %1, %2.%3")
                                   .arg(p.point.deviceName.isEmpty() ? p.point.device : p.point.deviceName,
                                        channelRange(p.point.firstChannel, s.channels),
                                        p.warning.isEmpty() ? QString() : QStringLiteral(" ") + p.warning));
            button->setEnabled(!locked);
            connect(button, &QPushButton::clicked, this, [this, p] { report(m_c.applyProposals({p})); });
            m_outputs->setCellWidget(r, OutProposal, button);
        } else {
            m_outputs->setItem(r, OutProposal, textItem(QStringLiteral("—")));
        }
    }
    if (row0 >= 0 && row0 < m_outputs->rowCount())
        m_outputs->selectRow(row0);
}

void DevicesWindow::report(const Result<void>& r)
{
    m_message->setText(r.ok() ? QString() : r.error().message);
    if (!r.ok())
        emit failed(r.error().message);
    refresh();
}

void DevicesWindow::addOutput()
{
    const Project& p = m_c.project();
    QString name;
    for (int n = static_cast<int>(p.audioOutputs().size()) + 1;; ++n) { // nom libre ; à renommer dans la table
        name = QStringLiteral("Sortie %1").arg(n);
        if (!p.findAudioOutputByName(name))
            break;
    }
    report(m_c.submit(edit::addAudioOutput(p, name, 2)));
}

void DevicesWindow::removeOutput()
{
    const Project& p = m_c.project();
    const int row = m_outputs->currentRow();
    if (row < 0 || row >= static_cast<int>(p.audioOutputs().size())) {
        m_message->setText(QStringLiteral("Choisissez d'abord la sortie à supprimer dans la table."));
        return;
    }
    const AudioOutputDef output = p.audioOutputs()[static_cast<size_t>(row)];
    std::optional<AudioOutputDefId> replacement;
    if (const size_t users = cuesUsingAudioOutput(p, output.id).size(); users > 0) {
        QStringList names;
        std::vector<AudioOutputDefId> ids;
        for (const AudioOutputDef& o : p.audioOutputs())
            if (o.id != output.id) {
                names << o.name;
                ids.push_back(o.id);
            }
        if (names.isEmpty()) {
            m_message->setText(QStringLiteral("« %1 » est utilisée par %2 cue(s) et c'est la seule sortie : ajoutez d'abord une "
                                              "sortie vers laquelle les diriger.")
                                   .arg(output.name)
                                   .arg(users));
            return;
        }
        bool ok = false;
        const QString chosen = QInputDialog::getItem(this, QStringLiteral("Supprimer la sortie « %1 »").arg(output.name),
                                                     QStringLiteral("%1 cue(s) utilisent cette sortie. Vers quelle sortie les diriger ?").arg(users),
                                                     names, 0, false, &ok);
        if (!ok)
            return;
        replacement = ids[static_cast<size_t>(names.indexOf(chosen))];
    }
    report(m_c.submit(edit::removeAudioOutput(p, output.id, replacement)));
}

} // namespace cueba::ui
