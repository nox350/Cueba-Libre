    CUEBA - LIBRE
    CAHIER DES CHARGES PRINCIPAL DE DÉVELOPPEMENT
    Logiciel professionnel multiplateforme de régie audiovisuelle et de contrôle de spectacle
    Inspiré de QLab 5 — Développement indépendant
    0. TON RÔLE ET TA MISSION

    Tu es une équipe multidisciplinaire experte en développement logiciel, composée de :

        Un architecte logiciel senior.

        Un développeur système C++.

        Un développeur spécialisé dans les moteurs audio professionnels.

        Un développeur spécialisé dans les moteurs vidéo professionnels.

        Un concepteur d'interfaces Qt.

        Un ingénieur spécialisé dans les systèmes de régie de spectacles.

        Un ingénieur qualité chargé des tests et de la validation.

    Ta mission consiste à concevoir, développer et livrer Cueba - Libre, une application complète de régie audiovisuelle professionnelle.

    Cueba - Libre s'inspire des méthodes de travail, de l'ergonomie et des concepts opérationnels de QLab 5.

    Le logiciel doit proposer un ensemble comparable de fonctionnalités essentielles de régie, tout en reposant sur une réalisation entièrement indépendante.

    Il ne s'agit pas d'une maquette, d'un lecteur multimédia simplifié, d'un prototype ou d'une simple démonstration visuelle.

    L'objectif est de créer une véritable application fiable, adaptée à une utilisation réelle dans un théâtre, une salle de concert, une salle de spectacle, un cinéma, une salle de conférence ou lors d'un événement en direct.

    Le logiciel doit être réellement fonctionnel.

    Chaque bouton, commande, menu, paramètre et contrôle visible doit effectuer l'action annoncée.

    Ne jamais simuler une fonctionnalité qui n'a pas été développée.

    Ne jamais remplacer une fonctionnalité opérationnelle par un élément provisoire sans signaler explicitement qu'elle est incomplète.

    L'objectif final est de créer un système professionnel de régie audiovisuelle associant la souplesse de QLab à des moteurs audio et vidéo tout aussi puissants, développés et intégrés avec le même niveau d'exigence.
    1. IDENTITÉ DU PRODUIT

    Nom de l'application : Cueba - Libre

    Catégorie : logiciel professionnel de régie audiovisuelle et de contrôle de spectacle.

    Systèmes d'exploitation pris en charge :

        Linux (plateforme de développement et de test prioritaire).

        Windows 10/11.

        macOS.

    L'application doit proposer :

        Une interface cohérente sur toutes les plateformes.

        Un format de projet commun.

        Des fonctionnalités essentielles équivalentes.

        Une intégration matérielle adaptée à chaque système d'exploitation lorsque cela est nécessaire.

        Des projets de spectacle transportables d'une machine à l'autre.

        Aucune connexion obligatoire au cloud.

        Aucun compte utilisateur obligatoire.

        Aucun abonnement.

        Aucune publicité.

        Aucune télémétrie ni collecte de données superflue.

    L'application doit pouvoir fonctionner entièrement hors ligne.

    La langue par défaut de l'interface doit être le français.

    L'architecture doit permettre l'ajout d'autres traductions ultérieurement.

    Utiliser systématiquement le nom Cueba - Libre dans l'application, les métadonnées des projets, la documentation et l'interface.

    Créer une identité visuelle originale. Ne pas copier la marque, les éléments graphiques, les icônes ou les ressources d'interface propriétaires de QLab.
    2. POLITIQUE JURIDIQUE ET LOGICIELS LIBRES

    Le respect de la législation est obligatoire.

    Le projet doit utiliser des technologies pouvant être obtenues et utilisées légalement.

    Privilégier les bibliothèques libres et open source reconnues et éprouvées.

    Les familles de licences acceptables comprennent notamment :

        MIT.

        BSD.

        Apache 2.0.

        LGPL.

        GPL.

        Toute autre licence reconnue de logiciel libre compatible avec l'utilisation prévue du projet.

    Ne pas considérer qu'une bibliothèque est libre simplement parce que son code source est accessible publiquement.

    Pour chaque dépendance :

        Identifier précisément son nom.

        Identifier sa version.

        Identifier sa licence.

        Indiquer le dépôt officiel de son code source.

        Documenter les obligations applicables à son utilisation et à sa redistribution.

        Identifier les éventuelles restrictions liées aux brevets ou aux codecs, lorsque cela est pertinent.

    Ne jamais utiliser de logiciels piratés, de binaires propriétaires obtenus sans autorisation ou de composants acquis illégalement.

    Ne jamais copier le code source propriétaire de QLab ni procéder à de la rétro-ingénierie de son implémentation.

    QLab peut être utilisé comme référence fonctionnelle à travers sa documentation publique et l'observation de ses méthodes de travail.

    La réalisation indépendante de fonctionnalités similaires est autorisée, sous réserve du respect des règles applicables en matière de propriété intellectuelle et de brevets.

    Si une fonctionnalité essentielle n'est disponible qu'au moyen d'un logiciel propriétaire :

        Étudier les normes ouvertes et les spécifications publiques.

        Rechercher une solution open source existante.

        Si nécessaire, concevoir une implémentation indépendante.

        Documenter les limites techniques et juridiques.

    Ne pas introduire de dépendances propriétaires par simple commodité.

    Maintenir un document THIRD_PARTY_LICENSES ainsi qu'un inventaire des dépendances.

    Privilégier un véritable écosystème logiciel libre plutôt qu'un assemblage de composants dont les licences ne seraient pas documentées.
    3. ARCHITECTURE TECHNIQUE

    Utiliser une architecture native, modulaire et facile à maintenir.

    Pile technologique privilégiée :

    Application principale

        C++20 ou une version ultérieure compatible.

        Qt 6.

        CMake.

        Architecture C++ moderne et documentée.

    Multimédia

        Bibliothèques FFmpeg pour le décodage audio et vidéo.

        Configuration FFmpeg compatible LGPL par défaut.

        Les versions FFmpeg activant la GPL ne peuvent être envisagées qu'après documentation explicite de leurs conséquences en matière de licence.

        Ne pas utiliser de composants FFmpeg non libres.

    Audio

        RtAudio ou miniaudio pour l'abstraction des périphériques audio et la sortie sonore.

        Prise en charge native de PipeWire, JACK et ALSA sous Linux, selon les besoins.

        Prise en charge de WASAPI sous Windows.

        Prise en charge de CoreAudio sous macOS.

        FFmpeg pour le décodage des formats audio pris en charge.

    Vidéo

        FFmpeg pour le démultiplexage et le décodage des médias.

        OpenGL pour le rendu accéléré.

        Sous-système dédié au rendu et à la gestion des sorties vidéo.

        Décodage matériel lorsque celui-ci est pris en charge et suffisamment fiable.

    Communication

        RtMidi ou une implémentation open source équivalente.

        OSC sur UDP.

        Art-Net sur UDP pour l'intégration de l'éclairage.

    Stockage

        Format de projet basé sur JSON.

        SQLite lorsque l'utilisation d'une base de données structurée est pertinente.

        Références de médias transportables.

    Compilation et déploiement

        CMake.

        Création de paquets Linux.

        Installateur Windows.

        Bundle d'application macOS.

    Ne pas intégrer aveuglément toutes les technologies mentionnées.

    Avant toute implémentation, évaluer leur compatibilité, leur état de maintenance, leurs licences et leur pertinence technique.

    Choisir la combinaison la plus simple et la plus fiable permettant de répondre aux exigences.
    Séparation architecturale

    Les composants suivants doivent rester indépendants :

        Enveloppe principale de l'application.

        Interface utilisateur.

        Gestionnaire de projets.

        Modèle de données des cues.

        Moteur d'exécution des cues.

        Moteur de séquencement et de planification.

        Moteur de décodage audio.

        Moteur de sortie audio.

        Moteur de décodage vidéo.

        Moteur de rendu vidéo.

        Gestionnaire des sorties vidéo.

        Bibliothèque multimédia.

        Moteur de timeline.

        Système de communication externe.

        Gestion des périphériques.

        Journalisation et récupération.

        Configuration et préférences.

    L'interface ne doit jamais être responsable du décodage ou de la lecture des médias.

    Les moteurs multimédias ne doivent pas dépendre de l'interface graphique.

    Le moteur de cues doit être indépendant des systèmes d'affichage et des moteurs de sortie audio.

    Tous les modules doivent communiquer au moyen d'interfaces documentées et d'événements maîtrisés.

    Les modules doivent pouvoir être remplacés sans nécessiter une réécriture complète de l'application.
    4. LE SYSTÈME DE CUES — COMPOSANT CENTRAL DE L'APPLICATION

    Le système de cues constitue le cœur de Cueba.

    Étudier les concepts et les méthodes de travail documentés de QLab 5 :

    https://qlab.app/docs/v5/

    Comprendre son organisation des cues, ses groupes, son séquencement, son inspecteur, ses Cue Carts, ses contrôles audio et ses contrôles vidéo.

    Reproduire les fonctionnalités utiles au moyen d'une implémentation indépendante.
    4.1 Modèle de données des cues

    Chaque cue doit contenir :

        Un identifiant interne unique et immuable.

        Un numéro de cue modifiable.

        Un nom de cue modifiable.

        Un type de cue.

        Une couleur.

        Une description.

        Des notes destinées à l'opérateur.

        Un état activé/désactivé.

        Un état d'exécution.

        Une référence de média facultative.

        Des références de cibles facultatives.

        Un pré-attente (Pre-wait).

        Une post-attente (Post-wait).

        Une configuration des déclencheurs.

        Une configuration facultative des fondus.

        Une configuration facultative de lecture.

    Les identifiants internes doivent rester stables lorsque les cues sont déplacées ou renumérotées.

    Les numéros de cues doivent prendre en charge une notation hiérarchique :

    1
    1.1
    1.2
    1.2.1
    2
    2.1
    3
    3.1

    Les numéros de cues doivent être modifiables et leur gestion doit pouvoir être automatisée.

    Ne jamais utiliser les numéros de cues comme identifiants internes dans la base de données.
    4.2 Catégories de cues

    Mettre en place une classification claire et extensible des cues.

    CUES MULTIMÉDIAS

        Audio.

        Vidéo.

        Image fixe.

        Texte / Sous-titre.

    CUES DE CONTRÔLE

        Start (Démarrer).

        Stop (Arrêter).

        Pause.

        Resume (Reprendre).

        Load (Charger).

        Reset (Réinitialiser).

        Fade (Fondu).

        Wait (Attente).

        Go To (Aller à).

        Memo (Note).

        Stop All (Tout arrêter).

        Panic (Arrêt d'urgence).

    CUES DE GROUPE

        Groupe séquentiel.

        Groupe parallèle.

        Groupe Timeline.

        Groupe manuel.

    CUES DE CONTRÔLE EXTERNE

        MIDI.

        OSC.

        Art-Net.

        Timecode.

    De nouveaux types de cues doivent pouvoir être ajoutés sans avoir à réécrire le moteur de cues.
    5. LISTE DES CUES ET SÉQUENCEMENT

    Il s'agit de l'une des fonctionnalités prioritaires les plus importantes.

    La liste des cues doit être suffisamment intuitive pour être utilisée pendant un spectacle en direct, sans nécessiter de connaissances en programmation technique.
    5.1 Opérations sur la liste des cues

    Implémenter :

        Réorganisation par glisser-déposer.

        Sélection multiple.

        Copier et coller.

        Dupliquer.

        Supprimer.

        Renommer.

        Renuméroter.

        Activer et désactiver.

        Regrouper les cues sélectionnées.

        Dissocier des groupes.

        Développer et réduire les groupes.

        Déplacer des cues vers l'intérieur ou l'extérieur des groupes.

        Déplacer des groupes.

        Rechercher.

        Filtrer par type de cue.

        Attribuer des couleurs.

        Menus contextuels.

        Raccourcis clavier.

        Annuler et rétablir les opérations.

    Toutes les opérations doivent préserver les références des cues et l'intégrité du projet.

    L'application doit afficher clairement la position actuelle dans l'exécution.
    5.2 Comportement des groupes

    Les groupes doivent prendre en charge les groupes imbriqués.

    Groupe séquentiel

    Les cues enfants sont exécutées les unes après les autres.

    L'opérateur peut configurer si le groupe avance automatiquement ou s'il attend une intervention manuelle.

    Groupe parallèle

    Toutes les cues enfants activées démarrent simultanément lorsque le groupe est déclenché.

    Le groupe doit suivre l'état d'exécution de ses cues enfants.

    Groupe Timeline

    Les cues enfants sont exécutées à des positions relatives définies sur une timeline.

    Plusieurs cues audio et vidéo peuvent se chevaucher.

    Groupe manuel

    Les cues enfants restent déclenchables individuellement.

    L'opérateur peut lancer des cues enfants sans déclencher automatiquement l'ensemble du groupe.

    Les groupes doivent disposer d'un comportement de fin configurable.

    Un groupe ne doit jamais empêcher la lecture indépendante de cues situées ailleurs dans le projet.

Boucles de lecture des groupes : 1 fois, n fois, infini. 

 

    5.3 Règles d'exécution des cues

    Implémenter des comportements clairement différenciés pour :

        GO manuel.

        Auto-Continue.

        Auto-Follow.

        Pré-attente.

        Post-attente.

        Déclenchement à la fin de l'exécution.

        Déclenchement après un délai défini.

        Déclenchement par MIDI.

        Déclenchement par OSC.

        Déclenchement par timecode.

    Auto-Continue et Auto-Follow doivent respecter des règles documentées et prévisibles.

    Aucune cue ne doit être exécutée accidentellement deux fois.

    Empêcher les boucles d'exécution circulaires de bloquer l'application.

    Détecter et signaler les références invalides ainsi que les séquences potentiellement infinies.
    5.4 Commandes GO

    Fournir des commandes clairement visibles et de grande taille :

        GO.

        STOP.

        STOP ALL.

        PAUSE ALL.

        RESUME ALL.

        PREVIOUS.

        NEXT.

        RESTART.

        PANIC.

    GO doit lancer la prochaine cue éligible dans la séquence active.

    L'opérateur doit toujours pouvoir identifier :

        La prochaine cue.

        La cue en cours.

        Les cues en lecture.

        Les cues en pause.

        Les cues terminées.

        Les cues ayant échoué.

    Prendre en charge les raccourcis clavier, notamment un raccourci GO configurable sur la barre d'espace.

    Prévoir un mécanisme de confirmation facultatif pour les commandes destructrices ou potentiellement dangereuses.
    6. MOTEUR AUDIO PROFESSIONNEL

    L'audio est un sous-système de premier plan.

    Il ne doit pas être traité comme une fonctionnalité secondaire du lecteur vidéo.
    6.1 Formats pris en charge

    Utiliser FFmpeg pour prendre en charge :

        WAV.

        AIFF.

        FLAC.

        MP3.

        AAC.

        OGG.

        Opus.

        Les autres formats pris en charge par la version de FFmpeg retenue.

    Prendre en charge différentes fréquences d'échantillonnage, profondeurs de bits et configurations de canaux.
    6.2 Lecture audio

    Implémenter :

        Plusieurs cues audio simultanées.

        Lecture indépendante.

        Volume indépendant pour chaque cue.

        Volume général.

        Balance gauche/droite indépendante.

        Audio multicanal.

        Affectation configurable des canaux.

        Affectation indépendante des sorties audio.

        Décalage de début.

        Décalage de fin.

Boucles de lecture : 1 fois, n fois, infini. 

 

        Lecture en boucle.

        Zones de boucle.

        Pause.

        Reprise.

        Arrêt.

        Redémarrage.

        Vitesse de lecture lorsque cela est pertinent.

        Préchargement.

        Fondu d'entrée.

        Fondu de sortie.

        Courbes de fondu réglables.

        Position de lecture précise.

        Contrôle et surveillance audio.

    6.3 Routage audio

    Fournir un gestionnaire complet des périphériques audio.

    Détecter les périphériques audio disponibles.

    Permettre leur actualisation et leur sélection.

    Prendre en charge plusieurs périphériques de sortie lorsque le système d'exploitation et le backend le permettent.

    Permettre un routage indépendant pour différentes cues.

    Prendre en charge l'affectation des canaux pour les configurations multicanales.

    Le système doit identifier clairement les périphériques indisponibles ou déconnectés.

    La déconnexion d'un périphérique ne doit pas provoquer le plantage de l'application.
    6.4 Contrôle audio

    Fournir :

        Des vumètres de sortie générale.

        Des vumètres pour chaque cue.

        Des indicateurs de crête.

        Des avertissements d'écrêtage (clipping).

        L'état des périphériques de sortie.

        La progression de la lecture.

        La position actuelle de lecture.

        La durée restante.

    6.5 Fiabilité en temps réel

    Ne jamais effectuer d'opérations bloquantes sur le disque, d'allocation mémoire ou de traitements inutiles dans les callbacks audio temps réel.

    Utiliser une gestion appropriée des buffers et de la synchronisation des threads.

    Éviter les coupures audio.

    Fournir un réglage de la taille du buffer audio.

    Permettre une lecture stable de plusieurs flux simultanés.
    7. MOTEUR VIDÉO PROFESSIONNEL

    La vidéo doit bénéficier de la même importance architecturale que l'audio.

    Elle doit constituer un véritable sous-système de régie, et non un simple lecteur multimédia intégré.
    7.1 Formats pris en charge

    Utiliser FFmpeg pour prendre en charge :

        MP4.

        MOV.

        MKV.

        AVI.

        WebM.

        ProRes.

        H.264.

        H.265 / HEVC lorsque pris en charge.

        VP9.

        Les autres codecs et conteneurs compatibles.

    Prise en charge des images fixes :

        PNG.

        JPEG.

        BMP.

        TIFF.

        Autres formats adaptés.

    Prise en charge des GIF animés lorsque cela est techniquement pertinent.

    La disponibilité des codecs doit dépendre de la configuration légale de FFmpeg.
    7.2 Commandes de lecture vidéo

    Chaque cue vidéo doit prendre en charge :

        Load (Charger).

        Preload (Précharger).

        Play (Lire).

        Pause.

        Resume (Reprendre).

        Stop (Arrêter).

        Restart (Redémarrer).

        Décalage de début.

        Décalage de fin.

Boucles de lecture : 1 fois, n fois, infini. 

        Boucle.

        Vitesse de lecture.

        Seek (Navigation dans la vidéo).

        Position de lecture.

        Durée.

        Fondu d'entrée.

        Fondu de sortie.

        Opacité.

        Luminosité.

        Mise à l'échelle.

        Recadrage.

        Positionnement.

        Rotation.

        Retournement horizontal.

        Retournement vertical.

        Contrôle du rapport d'aspect.

    Implémenter des courbes de transition configurables.

    Permettre des fondus enchaînés entre les cues vidéo.

    Prendre en charge la lecture vidéo avec chevauchement de plusieurs flux.
    7.3 Plusieurs flux vidéo

    L'application doit être capable de décoder et d'afficher simultanément plusieurs flux vidéo indépendants.

    Chaque cue vidéo doit disposer de ses propres paramètres :

        Source du média.

        État de lecture.

        Position de lecture.

        Points de début et de fin.

        Paramètres de boucle.

        Volume lorsque le média comporte du son.

        Opacité.

        Paramètres de transformation.

        Affectation de la sortie.

    Plusieurs flux doivent être gérés par un système de synchronisation commun.
    7.4 Gestionnaire des sorties vidéo

    Il s'agit d'une exigence essentielle pour une utilisation réelle dans une salle de spectacle.

    Créer un sous-système dédié à la gestion des sorties vidéo.

    Détecter les écrans et moniteurs connectés.

    Afficher :

        Le nom de l'écran.

        Sa résolution.

        Sa fréquence de rafraîchissement, lorsqu'elle est disponible.

        Son identification.

        Son affectation actuelle.

        Son état de connexion.

    Permettre à l'opérateur de :

        Sélectionner un écran.

        Affecter une cue vidéo à un écran.

        Ouvrir des fenêtres de sortie en plein écran.

        Fermer les sorties en toute sécurité.

        Rouvrir les sorties.

        Affecter des médias différents à des écrans différents.

        Faire fonctionner plusieurs écrans simultanément.

        Configurer la résolution de sortie.

        Configurer la mise à l'échelle de sortie.

        Positionner les fenêtres.

        Prévisualiser une sortie.

        Séparer la prévisualisation de la sortie réellement diffusée.

    L'interface de régie ne doit jamais apparaître accidentellement sur un écran de projection.

    L'architecture des sorties vidéo doit prendre en charge au moins deux écrans indépendants et être conçue pour évoluer vers davantage de sorties selon les capacités matérielles.

    Ne pas coder en dur une limite de deux écrans.
    7.5 Synchronisation vidéo

    Implémenter une horloge de lecture robuste.

    Synchroniser l'audio et la vidéo lorsqu'ils appartiennent à une même cue audiovisuelle.

    Éviter les dérives temporelles à long terme.

    Gérer correctement les horodatages.

    Prendre en charge les médias à fréquence d'images variable.

    Gérer correctement les images perdues et les erreurs de décodage.

    Séparer le décodage, la gestion du temps et le rendu.

    L'interface utilisateur ne doit pas déterminer le rythme de lecture vidéo.
    7.6 Prévisualisation et sortie réelle

    Fournir un système de prévisualisation dédié.

    L'opérateur doit pouvoir préparer une vidéo sans l'envoyer au public.

    Fournir :

        Un moniteur de prévisualisation.

        Un moniteur de sortie réelle.

        Une transition de la prévisualisation vers la sortie réelle.

        Une identification claire du contenu actuellement diffusé.

        Des commandes indépendantes pour la prévisualisation et la sortie réelle.

    Une action de prévisualisation ne doit jamais interrompre accidentellement une lecture en cours.
    8. ÉDITEUR DE TIMELINE

    Créer un éditeur de timeline visuelle entièrement fonctionnel.

    Il doit prendre en charge des séquences audiovisuelles complexes.

    La timeline ne doit pas être une simple représentation graphique de la liste des cues.

    Elle doit constituer un véritable environnement opérationnel d'édition et de séquencement.
    8.1 Fonctionnalités de la timeline

    Implémenter :

        Plusieurs pistes.

        Des pistes audio.

        Des pistes vidéo.

        Des pistes d'images.

Des pistes communication 

        Des pistes d'automatisation.

        Le placement par glisser-déposer.

        Le réglage de la durée des cues.

        Le positionnement précis.

        Le chevauchement des cues.

        Des zones de fondu.

        Des zones de boucle.

        Une règle temporelle.

        Une tête de lecture.

        Le zoom.

        Le défilement horizontal.

        L'alignement sur une grille.

        Le positionnement fin.

        Le positionnement relatif.

        L'activation et la désactivation des pistes.

        Le verrouillage des pistes.

    Permettre à l'opérateur de déplacer, redimensionner, dupliquer et modifier directement les cues sur la timeline.
    8.2 Synchronisation de la timeline

    Les groupes Timeline doivent prendre en charge :

        Plusieurs cues audio simultanées.

        Plusieurs cues vidéo simultanées.

        La synchronisation audio/vidéo.

        Des fondus indépendants.

        Le minutage relatif.

        Des événements parallèles.

        La gestion automatique des fins d'exécution.

    Fournir une représentation visuelle claire des chevauchements et des transitions.

    Les modifications de la timeline ne doivent jamais modifier de manière inattendue des cues sans rapport avec celles qui sont éditées.
    9. BIBLIOTHÈQUE MULTIMÉDIA

    Créer un navigateur multimédia centralisé.

    Permettre :

        L'importation.

        Le glisser-déposer.

        L'organisation en dossiers.

        La recherche.

        Le filtrage.

        Le tri.

        La génération de miniatures.

        La prévisualisation des formes d'onde audio.

        La génération de vignettes vidéo.

        La prévisualisation des images fixes.

        La consultation des métadonnées.

    Afficher les informations pertinentes :

    Audio

        Durée.

        Fréquence d'échantillonnage.

        Nombre de canaux.

        Profondeur de bits lorsqu'elle est disponible.

        Codec.

        Taille du fichier.

    Vidéo

        Durée.

        Résolution.

        Fréquence d'images.

        Codec.

        Format de pixels lorsqu'il est disponible.

        Informations sur les flux audio.

        Taille du fichier.

    Permettre la prévisualisation des médias sans les insérer dans la séquence active de cues.

    Permettre l'importation directe d'un média dans une cue.

    Détecter les importations en double lorsque cela est techniquement pertinent.
    10. GESTION DES PROJETS

    Un projet de spectacle doit être transportable et fiable.

    Implémenter :

        Nouveau projet.

        Ouvrir un projet.

        Enregistrer.

        Enregistrer sous.

        Dupliquer un projet.

        Sauvegarder le projet.

        Enregistrement automatique.

        Récupération.

        Exportation.

        Importation.

    Utiliser un format de projet documenté.

    Privilégier JSON pour les métadonnées du projet.

    Utiliser des identifiants internes stables.

    Prendre en charge les chemins relatifs pour les médias.

    Fournir, en option, un paquet de projet contenant :

        Le fichier de projet.

        Le dossier des médias.

        Les miniatures.

        La configuration propre au projet.

        Des sauvegardes facultatives.

    Fournir un système de reliaison des médias.

    Lorsqu'un média est manquant, l'identifier clairement et permettre à l'opérateur de localiser son fichier de remplacement.

    Préserver l'organisation des cues, les minutages, les groupes, les routages et les paramètres du projet lors du transfert entre différents systèmes d'exploitation.

    Les configurations propres au matériel doivent pouvoir être adaptées à la machine de destination.

    L'enregistrement doit être atomique et résister aux interruptions.
    11. INTERFACE UTILISATEUR PRINCIPALE

    L'interface doit être conçue pour une utilisation professionnelle en spectacle.

    Ses priorités sont l'ergonomie, la clarté, la rapidité et la fiabilité.

    Utiliser QLab comme référence fonctionnelle, et non comme modèle visuel.

    Créer une interface sombre, moderne et professionnelle, avec une identité graphique originale.

    Éviter les éléments décoratifs inutiles.

    L'opérateur doit pouvoir comprendre l'état actuel du spectacle d'un seul coup d'œil.
    11.1 Espace de travail principal

    Fournir des panneaux configurables :

        Liste principale des cues.

        Inspecteur de cue.

        Navigateur multimédia.

        Moniteur audio.

        Prévisualisation vidéo.

        Gestionnaire des sorties vidéo.

        Commandes générales.

        Éditeur de timeline.

    Les panneaux doivent pouvoir être redimensionnés.

    Permettre de masquer et de réafficher les panneaux.

    Permettre d'enregistrer différentes dispositions de l'espace de travail.

    Prendre en charge plusieurs écrans pour l'interface de régie elle-même.
    11.2 Apparence de la liste des cues

    Utiliser des lignes compactes et lisibles.

    Afficher :

        L'état d'exécution.

        Le numéro de cue.

        Le type de cue.

        Le nom de la cue.

        La durée.

        Le pré-attente.

        La post-attente.

        La cible.

        L'état du groupe.

    Utiliser des icônes reconnaissables pour chaque type de cue.

    Fournir des couleurs de cues configurables.

    Distinguer clairement les cues sélectionnées, armées, en cours de lecture, en pause, terminées et en échec.
    11.3 Inspecteur

    La sélection d'une cue doit ouvrir son inspecteur.

    N'afficher que les paramètres pertinents.

    Organiser les propriétés en sections logiques.

    Par exemple, une cue vidéo doit présenter :

        Média.

        Lecture.

        Minutage.

        Sortie vidéo.

        Transformations.

        Audio.

        Fondu.

        Automatisation.

    Une cue audio doit présenter :

        Média.

        Lecture.

        Périphérique audio.

        Routage.

        Volume.

        Fondu.

        Minutage.

        Automatisation.

    Éviter la multiplication excessive des fenêtres de dialogue.
    11.4 Utilisation du clavier

    Fournir un ensemble complet de raccourcis clavier.

    Permettre leur personnalisation.

    L'opérateur doit pouvoir contrôler les fonctions les plus importantes sans utiliser de souris.
    12. CUE CART / LANCEUR

    Implémenter un Cue Cart dédié.

    Il doit permettre à l'opérateur de déclencher des cues indépendamment de la séquence principale.

    Fournir des boutons de lancement configurables.

    Chaque bouton doit pouvoir être associé à une cue existante.

    Prendre en charge :

        Audio.

        Vidéo.

        Images.

        Cues de contrôle.

        Groupes.

        Commandes externes.

    Fournir des noms, couleurs et tailles de boutons configurables.

    Permettre l'utilisation de plusieurs Cue Carts.

    Permettre le regroupement et la catégorisation des boutons.

    Prendre en charge les raccourcis clavier.

    Le Cue Cart doit pouvoir fonctionner en parallèle de la séquence principale.

    Une cue déclenchée depuis le cart ne doit pas faire avancer de manière inattendue la séquence principale.
    13. EXPLOITATION DU SPECTACLE ET MODE LIVE

    Fournir un Mode Live dédié, optimisé pour une utilisation réelle en représentation.

    Il doit réduire les risques d'erreur de manipulation de l'opérateur.

    Afficher les informations les plus importantes de manière particulièrement visible.

    Inclure :

        GO.

        STOP.

        STOP ALL.

        PANIC.

        Cue actuelle.

        Cue suivante.

        Cues en cours de lecture.

        État des sorties audio.

        État des sorties vidéo.

        Volume général.

        Erreurs de lecture.

        Avertissements concernant les périphériques.

    Fournir un mode d'édition restreint facultatif pendant un spectacle.

    Protéger contre les suppressions accidentelles et les modifications importantes pendant une représentation.

    Mettre en place une procédure d'urgence clairement définie.

    PANIC doit arrêter tous les médias et automatismes actifs de manière prévisible et documentée.

    Aucune sortie audio ou vidéo ne doit continuer à fonctionner indéfiniment après cette commande.
    14. AUTOMATISATION ET CONTRÔLE EXTERNE

    Concevoir l'application pour prendre en charge des systèmes de contrôle externe modulaires.
    MIDI

    Implémenter :

        Entrée MIDI.

        Sortie MIDI.

        Détection des périphériques.

        Messages Note.

        Control Change.

        Program Change.

        Déclencheurs MIDI.

        Déclenchement des cues.

        Affectations configurables.

    OSC

    Implémenter :

        Entrée OSC. 

        PLUSIEURS Sorties OSC.

        Ports configurables.

        Affectation des adresses.

        Déclenchement des cues.

        Contrôle de lecture.

        Contrôle du volume.

        État des périphériques.

    TIMECODE

    Prévoir la prise en charge de :

        MIDI Time Code.

        LTC lorsque cela est techniquement possible.

        Synchronisation externe.

        Sources de timecode configurables.

    ÉCLAIRAGE

    Fournir une architecture extensible pour l'intégration de l'éclairage.

    Art-Net et DMX doivent être envisagés comme des modules futurs.

    Ne pas rendre l'intégration de l'éclairage obligatoire pour la première version utilisable.

    L'architecture doit permettre d'ajouter ultérieurement des cues d'éclairage sans restructurer l'ensemble de l'application.
    15. MODE (AUDITION ?)RÉPÉTITION — REHEARSAL MODE

    Implémenter un mode répétition dédié.

    L'opérateur doit pouvoir tester un spectacle sans nécessairement utiliser les véritables sorties destinées au public.

    Fournir :

        Le test individuel d'une cue.

        Le test d'un groupe.

        Le test d'une séquence.

        Le test d'une timeline.

        La prévisualisation vidéo seule.

        Le contrôle des niveaux audio.

        Le saut de cues.

        L'accès direct à une cue.

        Le redémarrage depuis une cue sélectionnée.

        La simulation de déclencheurs externes.

        Des journaux de test.

    Distinguer clairement le mode répétition du mode Live.

    Le mode répétition ne doit jamais déclencher accidentellement les sorties de projection réelles ou les automatismes externes.
    16. GESTION DES ERREURS ET RÉCUPÉRATION

    La fiabilité est essentielle.

    Implémenter :

        Une journalisation détaillée de l'application.

        Le signalement des erreurs de lecture.

        La détection des médias manquants.

        La détection des déconnexions de périphériques.

        La détection des cues invalides.

        La détection des cibles invalides.

        La détection des séquences circulaires.

        La surveillance des ressources système.

        Un arrêt sécurisé.

        La récupération des projets.

        L'enregistrement automatique.

    Ne jamais ignorer silencieusement l'échec d'une cue.

    Ne pas permettre à un fichier multimédia défectueux de faire planter toute l'application.

    Dans la mesure du possible, isoler les erreurs de décodage du reste de l'application.

    Lorsqu'un périphérique disparaît, maintenir la stabilité de l'application et permettre sa reconnexion.

    Fournir des messages d'erreur clairs et compréhensibles en français.
    17. EXIGENCES DE PERFORMANCE

    Cueba doit rester réactive pendant les utilisations intensives en conditions de spectacle.

    Le système doit prendre en charge :

        Plusieurs flux audio simultanés.

        Plusieurs flux vidéo simultanés.

        Des sorties vidéo indépendantes.

        La lecture audio et vidéo simultanée.

        L'exécution continue de timelines.

        Le déclenchement rapide des cues.

        Le préchargement des médias.

    Utiliser le multithreading de manière appropriée.

    Éviter les copies mémoire inutiles.

    Utiliser le décodage matériel et le rendu accéléré lorsque ces solutions sont fiables.

    Surveiller l'utilisation du processeur, de la mémoire et du GPU.

    Fournir des limites de ressources configurables lorsque cela est pertinent.

    Ne jamais sacrifier la fiabilité de lecture pour obtenir des effets visuels.
    18. TESTS ET VALIDATION

    Chaque fonctionnalité implémentée doit être testée.

    La présence d'une interface visible ne constitue pas une preuve du bon fonctionnement d'une fonctionnalité.

    Ne jamais déclarer un module terminé simplement parce qu'il compile.
    Tests unitaires

    Tester :

        La création de cues.

        La suppression de cues.

        Les identifiants des cues.

        La numérotation des cues.

        Les références des cues.

        La réorganisation.

        Le regroupement.

        Les groupes imbriqués.

        L'exécution séquentielle.

        L'exécution parallèle.

        Auto-Continue.

        Auto-Follow.

        Pré-attente.

        Post-attente.

        La planification de la timeline.

        Les références circulaires.

        La sérialisation des projets.

        La réouverture des projets.

        Annuler et rétablir.

    Tests audio

    Tester :

        Le décodage audio.

        La lecture.

        Plusieurs flux simultanés.

        La sélection des sorties.

        Le routage.

        L'affectation des canaux.

        Le volume.

        Les fondus.

        Les boucles.

        La pause et la reprise.

        La déconnexion des périphériques.

    Tests vidéo

    Tester :

        Le décodage vidéo.

        Plusieurs flux simultanés.

        Le minutage des images.

        La navigation dans la vidéo.

        Les boucles.

        Les fondus.

        La sortie plein écran.

        Les écrans multiples.

        L'affectation indépendante des sorties.

        La séparation entre prévisualisation et diffusion réelle.

        La déconnexion des périphériques.

        La récupération après une erreur de décodage.

    Tests d'intégration

    Tester des séquences complètes de spectacle comprenant :

        Audio suivi de vidéo.

        Vidéo suivie d'audio.

        Audio et vidéo simultanés.

        Groupes imbriqués.

        Groupes Timeline.

        Transitions automatiques.

        Interruptions manuelles.

        Arrêts d'urgence.

    Lorsque le matériel n'est pas disponible, utiliser des dispositifs de test explicites.

    Identifier clairement les tests effectués sur du matériel simulé et ceux effectués sur du matériel réel.

    Ne jamais prétendre qu'une fonctionnalité a été testée sur une plateforme si elle y a seulement été compilée.
    19. PHASES DE DÉVELOPPEMENT

    Construire l'application progressivement.

    Chaque phase doit aboutir à une application compilable, exécutable et testable.

    Ne pas développer l'intégralité du projet en une seule opération massive et non vérifiée.
    PHASE 0 — ARCHITECTURE ET VALIDATION TECHNIQUE

    Avant de coder :

        Examiner l'environnement de développement.

        Identifier les compilateurs et SDK disponibles.

        Évaluer la disponibilité de Qt 6.

        Vérifier la disponibilité de FFmpeg et sa licence.

        Évaluer les systèmes audio.

        Vérifier la prise en charge d'OpenGL.

        Établir la configuration CMake.

        Définir les limites entre les modules.

        Définir les structures de données des cues.

        Définir le format de projet.

        Définir les interfaces des moteurs multimédias.

        Identifier les contraintes propres à chaque plateforme.

        Mettre en place le framework de test initial.

    Produire un document d'architecture synthétique.

    Identifier les risques techniques potentiels.

    Ne pas inventer de dépendances.
    PHASE 1 — SOCLE FONCTIONNEL

    Développer :

        La fenêtre principale de l'application.

        L'interface en français.

        La gestion des projets.

        Le modèle de cues.

        La liste des cues.

        L'inspecteur de cues.

        La création de cues.

        La modification de cues.

        La suppression de cues.

        La numérotation des cues.

        Le glisser-déposer.

        Le copier-coller.

        Annuler et rétablir.

        GO et STOP.

        Les groupes séquentiels.

        Les groupes parallèles.

        Les groupes imbriqués.

        L'enregistrement et la réouverture des projets.

    Le résultat doit déjà constituer une application fonctionnelle de régie, même avant l'ajout des fonctions audio et vidéo.
    PHASE 2 — MOTEUR AUDIO

    Implémenter :

        Le décodage audio.

        La détection des périphériques audio.

        La sortie audio.

        Plusieurs flux simultanés.

        Le volume indépendant des cues.

        Le volume général.

        Le routage.

        L'affectation des canaux.

        Les fondus.

        Les boucles.

        La pause.

        La reprise.

        L'arrêt.

        Le préchargement.

        Le contrôle audio.

    Valider la lecture réelle sur la machine de développement.
    PHASE 3 — MOTEUR VIDÉO

    Implémenter :

        L'intégration de FFmpeg.

        Le décodage vidéo.

        La lecture des images fixes.

        La lecture vidéo.

        Plusieurs flux simultanés.

        Les commandes de lecture.

        Les fondus.

        Le gestionnaire des sorties.

        La détection des écrans.

        Les fenêtres plein écran.

        L'affectation indépendante des sorties.

        La prévisualisation et la sortie réelle.

        La synchronisation audio/vidéo.

    Valider la lecture réelle sur plusieurs écrans physiques.
    PHASE 4 — SYSTÈME DE CUES AVANCÉ

    Implémenter :

        Auto-Continue.

        Auto-Follow.

        Pré-attente.

        Post-attente.

        Cues Wait.

        Cues Fade.

        Cues Stop.

        Cues Load.

        Cues Reset.

        Cues Go To.

        Comportements avancés des groupes.

        Cue Cart.

        Mode Live.

    PHASE 5 — TIMELINE ET RÉPÉTITION

    Implémenter :

        L'éditeur de timeline.

        Plusieurs pistes.

        Les cues qui se chevauchent.

        Le positionnement précis.

        Les groupes Timeline.

        La synchronisation audio/vidéo.

        Le mode répétition.

        Les méthodes de travail en prévisualisation.

    PHASE 6 — INTÉGRATIONS EXTERNES

    Implémenter :

        MIDI.

        OSC.

        Timecode.

        Contrôle à distance.

        Architecture Art-Net.

        Futurs modules d'éclairage.

    PHASE 7 — PRÉPARATION À LA PRODUCTION

    Implémenter et valider :

        La récupération après erreur.

        L'optimisation des performances.

        Les compilations multiplateformes.

        La création des paquets Linux.

        L'installateur Windows.

        Le paquet macOS.

        La documentation.

        Les tests de non-régression.

        L'inventaire des licences des dépendances.

    20. RÈGLES STRICTES DE DÉVELOPPEMENT

    Ces instructions prévalent sur toute tendance à privilégier les démonstrations visuelles au détriment des fonctionnalités réelles.

        Examiner le projet existant avant de le modifier.

        Préserver les fonctionnalités opérationnelles.

        Ne jamais remplacer un module fonctionnel sans raison justifiée.

        Ne jamais créer de fausse lecture multimédia.

        Ne jamais créer de faux périphériques audio ou vidéo.

        Ne jamais coder en dur des listes de périphériques.

        Ne jamais utiliser de durées de médias simulées en production.

        Ne jamais créer de boutons sans action.

        Ne jamais prétendre qu'une fonctionnalité est implémentée si elle n'existe que visuellement.

        Ne jamais supprimer silencieusement des fonctionnalités existantes.

        Maintenir le projet compilable pendant toute la durée du développement.

        Compiler et tester après chaque modification importante.

        Corriger les régressions avant de poursuivre.

        Maintenir la documentation.

        Tenir à jour un état précis de l'implémentation des fonctionnalités.

        Signaler honnêtement les fonctionnalités incomplètes.

        Éviter les dépendances inutiles.

        Éviter la duplication du code.

        Ne pas introduire de complexité architecturale superflue.

        Ne jamais sacrifier la fiabilité de la lecture existante pour ajouter une nouvelle fonctionnalité visuelle.

    Lorsqu'une fonctionnalité ne peut pas être achevée, expliquer pourquoi et identifier ce qui manque à son implémentation.

    Ne pas dissimuler les erreurs.

    Ne pas prétendre que la compatibilité multiplateforme est acquise sans compilations réelles et tests appropriés.
    21. DOCUMENTATION DU PROJET ET SUIVI DU DÉVELOPPEMENT

    Maintenir les documents suivants :

        ARCHITECTURE.md

        ROADMAP.md

        FEATURES.md

        DEPENDENCIES.md

        THIRD_PARTY_LICENSES.md

        BUILD_INSTRUCTIONS.md

        TESTING.md

        CHANGELOG.md

        KNOWN_ISSUES.md

    Après chaque session de développement :

        Consigner ce qui a été implémenté.

        Consigner ce qui a été testé.

        Consigner les résultats des tests.

        Consigner les bugs encore présents.

        Consigner les fonctionnalités incomplètes.

        Identifier la prochaine tâche de développement.

    Maintenir une feuille de route précise et régulièrement mise à jour.

    Ne pas déclarer une fonctionnalité terminée avant qu'elle ait réussi les tests correspondants.
    22. PREMIÈRES ACTIONS À EFFECTUER

    Commencer par examiner l'environnement de développement actuel et le projet existant.

    Ne pas générer immédiatement une grande quantité de code.

    Commencer par :

        Vérifier l'environnement de développement.

        Vérifier les outils de compilation disponibles.

        Évaluer les technologies proposées.

        Confirmer la compatibilité juridique des dépendances retenues.

        Concevoir l'architecture modulaire.

        Définir le modèle des cues.

        Définir le format de projet.

        Définir l'interface du moteur audio.

        Définir l'interface du moteur vidéo.

        Définir l'architecture de gestion des écrans.

        Identifier les risques et les limites techniques.

        Établir la stratégie de test.

    Présenter ensuite un plan technique synthétique.

    Après avoir présenté ce plan, commencer l'implémentation de la phase 1.

    Ne pas s'arrêter à la documentation ou à la planification.

    L'objectif est de construire l'application réelle.
    VISION FINALE DU PRODUIT

    Cueba - Libre doit devenir un système professionnel complet de régie audiovisuelle et de contrôle de spectacle.

    Il doit réunir :

        La souplesse d'organisation et de séquencement des cues de QLab.

        La lecture et le routage audio professionnels.

        La lecture vidéo professionnelle et la multiprojection.

        Un éditeur de timeline visuelle.

        Des groupes de cues puissants.

        Une exploitation intuitive en direct.

        Des sorties de prévisualisation et de diffusion indépendantes.

        Des capacités de répétition.

        Un contrôle externe modulaire.

        Des projets transportables.

        Des dépendances open source légales et documentées.

        Un fonctionnement fiable sous Linux, Windows et macOS.

    L'utilisateur doit pouvoir préparer et exploiter un spectacle complet sans dépendre de plusieurs applications indépendantes.

    L'audio et la vidéo sont d'égale importance. Aucun des deux ne doit être considéré comme une extension facultative de l'autre.

    La fiabilité, l'ergonomie et les fonctionnalités réelles sont prioritaires sur la vitesse de développement et l'apparence visuelle.

    Construire Cueba - Libre comme une application cohérente, évolutive et professionnelle, et non comme un assemblage de fonctionnalités indépendantes.
    EXIGENCES COMPLÉMENTAIRES PRINCIPALES — CUEBA - LIBRE
    Régie avancée, gestion du matériel et contrôle déporté des médias

    Ces exigences constituent des extensions obligatoires au cahier des charges principal de Cueba - Libre.

    Elles doivent être intégrées à l'architecture centrale dès le début.

    Il ne s'agit pas d'ajouts facultatifs ou simplement esthétiques.
    23. GESTION COMPLÈTE DU MATÉRIEL

    Cueba doit fonctionner comme un système centralisé de contrôle du matériel.

    Il doit prendre en charge plusieurs périphériques simultanés et des configurations matérielles indépendantes.

    Implémenter un gestionnaire de matériel dédié.

    Ce gestionnaire doit fournir :

        La détection automatique des périphériques.

        La sélection manuelle des périphériques.

        Le nommage et l'identification des périphériques.

        L'état de connexion des périphériques.

        La détection des déconnexions.

        La reconnexion des périphériques.

        La configuration des périphériques.

        Les paramètres propres à chaque périphérique.

        Les diagnostics matériels.

        L'affectation des périphériques aux cues et aux sorties.

    Ne pas supposer qu'un ordinateur ne possède qu'une seule carte son, une seule interface MIDI ou un seul écran.

    Les configurations matérielles doivent être enregistrées dans le projet lorsque cela est pertinent, en conservant séparément les paramètres propres à chaque machine lorsque cela est nécessaire.
    24. GESTION AVANCÉE DE PLUSIEURS ÉCRANS VIDÉO

    Implémenter un système complet de gestion des sorties multi-écrans.

    Exigences :

        Détecter tous les écrans disponibles.

        Identifier chaque écran.

        Permettre de leur attribuer des noms personnalisés.

        Afficher leur résolution et leur fréquence de rafraîchissement.

        Affecter des surfaces de sortie vidéo aux écrans physiques.

        Prendre en charge plusieurs fenêtres de sortie indépendantes.

        Afficher des contenus différents sur des écrans différents.

        Permettre de dupliquer une même sortie sur plusieurs écrans.

        Prendre en charge des sorties plein écran indépendantes.

        Prendre en charge des cues vidéo indépendantes pour chaque sortie.

        Prendre en charge des transformations propres à chaque sortie.

        Prendre en charge une résolution et une mise à l'échelle propres à chaque sortie.

        Gérer la reconnexion des écrans et la récupération après déconnexion.

    Le système doit être conçu pour des installations professionnelles comportant plusieurs vidéoprojecteurs.

    Fournir un gestionnaire de surfaces vidéo.

    Une surface vidéo doit pouvoir être affectée à une ou plusieurs sorties physiques.

    Fournir un système de mapping configurable.

    Ne pas limiter l'application à un nombre fixe de sorties.
    Projection avancée

    Concevoir un système de projection extensible prenant en charge :

        Plusieurs surfaces de sortie.

        Une mise à l'échelle indépendante.

        Le recadrage.

        La rotation.

        Le positionnement.

        La correction du rapport d'aspect.

        La duplication des sorties.

        De futurs modules de fusion des bords (Edge Blending) et de correction géométrique.

    Le projection mapping et la correction géométrique doivent être des extensions modulaires, et non des prérequis pour la lecture de base.
    25. INTERFACES AUDIO MULTIPLES ET ROUTAGE AUDIO AVANCÉ

    Cueba doit prendre en charge plusieurs interfaces audio simultanément lorsque le système d'exploitation et le backend audio le permettent.

    Prendre en charge :

        Plusieurs interfaces audio USB.

        Les interfaces audio professionnelles multicanales.

        Les cartes son internes.

        Les périphériques audio virtuels.

        Plusieurs sorties physiques.

        Plusieurs périphériques d'entrée lorsque cela est pertinent.

    Implémenter une matrice de routage audio avancée.

    L'opérateur doit pouvoir affecter :

        Des cues individuelles à des périphériques spécifiques.

        Des canaux individuels à des sorties physiques.

        Des sources stéréo ou multicanales à des canaux de sortie configurables.

        Des cues différentes à des interfaces audio différentes.

    Fournir une matrice de routage visuelle.

    Afficher :

        Le périphérique.

        Les canaux de sortie.

        Le nom des canaux lorsqu'il est disponible.

        Les cues affectées.

        La fréquence d'échantillonnage.

        La taille du buffer.

        Les informations de latence.

        L'état de connexion.

    Synchronisation audio

    Différentes interfaces audio peuvent utiliser des horloges matérielles indépendantes.

    Ne pas supposer que plusieurs interfaces séparées resteront automatiquement synchronisées.

    Implémenter une stratégie de synchronisation appropriée.

    Évaluer :

        La prise en charge d'une horloge commune.

        La synchronisation matérielle.

        Les capacités du backend audio.

        Le rééchantillonnage.

        La compensation de dérive.

    Documenter clairement les limitations lorsque les horloges matérielles indépendantes ne peuvent pas être synchronisées avec précision.

    Ne jamais prétendre obtenir une synchronisation à l'échantillon près entre des périphériques indépendants sans l'avoir vérifié.
    26. SYSTÈME COMPLET DE CONTRÔLE DE L'ÉCLAIRAGE

    L'éclairage doit constituer un sous-système de premier plan.

    Implémenter un moteur d'éclairage modulaire.

    Protocoles pris en charge :

        DMX512.

        Art-Net.

        sACN / E1.31.

        Interfaces USB-DMX compatibles lorsque cela est pris en charge.

    Patch d'éclairage

    Fournir :

        Plusieurs univers.

        La gestion des univers.

        La gestion des projecteurs.

        L'adressage des projecteurs.

        L'affectation des canaux.

        Des profils de projecteurs.

        Des profils de projecteurs personnalisés.

        L'importation et l'exportation des profils.

        La configuration des canaux.

        Les modes de couleur RGB, RGBW et autres modes pris en charge.

        Pan et Tilt.

        Dimmer.

        Shutter.

        Gobo.

        Focus.

        Zoom.

        Iris.

        Les autres paramètres propres aux projecteurs.

    Les profils des projecteurs doivent reposer sur des définitions de canaux documentées.

    Ne pas limiter le système à une petite sélection de projecteurs prédéfinis.

    Permettre aux utilisateurs de créer et de modifier leurs propres définitions de projecteurs.
    Espace de travail éclairage

    Fournir :

        Une liste des projecteurs.

        Une vue des univers.

        Une vue des canaux.

        Des faders manuels.

        Un sélecteur de couleurs.

        Un contrôle Pan/Tilt.

        Un contrôle d'intensité.

        Des préréglages.

        Des scènes d'éclairage.

        L'enregistrement de cues.

        La lecture.

        Des temps de fondu.

        Des courbes de fondu.

        Le Blackout.

        Un Grand Master.

    Cues d'éclairage

    L'éclairage doit être directement intégré au moteur global d'exécution des cues.

    Une cue d'éclairage doit pouvoir :

        Définir les paramètres des projecteurs.

        Déclencher une scène d'éclairage.

        Effectuer un fondu vers un nouvel état.

        S'exécuter pendant une durée définie.

        Fonctionner en parallèle de cues audio et vidéo.

        Être déclenchée manuellement ou automatiquement.

        Être arrêtée ou modifiée selon ses règles d'exécution.

    Fournir un contrôle de surveillance des sorties Art-Net et sACN.

    Afficher l'état de transmission des univers et les erreurs.

    Implémenter un comportement de Blackout sécurisé.

    Ne pas envoyer de valeurs DMX incontrôlées après l'arrêt de l'application.
    27. INTÉGRATION COMPLÈTE MIDI ET OSC

    Implémenter MIDI et OSC comme des sous-systèmes indépendants mais intégrés.

    Prendre en charge plusieurs périphériques d'entrée et de sortie MIDI.

    Permettre à différents périphériques d'utiliser des affectations indépendantes.

    Fournir un moniteur MIDI affichant les messages entrants et sortants.

    Permettre à l'opérateur d'associer les messages entrants aux actions suivantes :

        GO.

        STOP.

        Déclenchement de cues.

        Groupes de cues.

        Commandes audio.

        Commandes vidéo.

        Commandes d'éclairage.

        Commandes générales.

    Fournir un retour MIDI bidirectionnel lorsque cela est pris en charge.

    Implémenter MIDI Show Control et MIDI Time Code lorsque cela est techniquement possible.

    Pour OSC, fournir :

        Plusieurs points d'entrée et de sortie.

        Des ports configurables.

        L'affectation des adresses.

        La surveillance des messages.

        La gestion des commandes entrantes.

        Le retour d'état sortant.

        Le déclenchement des cues.

        Le contrôle du transport multimédia.

        Le contrôle audio.

        Le contrôle de l'éclairage.

    Fournir un éditeur centralisé des affectations de commandes externes.

    Les affectations doivent pouvoir être modifiées sans programmation.
    28. PANNEAU PERMANENT DE CONTRÔLE DÉPORTÉ DES MÉDIAS

    Implémenter un panneau de contrôle des médias dédié, intégré à l'interface principale de l'opérateur.

    Il s'agit d'une fonctionnalité obligatoire.

    Le panneau doit contrôler l'instance réelle de lecture du média.

    Il doit rester accessible sur l'écran principal de l'opérateur, même lorsque le média est affiché en plein écran sur un autre moniteur.

    Il doit prendre en charge aussi bien l'audio que la vidéo.
    Commandes de transport

    Implémenter :

        Lecture.

        Pause.

        Reprise.

        Arrêt.

        Redémarrage.

        Position précédente.

        Position suivante.

        Navigation dans le média.

        Jog (défilement précis).

        Shuttle (navigation à vitesse variable).

        Avance image par image pour la vidéo.

        Réglage de la vitesse.

        Contrôle de boucle.

        Point IN.

        Point OUT.

        Contrôle du fondu.

        Contrôle du volume.

        Saisie précise d'un temps.

    Affichage de la position

    Afficher :

        Le temps actuel.

        La durée totale.

        Le temps restant.

        Le timecode lorsqu'il est disponible.

        Le pourcentage de lecture.

        L'état de lecture.

    Fournir une barre de navigation déplaçable.

    Permettre la saisie directe d'un timecode afin d'accéder à une position exacte.
    Commandes spécifiques à la vidéo

    Fournir :

        Une prévisualisation vidéo.

        Des vignettes d'images.

        L'avance et le recul image par image.

        Un positionnement précis à l'image près lorsque le codec et le décodeur le permettent.

        Le réglage de la vitesse de lecture.

        Les informations de rapport d'aspect.

        Les informations de résolution.

        La forme d'onde audio lorsque du son est présent.

        L'identification de la sortie vidéo.

    Commandes spécifiques à l'audio

    Fournir :

        Une forme d'onde audio.

        Une tête de lecture.

        La navigation dans le son.

        Des marqueurs de boucle.

        Des marqueurs IN et OUT.

        Le volume.

        Les commandes de fondu.

        L'identification de la sortie.

        Le contrôle des canaux.

    Architecture du transport

    Le panneau de transport doit communiquer directement avec le moteur multimédia au moyen d'une interface de contrôle stable.

    Il ne doit jamais créer une instance de lecture indépendante uniquement pour afficher une prévisualisation.

    L'opérateur doit pouvoir contrôler une cue en cours de lecture sans interrompre la sortie à laquelle elle est affectée.

    Lors d'une navigation dans le média ou d'un changement de vitesse, préserver l'affectation de la sortie sélectionnée.

    Lorsque plusieurs cues sont en lecture simultanément, permettre à l'opérateur de sélectionner l'instance qu'il souhaite contrôler.

    Identifier clairement la cible active du panneau de transport.

    Le panneau ne doit jamais contrôler accidentellement la mauvaise cue.
    29. DEUX MODES DE FONCTIONNEMENT STRICTEMENT DISTINCTS

    Implémenter deux modes distincts dans l'application.
    MODE ÉDITION

    Toutes les modifications structurelles et de configuration sont autorisées.

    Prendre en charge :

        L'importation de médias par glisser-déposer.

        La création de cues par glisser-déposer.

        La réorganisation des cues par glisser-déposer.

        Le regroupement par glisser-déposer.

        La modification de la timeline par glisser-déposer.

        La modification des cues.

        La modification des groupes.

        La configuration du routage.

        La configuration du matériel.

        La configuration du projet.

        La préparation des séquences.

    MODE SPECTACLE

    Le Mode Spectacle doit protéger le projet contre les modifications accidentelles.

    Verrouiller :

        La création et la suppression de cues.

        La réorganisation des cues.

        La renumérotation des cues.

        La modification des groupes.

        La modification de la timeline.

        La modification des propriétés des cues.

        La structure du projet.

        La configuration du matériel.

        La configuration du routage des sorties.

    Conserver les commandes opérationnelles accessibles :

        GO.

        STOP.

        PAUSE.

        RESUME.

        PANIC.

        Transport des médias.

        Navigation dans les médias.

        Contrôle des niveaux audio.

        Lecture de l'éclairage.

        Contrôle manuel de l'éclairage lorsque cela est autorisé.

        Déclencheurs MIDI et OSC.

        Contrôle des sorties vidéo.

        Cue Cart.

    Le verrouillage doit être appliqué dans la logique interne de l'application, et pas uniquement en masquant les commandes de l'interface.

    Empêcher les modifications au moyen des raccourcis clavier, des menus contextuels et des autres interfaces d'édition.

    Permettre à l'opérateur de revenir en Mode Édition au moyen d'une action explicite.

    Ne jamais arrêter automatiquement les médias en cours de lecture lors d'un changement de mode sans confirmation.

    Permettre de configurer un mot de passe facultatif pour quitter le Mode Spectacle.

    Le Mode Spectacle doit être visuellement impossible à confondre avec le Mode Édition.
    30. FLUX DE TRAVAIL UNIVERSEL PAR GLISSER-DÉPOSER

    Le glisser-déposer doit constituer un mode d'interaction central.

    Prendre en charge :

        Le dépôt de médias dans la liste des cues.

        Le dépôt de plusieurs fichiers multimédias dans la liste des cues.

        Le dépôt de médias dans un groupe existant.

        Le déplacement de cues dans des groupes.

        Le déplacement de cues hors des groupes.

        La réorganisation des cues.

        La duplication des cues.

        Le dépôt de cues sur les pistes de la timeline.

        Le dépôt de médias sur les pistes de la timeline.

        L'affectation de cues aux boutons du Cue Cart.

    Lorsqu'un fichier multimédia est déposé, identifier automatiquement son type et créer la cue appropriée.

    Lors du dépôt de plusieurs fichiers, permettre à l'opérateur de choisir entre :

        Créer des cues indépendantes.

        Créer un groupe séquentiel.

        Créer un groupe parallèle.

        Ajouter les fichiers à un groupe existant.

    Fournir un retour visuel clair pendant les opérations de glisser-déposer.

    Éviter les modifications accidentelles.

    Toutes les opérations d'édition par glisser-déposer doivent pouvoir être annulées et rétablies.

    Le glisser-déposer destiné à l'édition doit être désactivé en Mode Spectacle.
    31. RÉGIE INTÉGRÉE DU SPECTACLE

    Tous les sous-systèmes doivent être contrôlés par le même moteur central d'exécution des cues.

    Une seule séquence de cues doit pouvoir coordonner :

        L'audio.

        La vidéo.

        Les images.

        L'éclairage.

        Le MIDI.

        L'OSC.

        Le Timecode.

        L'automatisation.

    Exemple :

    Une seule commande GO peut :

        Démarrer une piste audio.

        Démarrer une vidéo sur l'écran 2.

        Démarrer une autre vidéo sur l'écran 3.

        Déclencher une scène d'éclairage.

        Envoyer un message OSC.

        Envoyer une commande MIDI.

    Ces opérations doivent être coordonnées au moyen d'un système unifié de planification et de synchronisation.

    Prendre en charge l'exécution parallèle, le séquencement, les attentes et les fondus.

    Fournir un état d'exécution clair pour chaque sous-système.
    32. TESTS D'ACCEPTATION COMPLÉMENTAIRES

    Les tests suivants sont obligatoires.

    Tests multi-écrans

        Détecter trois écrans ou davantage lorsque le matériel le permet.

        Affecter des vidéos indépendantes à différents écrans.

        Dupliquer une sortie.

        Déconnecter puis reconnecter un écran.

        Préserver les autres sorties actives.

    Tests multi-audio

        Détecter plusieurs interfaces.

        Router des cues indépendantes vers différentes interfaces.

        Router des canaux individuels.

        Détecter la perte d'un périphérique.

        Récupérer le fonctionnement après reconnexion.

        Vérifier les limites de synchronisation.

    Tests d'éclairage

        Configurer plusieurs univers DMX.

        Affecter des projecteurs.

        Déclencher des scènes d'éclairage.

        Exécuter des fondus.

        Déclencher simultanément l'éclairage et la vidéo.

        Exécuter un Blackout.

    Tests MIDI et OSC

        Détecter plusieurs périphériques.

        Recevoir des messages.

        Déclencher des cues.

        Envoyer des messages.

        Vérifier les affectations.

        Vérifier les retours d'information externes.

    Tests du transport déporté

        Contrôler une vidéo affichée sur un autre écran.

        Naviguer dans une vidéo pendant sa lecture.

        Mettre en pause et reprendre.

        Avancer image par image.

        Contrôler la lecture audio.

        Régler le volume.

        Contrôler la bonne instance lorsque plusieurs cues sont en lecture.

    Tests des modes de fonctionnement

        Vérifier toutes les opérations d'édition en Mode Édition.

        Vérifier le verrouillage structurel en Mode Spectacle.

        Vérifier que GO et le transport des médias restent accessibles.

        Vérifier que les raccourcis clavier ne permettent pas de contourner le verrouillage.

        Vérifier que le changement de mode n'interrompt pas la lecture de manière inattendue.

    Tests du glisser-déposer

        Importer un fichier multimédia.

        Importer plusieurs fichiers multimédias.

        Créer un groupe en déposant des fichiers.

        Déplacer des cues dans des groupes existants.

        Réorganiser des cues.

        Modifier les positions sur la timeline.

        Vérifier l'annulation et le rétablissement.

        Vérifier que l'édition est bloquée en Mode Spectacle.

    Tous les tests doivent utiliser des implémentations réelles ou des dispositifs matériels de test clairement identifiés.
    33. PRIORITÉS DE DÉVELOPPEMENT ACTUALISÉES

    L'application complète doit être conçue dès le départ autour de l'ensemble de ces exigences.

    Ne pas traiter l'éclairage, le MIDI, l'audio multicarte ou la gestion multi-écrans comme des fonctionnalités indépendantes à ajouter à une application déjà terminée.

    Mettre à jour les phases de développement initiales :

    Phase 1 : Architecture centrale, gestion des projets et moteur de cues.

    Phase 2 : Mode Édition, Mode Spectacle, liste des cues et glisser-déposer.

    Phase 3 : Moteur audio et routage multi-périphériques.

    Phase 4 : Moteur vidéo, sorties multiples et transport déporté.

    Phase 5 : Moteur d'éclairage, DMX, Art-Net et sACN.

    Phase 6 : MIDI, OSC et Timecode.

    Phase 7 : Éditeur de timeline, Cue Cart et automatisation avancée.

    Phase 8 : Mode Répétition et régie intégrée du spectacle.

    Phase 9 : Performances, récupération, tests et création des versions multiplateformes.

    Toutes les phases doivent rester compilables et testables.

    Ne pas sacrifier la cohérence architecturale pour obtenir une démonstration superficielle de l'avancement.

    EXIGENCE FINALE : Cueba - Libre doit fonctionner comme une véritable console professionnelle de régie de spectacle unifiée, capable de coordonner tous les sous-systèmes audiovisuels et d'éclairage depuis une seule application intuitive.


