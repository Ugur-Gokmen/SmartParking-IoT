#pragma once

#include <Arduino.h>
#include "State.h"

#if defined(ESP32)
    #include <Preferences.h>
#elif defined(ESP8266)
    #include <EEPROM.h>
#endif

/**
 * ============================================================================
 * KALICI HAFIZA YÖNETİCİSİ (STORAGE MANAGER) - KİŞİ A
 * ============================================================================
 * ESP32 üzerinde modern 'Preferences' (NVS), NodeMCU (ESP8266) üzerinde ise
 * 'EEPROM' kütüphanesini kullanarak:
 *  - Kayıtlı NFC Kart listesini
 *  - Zaman aşımı süresini (timeoutSec)
 *  - Demo modu ayarını
 * cihaz yeniden başlatılsa (restart/reset) dahi kaybolmayacak şekilde saklar.
 */

class StorageManager {
public:
    StorageManager();

    // Kalıcı hafıza modülünü başlatır
    void init();

    // Hafızadaki verileri okuyup sisteme yükler (Açılışta çağrılır)
    bool loadAll(GlobalParkingState* state);

    // Sistem yapılandırmasını kalıcı hafızaya yazar
    bool saveConfig(const SystemConfig& config);

    // Kayıtlı kart listesini kalıcı hafızaya yazar
    bool saveCards(const GlobalParkingState& state);

private:
#if defined(ESP32)
    Preferences _prefs;
#elif defined(ESP8266)
    struct EepromPayload {
        uint16_t       magic{0x504B}; // "PK" sihirli kontrol baytı
        uint32_t       timeoutSeconds{20};
        bool           demoMode{true};
        uint8_t        cardCount{0};
        RegisteredCard cards[MAX_REGISTERED_CARDS];
    };
#endif
};
