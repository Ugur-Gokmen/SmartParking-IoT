#include "WebServerManager.h"
#include "WebPage.h"

// Wi-Fi Ayarları: Kendi ev/telefon ağınızı buraya yazabilirsiniz.
// Eğer bağlanamazsa otomatik olarak "Otopark-ESP" adıyla kendi ağını açar (AP Modu).
// Wi-Fi bilgileri secrets.h dosyasından gelir.
// __has_include: "bu dosya var mı?" diye derleme sırasında kontrol eder.
//Diğer bilgisayarda secret.h yoksa da derlenir,sadece aşağıdaki varsayılan değerleri kullanır.
#if __has_include("secrets.h")
  #include "secrets.h"
#else
  #define WIFI_SSID_VALUE "Telefon_Hotspot"
  #define WIFI_PASS_VALUE "12345678"
#endif

const char* WIFI_SSID = WIFI_SSID_VALUE;
const char* WIFI_PASS = WIFI_PASS_VALUE;
const char* AP_SSID   = "Otopark-ESP";   // AP modunda NodeMCU'nun açacağı ağın adı
const char* AP_PASS   = "12345678";      // AP ağının şifresi (en az 8 karakter olmalı)

// ---------------------------------------------------------------------------
// GİRDİ DOĞRULAMA YARDIMCILARI
// "static" = bu fonksiyonlar sadece bu dosyada görünür, başka dosyayla çakışmaz.
// ---------------------------------------------------------------------------

// İsim JSON'u bozmamalı: tırnak ("), ters bölü (\) ve görünmez karakterler yasak.
static bool isSafeName(const String& s, size_t maxLen) {
    if (s.length() > maxLen) return false;          // State.h'deki dizi taşmasın
    for (size_t i = 0; i < s.length(); i++) {
        char c = s[i];
        if (c == '"' || c == '\\' || c == '<' || c == '>' || (uint8_t)c < 32) return false;
    }
    return true;
}

// UID sadece onaltılık rakam (0-9, A-F) ve boşluk içerebilir. Örn: "A1 B2 C3 D4"
static bool isValidUid(const String& s, size_t maxLen) {
    if (s.length() == 0 || s.length() > maxLen) return false;
    for (size_t i = 0; i < s.length(); i++) {
        if (!isxdigit((unsigned char)s[i]) && s[i] != ' ') return false;
    }
    return true;
}

WebServerManager::WebServerManager() {
    memset(_jsonBuffer, 0, sizeof(_jsonBuffer));
}

void WebServerManager::init(GlobalParkingState* state, ParkingLogic* logic, HardwareManager* hw) {
    _state = state;
    _logic = logic;
    _hw = hw;

    _setupWiFi();
    if (_state) _state->isApMode = _isApMode;
    _setupRoutes();

    _server.begin();
    _cloud.init(_state, _logic);
    Serial.println(F("[KISI B] WebServerManager: HTTP Web Sunucusu 80 Portunda Baslatildi."));
}

void WebServerManager::update() {
    if (_dnsRunning) _dns.processNextRequest();
    _server.handleClient();
    _checkWiFi(millis());
    _cloud.update(millis());   //değişiklik varsa buluta gönder
}

String WebServerManager::getIpAddress() const {
    if (_isApMode) {
        return WiFi.softAPIP().toString();
    }
    return WiFi.localIP().toString();
}

