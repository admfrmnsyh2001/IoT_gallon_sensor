#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <SPIFFS.h>
#include <ArduinoJson.h>
#include <WiFiClientSecure.h>
#include "time.h"

// ── Konstanta ────────────────────────────────────────────────
const char* DEVICE_ID           = "GLN001";
const uint8_t SENSOR_PIN        = 18;
const char* NTP_SERVER          = "id.pool.ntp.org";
const long  GMT_OFFSET_SEC      = 25200;  // WIB = GMT+7
const int   DAYLIGHT_OFFSET_SEC = 0;

const char* AP_SSID             = "GLN001";
const char* AP_PASSWORD         = "12345678";

// ── Tipe Data Konfigurasi ───────────────────────────────────
struct DeviceConfig {
  String ssid;
  String password;
  String serverBaseUrl;
  String apiKey;
  String pathEmpty;
  String pathFilled;
  String pathHeartbeat;
  String adminPassword = "Password1";          // Default langsung di struct
  int    heartbeatIntervalSec = 60;
};

// ── Variabel Global ─────────────────────────────────────────
WebServer server(80);
DeviceConfig config;

bool isAuthenticated    = false;
bool lastSensorState    = HIGH;
unsigned long lastHeartbeat = 0;
unsigned long lastConnCheck = 0;

// ── Fungsi Waktu ────────────────────────────────────────────
bool getFormattedTime(char* buffer, size_t size) {
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo)) return false;
  strftime(buffer, size, "%Y-%m-%d %H:%M:%S", &timeinfo);
  return true;
}

// ── Konfigurasi ─────────────────────────────────────────────
void loadConfig() {
  if (!SPIFFS.exists("/config.json")) {
    Serial.println("[CONFIG] config.json tidak ditemukan → pakai default semua");
    return;
  }

  File file = SPIFFS.open("/config.json", "r");
  if (!file) {
    Serial.println("[CONFIG] Gagal membuka config.json → pakai default");
    return;
  }

  StaticJsonDocument<1024> doc;
  DeserializationError error = deserializeJson(doc, file);
  file.close();

  if (error) {
    Serial.print("[CONFIG] JSON parse error: ");
    Serial.println(error.c_str());
    Serial.println("→ pakai default password");
    return;
  }

  config.ssid                 = doc["ssid"] | "";
  config.password             = doc["pass"] | "";
  config.serverBaseUrl        = doc["server_ip"] | "";
  config.apiKey               = doc["d_key"] | "";
  config.pathEmpty            = doc["p_empty"]  | "/api/galon/kosong";
  config.pathFilled           = doc["p_filled"] | "/api/galon/isi";
  config.pathHeartbeat        = doc["p_breath"] | "/api/breathing";
  config.adminPassword        = doc["admin_p"]  | config.adminPassword;
  config.heartbeatIntervalSec = doc["b_int"] | 60;

  if (config.adminPassword.isEmpty()) {
    config.adminPassword = "Password1";
    Serial.println("[ADMIN] Password kosong setelah load → direset ke 'Password1'");
  }

  Serial.print("[CONFIG] Admin password setelah load: '");
  Serial.print(config.adminPassword);
  Serial.println("'");
}

void saveConfig() {
  StaticJsonDocument<1024> doc;
  doc["ssid"]      = config.ssid;
  doc["pass"]      = config.password;
  doc["server_ip"] = config.serverBaseUrl;
  doc["d_key"]     = config.apiKey;
  doc["p_empty"]   = config.pathEmpty;
  doc["p_filled"]  = config.pathFilled;
  doc["p_breath"]  = config.pathHeartbeat;
  doc["b_int"]     = config.heartbeatIntervalSec;
  doc["admin_p"]   = config.adminPassword;

  File file = SPIFFS.open("/config.json", "w");
  if (file) {
    serializeJson(doc, file);
    file.close();
    Serial.println("[CONFIG] Berhasil disimpan");
  } else {
    Serial.println("[CONFIG] Gagal menyimpan config.json");
  }
}

// ── Komunikasi API ──────────────────────────────────────────
bool sendStatus(const String& endpoint, const char* statusText) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[API] WiFi tidak terhubung");
    return false;
  }
  if (config.apiKey.isEmpty() || config.serverBaseUrl.isEmpty()) {
    Serial.println("[API] API Key atau Server URL kosong");
    return false;
  }

  HTTPClient http;
  bool isHttps = config.serverBaseUrl.startsWith("https");
  String url = config.serverBaseUrl + endpoint;

  if (isHttps) {
    WiFiClientSecure* client = new WiFiClientSecure();
    client->setInsecure();
    http.begin(*client, url);
  } else {
    http.begin(url);
  }

  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-API-KEY", config.apiKey);

  StaticJsonDocument<256> payload;
  payload["device_id"] = DEVICE_ID;
  payload["status"]    = statusText;
  payload["ip"]        = WiFi.localIP().toString();

  char timeStr[20];
  if (getFormattedTime(timeStr, sizeof(timeStr))) {
    payload["esp_time"] = timeStr;
  }

  String body;
  serializeJson(payload, body);

  // ── DEBUG API ────────────────────────────────────────────────
  Serial.println("\n=== DEBUG API REQUEST ===");
  Serial.print("URL: ");
  Serial.println(url);
  Serial.print("Status: ");
  Serial.println(statusText);
  Serial.print("Payload: ");
  Serial.println(body);

  int code = http.POST(body);

  Serial.print("HTTP Code: ");
  Serial.println(code);

  if (code > 0) {
    String response = http.getString();
    Serial.print("Response: ");
    Serial.println(response);
  } else {
    Serial.println("Gagal kirim request");
  }
  Serial.println("=======================\n");

  http.end();

  return (code >= 200 && code < 300);
}

