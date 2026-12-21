/*
 * producer.c - Üretici iş parçacığı
 *
 * Döngü:
 *   1. aralik_ms kadar uyu            (yapılandırmadaki "P1:2" değeri)
 *   2. rastgele bir tamsayı üret
 *   3. çıktı tamponuna ekle           (tampon doluysa tampon_koy içinde bekler)
 *
 * Kilitlenme çözümü sırasında kurban seçilirse elindeki öğeyi düşürür (atar) ve
 * döngüye devam eder; bu, beklediği kaynağı serbest bırakıp diğerlerinin ilerlemesini sağlar.
 */
#include "producer.h"
#include "buffer.h"
#include "core.h"
#include "logger.h"
#include "sync.h"

void *uretici_calistir(void *arg)
{
    is_parcacigi_t *is    = arg;
    sistem_t       *s     = is->sis;
    tampon_t       *hedef = &s->tamponlar[is->cikti];

    gunluk_yaz(GL_OLAY, "BASLADI", "Üretici %s: her %d ms'de bir öğe, çıktı %c",
               is->ad, is->aralik_ms, hedef->ad);

    while (!sistem_durdu_mu(s)) {
        oge_t          oge;
        islem_sonucu_t sonuc;

        /* Üretim aralığı: sleep ailesinden nanosleep ile */
        durum_ayarla(is, D_UYUYOR, -1);
        uyku_ms(is->aralik_ms);
        durum_ayarla(is, D_CALISIYOR, -1);
        if (sistem_durdu_mu(s))
            break;

        oge.deger            = rastgele_aralik(&is->rng, 1, 9999);
        oge.kaynak           = is->no;
        oge.adim             = 0;
        oge.olusma_ns        = zaman_ns();
        oge.tampona_giris_ns = oge.olusma_ns;

        sonuc = tampon_koy(is, hedef, &oge);
        if (sonuc == ISLEM_TAMAM) {
            atomic_fetch_add(&is->uretilen, 1);
        } else if (sonuc == ISLEM_IPTAL) {
            is->iptal_sayisi++;
            is->dusurulen++;
            gunluk_yaz(GL_OLAY, "KURBAN", "%s, %d değerli öğeyi düşürdü ve devam ediyor", is->ad,
                       oge.deger);
        } else {
            break;      /* ISLEM_DURDU */
        }
    }

    durum_ayarla(is, D_BITTI, -1);
    gunluk_yaz(GL_OLAY, "BITTI", "Üretici %s sonlandı (%llu öğe üretti)", is->ad,
               (unsigned long long)atomic_load(&is->uretilen));
    return NULL;
}
