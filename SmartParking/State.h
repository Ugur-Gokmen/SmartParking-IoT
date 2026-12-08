#pragma once

#include <Arduino.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

/**
 * ============================================================================
 * ORTAK ARAYÜZ SÖZLEŞMESİ (STATE & API CONTRACT)
 * ============================================================================
 * Bu dosya Kişi A (Gömülü Sistem/Mantık) ve Kişi B (Web/Ağ) arasındaki
 * veri köprüsüdür. Her iki taraf da veri modellerini buradan kullanır.
 * 
 * Bellek Güvenliği: Dynamic memory (malloc/String) parçalanmasını (heap 
 * fragmentation) önlemek amacıyla sabit boyutlu yapılar (fixed-size buffers)
 * ve Ring Buffer kullanılmıştır.
 */

// Toplam park slotu sayısı
constexpr uint8_t TOTAL_SLOTS = 4;

// Sistemde tutulacak maksimum olay günlüğü (RAM dostu dairesel kuyruk)
constexpr size_t MAX_EVENT_LOGS = 15;

// Varsayılan zaman aşımı süreleri (Milisaniye)
constexpr uint32_t DEFAULT_RESERVATION_TIMEOUT_DEMO_MS = 20000;  // Demo modu: 20 saniye
constexpr uint32_t DEFAULT_RESERVATION_TIMEOUT_REAL_MS = 900000; // Gerçek mod: 15 dakika
constexpr uint32_t DEFAULT_DEBOUNCE_DELAY_MS           = 300;    // Kararlılık filtresi: 300 ms

// ----------------------------------------------------------------------------
// 1. ENUM TANIMLARI
// ----------------------------------------------------------------------------

/**
 * @brief Park slotlarının durumları
 */
enum class SlotStatus : uint8_t {
    BOS         = 0, // Slot boş (Yeşil LED)
    REZERVE     = 1, // Slot rezerve edildi, araç bekleniyor (Sarı LED / Geri sayım)
    DOLU        = 2, // Araç park halinde (Kırmızı LED)
    YANLIS_PARK = 3  // Rezervasyonsuz/yetkisiz araç rezerve yere girdi (Sarı/Kırmızı flaş + Buzzer)
};

/**
 * @brief Olay günlüğü (Log) kategorileri
 */
enum class EventType : uint8_t {
    INFO             = 0,
    RESERVATION      = 1,
    CANCELLATION     = 2,
    TIMEOUT          = 3,
    ENTRY_ALLOWED    = 4,
    ENTRY_DENIED     = 5,
    PARKED           = 6,
    EXITED           = 7,
    WRONG_PARK_ALERT = 8
};

// ----------------------------------------------------------------------------
// 2. YARDIMCI METİN FONKSİYONLARI (PROGMEM / HIZLI DÖNÜŞÜM)
// ----------------------------------------------------------------------------

inline const char* slotStatusToString(SlotStatus status) {
    switch (status) {
        case SlotStatus::BOS:         return "BOS";
        case SlotStatus::REZERVE:     return "REZERVE";
        case SlotStatus::DOLU:        return "DOLU";
        case SlotStatus::YANLIS_PARK: return "YANLIS_PARK";
        default:                      return "BILINMIYOR";
    }
}

inline const char* eventTypeToString(EventType type) {
    switch (type) {
        case EventType::INFO:             return "BILGI";
        case EventType::RESERVATION:      return "REZERVE";
        case EventType::CANCELLATION:     return "IPTAL";
        case EventType::TIMEOUT:          return "ZAMAN_ASIMI";
        case EventType::ENTRY_ALLOWED:    return "GIRIS_ONAY";
        case EventType::ENTRY_DENIED:     return "GIRIS_RET";
        case EventType::PARKED:           return "PARK_EDILDI";
        case EventType::EXITED:           return "CIKIS_YAPILDI";
        case EventType::WRONG_PARK_ALERT: return "YANLIS_PARK";
        default:                          return "OLAY";
    }
}

