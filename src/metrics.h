/*
 * metrics.h - Performans ölçümleri ve sonuç raporu
 *
 * Ölçülen metrikler (ödevin 2.c bölümü):
 *   - Verim (throughput)            : saniyede tüketilen / sistemden çıkan öğe
 *   - Ortalama bekleme süreleri     : öğenin tamponda bekleme süresi, kilit bekleme süresi
 *   - CPU kullanımı                 : süreç işlemci süresi / duvar saati süresi
 *   - İş parçacığı bloke süreleri   : kilit + dolu tampon + boş tampon beklemeleri
 *   - Kilitlenme sıklığı            : tespit edilen kilitlenme / dakika
 */
#ifndef METRICS_H
#define METRICS_H

#include "core.h"

typedef struct {
    unsigned long long kaynak_uretim;       /* saf üreticilerin eklediği öğe           */
    unsigned long long aktarim;             /* dönüştürücülerin eklediği öğe           */
    unsigned long long tuketim;             /* tüm tüketiciler tarafından alınan öğe    */
    unsigned long long cikis;               /* saf tüketicilerde sistemden çıkan öğe    */
    unsigned long long dusurulen;
    unsigned long long iptal;
    unsigned long long kilit_alim, cekismeli_alim;
    double gecen_sn, cpu_sn, cpu_yuzde, cpu_cekirdek_yuzde;
    double verim_tuketim, verim_cikis;      /* öğe / sn                                */
    double ort_tampon_bekleme_ms;           /* öğenin tamponda geçirdiği ortalama süre  */
    double ort_kilit_bekleme_ms;            /* çekişmeli bir kilit alımında ortalama    */
    double ort_bloke_ms;                    /* iş parçacığı başına toplam bloke süresi  */
    double bloke_orani;                     /* bloke süre / çalışma süresi (%)          */
    double ort_uctan_uca_ms;                /* ilk üretimden son tüketime               */
    double cekisme_orani;                   /* çekişmeli kilit alımı yüzdesi            */
    double kilitlenme_dk;                   /* dakika başına kilitlenme                 */
    double ort_tespit_ms;
} ozet_t;

void ozet_hesapla(sistem_t *s, double gecen_sn, double cpu_sn, ozet_t *o);
void sonuc_raporu_yazdir(sistem_t *s, const ozet_t *o);

/* Tampon başına korunum kontrolü: eklenen = çıkarılan + kalan, değer toplamları da tutarlı.
 * Senkronizasyonun doğruluğunu (kayıp ya da çift öğe olmadığını) gösterir. 0: geçti */
int  tutarlilik_kontrolu(sistem_t *s);

/* Sonuçları CSV dosyasına bir satır olarak ekler (dosya yoksa başlık da yazılır). */
int  csv_satiri_ekle(const char *yol, sistem_t *s, const ozet_t *o);

#endif /* METRICS_H */
