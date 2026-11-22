#pragma once

#include <QKeySequence>
#include <QList>
#include <QString>
#include <QStringList>

#include <map>
#include <vector>

namespace cueba::ui {

// Portée d'un raccourci.
// Window : raccourci de la fenêtre. Dans un champ de saisie, une touche sans Ctrl, Alt ni Méta
//          reste à la saisie (MainWindow::eventFilter).
// Anywhere : agit quel que soit le focus, même dans un champ de saisie ou une boîte modale
//            (Tout arrêter, PANIC). Une seule touche, jamais une touche imprimable seule.
enum class ShortcutScope { Window, Anywhere };

struct ShortcutEntry {
    QString id;       // identifiant stable, clé du fichier de préférences
    QString category; // libellé de la catégorie (boîte Préférences)
    QString label;    // libellé de l'action
    QList<QKeySequence> defaults;
    ShortcutScope scope = ShortcutScope::Window;
    bool required = false; // ne peut pas rester sans raccourci (sortie de secours au clavier)
};

// Raccourcis configurables, dans l'ordre d'affichage. Table pure : aucune dépendance à la fenêtre.
const std::vector<ShortcutEntry>& shortcutCatalog();
const ShortcutEntry* findShortcut(const QString& id);

// Séquences de chaque entrée du catalogue, par identifiant.
using ShortcutMap = std::map<QString, QList<QKeySequence>>;

// Valeurs par défaut, remplacées par les valeurs enregistrées (texte portable de QKeySequence,
// plusieurs séquences séparées par « ; », vide : aucun raccourci). Les identifiants inconnus
// sont ignorés ici (voir storeShortcuts, qui les conserve).
ShortcutMap defaultShortcuts();
ShortcutMap resolveShortcuts(const std::map<QString, QString>& stored);
// Ce qu'il faut enregistrer : seulement les écarts aux valeurs par défaut, plus les
// identifiants inconnus de « previous » (réglages d'une version future, jamais perdus).
std::map<QString, QString> storeShortcuts(const ShortcutMap& shortcuts, const std::map<QString, QString>& previous);

// Problèmes, en français : séquence illisible, conflit (y compris préfixe d'une séquence à
// plusieurs accords), raccourci « partout » imprimable ou en plusieurs accords, raccourci
// obligatoire vide. Vide : tout est valide.
QStringList validateShortcuts(const ShortcutMap& shortcuts);

// Texte lisible pour l'interface (format natif de la plateforme).
QString shortcutText(const QList<QKeySequence>& sequences);

} // namespace cueba::ui
