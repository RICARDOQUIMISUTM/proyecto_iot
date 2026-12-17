#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <DHT.h>
#include "shared_struct.h"

// ======= CONFIGURACIÓN POR NODO =======
constexpr uint8_t NODE_ID    = 4;      // Cambiar a 1, 2, 3 o 4 por placa
#define HAS_AM2301             false    // true solo en el nodo con el AM2301 false
const char* ROUTER_SSID      = "Putamale"; // Solo para detectar el canal del gateway

// Reemplaza con la MAC STA que imprimió tu ESP32-S3
uint8_t GATEWAY_MAC[6] = { 0xD4, 0x05, 0x92, 0x79, 0x4F, 0xB4};

// ======= PINES Y CALIBRACIÓN =======
constexpr uint8_t SOIL_PIN   = 34;     // ADC1 (solo entrada)
constexpr uint8_t AM2301_PIN = 4;      // Pin de datos del AM2301
constexpr uint16_t DRY_VALUE = 2850;   // Ajustar con tu lectura al aire libre
constexpr uint16_t WET_VALUE = 1200;   // Ajustar con tu lectura en vaso de agua
constexpr uint32_t SEND_INTERVAL_MS = 10000; // Envío cada 10 segundos

#if HAS_AM2301
DHT dht(AM2301_PIN, DHT21);
#endif

uint32_t packetCounter = 0;

// ======= CALLBACK DE ENVÍO (Compatible Core 2.x, 3.0-3.2 y 3.3+) =======
#if defined(ESP_ARDUINO_VERSION) && ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 3, 0)
void onDataSent(const wifi_tx_info_t* tx_info, esp_now_send_status_t status) {
#else
void onDataSent(const uint8_t* mac_addr, esp_now_send_status_t status) {
#endif
  Serial.println(status == ESP_NOW_SEND_SUCCESS ? " -> Entregado al gateway" : " -> Fallo de entrega");
}

// Busca el canal actual del router al que está conectado el gateway
int32_t findRouterChannel(const char* ssid) {
  int32_t count = WiFi.scanNetworks();
  int32_t channel = 0;
  for (int32_t i = 0; i < count; i++) {
    if (WiFi.SSID(i) == ssid) {
      channel = WiFi.channel(i);
      break;
    }
  }
  WiFi.scanDelete();
  return channel;
}

uint16_t readSoilRawAveraged() {
  uint32_t sum = 0;
  constexpr uint8_t SAMPLES = 10;
  for (uint8_t i = 0; i < SAMPLES; i++) {
    sum += analogRead(SOIL_PIN);
    delay(10);
  }
  return static_cast<uint16_t>(sum / SAMPLES);
}

void setup() {
  Serial.begin(115200);
  delay(500);

  analogReadResolution(12);
  analogSetPinAttenuation(SOIL_PIN, ADC_11db); // Rango completo hasta ~3.3V

#if HAS_AM2301
  dht.begin();
#endif

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();

  int32_t channel = findRouterChannel(ROUTER_SSID);
  if (channel > 0) {
    esp_wifi_set_promiscuous(true);
    esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
    esp_wifi_set_promiscuous(false);
    Serial.printf("Canal sincronizado con router: %d\n", channel);
  } else {
    Serial.println("Aviso: SSID no encontrado, usando canal por defecto (1).");
  }

  if (esp_now_init() != ESP_OK) {
    Serial.println("Error iniciando ESP-NOW");
    ESP.restart();
  }
  esp_now_register_send_cb(onDataSent);

  esp_now_peer_info_t peerInfo = {};
  memcpy(peerInfo.peer_addr, GATEWAY_MAC, 6);
  peerInfo.channel = 0; // Usa el canal activo configurado arriba
  peerInfo.encrypt = false;

  if (esp_now_add_peer(&peerInfo) != ESP_OK) {
    Serial.println("Error registrando el gateway como peer");
    ESP.restart();
  }

  Serial.printf("Nodo %u listo.\n", NODE_ID);
}

void loop() {
  SensorPacket pkt = {};
  pkt.nodeId = NODE_ID;
  pkt.soilRaw = readSoilRawAveraged();

  long mapped = map(pkt.soilRaw, DRY_VALUE, WET_VALUE, 0, 100);
  pkt.soilMoisture = static_cast<float>(constrain(mapped, 0, 100));

#if HAS_AM2301
  pkt.hasAmbient = true;
  pkt.temperature = dht.readTemperature();
  pkt.airHumidity = dht.readHumidity();
#else
  pkt.hasAmbient = false;
  pkt.temperature = NAN;
  pkt.airHumidity = NAN;
#endif

  pkt.readingCount = ++packetCounter;

  Serial.printf("[Nodo %u] Enviando -> Suelo: %.1f%% (raw %u)", pkt.nodeId, pkt.soilMoisture, pkt.soilRaw);
  if (pkt.hasAmbient) {
    Serial.printf(" | Temp: %.1f C | Aire: %.1f%%", pkt.temperature, pkt.airHumidity);
  }

  esp_err_t res = esp_now_send(GATEWAY_MAC, reinterpret_cast<uint8_t*>(&pkt), sizeof(pkt));
  if (res != ESP_OK) {
    Serial.printf(" | Error al encolar: %d\n", res);
  }

  delay(SEND_INTERVAL_MS);
}