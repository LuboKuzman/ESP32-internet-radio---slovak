// ============================================================================
//  ESP32 internetové rádio – vylepšená verzia (bez displeja, 1 tlačidlo)
//  Knižnica: schreibfaul1/ESP32-audioI2S (Audio.h, verzia z 02/2022)
//  Hardvér (NEZMENENÝ oproti pôvodnej, roky funkčnej verzii):
//    I2S DAC: DOUT=GPIO25, BCLK=GPIO27, LRC(WS)=GPIO26
//    Tlačidlo zmeny stanice: GPIO33 -> GND, interný pull-up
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

// Digital I/O used (pôvodné piny – nemeniť)
#define I2S_DOUT      25  // DIN connection
#define I2S_BCLK      27  // Bit clock
#define I2S_LRC       26  // Left Right Clock
#define statPin      33  // Zmena stanice

Audio audio;
Preferences prefs;

// Sem doplň svoje Wi-Fi údaje
const char *ssid     = "VASE_WIFI_SSID";
const char *password = "VASE_WIFI_HESLO";

const int maxStat = 9;

const char *stationName[maxStat] = {"Radio FM", "Slovak Radio", "Radio Devin", "Radio Beat", "FunRadio", "Radio Klasika", "Radio Vlna", "Best FM", "FunRadio CS" };

const char *host[maxStat] = {"http://live.slovakradio.sk:8000/FM_256.mp3",        // Rádio_FM: MP3 256 kbps
                             "http://live.slovakradio.sk:8000/Slovensko_256.mp3", // Rádio Slovensko: MP3 256 kbps
                             "http://live.slovakradio.sk:8000/Devin_256.mp3",     // Rádio Devín: MP3 256 kbps
                             "http://icecast2.play.cz/radiobeat128.mp3",          // Rádio Beat CZ: MP3 128 kbps (trvalé, bez tokenu; AAC verzia je HE-AAC – nevhodná)
                             "http://stream.funradio.sk:8000/fun192.mp3",         // Fun Rádio: MP3 192 kbps
                             "http://live.slovakradio.sk:8000/Klasika_256.mp3",   // Rádio Klasika: MP3 256 kbps
                             "http://stream.radiovlna.sk:8000/vlna-hi.mp3",       // Rádio Vlna: MP3 128 kbps (vyšší neexistuje)
                             "http://stream3.bestfm.sk:8000/128.mp3",             // Best FM: MP3 128 kbps (nová adresa; 160.aac je HE-AAC – nevhodná)
                             "http://stream.funradio.sk:8000/cs128.mp3"           // Fun Rádio CS: MP3 128 kbps (vyšší neexistuje)
                            };

// --- nastavenia ---
const uint8_t  VOLUME            = 15;     // 0...21
const uint32_t DEBOUNCE_MS       = 45;     // filtrovanie zákmitov tlačidla
const uint32_t LONG_PRESS_MS     = 1000;   // dlhé stlačenie = predchádzajúca stanica
const uint32_t SAVE_DELAY_MS     = 5000;   // stanica sa uloží až po 5 s (šetrí flash)
const uint32_t WIFI_RETRY_MS     = 10000;  // interval opätovného pripojenia Wi-Fi
const uint32_t STREAM_RETRY_MS   = 5000;   // interval opätovného pripojenia streamu

int station = 0;                 // aktuálne hraná stanica
bool needConnect = true;         // treba (znovu) pripojiť stream
uint32_t lastStreamTry = 0;
uint32_t lastWifiTry = 0;
uint32_t stationChangedAt = 0;
bool pendingSave = false;

// stav tlačidla
bool btnStable = HIGH;           // ustálený stav (HIGH = pustené)
bool btnLastRaw = HIGH;
uint32_t btnChangedAt = 0;
uint32_t btnPressedAt = 0;
bool longDone = false;

void selectStation(int s) {
  station = (s % maxStat + maxStat) % maxStat;
  needConnect = true;
  lastStreamTry = 0;             // pripoj hneď
  stationChangedAt = millis();
  pendingSave = true;
  Serial.printf("\n\nStanica CH%d %s\n", station, stationName[station]);
}

