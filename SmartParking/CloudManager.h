#pragma once

#include <Arduino.h>
#include "State.h"
#include "ParkingLogic.h"

// Kart tipine göre doğru HTTP ve şifreli bağlantı kütüphaneleri
#if defined(ESP8266)
    #include <ESP8266WiFi.h>
    #include <ESP8266HTTPClient.h>
    #include <WiFiClientSecureBearSSL.h>
    using SecureClient = BearSSL::WiFiClientSecure;
#elif defined(ESP32)
    #include <WiFi.h>
    #include <HTTPClient.h>
    #include <WiFiClientSecure.h>
    using SecureClient = WiFiClientSecure;
#endif

/**
 * ============================================================================
 *                             BULUT YÖNETİCİSİ
 * ============================================================================
 * Otopark durumunu Firebase Realtime Database'e REST API (HTTPS) ile gönderir.
 * İnternet yoksa sessizce bekler; yerel sistem (bariyer, sensör, panel)
 * bundan hiç etkilenmez.
 */
class CloudManager {
public:
    void init(GlobalParkingState* state, ParkingLogic* logic);
    void update(uint32_t nowMs);

    bool     isEnabled()  const { return _enabled; }
    bool     lastSendOk() const { return _lastOk; }

private:
    GlobalParkingState* _state{nullptr};
    ParkingLogic*       _logic{nullptr};
    uint32_t            _lastCmdCheckMs{0};   // son komut kontrolü anı
    bool         _enabled{false};     // FIREBASE_HOST tanımlı mı?
    bool         _lastOk{false};      // son gönderim başarılı mıydı?
    uint32_t     _lastCheckMs{0};     // son kontrol anı
    uint32_t     _lastSendMs{0};      // son gönderim denemesi anı
    uint32_t     _lastHash{0};        // son gönderilen verinin "parmak izi"

    SecureClient _tls;                // şifreli (HTTPS) bağlantı
    HTTPClient   _http;               // HTTP isteklerini kuran yardımcı
    char         _body[2300];         // gönderilecek JSON için sabit tampon

    bool _send(const char* path, const char* method, const char* json, String* response = nullptr);
    void _checkCommands(uint32_t nowMs);
    static uint32_t _hash(const char* s);
};