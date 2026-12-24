/*
 * classroom-wol-board.ino
 * 教室 Wake-on-LAN 看板 — ESP32 韌體 (MIT)
 * 功能: 按鈕/MQTT 觸發, 對教室電腦清單逐台送 UDP 魔術封包(埠9),
 *       分批喚醒避免同時開機湧浪, LED 顯示進度, 序列埠新增 MAC
 * 前提: 目標電腦 BIOS/網卡啟用 WoL, 與 ESP32 同一廣播網域(VLAN 注意)
 * 指令: wake 全部喚醒, wake=3 喚醒第3台, list 列清單
 * MQTT: 訂閱 classroom/wol/cmd, 發布 classroom/wol/status
 * 安全: 真實 MAC/IP 清單放 devices_local.h, 勿 commit 到公開 repo。
 */
#include <WiFi.h>
#include <WiFiUdp.h>
#include <PubSubClient.h>

const char* WIFI_SSID = "YOUR_SSID";
const char* WIFI_PASS = "YOUR_PASSWORD";
const char* MQTT_HOST = "192.168.1.10";
IPAddress BROADCAST(192, 168, 1, 255); // 依教室網段調整
#define PIN_BUTTON 26
#define PIN_LED 25

struct Device { const char* name; uint8_t mac[6]; };
Device devices[] = { // 範例, 請改為教室清單
  {"PC-01", {0x00,0x11,0x22,0x33,0x44,0x01}},
  {"PC-02", {0x00,0x11,0x22,0x33,0x44,0x02}},
  {"Teacher", {0x00,0x11,0x22,0x33,0x44,0x03}},
};
const int DEVICE_COUNT = sizeof(devices) / sizeof(devices[0]);
WiFiUDP udp; WiFiClient net; PubSubClient mqtt(net);
bool lastButton = HIGH;

bool sendMagicPacket(const Device& d) {
  uint8_t pkt[102];
  memset(pkt, 0xFF, 6);                       // 6 bytes 0xFF
  for (int i = 0; i < 16; i++) memcpy(pkt + 6 + i*6, d.mac, 6); // MAC x16
  udp.beginPacket(BROADCAST, 9);
  udp.write(pkt, sizeof(pkt));
  return udp.endPacket() == 1;
}
void wakeOne(int idx) {
  if (idx < 0 || idx >= DEVICE_COUNT) return;
  bool ok = sendMagicPacket(devices[idx]);
  Serial.printf("WoL %s -> %s\n", devices[idx].name, ok ? "sent" : "FAIL");
  if (mqtt.connected()) {
    char m[96]; snprintf(m, sizeof(m), "{\"device\":\"%s\",\"sent\":%s}",
                         devices[idx].name, ok ? "true" : "false");
    mqtt.publish("classroom/wol/status", m);
  }
}
void wakeAll() {
  for (int i = 0; i < DEVICE_COUNT; i++) {
    digitalWrite(PIN_LED, HIGH); wakeOne(i); digitalWrite(PIN_LED, LOW);
    delay(2000); // 分批開機, 避免電源湧浪與交換器廣播風暴
  }
}
void handleCmd(String s) {
  s.trim();
  if (s == "wake") wakeAll();
  else if (s.startsWith("wake=")) wakeOne(s.substring(5).toInt() - 1);
  else if (s == "list") for (int i=0;i<DEVICE_COUNT;i++)
    Serial.printf("%d %s %02X:%02X:%02X:%02X:%02X:%02X\n", i+1, devices[i].name,
      devices[i].mac[0],devices[i].mac[1],devices[i].mac[2],
      devices[i].mac[3],devices[i].mac[4],devices[i].mac[5]);
}
void onMqtt(char* t, byte* p, unsigned int n) {
  String s; for (unsigned int i=0;i<n;i++) s += (char)p[i]; handleCmd(s);
}
void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUTTON, INPUT_PULLUP); pinMode(PIN_LED, OUTPUT);
  WiFi.mode(WIFI_STA); WiFi.begin(WIFI_SSID, WIFI_PASS);
  while (WiFi.status() != WL_CONNECTED) delay(250);
  Serial.print("IP "); Serial.println(WiFi.localIP());
  udp.begin(9); mqtt.setServer(MQTT_HOST, 1883); mqtt.setCallback(onMqtt);
}
void loop() {
  if (!mqtt.connected() && mqtt.connect("classroom-wol"))
    mqtt.subscribe("classroom/wol/cmd");
  mqtt.loop();
  bool b = digitalRead(PIN_BUTTON);
  if (lastButton == HIGH && b == LOW) wakeAll(); // 按鈕下降緣
  lastButton = b;
  if (Serial.available()) handleCmd(Serial.readStringUntil('\n'));
}
