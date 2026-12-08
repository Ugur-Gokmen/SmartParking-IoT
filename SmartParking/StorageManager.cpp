#include "StorageManager.h"

StorageManager::StorageManager() {}

void StorageManager::init() {
#if defined(ESP32)
    // ESP32 NVS başlatma
    _prefs.begin("parking_store", false);
    _prefs.end();
    Serial.println(F("[HAFIZA] ESP32 NVS (Preferences) hazirlandi."));
#elif defined(ESP8266)
    // NodeMCU EEPROM başlatma (512 bayt)
    EEPROM.begin(sizeof(EepromPayload));
    Serial.println(F("[HAFIZA] NodeMCU EEPROM hazirlandi."));
#endif
}

bool StorageManager::loadAll(GlobalParkingState* state) {
    if (!state) return false;

#if defined(ESP32)
    if (!_prefs.begin("parking_store", true)) { // Read-only modda aç
        Serial.println(F("[HAFIZA] NVS okuma icin acilamadi, varsayilanlar kullanilacak."));
        return false;
    }

    if (_prefs.isKey("cfg_init")) {
        state->config.timeoutSeconds = _prefs.getUInt("timeoutSec", 20);
        state->config.demoMode = _prefs.getBool("demoMode", true);

        uint8_t count = _prefs.getUChar("cardCount", 0);
        if (count > MAX_REGISTERED_CARDS) count = MAX_REGISTERED_CARDS;
        state->registeredCardCount = count;

        for (uint8_t i = 0; i < count; i++) {
            char kUid[16], kNm[16];
            snprintf(kUid, sizeof(kUid), "c_uid_%u", i);
            snprintf(kNm, sizeof(kNm), "c_nm_%u", i);

            String uidStr = _prefs.getString(kUid, "");
            String nameStr = _prefs.getString(kNm, "");

            strncpy(state->registeredCards[i].uid, uidStr.c_str(), sizeof(state->registeredCards[i].uid) - 1);
            state->registeredCards[i].uid[sizeof(state->registeredCards[i].uid) - 1] = '\0';
            strncpy(state->registeredCards[i].ownerName, nameStr.c_str(), sizeof(state->registeredCards[i].ownerName) - 1);
            state->registeredCards[i].ownerName[sizeof(state->registeredCards[i].ownerName) - 1] = '\0';
            state->registeredCards[i].assignedSlotId = 0; // Başlangıçta boş
        }
        _prefs.end();
        Serial.print(F("[HAFIZA] NVS yuklendi: "));
        Serial.print(count);
        Serial.println(F(" kart ve ayarlar geri getirildi."));
        return true;
    }

    _prefs.end();
    return false;

#elif defined(ESP8266)
    EepromPayload payload;
    EEPROM.get(0, payload);

    if (payload.magic == 0x504B) { // Daha önce kaydedilmiş geçerli veri var
        state->config.timeoutSeconds = payload.timeoutSeconds;
        state->config.demoMode = payload.demoMode;

        uint8_t count = payload.cardCount > MAX_REGISTERED_CARDS ? MAX_REGISTERED_CARDS : payload.cardCount;
        state->registeredCardCount = count;

        for (uint8_t i = 0; i < count; i++) {
            state->registeredCards[i] = payload.cards[i];
            state->registeredCards[i].assignedSlotId = 0;
        }

        Serial.print(F("[HAFIZA] EEPROM yuklendi: "));
        Serial.print(count);
        Serial.println(F(" kart ve ayarlar geri getirildi."));
        return true;
    }

    Serial.println(F("[HAFIZA] EEPROM temiz veya ilk acilis; varsayilanlar kullaniliyor."));
    return false;
#endif
}

bool StorageManager::saveConfig(const SystemConfig& config) {
#if defined(ESP32)
    if (!_prefs.begin("parking_store", false)) return false;
    _prefs.putBool("cfg_init", true);
    _prefs.putUInt("timeoutSec", config.timeoutSeconds);
    _prefs.putBool("demoMode", config.demoMode);
    _prefs.end();
    Serial.println(F("[HAFIZA] Ayarlar NVS'e yazildi."));
    return true;

#elif defined(ESP8266)
    EepromPayload payload;
    EEPROM.get(0, payload);
    payload.magic = 0x504B;
    payload.timeoutSeconds = config.timeoutSeconds;
    payload.demoMode = config.demoMode;
    EEPROM.put(0, payload);
    bool ok = EEPROM.commit();
    Serial.println(F("[HAFIZA] Ayarlar EEPROM'a yazildi."));
    return ok;
#endif
}

bool StorageManager::saveCards(const GlobalParkingState& state) {
#if defined(ESP32)
    if (!_prefs.begin("parking_store", false)) return false;
    _prefs.putBool("cfg_init", true);
    _prefs.putUChar("cardCount", state.registeredCardCount);

    for (uint8_t i = 0; i < state.registeredCardCount; i++) {
        char kUid[16], kNm[16];
        snprintf(kUid, sizeof(kUid), "c_uid_%u", i);
        snprintf(kNm, sizeof(kNm), "c_nm_%u", i);

        _prefs.putString(kUid, state.registeredCards[i].uid);
        _prefs.putString(kNm, state.registeredCards[i].ownerName);
    }

    // Silinen kartlardan kalan eski NVS anahtarlarını temizle
    for (uint8_t i = state.registeredCardCount; i < MAX_REGISTERED_CARDS; i++) {
        char kUid[16], kNm[16];
        snprintf(kUid, sizeof(kUid), "c_uid_%u", i);
        snprintf(kNm, sizeof(kNm), "c_nm_%u", i);
        _prefs.remove(kUid);
        _prefs.remove(kNm);
    }
    _prefs.end();
    Serial.println(F("[HAFIZA] Kayitli kartlar NVS'e yazildi."));
    return true;

#elif defined(ESP8266)
    EepromPayload payload;
    EEPROM.get(0, payload);
    payload.magic = 0x504B;
    payload.cardCount = state.registeredCardCount;
    for (uint8_t i = 0; i < state.registeredCardCount; i++) {
        payload.cards[i] = state.registeredCards[i];
    }
    for (uint8_t i = state.registeredCardCount; i < MAX_REGISTERED_CARDS; i++) {
        memset(&payload.cards[i], 0, sizeof(RegisteredCard));
    }
    EEPROM.put(0, payload);
    bool ok = EEPROM.commit();
    Serial.println(F("[HAFIZA] Kayitli kartlar EEPROM'a yazildi."));
    return ok;
#endif
}