// ── Wi-Fi Helpers ───────────────────────────────────────────
void connectToStoredWifi() {
  if (config.ssid.isEmpty()) return;

  WiFi.begin(config.ssid.c_str(), config.password.c_str());

  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 20) {
    delay(500);
    attempts++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    configTime(GMT_OFFSET_SEC, DAYLIGHT_OFFSET_SEC, NTP_SERVER);
  }
}

void startAccessPoint() {
  WiFi.softAP(AP_SSID, AP_PASSWORD);
}

// ── Web Handlers ────────────────────────────────────────────
void handleRoot() {
  server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
  server.sendHeader("Pragma", "no-cache");
  server.sendHeader("Expires", "-1");

  String filePath = isAuthenticated ? "/index.html" : "/login.html";

  File file = SPIFFS.open(filePath, "r");
  if (file) {
    server.streamFile(file, "text/html");
    file.close();
  } else {
    server.send(404, "text/plain", "File not found");
  }
}

void handleLogin() {
  server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
  server.sendHeader("Pragma", "no-cache");
  server.sendHeader("Expires", "-1");

  if (server.arg("pass") == config.adminPassword) {
    isAuthenticated = true;
  }

  server.sendHeader("Location", "/");
  server.send(303);
}

void handleLogout() {
  isAuthenticated = false;
  server.sendHeader("Location", "/");
  server.send(303);
}

void handleScan() {
  if (!isAuthenticated) {
    server.send(403);
    return;
  }

  WiFi.disconnect();
  delay(100);

  int n = WiFi.scanNetworks(false, false, false, 150);
  DynamicJsonDocument doc(4096);
  JsonArray nets = doc.to<JsonArray>();

  for (int i = 0; i < n; i++) {
    JsonObject net = nets.createNestedObject();
    net["ssid"]   = WiFi.SSID(i);
    net["rssi"]   = WiFi.RSSI(i);
    net["secure"] = (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
  }

  String json;
  serializeJson(nets, json);
  server.send(200, "application/json", json);

  WiFi.scanDelete();

  if (!config.ssid.isEmpty()) {
    WiFi.begin(config.ssid.c_str(), config.password.c_str());
  }
}

void handleGetConfig() {
  if (!isAuthenticated) {
    server.send(403);
    return;
  }

  StaticJsonDocument<1536> doc;
  doc["ssid"]      = config.ssid;
  doc["server_ip"] = config.serverBaseUrl;
  doc["b_int"]     = config.heartbeatIntervalSec;
  doc["p_empty"]   = config.pathEmpty;
  doc["p_filled"]  = config.pathFilled;
  doc["p_breath"]  = config.pathHeartbeat;
  doc["d_key"]     = config.apiKey;
  doc["local_ip"]  = WiFi.localIP().toString();

  String json;
  serializeJson(doc, json);
  server.send(200, "application/json", json);
}

void handleSave() {
  if (!isAuthenticated) return;

  config.ssid                 = server.arg("s");
  config.password             = server.arg("p");
  config.serverBaseUrl        = server.arg("ip");
  config.heartbeatIntervalSec = server.arg("b").toInt();
  config.pathEmpty            = server.arg("pe");
  config.pathFilled           = server.arg("pf");
  config.pathHeartbeat        = server.arg("pb");
  config.apiKey               = server.arg("dk");

  if (!server.arg("ap").isEmpty()) {
    config.adminPassword = server.arg("ap");
  }

  saveConfig();

  server.send(200, "text/plain", "OK! Restarting...");
  delay(1500);
  ESP.restart();
}

// ── Setup ───────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);
  pinMode(SENSOR_PIN, INPUT_PULLUP);

  if (!SPIFFS.begin(true)) {
    Serial.println("[SPIFFS] Gagal mount SPIFFS!");
  }

  loadConfig();

  // Reset radio state
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  delay(200);

  WiFi.setSleep(false);
  WiFi.mode(WIFI_AP_STA);
  startAccessPoint();

  connectToStoredWifi();

  // ── Routing ───────────────────────────────────────────────
  server.on("/",            HTTP_GET,    handleRoot);
  server.on("/login",       HTTP_POST,   handleLogin);
  server.on("/logout",      HTTP_GET,    handleLogout);
  server.on("/scan",        HTTP_GET,    handleScan);
  server.on("/get-config",  HTTP_GET,    handleGetConfig);
  server.on("/save",        HTTP_POST,   handleSave);

  server.on("/style.css", HTTP_GET, []() {
    File f = SPIFFS.open("/style.css", "r");
    if (f) {
      server.streamFile(f, "text/css");
      f.close();
    }
  });

  server.begin();
  Serial.println("[SYSTEM] Ready");
}

// ── Loop ────────────────────────────────────────────────────
void loop() {
  server.handleClient();

  // Reconnect WiFi periodically
  if (WiFi.status() != WL_CONNECTED && !config.ssid.isEmpty()) {
    if (millis() - lastConnCheck > 30000UL) {
      connectToStoredWifi();
      lastConnCheck = millis();
    }
  }

  // Sensor change detection (debounce 500 ms)
  bool current = digitalRead(SENSOR_PIN);
  if (current != lastSensorState) {
    delay(500);
    if (digitalRead(SENSOR_PIN) == current) {
      if (current == LOW) {
        sendStatus(config.pathEmpty, "EMPTY");
      } else {
        sendStatus(config.pathFilled, "FILLED");
      }
      lastSensorState = current;
    }
  }

  // Heartbeat
  if (millis() - lastHeartbeat >= (unsigned long)config.heartbeatIntervalSec * 1000UL) {
    if (WiFi.status() == WL_CONNECTED) {
      sendStatus(config.pathHeartbeat, "ALIVE");
      lastHeartbeat = millis();
    }
  }
}
