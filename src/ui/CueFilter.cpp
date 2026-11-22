#include "CueFilter.h"

#include "CueTreeModel.h"

namespace cueba::ui {

CueFilterProxy::CueFilterProxy(QObject* parent) : QSortFilterProxyModel(parent)
{
    setRecursiveFilteringEnabled(true);
    setDynamicSortFilter(true);
}

void CueFilterProxy::setText(const QString& text)
{
    if (text == m_text)
        return;
    beginFilterChange();
    m_text = text;
    endFilterChange(QSortFilterProxyModel::Direction::Rows);
}

void CueFilterProxy::setType(const CueTypeId& type)
{
    if (type == m_type)
        return;
    beginFilterChange();
    m_type = type;
    endFilterChange(QSortFilterProxyModel::Direction::Rows);
}

bool CueFilterProxy::filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const
{
    const auto* model = static_cast<const CueTreeModel*>(sourceModel());
    const QModelIndex index = model->index(sourceRow, 0, sourceParent);
    const Cue* cue = model->project().findCue(model->cueAt(index));
    if (!cue)
        return true; // ligne de liste
    if (!m_type.isEmpty() && cue->type() != m_type)
        return false;
    const QString text = m_text.trimmed();
    return text.isEmpty() || cue->number.text().contains(text, Qt::CaseInsensitive)
        || cue->name.contains(text, Qt::CaseInsensitive) || cue->notes.contains(text, Qt::CaseInsensitive);
}

} // namespace cueba::ui
