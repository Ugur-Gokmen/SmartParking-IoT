#include <Arduino.h>
#include "Config.h"
#include "State.h"
#include "StorageManager.h"
#include "HardwareManager.h"
#include "ParkingLogic.h"
#include "WebServerManager.h"

/**
 * ============================================================================
 * AKILLI OTOPARK (SMART PARKING) - ANA SKETCH DOSYASI
 * ============================================================================
 * Bu dosya sadece sistem orkestrasyonunu (setup & loop) yönetir.
 * Donanım bağımlılıkları, mantıksal durumlar ve web sunucu katmanları
 * bağımsız modüller halinde tasarlanmıştır.
 * 
 * Sıfır delay() mimarisi: Sistem tamamen millis() asenkron döngüsünde koşar.
 */

// Global Sistem Nesneleri
GlobalParkingState globalState;
StorageManager     storage;
HardwareManager    hardware;
ParkingLogic       parkingLogic;
WebServerManager   webServer;

void setup() {
    // 1. Seri Haberleşme
    Serial.begin(SERIAL_BAUD_RATE);
    delay(500); // Seri monitörün oturması için ufak başlangıç beklemesi

    Serial.println(F("\n========================================================"));
    Serial.println(F("    AKILLI OTOPARK SISTEMI - SURUM 1.0 (MODULER C++)     "));
    Serial.println(F("========================================================"));

    // 2. Kalıcı Hafıza Başlatma (Preferences / EEPROM)
    storage.init();

    // 3. Donanım Katmanı Başlatma (Kişi A)
    hardware.init();
    hardware.setLogicReference(&parkingLogic);

    // 4. Çekirdek Mantık & Durum Makinesi Başlatma (Kişi A)
    parkingLogic.init(&globalState, &hardware, &storage);

    // 5. Wi-Fi ve Web Sunucusu Başlatma (Kişi B)
    webServer.init(&globalState, &parkingLogic, &hardware);

    Serial.println(F(">> Sistem tamamen calisir durumda!"));
    Serial.print(F(">> Web Paneline baglanmak icin tarayiciya girin: http://"));
    Serial.println(webServer.getIpAddress());
    Serial.println(F("========================================================\n"));
}

void loop() {
    uint32_t currentMillis = millis();

    // 1. Donanım Giriş/Çıkışlarını Oku & Kararlılık Filtresi Uygula (Kişi A)
    hardware.update(currentMillis);

    // 2. Durum Makinesini, Zaman Aşımı ve Yanlış Park Alarmlarını Güncelle (Kişi A)
    parkingLogic.update(currentMillis);

    // 3. Web İstemcilerini ve REST API İsteklerini Dinle (Kişi B)
    webServer.update();
}

