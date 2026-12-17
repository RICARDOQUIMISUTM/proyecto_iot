#pragma once
#include <Arduino.h>

typedef struct __attribute__((packed)) {
  uint8_t  nodeId;        // 1 a 4
  float    soilMoisture;  // Porcentaje 0.0 - 100.0 %
  uint16_t soilRaw;       // Lectura ADC cruda (0 - 4095) para calibración
  bool     hasAmbient;    // true solo en el nodo con AM2301
  float    temperature;   // °C (NAN si hasAmbient es false)
  float    airHumidity;   // % (NAN si hasAmbient es false)
  uint32_t readingCount;  // Contador de paquetes enviados
} SensorPacket;