void WebServerManager::_setupWiFi() {
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);   // bağlantı koparsa çip kendisi tekrar dener
    WiFi.begin(WIFI_SSID, WIFI_PASS);

    Serial.print(F("[WIFI] "));
    Serial.print(WIFI_SSID);
    Serial.println(F(" agina baglaniliyor (Maks 15 saniye)..."));

    uint32_t startAttemptTime = millis();
        // Telefon hotspot'ları bazen yavaş IP verir; 6 sn yetmedi.
    while (WiFi.status() != WL_CONNECTED && millis() - startAttemptTime < 15000) {
        delay(250);
        Serial.print(F("."));
    }
    Serial.println();

    if (WiFi.status() == WL_CONNECTED) {
        _isApMode = false;
        if (_state) _state->isApMode = false;
        Serial.print(F("[WIFI] Baglandi! Cihaz IP Adresi: "));
        Serial.println(WiFi.localIP());
    } else {

        // Wi-Fi bulunamadı. Hemen AP modu devreye girer.
        _isApMode = true;
        if (_state) _state->isApMode = true;
        WiFi.mode(WIFI_AP_STA);
        WiFi.setAutoReconnect(false);  // sürekli aramayı kapat
        WiFi.disconnect();             // devam eden aramayı durdur, anten AP'ye odaklansın
        WiFi.softAP(AP_SSID, AP_PASS);
        _startCaptivePortal();
        _lostSinceMs = millis();
        _lastReconnectMs = millis();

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

    // 6. Kayıtlı Kartları Listeleme API'si (GET /api/cards)
    _server.on("/api/cards", HTTP_GET, [this]() {
        _handleApiCardsGet();
    });

    // 7. Yeni Kart Kaydetme API'si (POST /api/cards)
    _server.on("/api/cards", HTTP_POST, [this]() {
        _handleApiCardsPost();
    });

    // 7b. Kart Silme API'si (POST /api/cards/delete veya DELETE /api/cards)
    _server.on("/api/cards/delete", HTTP_POST, [this]() {
        _handleApiCardsDelete();
    });
    _server.on("/api/cards", HTTP_DELETE, [this]() {
        _handleApiCardsDelete();
    });

    // 8. Test / Simülasyon API'si (Telefon üzerinden sensör testi)
    _server.on("/api/simulate", HTTP_POST, [this]() {
        _handleApiSimulate();
    });

    // CORS Preflight (OPTIONS) Desteği
    _server.on("/api/status", HTTP_OPTIONS, [this]() { _handleCorsPreflight(); });
    _server.on("/api/reserve", HTTP_OPTIONS, [this]() { _handleCorsPreflight(); });
    _server.on("/api/cancel", HTTP_OPTIONS, [this]() { _handleCorsPreflight(); });
    _server.on("/api/config", HTTP_OPTIONS, [this]() { _handleCorsPreflight(); });
    _server.on("/api/cards", HTTP_OPTIONS, [this]() { _handleCorsPreflight(); });
    _server.on("/api/simulate", HTTP_OPTIONS, [this]() { _handleCorsPreflight(); });


    // 9. Cihaz / bağlantı bilgisi API'si
    _server.on("/api/info", HTTP_GET, [this]() {
        _handleApiInfo();
    });

        // Panelden bariyeri elle açma
    _server.on("/api/barrier", HTTP_POST, [this]() {
        _handleApiBarrier();
    });

    
    // Tarayıcı sekme simgesi için /favicon.ico ister. Simgemiz yok;
    // 204 (No Content = "içerik yok, sorun da yok") diyerek 404 hatasını önlüyoruz.
    _server.on("/favicon.ico", HTTP_GET, [this]() {
        _server.send(204);
    });

        // Bilinmeyen adresler
    _server.onNotFound([this]() {
        if (_server.method() == HTTP_OPTIONS) {
            _handleCorsPreflight();
            return;
        }
        // AP modunda: bilinmeyen her adresi panele yönlendir (captive portal'ı tetikler)
        if (_isApMode) {
            _server.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/", true);
            _server.send(302, "text/plain", "");   // 302 = "başka yere taşındı, oraya git"
            return;
        }
        _server.send(404, "text/plain", "404: Sayfa Bulunamadi");
    });
}

void WebServerManager::_handleRoot() {
    _server.send_P(200, "text/html", INDEX_HTML);
}

void WebServerManager::_handleCorsPreflight() {
    _server.sendHeader("Access-Control-Allow-Origin", "*");
    _server.sendHeader("Access-Control-Allow-Methods", "GET, POST, DELETE, OPTIONS");
    _server.sendHeader("Access-Control-Allow-Headers", "Content-Type, Authorization");
    _server.send(204);
}

void WebServerManager::_sendJsonResponse(int code, const char* json) {
    _server.sendHeader("Access-Control-Allow-Origin", "*");
    _server.sendHeader("Access-Control-Allow-Methods", "GET, POST, DELETE, OPTIONS");
    _server.sendHeader("Access-Control-Allow-Headers", "Content-Type, Authorization");
    _server.send(code, "application/json", json ? json : "{}");
}

void WebServerManager::_handleApiStatus() {
    if (!_state) {
        _sendJsonResponse(500, "{\"error\":\"State not initialized\"}");
        return;
    }

    serializeStatusJson(*_state, millis(), _jsonBuffer, sizeof(_jsonBuffer));
    _sendJsonResponse(200, _jsonBuffer);
}

