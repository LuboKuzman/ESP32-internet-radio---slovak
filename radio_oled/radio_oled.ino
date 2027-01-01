// ============================================================================
//  ESP32 internetové rádio – vylepšená verzia s OLED displejom (6 tlačidiel)
//  Verzia: v2.3.4 – zástupná Wi-Fi sieť z kódu sa pri štarte nepoužíva
//  Novinky v2.3.4:
//    - ak je v kóde stále zástupný názov siete "SSID" alebo prázdny reťazec,
//      rádio sa k tejto sieti vôbec nepripája a nepočíta ju medzi známe siete
//    - pri prvom zapnutí bez uložených sietí ide rádio hneď do nastavenia Wi-Fi
//      (nečaká 20 s na neexistujúcu predvolenú sieť)
//    - webový portál zástupnú sieť nezobrazí ako predvolenú; ukáže, že nie je nastavená
//  Verzia: v2.3.3 – tlačidlá, hlasitosť, časovač vypnutia a nastavenie Wi-Fi
//  Novinky v2.3:
//    - 5 nových tlačidiel: BACK GPIO32, PLAY/PAUSE GPIO13, VOL+ GPIO14,
//      VOL- GPIO4, PROGRAM GPIO18, všetky proti GND s interným pull-up
//    - hlasitosť 0...21 uložená v NVS, stĺpec hlasitosti na OLED
//    - stlmenie, zastavenie streamu, časovač vypnutia 15/30/60 min
//    - nastavenie Wi-Fi: sken, výber siete, heslo mobilom (QR + portál)
//      alebo tlačidlami, až 3 uložené siete v NVS, úprava staníc cez web
//  Verzia v2.2 – samostatná úloha pre zvuk a odolnejšia obsluha OLED
//  Wi-Fi údaje v kóde sú zástupné ("SSID" / "PASSWORD"). Predvolenú sieť môžeš
//  doplniť sem, alebo ju pri prvom zapnutí nastaviť cez OLED a mobil.
//  Knižnica: schreibfaul1/ESP32-audioI2S (Audio.h, verzia z 02/2022)
//  Ďalšie knižnice: Adafruit SSD1306, Adafruit GFX Library, Adafruit BusIO
//  Arduino-ESP32 core: 2.0.x
//  Hardvér (NEZMENENÝ oproti pôvodnej, roky funkčnej verzii):
//    I2S DAC: DOUT=GPIO25, BCLK=GPIO27, LRC(WS)=GPIO26
//    Tlačidlo zmeny stanice: GPIO33 -> GND, interný pull-up
//  Nový displej OLED SSD1306 128x64, I2C adresa 0x3C:
//    OLED VCC -> 3.3V ESP32
//    OLED GND -> GND ESP32
//    OLED SDA -> GPIO21
//    OLED SCL -> GPIO22
//    Ak displej chýba alebo zlyhá, rádio ďalej hrá bez neho.
//  Novinky v2.2:
//    - zvuk beží v samostatnej úlohe FreeRTOS na jadre 0
//    - príkazy pre Audio sa posielajú cez front, displej zostáva v loop()
//    - kontrola I2C, vypnutie chybného OLED a nové skúšanie každých 10 s
//    - diagnostický výpis na Serial pri štarte a každých 10 s
//  Novinky v2.1:
//    - veľký názov hranej stanice, číslo kanála, stav Wi-Fi a názov skladby
//    - displej sa prekresľuje iba pri zmene a pri posúvaní dlhého názvu
//  Novinky:
//    - neblokujúci debounce tlačidla (45 ms) bez prerušenia
//    - krátke stlačenie = ďalšia stanica, dlhé (>=1 s) = predchádzajúca
//    - posledná stanica sa ukladá do NVS (Preferences) a obnoví sa po štarte
//    - automatické obnovenie Wi-Fi a streamu pri výpadku/zaseknutí
// ============================================================================
#include "Arduino.h"
#include "WiFi.h"
#include "Audio.h"
#include <Preferences.h>
#include <Wire.h>             // I2C zbernica pre OLED displej
#include <Adafruit_GFX.h>     // základné kreslenie textu a čiar
#include <Adafruit_SSD1306.h> // ovládač OLED displeja SSD1306

// Digital I/O used (pôvodné piny – nemeniť)
#define I2S_DOUT 25  // DIN connection
#define I2S_BCLK 27  // Bit clock
#define I2S_LRC 26   // Left Right Clock
#define statPin 33   // Zmena stanice

Audio audio;
Preferences prefs;

// Sem doplň svoje Wi-Fi údaje
const char *ssid = "SSID";
const char *password = "PASSWORD";

const int maxStat = 9;

// Predvolený zoznam staníc. Ak si stanice upravil cez webový portál,
// použije sa upravený zoznam z NVS; pôvodný sa dá obnoviť tlačidlom na webe.
const char *stationNameDefault[maxStat] = { 
  "Slovak Radio",
  "Radio BEAT",
  "Radio FM", 
  "Radio Devin", 
  "FunRadio", 
  "Classic Praha", 
  "Radio Vlna", 
  "Best FM", 
  "FunRadio CS" 
};

const char *hostDefault[maxStat] = { 
  "http://live.slovakradio.sk:8000/Slovensko_128.mp3",
  "http://icecast2.play.cz/beat128aac",
  "http://live.slovakradio.sk:8000/FM_128.mp3",
  "http://live.slovakradio.sk:8000/Devin_128.mp3",
  "http://stream.funradio.sk:8000/fun128.mp3",
  "http://icecast8.play.cz/classic128.mp3",
  "http://stream.radiovlna.sk:8000/vlna-hi.mp3",
  "http://stream3.bestfm.sk:8000/160.aac",
  "http://stream.funradio.sk:8000/cs128.mp3" 
};

// --- nastavenia ---
const uint8_t VOLUME = 15;              // 0...21
const uint32_t DEBOUNCE_MS = 45;        // filtrovanie zákmitov tlačidla
const uint32_t LONG_PRESS_MS = 1000;    // dlhé stlačenie = predchádzajúca stanica
const uint32_t SAVE_DELAY_MS = 5000;    // stanica sa uloží až po 5 s (šetrí flash)
const uint32_t WIFI_RETRY_MS = 10000;   // interval opätovného pripojenia Wi-Fi
const uint32_t STREAM_RETRY_MS = 5000;  // interval opätovného pripojenia streamu

// ============================================================================
//  v2.3 – päť nových tlačidiel, hlasitosť, časovač vypnutia a nastavenie Wi-Fi
// ============================================================================
#include <WebServer.h>   // webový portál nastavenia (súčasť core 2.0.17)
#include <DNSServer.h>   // presmerovanie všetkých DNS otázok na portál (captive portal)
#include "qrcode.h"      // vložený generátor QR kódu (ricmoo/QRCode, licencia MIT)

// Nové tlačidlá v2.3 – všetky spínajú proti GND, interný pull-up.
// Pôvodné tlačidlo GPIO33 ostáva bez zmeny.
#define backPin 32   // BACK: predchádzajúca stanica
#define playPin 13   // PLAY/PAUSE: krátko = stlmiť/obnoviť zvuk, dlho = zastaviť/spustiť stream
#define volUpPin 14  // VOL+: hlasitosť +1
#define volDnPin 4   // VOL-: hlasitosť -1
#define progPin 18   // PROGRAM: časovač vypnutia vyp/15/30/60 min

const uint32_t VOL_SAVE_DELAY_MS = 5000;   // hlasitosť sa uloží až 5 s po poslednej zmene
const uint32_t VOL_OVERLAY_MS = 2000;      // stĺpec hlasitosti je viditeľný 2 s
const uint32_t VOL_REPEAT_MS = 180;        // opakovanie pri držaní VOL+ / VOL-
const uint32_t SETUP_HOLD_MS = 1000;       // držanie GPIO33 pri zapnutí = nastavenie Wi-Fi
const uint32_t BOOT_CONNECT_MS = 20000;    // ak sa do 20 s nepripojí známa sieť, nastavenie
const uint32_t SETUP_CONNECT_MS = 15000;   // čas na pripojenie pri zadávaní novej siete
const int MAX_NETS = 3;                    // počet uložených Wi-Fi sietí v NVS
const char *AP_SSID = "Radio-Setup";       // vlastná Wi-Fi rádia pre nastavenie mobilom (bez hesla)

// --- stanice: predvolený zoznam z kódu, dá sa upraviť cez webový portál ---
char stationNameBuf[maxStat][40];
char hostBuf[maxStat][128];
const char *stationName[maxStat];  // ukazovatele na stationNameBuf (kvôli pôvodnému kódu)
const char *host[maxStat];         // ukazovatele na hostBuf

// --- hlasitosť, stlmenie, zastavenie streamu, časovač ---
uint8_t volume = VOLUME;          // aktuálna hlasitosť 0...21
bool volPendingSave = false;
uint32_t volChangedAt = 0;
uint32_t volOverlayUntil = 0;     // do kedy zobraziť stĺpec hlasitosti
bool muted = false;               // krátke PLAY/PAUSE
bool userStopped = false;         // dlhé PLAY/PAUSE alebo časovač zastavil stream
uint8_t sleepIndex = 0;           // 0 = vypnuté, 1 = 15, 2 = 30, 3 = 60 minút
const uint16_t SLEEP_MINUTES[4] = {0, 15, 30, 60};
uint32_t sleepEndsAt = 0;
bool sleepExpired = false;        // časovač vypršal: stream stojí, displej zhasnutý
bool oledAsleep = false;          // displej je vypnutý príkazom DISPLAYOFF

// --- tlačidlá ---
enum BtnId : uint8_t { BTN_NEXT = 0, BTN_BACK, BTN_PLAY, BTN_VOLUP, BTN_VOLDN, BTN_PROG, BTN_COUNT };
const uint8_t BTN_PINS[BTN_COUNT] = {statPin, backPin, playPin, volUpPin, volDnPin, progPin};
enum BtnEvent : uint8_t { EV_NONE = 0, EV_SHORT, EV_LONG, EV_REPEAT };

struct ButtonState {
  bool stable;        // ustálený stav (HIGH = pustené)
  bool lastRaw;
  uint32_t changedAt;
  uint32_t pressedAt;
  uint32_t repeatAt;
  bool longDone;
  bool armed;         // false = tlačidlo bolo držané pri štarte, čakáme na pustenie
};
ButtonState buttons[BTN_COUNT];
BtnEvent btnEvents[BTN_COUNT];

// --- uložené Wi-Fi siete ---
char netSsid[MAX_NETS][33];
char netPass[MAX_NETS][65];
int netCount = 0;
char curSsid[33];                 // sieť, ku ktorej sme naposledy pripojení
char curPass[65];
uint8_t wifiFailCount = 0;        // počet neúspešných opakovaní pripojenia

// --- nastavenie Wi-Fi ---
bool setupActive = false;         // true počas nastavovania Wi-Fi (zvuk vtedy nebeží)
enum SetupScreen : uint8_t { SU_SCAN, SU_LIST, SU_METHOD, SU_PHONE, SU_KEYS, SU_CONNECT, SU_MSG };
SetupScreen suScreen = SU_SCAN;
bool suKnownTry = false;        // v2.3.3: skúšame uložené heslo známej siete
bool suRetried = false;         // v2.3.3: druhý pokus WiFi.begin počas pripájania
uint8_t suScanRetries = 0;     // v2.3.2: počet opakovaní zlyhaného skenu
const int MAX_SCAN = 20;
struct ScanItem { char ssid[33]; int8_t rssi; bool locked; };
ScanItem scanList[MAX_SCAN];
int scanCount = 0;
int suSel = 0;                    // vybraný riadok zoznamu (0..scanCount-1 siete, potom Znova, Koniec)
int suTop = 0;                    // prvý zobrazený riadok
char suSsid[33];                  // vybraná sieť
bool suLocked = true;
char suPass[65];                  // zadávané heslo
char suMsg1[22];
char suMsg2[22];
uint32_t suMsgUntil = 0;
SetupScreen suMsgNext = SU_LIST;
uint32_t suConnectStart = 0;
bool suScanRunning = false;
uint32_t suScanStart = 0;
uint32_t suScrollAt = 0;
size_t suScrollPos = 0;
bool portalActive = false;
volatile uint8_t portalRequest = 0;  // 1 = web požiadal o pripojenie
char portalSsid[33];
char portalPass[65];
volatile uint8_t portalResult = 0;   // 0 = nič, 1 = pripája sa, 2 = OK, 3 = chyba
WebServer *portalServer = nullptr;
DNSServer *portalDns = nullptr;
QRCode suQr;
uint8_t suQrBuf[128];
bool suQrOk = false;
bool setupDone = false;           // používateľ ukončil nastavenie
bool setupConnected = false;      // nastavenie skončilo úspešným pripojením

