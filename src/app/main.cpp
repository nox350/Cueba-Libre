#include "MainWindow.h"
#include "Theme.h"
#include "ffmpeg/FfmpegInfo.h"
#include "log/Log.h"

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

    cueba::ui::MainWindow window;
    window.show();
    const int status = QApplication::exec();
    qCInfo(cueba::lcApp) << "Arrêt normal, code" << status;
    return status;
}