void WebServerManager::_handleApiReserve() {
    // 1) slot parametresi gelmiş mi?
    if (!_logic || !_server.hasArg("slot")) {
        _sendJsonResponse(400, "{\"success\":false,\"message\":\"'slot' parametresi eksik!\"}");
        return;
    }

    // 2) slot geçerli bir sayı mı? (toInt, "abc" gelirse 0 döndürür)
    int slotId = _server.arg("slot").toInt();
    if (slotId < 1 || slotId > TOTAL_SLOTS) {
        _sendJsonResponse(400, "{\"success\":false,\"message\":\"Gecersiz slot numarasi!\"}");
        return;
    }

    // 3) Kart bilgisini önce bir değişkende SAKLA.
    //    cardStr fonksiyon bitene kadar yaşar, böylece c_str() adresi geçerli kalır.
    String cardStr = _server.hasArg("card") ? _server.arg("card") : String("");
    const char* cardArg = (cardStr.length() > 0) ? cardStr.c_str() : nullptr;

    // 4) Asıl kararı ParkingLogic verir
    ReserveResult res = _logic->reserveSlotWithResult((uint8_t)slotId, millis(), cardArg);

    if (res == ReserveResult::OK) {
        _sendJsonResponse(200, "{\"success\":true,\"message\":\"Rezervasyon basarili!\"}");
    } else {
        // 409 = Conflict: slot dolu, kart baska yerde veya bosta kart yok
        char resp[128];
        snprintf(resp, sizeof(resp), "{\"success\":false,\"message\":\"%s\"}",
                 ParkingLogic::reserveResultToMessage(res));
        _sendJsonResponse(409, resp);
    }
}


void WebServerManager::_handleApiCancel() {
    if (!_logic || !_server.hasArg("slot")) {
        _sendJsonResponse(400, "{\"success\":false,\"message\":\"'slot' parametresi eksik!\"}");
        return;
    }

    // Rezervasyondaki ile aynı kontrol: 1..4 dışındaki her şey geçersiz
    int slotId = _server.arg("slot").toInt();
    if (slotId < 1 || slotId > TOTAL_SLOTS) {
        _sendJsonResponse(400, "{\"success\":false,\"message\":\"Gecersiz slot numarasi!\"}");
        return;
    }

    bool success = _logic->cancelReservation((uint8_t)slotId, millis());
    if (success) {
        _sendJsonResponse(200, "{\"success\":true,\"message\":\"Rezervasyon iptal edildi.\"}");
    } else {
        _sendJsonResponse(400, "{\"success\":false,\"message\":\"Iptal edilecek aktif rezervasyon yok.\"}");
    }
}

void WebServerManager::_handleApiConfig() {
    if (!_logic || !_state) {
        _sendJsonResponse(500, "{\"success\":false,\"message\":\"Sistem hazir degil\"}");
        return;
    }

    // Gönderilmeyen ayar mevcut değerinde kalır.
    long timeout = _server.hasArg("timeout")
                   ? _server.arg("timeout").toInt()
                   : (long)_state->config.timeoutSeconds;
    bool demoMode = _server.hasArg("demo")
                   ? (_server.arg("demo").toInt() == 1)
                   : _state->config.demoMode;

    // Mantıklı aralık: 5 saniye ile 1 saat arası
    if (timeout < 5 || timeout > 3600) {
        _sendJsonResponse(400, "{\"success\":false,\"message\":\"Sure 5 ile 3600 saniye arasinda olmali!\"}");
        return;
    }

    _logic->updateConfig((uint32_t)timeout, demoMode);
    _sendJsonResponse(200, "{\"success\":true,\"message\":\"Ayarlar kaydedildi.\"}");
}

void WebServerManager::_handleApiCardsGet() {
    if (!_state) {
        _sendJsonResponse(500, "{\"error\":\"State not initialized\"}");
        return;
    }

    serializeCardsJson(*_state, _jsonBuffer, sizeof(_jsonBuffer));
    _sendJsonResponse(200, _jsonBuffer);
}

