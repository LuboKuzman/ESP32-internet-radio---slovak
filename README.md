# ESP32 internetové rádio (slovenské stanice)

Internetové rádio na ESP32 s OLED displejom, šiestimi tlačidlami a I²S DAC. Firmware **v2.3.4** prehráva slovenské (a dve české) stanice, ukazuje názov stanice a skladby, umožňuje hlasitosť, stlmenie, zastavenie streamu a časovač vypnutia. Wi-Fi sa nastavuje z displeja: zoznam sietí na OLED, heslo cez telefón (captive portál **Radio-Setup** s QR kódom na `192.168.4.1`) alebo tlačidlami. Až 3 siete ostávajú v NVS, stanice sa dajú upraviť cez webovú stránku rádia.

Hotové rádio je vstavané do boomboxu **Smarton SM 21**:

![Rádio v Smarton SM 21](docs/img/radio_smarton.jpg)

Predchádzajúca verzia (jedno tlačidlo, bez displeja) ostáva v histórii gitu.

Schéma zapojenia: [docs/schema_zapojenia.pdf](docs/schema_zapojenia.pdf), [docs/schema_zapojenia.png](docs/schema_zapojenia.png).  
Algoritmus: [docs/popis_algoritmu.pdf](docs/popis_algoritmu.pdf).

## Hardvér

Doska: **DOIT ESP32 DEVKIT V1 bez PSRAM**.

| Signál | ESP32 |
| --- | --- |
| I²S DOUT (DIN DAC) | GPIO25 |
| I²S BCLK | GPIO27 |
| I²S LRC / WS | GPIO26 |
| OLED SSD1306 128×64, I2C 0x3C, SDA | GPIO21 |
| OLED SCL | GPIO22 |
| NEXT (zmena stanice; držanie pri zapnutí = nastavenie Wi-Fi) | GPIO33 → GND |
| BACK | GPIO32 → GND |
| PLAY/PAUSE (krátko stlmiť, dlho zastaviť stream) | GPIO13 → GND |
| VOL+ | GPIO14 → GND |
| VOL− | GPIO4 → GND |
| PROGRAM (časovač vypnutia 15/30/60 min) | GPIO18 → GND |

Tlačidlá spínajú proti GND, používajú interný pull-up. Ak OLED chýba alebo zlyhá, rádio hrá ďalej bez displeja.

![Bežná obrazovka OLED](docs/img/oled_obrazovka.png)

Posúvanie dlhého názvu skladby: [docs/img/oled_posuv.gif](docs/img/oled_posuv.gif).  
Hlasitosť a časovač: [docs/img/oled_hlasitost_casovac.png](docs/img/oled_hlasitost_casovac.png).

## Stanice

Predvolený zoznam (dá sa zmeniť cez webový portál; pôvodný zoznam sa obnoví tlačidlom na webe):

| # | Stanica | Stream |
| --- | --- | --- |
| 1 | Slovak Radio | `http://live.slovakradio.sk:8000/Slovensko_128.mp3` |
| 2 | Radio BEAT | `http://icecast2.play.cz/beat128aac` |
| 3 | Radio FM | `http://live.slovakradio.sk:8000/FM_128.mp3` |
| 4 | Radio Devin | `http://live.slovakradio.sk:8000/Devin_128.mp3` |
| 5 | FunRadio | `http://stream.funradio.sk:8000/fun128.mp3` |
| 6 | Classic Praha | `http://icecast8.play.cz/classic128.mp3` |
| 7 | Radio Vlna | `http://stream.radiovlna.sk:8000/vlna-hi.mp3` |
| 8 | Best FM | `http://stream3.bestfm.sk:8000/160.aac` |
| 9 | FunRadio CS | `http://stream.funradio.sk:8000/cs128.mp3` |

## Wi-Fi

V skici sú len zástupné hodnoty:

```cpp
const char *ssid = "SSID";
const char *password = "PASSWORD";
```

Kým ostane `SSID` (alebo prázdny názov), rádio túto sieť neskúša a nepočíta ju medzi známe siete. Pri prvom zapnutí bez uložených sietí preto ide hneď do nastavenia Wi-Fi, bez čakania 20 s.

Nastavenie spustíte aj držaním **NEXT (GPIO33)** pri zapnutí (asi 1 s).

1. OLED ukáže zoznam nájdených sietí. NEXT/BACK listujú, PLAY vyberie.
2. Pri zabezpečenej sieti: **PLAY** = heslo mobilom, **PROGRAM** = heslo tlačidlami, **BACK** = späť.
3. Mobilom: naskenujte QR kód (alebo sa pripojte k otvorenej sieti `Radio-Setup`) a otvorte `http://192.168.4.1`. Portál uloží sieť a umožní upraviť stanice.
4. Rádio si pamätá najviac **3 siete** v NVS. Pri štarte sa pripojí k najsilnejšej známej.

Ak doplníte skutočný názov a heslo priamo do `ssid` / `password`, táto sieť sa použije ako predvolená z kódu. Do verejného repozitára skutočné údaje nedávajte.

![Zoznam sietí](docs/img/oled_wifi_zoznam.png)

![Voľba zadania hesla](docs/img/oled_heslo_volba.png)

![QR kód pre Radio-Setup](docs/img/oled_qr.png)

![Zadanie hesla tlačidlami](docs/img/oled_heslo_tlacidla.png)

![Pripájanie](docs/img/oled_pripajanie.png)

## Zostavenie

Potrebujete **Arduino IDE** a tieto verzie (podrobnosti v [lib/README.md](lib/README.md)):

- jadro **esp32 2.0.17** (nie 3.x)
- knižnica **ESP32-audioI2S v2.0.0** (2022); novšia rada 4.x potrebuje PSRAM a na tejto doske skončí chybou OOM
- **Adafruit SSD1306**, **Adafruit GFX Library**, **Adafruit BusIO**
- doska **ESP32 Dev Module**, **PSRAM Disabled**, **Partition Scheme: Huge APP (3MB No OTA/1MB SPIFFS)**

Otvorte priečinok `radio_oled/` (názov priečinka musí ostať zhodný so súborom `radio_oled.ino`). Súbory `qrcode.c`, `qrcode.h` a `QRCode_LICENSE.txt` musia ostať v tom istom priečinku.

Knižnicu ESP32-audioI2S do tohto repozitára nekopírujte.

## Dokumentácia

- [Schéma zapojenia (PDF)](docs/schema_zapojenia.pdf)
- [Schéma zapojenia (PNG)](docs/schema_zapojenia.png)
- [Popis algoritmu (PDF)](docs/popis_algoritmu.pdf)
- Obrázky OLED a fotografia rádia: [docs/img/](docs/img/)