// --- sady znakov pre zadávanie hesla tlačidlami ---
const char *KEY_SETS[4] = {
  "abcdefghijklmnopqrstuvwxyz",
  "ABCDEFGHIJKLMNOPQRSTUVWXYZ",
  "0123456789",
  " !\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~"
};
const char *KEY_SET_NAMES[4] = {"a-z", "A-Z", "0-9", "!#%"};
uint8_t keySet = 0;
uint8_t keyPos = 0;


// Známa Wi-Fi sieť (uložená v NVS alebo predvolená z kódu)
struct KnownNet { const char *ssid; const char *pass; };

// v2.3.4: predvolená sieť z kódu platí len vtedy, keď má skutočný názov.
// Zástupný reťazec "SSID" a prázdny názov sa nepovažujú za nastavenú sieť.
bool defaultNetworkConfigured() {
  return ssid && ssid[0] != '\0' && strcmp(ssid, "SSID") != 0;
}

int station = 0;          // aktuálne hraná stanica
volatile bool needConnect = true;  // treba (znovu) pripojiť stream
uint32_t lastStreamTry = 0;
uint32_t lastWifiTry = 0;
uint32_t stationChangedAt = 0;
bool pendingSave = false;

// stav tlačidla
bool btnStable = HIGH;  // ustálený stav (HIGH = pustené)
bool btnLastRaw = HIGH;
uint32_t btnChangedAt = 0;
uint32_t btnPressedAt = 0;
bool longDone = false;

// ============================================================================
//  OLED displej SSD1306 128x64 (nové vo v2.1)
// ============================================================================
#define OLED_SDA 21             // dátový vodič I2C
#define OLED_SCL 22             // hodinový vodič I2C
#define OLED_ADDR 0x3C          // bežná adresa; ak displej nesvieti, skús 0x3D
#define OLED_WIDTH 128
#define OLED_HEIGHT 64
#define OLED_I2C_HZ 400000      // pri dlhých vodičoch alebo bez pull-up odporov skús 100000
#define OLED_I2C_TIMEOUT_MS 20  // maximálne čakanie na jednu I2C transakciu
// POZNÁMKA: Moduly s uhlopriečkou 1,3" často používajú radič SH1106.
// SH1106 nie je úplne zhodný s SSD1306: tento ovládač na ňom môže zobrazovať
// posunutý alebo poškodený obraz. Pre taký modul treba ovládač SH1106
// (napr. Adafruit SH110X alebo U8g2). Tento program používa iba SSD1306.
#define FIRMWARE_VERSION "v2.3.4"

// Obrazový buffer displeja zaberá 128 * 64 / 8 = 1024 bajtov RAM.
// Pin reset nie je použitý (-1). Počas prenosu aj po ňom ostáva I2C na 400 kHz
// (predvolene; od v2.2 sa rýchlosť nastavuje cez OLED_I2C_HZ).
Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1, OLED_I2C_HZ, OLED_I2C_HZ);

const uint32_t OLED_MIN_REFRESH_MS = 200;   // najviac 5 prekreslení za sekundu
const uint32_t OLED_SCROLL_MS = 300;        // posun o jeden znak každých 300 ms
const uint32_t OLED_SCROLL_PAUSE_MS = 1500; // pauza na začiatku a konci názvu
const int OLED_SMALL_CHARS = 21;            // size 1: 21 znakov * 6 px - 1 = 125 px
const int OLED_BIG_CHARS = 10;              // size 2: 10 znakov * 12 px - 2 = 118 px
const int OLED_SMALL_ROWS = 4;              // najviac 4 malé riadky pre veľmi dlhý názov

const uint8_t OLED_MAX_FAILURES = 5;
const uint32_t OLED_RECOVERY_MS = 10000;    // kontrola vypnutého displeja každých 10 s
const uint32_t OLED_ERROR_LOG_MS = 2000;    // chybu I2C vypíš najviac raz za 2 s
volatile bool oledReady = false;           // true = displej je funkčný
uint8_t oledFailures = 0;         // počet po sebe idúcich chýb I2C
uint32_t oledRecoveryAt = 0;      // posledný pokus o obnovenie displeja
uint32_t oledErrorLogAt = 0;
bool oledErrorLogged = false;
uint32_t oledDrawCount = 0;       // počet úspešných prenosov obrazu
uint32_t oledLastDuration = 0;    // trvanie posledného prenosu v ms
uint8_t oledLastError = 0;
bool oledDirty = true;            // treba prekresliť displej
bool oledStarting = true;         // prebieha úvodné pripájanie k Wi-Fi
uint32_t oledLastDraw = 0;        // čas posledného prekreslenia
uint32_t oledScrollAt = 0;        // čas posledného kroku posúvania
size_t oledScrollPos = 0;         // prvý zobrazený znak názvu skladby
int oledShownStation = -1;        // stanica zobrazená pri poslednom prekreslení
int oledShownState = -1;          // stav pripojenia zobrazený naposledy

// Pevné buffery: nepoužívame String, aby sa nefragmentovala pamäť.
char oledTitleRaw[256];           // názov skladby z callbacku (pôvodné UTF-8)
char oledTitle[256];              // názov skladby bez diakritiky
volatile bool oledTitlePending = false; // callback uložil nový názov skladby
portMUX_TYPE oledMux = portMUX_INITIALIZER_UNLOCKED; // ochrana spoločného bufferu

// Jednotlivé riadky názvu stanice po zalomení.
char oledLines[OLED_SMALL_ROWS][OLED_SMALL_CHARS + 1];

// Prevedie jeden znak Unicode na obyčajný znak ASCII.
// Predvolené písmo Adafruit GFX nemá slovenskú diakritiku.
char unicodeToAscii(uint32_t c) {
  if (c >= 32 && c <= 126) return (char)c;
  if (c == '\t' || c == '\r' || c == '\n' || c == 0x00A0) return ' ';
  switch (c) {
    // malé slovenské písmená
    case 0x00E1: return 'a'; // á
    case 0x00E4: return 'a'; // ä
    case 0x010D: return 'c'; // č
    case 0x010F: return 'd'; // ď
    case 0x00E9: return 'e'; // é
    case 0x00ED: return 'i'; // í
    case 0x013A: return 'l'; // ĺ
    case 0x013E: return 'l'; // ľ
    case 0x0148: return 'n'; // ň
    case 0x00F3: return 'o'; // ó
    case 0x00F4: return 'o'; // ô
    case 0x0155: return 'r'; // ŕ
    case 0x0161: return 's'; // š
    case 0x0165: return 't'; // ť
    case 0x00FA: return 'u'; // ú
    case 0x00FD: return 'y'; // ý
    case 0x017E: return 'z'; // ž
    // veľké slovenské písmená
    case 0x00C1: return 'A'; // Á
    case 0x00C4: return 'A'; // Ä
    case 0x010C: return 'C'; // Č
    case 0x010E: return 'D'; // Ď
    case 0x00C9: return 'E'; // É
    case 0x00CD: return 'I'; // Í
    case 0x0139: return 'L'; // Ĺ
    case 0x013D: return 'L'; // Ľ
    case 0x0147: return 'N'; // Ň
    case 0x00D3: return 'O'; // Ó
    case 0x00D4: return 'O'; // Ô
    case 0x0154: return 'R'; // Ŕ
    case 0x0160: return 'S'; // Š
    case 0x0164: return 'T'; // Ť
    case 0x00DA: return 'U'; // Ú
    case 0x00DD: return 'Y'; // Ý
    case 0x017D: return 'Z'; // Ž
    // bežné interpunkčné znaky používané v názvoch skladieb
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: return '-';
    case 0x2018: case 0x2019: case 0x201A: return '\'';
    case 0x201C: case 0x201D: case 0x201E: return '"';
    case 0x2026: return '.';
    default: return '?';     // neznámy znak nahradíme otáznikom
  }
}

// Prevedie celý reťazec UTF-8 do pevného ASCII bufferu.
// Poškodený alebo neúplný UTF-8 znak bezpečne nahradí a nečíta za koncom reťazca.
void oledToAscii(const char *src, char *dst, size_t capacity) {
  if (capacity == 0) return;
  size_t out = 0;
  const uint8_t *p = (const uint8_t *)(src ? src : "");
  while (*p && out < capacity - 1) {
    uint32_t c = *p++;
    if (c >= 0x80) {
      int extra = 0;
      uint32_t minCode = 0;
      if (c >= 0xC2 && c <= 0xDF)      { extra = 1; c &= 0x1F; minCode = 0x80; }
      else if (c >= 0xE0 && c <= 0xEF) { extra = 2; c &= 0x0F; minCode = 0x800; }
      else if (c >= 0xF0 && c <= 0xF4) { extra = 3; c &= 0x07; minCode = 0x10000; }
      else {
        dst[out++] = '?';
        continue;
      }
      bool valid = true;
      for (int i = 0; i < extra; i++) {
        if ((*p & 0xC0) != 0x80) { // pokračovací bajt musí mať tvar 10xxxxxx
          valid = false;
          break;
        }
        c = (c << 6) | (*p++ & 0x3F);
      }
      if (!valid || c < minCode || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) {
        dst[out++] = '?';
        continue;
      }
    }
    dst[out++] = unicodeToAscii(c);
  }
  dst[out] = '\0';
}

// Vycentruje text na vodorovnú os displeja.
// Posledná medzera za posledným znakom sa do skutočnej šírky nepočíta.
void oledPrintCentered(const char *text, int y, uint8_t size) {
  int len = (int)strlen(text);
  if (len == 0) return;
  int width = len * 6 * size - size;
  int x = (OLED_WIDTH - width) / 2;
  if (x < 0) x = 0;
  display.setTextSize(size);
  display.setCursor(x, y);
  display.print(text);
}

// Zalomenie textu podľa celých slov.
// Ak je splitLong true, príliš dlhé slovo sa rozdelí na viac častí.
// Vráti počet riadkov; ak sa text nezmestí, vráti maxRows + 1.
int oledWrap(const char *text, int maxChars, int maxRows, bool splitLong) {
  int rows = 0;
  int len = (int)strlen(text);
  int pos = 0;
  while (pos < len) {
    while (pos < len && text[pos] == ' ') pos++; // vynechaj medzery medzi riadkami
    if (pos >= len) break;
    if (rows >= maxRows) return maxRows + 1;

    int end = pos;
    int lastSpace = -1;
    while (end < len && end - pos < maxChars) {
      if (text[end] == ' ') lastSpace = end;
      end++;
    }
    if (end < len && text[end] != ' ') {
      // Limit padol doprostred slova: zalom na poslednej medzere.
      if (lastSpace > pos) end = lastSpace;
      else if (!splitLong) return maxRows + 1;
    }
    int copyEnd = end;
    while (copyEnd > pos && text[copyEnd - 1] == ' ') copyEnd--;
    int n = copyEnd - pos;
    memcpy(oledLines[rows], text + pos, n);
    oledLines[rows][n] = '\0';
    rows++;
    pos = end;
  }
  return rows;
}

// Nakreslí názov stanice do strednej časti displeja (y = 12 až 52).
void oledDrawStation() {
  char name[128];
  oledToAscii(stationName[station], name, sizeof(name));

  // Najprv skúsime veľké písmo na jednom riadku, potom veľké písmo na dvoch.
  int rows = oledWrap(name, OLED_BIG_CHARS, 2, false);
  if (rows <= 2) {
    if (rows == 1) oledPrintCentered(oledLines[0], 25, 2);
    if (rows == 2) {
      oledPrintCentered(oledLines[0], 15, 2);
      oledPrintCentered(oledLines[1], 34, 2);
    }
    return;
  }

  // Ak sa názov nezmestí veľkým písmom, použijeme menšie písmo size 1.
  rows = oledWrap(name, OLED_SMALL_CHARS, OLED_SMALL_ROWS, true);
  if (rows > OLED_SMALL_ROWS) {
    rows = OLED_SMALL_ROWS;
    memcpy(&oledLines[rows - 1][OLED_SMALL_CHARS - 3], "...", 4);
  }
  int y = 12 + (40 - (rows * 9 - 1)) / 2;
  for (int i = 0; i < rows; i++) oledPrintCentered(oledLines[i], y + i * 9, 1);
}

// ============================================================================
//  Samostatná úloha pre zvuk (nové vo v2.2)
//  Po spustení úlohy pristupuje k objektu Audio iba táto úloha na jadre 0.
//  Hlavná slučka jej posiela príkazy cez front FreeRTOS.
// ============================================================================
const uint32_t AUDIO_TASK_STACK = 8192; // veľkosť zásobníka v bajtoch (ESP32)
const UBaseType_t AUDIO_TASK_PRIORITY = 2; // hlavná slučka má prioritu 1
const BaseType_t AUDIO_TASK_CORE = 0;

