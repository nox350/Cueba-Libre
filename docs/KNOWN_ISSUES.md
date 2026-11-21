# Cueba - Libre — Problèmes connus

| # | Problème | Impact | Statut |
|---|---|---|---|
| K1 | ~~Qt 6.12 absent~~ | — | **Résolu** le 2026-11-21 (Qt 6.12.0 installée, socle compilé) |
| K2 | La FFmpeg système (6.1.1, Ubuntu) est compilée avec `--enable-gpl` | Inutilisable pour une redistribution LGPL | Décidé : FFmpeg LGPL compilée par nos soins (phase 3) |
| K3 | `pipewire-jack` absent : les clients JACK ne peuvent pas joindre PipeWire | Bloquant pour la phase 3 si le backend JACK est retenu | Proposer l'installation en phase 3 |
| K5 | Avertissement CMake « Could NOT find WrapVulkanHeaders » (en-têtes Vulkan absents) | Aucun : Vulkan n'est pas utilisé | Sans objet |
| K4 | Aucune compilation ni aucun test sous Windows ou macOS | — | Prévu en phase 9 |
