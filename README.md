# ESP32 internetové rádio (slovenské stanice)

Jednoduché internetové rádio na ESP32 s **I²S DAC (PCM5102A / UDA1334A)** a zosilňovačom. Ovláda sa jedným tlačidlom, bez displeja. Krátke stlačenie prepne na ďalšiu stanicu, dlhé stlačenie (aspoň 1 s) na predchádzajúcu. Posledná stanica sa uloží do NVS a po štarte sa obnoví. Pri výpadku sa Wi-Fi aj stream automaticky znova pripoja.

Schéma zapojenia je v `schema_PCM5102A.png` a `esp32-radio-schema.pdf`. Algoritmus je v `esp32-radio-algoritmus.pdf`.

## Hardvér

Piny ostávajú rovnaké ako v pôvodnej, roky funkčnej verzii:

| Signál | ESP32 |
| --- | --- |
| I²S DOUT (DIN DAC) | GPIO25 |
| I²S BCLK | GPIO27 |
| I²S LRC / WS | GPIO26 |
| Tlačidlo zmeny stanice | GPIO33 → GND (interný pull-up) |

## Wi-Fi údaje

Prihlasovacie údaje do Wi-Fi nie sú v skici. Pred nahratím:

1. Skopírujte `secrets.example.h` na `secrets.h`.
2. V `secrets.h` nahraďte zástupné hodnoty `VASE_WIFI_SSID` a `VASE_WIFI_HESLO` názvom a heslom vašej siete.
3. Súbor `secrets.h` necommitujte – je v `.gitignore`.

Skica načítava údaje cez `#include "secrets.h"` a makrá `WIFI_SSID` / `WIFI_PASSWORD`.

## Knižnica ESP32-audioI2S

1. Otvorte [https://github.com/schreibfaul1/ESP32-audioI2S](https://github.com/schreibfaul1/ESP32-audioI2S).
2. **Code → Download ZIP**.
3. V Arduino IDE: **Sketch → Include Library → Add .ZIP Library…** a vyberte stiahnutý ZIP.

Na doskách bez PSRAM je overená knižnica **ESP32-audioI2S 3.2.1** (posledná verzia, ktorá na takom hardvéri spoľahlivo funguje).

ZIP knižnice do tohto repozitára nepatrí.

## Arduino IDE

- Doska: **ESP32 Dev Module**
- Partition Scheme: **Huge APP (3MB No OTA/1MB SPIFFS)**

Otvorte `esp32_radio_LK.ino`, skontrolujte `secrets.h` a nahrajte skicu.

### Riešenie problému s knižnicou v4.0.1

Ak kompilácia zlyhá na chybe, že `millis` nie je deklarované, otvorte v nainštalovanej knižnici súbor `src/common/tcp_client.cpp` a na začiatok doplňte:

```cpp
#include <Arduino.h>
```

## Stanice

| # | Stanica | Stream | Bitrate |
| --- | --- | --- | --- |
| 0 | Rádio Slovensko (STVR) | `http://live.slovakradio.sk:8000/Slovensko_128.mp3` | MP3 128 kbps |
| 1 | Rádio FM (STVR) | `http://live.slovakradio.sk:8000/FM_128.mp3` | MP3 128 kbps |
| 2 | Rádio Devín (STVR) | `http://live.slovakradio.sk:8000/Devin_128.mp3` | MP3 128 kbps |
| 3 | Fun Rádio | `http://stream.funradio.sk:8000/fun128.mp3` | MP3 128 kbps |
| 4 | Rádio Klasika (STVR) | `http://live.slovakradio.sk:8000/Klasika_128.mp3` | MP3 128 kbps |
| 5 | Rádio Vlna | `http://stream.radiovlna.sk:8000/vlna-hi.mp3` | MP3 128 kbps |
| 6 | Best FM | `http://stream.bestfm.sk:80/128.mp3` | MP3 128 kbps |
| 7 | Fun Rádio CS | `http://stream.funradio.sk:8000/cs128.mp3` | MP3 128 kbps |