enum AudioCommandType : uint8_t {
  AUDIO_CONNECT,
  AUDIO_VOLUME,
  AUDIO_STOP
};

struct AudioCommand {
  AudioCommandType type;
  int stationIndex;
  uint32_t generation;
  uint8_t volume;
};

QueueHandle_t audioQueue = nullptr;
TaskHandle_t audioTaskHandle = nullptr;
bool audioFallback = false;       // záložný beh v loop(), iba ak sa úloha nevytvorí
portMUX_TYPE streamMux = portMUX_INITIALIZER_UNLOCKED;
uint32_t streamGeneration = 0;    // zmena pri výbere stanice alebo obnove Wi-Fi
bool streamConnectPending = false;// čaká na spracovanie alebo práve prebieha pripájanie
bool audioRunningCached = false;  // stav audio.isRunning() zverejnený pre loop()
bool audioEofDuringConnect = false;
uint32_t audioLoopCount = 0;      // počet volaní audio.loop() pre diagnostiku

// Vyžiada nové pripojenie. Zmena generácie zabráni tomu,
// aby staršie pripojenie prepísalo novšiu požiadavku.
void requestStreamReconnect() {
  portENTER_CRITICAL(&streamMux);
  needConnect = true;
  streamGeneration++;
  portEXIT_CRITICAL(&streamMux);
}

// Tento kód vykonáva iba zvuková úloha (alebo loop() v záložnom režime).
void audioService() {
  AudioCommand cmd;
  if (audioQueue && xQueueReceive(audioQueue, &cmd, 0) == pdPASS) {
    if (cmd.type == AUDIO_CONNECT) {
      portENTER_CRITICAL(&streamMux);
      bool current = (cmd.generation == streamGeneration);
      audioEofDuringConnect = false;
      if (!current) streamConnectPending = false; // medzitým bola zvolená iná stanica
      portEXIT_CRITICAL(&streamMux);

      if (current) {
        bool ok = false;
        if (WiFi.status() == WL_CONNECTED) ok = audio.connecttohost(host[cmd.stationIndex]);
        bool running = audio.isRunning();

        portENTER_CRITICAL(&streamMux);
        audioRunningCached = running;
        if (cmd.generation == streamGeneration) {
          needConnect = !(ok && !audioEofDuringConnect);
        }
        streamConnectPending = false;
        portEXIT_CRITICAL(&streamMux);

        if (ok) {
          Serial.printf("Stream pripojeny CH%d %s\n", cmd.stationIndex, stationName[cmd.stationIndex]);
        } else {
          Serial.println("Pripojenie streamu zlyhalo, skúsim znova");
        }
      }
    } else if (cmd.type == AUDIO_VOLUME) {
      audio.setVolume(cmd.volume);
    } else if (cmd.type == AUDIO_STOP) {
      audio.stopSong();
    }
  }

  audio.loop();
  bool running = audio.isRunning();
  portENTER_CRITICAL(&streamMux);
  audioRunningCached = running;
  audioLoopCount++;
  portEXIT_CRITICAL(&streamMux);
}

void audioTask(void *parameter) {
  (void)parameter;
  uint32_t sliceStart = millis();
  for (;;) {
    audioService();
    // Každých 10 ms uvoľníme procesor na 1 ms pre Wi-Fi a ostatné úlohy jadra 0.
    // Viac volaní audio.loop() za sebou zachová priepustnosť pôvodnej slučky.
    // taskYIELD() sám by nestačil: nižšie priority by nedostali procesor.
    if ((uint32_t)(millis() - sliceStart) >= 10) {
      vTaskDelay(1);
      sliceStart = millis();
    }
  }
}

void startAudioTask() {
  audioQueue = xQueueCreate(4, sizeof(AudioCommand));
  if (audioQueue) {
    BaseType_t rc = xTaskCreatePinnedToCore(audioTask, "radioAudio", AUDIO_TASK_STACK,
                                           nullptr, AUDIO_TASK_PRIORITY,
                                           &audioTaskHandle, AUDIO_TASK_CORE);
    if (rc == pdPASS) {
      Serial.println("Audio uloha spustena na jadre 0, priorita 2, zasobnik 8192 B.");
      return;
    }
  }
  // Ak nie je dosť pamäte na úlohu, rádio skúsi prehrávať ako pôvodná verzia.
  audioFallback = true;
  if (!audioQueue) audioQueue = xQueueCreate(4, sizeof(AudioCommand));
  Serial.println("POZOR: Audio ulohu sa nepodarilo vytvorit, zvuk bezi v hlavnej slucke.");
}

// Voliteľné príkazy z hlavnej slučky; aj tieto vykoná zvuková úloha.
bool sendAudioControl(uint8_t type, uint8_t volume) {
  AudioCommand cmd = {};
  cmd.type = (AudioCommandType)type;
  cmd.volume = volume;
  return audioQueue && xQueueSend(audioQueue, &cmd, 0) == pdPASS;
}

// Stav pripojenia pre pravý horný roh displeja.
// 0 = pripája sa, 1 = všetko je pripojené, 2 = výpadok Wi-Fi
int oledGetState() {
  if (userStopped) return 3;  // v2.3: stream zastavený používateľom
  if (muted) return 4;        // v2.3: zvuk stlmený
  if (oledStarting) return 0;
  if (WiFi.status() != WL_CONNECTED) return 2;
  portENTER_CRITICAL(&streamMux);
  bool connecting = needConnect || streamConnectPending;
  bool running = audioRunningCached;
  portEXIT_CRITICAL(&streamMux);
  if (connecting || !running) return 0; // Wi-Fi funguje, ale stream sa ešte pripája
  return 1; // úspešne pripojený a spustený stream
}

// Odošle dáta cez I2C a vráti výsledok knižnice Wire.
// 0 = OK, 1 = príliš veľa dát, 2 = NACK adresy, 3 = NACK dát,
// 4 = iná chyba, 5 = vypršal časový limit.
uint8_t oledSend(const uint8_t *data, size_t len) {
  Wire.beginTransmission(OLED_ADDR);
  if (len && Wire.write(data, len) != len) {
    Wire.endTransmission();
    return 1;
  }
  return Wire.endTransmission();
}

uint8_t oledProbe() {
  Wire.beginTransmission(OLED_ADDR);
  return Wire.endTransmission(); // kontrola samotnej adresy bez dát
}

void oledLogError(uint8_t err, const char *where) {
  oledLastError = err;
  uint32_t now = millis();
  if (!oledErrorLogged || (uint32_t)(now - oledErrorLogAt) >= OLED_ERROR_LOG_MS) {
    oledErrorLogged = true;
    oledErrorLogAt = now;
    Serial.printf("OLED I2C chyba: kod %u, %s, adresa 0x%02X, po sebe %u/%u\n",
                  (unsigned)err, where, (unsigned)OLED_ADDR,
                  (unsigned)oledFailures, (unsigned)OLED_MAX_FAILURES);
  }
}

// Prenos obrazu rovnakými príkazmi SSD1306 ako v Adafruit knižnici,
// ale každá transakcia kontroluje chybu a pri prvej chybe sa ukončí.
uint8_t oledTransfer() {
  Wire.setClock(OLED_I2C_HZ);
  const uint8_t commands[] = {
    0x00,                         // nasledujú príkazy
    SSD1306_PAGEADDR, 0, 7,       // 8 stránok po 8 pixelových riadkov
    SSD1306_COLUMNADDR, 0, OLED_WIDTH - 1
  };
  uint8_t err = oledSend(commands, sizeof(commands));
  if (err) return err;

  const uint8_t *buffer = display.getBuffer();
  uint8_t packet[128];
  packet[0] = 0x40;               // nasledujú obrazové dáta
  const size_t total = OLED_WIDTH * OLED_HEIGHT / 8;
  for (size_t offset = 0; offset < total; offset += 127) {
    size_t n = total - offset;
    if (n > 127) n = 127;
    memcpy(packet + 1, buffer + offset, n);
    err = oledSend(packet, n + 1);
    if (err) return err;
  }
  return 0;
}

void oledRecordFailure(uint8_t err, const char *where) {
  if (oledFailures < 255) oledFailures++;
  oledLogError(err, where);
  oledDirty = true;               // neskôr znova pošli celý aktuálny obraz
  oledLastDraw = millis();
  if (oledFailures >= OLED_MAX_FAILURES) {
    oledReady = false;
    oledRecoveryAt = millis();
    Serial.println("POZOR: OLED vypnuty po opakovaných chybach I2C, radio hra bez displeja. Dalsi pokus o 10 s.");
  }
}

// Úvodná inicializácia: zavolá sa raz v setup(), ešte pred spustením zvuku.
// Pri obnovení sa volá znova iba z hlavnej slučky.
void initDisplay() {
  Wire.begin(OLED_SDA, OLED_SCL);
  Wire.setClock(OLED_I2C_HZ);
  Wire.setTimeOut(OLED_I2C_TIMEOUT_MS);

  // Knižnica Adafruit sama nezistí, či je displej fyzicky pripojený.
  // Preto najprv overíme, či zariadenie na danej I2C adrese odpovedá.
  uint8_t err = oledProbe();
  bool found = (err == 0);
  // false = I2C už bolo spustené vyššie na GPIO21 a GPIO22.
  oledReady = found && display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR, true, false);
  Wire.setClock(OLED_I2C_HZ);
  Wire.setTimeOut(OLED_I2C_TIMEOUT_MS);
  if (!oledReady) {
    oledLogError(found ? 4 : err, found ? "inicializacia" : "kontrola adresy");
    oledRecoveryAt = millis();
    Serial.println("POZOR: OLED displej sa nepodarilo inicializovat, radio hra bez displeja.");
    return; // chyba displeja nezastaví rádio
  }
  oledFailures = 0;
  oledLastError = 0;
  display.setTextColor(SSD1306_WHITE);
  display.setTextWrap(false); // text nikdy automaticky nepretečie na ďalší riadok
  display.clearDisplay();
  oledDirty = true;
  Serial.printf("OLED inicializovany: adresa 0x%02X, I2C %lu Hz, timeout %u ms\n",
                (unsigned)OLED_ADDR, (unsigned long)OLED_I2C_HZ,
                (unsigned)OLED_I2C_TIMEOUT_MS);
}