// ----------------------------------------------------------------------------
// 3. VERİ MODELLERİ (DATA STRUCTURES)
// ----------------------------------------------------------------------------

constexpr uint8_t MAX_REGISTERED_CARDS = 8;

/**
 * @brief Dinamik NFC Kart Tanımı
 */
struct RegisteredCard {
    char    uid[24]{0};        // 4 ve 7 bayt UID desteği (örn: "AA BB CC DD EE FF GG")
    char    ownerName[24]{0};
    uint8_t assignedSlotId{0}; // 0: Herhangi bir slota atanmamış
};

/**
 * @brief Tek bir park slotunun anlık durumu
 */
struct SlotData {
    uint8_t    id{0};                 // 1'den başlayan slot numarası (1..TOTAL_SLOTS)
    SlotStatus status{SlotStatus::BOS};
    uint32_t   reservedAtMs{0};       // Rezervasyonun yapıldığı millis() anı
    uint32_t   timeoutDurationMs{DEFAULT_RESERVATION_TIMEOUT_DEMO_MS}; // Bu slot için aktif zaman aşımı
    char       assignedUid[24]{0};    // Bu slota atanan yetkili NFC Kart UID'si
    bool       entryAuthorized{false}; // Rezerve kart bariyerden okutuldu mu?
    uint32_t   authorizedAtMs{0};     // NFC onayının verildiği millis() anı

    /**
     * @brief Kalan rezervasyon süresini saniye cinsinden hesaplar
     */
    uint32_t getRemainingTimeSeconds(uint32_t currentMillis) const {
        if (status != SlotStatus::REZERVE) {
            return 0;
        }
        uint32_t elapsed = currentMillis - reservedAtMs;
        if (elapsed >= timeoutDurationMs) {
            return 0;
        }
        return (timeoutDurationMs - elapsed) / 1000;
    }
};

/**
 * @brief Sistem olay kaydı (RAM dostu, heap ayırmayan sabit metinli yapı)
 */
struct EventLog {
    uint32_t  timestampMs{0};
    EventType type{EventType::INFO};
    uint8_t   slotId{0};              // 0 ise genel sistem olayı
    char      message[48]{0};         // Kısa açıklama (örn: "Slot 2 rezerve edildi")
};

/**
 * @brief Sistem yapılandırma parametreleri
 */
struct SystemConfig {
    bool     demoMode{true};                       // true: 20 sn zaman aşımı, false: 15 dk
    uint32_t timeoutSeconds{20};                   // Ayarlanan saniye cinsinden süre
    uint16_t debounceDelayMs{DEFAULT_DEBOUNCE_DELAY_MS}; // Sensör kararlılık filtresi süresi
};

/**
 * @brief Otopark kullanım istatistikleri
 */
struct ParkingStats {
    uint32_t totalReservations{0}; // Toplam yapılan rezervasyon sayısı
    uint32_t totalTimeouts{0};     // Zaman aşımına uğrayan rezervasyon sayısı
    uint32_t totalParked{0};       // Başarıyla park eden toplam araç sayısı
    uint32_t totalWrongParks{0};   // Hatalı / izinsiz park ihlali sayısı
};

// ----------------------------------------------------------------------------
// 4. RING BUFFER (DAİRESEL KUYRUK) - SABİT BELLEK YÖNETİMİ
// ----------------------------------------------------------------------------

/**
 * @brief Olay kayıtlarını dinamik bellek (vector/malloc) kullanmadan tutan sınıf
 */
class EventLogBuffer {
public:
    EventLogBuffer() : _head(0), _count(0) {}

