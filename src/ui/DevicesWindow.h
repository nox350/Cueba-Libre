#pragma once

#include "commands/OutputCommands.h"
#include "hardware/AudioPatch.h"
#include "media_api/IAudioEngine.h"

#include <QDialog>

#include <functional>

class QKeyEvent;
class QLabel;
class QPushButton;
class QTableWidget;

namespace cueba::ui {

// Fenêtre Périphériques (phase 3, étape 6c.3), non modale : périphériques réels de la machine et
// sorties audio logiques du projet ouvert, avec leur patch. Elle ne modifie rien elle-même : le
// patch passe par MainWindow::setAudioPatchPoint (AudioPatchManager, verrou du Mode Spectacle),
// les sorties par les commandes (CommandDispatcher). Elle ne garde aucun pointeur vers un
// périphérique : tout est relu à chaque rafraîchissement (un débranchement ne la fait pas planter).
class DevicesWindow : public QDialog {
    Q_OBJECT
public:
    struct Context {
        std::function<std::vector<AudioDeviceInfo>()> devices;
        std::function<AudioDiagnostics()> diagnostics;
        std::function<const Project&()> project;
        std::function<const PatchResolution&()> patch;
        std::function<std::vector<PatchProposal>()> proposals;
        std::function<bool()> locked; // Mode Spectacle
        std::function<Result<void>(AudioOutputDefId, std::optional<AudioPatchPoint>)> setPoint;
        std::function<Result<void>(const std::vector<PatchProposal>&)> applyProposals;
        std::function<Result<void>(edit::CommandResult)> submit; // commandes sur les sorties
        // Synchronisation entre cartes : correction du retard annoncé, par carte (préférences de
        // la machine ; refusée en Mode Spectacle).
        std::function<Duration(const QString&)> latencyCorrection;
        std::function<Result<void>(const QString&, Duration)> setLatencyCorrection;
    };
    explicit DevicesWindow(Context context, QWidget* parent = nullptr);

    // Relit tout (périphériques, patch, sorties), au prochain passage de la boucle d'événements.
    // Appelé par la fenêtre principale quand quelque chose change, et par « Actualiser ».
    void refresh();
    void refreshNow(); // immédiat : jamais depuis un widget de la table

    QTableWidget* devicesTable() const { return m_devices; }
    QTableWidget* outputsTable() const { return m_outputs; }

signals:
    void failed(const QString& message);

protected:
    void keyPressEvent(QKeyEvent* event) override;

private:
    enum DeviceColumn { DevName, DevState, DevChannels, DevChannelNames, DevFormat, DevXruns, DevUsedBy, DevCorrection, DevColumnCount };
    enum OutputColumn { OutName, OutChannels, OutDevice, OutFirst, OutState, OutProposal, OutColumnCount };
    void fillDevices();
    void fillOutputs();
    void report(const Result<void>& r);
    void addOutput();
    void removeOutput();

    Context m_c;
    QTableWidget* m_devices = nullptr;
    QTableWidget* m_outputs = nullptr;
    QLabel* m_lockNote = nullptr;
    QLabel* m_message = nullptr;
    QPushButton* m_add = nullptr;
    QPushButton* m_remove = nullptr;
    QPushButton* m_applyAll = nullptr;
    bool m_filling = false;
    bool m_refreshPending = false;
};

} // namespace cueba::ui