// Obsluha displeja z loop() a počas úvodného čakania na Wi-Fi.
// Nikdy sa nevolá priamo z audio callbackov.
void handleDisplay() {
  uint32_t now = millis();
  if (!oledReady) {
    // Vypnutý displej skúšame znova iba každých 10 sekúnd.
    if ((uint32_t)(now - oledRecoveryAt) < OLED_RECOVERY_MS) return;
    oledRecoveryAt = now;
    // Reštart I2C môže uvoľniť zaseknutú zbernicu alebo obnoviť odpojený modul.
    Wire.end();
    initDisplay();
    if (!oledReady) return;
    Serial.println("OLED obnoveny, posielam aktualny obraz.");
    now = millis();
  }

  // v2.3: po vypršaní časovača je displej zhasnutý, nič neposielame.
  if (sleepExpired) return;

  // v2.3: počas nastavovania Wi-Fi sa kreslí obrazovka nastavenia.
  if (setupActive) {
    if (!oledDirty) return;
    if (oledShownStation >= 0 && (now - oledLastDraw) < OLED_MIN_REFRESH_MS) return;
    uint8_t e = oledProbe();
    if (e != 0) { oledRecordFailure(e, "kontrola pred nastavenim"); return; }
    drawSetupScreen();
    e = oledTransfer();
    if (e == 0) e = oledProbe();
    oledShownStation = -1;
    if (e != 0) { oledRecordFailure(e, "prenos nastavenia"); return; }
    oledFailures = 0;
    oledLastDraw = millis();
    oledDirty = false;
    return;
  }

  // Stav sa pri každom volaní prepočíta z aktuálneho stavu Wi-Fi a streamu.
  int state = oledGetState();
  if (station != oledShownStation || state != oledShownState) oledDirty = true;

  // Medzi dvoma prenosmi do displeja necháme vždy aspoň OLED_MIN_REFRESH_MS.
  if (oledShownStation >= 0 && (now - oledLastDraw) < OLED_MIN_REFRESH_MS) return;

  // Krátko prevezmeme nový názov skladby, prevod textu urobíme až mimo zámku.
  char incoming[sizeof(oledTitleRaw)];
  bool haveNewTitle = false;
  if (oledTitlePending) {
    portENTER_CRITICAL(&oledMux);
    memcpy(incoming, oledTitleRaw, sizeof(incoming));
    oledTitlePending = false;
    portEXIT_CRITICAL(&oledMux);
    haveNewTitle = true;
  }

  if (station != oledShownStation) {
    oledTitle[0] = '\0'; // pri zmene stanice odstránime skladbu predošlej stanice
    oledScrollPos = 0;
    oledScrollAt = now;
  }
  if (haveNewTitle) {
    char converted[sizeof(oledTitle)];
    oledToAscii(incoming, converted, sizeof(converted));
    if (strcmp(converted, oledTitle) != 0) {
      memcpy(oledTitle, converted, sizeof(oledTitle));
      oledScrollPos = 0; // nová skladba začína od prvého znaku
      oledScrollAt = now;
      oledDirty = true;
    }
  }

  // Posúvanie dlhého názvu bez delay(): každý krok iba podľa millis().
  size_t titleLen = strlen(oledTitle);
  if (titleLen > (size_t)OLED_SMALL_CHARS) {
    size_t lastPos = titleLen - OLED_SMALL_CHARS;
    uint32_t wait = (oledScrollPos == 0 || oledScrollPos >= lastPos)
                      ? OLED_SCROLL_PAUSE_MS : OLED_SCROLL_MS;
    if ((now - oledScrollAt) >= wait) {
      oledScrollPos = (oledScrollPos >= lastPos) ? 0 : oledScrollPos + 1;
      oledScrollAt = now;
      oledDirty = true;
    }
  }

  if (!oledDirty) return; // nič sa nezmenilo, nezaťažujeme I2C ani zvuk

  // Pred každým úplným prekreslením overíme, či displej odpovedá.
  uint8_t err = oledProbe();
  if (err != 0) {
    // Obsah sme už prevzali do bufferov, zapamätáme si ho a pošleme neskôr.
    oledShownStation = station;
    oledShownState = state;
    oledRecordFailure(err, "kontrola pred prekreslenim");
    return;
  }

  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

  // Horný riadok: číslo stanice počítané od 1 a stav pripojenia.
  char channel[24];  // v2.3: väčší buffer kvôli kontrole prekladača
  snprintf(channel, sizeof(channel), "CH %d/%d", station + 1, maxStat);
  display.setCursor(0, 0);
  display.print(channel);
  const char *status = (state == 1) ? "WiFi OK" : (state == 2) ? "WiFi..." : "Pripajam...";
  if (state == 3) status = "STOP";
  if (state == 4) status = "MUTE";
  int statusWidth = (int)strlen(status) * 6 - 1;
  display.setCursor(OLED_WIDTH - statusWidth, 0);
  display.print(status);
  display.drawFastHLine(0, 10, OLED_WIDTH, SSD1306_WHITE);

  // Stred displeja: názov aktuálnej stanice zo zoznamu stationName.
  oledDrawStation();

  // Spodný riadok: názov skladby, najviac 21 viditeľných znakov.
  display.drawFastHLine(0, 53, OLED_WIDTH, SSD1306_WHITE);
  char bottom[OLED_SMALL_CHARS + 1];
  bottom[0] = '\0'; // kým stanica nepošle názov skladby, riadok ostane prázdny
  if (titleLen > 0) {
    size_t n = titleLen - oledScrollPos;
    if (n > (size_t)OLED_SMALL_CHARS) n = OLED_SMALL_CHARS;
    memcpy(bottom, oledTitle + oledScrollPos, n);
    bottom[n] = '\0';
  }
  // v2.3.1: pri zastavenom streame sa namiesto názvu skladby zobrazí len
  // "Stream zastaveny" (predtým sa oba texty kreslili cez seba).
  if (userStopped) oledPrintCentered("Stream zastaveny", 56, 1);
  else oledPrintCentered(bottom, 56, 1);

  // v2.3: časovač v hornom riadku a stĺpec hlasitosti.
  drawRadioExtras(channel);

  uint32_t transferStart = millis();
  err = oledTransfer(); // prenos 1024 bajtov trvá pri 400 kHz asi 25 ms
  oledLastDuration = millis() - transferStart;
  if (err == 0) err = oledProbe(); // kontrola prítomnosti aj po prenose

  bool report = (oledShownStation != station || oledShownState != state ||
                 oledFailures != 0 || oledDrawCount == 0);
  oledShownStation = station;
  oledShownState = state;
  if (err != 0) {
    oledRecordFailure(err, "prenos obrazu");
    return;
  }
  oledFailures = 0;
  oledLastError = 0;
  oledLastDraw = millis();
  oledDirty = false;
  if (oledDrawCount == 0) report = true;
  oledDrawCount++;
  if (report) {
    Serial.printf("OLED prekresleny: %s, %s, stav %s, I2C OK, %lu ms\n",
                  channel, stationName[station], status, (unsigned long)oledLastDuration);
  }
}

// ---------------------------------------------------------------------------
//  Pomocné funkcie pre stanice
// ---------------------------------------------------------------------------
void loadStations() {
  bool custom = prefs.getBool("stcustom", false);
  for (int i = 0; i < maxStat; i++) {
    stationName[i] = stationNameBuf[i];
    host[i] = hostBuf[i];
    strlcpy(stationNameBuf[i], stationNameDefault[i], sizeof(stationNameBuf[i]));
    strlcpy(hostBuf[i], hostDefault[i], sizeof(hostBuf[i]));
    if (custom) {
      char key[8];
      snprintf(key, sizeof(key), "sn%d", i);
      String n = prefs.getString(key, "");
      snprintf(key, sizeof(key), "su%d", i);
      String u = prefs.getString(key, "");
      if (n.length() > 0 && u.length() > 0) {
        strlcpy(stationNameBuf[i], n.c_str(), sizeof(stationNameBuf[i]));
        strlcpy(hostBuf[i], u.c_str(), sizeof(hostBuf[i]));
      }
    }
  }
}

// ---------------------------------------------------------------------------
//  Uložené Wi-Fi siete v NVS (kľúče wn0..wn2, wp0..wp2)
// ---------------------------------------------------------------------------
void loadNetworks() {
  netCount = 0;
  for (int i = 0; i < MAX_NETS; i++) {
    char key[8];
    snprintf(key, sizeof(key), "wn%d", i);
    String s = prefs.getString(key, "");
    snprintf(key, sizeof(key), "wp%d", i);
    String p = prefs.getString(key, "");
    if (s.length() == 0) continue;
    strlcpy(netSsid[netCount], s.c_str(), sizeof(netSsid[0]));
    strlcpy(netPass[netCount], p.c_str(), sizeof(netPass[0]));
    netCount++;
  }
}

void saveNetworks() {
  for (int i = 0; i < MAX_NETS; i++) {
    char key[8];
    snprintf(key, sizeof(key), "wn%d", i);
    if (i < netCount) prefs.putString(key, netSsid[i]);
    else if (prefs.isKey(key)) prefs.remove(key);
    snprintf(key, sizeof(key), "wp%d", i);
    if (i < netCount) prefs.putString(key, netPass[i]);
    else if (prefs.isKey(key)) prefs.remove(key);
  }
}

// Uloží alebo aktualizuje sieť. Ak sú všetky 3 miesta obsadené, najstaršia sa vyhodí.
void rememberNetwork(const char *s, const char *p) {
  for (int i = 0; i < netCount; i++) {
    if (strcmp(netSsid[i], s) == 0) {
      strlcpy(netPass[i], p, sizeof(netPass[i]));
      saveNetworks();
      return;
    }
  }
  if (netCount >= MAX_NETS) {
    for (int i = 1; i < MAX_NETS; i++) {
      strcpy(netSsid[i - 1], netSsid[i]);
      strcpy(netPass[i - 1], netPass[i]);
    }
    netCount = MAX_NETS - 1;
  }
  strlcpy(netSsid[netCount], s, sizeof(netSsid[0]));
  strlcpy(netPass[netCount], p, sizeof(netPass[0]));
  netCount++;
  saveNetworks();
}

void forgetNetwork(int i) {
  if (i < 0 || i >= netCount) return;
  for (int k = i + 1; k < netCount; k++) {
    strcpy(netSsid[k - 1], netSsid[k]);
    strcpy(netPass[k - 1], netPass[k]);
  }
  netCount--;
  saveNetworks();
}

// Zoznam známych sietí: uložené siete + predvolená sieť z kódu (ak tam ešte nie je).
// v2.3.4: zástupná alebo prázdna predvolená sieť sa do zoznamu nepridá.
int knownNetworks(KnownNet *out) {
  int n = 0;
  for (int i = 0; i < netCount; i++) { out[n].ssid = netSsid[i]; out[n].pass = netPass[i]; n++; }
  if (!defaultNetworkConfigured()) return n;  // "SSID" alebo prázdny názov nie je známa sieť
  bool hasDefault = false;
  for (int i = 0; i < n; i++) if (strcmp(out[i].ssid, ssid) == 0) hasDefault = true;
  if (!hasDefault) { out[n].ssid = ssid; out[n].pass = password; n++; }
  return n;
}

// ---------------------------------------------------------------------------
//  Tlačidlá – neblokujúci debounce, krátke/dlhé stlačenie a opakovanie
// ---------------------------------------------------------------------------
void initButtons() {
  for (int i = 0; i < BTN_COUNT; i++) {
    pinMode(BTN_PINS[i], INPUT_PULLUP);
  }
  delay(5);
  for (int i = 0; i < BTN_COUNT; i++) {
    bool raw = digitalRead(BTN_PINS[i]);
    buttons[i].stable = raw;
    buttons[i].lastRaw = raw;
    buttons[i].changedAt = millis();
    buttons[i].pressedAt = 0;
    buttons[i].repeatAt = 0;
    buttons[i].longDone = false;
    buttons[i].armed = (raw == HIGH); // držané tlačidlo pri štarte nevyvolá udalosť
    btnEvents[i] = EV_NONE;
  }
}

void pollButtons() {
  uint32_t now = millis();
  for (int i = 0; i < BTN_COUNT; i++) {
    ButtonState &b = buttons[i];
    btnEvents[i] = EV_NONE;
    bool raw = digitalRead(BTN_PINS[i]);
    if (raw != b.lastRaw) { b.lastRaw = raw; b.changedAt = now; }
    if ((now - b.changedAt) >= DEBOUNCE_MS && raw != b.stable) {
      b.stable = raw;
      if (!b.armed) {
        if (b.stable == HIGH) b.armed = true;  // pustené, odteraz normálne
      } else if (b.stable == LOW) {            // stlačené
        b.pressedAt = now;
        b.repeatAt = now;
        b.longDone = false;
      } else if (!b.longDone) {                // pustené po krátkom stlačení
        btnEvents[i] = EV_SHORT;
      }
    }
    if (!b.armed || b.stable != LOW) continue;
    uint32_t held = now - b.pressedAt;
    if (i == BTN_VOLUP || i == BTN_VOLDN) {
      // Hlasitosť: prvá zmena hneď po stlačení, pri držaní opakovanie.
      if (!b.longDone) { b.longDone = true; b.repeatAt = now; btnEvents[i] = EV_SHORT; }
      else if (held >= 500 && (now - b.repeatAt) >= VOL_REPEAT_MS) { b.repeatAt = now; btnEvents[i] = EV_REPEAT; }
    } else if (!b.longDone && held >= LONG_PRESS_MS) {
      b.longDone = true;
      btnEvents[i] = EV_LONG;
    } else if (b.longDone && (i == BTN_BACK || i == BTN_NEXT) && setupActive &&
               held >= 600 && (now - b.repeatAt) >= 350) {
      // V nastavení sa pri držaní BACK/NEXT listuje ďalej.
      b.repeatAt = now;
      btnEvents[i] = EV_REPEAT;
    }
  }
}

// ---------------------------------------------------------------------------
//  Zvuk: účinná hlasitosť, zastavenie a spustenie streamu
// ---------------------------------------------------------------------------
void applyVolume() {
  uint8_t v = (muted || sleepExpired) ? 0 : volume;
  sendAudioControl(AUDIO_VOLUME, v);
}

void stopStreamByUser() {
  userStopped = true;
  portENTER_CRITICAL(&streamMux);
  needConnect = false;
  streamGeneration++;  // prípadné rozpracované pripojenie sa zahodí
  portEXIT_CRITICAL(&streamMux);
  sendAudioControl(AUDIO_STOP, 0);
  oledDirty = true;
  Serial.println("Stream zastaveny pouzivatelom.");
}

void startStreamByUser() {
  userStopped = false;
  requestStreamReconnect();
  lastStreamTry = 0;
  oledDirty = true;
  Serial.println("Stream znova spusteny.");
}

