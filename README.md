# BeMeshLink pour le LilyGo T-Deck Plus

Un firmware [MeshCore](https://github.com/meshcore-dev/MeshCore) en français, pensé pour le réseau
maillé belge et relié à [bemeshlink.app](https://bemeshlink.app). Le T-Deck devient un nœud autonome :
on écrit, on lit la carte et on mesure la couverture directement sur l'appareil, sans téléphone.

![Accueil](assets/design/v0.6/home.png) ![Accueil, thème clair](assets/design/v0.6/home-light.png)
![Messages](assets/design/v0.6/messages.png) ![Carte en direct](assets/design/v0.6/map.png)
![Wardrive](assets/design/v0.6/wardrive.png) ![Santé du réseau](assets/design/v0.6/network.png)

Captures du simulateur ; les autres écrans sont dans [assets/design/v0.6](assets/design/v0.6).

- **Messages** : canaux et messages privés, réponses, réactions, recherche, relais qui vous ont répété.
- **Nœuds** : contacts, répéteurs et salons entendus, statut, traçage de route, partage par QR code.
- **Wardrive** : qui vous entend pendant que vous roulez, envoyé à la carte de couverture.
- **Carte** : hors ligne depuis la carte SD, avec les répéteurs du réseau.
- **Réseau** et **Radio** : santé du réseau belge, « Suis-je entendu ? », paquets en direct, test de lien.
- **Merle** : l'assistant de bemeshlink.app, pour poser une question sur le réseau.
- **Mise à jour** par Wi-Fi, signée, avec retour automatique à la version précédente en cas d'échec.
- L'application MeshCore du téléphone continue de fonctionner en Bluetooth.

Le mode d'emploi est dans le [guide de l'utilisateur](docs/GUIDE.md), les nouveautés dans le
[journal des versions](CHANGELOG.md).

## Installer

Ouvrez **<https://bemeshlink.app/flash.html>** dans Chrome, Edge ou Opera sur un ordinateur, branchez le
T-Deck avec un câble USB-C de données, puis cliquez sur *Install*. Cochez *Erase everything first* si
l'appareil vient d'un autre firmware (Meshtastic, MeshCore). Les versions suivantes arrivent par Wi-Fi,
depuis l'application **Mise à jour**.

Si le T-Deck n'est pas détecté : éteignez-le, maintenez la boule enfoncée, rallumez, relâchez, puis
réessayez. Sous Linux, votre compte doit avoir accès au port série (groupe `dialout` ou `uucp`).

## Compiler

Il faut Python 3 et PlatformIO ; toutes les bibliothèques sont fixées à une version exacte dans
`platformio.ini`.

```sh
pip install platformio==6.2.0
pio run                      # compile
pio run -t upload            # flashe par USB
```

## Simulateur

Les écrans se construisent aussi sur ordinateur (g++ et ImageMagick), sans T-Deck :

```sh
pio pkg install              # une fois, pour LVGL
sim/build.sh
sim/build/bml-sim "open:messages;key:next;shot:msgs"   # capture dans sim/out/
```

Voir [sim/README.md](sim/README.md).

## Tester

```sh
pio pkg install                                   # une fois
tests/run.sh                                      # tests sur l'ordinateur (g++, ASan/UBSan)
python3 -m unittest discover -s tools/release     # outil de publication (openssl)
```

La CI (`.github/workflows/ci.yml`) rejoue ces tests, compile le firmware, vérifie sa taille et produit
les captures du simulateur.

## Contribuer

1. Lisez [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) et [docs/DESIGN.md](docs/DESIGN.md).
2. Une application n'inclut que `lvgl.h`, `ui/ui.h` et `core/*.h` ; chaque `*_device.cpp` a son double
   `*_sim.cpp`.
3. Textes d'interface en français naturel ; code, commentaires et commits en anglais.
4. Toute logique pure (analyse, décision) a son test dans `tests/`.
5. Avant une *pull request* : `tests/run.sh`, `pio run`, `sim/build.sh`, et des captures des écrans modifiés.

La publication d'une version est décrite dans [docs/RELEASES.md](docs/RELEASES.md) (en anglais).

## Licences

Aucune licence n'a encore été choisie pour le code propre à BeMeshLink. Les composants tiers (MeshCore,
LVGL, polices…) gardent la leur : voir [docs/THIRD-PARTY.md](docs/THIRD-PARTY.md).
