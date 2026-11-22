#pragma once

#include "model/CueType.h"

#include <QSortFilterProxyModel>

namespace cueba::ui {

// Recherche et filtre par type sur la liste des cues. Le texte est cherché dans le numéro, le
// nom et les notes, sans tenir compte de la casse et sans normalisation des accents (« ete » ne
// trouve pas « été »). Les groupes qui contiennent une cue retenue restent affichés ; les lignes
// de listes aussi. N'agit que sur l'affichage : GO suit toujours l'ordre réel du projet.
class CueFilterProxy : public QSortFilterProxyModel {
    Q_OBJECT
public:
    explicit CueFilterProxy(QObject* parent = nullptr);
    void setText(const QString& text);
    void setType(const CueTypeId& type); // vide : tous les types
    bool isActive() const { return !m_text.isEmpty() || !m_type.isEmpty(); }

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override;

private:
    QString m_text;
    CueTypeId m_type;
};

} // namespace cueba::ui
