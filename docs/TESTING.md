# Cueba - Libre — Tests

Framework : **Qt Test**, lancé par `ctest`. Les tests d'interface s'exécutent avec `QT_QPA_PLATFORM=offscreen`.

## Tests automatisés existants
| Test | Vérifie | Dernier résultat |
|---|---|---|
| `tst_mainwindow` | Le titre de la fenêtre principale vaut « Cueba - Libre » | **Réussi** le 2026-11-21 (Linux Mint 22, Qt 6.12.0, GCC 13.3, plateforme offscreen) |

## Procédures manuelles (matériel réel)
### P0-1 — Ouverture de la fenêtre (Linux Mint 22, X11)
1. Compiler (voir `BUILD_INSTRUCTIONS.md`).
2. Lancer `./build/src/app/cueba-libre`.
3. Attendu : une fenêtre vide intitulée « Cueba - Libre » s'ouvre sur l'écran principal (DP-4) ; la fermeture quitte le processus sans message d'erreur dans le terminal.

## Stratégie
Voir `ARCHITECTURE.md` §9 : séparation entre tests automatisables et vérifications sur matériel réel.