void changeVolume(int delta) {
  int v = (int)volume + delta;
  if (v < 0) v = 0;
  if (v > 21) v = 21;
  volume = (uint8_t)v;
  if (muted) muted = false;  // zmena hlasitosti zruší stlmenie
  applyVolume();
  volPendingSave = true;
  volChangedAt = millis();
  volOverlayUntil = millis() + VOL_OVERLAY_MS;
  oledDirty = true;
}

void cycleSleepTimer() {
  sleepIndex = (sleepIndex + 1) % 4;
  sleepEndsAt = millis() + (uint32_t)SLEEP_MINUTES[sleepIndex] * 60000UL;
  oledDirty = true;
  Serial.printf("Casovac vypnutia: %u min\n", (unsigned)SLEEP_MINUTES[sleepIndex]);
}

void oledSleepPower(bool sleep) {
  if (!oledReady || oledAsleep == sleep) return;
  uint8_t cmd[2] = {0x00, (uint8_t)(sleep ? SSD1306_DISPLAYOFF : SSD1306_DISPLAYON)};
  oledSend(cmd, 2);
  oledAsleep = sleep;
}

void expireSleepTimer() {
  sleepExpired = true;
  sleepIndex = 0;
  stopStreamByUser();
  muted = true;
  applyVolume();
  oledSleepPower(true);
  Serial.println("Casovac vypnutia vyprsal: stream zastaveny, zvuk stlmeny, displej zhasnuty.");
}

void wakeFromSleep() {
  sleepExpired = false;
  muted = false;
  oledSleepPower(false);
  applyVolume();
  startStreamByUser();
  Serial.println("Prebudenie po casovaci.");
}

// Obsluha tlačidiel počas hrania rádia.
void handleRadioButtons() {
  bool any = false;
  for (int i = 0; i < BTN_COUNT; i++) if (btnEvents[i] != EV_NONE) any = true;
  if (!any) return;
  if (sleepExpired) {  // prvé stlačenie po časovači iba prebudí rádio
    wakeFromSleep();
    return;
  }
  // GPIO33: krátko = ďalšia stanica, dlho (>= 1 s) = predchádzajúca (ako doteraz)
  if (btnEvents[BTN_NEXT] == EV_SHORT) selectStation(station + 1);
  if (btnEvents[BTN_NEXT] == EV_LONG) selectStation(station - 1);
  if (btnEvents[BTN_BACK] == EV_SHORT || btnEvents[BTN_BACK] == EV_LONG) selectStation(station - 1);
  if (btnEvents[BTN_PLAY] == EV_SHORT) {
    muted = !muted;
    applyVolume();
    volOverlayUntil = millis() + VOL_OVERLAY_MS;
    oledDirty = true;
    Serial.println(muted ? "Zvuk stlmeny." : "Zvuk obnoveny.");
  }
  if (btnEvents[BTN_PLAY] == EV_LONG) {
    if (userStopped) startStreamByUser();
    else stopStreamByUser();
  }
  if (btnEvents[BTN_VOLUP] == EV_SHORT || btnEvents[BTN_VOLUP] == EV_REPEAT) changeVolume(+1);
  if (btnEvents[BTN_VOLDN] == EV_SHORT || btnEvents[BTN_VOLDN] == EV_REPEAT) changeVolume(-1);
  if (btnEvents[BTN_PROG] == EV_SHORT) cycleSleepTimer();
}

// Uloženie hlasitosti a kontrola časovača (volané z loop()).
void handleVolumeAndSleep() {
  uint32_t now = millis();
  if (volPendingSave && (now - volChangedAt) >= VOL_SAVE_DELAY_MS) {
    volPendingSave = false;
    if (prefs.getUChar("volume", 255) != volume) prefs.putUChar("volume", volume);
  }
  if (volOverlayUntil && (int32_t)(now - volOverlayUntil) >= 0) {
    volOverlayUntil = 0;
    oledDirty = true;
  }
  if (sleepIndex != 0 && !sleepExpired && (int32_t)(now - sleepEndsAt) >= 0) expireSleepTimer();
  static uint8_t lastMinute = 255;
  if (sleepIndex != 0) {
    uint8_t m = (uint8_t)((sleepEndsAt - now + 59999) / 60000);
    if (m != lastMinute) { lastMinute = m; oledDirty = true; }
  }
}

// ---------------------------------------------------------------------------
//  Nastavenie Wi-Fi (v2.3)
//  Vstup: držanie GPIO33 pri zapnutí (asi 1 s), alebo sa do 20 s nepripojí
//  žiadna známa sieť. Ak nie je uložená žiadna sieť a v kóde je len zástupný
//  názov "SSID", rádio ide do nastavenia hneď (v2.3.4).
//  Počas nastavenia zvuková úloha nebeží.
// ---------------------------------------------------------------------------

void suShowMessage(const char *a, const char *b, uint32_t ms, SetupScreen next) {
  strlcpy(suMsg1, a, sizeof(suMsg1));
  strlcpy(suMsg2, b, sizeof(suMsg2));
  suMsgUntil = millis() + ms;
  suMsgNext = next;
  suScreen = SU_MSG;
  oledDirty = true;
}

void suStartScan() {
  // v2.3.2: počas pokusu o pripojenie (automatické pripojenie na uloženú
  // sieť) ESP32 sken odmietne a vráti WIFI_SCAN_FAILED -> prázdny zoznam.
  // Preto pred skenom zastavíme pripájanie a sken pri zlyhaní zopakujeme.
  WiFi.setAutoReconnect(false);
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.disconnect();
    delay(100);
  }
  WiFi.scanDelete();
  WiFi.scanNetworks(true, false);  // asynchrónny sken, skryté siete nezobrazujeme
  suScanRunning = true;
  suScanStart = millis();
  suScanRetries = 0;
  suScreen = SU_SCAN;
  oledDirty = true;
  Serial.println("Nastavenie: hladam Wi-Fi siete...");
}

// Výsledky skenu: bez duplicít, zoradené od najsilnejšieho signálu.
void suCollectScan(int n) {
  scanCount = 0;
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i);
    if (s.length() == 0) continue;
    int found = -1;
    for (int k = 0; k < scanCount; k++) if (s == scanList[k].ssid) found = k;
    if (found >= 0) {
      if (WiFi.RSSI(i) > scanList[found].rssi) scanList[found].rssi = WiFi.RSSI(i);
      continue;
    }
    if (scanCount >= MAX_SCAN) continue;
    strlcpy(scanList[scanCount].ssid, s.c_str(), sizeof(scanList[0].ssid));
    scanList[scanCount].rssi = (int8_t)WiFi.RSSI(i);
    scanList[scanCount].locked = (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
    scanCount++;
  }
  for (int a = 0; a < scanCount; a++)
    for (int b = a + 1; b < scanCount; b++)
      if (scanList[b].rssi > scanList[a].rssi) {
        ScanItem t = scanList[a]; scanList[a] = scanList[b]; scanList[b] = t;
      }
  WiFi.scanDelete();
  suSel = 0;
  suTop = 0;
  suScrollPos = 0;
  suScrollAt = millis();
  Serial.printf("Nastavenie: najdenych sieti: %d\n", scanCount);
}

// ---------------------------------------------------------------------------
//  Webový portál (mobil)
// ---------------------------------------------------------------------------
String htmlEscape(const String &in) {
  String o;
  o.reserve(in.length() + 8);
  for (size_t i = 0; i < in.length(); i++) {
    char c = in[i];
    if (c == '&') o += "&amp;";
    else if (c == '<') o += "&lt;";
    else if (c == '>') o += "&gt;";
    else if (c == '"') o += "&quot;";
    else if (c == '\'') o += "&#39;";
    else o += c;
  }
  return o;
}

// Stránka je malá, po slovensky a bez externých zdrojov (mobil nemusí mať internet).
void portalHandleRoot() {
  String h;
  h.reserve(6000);
  h += F("<!DOCTYPE html><html lang='sk'><head><meta charset='utf-8'>"
         "<meta name='viewport' content='width=device-width,initial-scale=1'>"
         "<title>Nastavenie rádia</title><style>body{font-family:sans-serif;margin:12px;max-width:520px}"
         "input,select{width:100%;padding:7px;margin:3px 0 8px;box-sizing:border-box;font-size:16px}"
         "button{padding:8px 14px;font-size:16px;margin:4px 4px 4px 0}fieldset{margin:12px 0}</style></head><body>"
         "<h2>ESP32 rádio – nastavenie</h2>");
  if (portalResult == 1) h += F("<p><b>Pripájam sa…</b> Obnov stránku o pár sekúnd.</p>");
  if (portalResult == 2) h += F("<p><b>Pripojené a uložené.</b> Rádio sa spúšťa, táto Wi-Fi sa vypne.</p>");
  if (portalResult == 3) h += F("<p><b>Pripojenie zlyhalo.</b> Skontroluj heslo a skús znova.</p>");

  h += F("<fieldset><legend>Pripojiť k Wi-Fi</legend><form method='POST' action='/connect'>"
         "Nájdené siete:<select onchange=\"document.getElementById('s').value=this.value\"><option value=''>-- vyber --</option>");
  for (int i = 0; i < scanCount; i++) {
    String e = htmlEscape(String(scanList[i].ssid));
    h += "<option value=\"" + e + "\">" + e + (scanList[i].locked ? " (heslo)" : " (otvorená)") +
         " " + String(scanList[i].rssi) + " dBm</option>";
  }
  h += F("</select>Názov siete (SSID):<input id='s' name='s' maxlength='32' autocapitalize='none' autocorrect='off' autocomplete='off' spellcheck='false' value='");
  h += htmlEscape(String(suSsid));
  h += F("' required>Heslo:<input name='p' maxlength='64' type='text' autocapitalize='none' autocorrect='off' autocomplete='off' spellcheck='false'>"
         "<button type='submit'>Pripojiť a uložiť</button></form></fieldset>");

  h += F("<fieldset><legend>Uložené siete</legend>");
  // v2.3.4: zástupnú sieť z kódu na portáli neukazujeme ako predvolenú.
  if (defaultNetworkConfigured()) h += "<p>Predvolená sieť z kódu: " + htmlEscape(String(ssid)) + "</p>";
  else h += F("<p>Predvolená sieť z kódu: nie je nastavená</p>");
  if (netCount == 0) h += F("<p>Žiadna ďalšia uložená sieť.</p>");
  for (int i = 0; i < netCount; i++) {
    h += "<form method='POST' action='/delete' style='margin:2px 0'>" + String(i + 1) + ". " +
         htmlEscape(String(netSsid[i])) + " <input type='hidden' name='i' value='" + String(i) +
         "'><button type='submit'>Zmazať</button></form>";
  }
  h += F("<p><small>Pamätá si najviac 3 siete, štvrtá nahradí najstaršiu.</small></p></fieldset>");

  h += F("<fieldset><legend>Stanice</legend><form method='POST' action='/stations'>");
  for (int i = 0; i < maxStat; i++) {
    h += String(i + 1) + ". <input name='n" + String(i) + "' maxlength='39' value=\"" +
         htmlEscape(String(stationName[i])) + "\"><input name='u" + String(i) + "' maxlength='127' value=\"" +
         htmlEscape(String(host[i])) + "\">";
  }
  h += F("<button type='submit'>Uložiť stanice</button></form>"
         "<form method='POST' action='/resetstations'><button type='submit'>Obnoviť pôvodné stanice</button></form></fieldset>");
  h += F("<p><a href='/scan'>Znova vyhľadať siete</a></p></body></html>");
  portalServer->send(200, "text/html; charset=utf-8", h);
}

void portalRedirect() {
  portalServer->sendHeader("Location", "http://192.168.4.1/", true);
  portalServer->send(302, "text/plain", "");
}

void portalHandleConnect() {
  String s = portalServer->arg("s");
  String p = portalServer->arg("p");
  s.trim();
  if (s.length() == 0 || s.length() > 32 || p.length() > 64) {
    portalServer->send(400, "text/html; charset=utf-8", "<meta charset='utf-8'>Neplatný názov siete alebo heslo. <a href='/'>Späť</a>");
    return;
  }
  strlcpy(portalSsid, s.c_str(), sizeof(portalSsid));
  strlcpy(portalPass, p.c_str(), sizeof(portalPass));
  portalResult = 1;
  portalRequest = 1;  // pripojenie vykoná hlavná slučka nastavenia
  portalRedirect();
}

void portalHandleDelete() {
  forgetNetwork(portalServer->arg("i").toInt());
  portalRedirect();
}

