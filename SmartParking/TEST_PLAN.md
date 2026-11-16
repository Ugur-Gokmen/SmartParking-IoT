# 🚗 Akıllı Otopark - Doğrulama ve Entegrasyon Test Planı

Bu belge, yazılımı %100 tamamlanan **Akıllı Otopark Projesi** için donanım bileşenleri (ESP32, RC522, OLED, Servolar, Sensörler) ulaştığında icra edilecek **kabul ve stres testlerini** içerir.

---

## 📌 BÖLÜM 1: Üç Kritik Çekirdek Doğrulama Testi

### Test 1: Çoklu NFC Kart ve Slot Eşleştirme Testi
* **Amaç:** Farklı kartların doğru rezerve slotlarla eşleştiğini ve yabancı kartların içeri alınmadığını doğrulamak.
* **Adımlar:**
  1. Web arayüzünden **Slot 1** rezerve edilir (Varsayılan atanan kart: `A1 B2 C3 D4`).
  2. RC522 okuyucuya **Kart 2** (`E5 F6 07 18`) okutulur.
     * *Beklenen Sonuç:* Bariyer açılmaz. OLED'de ve Seri Portta "Yetkisiz Kart veya Yer Yok" uyarısı görünür.
  3. RC522 okuyucuya **Kart 1** (`A1 B2 C3 D4`) okutulur.
     * *Beklenen Sonuç:* `ENTRY_ALLOWED` tetiklenir, giriş bariyeri yumuşak hareketle 90° açılır.
     * Araç Slot 1'e park ettiğinde durum `DOLU`ya döner ve bariyer kapanır.

---

### Test 2: 15 Saniyelik İhlal & Yanlış Park Alarmı Testi
* **Amaç:** Yetkisiz araçların veya süresi dolan izinlerin rezerve yeri gasp etmesini engellemek.
* **Adımlar:**
  1. **Slot 2** rezerve edilir (Sarı yanar, 20 sn sayacı başlar).
  2. Giriş bariyerinden kart okutulur (Bariyer açılır, 15 saniyelik park tolerans sayacı başlar).
  3. **15 saniye boyunca kasıtlı olarak park edilmez.**
     * *Beklenen Sonuç:* 15 sn dolunca yetki düşer (`NFC park suresi doldu`).
  4. 16. saniyede araba Slot 2'ye sokulur (Sensör tetiklenir).
     * *Beklenen Sonuç:* Sistem bunu anında `YANLIS_PARK` ilan eder! Buzzer kesintili öter, OLED ekranda tam ekran flaş uyarısı çıkar, web arayüzünde alarm çalar.
  5. Araç slottan çekildiğinde alarm kendiliğinden susar.

---

### Test 3: Tam Dolu Otopark Koruması Testi
* **Amaç:** Kapasite doluyken bariyerin rezervasyonsuz araçlara geçit vermediğini test etmek.
* **Adımlar:**
  1. 4 slotun tamamı park edilerek (veya simülasyonla) `DOLU` / `REZERVE` durumuna getirilir (`freeSlots == 0`).
  2. Kayıtlı fakat rezervasyonsuz bir kart okuyucuya dokundurulur.
     * *Beklenen Sonuç:* Bariyer kesinlikle kımıldamaz. OLED ekranda **"OTOPARK DOLU!"** yazar.
  3. Slot 3 önceden rezerve edilmiş bir araç ise ve kendi kartını okutursa:
     * *Beklenen Sonuç:* Otopark genel olarak dolu olsa dahi, o araç kendi rezerve slotuna gireceği için **bariyer açılır**.

---

## 📌 BÖLÜM 2: Donanım Montaj & Kalibrasyon Testleri

### Test 4: Servo Güç & Açı Kalibrasyonu
* Seri Monitörden `SERVO_TEST` komutu gönderilir.
* Giriş ve çıkış servoları 0° kapalı durumdan 90° açık duruma yumuşak adımlarla geçer, 4 sn bekleyip geri iner.
* Titreme veya ESP32 resetlenmesi kontrol edilir (Servolar ayrı 5V harici kaynaktan ve 470 µF kondansatörle beslenmelidir).

### Test 5: Kalıcı Hafıza (EEPROM/Preferences) Dayanıklılığı
1. Seri Monitörden `ADD_CARD 12 34 56 78 Mehmet` komutu verilir.
2. Web arayüzünden demo süresi 45 saniyeye çekilir.
3. ESP32'nin RST (Reset) butonuna basılarak cihaz yeniden başlatılır.
4. *Beklenen Sonuç:* Kart listesinde Mehmet ve 45 saniye zaman aşımı ayarı silinmeden geri yüklenmelidir.

### Test 6: Wi-Fi Kopma Dayanıklılığı (Offline Resilience)
1. Telefonun hotspot'u kapatılır.
2. Cihaz otomatik olarak Access Point moduna (`Otopark-ESP`) geçer.
3. Wi-Fi tamamen kapalı olsa dahi RC522 kart okuma, slot sensörleri ve bariyerler yerel olarak sıfır gecikmeyle çalışmaya devam eder.
