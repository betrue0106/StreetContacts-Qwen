# Changelog

## 5.4.1 — 2026-12-15

- Fiche du contact : seulement la date et l'heure de la rencontre. Le lieu et les coordonnées ne sont plus affichés ni enregistrés (ceux des anciens contacts restent dans `contacts.json`, sans être affichés).

## 5.4.0 — 2026-12-15

- Langues : interface traduite (français intégré, anglais, espagnol dans `lang\`), langue de Windows par défaut ou réglée dans `settings.ini` ; une traduction mal formée est ignorée (repli sur le français).
- Réglages `settings.ini` (langue, volume 0-100, muet), créé au premier lancement.
- Fiche : ← → (ou croix gauche/droite) pour passer au contact précédent/suivant.
- « Confirmer la suppression » expire après 3 s, avec compte à rebours.
- Sons : vérifiés au démarrage (son de remplacement si un fichier manque ou est abîmé), joués par ordre d'importance, volume et muet.
- Sécurité : identifiants de contact contrôlés (`contacts.json` modifié à la main ne peut plus viser un autre fichier), photo du jeu lue sans charger tout le fichier.
- Fiabilité : reconnexion au pont d'interface, nouvel essai d'envoi de l'image, cache des portraits sans verrouiller les fichiers.
- Dépôt : tests CMake/ctest, intégration continue GitHub, mise en forme clang-format, version unique dans `src/Version.hpp`.

## 5.3.0 — 2026-12-14

- Manette Xbox : XInput (sinon actions du jeu), commandes du jeu coupées tant que l'application est ouverte.
- Portraits : copie de la photo prise en jeu dans `photos\<id>.jpg`.
- Application « Glass » affichée à droite de l'écran, rendu procédural GDI+.
