#pragma once

#include <Arduino.h>
#include "State.h"
#include "ParkingLogic.h"
#include "HardwareManager.h"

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

    // Statik JSON tamponu (Heap parçalanmasını önler)
    char _jsonBuffer[1536];

    void _setupWiFi();
    void _setupRoutes();

    // API Uç Noktaları
    void _handleRoot();
    void _handleApiStatus();
    void _handleApiReserve();
    void _handleApiCancel();
    void _handleApiConfig();
    void _handleApiCardsGet();
    void _handleApiCardsPost();
    void _handleApiSimulate();
    void _handleApiInfo();        // GET /api/info : cihaz ve bağlantı bilgisi
    void _handleCorsPreflight();

    // CORS & JSON Yanıt Yardımcısı
    void _sendJsonResponse(int code, const char* json);
};

