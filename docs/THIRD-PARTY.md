# Composants tiers

Le firmware BeMeshLink embarque les composants ci-dessous, chacun sous sa propre licence. Les versions
exactes sont celles de `platformio.ini`. Ce fichier ne concerne pas le code propre à BeMeshLink.

## Code

| Composant | Version | Licence | Droits d'auteur |
|---|---|---|---|
| [MeshCore](https://github.com/meshcore-dev/MeshCore) (bibliothèque, et code repris dans `src/mesh`, `src/board`) | companion-v1.19.0 | MIT ([texte](MESHCORE-LICENSE.txt)) | © 2025 Scott Powell / rippleradios.com |
| [LVGL](https://github.com/lvgl/lvgl) | 9.2.2 | MIT | © 2021 LVGL Kft |
| qrcodegen (inclus dans LVGL) | | MIT | © Project Nayuki |
| [RadioLib](https://github.com/jgromes/RadioLib) | 7.8.1 | MIT | © 2018 Jan Gromeš |
| [Crypto](https://github.com/rweather/arduinolibs) | 0.4.0 | MIT | © Southern Storm Software, Pty Ltd |
| [RTClib](https://github.com/adafruit/RTClib) | 2.1.4 | MIT | © 2019 Adafruit Industries |
| [Adafruit BusIO](https://github.com/adafruit/Adafruit_BusIO) | 1.17.4 | MIT | © 2017 Adafruit Industries |
| [Melopero RV3028](https://github.com/melopero/Melopero_RV-3028_Arduino_Library) | 1.2.0 | MIT | © 2020 Melopero |
| [CayenneLPP](https://github.com/ElectronicCats/CayenneLPP) | 1.6.1 | MIT | © Electronic Cats |
| [ArduinoJson](https://arduinojson.org) | 7.4.3 | MIT | © 2014-2026 Benoît Blanchon |
| [base64](https://github.com/Densaugeo/base64_arduino) | 1.4.0 | MIT | © 2016 Densaugeo |
| [MicroNMEA](https://github.com/stevemarple/MicroNMEA) | 2.0.6 | **LGPL 2.1** | © Steve Marple |
| [ed25519](../lib/ed25519/license.txt) (`lib/ed25519`) | | zlib | © 2015 Orson Peters |
| [Arduino core for ESP32](https://github.com/espressif/arduino-esp32) | 2.0.17 (espressif32 6.11.0) | **LGPL 2.1** | Espressif Systems et contributeurs |
| [ESP-IDF](https://github.com/espressif/esp-idf) (inclus dans le core) | 4.4 | Apache 2.0 | Espressif Systems |

Les composants LGPL sont liés statiquement : quiconque reçoit un binaire doit pouvoir le relier avec sa
propre version de ces bibliothèques, ce que permettent les sources publiques et `pio run`.

## Polices (`src/ui/fonts`, générées par `tools/fonts/build.sh`)

| Police | Licence | Droits d'auteur |
|---|---|---|
| Archivo | SIL OFL 1.1 | Copyright 2020 The Archivo Project Authors (https://github.com/Omnibus-Type/Archivo) |
| B612 Mono | SIL OFL 1.1 | Copyright 2012 The B612 Project Authors (https://github.com/polarsys/b612) |
| Noto Color Emoji | SIL OFL 1.1 | Copyright 2022 Google Inc. |
| Font Awesome 5 Free (sous-ensemble livré avec LVGL) | police SIL OFL 1.1, icônes CC BY 4.0 | Fonticons, Inc. |

Texte de la SIL Open Font License : <https://openfontlicense.org>.

## Données

Les cartes affichées et téléchargées par l'appareil viennent des données © les contributeurs
[OpenStreetMap](https://www.openstreetmap.org/copyright) (ODbL), rendues avec
[Protomaps](https://protomaps.com) et préparées par bemeshlink.app.
