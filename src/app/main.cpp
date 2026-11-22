#include "MainWindow.h"
#include "Theme.h"
#include "log/Log.h"

#include <QApplication>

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

    cueba::ui::MainWindow window;
    window.show();
    const int status = QApplication::exec();
    qCInfo(cueba::lcApp) << "Arrêt normal, code" << status;
    return status;
}
