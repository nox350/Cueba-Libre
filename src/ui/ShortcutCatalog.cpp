#include "ShortcutCatalog.h"

namespace cueba::ui {

namespace {

QList<QKeySequence> keys(QKeySequence::StandardKey key) { return QKeySequence::keyBindings(key); }
QList<QKeySequence> keys(QKeyCombination combination) { return {QKeySequence(combination)}; }

std::vector<ShortcutEntry> buildCatalog()
{
    const QString file = QStringLiteral("Fichier");
    const QString edit = QStringLiteral("Édition");
    const QString cue = QStringLiteral("Cue");
    const QString run = QStringLiteral("Exécution");
    QList<QKeySequence> preferences = keys(QKeySequence::Preferences); // vide sous Linux
    if (preferences.isEmpty())
        preferences = keys(Qt::CTRL | Qt::Key_Comma);
    const auto W = ShortcutScope::Window;
    const auto A = ShortcutScope::Anywhere;
    return {
        {QStringLiteral("newProject"), file, QStringLiteral("Nouveau projet"), keys(QKeySequence::New), W},
        {QStringLiteral("open"), file, QStringLiteral("Ouvrir…"), keys(QKeySequence::Open), W},
        {QStringLiteral("save"), file, QStringLiteral("Enregistrer"), keys(QKeySequence::Save), W},
        {QStringLiteral("saveAs"), file, QStringLiteral("Enregistrer sous…"), keys(QKeySequence::SaveAs), W},
        {QStringLiteral("quit"), file, QStringLiteral("Quitter"), keys(QKeySequence::Quit), W},
        {QStringLiteral("undo"), edit, QStringLiteral("Annuler"), keys(QKeySequence::Undo), W},
        {QStringLiteral("redo"), edit, QStringLiteral("Rétablir"), keys(QKeySequence::Redo), W},
        {QStringLiteral("delete"), edit, QStringLiteral("Supprimer"), keys(QKeySequence::Delete), W},
        {QStringLiteral("cut"), edit, QStringLiteral("Couper"), keys(QKeySequence::Cut), W},
        {QStringLiteral("copy"), edit, QStringLiteral("Copier"), keys(QKeySequence::Copy), W},
        {QStringLiteral("paste"), edit, QStringLiteral("Coller"), keys(QKeySequence::Paste), W},
        {QStringLiteral("duplicate"), edit, QStringLiteral("Dupliquer"), keys(Qt::CTRL | Qt::Key_D), W},
        {QStringLiteral("find"), edit, QStringLiteral("Rechercher"), keys(QKeySequence::Find), W},
        {QStringLiteral("preferences"), edit, QStringLiteral("Préférences…"), preferences, W},
        {QStringLiteral("newMemo"), cue, QStringLiteral("Nouvelle cue Mémo"), keys(Qt::CTRL | Qt::Key_1), W},
        {QStringLiteral("newWait"), cue, QStringLiteral("Nouvelle cue Attente"), keys(Qt::CTRL | Qt::Key_2), W},
        {QStringLiteral("newGroup"), cue, QStringLiteral("Nouvelle cue Groupe"), keys(Qt::CTRL | Qt::Key_3), W},
        {QStringLiteral("newStart"), cue, QStringLiteral("Nouvelle cue Démarrer"), keys(Qt::CTRL | Qt::Key_4), W},
        {QStringLiteral("newStop"), cue, QStringLiteral("Nouvelle cue Arrêter"), keys(Qt::CTRL | Qt::Key_5), W},
        {QStringLiteral("newAudio"), cue, QStringLiteral("Nouvelle cue Audio"), keys(Qt::CTRL | Qt::Key_6), W},
        {QStringLiteral("moveUp"), cue, QStringLiteral("Monter"), keys(Qt::ALT | Qt::Key_Up), W},
        {QStringLiteral("moveDown"), cue, QStringLiteral("Descendre"), keys(Qt::ALT | Qt::Key_Down), W},
        {QStringLiteral("enterGroup"), cue, QStringLiteral("Mettre dans le groupe précédent"),
         keys(Qt::ALT | Qt::Key_Right), W},
        {QStringLiteral("leaveGroup"), cue, QStringLiteral("Sortir du groupe"), keys(Qt::ALT | Qt::Key_Left), W},
        {QStringLiteral("group"), cue, QStringLiteral("Regrouper la sélection"), keys(Qt::CTRL | Qt::Key_G), W},
        {QStringLiteral("ungroup"), cue, QStringLiteral("Dissocier le groupe"), keys(Qt::CTRL | Qt::SHIFT | Qt::Key_G), W},
        {QStringLiteral("renumber"), cue, QStringLiteral("Renuméroter la sélection…"),
         keys(Qt::CTRL | Qt::SHIFT | Qt::Key_R), W},
        {QStringLiteral("go"), run, QStringLiteral("GO"), keys(QKeyCombination(Qt::Key_Space)), W},
        {QStringLiteral("stop"), run, QStringLiteral("Arrêter la sélection"), {}, W},
        // PANIC sur Échap, la touche la plus accessible (essai Mac réel, 2026-12-13 : F12 y règle le
        // volume sans Fn) ; Tout arrêter sur F12.
        {QStringLiteral("stopAll"), run, QStringLiteral("Tout arrêter (hors saisie)"),
         keys(QKeyCombination(Qt::Key_F12)), W},
        {QStringLiteral("stopAllAnywhere"), run, QStringLiteral("Tout arrêter (partout)"),
         keys(Qt::SHIFT | Qt::Key_F12), A, true},
        {QStringLiteral("panicOutsideInput"), run, QStringLiteral("PANIC (hors saisie)"),
         keys(QKeyCombination(Qt::Key_Escape)), W},
        {QStringLiteral("panic"), run, QStringLiteral("PANIC (partout)"), keys(Qt::SHIFT | Qt::Key_Escape), A, true},
        {QStringLiteral("pause"), run, QStringLiteral("Mettre en pause la sélection"), {}, W},
        {QStringLiteral("resume"), run, QStringLiteral("Reprendre la sélection"), {}, W},
        {QStringLiteral("pauseAll"), run, QStringLiteral("Tout mettre en pause"), {}, W},
        {QStringLiteral("resumeAll"), run, QStringLiteral("Tout reprendre"), {}, W},
        {QStringLiteral("restart"), run, QStringLiteral("Redémarrer la sélection"), {}, W},
        {QStringLiteral("goTo"), run, QStringLiteral("Aller à… (dans la cible)"), {}, W},
        {QStringLiteral("startAt"), run, QStringLiteral("Lancer à…"), {}, W},
        {QStringLiteral("restartAtFailure"), run, QStringLiteral("Relancer à la position de l'échec…"), {}, W},
        {QStringLiteral("previous"), run, QStringLiteral("Cue précédente"), {}, W},
        {QStringLiteral("next"), run, QStringLiteral("Cue suivante"), {}, W},
    };
}

bool readable(const QKeySequence& s)
{
    if (s.isEmpty())
        return false;
    for (int i = 0; i < s.count(); ++i)
        if (s[i].key() == Qt::Key_unknown || s[i].key() == 0)
            return false;
    return true;
}

// Touche qui produit un caractère (lettre, chiffre, espace…) sans Ctrl, Alt ni Méta.
bool printable(const QKeySequence& s)
{
    const QKeyCombination c = s[0];
    const bool command = c.keyboardModifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
    return !command && c.key() < Qt::Key_Escape;
}

} // namespace

const std::vector<ShortcutEntry>& shortcutCatalog()
{
    static const std::vector<ShortcutEntry> catalog = buildCatalog();
    return catalog;
}

const ShortcutEntry* findShortcut(const QString& id)
{
    for (const ShortcutEntry& e : shortcutCatalog())
        if (e.id == id)
            return &e;
    return nullptr;
}

ShortcutMap defaultShortcuts()
{
    ShortcutMap map;
    for (const ShortcutEntry& e : shortcutCatalog())
        map[e.id] = e.defaults;
    return map;
}

ShortcutMap resolveShortcuts(const std::map<QString, QString>& stored)
{
    ShortcutMap map = defaultShortcuts();
    for (const auto& [id, text] : stored)
        if (map.contains(id)) {
            QList<QKeySequence> sequences = QKeySequence::listFromString(text, QKeySequence::PortableText);
            if (text.trimmed().isEmpty())
                sequences.clear(); // « » : aucun raccourci (listFromString rend une séquence vide)
            map[id] = sequences;
        }
    return map;
}

std::map<QString, QString> storeShortcuts(const ShortcutMap& shortcuts, const std::map<QString, QString>& previous)
{
    std::map<QString, QString> stored;
    for (const auto& [id, text] : previous)
        if (!findShortcut(id))
            stored[id] = text;
    for (const ShortcutEntry& e : shortcutCatalog()) {
        const auto it = shortcuts.find(e.id);
        if (it != shortcuts.end() && it->second != e.defaults)
            stored[e.id] = QKeySequence::listToString(it->second, QKeySequence::PortableText);
    }
    return stored;
}

QStringList validateShortcuts(const ShortcutMap& shortcuts)
{
    QStringList problems;
    struct Used {
        QKeySequence sequence;
        const ShortcutEntry* entry;
    };
    std::vector<Used> used;
    for (const ShortcutEntry& e : shortcutCatalog()) {
        const auto it = shortcuts.find(e.id);
        const QList<QKeySequence> sequences = it == shortcuts.end() ? e.defaults : it->second;
        if (e.required && sequences.isEmpty())
            problems << QStringLiteral("« %1 » doit garder un raccourci : c'est la sortie de secours au clavier.")
                            .arg(e.label);
        for (const QKeySequence& s : sequences) {
            const QString text = s.toString(QKeySequence::NativeText);
            if (!readable(s)) {
                problems << QStringLiteral("« %1 » : raccourci illisible.").arg(e.label);
                continue;
            }
            if (e.scope == ShortcutScope::Anywhere && s.count() > 1)
                problems << QStringLiteral("« %1 » : un raccourci actif partout doit être une seule touche (%2).")
                                .arg(e.label, text);
            else if (e.scope == ShortcutScope::Anywhere && printable(s))
                problems << QStringLiteral("« %1 » : %2 empêcherait de saisir ce caractère dans un champ ; "
                                           "ajoutez Ctrl, Alt ou une touche de fonction.")
                                .arg(e.label, text);
            for (const Used& u : used)
                if (s.matches(u.sequence) != QKeySequence::NoMatch || u.sequence.matches(s) != QKeySequence::NoMatch) {
                    problems << (u.entry == &e
                                     ? QStringLiteral("« %1 » : %2 est indiqué deux fois.").arg(e.label, text)
                                     : QStringLiteral("%1 est utilisé par « %2 » et par « %3 ».")
                                           .arg(text, u.entry->label, e.label));
                    break;
                }
            used.push_back({s, &e});
        }
    }
    return problems;
}

QString shortcutText(const QList<QKeySequence>& sequences)
{
    return QKeySequence::listToString(sequences, QKeySequence::NativeText);
}

} // namespace cueba::ui
