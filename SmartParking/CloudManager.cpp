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
constexpr uint32_t CLOUD_CMD_POLL_MS  = 5000;   // 5 sn'de bir "komut var mı?" diye bak

void CloudManager::init(GlobalParkingState* state, ParkingLogic* logic) {
    _state   = state;
    _logic   = logic;
    _enabled = strlen(FIREBASE_HOST) > 0;

    _tls.setInsecure();      // sertifika doğrulaması yok
    _http.setReuse(true);
    _http.setTimeout(2000);  // en fazla 2 sn cevap bekle (servoları bloklamasın)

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
    
    // İnternetten gelen komutlara bak (sadece bulut bağlantısı sağlamsa)
    if (_lastOk) _checkCommands(nowMs);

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

bool CloudManager::_send(const char* path, const char* method, const char* json, String* response) {
    String url = String("https://") + FIREBASE_HOST + path;

    if (!_http.begin(_tls, url)) {
        Serial.println(F("[BULUT] Baglanti baslatilamadi."));
        return false;
    }
    _http.addHeader("Content-Type", "application/json");

    // GET ve DELETE'te gövde yok (json == nullptr), uzunluk 0 gider
    int code = _http.sendRequest(method, (uint8_t*)json, json ? strlen(json) : 0);

    // Cevap isteniyorsa oku (GET için)
    if (response && code == 200) *response = _http.getString();
    _http.end();

    if (code == 200 || code == 204) return true;

    Serial.printf("[BULUT] %s basarisiz, HTTP kodu: %d\n", method, code);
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

// ---------------------------------------------------------------------------
// Basit JSON okuyucular. Sadece Firebase'in döndürdüğü küçük ve boşluksuz
// JSON'lar için yeterli, örn: {"islem":"rezerve","slot":2}
// ---------------------------------------------------------------------------
static String jsonString(const String& json, const char* key) {
    String pattern = String("\"") + key + "\":\"";    //  "islem":"
    int start = json.indexOf(pattern);
    if (start < 0) return "";
    start += pattern.length();
    int end = json.indexOf('"', start);              // kapanış tırnağı
    if (end < 0) return "";
    return json.substring(start, end);
}

static int jsonInt(const String& json, const char* key) {
    String pattern = String("\"") + key + "\":";      //  "slot":
    int start = json.indexOf(pattern);
    if (start < 0) return 0;
    return json.substring(start + pattern.length()).toInt();
}

void CloudManager::_checkCommands(uint32_t nowMs) {
    if (!_logic) return;
    if (nowMs - _lastCmdCheckMs < CLOUD_CMD_POLL_MS) return;
    _lastCmdCheckMs = nowMs;

    // 1) Bekleyen komut var mı?
    String resp;
    if (!_send("/otopark/komut.json", "GET", nullptr, &resp)) return;
    if (resp.length() == 0 || resp == "null") return;   // komut yok

    // 2) Komutu çöz
    String islem = jsonString(resp, "islem");
    int slot = jsonInt(resp, "slot");

    bool ok = false;
    const char* islemAdi = "bilinmiyor";   // sonuca yazılacak güvenli metin
    const char* mesaj = "Bilinmeyen islem";

    if (slot < 1 || slot > TOTAL_SLOTS) {
        mesaj = "Gecersiz slot numarasi";
    } else if (islem == "rezerve") {
        islemAdi = "rezerve";
        ReserveResult res = _logic->reserveSlotWithResult((uint8_t)slot, nowMs);
        ok = (res == ReserveResult::OK);
        mesaj = ParkingLogic::reserveResultToMessage(res);
    } else if (islem == "iptal") {
        islemAdi = "iptal";
        ok = _logic->cancelReservation((uint8_t)slot, nowMs);
        mesaj = ok ? "Rezervasyon iptal edildi" : "Aktif rezervasyon yok";
    }

    Serial.printf("[BULUT] Internetten komut: %s slot %d -> %s\n", islemAdi, slot, mesaj);
    if (ok) _state->logs.add(EventType::INFO, (uint8_t)slot, "Komut internetten geldi", nowMs);

    // 3) Komutu sil (bir daha uygulanmasın)
    _send("/otopark/komut.json?print=silent", "DELETE", nullptr);

    // 4) Sonucu yaz, uzaktaki sayfa buradan okuyacak
    //    Dışarıdan gelen 'islem' metnini doğrudan yazmıyoruz (JSON'u bozabilir),
    //    sadece bizim belirlediğimiz güvenli metinleri yazıyoruz.
    char buf[180];
    snprintf(buf, sizeof(buf),
        "{\"islem\":\"%s\",\"slot\":%d,\"basarili\":%s,\"mesaj\":\"%s\",\"zaman\":{\".sv\":\"timestamp\"}}",
        islemAdi, slot, ok ? "true" : "false", mesaj);
    _send("/otopark/komutSonuc.json?print=silent", "PUT", buf);
}