#include <Arduino.h>

#if defined(ESP8266)
#include <ESP8266WiFi.h>
#elif defined(ESP32)
#include <NTPClient.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <WiFiClientSecure.h>
#include <time.h>
#endif

//wifi config
const char* WIFI_SSID = "LO";
const char* WIFI_PASSWORD = "12345678";
;

//MQTT config
const char* MQTT_SERVER = "0a86aefb63744587aebc5d21813ae25d.s1.eu.hivemq.cloud";
const uint16_t MQTT_PORT = 8883;  // TLS port

const char* MQTT_USER = "esp32_client";
const char* MQTT_PASS = "Esp32@2025!";

const char* TOPIC_STATUS = "esp32/status";
const char* TOPIC_LED = "esp32/led";
const char* TOPIC_RGB = "esp32/rgb";


// konfigurasi pin led
const int PIN_R = 2;
const int PIN_G = 25;
const int PIN_B = 26;

// PWM (LEDC) channel untuk tiap warna
const int CH_R = 0;
const int CH_G = 1;
const int CH_B = 2;

const int PWM_FREQ = 1000;
const int PWM_RES = 8;  // 8-bit, 0-255

// variabel global
WiFiClientSecure espClient;
PubSubClient client(espClient);

// ntp
WiFiUDP ntpUDP;
// offset wib = UTC+7
const long UTC_OFFSET = 7 * 3600;
const long NTP_INTERVAL = 60000;  // update tiap 60 detik
NTPClient timeClient(ntpUDP, "pool.ntp.org", UTC_OFFSET, NTP_INTERVAL);

int curR = 0;
int curG = 0;
int curB = 0;
bool rgbEnabled = true;

// Struktur sederhana untuk menyimpan schedule ON/OFF
bool scheduleOnSet = false;
bool scheduleOffSet = false;

uint8_t scheduleOnHour = 0;
uint8_t scheduleOnMin = 0;
uint8_t scheduleOnR = 0;
uint8_t scheduleOnG = 0;
uint8_t scheduleOnB = 0;

uint8_t scheduleOffHour = 0;
uint8_t scheduleOffMin = 0;
uint8_t scheduleOffR = 0;
uint8_t scheduleOffG = 0;
uint8_t scheduleOffB = 0;

// untuk deteksi perubahan menit
int lastMinuteChecked = -1;

// FUNGSI BANTU RGB
void applyRGB(int r, int g, int b) {
  curR = constrain(r, 0, 255);
  curG = constrain(g, 0, 255);
  curB = constrain(b, 0, 255);

  if (rgbEnabled) {
    ledcWrite(CH_R, curR);
    ledcWrite(CH_G, curG);
    ledcWrite(CH_B, curB);
  } else {
    ledcWrite(CH_R, 0);
    ledcWrite(CH_G, 0);
    ledcWrite(CH_B, 0);
  }
}

void rgbOn() {
  rgbEnabled = true;
  ledcWrite(CH_R, curR);
  ledcWrite(CH_G, curG);
  ledcWrite(CH_B, curB);
}

void rgbOff() {
  rgbEnabled = false;
  ledcWrite(CH_R, 0);
  ledcWrite(CH_G, 0);
  ledcWrite(CH_B, 0);
}


// parse pesan RGB
void handleRGBMessage(const String& msg) {
  if (msg == "RGBON") {
    rgbOn();
    client.publish(TOPIC_STATUS, "RGBON diterima");
    return;
  }
  if (msg == "RGBOFF") {
    rgbOff();
    client.publish(TOPIC_STATUS, "RGBOFF diterima");
    return;
  }

  if (msg.startsWith("RGB,")) {
    int firstComma = msg.indexOf(',');
    int secondComma = msg.indexOf(',', firstComma + 1);
    int thirdComma = msg.indexOf(',', secondComma + 1);
    if (firstComma < 0 || secondComma < 0 || thirdComma < 0) {
      client.publish(TOPIC_STATUS, "Format RGB tidak valid");
      return;
    }

    String sr = msg.substring(firstComma + 1, secondComma);
    String sg = msg.substring(secondComma + 1, thirdComma);
    String sb = msg.substring(thirdComma + 1);

    int r = sr.toInt();
    int g = sg.toInt();
    int b = sb.toInt();

    applyRGB(r, g, b);

    String info = "RGB set ke ";
    info += r;
    info += ",";
    info += g;
    info += ",";
    info += b;
    client.publish(TOPIC_STATUS, info.c_str());
  }
}

