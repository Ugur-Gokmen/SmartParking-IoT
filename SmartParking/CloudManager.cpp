#include "CloudManager.h"

// Firebase adresi secrets.h'den gelir. Dosya yoksa bulut kapalı kalır.
#if __has_include("secrets.h")
    #include "secrets.h"
#endif
#ifndef FIREBASE_HOST
    #define FIREBASE_HOST ""
#endif

constexpr uint32_t CLOUD_CHECK_MS     = 1000;   // saniyede bir "değişiklik var mı?" diye bak
constexpr uint32_t CLOUD_MIN_GAP_MS   = 3000;   // başarılıysa en sık 3 sn'de bir gönder
constexpr uint32_t CLOUD_RETRY_MS     = 15000;  // hata olduysa 15 sn bekle 
constexpr uint32_t CLOUD_HEARTBEAT_MS = 30000;  // değişiklik olmasa da 30 sn'de bir "hayattayım"

void CloudManager::init(GlobalParkingState* state) {
    _state   = state;
    _enabled = strlen(FIREBASE_HOST) > 0;

    _tls.setInsecure();      // sertifika doğrulaması yok
    _http.setReuse(true);
    _http.setTimeout(4000);  // en fazla 4 sn cevap bekle

    if (_enabled) Serial.println(F("[BULUT] Firebase etkin."));
    else          Serial.println(F("[BULUT] FIREBASE_HOST tanimli degil, bulut kapali."));
}

void CloudManager::update(uint32_t nowMs) {
    if (!_enabled || !_state) return;

    //Her döngüde değil, saniyede bir bakılır.
    if (nowMs - _lastCheckMs < CLOUD_CHECK_MS) return;
    _lastCheckMs = nowMs;

    //İnternet  yoksa hiç deneme. AP modunda da burada çıkar.
    if (WiFi.status() != WL_CONNECTED) return;

    //Çok sık gönderme. Son deneme hatalıysa daha uzun bekle.
    uint32_t minGap = _lastOk ? CLOUD_MIN_GAP_MS : CLOUD_RETRY_MS;
    if (nowMs - _lastSendMs < minGap) return;

    //Gövdeyi hazırla: {"durum": <panel JSON'u>, "cihazMs": ..., "sonGuncelleme": <Firebase saati>}
    const char* prefix = "{\"durum\":";
    size_t p = strlen(prefix);
    memcpy(_body, prefix, p);

    // Panelin kullandığı JSON'u doğrudan tamponun içine yaz.
    size_t n = serializeStatusJson(*_state, nowMs, _body + p, sizeof(_body) - p - 80);
    if (n == 0) return;

    // 5) Değişti mi? (veya 30 sn oldu mu?) Değişmediyse boşuna gönderme.
    uint32_t h = _hash(_body + p);
    bool changed   = (h != _lastHash);
    bool heartbeat = (nowMs - _lastSendMs >= CLOUD_HEARTBEAT_MS);
    if (!changed && !heartbeat) return;

    // {".sv":"timestamp"} = "buraya Firebase sunucusunun saatini yaz"
    snprintf(_body + p + n, sizeof(_body) - p - n,
             ",\"cihazMs\":%lu,\"sonGuncelleme\":{\".sv\":\"timestamp\"}}",
             (unsigned long)nowMs);

    //Gönder
    _lastSendMs = nowMs;
    bool ok = _send("/otopark.json?print=silent", "PATCH", _body);

    if (ok && !_lastOk) Serial.println(F("[BULUT] Firebase'e baglanildi, veri gonderiliyor."));
    _lastOk = ok;
    if (ok) _lastHash = h;
}

bool CloudManager::_send(const char* path, const char* method, const char* json) {
    String url = String("https://") + FIREBASE_HOST + path;

    if (!_http.begin(_tls, url)) {
        Serial.println(F("[BULUT] Baglanti baslatilamadi."));
        return false;
    }
    _http.addHeader("Content-Type", "application/json");

    int code = _http.sendRequest(method, (uint8_t*)json, strlen(json));
    _http.end();

    // print=silent ile başarılı cevap 204, normalde 200 olur
    if (code == 200 || code == 204) return true;

    // Negatif kod = bağlantı hatası. 401/403 = izin yok.
    Serial.printf("[BULUT] Gonderilemedi, HTTP kodu: %d\n", code);
    return false;
}

//metinden kısa bir "parmak izi" sayısı üretir.
// İki metin aynıysa sayı aynı olur. Tüm metni saklamadan değişikliği anlamamızı sağlar.
uint32_t CloudManager::_hash(const char* s) {
    uint32_t h = 2166136261u;
    while (*s) {
        h ^= (uint8_t)*s++;
        h *= 16777619u;
    }
    return h;
}