    void add(EventType type, uint8_t slotId, const char* msg, uint32_t nowMs) {
        _logs[_head].timestampMs = nowMs;
        _logs[_head].type = type;
        _logs[_head].slotId = slotId;
        
        // Güvenli string kopyalama (buffer overflow koruması)
        if (msg) {
            strncpy(_logs[_head].message, msg, sizeof(_logs[_head].message) - 1);
            _logs[_head].message[sizeof(_logs[_head].message) - 1] = '\0';
        } else {
            _logs[_head].message[0] = '\0';
        }

        _head = (_head + 1) % MAX_EVENT_LOGS;
        if (_count < MAX_EVENT_LOGS) {
            _count++;
        }
    }

    size_t count() const { return _count; }

    /**
     * @brief En yeniden en eskiye doğru log getirir
     * @param index 0: En son eklenen log
     */
    const EventLog* getFromLatest(size_t index) const {
        if (index >= _count) return nullptr;
        // _head şu an bir sonraki boş yeri gösteriyor
        int actualIdx = (int)_head - 1 - (int)index;
        if (actualIdx < 0) {
            actualIdx += MAX_EVENT_LOGS;
        }
        return &_logs[actualIdx];
    }

    void clear() {
        _head = 0;
        _count = 0;
    }

private:
    EventLog _logs[MAX_EVENT_LOGS];
    size_t   _head;
    size_t   _count;
};

// ----------------------------------------------------------------------------
// 5. TÜM SİSTEM DURUMU (GLOBAL APPLICATION STATE)
// ----------------------------------------------------------------------------

struct GlobalParkingState {
    SlotData       slots[TOTAL_SLOTS];
    SystemConfig   config;
    EventLogBuffer logs;
    RegisteredCard registeredCards[MAX_REGISTERED_CARDS];
    uint8_t        registeredCardCount{0};
    bool           hasWrongParkAlert{false}; // Aktif yanlış park alarmı var mı?
    bool           entryBarrierOpen{false};  // Giriş bariyerinin durumu
    bool           exitBarrierOpen{false};   // Çıkış bariyerinin durumu
    bool           isApMode{true};           // AP modunda mı (true) yoksa STA Wi-Fi bağlı mı (false)?
    ParkingStats   stats;                    // Canlı istatistik sayaçları

    /**
     * @brief Boş slot sayısını döner
     */
    uint8_t getFreeSlotCount() const {
        uint8_t freeCount = 0;
        for (uint8_t i = 0; i < TOTAL_SLOTS; i++) {
            if (slots[i].status == SlotStatus::BOS) {
                freeCount++;
            }
        }
        return freeCount;
    }

    /**
     * @brief Otopark tamamen dolu mu?
     */
    bool isFull() const {
        return getFreeSlotCount() == 0;
    }
};

// ----------------------------------------------------------------------------
// 6. JSON API SÖZLEŞMESİ & SERİLEŞTİRME YARDIMCILARI
// ----------------------------------------------------------------------------

/**
 * @brief GET /api/status çağrısı için JSON çıktısını verilen char dizisine yazar.
 * Bellek güvenliği için snprintf kullanır, dinamik String sınıfı oluşturmaz.
 */
