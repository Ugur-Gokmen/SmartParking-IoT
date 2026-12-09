#pragma once

#include <Arduino.h>
#include "State.h"
#include "ParkingLogic.h"
#include "HardwareManager.h"
#include "CloudManager.h"

#include <DNSServer.h>   // captive portal için mini DNS sunucusu (iki kartta da hazır gelir)
#if defined(ESP8266)
    #include <ESP8266WiFi.h>
    #include <ESP8266WebServer.h>
    using HttpServer = ESP8266WebServer;
#elif defined(ESP32)
    #include <WiFi.h>
    #include <WebServer.h>
    using HttpServer = WebServer;
#endif

/**
 * ============================================================================
 * WEB SUNUCU VE AĞ YÖNETİCİSİ (WEBSERVER MANAGER) - KİŞİ B
 * ============================================================================
 * Wi-Fi bağlantısını, AP modunu (sınıfta internetsiz çalışma) ve REST API
 * uç noktalarını yönetir.
 */

class WebServerManager {
public:
    WebServerManager();

    void init(GlobalParkingState* state, ParkingLogic* logic, HardwareManager* hw);
    void update();

    // AP modunda mı çalışıyor?
    bool isApMode() const { return _isApMode; }
    String getIpAddress() const;

private:
    GlobalParkingState* _state{nullptr};
    ParkingLogic*       _logic{nullptr};
    HardwareManager*    _hw{nullptr};
    HttpServer          _server{80};
    bool                _isApMode{false};
    DNSServer _dns;                 // AP modunda tüm alan adlarını bize yönlendirir
    bool      _dnsRunning{false};
    CloudManager _cloud;            // Firebase bağlantısı

    // Wi-Fi takip zamanlayıcıları
    uint32_t _lastWifiCheckMs{0};   // son kontrol anı
    uint32_t _lostSinceMs{0};       // bağlantı ne zamandan beri yok (0 = bağlı)
    uint32_t _lastReconnectMs{0};   // son yeniden deneme anı
    bool     _tryingStaInAp{false};  // AP modundayken şu an hotspot'u deniyor muyuz?

    // Statik JSON tamponu (Heap parçalanmasını önler)
    char _jsonBuffer[2048];

    void _setupWiFi();
    void _setupRoutes();
    void _checkWiFi(uint32_t nowMs);   // her döngüde bağlantıyı denetler
    void _startCaptivePortal();
    void _stopCaptivePortal();

    // API Uç Noktaları
    void _handleRoot();
    void _handleApiStatus();
    void _handleApiReserve();
    void _handleApiCancel();
    void _handleApiConfig();
    void _handleApiCardsGet();
    void _handleApiCardsPost();
    void _handleApiCardsDelete();
    void _handleApiSimulate();
    void _handleApiInfo();        // GET /api/info : cihaz ve bağlantı bilgisi
    void _handleApiBarrier();     // POST /api/barrier?gate=entry|exit : bariyeri elle aç
    void _handleCorsPreflight();

    // CORS & JSON Yanıt Yardımcısı
    void _sendJsonResponse(int code, const char* json);
};