void portalHandleStations() {
  for (int i = 0; i < maxStat; i++) {
    String n = portalServer->arg("n" + String(i));
    String u = portalServer->arg("u" + String(i));
    n.trim(); u.trim();
    if (n.length() == 0 || !(u.startsWith("http://") || u.startsWith("https://"))) continue;
    char key[8];
    snprintf(key, sizeof(key), "sn%d", i);
    prefs.putString(key, n);
    snprintf(key, sizeof(key), "su%d", i);
    prefs.putString(key, u);
  }
  prefs.putBool("stcustom", true);
  loadStations();
  portalRedirect();
}

void portalHandleResetStations() {
  prefs.putBool("stcustom", false);
  loadStations();
  portalRedirect();
}

void portalHandleScan() {
  suStartScan();
  portalRedirect();
}

void startPortal() {
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_SSID);  // otvorená sieť bez hesla
  delay(100);
  if (!portalDns) portalDns = new DNSServer();
  if (!portalServer) portalServer = new WebServer(80);
  portalDns->setErrorReplyCode(DNSReplyCode::NoError);
  portalDns->start(53, "*", WiFi.softAPIP());
  portalServer->on("/", HTTP_GET, portalHandleRoot);
  portalServer->on("/connect", HTTP_POST, portalHandleConnect);
  portalServer->on("/delete", HTTP_POST, portalHandleDelete);
  portalServer->on("/stations", HTTP_POST, portalHandleStations);
  portalServer->on("/resetstations", HTTP_POST, portalHandleResetStations);
  portalServer->on("/scan", HTTP_GET, portalHandleScan);
  portalServer->onNotFound(portalRedirect);  // telefón sám otvorí prihlasovaciu stránku
  portalServer->begin();
  portalActive = true;
  portalResult = 0;

  // QR kód vo formáte Wi-Fi: telefón sa po naskenovaní pripojí k Radio-Setup.
  const char *qrText = "WIFI:S:Radio-Setup;T:nopass;;";
  suQrOk = qrcode_getBufferSize(3) <= sizeof(suQrBuf) &&
           qrcode_initText(&suQr, suQrBuf, 2, ECC_LOW, qrText) == 0;
  suScreen = SU_PHONE;
  oledDirty = true;
  Serial.printf("Portal spusteny: Wi-Fi %s, IP %s, QR %s\n", AP_SSID,
                WiFi.softAPIP().toString().c_str(), suQrOk ? "OK" : "chyba");
}

void stopPortal() {
  if (!portalActive) return;
  if (portalServer) { portalServer->stop(); delete portalServer; portalServer = nullptr; }
  if (portalDns) { portalDns->stop(); delete portalDns; portalDns = nullptr; }
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  portalActive = false;
  Serial.printf("Portal zastaveny, volna pamat %lu B\n", (unsigned long)ESP.getFreeHeap());
}

void portalLoop() {
  if (!portalActive) return;
  portalDns->processNextRequest();
  portalServer->handleClient();
}

// ---------------------------------------------------------------------------
//  Pripojenie k vybranej sieti
// ---------------------------------------------------------------------------
void suBeginConnect(const char *s, const char *p) {
  strlcpy(suSsid, s, sizeof(suSsid));
  strlcpy(suPass, p, sizeof(suPass));
  // v2.3.3: počas pripájania povolíme automatické opakovanie (pri AP+STA
  // režime prvý pokus často zlyhá pri prepnutí kanála).
  WiFi.setAutoReconnect(true);
  WiFi.disconnect();
  delay(100);
  WiFi.begin(suSsid, suPass);
  suConnectStart = millis();
  suRetried = false;
  suScreen = SU_CONNECT;
  oledDirty = true;
  // Heslo nevypisujeme, len jeho dĺžku - pomôže odhaliť veľké písmeno či medzeru z mobilu.
  Serial.printf("Nastavenie: pripajam sa k sieti %s (heslo %u znakov)\n", suSsid, (unsigned)strlen(suPass));
}

void suChooseNetwork(int idx) {
  strlcpy(suSsid, scanList[idx].ssid, sizeof(suSsid));
  suLocked = scanList[idx].locked;
  suPass[0] = '\0';
  // v2.3.3: ak je sieť už známa (z kódu alebo uložená), skúsime rovno jej heslo.
  KnownNet known[MAX_NETS + 1];
  int nk = knownNetworks(known);
  for (int k = 0; k < nk; k++) {
    if (strcmp(known[k].ssid, suSsid) == 0) {
      Serial.println("Nastavenie: siet je znama, skusam ulozene heslo");
      suKnownTry = true;
      suBeginConnect(suSsid, known[k].pass);
      return;
    }
  }
  suKnownTry = false;
  if (!suLocked) {
    suBeginConnect(suSsid, "");  // otvorená sieť nepotrebuje heslo
  } else {
    suScreen = SU_METHOD;
    oledDirty = true;
  }
}

void suFinish(bool connected) {
  stopPortal();
  setupConnected = connected;
  setupDone = true;
}

// Spracovanie tlačidiel a stavov nastavenia. Volá sa opakovane, kým nastavenie beží.
void setupStep() {
  pollButtons();
  portalLoop();
  uint32_t now = millis();
  bool back = btnEvents[BTN_BACK] == EV_SHORT || btnEvents[BTN_BACK] == EV_REPEAT;
  bool next = btnEvents[BTN_NEXT] == EV_SHORT || btnEvents[BTN_NEXT] == EV_REPEAT;
  int total = scanCount + 2;  // siete + "Znova hladat" + "Koniec"

  // Požiadavka z mobilu: pripojiť sa k zadanej sieti.
  if (portalRequest) {
    portalRequest = 0;
    suBeginConnect(portalSsid, portalPass);
  }

  switch (suScreen) {
    case SU_SCAN: {
      int n = WiFi.scanComplete();
      if (n >= 0) {
        suScanRunning = false;
        suScanRetries = 0;
        suCollectScan(n);
        if (!portalActive) suScreen = SU_LIST;
        else suScreen = SU_PHONE;  // sken vyžiadaný z portálu
        oledDirty = true;
      } else if (n == WIFI_SCAN_FAILED && suScanRetries < 5 && (now - suScanStart) < 15000) {
        // v2.3.2: sken zlyhal (napr. ESP ešte pripájalo) -> skúsime znova
        suScanRetries++;
        Serial.printf("Nastavenie: sken zlyhal, opakujem (%d/5)\n", suScanRetries);
        WiFi.disconnect();
        delay(200);
        WiFi.scanDelete();
        WiFi.scanNetworks(true, false);
      } else if (n == WIFI_SCAN_FAILED || (now - suScanStart) > 15000) {
        Serial.println("Nastavenie: sken sa nepodaril, zoznam je prazdny");
        suScanRunning = false;
        scanCount = 0;
        suScreen = portalActive ? SU_PHONE : SU_LIST;
        oledDirty = true;
      } else if ((now / 400) != ((now - 20) / 400)) {
        oledDirty = true;  // animácia bodiek
      }
      break;
    }
    case SU_LIST:
      if (next) suSel = (suSel + 1) % total;
      if (back) suSel = (suSel + total - 1) % total;
      if (next || back) {
        if (suSel < suTop) suTop = suSel;
        if (suSel >= suTop + 4) suTop = suSel - 3;
        suScrollPos = 0;
        suScrollAt = now;
        oledDirty = true;
      }
      if (btnEvents[BTN_PLAY] == EV_SHORT) {
        if (suSel < scanCount) suChooseNetwork(suSel);
        else if (suSel == scanCount) suStartScan();
        else suFinish(WiFi.status() == WL_CONNECTED);  // Koniec
      }
      // Posúvanie dlhého názvu vybranej siete.
      if (suSel < scanCount) {
        char tmp[40];
        oledToAscii(scanList[suSel].ssid, tmp, sizeof(tmp));
        if (strlen(tmp) > 15 && (now - suScrollAt) >= 350) {
          suScrollAt = now;
          suScrollPos++;
          if (suScrollPos > strlen(tmp) - 15 + 2) suScrollPos = 0;
          oledDirty = true;
        }
      }
      break;
    case SU_METHOD:
      if (btnEvents[BTN_PLAY] == EV_SHORT) startPortal();
      if (btnEvents[BTN_PROG] == EV_SHORT) {
        suPass[0] = '\0';
        keySet = 0;
        keyPos = 0;
        suScreen = SU_KEYS;
        oledDirty = true;
      }
      if (btnEvents[BTN_BACK] == EV_SHORT) { suScreen = SU_LIST; oledDirty = true; }
      break;
    case SU_PHONE:
      if (btnEvents[BTN_BACK] == EV_SHORT || btnEvents[BTN_BACK] == EV_LONG) {
        stopPortal();
        suScreen = SU_LIST;
        oledDirty = true;
      }
      break;
    case SU_KEYS: {
      int len = (int)strlen(KEY_SETS[keySet]);
      if (next) { keyPos = (keyPos + 1) % len; oledDirty = true; }
      if (back) { keyPos = (keyPos + len - 1) % len; oledDirty = true; }
      if (btnEvents[BTN_VOLUP] == EV_SHORT) { keySet = (keySet + 1) % 4; keyPos = 0; oledDirty = true; }
      if (btnEvents[BTN_VOLDN] == EV_SHORT) { keySet = (keySet + 3) % 4; keyPos = 0; oledDirty = true; }
      if (btnEvents[BTN_PLAY] == EV_SHORT) {
        size_t l = strlen(suPass);
        if (l < sizeof(suPass) - 1) { suPass[l] = KEY_SETS[keySet][keyPos]; suPass[l + 1] = '\0'; }
        oledDirty = true;
      }
      if (btnEvents[BTN_PLAY] == EV_LONG) suBeginConnect(suSsid, suPass);  // dlhé PLAY = potvrdiť
      if (btnEvents[BTN_PROG] == EV_SHORT) {
        size_t l = strlen(suPass);
        if (l > 0) suPass[l - 1] = '\0';  // zmazať posledný znak
        oledDirty = true;
      }
      if (btnEvents[BTN_PROG] == EV_LONG) { suScreen = SU_METHOD; oledDirty = true; }  // späť na výber spôsobu
      break;
    }
    case SU_CONNECT:
      if (WiFi.status() == WL_CONNECTED) {
        suKnownTry = false;
        rememberNetwork(suSsid, suPass);
        strlcpy(curSsid, suSsid, sizeof(curSsid));
        strlcpy(curPass, suPass, sizeof(curPass));
        portalResult = 2;
        Serial.println("Nastavenie: pripojene a ulozene.");
        suShowMessage("Pripojene!", "Ulozene do pamate", 2500, SU_LIST);
        suMsgNext = SU_LIST;
        setupConnected = true;
      } else if (!suRetried && (now - suConnectStart) > 7000) {
        // v2.3.3: druhý pokus v polovici času
        suRetried = true;
        Serial.printf("Nastavenie: stav %d, skusam znova\n", (int)WiFi.status());
        WiFi.disconnect();
        delay(100);
        WiFi.begin(suSsid, suPass);
      } else if ((now - suConnectStart) > SETUP_CONNECT_MS) {
        Serial.printf("Nastavenie: pripojenie zlyhalo (stav %d).\n", (int)WiFi.status());
        WiFi.disconnect();
        portalResult = 3;
        if (suKnownTry) {
          // uložené heslo nesedí -> používateľ zadá nové
          suKnownTry = false;
          suPass[0] = '\0';
          suShowMessage("Ulozene heslo", "nefunguje, zadaj", 2500, suLocked ? SU_METHOD : SU_LIST);
        } else {
          suShowMessage("Pripojenie zlyhalo", "Skontroluj heslo", 3000, portalActive ? SU_PHONE : SU_LIST);
        }
      } else if ((now / 400) != ((now - 20) / 400)) {
        oledDirty = true;
      }
      break;
    case SU_MSG:
      if ((int32_t)(now - suMsgUntil) >= 0 || btnEvents[BTN_PLAY] == EV_SHORT) {
        if (setupConnected && suMsgNext == SU_LIST && strcmp(suMsg1, "Pripojene!") == 0) {
          // Po úspechu necháme mobil ešte chvíľu zobraziť výsledok.
          if (portalActive) { uint32_t t = millis(); while (millis() - t < 1500) { portalLoop(); delay(5); } }
          suFinish(true);
        } else {
          suScreen = suMsgNext;
          oledDirty = true;
        }
      }
      break;
  }
  handleDisplay();
  delay(5);
}

void runSetupMode() {
  setupActive = true;
  setupDone = false;
  setupConnected = false;
  WiFi.mode(WIFI_STA);
  suStartScan();
  while (!setupDone) setupStep();
  WiFi.setAutoReconnect(true);  // v2.3.2: po nastavení opäť automatické pripájanie
  setupActive = false;
  oledDirty = true;
  oledShownStation = -1;
}