void WebServerManager::_handleApiCardsPost() {
    if (!_logic || !_server.hasArg("uid")) {
        _sendJsonResponse(400, "{\"success\":false,\"message\":\"'uid' parametresi zorunludur!\"}");
        return;
    }

    // Gelen veriyi temizle
    String uid = _server.arg("uid");
    uid.trim();          // baştaki ve sondaki boşlukları sil
    uid.toUpperCase();   // "a1 b2" ile "A1 B2" aynı kart sayılsın

    String name = _server.hasArg("name") ? _server.arg("name") : String("");
    name.trim();

    // sizeof(RegisteredCard::uid) - 1: State.h'deki dizinin boyu eksi 1 (sondaki '\0' için)
    if (!isValidUid(uid, sizeof(RegisteredCard::uid) - 1)) {
        _sendJsonResponse(400, "{\"success\":false,\"message\":\"Gecersiz UID! Ornek: A1 B2 C3 D4\"}");
        return;
    }
    if (!isSafeName(name, sizeof(RegisteredCard::ownerName) - 1)) {
        _sendJsonResponse(400, "{\"success\":false,\"message\":\"Isim en fazla 23 karakter olmali; tirnak, ters bolu, < ve > iceremez.\"}");
        return;
    }

    // Kontrollerden geçtiyse kaydetme işini Uğur'un ParkingLogic'i yapar
    bool success = _logic->registerCard(uid.c_str(), name.length() > 0 ? name.c_str() : nullptr);
    if (success) {
        _sendJsonResponse(200, "{\"success\":true,\"message\":\"Kart basariyla kaydedildi.\"}");
    } else {
        _sendJsonResponse(400, "{\"success\":false,\"message\":\"Kart kaydedilemedi (8 kart limiti dolu).\"}");
    }
}

void WebServerManager::_handleApiCardsDelete() {
    if (!_logic || !_server.hasArg("uid")) {
        _sendJsonResponse(400, "{\"success\":false,\"message\":\"'uid' parametresi zorunludur!\"}");
        return;
    }

    String uid = _server.arg("uid");
    uid.trim();
    uid.toUpperCase();

    if (!isValidUid(uid, sizeof(RegisteredCard::uid) - 1)) {
        _sendJsonResponse(400, "{\"success\":false,\"message\":\"Gecersiz UID!\"}");
        return;
    }

    bool success = _logic->removeCard(uid.c_str());
    if (success) {
        _sendJsonResponse(200, "{\"success\":true,\"message\":\"Kart basariyla silindi.\"}");
    } else {
        _sendJsonResponse(404, "{\"success\":false,\"message\":\"Silinecek kart bulunamadi.\"}");
    }
}

void WebServerManager::_handleApiSimulate() {
    if (!_server.hasArg("action") || !_hw) {
        _sendJsonResponse(400, "{\"error\":\"Eksik parametre\"}");
        return;
    }

    String action = _server.arg("action");
    int slot = _server.hasArg("slot") ? _server.arg("slot").toInt() : 0;

    if (action == "CARD") {
        String cardUid = _server.hasArg("uid") ? _server.arg("uid") : AUTHORIZED_NFC_UID_DEMO;
        _hw->simulateNfcCard(cardUid.c_str());
    } else if (action == "PARK" && slot >= 1 && slot <= TOTAL_SLOTS) {
        _hw->simulateSlot((uint8_t)slot, true);
    } else if (action == "LEAVE" && slot >= 1 && slot <= TOTAL_SLOTS) {
        _hw->simulateSlot((uint8_t)slot, false);
    }

    _sendJsonResponse(200, "{\"success\":true}");
}

void WebServerManager::_handleApiInfo() {
    // Hangi kart için derlendiğimizi derleme anında öğreniyoruz
#if defined(ESP32)
    const char* board = "ESP32";
#else
    const char* board = "NodeMCU";
#endif

    // AP modundaysak ağın adı bizim açtığımız ağ, değilsek bağlandığımız ağ
    String ssid = _isApMode ? String(AP_SSID) : WiFi.SSID();
    String ip   = getIpAddress();

    // RSSI = sinyal gücü (dBm). AP modunda anlamsız.
    int rssi = _isApMode ? 0 : WiFi.RSSI();

    // Bulut durumu: off = Firebase tanımlı değil, ok = son gönderim başarılı, err = başarısız
    const char* cloud = !_cloud.isEnabled() ? "off" : (_cloud.lastSendOk() ? "ok" : "err");

    char buf[320];   // küçük sabit tampon
    snprintf(buf, sizeof(buf),
        "{\"board\":\"%s\",\"mode\":\"%s\",\"ssid\":\"%s\",\"ip\":\"%s\","
        "\"rssi\":%d,\"uptimeSec\":%lu,\"freeHeap\":%u,\"apPass\":\"%s\",\"cloud\":\"%s\"}",
        board,
        _isApMode ? "AP" : "STA",
        ssid.c_str(),
        ip.c_str(),
        rssi,
        (unsigned long)(millis() / 1000),
        (unsigned)ESP.getFreeHeap(),
        _isApMode ? AP_PASS : "",
        cloud);

    _sendJsonResponse(200, buf);
}

