# StreetContacts

Plugin **VISE** (Windows x64) pour GTA VI lancé avec **VODKA**. Il ajoute l'application **StreetContacts** dans le téléphone du jeu.

- Ouvre la tuile StreetContacts dans le téléphone : l'application s'affiche à droite de l'écran.
- Prends en photo une passante en portrait proche (2,5 m maximum, cadrée au moins 1 s), puis appuie sur **F2** pour l'ajouter à tes contacts (12 au maximum).
- Fiche du contact : portrait, date et heure de la rencontre, messages, suppression.
- Les contacts sont enregistrés dans `plugins\StreetContacts\contacts.json`, jamais dans les sauvegardes du jeu. Le plugin ne fait que **lire** le jeu : il n'y écrit jamais.

### Commandes

| Action | Clavier | Manette Xbox |
|---|---|---|
| Parcourir | ↑ ↓ | Croix ↑ ↓ |
| Contact précédent / suivant (fiche) | ← → | Croix ← → |
| Valider | Entrée | A |
| Retour / fermer | Retour arrière | B |
| Ajouter la passante photographiée | F2 | — |

Tant que l'application est ouverte, les commandes du jeu sont coupées. « Supprimer le contact » demande une confirmation, qui expire après 3 s.

### Réglages et langues

Au premier lancement, le plugin crée `plugins\StreetContacts\settings.ini` :

```ini
langue = auto   ; auto (langue de Windows), fr, en, es...
volume = 100   ; 0 à 100
muet = 0       ; 1 = aucun son
```

Le français est intégré au plugin. Les autres langues sont dans `lang\<code>.lang` : pour en ajouter une, copie `fr.lang` et traduis après le `=`. Garde les mêmes `%s`, `%u` et `%.0f` : sinon la ligne est ignorée et le français est utilisé, ce qui est noté dans le journal de VODKA. Seule l'interface est traduite : les noms et les messages déjà envoyés restent tels quels.

### Sons

Les sons sont `glass\open.wav`, `reply.wav`, `select.wav` et `tick.wav` : WAV PCM 8 ou 16 bits, mono ou stéréo, 10 s maximum. Pour en changer, remplace le fichier en gardant son nom. S'il manque, est abîmé ou est muet, un bip de remplacement est joué et la raison est notée dans le journal.

## Installation

Tout se trouve dans le dossier de VODKA, `%LOCALAPPDATA%\VODKA` :

```
VODKA\
  plugins\
    StreetContacts.asi                 le plugin compilé (build\StreetContacts.asi)
    StreetContacts\
      glass\open.wav, reply.wav, select.wav, tick.wav
      lang\fr.lang, en.lang, es.lang
      settings.ini                     créé au premier lancement (tes réglages)
      contacts.json, photos\           créés par le plugin (tes données : ne pas supprimer)
  scripts\
    streetcontacts\icon.png            icône de la tuile
```

Le dossier `data\` du dépôt a exactement cette forme : copie `data\plugins` et `data\scripts` dans `%LOCALAPPDATA%\VODKA\`, puis `build\StreetContacts.asi` dans `plugins\`.

Les fichiers compilés (`.asi`, `.exe`…) ne sont pas dans le dépôt. Pour partager une version prête à installer, utilise les **Releases** de GitHub.

## Organisation du dépôt

```
src/                    code du plugin (plugin.cpp + en-têtes)
  probe/                lecture de la cible visée par la caméra
tests/                  tests hors jeu
data/                   fichiers à installer (même forme que le dossier VODKA)
scripts/build.bat       compile le plugin et lance tous les tests (sans CMake)
scripts/cmake-tests.bat la même chose avec CMake + ctest
scripts/format.bat      met le code en forme (.clang-format)
sdk/                    SDK VISE local (non publié)
CHANGELOG.md            historique des versions
```

La version du mod est écrite à un seul endroit : `src/Version.hpp`.

## Compiler et tester

Il faut **Visual Studio Build Tools** (C++ x64) et le **SDK VISE** (le dossier `include` qui contient `vise.h`), rangé par défaut dans `sdk\VISE-Offline-Luau-0.1.0-windows-x64\include`. Sinon, indique son chemin avec `set VISE_SDK=C:\chemin\vers\include`.

```bat
scripts\build.bat          :: plugin + tests
scripts\cmake-tests.bat    :: plugin + tests avec CMake/ctest
```

Ou à la main :

```bat
cmake -S . -B build\cmake -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build\cmake
ctest --test-dir build\cmake --output-on-failure
```

Les tests (`tests\`) tournent hors du jeu :

| Test | Contrôle |
|---|---|
| `app` | navigation (dont ← →), ajout, suppression et expiration de la confirmation, liste pleine, lecture seule, identifiants invalides |
| `store` | `contacts.json` : écriture atomique, `.bak`, `.corrupt`, lecture seule, version plus récente |
| `render` | rendu des écrans, lecture des photos du jeu, cache des portraits |
| `watch` | détection photo, cadrage, confirmation F2, nouveaux essais |
| `pad` | manette (fronts montants), lecture partagée de la galerie (nécessite le SDK) |
| `version` | cohérence de la version (Version.hpp, CHANGELOG, code) |
| `loc` | traductions : repli, paramètres protégés, fichiers `.lang` livrés, langue, `settings.ini`, accents/emoji/japonais |
| `sound` | sons : fichiers livrés, vérification des WAV, volume, muet, priorités |

Sur GitHub, l'action **tests** compile et lance tous les tests qui n'ont pas besoin du SDK VISE (`-DSC_TESTS_ONLY=ON`) à chaque envoi.
