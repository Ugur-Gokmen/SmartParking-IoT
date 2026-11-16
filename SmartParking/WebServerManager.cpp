#include "WebServerManager.h"
#include "WebPage.h"

// Wi-Fi Ayarları: Kendi ev/telefon ağınızı buraya yazabilirsiniz.
// Eğer bağlanamazsa otomatik olarak "Otopark-ESP" adıyla kendi ağını açar (AP Modu).
const char* WIFI_SSID     = "Telefon_Hotspot"; 
const char* WIFI_PASS     = "12345678";
const char* AP_SSID       = "Otopark-ESP";
const char* AP_PASS       = "12345678";

WebServerManager::WebServerManager() {
    memset(_jsonBuffer, 0, sizeof(_jsonBuffer));
}

void WebServerManager::init(GlobalParkingState* state, ParkingLogic* logic, HardwareManager* hw) {
    _state = state;
    _logic = logic;
    _hw = hw;

    _setupWiFi();
    _setupRoutes();

    _server.begin();
    Serial.println(F("[KISI B] WebServerManager: HTTP Web Sunucusu 80 Portunda Baslatildi."));
}

void WebServerManager::update() {
    _server.handleClient();
}

String WebServerManager::getIpAddress() const {
    if (_isApMode) {
        return WiFi.softAPIP().toString();
    }
    return WiFi.localIP().toString();
}

void WebServerManager::_setupWiFi() {
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASS);

    Serial.print(F("[WIFI] "));
    Serial.print(WIFI_SSID);
    Serial.println(F(" agina baglaniliyor (Maks 6 saniye)..."));

    uint32_t startAttemptTime = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - startAttemptTime < 6000) {
        delay(250);
        Serial.print(F("."));
    }
    Serial.println();

    if (WiFi.status() == WL_CONNECTED) {
        _isApMode = false;
        Serial.print(F("[WIFI] Baglandi! Cihaz IP Adresi: "));
        Serial.println(WiFi.localIP());
    } else {
        // Wi-Fi bulunamadı -> Hemen AP modunu devreye sok (Sunum / Sınıf Güvencesi!)
        _isApMode = true;
        WiFi.mode(WIFI_AP);
        WiFi.softAP(AP_SSID, AP_PASS);

        Serial.println(F("[WIFI] Harici ag bulunamadi! AP Moduna gecildi."));
        Serial.print(F(">> Wi-Fi Adi (SSID): "));
        Serial.println(AP_SSID);
        Serial.print(F(">> Wi-Fi Sifresi:   "));
        Serial.println(AP_PASS);
        Serial.print(F(">> Tarayici Adresi: http://"));
        Serial.println(WiFi.softAPIP());
    }
}

void WebServerManager::_setupRoutes() {
    // 1. Ana Sayfa (HTML Arayüzü)
    _server.on("/", HTTP_GET, [this]() {
        _handleRoot();
    });

    // 2. Durum Okuma API'si
    _server.on("/api/status", HTTP_GET, [this]() {
        _handleApiStatus();
    });

    // 3. Rezervasyon Yapma API'si
    _server.on("/api/reserve", HTTP_POST, [this]() {
        _handleApiReserve();
    });

    // 4. Rezervasyon İptal API'si
    _server.on("/api/cancel", HTTP_POST, [this]() {
        _handleApiCancel();
    });

    // 5. Ayar Güncelleme API'si
    _server.on("/api/config", HTTP_POST, [this]() {
        _handleApiConfig();
    });

    // 6. Test / Simülasyon API'si (Telefon üzerinden sensör testi)
    _server.on("/api/simulate", HTTP_POST, [this]() {
        _handleApiSimulate();
    });

    // 404 Sayfası
    _server.onNotFound([this]() {
        _server.send(404, "text/plain", "404: Sayfa Bulunamadi");
    });
}

void WebServerManager::_handleRoot() {
    _server.send_P(200, "text/html", INDEX_HTML);
}

void WebServerManager::_handleApiStatus() {
    if (!_state) {
        _server.send(500, "application/json", "{\"error\":\"State not initialized\"}");
        return;
    }

    size_t len = serializeStatusJson(*_state, millis(), _jsonBuffer, sizeof(_jsonBuffer));
    _server.send(200, "application/json", _jsonBuffer);
}

void WebServerManager::_handleApiReserve() {
    if (!_logic || !_server.hasArg("slot")) {
        _server.send(400, "application/json", "{\"success\":false,\"message\":\"'slot' parametresi eksik!\"}");
        return;
    }

    uint8_t slotId = (uint8_t)_server.arg("slot").toInt();
    const char* cardArg = _server.hasArg("card") ? _server.arg("card").c_str() : nullptr;
    bool success = _logic->reserveSlot(slotId, millis(), cardArg);

    if (success) {
        _server.send(200, "application/json", "{\"success\":true,\"message\":\"Rezervasyon basarili!\"}");
    } else {
        _server.send(409, "application/json", "{\"success\":false,\"message\":\"Bu slot bos degil veya rezerve edilemez!\"}");
    }
}

void WebServerManager::_handleApiCancel() {
    if (!_logic || !_server.hasArg("slot")) {
        _server.send(400, "application/json", "{\"success\":false,\"message\":\"'slot' parametresi eksik!\"}");
        return;
    }

    uint8_t slotId = (uint8_t)_server.arg("slot").toInt();
    bool success = _logic->cancelReservation(slotId, millis());

    if (success) {
        _server.send(200, "application/json", "{\"success\":true,\"message\":\"Rezervasyon iptal edildi.\"}");
    } else {
        _server.send(400, "application/json", "{\"success\":false,\"message\":\"Iptal edilecek aktif rezervasyon yok.\"}");
    }
}

void WebServerManager::_handleApiConfig() {
    if (!_logic) return;

    uint32_t timeout = _server.hasArg("timeout") ? (uint32_t)_server.arg("timeout").toInt() : 20;
    bool demoMode = _server.hasArg("demo") ? (_server.arg("demo").toInt() == 1) : true;

    _logic->updateConfig(timeout, demoMode);
    _server.send(200, "application/json", "{\"success\":true,\"message\":\"Ayarlar guncellendi.\"}");
}

void WebServerManager::_handleApiSimulate() {
    if (!_server.hasArg("action") || !_hw) {
        _server.send(400, "application/json", "{\"error\":\"Eksik parametre\"}");
        return;
    }

    String action = _server.arg("action");
    int slot = _server.hasArg("slot") ? _server.arg("slot").toInt() : 0;

    if (action == "CARD") {
        _hw->simulateNfcCard(AUTHORIZED_NFC_UID_DEMO);
    } else if (action == "PARK" && slot >= 1 && slot <= TOTAL_SLOTS) {
        _hw->simulateSlot((uint8_t)slot, true);
    } else if (action == "LEAVE" && slot >= 1 && slot <= TOTAL_SLOTS) {
        _hw->simulateSlot((uint8_t)slot, false);
    }

    _server.send(200, "application/json", "{\"success\":true}");
}