void WebServerManager::_checkWiFi(uint32_t nowMs) {
    // Her döngüde değil, 2 saniyede bir bakmak yeterli
    if (nowMs - _lastWifiCheckMs < 2000) return;
    _lastWifiCheckMs = nowMs;

    bool connected = (WiFi.status() == WL_CONNECTED);

    //Bağlı Olma Durumu
    if (connected) {
        if (_lostSinceMs != 0) {   // az önce bağlantı kopuktu,geri geldi.
        _tryingStaInAp = false;
        WiFi.setAutoReconnect(true);   // normal modda otomatik yeniden bağlanma açık kalsın
        Serial.print(F("[WIFI] Ag tekrar bulundu! IP: "));
        Serial.println(WiFi.localIP());
        if (_state) _state->logs.add(EventType::INFO, 0, "Wi-Fi baglantisi geri geldi", nowMs);
        }
        _lostSinceMs = 0;

        if (_isApMode) {           //AP'ye artık gerek yok, kapat
            _isApMode = false;
            if (_state) _state->isApMode = false;
            _stopCaptivePortal();
            WiFi.softAPdisconnect(true);
            WiFi.mode(WIFI_STA);
            Serial.println(F("[WIFI] AP kapatildi, normal moda donuldu."));
        }
        return;
    }

    //Bağlı Olmama Durumu
    if (_lostSinceMs == 0) {   //kopma ilk kez fark edildi
        _lostSinceMs = nowMs;
        Serial.println(F("[WIFI] Baglanti koptu, yeniden deneniyor..."));
        if (_state) _state->logs.add(EventType::INFO, 0, "Wi-Fi baglantisi koptu", nowMs);
    }

    // 15 sn geçti ve hâlâ yoksa kendi ağımızı açalım
    if (!_isApMode && nowMs - _lostSinceMs > 15000) {
        _isApMode = true;
        if (_state) _state->isApMode = true;
        WiFi.mode(WIFI_AP_STA);
        WiFi.setAutoReconnect(false);  // sürekli aramayı kapat
        WiFi.disconnect();             // anten AP'ye odaklansın
        WiFi.softAP(AP_SSID, AP_PASS);
        _startCaptivePortal();
        Serial.print(F("[WIFI] AP modu acildi: "));
        Serial.print(AP_SSID);
        Serial.print(F("  Adres: http://"));
        Serial.println(WiFi.softAPIP());
        if (_state) _state->logs.add(EventType::INFO, 0, "AP modu acildi (Otopark-ESP)", nowMs);
    }

    // AP modundayken: 5 dakikada bir, en fazla 10 saniye hotspot'u dene, sonra sus
    if (_isApMode) {
        if (!_tryingStaInAp && nowMs - _lastReconnectMs > 300000) {
            _tryingStaInAp = true;
            _lastReconnectMs = nowMs;
            Serial.println(F("[WIFI] Hotspot tekrar deneniyor (10 sn)..."));
            WiFi.begin(WIFI_SSID, WIFI_PASS);
        } else if (_tryingStaInAp && nowMs - _lastReconnectMs > 10000) {
            _tryingStaInAp = false;
            WiFi.disconnect();   // bulamadık, aramayı durdur, AP rahatlasın
        }
    }
}

void WebServerManager::_startCaptivePortal() {
    // Port 53 = DNS. "*" = hangi alan adı sorulursa sorulsun, cevap bizim IP'miz olur.
    _dns.start(53, "*", WiFi.softAPIP());
    _dnsRunning = true;
    Serial.println(F("[WIFI] Captive portal aktif: baglanan telefonda panel otomatik acilacak."));
}

void WebServerManager::_stopCaptivePortal() {
    if (_dnsRunning) {
        _dns.stop();
        _dnsRunning = false;
    }
}

void WebServerManager::_handleApiBarrier() {
    if (!_hw || !_server.hasArg("gate")) {
        _sendJsonResponse(400, "{\"success\":false,\"message\":\"'gate' parametresi eksik!\"}");
        return;
    }

    String gate = _server.arg("gate");
    uint32_t now = millis();

    if (gate == "entry") {
        _hw->setEntryBarrier(true, now);
        if (_state) _state->logs.add(EventType::INFO, 0, "Panelden giris bariyeri acildi", now);
    } else if (gate == "exit") {
        _hw->setExitBarrier(true, now);
        if (_state) _state->logs.add(EventType::INFO, 0, "Panelden cikis bariyeri acildi", now);
    } else {
        _sendJsonResponse(400, "{\"success\":false,\"message\":\"Gecersiz bariyer!\"}");
        return;
    }

    _sendJsonResponse(200, "{\"success\":true,\"message\":\"Bariyer acildi.\"}");
}