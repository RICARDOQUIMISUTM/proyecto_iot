#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <esp_now.h>
#include <ArduinoJson.h>
#include "shared_struct.h"

// ======= CONFIGURACIÓN WI-FI =======
const char* WIFI_SSID = "Putamale";
const char* WIFI_PASS = "E13N37V07";

// ======= CONFIGURACIÓN SUPABASE =======
// URL completa a la tabla en la API REST de Supabase
const char* SUPABASE_ENDPOINT   = "https://egbaolwwhrclewgmhmuw.supabase.co/rest/v1/lecturas_ambientales";
const char* SUPABASE_SECRET_KEY = "sb_secret_MnL07Y31ErkI9tCuGdPkDw_fExvxH26";

// ======= CONTROL DE ENVÍO =======
constexpr uint8_t  NUM_NODES          = 4;
constexpr uint32_t UPLOAD_INTERVAL_MS = 30000; // Sube lote a Supabase cada 30 s

struct NodeSlot {
  SensorPacket data;
  bool pendingUpload; // true cuando llega una lectura nueva sin subir
};

NodeSlot slots[NUM_NODES];
portMUX_TYPE dataMux = portMUX_INITIALIZER_UNLOCKED;
uint32_t lastUploadMs = 0;

// ======= CALLBACK ESP-NOW (Rápido, sin llamadas de red) =======
#if defined(ESP_ARDUINO_VERSION) && ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
void onDataRecv(const esp_now_recv_info_t* info, const uint8_t* incomingData, int len) {
#else
void onDataRecv(const uint8_t* mac, const uint8_t* incomingData, int len) {
#endif
  if (len != sizeof(SensorPacket)) return;

  SensorPacket pkt;
  memcpy(&pkt, incomingData, sizeof(pkt));
  if (pkt.nodeId < 1 || pkt.nodeId > NUM_NODES) return;

  uint8_t idx = pkt.nodeId - 1;
  portENTER_CRITICAL(&dataMux);
  slots[idx].data = pkt;
  slots[idx].pendingUpload = true;
  portEXIT_CRITICAL(&dataMux);
}

// ======= ENVÍO POR LOTE A SUPABASE =======
void uploadBatchToSupabase() {
  NodeSlot snapshot[NUM_NODES];
  bool hasData = false;

  portENTER_CRITICAL(&dataMux);
  for (uint8_t i = 0; i < NUM_NODES; i++) {
    snapshot[i] = slots[i];
    if (slots[i].pendingUpload) {
      hasData = true;
      slots[i].pendingUpload = false;
    }
  }
  portEXIT_CRITICAL(&dataMux);

  if (!hasData) return;

  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[Supabase] Sin Wi-Fi, reintentando luego...");
    return;
  }

  // PostgREST exige que todos los objetos del array tengan exactamente las mismas claves
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();

  for (uint8_t i = 0; i < NUM_NODES; i++) {
    if (!snapshot[i].pendingUpload) continue;

    JsonObject row = arr.add<JsonObject>();
    row["node_id"]       = snapshot[i].data.nodeId;
    row["soil_moisture"] = round(snapshot[i].data.soilMoisture * 10.0f) / 10.0f;
    row["soil_raw"]      = snapshot[i].data.soilRaw;

    if (snapshot[i].data.hasAmbient && !isnan(snapshot[i].data.temperature)) {
      row["temperature"]  = round(snapshot[i].data.temperature * 10.0f) / 10.0f;
      row["air_humidity"] = round(snapshot[i].data.airHumidity * 10.0f) / 10.0f;
    } else {
      row["temperature"]  = nullptr;
      row["air_humidity"] = nullptr;
    }
  }

  String payload;
  serializeJson(doc, payload);

  WiFiClientSecure client;
  client.setInsecure(); // Para pruebas rápidas; en producción usa client.setCACert(ROOT_CA)

  HTTPClient https;
  if (!https.begin(client, SUPABASE_ENDPOINT)) {
    Serial.println("[Supabase] No se pudo iniciar conexión HTTPS");
    return;
  }

  https.setTimeout(8000);
  https.addHeader("Content-Type", "application/json");
  https.addHeader("apikey", SUPABASE_SECRET_KEY);
  https.addHeader("Prefer", "return=minimal"); // Evita devolver JSON y ahorra RAM

  int httpCode = https.POST(payload);
  if (httpCode == 201) {
    Serial.printf("[Supabase] OK (%u registros guardados)\n", arr.size());
  } else {
    Serial.printf("[Supabase] Error HTTP %d: %s\n", httpCode, https.getString().c_str());
    // Si falló la red, re-marca los nodos para intentar en el próximo ciclo
    portENTER_CRITICAL(&dataMux);
    for (uint8_t i = 0; i < NUM_NODES; i++) {
      if (snapshot[i].pendingUpload && !slots[i].pendingUpload) {
        slots[i] = snapshot[i];
      }
    }
    portEXIT_CRITICAL(&dataMux);
  }
  https.end();
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  memset(slots, 0, sizeof(slots));

  WiFi.mode(WIFI_AP_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  Serial.print("Conectando a Wi-Fi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println("\n=== GATEWAY ESP32-S3 -> SUPABASE ===");
  Serial.printf("MAC STA:    %s\n", WiFi.macAddress().c_str());
  Serial.printf("Canal WiFi: %d\n", WiFi.channel());

  if (esp_now_init() != ESP_OK) {
    Serial.println("Error al iniciar ESP-NOW");
    ESP.restart();
  }
  esp_now_register_recv_cb(onDataRecv);
}

void loop() {
  if (millis() - lastUploadMs >= UPLOAD_INTERVAL_MS) {
    lastUploadMs = millis();
    uploadBatchToSupabase();
  }
}