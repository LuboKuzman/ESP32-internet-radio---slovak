# Knižnice pre ESP32 internetové rádio

Tento priečinok knižnice **neobsahuje**. Knižnice sa inštalujú do Arduino IDE; do repozitára ich nekopírujte.

## Overené verzie (doska bez PSRAM)

Na **DOIT ESP32 DEVKIT V1 bez PSRAM** je overená táto kombinácia:

| Čo | Verzia | Poznámka |
| --- | --- | --- |
| Arduino-ESP32 core | **2.0.17** | Core **3.x nepoužívajte**. |
| [ESP32-audioI2S](https://github.com/schreibfaul1/ESP32-audioI2S) | **2.0.0** (2022) | V Library Manager ako `ESP32-audioI2S-master` **2.0.0**. Novšie rady **4.x** vyžadujú PSRAM a na tejto doske končia chybou OOM. |
| Adafruit SSD1306 | aktuálna z Library Manager | OLED 128×64 |
| Adafruit GFX Library | aktuálna z Library Manager | závislosť SSD1306 |
| Adafruit BusIO | aktuálna z Library Manager | závislosť SSD1306 |

WebServer a DNSServer sú súčasťou core 2.0.17. Generátor QR kódu je vložený priamo v `radio_oled/` (`qrcode.c`, `qrcode.h`, licencia MIT v `QRCode_LICENSE.txt`).

## Inštalácia ESP32-audioI2S 2.0.0

1. V Arduino IDE otvorte **Tools → Manage Libraries…**.
2. Vyhľadajte **ESP32-audioI2S-master** a nainštalujte verziu **2.0.0** (nie 3.x ani 4.x).
3. Nainštalujte **Adafruit SSD1306**; GFX a BusIO sa doplnia ako závislosti.

Na GitHube autor v roku 2022 nevydal tag s názvom `2.0.0`. Tagy `2.0.3` až `2.0.6` majú v `library.properties` stále verziu `2.0.0`. Pre túto dosku použite práve knižnicu **2.0.0**.

## Nastavenie dosky

- Board: **ESP32 Dev Module**
- PSRAM: **Disabled**
- Partition Scheme: **Huge APP (3MB No OTA/1MB SPIFFS)**
- Core: **esp32 by Espressif Systems 2.0.17**
