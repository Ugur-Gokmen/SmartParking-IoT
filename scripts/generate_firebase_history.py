#!/usr/bin/env python3
"""
SmartParking-IoT: 6 Aylik (180 Gun) Gercekci Otopark Gecmis Verisi Ureteci
-------------------------------------------------------------------------
- Cikti 1: scripts/firebase_gecmis_6ay.json (Firebase /gecmis dugumu icin)
- Cikti 2: scripts/rapor_gunluk_ozet.csv   (Gunluk rapor/Excel grafikleri icin)
- Cikti 3: scripts/rapor_aylik_ozet.csv    (Aylik karsilastirma grafikleri icin)
- Opsiyonel: --upload parametresi ile Firebase RTDB /gecmis.json ucuna yukler.
  (/otopark altindaki canli ESP32 verisine kesinlikle dokunmaz.)
"""

import argparse
import csv
import datetime as dt
import json
import os
import random
import urllib.request
import urllib.error

FIREBASE_DB_URL = "https://smartparking-iot-43f21-default-rtdb.firebaseio.com"
TOTAL_SLOTS = 4
DAYS = 180
END_DATE = dt.date(2026, 12, 11)  # Firebase ekranindaki son veri tarihiyle uyumlu

CARDS = [
    ("A1 B2 C3 D4", "Demo Surucu 1"),
    ("E5 F6 07 18", "Demo Surucu 2"),
    ("11 22 33 44", "Ahmet Yilmaz"),
    ("55 66 77 88", "Zeynep Kaya"),
    ("9A BC DE F0", "Mehmet Demir"),
    ("04 A1 B2 C3 D4 E5 F6", "Elif Sahin"),
]
UNKNOWN_CARDS = ["FF FF FF FF", "DE AD BE EF", "12 34 56 78"]

MONTH_NAMES_TR = {
    6: "2026-06 (Haziran)",
    7: "2026-07 (Temmuz)",
    8: "2026-08 (Agustos)",
    9: "2026-09 (Eylul)",
    10: "2026-10 (Ekim)",
    11: "2026-11 (Kasim)",
    12: "2026-12 (Aralik)",
}


def seasonal_factor(cur_date: dt.date) -> float:
    """Yaz doneminde daha sakin, Eylul-Aralik doneminde daha yogun trafik carpani."""
    factors = {
        6: 0.78,   # Haziran (yaz baslangici)
        7: 0.68,   # Temmuz (yaz tatili)
        8: 0.72,   # Agustos
        9: 0.90,   # Eylul (okul/is donemi acilisi)
        10: 1.00,  # Ekim (tam yogunluk)
        11: 1.05,  # Kasim (pik yogunluk)
        12: 1.08,  # Aralik
    }
    return factors.get(cur_date.month, 1.0)


def hourly_demand_weight(hour: int, is_weekend: bool, season_mult: float) -> float:
    """Saat, gun tipi ve mevsime gore 0..1 arasi doluluk olasiligi."""
    if not is_weekend:
        profile = {
            0: 0.08, 1: 0.06, 2: 0.05, 3: 0.05, 4: 0.06, 5: 0.12,
            6: 0.25, 7: 0.52, 8: 0.82, 9: 0.92, 10: 0.88, 11: 0.84,
            12: 0.78, 13: 0.85, 14: 0.90, 15: 0.86, 16: 0.82, 17: 0.74,
            18: 0.58, 19: 0.45, 20: 0.35, 21: 0.25, 22: 0.18, 23: 0.12,
        }
    else:
        profile = {
            0: 0.10, 1: 0.08, 2: 0.06, 3: 0.05, 4: 0.05, 5: 0.08,
            6: 0.12, 7: 0.20, 8: 0.32, 9: 0.45, 10: 0.58, 11: 0.68,
            12: 0.74, 13: 0.78, 14: 0.80, 15: 0.76, 16: 0.72, 17: 0.65,
            18: 0.56, 19: 0.48, 20: 0.38, 21: 0.28, 22: 0.20, 23: 0.14,
        }
    return min(0.96, profile[hour] * season_mult)


def to_epoch_ms(dtime: dt.datetime) -> int:
    # UTC+3 Turkiye yerel saati
    tz = dt.timezone(dt.timedelta(hours=3))
    return int(dtime.replace(tzinfo=tz).timestamp() * 1000)