inline size_t serializeStatusJson(const GlobalParkingState& state, uint32_t nowMs, char* outputBuffer, size_t maxLen) {
    if (!outputBuffer || maxLen == 0) return 0;

    int written = snprintf(outputBuffer, maxLen,
        "{\"freeSlots\":%u,\"totalSlots\":%u,\"isFull\":%s,\"isApMode\":%s,\"demoMode\":%s,\"timeoutSec\":%lu,\"wrongPark\":%s,\"barrier\":{\"entry\":%s,\"exit\":%s},\"stats\":{\"reservations\":%lu,\"timeouts\":%lu,\"parked\":%lu,\"wrongParks\":%lu},\"slots\":[",
        state.getFreeSlotCount(),
        TOTAL_SLOTS,
        state.isFull() ? "true" : "false",
        state.isApMode ? "true" : "false",
        state.config.demoMode ? "true" : "false",
        (unsigned long)state.config.timeoutSeconds,
        state.hasWrongParkAlert ? "true" : "false",
        state.entryBarrierOpen ? "true" : "false",
        state.exitBarrierOpen ? "true" : "false",
        (unsigned long)state.stats.totalReservations,
        (unsigned long)state.stats.totalTimeouts,
        (unsigned long)state.stats.totalParked,
        (unsigned long)state.stats.totalWrongParks
    );

    if (written < 0 || (size_t)written >= maxLen) return 0;
    size_t currentLen = (size_t)written;

    // Slotları ekle
    for (uint8_t i = 0; i < TOTAL_SLOTS; i++) {
        const SlotData& s = state.slots[i];
        uint32_t remSec = s.getRemainingTimeSeconds(nowMs);
        
        written = snprintf(outputBuffer + currentLen, maxLen - currentLen,
            "%s{\"id\":%u,\"status\":%u,\"statusText\":\"%s\",\"remainingSec\":%lu,\"assignedCard\":\"%s\"}",
            (i > 0) ? "," : "",
            s.id,
            static_cast<uint8_t>(s.status),
            slotStatusToString(s.status),
            (unsigned long)remSec,
            s.assignedUid
        );

        if (written < 0 || (currentLen + (size_t)written) >= maxLen) break;
        currentLen += (size_t)written;
    }

    // Log dizisi başlangıcı
    written = snprintf(outputBuffer + currentLen, maxLen - currentLen, "],\"logs\":[");
    if (written > 0 && (currentLen + (size_t)written) < maxLen) {
        currentLen += (size_t)written;
    }

    // Logları ekle (en fazla 10 tanesi ağ yükü olmasın diye)
    size_t logLimit = state.logs.count() > 10 ? 10 : state.logs.count();
    for (size_t i = 0; i < logLimit; i++) {
        const EventLog* log = state.logs.getFromLatest(i);
        if (!log) break;

        written = snprintf(outputBuffer + currentLen, maxLen - currentLen,
            "%s{\"time\":%lu,\"slot\":%u,\"type\":\"%s\",\"msg\":\"%s\"}",
            (i > 0) ? "," : "",
            (unsigned long)log->timestampMs,
            log->slotId,
            eventTypeToString(log->type),
            log->message
        );

        if (written < 0 || (currentLen + (size_t)written) >= maxLen) break;
        currentLen += (size_t)written;
    }

    // Kapanış
    written = snprintf(outputBuffer + currentLen, maxLen - currentLen, "]}");
    if (written > 0 && (currentLen + (size_t)written) < maxLen) {
        currentLen += (size_t)written;
    }

    return currentLen;
}

/**
 * @brief GET /api/cards çağrısı için kayıtlı kartları JSON dizisi olarak serileştirir.
 */
inline size_t serializeCardsJson(const GlobalParkingState& state, char* outputBuffer, size_t maxLen) {
    if (!outputBuffer || maxLen == 0) return 0;

    int written = snprintf(outputBuffer, maxLen, "{\"count\":%u,\"cards\":[", state.registeredCardCount);
    if (written < 0 || (size_t)written >= maxLen) return 0;
    size_t currentLen = (size_t)written;

    for (uint8_t i = 0; i < state.registeredCardCount; i++) {
        const RegisteredCard& c = state.registeredCards[i];
        written = snprintf(outputBuffer + currentLen, maxLen - currentLen,
            "%s{\"uid\":\"%s\",\"owner\":\"%s\",\"assignedSlot\":%u}",
            (i > 0) ? "," : "",
            c.uid,
            c.ownerName,
            c.assignedSlotId
        );
        if (written < 0 || (currentLen + (size_t)written) >= maxLen) break;
        currentLen += (size_t)written;
    }

    written = snprintf(outputBuffer + currentLen, maxLen - currentLen, "]}");
    if (written > 0 && (currentLen + (size_t)written) < maxLen) {
        currentLen += (size_t)written;
    }

    return currentLen;
}