// ---------------------------------------------------------------------------
//  Pripojenie pri štarte: sken a pripojenie k najsilnejšej známej sieti
// ---------------------------------------------------------------------------
bool connectBestKnown(uint32_t budgetMs) {
  uint32_t t0 = millis();
  KnownNet known[MAX_NETS + 1];
  int nk = knownNetworks(known);
  // v2.3.4: bez uloženej aj bez skutočnej predvolenej siete nemá zmysel skenovať
  // ani čakať 20 s; volajúci hneď spustí nastavenie Wi-Fi.
  if (nk == 0) {
    Serial.println("Ziadna znama Wi-Fi siet (predvolena z kodu nie je nastavena).");
    return false;
  }

  int n = WiFi.scanNetworks(false, false);
  int order[MAX_NETS + 1];
  int rssi[MAX_NETS + 1];
  for (int k = 0; k < nk; k++) {
    order[k] = k;
    rssi[k] = -1000;  // nenájdená sieť
    for (int i = 0; i < n; i++) {
      if (WiFi.SSID(i) == known[k].ssid && WiFi.RSSI(i) > rssi[k]) rssi[k] = WiFi.RSSI(i);
    }
  }
  WiFi.scanDelete();
  for (int a = 0; a < nk; a++)
    for (int b = a + 1; b < nk; b++)
      if (rssi[order[b]] > rssi[order[a]]) { int t = order[a]; order[a] = order[b]; order[b] = t; }

  for (int a = 0; a < nk; a++) {
    int k = order[a];
    // Nájdené siete skúšame od najsilnejšej; nenájdené (napr. skryté) až nakoniec.
    if ((millis() - t0) >= budgetMs) break;
    Serial.printf("Skusam znamu siet %s (%d dBm)\n", known[k].ssid, rssi[k]);
    WiFi.disconnect();
    WiFi.begin(known[k].ssid, known[k].pass);
    uint32_t ts = millis();
    while (WiFi.status() != WL_CONNECTED && (millis() - ts) < 8000 && (millis() - t0) < budgetMs) {
      handleDisplay();
      delay(50);
    }
    if (WiFi.status() == WL_CONNECTED) {
      strlcpy(curSsid, known[k].ssid, sizeof(curSsid));
      strlcpy(curPass, known[k].pass, sizeof(curPass));
      Serial.printf("Pripojene k sieti %s, IP %s\n", curSsid, WiFi.localIP().toString().c_str());
      return true;
    }
  }
  return false;
}

// Pri štarte: ak je GPIO33 držané asi 1 s, vstúp do nastavenia.
bool setupRequestedAtBoot() {
  if (digitalRead(statPin) != LOW) return false;
  uint32_t t0 = millis();
  while (digitalRead(statPin) == LOW) {
    if (millis() - t0 >= SETUP_HOLD_MS) return true;
    delay(10);
  }
  return false;
}

// ---------------------------------------------------------------------------
//  Kreslenie obrazoviek v2.3
// ---------------------------------------------------------------------------
void oledPrintAt(int x, int y, const char *text) {
  display.setTextSize(1);
  display.setCursor(x, y);
  display.print(text);
}

// Ikona sily signálu: 4 stĺpiky.
void drawSignalBars(int x, int yBottom, int rssi) {
  int level = (rssi >= -55) ? 4 : (rssi >= -67) ? 3 : (rssi >= -78) ? 2 : 1;
  for (int i = 0; i < 4; i++) {
    int h = 2 + i * 2;
    if (i < level) display.fillRect(x + i * 3, yBottom - h, 2, h, SSD1306_WHITE);
    else display.drawRect(x + i * 3, yBottom - h, 2, h, SSD1306_WHITE);
  }
}

// Zámok pri zabezpečenej sieti.
void drawLock(int x, int y) {
  display.drawRect(x, y + 3, 7, 5, SSD1306_WHITE);
  display.drawRect(x + 2, y, 3, 4, SSD1306_WHITE);
}

// Malý symbol časovača (hodiny).
void drawClockIcon(int x, int y) {
  display.drawCircle(x + 3, y + 3, 3, SSD1306_WHITE);
  display.drawLine(x + 3, y + 3, x + 3, y + 1, SSD1306_WHITE);
  display.drawLine(x + 3, y + 3, x + 5, y + 3, SSD1306_WHITE);
}

void drawSetupScreen() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextWrap(false);
  display.setTextSize(1);
  char line[48];
  char ascii[40];

  switch (suScreen) {
    case SU_SCAN: {
      oledPrintCentered("Nastavenie WiFi", 0, 1);
      display.drawFastHLine(0, 10, OLED_WIDTH, SSD1306_WHITE);
      oledPrintCentered("Hladam siete", 26, 1);
      int dots = (millis() / 400) % 4;
      for (int i = 0; i < dots; i++) display.fillCircle(52 + i * 8, 44, 2, SSD1306_WHITE);
      break;
    }
    case SU_LIST: {
      snprintf(line, sizeof(line), "Vyber WiFi  %d/%d", suSel + 1, scanCount + 2);
      oledPrintAt(0, 0, line);
      display.drawFastHLine(0, 9, OLED_WIDTH, SSD1306_WHITE);
      int total = scanCount + 2;
      for (int row = 0; row < 4; row++) {
        int idx = suTop + row;
        if (idx >= total) break;
        int y = 12 + row * 13;
        bool sel = (idx == suSel);
        if (sel) display.fillRect(0, y - 1, OLED_WIDTH, 12, SSD1306_WHITE);
        display.setTextColor(sel ? SSD1306_BLACK : SSD1306_WHITE);
        if (idx < scanCount) {
          // ikony kreslíme farbou textu
          int rssi = scanList[idx].rssi;
          int level = (rssi >= -55) ? 4 : (rssi >= -67) ? 3 : (rssi >= -78) ? 2 : 1;
          uint16_t col = sel ? SSD1306_BLACK : SSD1306_WHITE;
          for (int i = 0; i < 4; i++) {
            int h = 2 + i * 2;
            if (i < level) display.fillRect(1 + i * 3, y + 9 - h, 2, h, col);
            else display.drawPixel(1 + i * 3, y + 8, col);
          }
          if (scanList[idx].locked) {
            display.drawRect(14, y + 4, 7, 5, col);
            display.drawRect(16, y + 1, 3, 4, col);
          }
          oledToAscii(scanList[idx].ssid, ascii, sizeof(ascii));
          size_t len = strlen(ascii);
          const char *show = ascii;
          if (sel && len > 17) {
            size_t p = suScrollPos;
            if (p > len - 17) p = len - 17;
            show = ascii + p;
          }
          display.setCursor(24, y + 1);
          char cut[18];
          strlcpy(cut, show, sizeof(cut));
          display.print(cut);
        } else {
          display.setCursor(24, y + 1);
          display.print(idx == scanCount ? "< Znova hladat >" : "< Koniec >");
        }
      }
      display.setTextColor(SSD1306_WHITE);
      break;
    }
    case SU_METHOD:
      oledPrintCentered("Zadanie hesla", 0, 1);
      display.drawFastHLine(0, 9, OLED_WIDTH, SSD1306_WHITE);
      oledToAscii(suSsid, ascii, sizeof(ascii));
      ascii[21] = '\0';
      oledPrintCentered(ascii, 12, 1);
      oledPrintAt(4, 27, "PLAY    = mobil (QR)");
      oledPrintAt(4, 38, "PROGRAM = tlacidla");
      oledPrintAt(4, 52, "BACK    = spat");
      break;
    case SU_PHONE: {
      if (suQrOk) {
        int scale = 2;
        int qsize = suQr.size * scale;
        int ox = 1, oy = (OLED_HEIGHT - qsize) / 2;
        // biele pozadie = svetlá plocha pre QR, tmavé moduly
        display.fillRect(ox, oy, qsize + 4, qsize + 4, SSD1306_WHITE);
        for (uint8_t y = 0; y < suQr.size; y++)
          for (uint8_t x = 0; x < suQr.size; x++)
            if (qrcode_getModule(&suQr, x, y))
              display.fillRect(ox + 2 + x * scale, oy + 2 + y * scale, scale, scale, SSD1306_BLACK);
      }
      oledPrintAt(58, 0, "Mobilom:");
      oledPrintAt(58, 12, "1. Naskenuj");
      oledPrintAt(58, 22, "QR alebo");
      oledPrintAt(58, 32, "Radio-Setup");
      oledPrintAt(58, 44, "2. Otvor");
      oledPrintAt(58, 54, "192.168.4.1");
      break;
    }
    case SU_KEYS: {
      snprintf(line, sizeof(line), "Heslo  sada %s  %u zn.", KEY_SET_NAMES[keySet], (unsigned)strlen(suPass));
      oledPrintAt(0, 0, line);
      display.drawFastHLine(0, 9, OLED_WIDTH, SSD1306_WHITE);
      // pás znakov: predchádzajúci, aktuálny (zvýraznený), nasledujúci
      const char *set = KEY_SETS[keySet];
      int len = (int)strlen(set);
      for (int d = -4; d <= 4; d++) {
        int p = (keyPos + d + len * 2) % len;
        char c[2] = {set[p], '\0'};
        int x = 64 + d * 14 - 3;
        if (d == 0) {
          display.fillRect(x - 4, 12, 15, 19, SSD1306_WHITE);
          display.setTextColor(SSD1306_BLACK);
        }
        display.setTextSize(2);
        display.setCursor(x, 14);
        display.print(c[0] == ' ' ? '_' : c[0]);
        display.setTextColor(SSD1306_WHITE);
      }
      display.setTextSize(1);
      // zadané heslo – posledných 21 znakov
      size_t l = strlen(suPass);
      const char *shown = (l > 21) ? suPass + (l - 21) : suPass;
      oledPrintAt(0, 34, shown);
      (void)l;
      oledPrintAt(0, 45, "VOL=sada   PLAY=znak");
      oledPrintAt(0, 55, "PROG zmaz, dlho=OK");
      break;
    }
    case SU_CONNECT: {
      oledPrintCentered("Pripajam sa", 0, 1);
      display.drawFastHLine(0, 10, OLED_WIDTH, SSD1306_WHITE);
      oledToAscii(suSsid, ascii, sizeof(ascii));
      ascii[21] = '\0';
      oledPrintCentered(ascii, 20, 1);
      uint32_t el = millis() - suConnectStart;
      int w = (int)((uint64_t)el * 120 / SETUP_CONNECT_MS);
      if (w > 120) w = 120;
      display.drawRect(4, 36, 120, 8, SSD1306_WHITE);
      display.fillRect(4, 36, w, 8, SSD1306_WHITE);
      int dots = (millis() / 400) % 4;
      for (int i = 0; i < dots; i++) display.fillCircle(52 + i * 8, 54, 2, SSD1306_WHITE);
      break;
    }
    case SU_MSG:
      oledPrintCentered(suMsg1, 18, 1);
      oledPrintCentered(suMsg2, 36, 1);
      break;
  }
}

// Doplnky na bežnej obrazovke rádia: časovač, STOP/MUTE, stĺpec hlasitosti.
void drawRadioExtras(const char *channel) {
  (void)channel;
  if (sleepIndex != 0) {
    uint32_t left = sleepEndsAt - millis();
    unsigned m = (unsigned)((left + 59999) / 60000);
    if ((int32_t)left < 0) m = 0;
    char t[8];
    snprintf(t, sizeof(t), "%u", m);
    drawClockIcon(38, 0);
    display.setTextSize(1);
    display.setCursor(47, 0);
    display.print(t);
  }
  if (volOverlayUntil) {
    display.fillRect(4, 12, 120, 52, SSD1306_BLACK);
    display.drawRect(4, 12, 120, 52, SSD1306_WHITE);
    char t[22];
    if (muted) snprintf(t, sizeof(t), "Zvuk stlmeny");
    else snprintf(t, sizeof(t), "Hlasitost %u/21", (unsigned)volume);
    oledPrintCentered(t, 20, 1);
    display.drawRect(14, 40, 100, 14, SSD1306_WHITE);
    int w = muted ? 0 : (int)volume * 96 / 21;
    if (w > 0) display.fillRect(16, 42, w, 10, SSD1306_WHITE);
  }
}


void selectStation(int s) {
  station = (s % maxStat + maxStat) % maxStat;
  userStopped = false;  // v2.3: zmena stanice znova spustí zastavený stream
  requestStreamReconnect(); // pôvodne: needConnect = true
  lastStreamTry = 0;  // pripoj hneď
  stationChangedAt = millis();
  pendingSave = true;
  Serial.printf("\n\nStanica CH%d %s\n", station, stationName[station]);
  // Nová stanica: zahodíme starý názov skladby a označíme displej na prekreslenie.
  portENTER_CRITICAL(&oledMux);
  oledTitleRaw[0] = '\0';
  oledTitlePending = true;
  portEXIT_CRITICAL(&oledMux);
  oledDirty = true;
}