def generate_dataset(seed: int = 313):
    rng = random.Random(seed)
    start_date = END_DATE - dt.timedelta(days=DAYS - 1)

    gunluk = {}
    aylik_acc = {}
    saatlik = {}
    olaylar = {}

    total_parked = 0
    total_reservations = 0
    total_timeouts = 0
    total_cancellations = 0
    total_wrong_parks = 0
    total_denied = 0
    total_stay_min_sum = 0
    total_occupancy_pct_sum = 0.0
    hour_occupancy_acc = [0.0] * 24

    for day_idx in range(DAYS):
        cur_date = start_date + dt.timedelta(days=day_idx)
        date_key = cur_date.isoformat()
        month_key = cur_date.strftime("%Y-%m")
        is_weekend = cur_date.weekday() >= 5
        season_mult = seasonal_factor(cur_date)

        if month_key not in aylik_acc:
            aylik_acc[month_key] = {
                "ay": month_key,
                "ayAdi": MONTH_NAMES_TR.get(cur_date.month, month_key),
                "gunSayisi": 0,
                "parked": 0,
                "reservations": 0,
                "timeouts": 0,
                "cancellations": 0,
                "wrongParks": 0,
                "entryDenied": 0,
                "occPctSum": 0.0,
                "stayMinSum": 0,
            }

        day_parked = 0
        day_reservations = 0
        day_timeouts = 0
        day_cancellations = 0
        day_wrong_parks = 0
        day_denied = 0
        day_stay_sum = 0
        day_occ_pct_sum = 0.0
        peak_hour = 9
        peak_occ = -1

        saatlik[date_key] = {}
        olaylar[date_key] = {}
        ev_seq = 0

        def add_event(ts_dt: dt.datetime, slot: int, ev_type: str, msg: str, card_uid: str = "", stay_min: int = 0):
            nonlocal ev_seq
            ev_seq += 1
            k = f"{ts_dt.strftime('%H-%M-%S')}_{ev_seq:02d}"
            item = {
                "ts": to_epoch_ms(ts_dt),
                "tarihSaat": ts_dt.strftime("%Y-%m-%d %H:%M:%S"),
                "slot": slot,
                "type": ev_type,
                "msg": msg,
            }
            if card_uid:
                item["cardUid"] = card_uid
            if stay_min > 0:
                item["stayMin"] = stay_min
            olaylar[date_key][k] = item

        for hour in range(24):
            base_w = hourly_demand_weight(hour, is_weekend, season_mult)
            occupied = 0
            reserved = 0
            wrong = 0
            for _ in range(TOTAL_SLOTS):
                r = rng.random()
                if r < base_w * 0.78:
                    occupied += 1
                elif r < base_w * 0.94:
                    reserved += 1
            if occupied > 0 and rng.random() < 0.015:
                wrong = 1
                occupied -= 1

            free_slots = max(0, TOTAL_SLOTS - occupied - reserved - wrong)
            occ_pct = round(((occupied + wrong) / TOTAL_SLOTS) * 100.0, 1)
            day_occ_pct_sum += occ_pct
            hour_occupancy_acc[hour] += occ_pct
            if occupied + wrong > peak_occ:
                peak_occ = occupied + wrong
                peak_hour = hour

            snap_dt = dt.datetime.combine(cur_date, dt.time(hour, 30, 0))
            saatlik[date_key][f"{hour:02d}"] = {
                "ts": to_epoch_ms(snap_dt),
                "freeSlots": free_slots,
                "occupiedSlots": occupied,
                "reservedSlots": reserved,
                "wrongParkCount": wrong,
                "occupancyPct": occ_pct,
            }

            num_cycles = 0
            if base_w >= 0.70:
                num_cycles = rng.choice([1, 2, 2, 3])
            elif base_w >= 0.30:
                num_cycles = rng.choice([0, 1, 1])
            elif rng.random() < base_w:
                num_cycles = 1

            for _ in range(num_cycles):
                slot = rng.randint(1, TOTAL_SLOTS)
                card_uid, _ = rng.choice(CARDS)
                m_start = rng.randint(2, 40)
                t0 = dt.datetime.combine(cur_date, dt.time(hour, m_start, rng.randint(0, 50)))

                roll = rng.random()
                if roll < 0.42:
                    day_reservations += 1
                    add_event(t0, slot, "REZERVE", f"Slot {slot} rezerve edildi (Kart: {card_uid})", card_uid)
                    t_entry = t0 + dt.timedelta(minutes=rng.randint(2, 10), seconds=rng.randint(5, 45))
                    add_event(t_entry, slot, "GIRIS_ONAY", f"NFC Onay: Rezerve Kart! Slot {slot} acildi", card_uid)
                    add_event(t_entry + dt.timedelta(seconds=6), slot, "PARK_EDILDI", f"Slot {slot} rezerve arac park etti", card_uid)
                    stay = rng.randint(25, 185)
                    day_parked += 1
                    day_stay_sum += stay
                    add_event(t_entry + dt.timedelta(minutes=stay), slot, "CIKIS_YAPILDI", f"Slot {slot} araci ayrildi, yer bos", card_uid, stay)

                elif roll < 0.84:
                    add_event(t0, 0, "GIRIS_ONAY", "Yetkili Kart: Bos yere giris izni", card_uid)
                    add_event(t0 + dt.timedelta(seconds=7), slot, "PARK_EDILDI", f"Slot {slot} dogrudan park edildi", card_uid)
                    stay = rng.randint(20, 160)
                    day_parked += 1
                    day_stay_sum += stay
                    add_event(t0 + dt.timedelta(minutes=stay), slot, "CIKIS_YAPILDI", f"Slot {slot} araci ayrildi, yer bos", card_uid, stay)

                elif roll < 0.93:
                    day_reservations += 1
                    add_event(t0, slot, "REZERVE", f"Slot {slot} rezerve edildi (Kart: {card_uid})", card_uid)
                    if rng.random() < 0.65:
                        day_timeouts += 1
                        add_event(t0 + dt.timedelta(minutes=15), slot, "ZAMAN_ASIMI", f"Slot {slot} rezervasyon suresi DOLDU!", card_uid)
                    else:
                        day_cancellations += 1
                        add_event(t0 + dt.timedelta(minutes=rng.randint(2, 8)), slot, "IPTAL", f"Slot {slot} rezervasyonu iptal edildi", card_uid)

                elif roll < 0.97:
                    day_reservations += 1
                    day_wrong_parks += 1
                    add_event(t0, slot, "REZERVE", f"Slot {slot} rezerve edildi (Kart: {card_uid})", card_uid)
                    t_alarm = t0 + dt.timedelta(minutes=rng.randint(1, 5))
                    add_event(t_alarm, slot, "YANLIS_PARK", f"ALARM: Slot {slot} izinsiz/yanlis park!")
                    add_event(t_alarm + dt.timedelta(minutes=rng.randint(1, 4)), slot, "BILGI", f"Slot {slot} hatali arac ayrildi")

                else:
                    day_denied += 1
                    bad_uid = rng.choice(UNKNOWN_CARDS)
                    add_event(t0, 0, "GIRIS_RET", "Yetkisiz NFC Kart Reddedildi!", bad_uid)

        avg_occ = round(day_occ_pct_sum / 24.0, 1)
        avg_stay = round(day_stay_sum / day_parked, 1) if day_parked > 0 else 0.0

        gunluk[date_key] = {
            "tarih": date_key,
            "ay": month_key,
            "gunTipi": "Hafta Sonu" if is_weekend else "Hafta Ici",
            "parked": day_parked,
            "reservations": day_reservations,
            "timeouts": day_timeouts,
            "cancellations": day_cancellations,
            "wrongParks": day_wrong_parks,
            "entryDenied": day_denied,
            "avgOccupancyPct": avg_occ,
            "avgStayMin": avg_stay,
            "peakHour": f"{peak_hour:02d}:00",
        }

        m_acc = aylik_acc[month_key]
        m_acc["gunSayisi"] += 1
        m_acc["parked"] += day_parked
        m_acc["reservations"] += day_reservations
        m_acc["timeouts"] += day_timeouts
        m_acc["cancellations"] += day_cancellations
        m_acc["wrongParks"] += day_wrong_parks
        m_acc["entryDenied"] += day_denied
        m_acc["occPctSum"] += avg_occ
        m_acc["stayMinSum"] += day_stay_sum

        total_parked += day_parked
        total_reservations += day_reservations
        total_timeouts += day_timeouts
        total_cancellations += day_cancellations
        total_wrong_parks += day_wrong_parks
        total_denied += day_denied
        total_stay_min_sum += day_stay_sum
        total_occupancy_pct_sum += avg_occ

    aylik = {}
    for m_key, m_acc in sorted(aylik_acc.items()):
        aylik[m_key] = {
            "ay": m_key,
            "ayAdi": m_acc["ayAdi"],
            "gunSayisi": m_acc["gunSayisi"],
            "parked": m_acc["parked"],
            "reservations": m_acc["reservations"],
            "timeouts": m_acc["timeouts"],
            "cancellations": m_acc["cancellations"],
            "wrongParks": m_acc["wrongParks"],
            "entryDenied": m_acc["entryDenied"],
            "avgOccupancyPct": round(m_acc["occPctSum"] / m_acc["gunSayisi"], 1),
            "avgStayMin": round(m_acc["stayMinSum"] / m_acc["parked"], 1) if m_acc["parked"] > 0 else 0.0,
        }

    peak_global_hour = max(range(24), key=lambda h: hour_occupancy_acc[h])
    ozet = {
        "baslangicTarihi": start_date.isoformat(),
        "bitisTarihi": END_DATE.isoformat(),
        "toplamGun": DAYS,
        "toplamAy": len(aylik),
        "toplamSlot": TOTAL_SLOTS,
        "toplamPark": total_parked,
        "toplamRezervasyon": total_reservations,
        "toplamZamanAsimi": total_timeouts,
        "toplamIptal": total_cancellations,
        "toplamYanlisPark": total_wrong_parks,
        "toplamGirisRet": total_denied,
        "ortalamaDolulukPct": round(total_occupancy_pct_sum / DAYS, 1),
        "ortalamaKalisDk": round(total_stay_min_sum / total_parked, 1) if total_parked > 0 else 0.0,
        "enYogunSaat": f"{peak_global_hour:02d}:00 - {peak_global_hour + 1:02d}:00",
        "toplamOlayKaydi": sum(len(v) for v in olaylar.values()),
    }

    return {
        "ozet": ozet,
        "aylik": aylik,
        "gunluk": gunluk,
        "saatlik": saatlik,
        "olaylar": olaylar,
    }


