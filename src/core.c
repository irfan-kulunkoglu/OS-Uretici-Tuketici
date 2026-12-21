/*
 * core.c - Sistem yapısının kurulması ve yıkılması
 *
 * Yapılandırmadan okunan tanımlar burada "canlı" nesnelere dönüştürülür:
 * tamponlar için bellek, mutex ve koşul değişkenleri oluşturulur; iş parçacığı
 * kayıtları hazırlanır ve her tamponun üretici / tüketici maskeleri çıkarılır.
 * Bu maskeler kilitlenme dedektörünün "bu bekleyeni kim uyandırabilir?"
 * sorusunu yanıtlamasında kullanılır.
 */
#include "core.h"
#include "buffer.h"

#include <string.h>
#include <time.h>

int sistem_kur(sistem_t *s, const yapilandirma_t *y, int tarama_ms, const char *dot_yolu)
{
    int i, k;

    memset(s, 0, sizeof *s);
    s->yap          = y;
    s->bekletme_ms  = y->bekletme_ms;
    s->tarama_ms    = tarama_ms;
    s->dot_yolu     = dot_yolu;
    s->baslangic_ns = zaman_ns();
    atomic_init(&s->durdur, 0);

    if (pthread_mutex_init(&s->kayit_kilidi, NULL) != 0)
        return -1;

    /* Tamponlar */
    s->tampon_sayisi = y->tampon_sayisi;
    for (i = 0; i < y->tampon_sayisi; i++) {
        if (tampon_baslat(&s->tamponlar[i], i, y->tamponlar[i].ad, y->tamponlar[i].kapasite) != 0)
            return -1;
    }

    /* İş parçacığı kayıtları */
    s->is_sayisi = y->is_sayisi;
    for (i = 0; i < y->is_sayisi; i++) {
        const is_tanimi_t *tanim = &y->isler[i];
        is_parcacigi_t    *is    = &s->isler[i];

        is->no           = i;
        is->sis          = s;
        strcpy(is->ad, tanim->ad);
        is->girdi_sayisi = tanim->girdi_sayisi;
        is->cikti        = tanim->cikti;
        is->aralik_ms    = tanim->aralik_ms;
        for (k = 0; k < tanim->girdi_sayisi; k++)
            is->girdiler[k] = tanim->girdiler[k];

        if (tanim->girdi_sayisi == 0)
            is->rol = ROL_URETICI;
        else if (tanim->cikti < 0)
            is->rol = ROL_TUKETICI;
        else
            is->rol = ROL_DONUSTURUCU;

        is->durum     = D_HAZIRLANIYOR;
        is->bekledigi = -1;
        atomic_init(&is->iptal_istegi, 0);
        atomic_init(&is->uretilen, 0);
        atomic_init(&is->tuketilen, 0);

        /* Her iş parçacığına farklı tohum: zaman ve numaradan türetilir
         * (2654435761 = Knuth'un çarpımsal karma sabiti) */
        rastgele_tohumla(&is->rng, (uint32_t)time(NULL) ^ ((uint32_t)(i + 1) * 2654435761u));

        /* Tampon maskelerini doldur */
        if (is->cikti >= 0)
            s->tamponlar[is->cikti].ureticiler |= BIT(i);
        for (k = 0; k < is->girdi_sayisi; k++)
            s->tamponlar[is->girdiler[k]].tuketiciler |= BIT(i);
    }
    return 0;
}

void sistem_yik(sistem_t *s)
{
    int i;
    for (i = 0; i < s->tampon_sayisi; i++)
        tampon_yik(&s->tamponlar[i]);
    pthread_mutex_destroy(&s->kayit_kilidi);
}

int sistem_durdu_mu(sistem_t *s)
{
    return atomic_load(&s->durdur);
}

const char *durum_adi(is_durumu_t d)
{
    switch (d) {
    case D_HAZIRLANIYOR:   return "hazırlanıyor";
    case D_CALISIYOR:      return "çalışıyor";
    case D_UYUYOR:         return "uyuyor";
    case D_KILIT_BEKLIYOR: return "kilit bekliyor";
    case D_DOLU_BEKLIYOR:  return "dolu tampon bekliyor";
    case D_BOS_BEKLIYOR:   return "boş tampon bekliyor";
    case D_BITTI:          return "bitti";
    }
    return "?";
}

const char *rol_adi(rol_t r)
{
    switch (r) {
    case ROL_URETICI:     return "üretici";
    case ROL_TUKETICI:    return "tüketici";
    case ROL_DONUSTURUCU: return "dönüştürücü";
    }
    return "?";
}

int bloke_durum_mu(is_durumu_t d)
{
    return d == D_KILIT_BEKLIYOR || d == D_DOLU_BEKLIYOR || d == D_BOS_BEKLIYOR;
}
