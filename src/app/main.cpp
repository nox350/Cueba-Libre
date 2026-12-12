#include "MainWindow.h"
#include "Theme.h"
#include "audio/AudioEngine.h"
#ifdef Q_OS_LINUX
#include "audio/PipeWireBackend.h"
#else
#include "audio/MiniaudioBackend.h"
#endif
#include "media_library/MediaProbeService.h"
#include "ffmpeg/FfmpegInfo.h"
#include "log/Log.h"
#include "platform/SingleInstance.h"
#include "platform/SleepInhibitor.h"
#include "platform/TimerResolution.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QFileOpenEvent>
#include <QIcon>
#include <QMessageBox>
#include <QUrl>

#include <functional>

namespace {

// macOS : un fichier ouvert depuis le Finder arrive par un événement, pas par les arguments
// (application déjà lancée, ou lancée par ce double-clic).
class FileOpenFilter : public QObject {
public:
    explicit FileOpenFilter(std::function<void(const QString&)> open) : m_open(std::move(open)) {}

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() != QEvent::FileOpen)
            return QObject::eventFilter(watched, event);
        m_open(static_cast<QFileOpenEvent*>(event)->file());
        return true;
    }

private:
    std::function<void(const QString&)> m_open;
};

// Fichier passé au lancement (lanceur du bureau, « Ouvrir avec », Explorateur) : chemin absolu,
// car il peut être remis à une copie lancée depuis un autre dossier. Vide : aucun.
QString fileFromCommandLine(const QApplication& app)
{
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Régie audiovisuelle et contrôle de spectacle"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("projet"), QStringLiteral("Projet .cueba à ouvrir (facultatif)."));
    parser.process(app);
    const QStringList args = parser.positionalArguments();
    if (args.isEmpty())
        return {};
    const QString arg = args.first();
    const QString path = arg.startsWith(QStringLiteral("file:")) ? QUrl(arg).toLocalFile() : arg;
    return QFileInfo(path).absoluteFilePath();
}

} // namespace

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("Cueba - Libre"));
    QApplication::setOrganizationName(QStringLiteral("cueba-libre"));
    QApplication::setApplicationVersion(QStringLiteral(CUEBA_VERSION));
    // Lanceur du bureau (Linux, Wayland : icône de la fenêtre) et icône de toutes les fenêtres.
    QGuiApplication::setDesktopFileName(QStringLiteral("cueba-libre"));
    QIcon icon;
    for (const int size : {16, 24, 32, 48, 64, 128, 256})
        icon.addFile(QStringLiteral(":/icons/cueba-libre-%1.png").arg(size), QSize(size, size));
    QApplication::setWindowIcon(icon);
    cueba::ui::applyTheme(app);

    // Sans journal fichier, l'application fonctionne quand même : les messages vont sur stderr.
    auto logger = cueba::log::FileLogger::start();
    if (logger.ok())
        qCInfo(cueba::lcApp).noquote() << QStringLiteral("Démarrage de Cueba - Libre %1, journal : %2").arg(QApplication::applicationVersion(), logger.value()->filePath());
    else
        qCWarning(cueba::lcApp).noquote() << "Journal fichier indisponible :" << logger.error().message;

    // Une seule copie par utilisateur : si l'application tourne déjà, le fichier lui est remis et
    // cette copie s'arrête avant d'ouvrir quoi que ce soit (carte son comprise).
    const QString startFile = fileFromCommandLine(app);
    cueba::SingleInstance instance;
    switch (instance.start(startFile)) {
    case cueba::SingleInstance::Role::Primary:
        break;
    case cueba::SingleInstance::Role::Delivered:
        qCInfo(cueba::lcApp).noquote() << "Cueba - Libre est déjà ouvert : demande transmise"
                                       << (startFile.isEmpty() ? QStringLiteral("(premier plan)") : startFile);
        return 0;
    case cueba::SingleInstance::Role::NotResponding:
        qCCritical(cueba::lcApp) << "Cueba - Libre est déjà ouvert mais ne répond pas : pas de deuxième copie.";
        QMessageBox::critical(nullptr, QStringLiteral("Cueba - Libre"),
                              QStringLiteral("Cueba - Libre est déjà ouvert mais ne répond pas.\n\n"
                                             "Fermez-le (ou arrêtez-le), puis relancez l'application."));
        return 1;
    }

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

    // Minuteurs à 1 ms près pendant toute la vie de l'application (K36 : Windows ; sans effet ailleurs).
    const cueba::TimerResolution timers;
    if (!timers.granted())
        qCWarning(cueba::lcApp) << "Résolution des minuteurs à 1 ms refusée par le système : départs de cues moins précis.";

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
    // Windows (WASAPI) et macOS (CoreAudio) : miniaudio.
    if (auto backend = cueba::audio::MiniaudioBackend::create(); backend.ok()) {
        const QString name = backend.value()->name();
        audio = std::make_shared<cueba::audio::AudioEngine>(std::move(backend).value(), *clock);
        qCInfo(cueba::lcApp).noquote() << QStringLiteral("Audio : miniaudio (%1), %2 sortie(s) trouvée(s)").arg(name).arg(audio->devices().size());
    } else {
        // Sans système audio : l'application fonctionne, les cues Audio échouent avec ce message.
        qCWarning(cueba::lcApp).noquote() << "Audio indisponible :" << backend.error().message;
    }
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
    // Demandes venues d'une autre copie ou du Finder : traitées hors de l'événement qui les
    // apporte (les confirmations ouvrent des boîtes de dialogue).
    const auto requestOpen = [&window](const QString& file) {
        QMetaObject::invokeMethod(&window, [&window, file] { window.requestOpenFile(file); }, Qt::QueuedConnection);
    };
    QObject::connect(&instance, &cueba::SingleInstance::fileRequested, &window, requestOpen);
    FileOpenFilter fileOpenFilter(requestOpen);
    app.installEventFilter(&fileOpenFilter);
    if (!startFile.isEmpty())
        requestOpen(startFile);
    const int status = QApplication::exec();
    qCInfo(cueba::lcApp) << "Arrêt normal, code" << status;
    return status;
}
