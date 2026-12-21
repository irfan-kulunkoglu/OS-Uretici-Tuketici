/*
 * consumer.c - Tüketici iş parçacığı
 *
 * Aynı fonksiyon üç farklı rolü yürütür (rol yapılandırmadan belirlenir):
 *
 *   A>C1      saf tüketici   : A'dan al, işle (uyu). Öğe sistemden çıkar.
 *   B>C3>A    dönüştürücü    : B'den al, işle, sonucu A'ya ekle (veri hattı).
 *   A&B>C1    çoklu tüketici : A'dan ve B'den birer öğe al, birleştir.
 *
 * "C1:2" değeri, bir öğenin işlenmesinin (hesaplama simülasyonu) 2 ms sürdüğünü
 * belirtir; bu süre uyku_ms ile canlandırılır.
 */
#include "consumer.h"
#include "buffer.h"
#include "core.h"
#include "logger.h"
#include "sync.h"

#include <stdio.h>

/* Basit bir "hesaplama": girdileri tek bir değere indirger. 100003 asal bir sayıdır;
 * sonuç her zaman 0..100002 aralığında kalır. */
static oge_t ogeleri_isle(const oge_t *girdiler, int n)
{
    oge_t sonuc = girdiler[0];
    int   i;

    sonuc.deger = 0;
    for (i = 0; i < n; i++) {
        sonuc.deger = (int)(((long long)sonuc.deger * 31 + girdiler[i].deger) % 100003);
        if (girdiler[i].olusma_ns < sonuc.olusma_ns)
            sonuc.olusma_ns = girdiler[i].olusma_ns;        /* en eski kökeni koru */
        if (girdiler[i].adim > sonuc.adim)
            sonuc.adim = girdiler[i].adim;
    }
    sonuc.adim++;
    return sonuc;
}

void *tuketici_calistir(void *arg)
{
    is_parcacigi_t *is = arg;
    sistem_t       *s  = is->sis;
    oge_t           girdiler[AZAMI_GIRDI];
    char            kaynak[16];
    int             i, uzunluk = 0;

    for (i = 0; i < is->girdi_sayisi; i++)
        uzunluk += snprintf(kaynak + uzunluk, sizeof kaynak - (size_t)uzunluk, "%s%c",
                            i ? "&" : "", s->tamponlar[is->girdiler[i]].ad);

    if (is->cikti >= 0)
        gunluk_yaz(GL_OLAY, "BASLADI", "Dönüştürücü %s: girdi %s, işlem %d ms, çıktı %c",
                   is->ad, kaynak, is->aralik_ms, s->tamponlar[is->cikti].ad);
    else
        gunluk_yaz(GL_OLAY, "BASLADI", "Tüketici %s: girdi %s, her öğe için işlem %d ms", is->ad,
                   kaynak, is->aralik_ms);

    while (!sistem_durdu_mu(s)) {
        islem_sonucu_t sonuc;

        /* 1) Girdi tampon(lar)ından öğe al */
        if (is->girdi_sayisi == 1)
            sonuc = tampon_al(is, &s->tamponlar[is->girdiler[0]], &girdiler[0]);
        else
            sonuc = tampon_coklu_al(is, girdiler);

        if (sonuc == ISLEM_DURDU)
            break;
        if (sonuc == ISLEM_IPTAL) {
            /* Kurban seçildik: kilitler bırakıldı. Aynı çakışmaya hemen yeniden girmemek
             * için rastgele bir süre geri çekil (ethernet'teki geri çekilmeye benzer). */
            int bekle = rastgele_aralik(&is->rng, 1, is->aralik_ms > 1 ? is->aralik_ms : 2);
            is->iptal_sayisi++;
            gunluk_yaz(GL_OLAY, "KURBAN", "%s, %d ms geri çekilip yeniden deneyecek", is->ad, bekle);
            durum_ayarla(is, D_UYUYOR, -1);
            uyku_ms(bekle);
            durum_ayarla(is, D_CALISIYOR, -1);
            continue;
        }
        atomic_fetch_add(&is->tuketilen, (unsigned long long)is->girdi_sayisi);

        /* 2) Hesaplamayı simüle et */
        durum_ayarla(is, D_UYUYOR, -1);
        uyku_ms(is->aralik_ms);
        durum_ayarla(is, D_CALISIYOR, -1);

        if (is->cikti < 0) {
            /* Saf tüketici: öğe sistemden çıkıyor, uçtan uca gecikmeyi kaydet */
            for (i = 0; i < is->girdi_sayisi; i++) {
                is->uctan_uca_ns += zaman_ns() - girdiler[i].olusma_ns;
                is->uctan_uca_adet++;
            }
            continue;
        }

        /* 3) Dönüştürücü: işlenmiş öğeyi çıktı tamponuna ekle */
        {
            oge_t yeni = ogeleri_isle(girdiler, is->girdi_sayisi);

            sonuc = tampon_koy(is, &s->tamponlar[is->cikti], &yeni);
            if (sonuc == ISLEM_TAMAM) {
                atomic_fetch_add(&is->uretilen, 1);
            } else if (sonuc == ISLEM_IPTAL) {
                /* Elimizdeki öğeyi bırakıyoruz: böylece girdi tamponumuzdan yeniden
                 * tüketebilir ve onu bekleyenlere yer açabiliriz (döngü kırılır). */
                is->iptal_sayisi++;
                is->dusurulen++;
                gunluk_yaz(GL_OLAY, "KURBAN", "%s, %d değerli öğeyi düşürdü (çıktı tamponu %c dolu)",
                           is->ad, yeni.deger, s->tamponlar[is->cikti].ad);
            } else {
                break;
            }
        }
    }

    durum_ayarla(is, D_BITTI, -1);
    gunluk_yaz(GL_OLAY, "BITTI", "%s sonlandı (%llu öğe tüketti, %llu öğe aktardı)", is->ad,
               (unsigned long long)atomic_load(&is->tuketilen),
               (unsigned long long)atomic_load(&is->uretilen));
    return NULL;
}
