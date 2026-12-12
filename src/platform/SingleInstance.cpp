#include "platform/SingleInstance.h"

#include "log/Log.h"

#include <QCryptographicHash>
#include <QDir>
#include <QLocalServer>
#include <QLocalSocket>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace cueba {

namespace {

constexpr qsizetype kMaxMessage = 64 * 1024; // un chemin de fichier, jamais plus

QString userName()
{
    QString name = qEnvironmentVariable("USER");
    if (name.isEmpty())
        name = qEnvironmentVariable("USERNAME");
    return name;
}

} // namespace

SingleInstance::SingleInstance(const QString& key, QObject* parent)
    : QObject(parent)
    , m_key(key.isEmpty() ? defaultKey() : key)
{
}

SingleInstance::~SingleInstance() = default;

QString SingleInstance::defaultKey()
{
    const QByteArray user = QCryptographicHash::hash(userName().toUtf8(), QCryptographicHash::Sha256).toHex().left(16);
    const QString name = QStringLiteral("cueba-libre-%1").arg(QString::fromLatin1(user));
#ifdef Q_OS_LINUX
    // Dossier d'exécution de l'utilisateur (/run/user/<uid>) plutôt que /tmp, partagé par tous.
    const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (!runtime.isEmpty())
        return QDir(runtime).filePath(name);
#endif
    return name; // Windows : tube nommé ; macOS : dossier temporaire propre à l'utilisateur
}

SingleInstance::Contact SingleInstance::contactPrimary(const QString& file, int timeoutMs) const
{
    QLocalSocket socket;
    socket.connectToServer(m_key);
    if (!socket.waitForConnected(timeoutMs))
        return Contact::NoPrimary; // rien n'écoute (ou reste d'une copie arrêtée brutalement)
#ifdef Q_OS_WIN
    // La copie ouverte a le droit de passer au premier plan : c'est l'utilisateur qui vient de
    // lancer celle-ci (sans cela, Windows ne fait que clignoter le bouton de la barre des tâches).
    AllowSetForegroundWindow(ASFW_ANY);
#endif
    socket.write(file.toUtf8() + '\n');
    if (!socket.waitForBytesWritten(timeoutMs))
        return Contact::NotResponding;
    QByteArray answer;
    while (!answer.contains('\n')) {
        if (!socket.waitForReadyRead(timeoutMs))
            return Contact::NotResponding;
        answer += socket.readAll();
    }
    return answer.startsWith("ok\n") ? Contact::Delivered : Contact::NotResponding;
}

bool SingleInstance::listen()
{
    m_server = new QLocalServer(this);
    m_server->setSocketOptions(QLocalServer::UserAccessOption);
    connect(m_server, &QLocalServer::newConnection, this, &SingleInstance::acceptConnections);
    return m_server->listen(m_key);
}

SingleInstance::Role SingleInstance::start(const QString& file, int timeoutMs)
{
    switch (contactPrimary(file, timeoutMs)) {
    case Contact::Delivered:
        return Role::Delivered;
    case Contact::NotResponding:
        return Role::NotResponding;
    case Contact::NoPrimary:
        break;
    }
    if (listen())
        return Role::Primary;
    if (m_server->serverError() == QAbstractSocket::AddressInUseError) {
        // Une copie lancée au même instant a pu prendre la place entre-temps : on lui parle.
        delete m_server;
        m_server = nullptr;
        switch (contactPrimary(file, timeoutMs)) {
        case Contact::Delivered:
            return Role::Delivered;
        case Contact::NotResponding:
            return Role::NotResponding;
        case Contact::NoPrimary:
            break;
        }
        // Personne : reste d'une copie arrêtée brutalement (socket local), retiré.
        QLocalServer::removeServer(m_key);
        if (listen())
            return Role::Primary;
    }
    qCWarning(lcApp).noquote() << "Copie unique indisponible (" << m_server->errorString()
                               << ") : un fichier ouvert ensuite lancera une autre copie.";
    return Role::Primary;
}

void SingleInstance::acceptConnections()
{
    while (QLocalSocket* socket = m_server->nextPendingConnection()) {
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QLocalSocket::readyRead, this, [this, socket] {
            // Message reçu en plusieurs morceaux : début gardé sur la connexion elle-même.
            const QByteArray data = socket->property("received").toByteArray() + socket->readAll();
            const qsizetype end = data.indexOf('\n');
            if (end < 0) {
                if (data.size() > kMaxMessage)
                    socket->abort();
                else
                    socket->setProperty("received", data);
                return;
            }
            socket->setProperty("received", QByteArray());
            socket->write("ok\n");
            socket->flush();
            socket->disconnectFromServer();
            emit fileRequested(QString::fromUtf8(data.left(end)));
        });
    }
}

} // namespace cueba
