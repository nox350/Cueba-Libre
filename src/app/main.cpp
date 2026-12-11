#include "MainWindow.h"
#include "Theme.h"
#include "audio/AudioEngine.h"
#ifdef Q_OS_LINUX
#include "audio/PipeWireBackend.h"
#endif
#include "media_library/MediaProbeService.h"
#include "ffmpeg/FfmpegInfo.h"
#include "log/Log.h"
#include "platform/SleepInhibitor.h"

#include <QApplication>
#include <QMessageBox>

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("Cueba - Libre"));
    QApplication::setOrganizationName(QStringLiteral("cueba-libre"));
    cueba::ui::applyTheme(app);

    // Sans journal fichier, l'application fonctionne quand même : les messages vont sur stderr.
    auto logger = cueba::log::FileLogger::start();
    if (logger.ok())
        qCInfo(cueba::lcApp).noquote() << "Démarrage de Cueba - Libre, journal :" << logger.value()->filePath();
    else
        qCWarning(cueba::lcApp).noquote() << "Journal fichier indisponible :" << logger.error().message;

    // FFmpeg doit être la version LGPL 2.1+ compilée par tools/build-ffmpeg.sh (risque R1).
    if (const auto ffmpeg = cueba::ffmpeg::checkLicense(); ffmpeg.ok()) {
        qCInfo(cueba::lcApp).noquote() << "FFmpeg" << ffmpeg.value().version << "(LGPL 2.1+)";
    } else {
#ifdef CUEBA_DISTRIBUTION
        qCCritical(cueba::lcApp).noquote() << ffmpeg.error().message;
        QMessageBox::critical(nullptr, QStringLiteral("Cueba - Libre"),
                              QStringLiteral("%1\n\nCette version ne peut pas démarrer.").arg(ffmpeg.error().message));
        return 1;
#else
        qCWarning(cueba::lcApp).noquote() << ffmpeg.error().message
                                          << "(version de développement : démarrage autorisé, distribution interdite)";
#endif
    }

    // Racine de composition : seul endroit qui crée les implémentations concrètes. Une horloge
    // partagée par le moteur de cues et le moteur audio (mêmes instants pour start(at)).
    auto clock = std::make_shared<cueba::SteadyClock>();
    std::shared_ptr<cueba::audio::AudioEngine> audio;
#ifdef Q_OS_LINUX
    if (auto backend = cueba::audio::PipeWireBackend::create(); backend.ok()) {
        audio = std::make_shared<cueba::audio::AudioEngine>(std::move(backend).value(), *clock);
        qCInfo(cueba::lcApp) << "Audio : PipeWire natif," << audio->devices().size() << "sortie(s) trouvée(s)";
    } else {
        // Sans PipeWire (K22) : l'application fonctionne, les cues Audio échouent avec ce message.
        qCWarning(cueba::lcApp).noquote() << "Audio indisponible :" << backend.error().message;
    }
#else
    // Windows et macOS : backend miniaudio à venir (étape de portabilité, point 2). D'ici là,
    // l'application fonctionne et les cues Audio échouent avec un message clair.
    qCWarning(cueba::lcApp) << "Audio indisponible : aucun backend audio pour ce système dans cette version.";
#endif

    cueba::ui::MainWindow::Services services;
    services.audio = audio;
    services.clock = clock;
    services.sleep = cueba::createSystemSleepInhibitor();
    services.playback = audio; // instantanés de lecture (lecture seule)
    services.probe = std::make_shared<cueba::media::MediaProbeService>();
    services.meters = audio; // vumètres (lecture seule)
    cueba::ui::MainWindow window(nullptr, {}, services);
    window.show();
    const int status = QApplication::exec();
    qCInfo(cueba::lcApp) << "Arrêt normal, code" << status;
    return status;
}
