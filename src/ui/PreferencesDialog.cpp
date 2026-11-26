#include "PreferencesDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace cueba::ui {

namespace {
enum Column { Category, Action, Primary, Others, Buttons, ColumnCount };
}

PreferencesDialog::PreferencesDialog(const Preferences& prefs, const ShortcutMap& shortcuts, Apply apply, QWidget* parent,
                                     std::optional<std::vector<AudioDeviceInfo>> audioDevices,
                                     std::optional<AudioPatchChoice> audioChoice)
    : QDialog(parent), m_original(prefs), m_audioChoice(std::move(audioChoice)), m_shortcuts(shortcuts), m_apply(std::move(apply))
{
    setObjectName(QStringLiteral("preferencesDialog"));
    setWindowTitle(QStringLiteral("Préférences — Cueba - Libre"));
    resize(760, 560);
    auto* layout = new QVBoxLayout(this);
    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("preferencesTabs"));
    layout->addWidget(m_tabs);
    buildGeneral(m_tabs);
    buildShortcuts(m_tabs);
    buildShowMode(m_tabs);
    buildAudio(m_tabs, audioDevices);

    m_problems = new QLabel(this);
    m_problems->setObjectName(QStringLiteral("preferencesProblems"));
    m_problems->setWordWrap(true);
    m_problems->setStyleSheet(QStringLiteral("color: #b91c1c;"));
    layout->addWidget(m_problems);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_ok = buttons->button(QDialogButtonBox::Ok);
    m_ok->setText(QStringLiteral("Valider"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Annuler"));
    connect(buttons, &QDialogButtonBox::accepted, this, &PreferencesDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    refreshProblems();
}

void PreferencesDialog::buildGeneral(QTabWidget* tabs)
{
    auto* page = new QWidget(tabs);
    auto* form = new QFormLayout(page);
    m_confirmDelete = new QCheckBox(QStringLiteral("Demander confirmation avant de supprimer des cues"), page);
    m_confirmDelete->setObjectName(QStringLiteral("prefConfirmDelete"));
    m_confirmDelete->setChecked(m_original.confirmDelete);
    form->addRow(m_confirmDelete);
    form->addRow(new QLabel(QStringLiteral("La suppression de cues en cours est toujours confirmée."), page));
    m_increment = new QSpinBox(page);
    m_increment->setObjectName(QStringLiteral("prefNumberIncrement"));
    m_increment->setRange(1, 1000);
    m_increment->setValue(m_original.numberIncrement);
    form->addRow(QStringLiteral("Écart entre les numéros des nouvelles cues :"), m_increment);
    tabs->addTab(page, QStringLiteral("Général"));
}

void PreferencesDialog::buildShortcuts(QTabWidget* tabs)
{
    auto* page = new QWidget(tabs);
    auto* layout = new QVBoxLayout(page);
    auto* help = new QLabel(QStringLiteral("Cliquez dans la colonne « Raccourci » puis appuyez sur la touche voulue. "
                                           "Dans un champ de saisie, une touche sans Ctrl, Alt ni Méta reste à la "
                                           "saisie ; les actions « partout » agissent même dans un champ."),
                            page);
    help->setWordWrap(true);
    layout->addWidget(help);
    const auto& catalog = shortcutCatalog();
    m_table = new QTableWidget(static_cast<int>(catalog.size()), ColumnCount, page);
    m_table->setObjectName(QStringLiteral("shortcutTable"));
    m_table->setHorizontalHeaderLabels(
        {QStringLiteral("Catégorie"), QStringLiteral("Action"), QStringLiteral("Raccourci"),
         QStringLiteral("Autres touches"), QString()});
    m_table->verticalHeader()->hide();
    m_table->setSelectionMode(QAbstractItemView::NoSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->horizontalHeader()->setSectionResizeMode(Action, QHeaderView::Stretch);
    for (int row = 0; row < static_cast<int>(catalog.size()); ++row) {
        const ShortcutEntry& e = catalog[static_cast<size_t>(row)];
        m_rows[e.id] = row;
        m_table->setItem(row, Category, new QTableWidgetItem(e.category));
        m_table->setItem(row, Action, new QTableWidgetItem(e.label));
        m_table->setItem(row, Others, new QTableWidgetItem);
        auto* edit = new QKeySequenceEdit(m_table);
        edit->setObjectName(QStringLiteral("shortcut_%1").arg(e.id));
        edit->setMaximumSequenceLength(1); // une combinaison par saisie (le filtre « partout » n'en lit qu'une)
        m_table->setCellWidget(row, Primary, edit);
        // Fin de saisie (et non keySequenceChanged, émis aussi quand l'éditeur se vide au début
        // d'une saisie) : la touche saisie remplace la principale ; les autres touches sont gardées.
        connect(edit, &QKeySequenceEdit::editingFinished, this, [this, edit, id = e.id] {
            if (m_refreshing)
                return;
            const QKeySequence s = edit->keySequence();
            if (!m_shortcuts[id].isEmpty() && m_shortcuts[id].front() == s)
                return;
            QList<QKeySequence> sequences = m_shortcuts[id];
            if (!sequences.isEmpty())
                sequences.removeFirst();
            if (!s.isEmpty())
                sequences.prepend(s);
            m_shortcuts[id] = sequences;
            refreshRow(id);
            refreshProblems();
        });
        auto* buttons = new QWidget(m_table);
        auto* h = new QHBoxLayout(buttons);
        h->setContentsMargins(2, 0, 2, 0);
        auto* reset = new QPushButton(QStringLiteral("Par défaut"), buttons);
        reset->setObjectName(QStringLiteral("resetShortcut_%1").arg(e.id));
        auto* clear = new QPushButton(QStringLiteral("Aucun"), buttons);
        clear->setObjectName(QStringLiteral("clearShortcut_%1").arg(e.id));
        h->addWidget(reset);
        h->addWidget(clear);
        m_table->setCellWidget(row, Buttons, buttons);
        connect(reset, &QPushButton::clicked, this, [this, id = e.id] { resetShortcut(id); });
        connect(clear, &QPushButton::clicked, this, [this, id = e.id] { setShortcut(id, {}); });
        refreshRow(e.id);
    }
    m_table->resizeColumnsToContents();
    m_table->horizontalHeader()->setSectionResizeMode(Action, QHeaderView::Stretch);
    layout->addWidget(m_table);
    auto* resetAll = new QPushButton(QStringLiteral("Rétablir tous les raccourcis par défaut"), page);
    resetAll->setObjectName(QStringLiteral("resetAllShortcuts"));
    connect(resetAll, &QPushButton::clicked, this, &PreferencesDialog::resetAllShortcuts);
    layout->addWidget(resetAll, 0, Qt::AlignLeft);
    tabs->addTab(page, QStringLiteral("Raccourcis"));
}

void PreferencesDialog::buildShowMode(QTabWidget* tabs)
{
    auto* page = new QWidget(tabs);
    auto* form = new QFormLayout(page);
    const bool has = m_original.showModePassword.has_value();
    auto* state = new QLabel(has ? QStringLiteral("Mot de passe Spectacle actif : il protège la sortie du Mode Spectacle.")
                                 : QStringLiteral("Aucun mot de passe : le Mode Spectacle se quitte sans mot de passe."),
                             page);
    state->setObjectName(QStringLiteral("passwordState"));
    state->setWordWrap(true);
    form->addRow(state);
    form->addRow(new QLabel(QStringLiteral("Il protège contre une sortie accidentelle ; ce n'est pas une sécurité "
                                           "forte. En cas d'oubli : procédure S1 de TESTING.md."),
                            page));
    const auto passwordField = [page](const char* name) {
        auto* f = new QLineEdit(page);
        f->setObjectName(QString::fromLatin1(name));
        f->setEchoMode(QLineEdit::Password);
        return f;
    };
    if (has) {
        m_current = passwordField("currentPassword");
        form->addRow(QStringLiteral("Mot de passe actuel :"), m_current);
        m_remove = new QCheckBox(QStringLiteral("Retirer le mot de passe"), page);
        m_remove->setObjectName(QStringLiteral("removePassword"));
        form->addRow(m_remove);
    }
    m_new = passwordField("newPassword");
    m_confirm = passwordField("confirmPassword");
    form->addRow(QStringLiteral("Nouveau mot de passe :"), m_new);
    form->addRow(QStringLiteral("Confirmation :"), m_confirm);
    for (QLineEdit* f : {m_new, m_confirm})
        connect(f, &QLineEdit::textChanged, this, &PreferencesDialog::refreshProblems);
    if (m_remove)
        connect(m_remove, &QCheckBox::toggled, this, [this](bool remove) {
            m_new->setEnabled(!remove);
            m_confirm->setEnabled(!remove);
            refreshProblems();
        });
    tabs->addTab(page, QStringLiteral("Mode Spectacle"));
}

void PreferencesDialog::buildAudio(QTabWidget* tabs, const std::optional<std::vector<AudioDeviceInfo>>& devices)
{
    auto* page = new QWidget(tabs);
    auto* form = new QFormLayout(page);
    m_audioOutput = new QComboBox(page);
    m_audioOutput->setObjectName(QStringLiteral("prefAudioOutput"));
    m_audioOutput->addItem(QStringLiteral("(aucune)"), QString());
    const QString current = m_audioChoice ? m_audioChoice->currentDevice : QString();
    bool currentFound = current.isEmpty();
    if (devices) {
        // Liste réelle des sorties de cette machine, telle que le moteur audio la renvoie.
        for (const AudioDeviceInfo& d : *devices) {
            m_audioOutput->addItem(QStringLiteral("%1 — %2 canaux").arg(d.name).arg(d.maxOutputChannels), d.persistentId);
            currentFound = currentFound || d.persistentId == current;
        }
    }
    if (!currentFound) // choisie auparavant, absente aujourd'hui : gardée, et signalée
        m_audioOutput->addItem(QStringLiteral("%1 (absente)").arg(current), current);
    m_audioOutput->setCurrentIndex(std::max(0, m_audioOutput->findData(current)));
    form->addRow(m_audioChoice ? QStringLiteral("Sortie « %1 » de ce projet :").arg(m_audioChoice->outputName)
                               : QStringLiteral("Sortie audio :"),
                 m_audioOutput);
    QString text = !devices ? QStringLiteral("Moteur audio indisponible : PipeWire est absent ou injoignable. Les cues Audio ne "
                                             "peuvent pas jouer.")
                 : !m_audioChoice
                     ? QStringLiteral("Ce projet n'a pas de sortie audio.")
                     : QStringLiteral("Périphérique de cette machine pour la première sortie du projet « %1 », à partir de son "
                                      "canal 1. Ce réglage est propre à ce projet et à cette machine ; il n'est jamais "
                                      "enregistré dans le projet.%2")
                           .arg(m_audioChoice->projectName,
                                m_audioChoice->fromLegacy
                                    ? QStringLiteral(" Reprise de votre ancien réglage : il sera retenu pour ce projet à son "
                                                     "enregistrement.")
                                    : QString());
    auto* help = new QLabel(text, page);
    help->setObjectName(QStringLiteral("prefAudioHelp"));
    help->setWordWrap(true);
    form->addRow(help);
    m_audioOutput->setEnabled(devices.has_value() && m_audioChoice.has_value());
    tabs->addTab(page, QStringLiteral("Audio"));
}

void PreferencesDialog::setPage(Page page) { m_tabs->setCurrentIndex(static_cast<int>(page)); }

Preferences PreferencesDialog::preferences() const
{
    Preferences p = m_original;
    p.confirmDelete = m_confirmDelete->isChecked();
    p.numberIncrement = m_increment->value();
    p.shortcuts = storeShortcuts(m_shortcuts, m_original.shortcuts);
    // Seulement si le choix a changé (un réglage repris de l'ancien format n'est pas recopié ici).
    if (const QString device = m_audioOutput->currentData().toString(); m_audioChoice && device != m_audioChoice->currentDevice) {
        if (device.isEmpty()) {
            if (auto it = p.audioPatch.find(m_audioChoice->projectId); it != p.audioPatch.end())
                it->second.outputs.erase(m_audioChoice->outputId);
        } else {
            ProjectAudioPatch& patch = p.audioPatch[m_audioChoice->projectId];
            patch.projectName = m_audioChoice->projectName;
            patch.outputs[m_audioChoice->outputId] = AudioPatchPoint{device, 1, m_audioChoice->outputName};
        }
    }
    return p;
}

std::optional<PasswordChange> PreferencesDialog::passwordChange() const
{
    const QString current = m_current ? m_current->text() : QString();
    if (m_remove && m_remove->isChecked())
        return PasswordChange{current, {}};
    if (m_new->text().isEmpty())
        return std::nullopt;
    return PasswordChange{current, m_new->text()};
}

QStringList PreferencesDialog::problems() const
{
    QStringList out = validateShortcuts(m_shortcuts);
    if (!(m_remove && m_remove->isChecked()) && m_new->text() != m_confirm->text())
        out << QStringLiteral("Les deux saisies du nouveau mot de passe diffèrent.");
    return out;
}

void PreferencesDialog::setShortcut(const QString& id, const QList<QKeySequence>& sequences)
{
    if (!m_rows.contains(id))
        return;
    m_shortcuts[id] = sequences;
    refreshRow(id);
    refreshProblems();
}

void PreferencesDialog::resetShortcut(const QString& id)
{
    if (const ShortcutEntry* e = findShortcut(id))
        setShortcut(id, e->defaults);
}

void PreferencesDialog::resetAllShortcuts()
{
    m_shortcuts = defaultShortcuts();
    for (const auto& [id, row] : m_rows)
        refreshRow(id);
    refreshProblems();
}

void PreferencesDialog::refreshRow(const QString& id)
{
    const int row = m_rows.at(id);
    const QList<QKeySequence>& sequences = m_shortcuts[id];
    auto* edit = static_cast<QKeySequenceEdit*>(m_table->cellWidget(row, Primary));
    m_refreshing = true;
    edit->setKeySequence(sequences.isEmpty() ? QKeySequence() : sequences.front());
    m_refreshing = false;
    m_table->item(row, Others)->setText(shortcutText(sequences.mid(1)));
}

void PreferencesDialog::refreshProblems()
{
    const QStringList list = problems();
    m_problems->setText(list.join(QLatin1Char('\n')));
    m_problems->setVisible(!list.isEmpty());
    m_ok->setEnabled(list.isEmpty());
}

void PreferencesDialog::accept()
{
    if (!problems().isEmpty())
        return;
    if (auto r = m_apply(preferences(), passwordChange()); !r.ok()) {
        m_problems->setText(r.error().message);
        m_problems->setVisible(true);
        if (isVisible())
            QMessageBox::warning(this, QStringLiteral("Préférences"), r.error().message);
        return;
    }
    QDialog::accept();
}

} // namespace cueba::ui