def upload_to_firebase(payload: dict):
    url = f"{FIREBASE_DB_URL}/gecmis.json"
    body = json.dumps(payload, ensure_ascii=False).encode("utf-8")
    req = urllib.request.Request(
        url,
        data=body,
        method="PUT",
        headers={"Content-Type": "application/json; charset=utf-8"},
    )
    print(f"[YUKLEME] {url} adresine {len(body) / 1024:.1f} KB gonderiliyor...")
    try:
        with urllib.request.urlopen(req, timeout=60) as resp:
            print(f"[BASARILI] HTTP {resp.status} - 6 aylik gecmis verisi /gecmis dugumune yuklendi!")
    except urllib.error.HTTPError as e:
        print(f"[HATA] HTTP {e.code}: {e.read().decode('utf-8', errors='ignore')}")
        raise SystemExit(1)
    except Exception as e:
        print(f"[HATA] Baglanti hatasi: {e}")
        raise SystemExit(1)


def main():
    parser = argparse.ArgumentParser(description="SmartParking-IoT 6 aylik Firebase gecmis verisi uretici")
    parser.add_argument("--upload", action="store_true", help="Uretilen veriyi dogrudan Firebase /gecmis.json altina yukler")
    args = parser.parse_args()

    out_dir = os.path.dirname(os.path.abspath(__file__))
    json_path = os.path.join(out_dir, "firebase_gecmis_6ay.json")
    csv_daily_path = os.path.join(out_dir, "rapor_gunluk_ozet.csv")
    csv_monthly_path = os.path.join(out_dir, "rapor_aylik_ozet.csv")

    data = generate_dataset()

    with open(json_path, "w", encoding="utf-8") as f:
        json.dump(data, f, ensure_ascii=False, indent=2)

    with open(csv_daily_path, "w", encoding="utf-8", newline="") as f:
        fields = [
            "tarih", "ay", "gunTipi", "parked", "reservations", "timeouts",
            "cancellations", "wrongParks", "entryDenied", "avgOccupancyPct",
            "avgStayMin", "peakHour",
        ]
        writer = csv.DictWriter(f, fieldnames=fields)
        writer.writeheader()
        for date_key in sorted(data["gunluk"].keys()):
            writer.writerow(data["gunluk"][date_key])

    with open(csv_monthly_path, "w", encoding="utf-8", newline="") as f:
        fields = [
            "ay", "ayAdi", "gunSayisi", "parked", "reservations", "timeouts",
            "cancellations", "wrongParks", "entryDenied", "avgOccupancyPct", "avgStayMin",
        ]
        writer = csv.DictWriter(f, fieldnames=fields)
        writer.writeheader()
        for m_key in sorted(data["aylik"].keys()):
            writer.writerow(data["aylik"][m_key])

    size_kb = os.path.getsize(json_path) / 1024.0
    print(f"[TAMAM] JSON olusturuldu      : {json_path} ({size_kb:.1f} KB)")
    print(f"[TAMAM] Gunluk CSV olusturuldu: {csv_daily_path}")
    print(f"[TAMAM] Aylik CSV olusturuldu : {csv_monthly_path}")
    print("[OZET]", json.dumps(data["ozet"], ensure_ascii=False, indent=2))

    if args.upload:
        upload_to_firebase(data)


if __name__ == "__main__":
    main()