void connectStream() {
  if (WiFi.status() != WL_CONNECTED) return;
  lastStreamTry = millis();
  Serial.printf("Pripájam CH%d %s\n", station, stationName[station]);
  // Pripojenie vykoná zvuková úloha; hlavná slučka naň nečaká.
  AudioCommand cmd = {};
  cmd.type = AUDIO_CONNECT;
  cmd.stationIndex = station;
  portENTER_CRITICAL(&streamMux);
  if (streamConnectPending) {
    portEXIT_CRITICAL(&streamMux);
    lastStreamTry = 0;
    return;
  }
  cmd.generation = streamGeneration;
  streamConnectPending = true;
  portEXIT_CRITICAL(&streamMux);

  oledDirty = true;
  if (!audioQueue || xQueueSend(audioQueue, &cmd, 0) != pdPASS) {
    portENTER_CRITICAL(&streamMux);
    streamConnectPending = false;
    needConnect = true;
    portEXIT_CRITICAL(&streamMux);
    Serial.println("Pripojenie streamu zlyhalo, skúsim znova");
  }
}

void handleButton() {
  uint32_t now = millis();
  bool raw = digitalRead(statPin);
  if (raw != btnLastRaw) {
    btnLastRaw = raw;
    btnChangedAt = now;
  }
  if ((now - btnChangedAt) >= DEBOUNCE_MS && raw != btnStable) {
    btnStable = raw;
    if (btnStable == LOW) {  // stlačené
      btnPressedAt = now;
      longDone = false;
    } else if (!longDone) {  // pustené po krátkom stlačení
      selectStation(station + 1);
    }
  }
  if (btnStable == LOW && !longDone && (now - btnPressedAt) >= LONG_PRESS_MS) {
    longDone = true;  // dlhé stlačenie – len raz
    selectStation(station - 1);
  }
}

void handleWifi() {
  if (WiFi.status() == WL_CONNECTED) { wifiFailCount = 0; return; }
  uint32_t now = millis();
  if (lastWifiTry == 0 || now - lastWifiTry >= WIFI_RETRY_MS) {
    lastWifiTry = now;
    //if (lastWifiTry == 0) lastWifiTry = 1;
    Serial.println("Wi-Fi odpojené, pripájam znova...");
    WiFi.disconnect();
    // v2.3: najprv skúsime poslednú sieť; po 3 neúspechoch ďalšiu známu sieť.
    KnownNet known[MAX_NETS + 1];
    int nk = knownNetworks(known);
    if (wifiFailCount >= 3 && nk > 1) {
      int idx = -1;
      for (int i = 0; i < nk; i++) if (strcmp(known[i].ssid, curSsid) == 0) idx = i;
      idx = (idx + 1) % nk;
      strlcpy(curSsid, known[idx].ssid, sizeof(curSsid));
      strlcpy(curPass, known[idx].pass, sizeof(curPass));
      wifiFailCount = 0;
    }
    if (wifiFailCount < 255) wifiFailCount++;
    // v2.3.4: bez známej siete sa nepokúšame pripojiť k zástupnému názvu z kódu.
    if (nk == 0 || curSsid[0] == '\0' || strcmp(curSsid, "SSID") == 0) return;
    WiFi.begin(curSsid, curPass);
    requestStreamReconnect();  // po návrate Wi-Fi obnov stream (needConnect = true)
  }
}

void setup() {
  Serial.begin(115200);
  Serial.printf("\nESP32 internetove radio %s - OLED SSD1306, samostatna audio uloha\n", FIRMWARE_VERSION);
  Serial.printf("PSRAM size: %u bytes\n", ESP.getPsramSize());
  Serial.printf("Free PSRAM: %u bytes\n", ESP.getFreePsram());
  if (psramFound()) {
    Serial.println("PSRAM OK");
  } else {
    Serial.println("PSRAM NOT DETECTED!");
    Serial.println("POZOR: PSRAM vypnuta - moze sekat!");
    // audio.setVolume(10);  // voliteľne znížiť (ak chceš)
  }

  pinMode(statPin, INPUT_PULLUP);
  initButtons();  // v2.3: všetkých 6 tlačidiel s interným pull-up

  prefs.begin("radio", false);
station = prefs.getInt("station", 0);  // štart na Slovak Radio
if (station < 0 || station >= maxStat) station = 0;  // v2.3: uložený index mimo rozsahu
  loadStations();                       // v2.3: stanice z NVS alebo predvolené
  loadNetworks();                       // v2.3: uložené Wi-Fi siete
  volume = prefs.getUChar("volume", VOLUME);
  if (volume > 21) volume = VOLUME;
  // v2.3.4: zástupnú sieť "SSID" si pri štarte nezapamätáme ako aktuálnu.
  if (defaultNetworkConfigured()) {
    strlcpy(curSsid, ssid, sizeof(curSsid));
    strlcpy(curPass, password, sizeof(curPass));
  } else {
    curSsid[0] = '\0';
    curPass[0] = '\0';
  }

  // Displej spustíme po obnovení stanice, aby hneď ukázal správny názov.
  initDisplay();
  handleDisplay();

  WiFi.disconnect();
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);  // stabilnejší stream
  WiFi.setAutoReconnect(true);
  // v2.3: nastavenie Wi-Fi pri držaní GPIO33, inak sken a najsilnejšia známa sieť.
  bool wantSetup = setupRequestedAtBoot();
  if (wantSetup) Serial.println("GPIO33 drzane pri zapnuti -> nastavenie Wi-Fi");
  bool connected = false;
  if (!wantSetup) connected = connectBestKnown(BOOT_CONNECT_MS);
  if (!connected) {
    if (!wantSetup) {
      KnownNet bootKnown[MAX_NETS + 1];
      if (knownNetworks(bootKnown) == 0) {
        // v2.3.4: prvé zapnutie bez uložených sietí a so zástupným SSID v kóde.
        Serial.println("Ziadna ulozena siet a predvolena siet z kodu nie je nastavena -> nastavenie Wi-Fi");
      } else {
        Serial.println("Ziadna znama siet sa nepripojila do 20 s -> nastavenie Wi-Fi");
      }
    }
    runSetupMode();  // zvuková úloha ešte nebeží
    if (!setupConnected && WiFi.status() != WL_CONNECTED) {
      // Používateľ zvolil Koniec bez pripojenia: rádio ďalej skúša známe siete.
      WiFi.mode(WIFI_STA);
    }
  }
  buttons[BTN_NEXT].armed = (digitalRead(statPin) == HIGH);
  lastWifiTry = millis();
  // Úvodné čakanie skončilo; ďalší stav displeja určí skutočný stav pripojenia.
  oledStarting = false;
  handleDisplay();

  audio.setPinout(I2S_BCLK, I2S_LRC, I2S_DOUT);
  //audio.setBufferSize(64 * 1024);   // menší buffer (64 KB namiesto ~700 KB)
  audio.setVolume(volume);  // v2.3: hlasitosť z NVS
  Serial.printf("Štart na CH%d %s\n", station, stationName[station]);
  // Audio je nastavené; odteraz ho obsluhuje samostatná úloha.
  startAudioTask();
}

// Diagnostika každých 10 sekúnd: pomáha odlíšiť problém displeja od problému zvuku.
void handleDebug() {
  static uint32_t lastDebug = 0;
  static uint32_t lastAudioCount = 0;
  uint32_t now = millis();
  if ((uint32_t)(now - lastDebug) < 10000) return;
  lastDebug = now;

  portENTER_CRITICAL(&streamMux);
  bool running = audioRunningCached;
  bool pending = streamConnectPending;
  bool need = needConnect;
  uint32_t count = audioLoopCount;
  portEXIT_CRITICAL(&streamMux);

  const char *stream = "zastaveny";
  if (WiFi.status() != WL_CONNECTED) stream = "bez WiFi";
  else if (pending && need) stream = "pripajanie";
  else if (need) stream = "caka na pripojenie";
  else if (running) stream = "pripojeny";

  Serial.printf("DEBUG %s | heap %lu B | OLED %s, chyby %u, I2C %u, prekreslenia %lu, prenos %lu ms | audio %s, cykly %lu | stream %s, %s | zasobnik audio %lu B\n",
                FIRMWARE_VERSION, (unsigned long)ESP.getFreeHeap(),
                oledReady ? "OK" : "VYPNUTY", (unsigned)oledFailures,
                (unsigned)oledLastError, (unsigned long)oledDrawCount,
                (unsigned long)oledLastDuration,
                running ? "bezi" : "stoji", (unsigned long)(count - lastAudioCount),
                stream, stationName[station],
                (unsigned long)(audioTaskHandle ? uxTaskGetStackHighWaterMark(audioTaskHandle) : 0));
  lastAudioCount = count;
}

void loop() {
  pollButtons();         // v2.3
  handleRadioButtons();  // v2.3
  handleWifi();

  portENTER_CRITICAL(&streamMux);
  bool reconnect = needConnect;
  bool running = audioRunningCached;
  bool connecting = streamConnectPending;
  portEXIT_CRITICAL(&streamMux);

  if (WiFi.status() == WL_CONNECTED) {
    // stream nebeží alebo ešte nebol pripojený -> skús znova s odstupom
    // Pôvodná podmienka (needConnect || !audio.isRunning()) používa stav zo zvukovej úlohy.
    if (!userStopped && !connecting && (reconnect || !running) && (lastStreamTry == 0 || millis() - lastStreamTry >= STREAM_RETRY_MS)) {
      connectStream();
    }
  }

  if (pendingSave && millis() - stationChangedAt >= SAVE_DELAY_MS) {
    pendingSave = false;
    if (prefs.getInt("station", -1) != station) prefs.putInt("station", station);
  }

  // audio.loop() teraz pravidelne volá samostatná zvuková úloha.
  if (audioFallback && audioQueue) audioService();

  handleVolumeAndSleep();  // v2.3

  // Displej obslúžime až po zvuku; prekreslí sa iba pri zmene.
  handleDisplay();
  handleDebug();
}

// optional
void audio_info(const char *info) {
  Serial.print("info        ");
  Serial.println(info);
}
void audio_id3data(const char *info) {  //id3 metadata
  Serial.print("id3data     ");
  Serial.println(info);
}
void audio_eof_mp3(const char *info) {  //end of file
  Serial.print("eof_mp3     ");
  Serial.println(info);
}
void audio_eof_stream(const char *info) {  // stream skončil -> pripoj znova
  // Najprv označíme koniec streamu; callback beží vo zvukovej úlohe.
  portENTER_CRITICAL(&streamMux);
  if (!userStopped) needConnect = true;  // v2.3: zastavený stream sa sám neobnoví
  audioEofDuringConnect = true;
  portEXIT_CRITICAL(&streamMux);
  Serial.print("eof_stream  ");
  Serial.println(info);
}
void audio_showstation(const char *info) {
  Serial.print("station     ");
  Serial.println(info);
}
void audio_showstreaminfo(const char *info) {
  Serial.print("streaminfo  ");
  Serial.println(info);
}
void audio_showstreamtitle(const char *info) {
  Serial.print("streamtitle ");
  Serial.println(info);
  // Callback iba skopíruje názov skladby do pevného bufferu.
  // Na displej sa nič neposiela, aby sa nezdržalo prehrávanie zvuku.
  // Názov uložíme aj pri dočasne vypnutom OLED, aby sa po obnovení zobrazil.
  {
    portENTER_CRITICAL(&oledMux);
    size_t i = 0;
    if (info) {
      while (i < sizeof(oledTitleRaw) - 1 && info[i] != '\0') {
        oledTitleRaw[i] = info[i];
        i++;
      }
    }
    // Ak sa názov nezmestil, odstránime prípadný neúplný posledný znak UTF-8.
    if (info && info[i] != '\0' && i > 0) {
      size_t start = i;
      while (start > 0 && (((uint8_t)info[start]) & 0xC0) == 0x80) start--;
      i = start;
    }
    oledTitleRaw[i] = '\0';
    oledTitlePending = true;
    portEXIT_CRITICAL(&oledMux);
  }
}
void audio_bitrate(const char *info) {
  Serial.print("bitrate     ");
  Serial.println(info);
}
void audio_commercial(const char *info) {  //duration in sec
  Serial.print("commercial  ");
  Serial.println(info);
}
void audio_icyurl(const char *info) {  //homepage
  Serial.print("icyurl      ");
  Serial.println(info);
}
void audio_lasthost(const char *info) {  //stream URL played
  Serial.print("lasthost    ");
  Serial.println(info);
}
void audio_eof_speech(const char *info) {
  Serial.print("eof_speech  ");
  Serial.println(info);
}