void connectStream() {
  if (WiFi.status() != WL_CONNECTED) return;
  lastStreamTry = millis();
  Serial.printf("Pripájam CH%d %s\n", station, stationName[station]);
  if (audio.connecttohost(host[station])) needConnect = false;
  else Serial.println("Pripojenie streamu zlyhalo, skúsim znova");
}

void handleButton() {
  uint32_t now = millis();
  bool raw = digitalRead(statPin);
  if (raw != btnLastRaw) { btnLastRaw = raw; btnChangedAt = now; }
  if ((now - btnChangedAt) >= DEBOUNCE_MS && raw != btnStable) {
    btnStable = raw;
    if (btnStable == LOW) {                 // stlačené
      btnPressedAt = now;
      longDone = false;
    } else if (!longDone) {                 // pustené po krátkom stlačení
      selectStation(station + 1);
    }
  }
  if (btnStable == LOW && !longDone && (now - btnPressedAt) >= LONG_PRESS_MS) {
    longDone = true;                        // dlhé stlačenie – len raz
    selectStation(station - 1);
  }
}

void handleWifi() {
  if (WiFi.status() == WL_CONNECTED) return;
  uint32_t now = millis();
  if (lastWifiTry == 0 || now - lastWifiTry >= WIFI_RETRY_MS) {
    lastWifiTry = now;
    if (lastWifiTry == 0) lastWifiTry = 1;
    Serial.println("Wi-Fi odpojené, pripájam znova...");
    WiFi.disconnect();
    WiFi.begin(ssid, password);
    needConnect = true;                     // po návrate Wi-Fi obnov stream
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(statPin, INPUT_PULLUP);

  prefs.begin("radio", false);
  station = prefs.getInt("station", 1);     // pôvodne sa štartovalo na CH1
  if (station < 0 || station >= maxStat) station = 1;

  WiFi.disconnect();
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);                     // stabilnejší stream
  WiFi.setAutoReconnect(true);
  WiFi.begin(ssid, password);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) delay(250);
  lastWifiTry = millis();

  audio.setPinout(I2S_BCLK, I2S_LRC, I2S_DOUT);
  audio.setVolume(VOLUME);
  Serial.printf("Štart na CH%d %s\n", station, stationName[station]);
}

void loop() {
  handleButton();
  handleWifi();

  if (WiFi.status() == WL_CONNECTED) {
    // stream nebeží alebo ešte nebol pripojený -> skús znova s odstupom
    if ((needConnect || !audio.isRunning()) &&
        (lastStreamTry == 0 || millis() - lastStreamTry >= STREAM_RETRY_MS)) {
      connectStream();
    }
  }

  if (pendingSave && millis() - stationChangedAt >= SAVE_DELAY_MS) {
    pendingSave = false;
    if (prefs.getInt("station", -1) != station) prefs.putInt("station", station);
  }

  audio.loop();
}

// optional
void audio_info(const char *info){
    Serial.print("info        "); Serial.println(info);
}
void audio_id3data(const char *info){  //id3 metadata
    Serial.print("id3data     ");Serial.println(info);
}
void audio_eof_mp3(const char *info){  //end of file
    Serial.print("eof_mp3     ");Serial.println(info);
}
void audio_eof_stream(const char *info){  // stream skončil -> pripoj znova
    Serial.print("eof_stream  ");Serial.println(info);
    needConnect = true;
}
void audio_showstation(const char *info){
    Serial.print("station     ");Serial.println(info);
}
void audio_showstreaminfo(const char *info){
    Serial.print("streaminfo  ");Serial.println(info);
}
void audio_showstreamtitle(const char *info){
    Serial.print("streamtitle ");Serial.println(info);
}
void audio_bitrate(const char *info){
    Serial.print("bitrate     ");Serial.println(info);
}
void audio_commercial(const char *info){  //duration in sec
    Serial.print("commercial  ");Serial.println(info);
}
void audio_icyurl(const char *info){  //homepage
    Serial.print("icyurl      ");Serial.println(info);
}
void audio_lasthost(const char *info){  //stream URL played
    Serial.print("lasthost    ");Serial.println(info);
}
void audio_eof_speech(const char *info){
    Serial.print("eof_speech  ");Serial.println(info);
}