/*
parse pesan schedule
Format dari web:
*/
void handleScheduleMessage(const String& msg) {
  if (!msg.startsWith("SCHEDULE,")) {
    return;
  }

  // SCHEDULE,TYPE,HH,MM,R,G,B
  int c1 = msg.indexOf(',');          // setelah SCHEDULE
  int c2 = msg.indexOf(',', c1 + 1);  // setelah TYPE
  int c3 = msg.indexOf(',', c2 + 1);  // setelah HH
  int c4 = msg.indexOf(',', c3 + 1);  // setelah MM
  int c5 = msg.indexOf(',', c4 + 1);  // setelah R
  int c6 = msg.indexOf(',', c5 + 1);  // setelah G

  if (c1 < 0 || c2 < 0 || c3 < 0 || c4 < 0 || c5 < 0 || c6 < 0) {
    client.publish(TOPIC_STATUS, "Format SCHEDULE tidak valid");
    return;
  }

  String type = msg.substring(c1 + 1, c2);  // ON / OFF
  String sh = msg.substring(c2 + 1, c3);    // HH
  String sm = msg.substring(c3 + 1, c4);    // MM
  String sr = msg.substring(c4 + 1, c5);    // R
  String sg = msg.substring(c5 + 1, c6);    // G
  String sb = msg.substring(c6 + 1);        // B

  int hour = sh.toInt();
  int min = sm.toInt();
  int r = sr.toInt();
  int g = sg.toInt();
  int b = sb.toInt();

  // batasi nilai agar aman
  hour = constrain(hour, 0, 23);
  min = constrain(min, 0, 59);
  r = constrain(r, 0, 255);
  g = constrain(g, 0, 255);
  b = constrain(b, 0, 255);

  if (type == "ON") {
    scheduleOnSet = true;
    scheduleOnHour = hour;
    scheduleOnMin = min;
    scheduleOnR = r;
    scheduleOnG = g;
    scheduleOnB = b;
  } else if (type == "OFF") {
    scheduleOffSet = true;
    scheduleOffHour = hour;
    scheduleOffMin = min;
    scheduleOffR = r;
    scheduleOffG = g;
    scheduleOffB = b;
  } else {
    client.publish(TOPIC_STATUS, "Tipe SCHEDULE tidak dikenal");
    return;
  }

  String info = "Schedule ";
  info += type;
  info += " ";
  info += hour;
  info += ":";
  if (min < 10) info += "0";
  info += min;
  info += " RGB=";
  info += r;
  info += ",";
  info += g;
  info += ",";
  info += b;

  client.publish(TOPIC_STATUS, info.c_str());
}

// callback MQTT
void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String t = String(topic);
  String msg;

  for (unsigned int i = 0; i < length; i++) {
    msg += (char)payload[i];
  }

  Serial.print("Pesan masuk [");
  Serial.print(t);
  Serial.print("]: ");
  Serial.println(msg);

  if (t == TOPIC_RGB) {
    handleRGBMessage(msg);
  } else if (t == TOPIC_LED) {
    handleScheduleMessage(msg);
  }
}

// setup wifi
void setupWiFi() {
  Serial.print("Menghubungkan ke WiFi: ");
  Serial.println(WIFI_SSID);

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println("");
  Serial.print("WiFi terhubung. IP: ");
  Serial.println(WiFi.localIP());
}

// koneksi MQTT
void reconnectMQTT() {
  while (!client.connected()) {
    Serial.print("Menghubungkan MQTT... ");
    String clientId = "esp32-";
    clientId += String(random(0xffff), HEX);
    if (client.connect(clientId.c_str(), MQTT_USER, MQTT_PASS)) {
      Serial.println("terhubung");

      client.subscribe(TOPIC_RGB);
      client.subscribe(TOPIC_LED);

      client.publish(TOPIC_STATUS, "ESP32 online");
    } else {
      Serial.print("gagal, rc=");
      Serial.print(client.state());
      Serial.println(" coba lagi dalam 5 detik");
      delay(5000);
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  // Setup pin PWM RGB
  ledcSetup(CH_R, PWM_FREQ, PWM_RES);
  ledcSetup(CH_G, PWM_FREQ, PWM_RES);
  ledcSetup(CH_B, PWM_FREQ, PWM_RES);

  ledcAttachPin(PIN_R, CH_R);
  ledcAttachPin(PIN_G, CH_G);
  ledcAttachPin(PIN_B, CH_B);

  applyRGB(0, 0, 0);

  setupWiFi();

  espClient.setInsecure();

  client.setServer(MQTT_SERVER, MQTT_PORT);
  client.setCallback(mqttCallback);

  // ntp
  timeClient.begin();
  timeClient.update();
  lastMinuteChecked = timeClient.getMinutes();
}


void loop() {
  if (!client.connected()) {
    reconnectMQTT();
  }
  client.loop();

  timeClient.update();
  int nowHour = timeClient.getHours();
  int nowMinute = timeClient.getMinutes();

  // cek hanya ketika menit berubah supaya tidak eksekusi berulang
  if (nowMinute != lastMinuteChecked) {
    lastMinuteChecked = nowMinute;
    char buf[32];
    sprintf(buf, "Time %02d:%02d", nowHour, nowMinute);
    client.publish(TOPIC_STATUS, buf);

    if (scheduleOnSet && nowHour == scheduleOnHour && nowMinute == scheduleOnMin) {

      applyRGB(scheduleOnR, scheduleOnG, scheduleOnB);
      rgbOn();
      client.publish(TOPIC_STATUS, "Schedule ON dieksekusi");
    }

    if (scheduleOffSet && nowHour == scheduleOffHour && nowMinute == scheduleOffMin) {

      rgbOff();
      client.publish(TOPIC_STATUS, "Schedule OFF dieksekusi");
    }
  }


  delay(50);
}