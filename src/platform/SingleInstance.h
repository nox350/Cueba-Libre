#pragma once

// Une seule copie de Cueba - Libre par utilisateur (décision de l'auteur, 2026-12-12). Ouvrir un
// fichier .cueba quand l'application tourne déjà ne lance pas une deuxième copie, qui se
// disputerait la carte son avec la première : le chemin est remis à la copie ouverte, qui décide
// (confirmation, refus en Mode Spectacle). Canal : QLocalServer (socket local sous Linux et macOS,
// tube nommé sous Windows), réservé à l'utilisateur courant.
//
// Échange : la nouvelle copie envoie une ligne UTF-8 (chemin absolu, ou vide pour une simple mise
// au premier plan) ; la copie ouverte répond « ok ». Sans réponse, la copie ouverte est tenue pour
// bloquée : la nouvelle ne démarre pas à sa place (jamais deux copies sur la même carte son).

#include <QObject>
#include <QString>

class QLocalServer;

namespace cueba {

class SingleInstance : public QObject {
    Q_OBJECT
public:
    enum class Role {
        Primary,       // aucune autre copie : celle-ci démarre (et reçoit les demandes suivantes)
        Delivered,     // une copie tourne et a reçu le fichier : celle-ci doit s'arrêter
        NotResponding, // une copie tourne mais ne répond pas : celle-ci ne doit pas démarrer
    };

    // key vide : clé propre à l'utilisateur courant (defaultKey). Les essais passent la leur.
    explicit SingleInstance(const QString& key = {}, QObject* parent = nullptr);
    ~SingleInstance() override;

    // Remet « file » (chemin absolu, ou vide) à la copie déjà ouverte, sinon devient la copie
    // principale. Si l'écoute est impossible, l'application démarre quand même (journalisé),
    // sans relais des demandes suivantes.
    Role start(const QString& file, int timeoutMs = 5000);

    QString key() const { return m_key; }
    static QString defaultKey();

signals:
    // Copie principale : une autre copie a été lancée avec ce fichier (vide : sans fichier).
    void fileRequested(const QString& file);

private:
    enum class Contact { Delivered, NoPrimary, NotResponding };
    Contact contactPrimary(const QString& file, int timeoutMs) const;
    bool listen();
    void acceptConnections();

    QString m_key;
    QLocalServer* m_server = nullptr;
};

} // namespace cueba
