#include "Arduino.h"
#include "WiFi.h"
#include "Audio.h"

// Digital I/O used
#define I2S_DOUT      25  // DIN connection
#define I2S_BCLK      27  // Bit clock
#define I2S_LRC       26  // Left Right Clock
#define statPin      33  // Zmena stanice
Audio audio;

String ssid =     "***REMOVED***";   //wifi name 
String password = "password";   //password

const int maxStat = 9;

String stationName[] = {"Radio FM", "Slovak Radio", "Radio Devin", "Radio Beat", "FunRadio", "Radio Klasika", "Radio Vlna", "Best FM", "FunRadio CS" };
                                               
char * host[maxStat] = {"http://live.slovakradio.sk:8000/FM_128.mp3", 
                        "http://live.slovakradio.sk:8000/Slovensko_128.mp3",
                        "http://live.slovakradio.sk:8000/Devin_128.mp3",
                        "https://n26a-eu.rcs.revma.com/3d47nqvb938uv?rj-ttl=5&rj-tok=AAABg8UrrQQAfR3Tx0aDbO3i-A",
                        "http://stream.funradio.sk:8000/fun128.mp3",
                        "http://live.slovakradio.sk:8000/Klasika_128.mp3",
                        "http://stream.radiovlna.sk:8000/vlna-hi.mp3",
                        "http://stream.bestfm.sk:80/128.mp3",
                        "http://stream.funradio.sk:8000/cs128.mp3"
                        };

int station = 0;
volatile int newstation = 1;

void setup() {
    Serial.begin(115200);
    WiFi.disconnect();
    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid.c_str(), password.c_str());
    while (WiFi.status() != WL_CONNECTED) delay(1500);
    audio.setPinout(I2S_BCLK, I2S_LRC, I2S_DOUT);
    audio.setVolume(15); // 0...21
    audio.connecttohost(host[newstation]);
    pinMode(statPin, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(statPin), chan, FALLING);
}

void loop()
{
    if(station != newstation)
    {
      station = newstation;
      audio.connecttohost(host[station]);
      Serial.println(" "); Serial.println(" ");
      Serial.print("Connecting to CH"); Serial.print(station);
      Serial.print(" "); Serial.println(stationName[station]);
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

IRAM_ATTR void chan()
{
  newstation++;
  if(newstation > maxStat-1) newstation = 0;
}
