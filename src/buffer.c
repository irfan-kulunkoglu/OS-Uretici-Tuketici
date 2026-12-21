/*
 * buffer.c - Sınırlı tampon sisteminin gerçekleştirimi
 *
 * KRİTİK BÖLGE
 * ------------
 * halka, bas, kuyruk, adet ve istatistik alanları yalnızca tamponun kendi mutex'i
 * (t->kilit) tutulurken değiştirilir. Böylece iki üretici aynı hücreye yazamaz, iki
 * tüketici aynı öğeyi alamaz (yarış durumu / race condition engellenir).
 *
 * BEKLEME (monitor deseni)
 * ------------------------
 * Üretici tampon doluyken 'dolu_degil' koşul değişkeninde, tüketici tampon boşken
 * 'bos_degil' koşul değişkeninde uyur. Bir öğe eklenince bos_degil, bir öğe alınınca
 * dolu_degil sinyallenir. Her koşul değişkeninde yalnızca tek tür bekleyen
 * bulunduğundan ve her işlem tek bir yer/öğe değiştirdiğinden broadcast yerine
 * signal yeterlidir (gereksiz uyanmalar önlenir).
 */
#include "buffer.h"
#include "logger.h"

#include <stdlib.h>
#include <string.h>

int tampon_baslat(tampon_t *t, int no, char ad, int kapasite)
{
    t->no       = no;
    t->ad       = ad;
    t->kapasite = kapasite;
    t->bas      = 0;
    t->kuyruk   = 0;
    t->sahip    = -1;
    atomic_init(&t->adet, 0);
    atomic_init(&t->kilit_alim, 0);
    atomic_init(&t->cekismeli_alim, 0);

    t->halka = calloc((size_t)kapasite, sizeof(oge_t));
    if (t->halka == NULL)
        return -1;
    if (pthread_mutex_init(&t->kilit, NULL) != 0)
        return -1;
    if (pthread_cond_init(&t->dolu_degil, NULL) != 0)
        return -1;
    if (pthread_cond_init(&t->bos_degil, NULL) != 0)
        return -1;
    return 0;
}

void tampon_yik(tampon_t *t)
{
    pthread_cond_destroy(&t->bos_degil);
    pthread_cond_destroy(&t->dolu_degil);
    pthread_mutex_destroy(&t->kilit);
    free(t->halka);
    t->halka = NULL;
}

int tampon_dolu_mu(tampon_t *t)
{
    return atomic_load(&t->adet) >= t->kapasite;
}

int tampon_bos_mu(tampon_t *t)
{
    return atomic_load(&t->adet) == 0;
}

/* --- Ham halka işlemleri: ÇAĞIRAN t->kilit'i TUTMALIDIR --------------------- */

static void halka_ekle(tampon_t *t, const oge_t *oge)
{
    int yeni_adet;

    t->halka[t->kuyruk]                  = *oge;
    t->halka[t->kuyruk].tampona_giris_ns = zaman_ns();
    t->kuyruk                            = (t->kuyruk + 1) % t->kapasite;
    yeni_adet                            = atomic_fetch_add(&t->adet, 1) + 1;

    t->eklenen++;
    t->giren_toplam += oge->deger;
    if (yeni_adet > t->en_yuksek_adet)
        t->en_yuksek_adet = yeni_adet;
}

static void halka_cikar(tampon_t *t, oge_t *oge)
{
    *oge   = t->halka[t->bas];
    t->bas = (t->bas + 1) % t->kapasite;
    atomic_fetch_sub(&t->adet, 1);

    t->cikarilan++;
    t->cikan_toplam      += oge->deger;
    t->bekleme_toplam_ns += zaman_ns() - oge->tampona_giris_ns;
}

/* --------------------------------------------------------------------------- */

islem_sonucu_t tampon_koy(is_parcacigi_t *is, tampon_t *t, const oge_t *oge)
{
    islem_sonucu_t sonuc = izlenen_kilit_al(is, t);

    if (sonuc != ISLEM_TAMAM)
        return sonuc;

    /* ---- KRİTİK BÖLGE BAŞLANGICI ---- */
    sonuc = izlenen_kosul_bekle(is, t, &t->dolu_degil, tampon_dolu_mu, D_DOLU_BEKLIYOR,
                                &is->dolu_bekleme_ns);
    if (sonuc == ISLEM_TAMAM) {
        halka_ekle(t, oge);
        pthread_cond_signal(&t->bos_degil);     /* bekleyen bir tüketiciyi uyandır */
        gunluk_yaz(GL_VERI, is->rol == ROL_URETICI ? "URETIM" : "AKTARIM",
                   "%s -> %c : %4d  (doluluk %d/%d)", is->ad, t->ad, oge->deger,
                   atomic_load(&t->adet), t->kapasite);
    }
    izlenen_kilit_birak(is, t);
    /* ---- KRİTİK BÖLGE SONU ---- */
    return sonuc;
}

islem_sonucu_t tampon_al(is_parcacigi_t *is, tampon_t *t, oge_t *oge)
{
    islem_sonucu_t sonuc = izlenen_kilit_al(is, t);

    if (sonuc != ISLEM_TAMAM)
        return sonuc;

    /* ---- KRİTİK BÖLGE BAŞLANGICI ---- */
    sonuc = izlenen_kosul_bekle(is, t, &t->bos_degil, tampon_bos_mu, D_BOS_BEKLIYOR,
                                &is->bos_bekleme_ns);
    if (sonuc == ISLEM_TAMAM) {
        halka_cikar(t, oge);
        pthread_cond_signal(&t->dolu_degil);    /* bekleyen bir üreticiyi uyandır */
        gunluk_yaz(GL_VERI, "TUKETIM", "%s <- %c : %4d  (tamponda %.2f ms kaldı, doluluk %d/%d)",
                   is->ad, t->ad, oge->deger, ns_ms(zaman_ns() - oge->tampona_giris_ns),
                   atomic_load(&t->adet), t->kapasite);
    }
    izlenen_kilit_birak(is, t);
    /* ---- KRİTİK BÖLGE SONU ---- */
    return sonuc;
}

/* Alınmış ilk 'adet' kilidi ters sırada bırakır. */
static void kilitleri_birak(is_parcacigi_t *is, int adet)
{
    sistem_t *s = is->sis;
    while (adet-- > 0)
        izlenen_kilit_birak(is, &s->tamponlar[is->girdiler[adet]]);
}

islem_sonucu_t tampon_coklu_al(is_parcacigi_t *is, oge_t *ogeler)
{
    sistem_t *s = is->sis;

    for (;;) {
        int            alinan = 0, i, ilk_bos = -1;
        islem_sonucu_t sonuc;
        uint64_t       t0;

        /* 1) Kilitleri YAZILDIĞI SIRAYLA al. Bu sıra iş parçacıkları arasında
         *    farklıysa (A&B ile B&A) döngüsel bekleme -> kilitlenme oluşabilir.
         *    Kilitlenme ÖNLENMEZ; bilerek oluşmasına izin verilir ve dedektör tespit eder. */
        for (i = 0; i < is->girdi_sayisi; i++) {
            sonuc = izlenen_kilit_al(is, &s->tamponlar[is->girdiler[i]]);
            if (sonuc != ISLEM_TAMAM) {
                /* Kurban seçildik ya da sistem duruyor: elimizdekileri geri ver (rollback) */
                kilitleri_birak(is, alinan);
                return sonuc;
            }
            alinan++;

            /* İlk kilidi tutarken kritik bölgede biraz iş yapıyormuş gibi bekle.
             * Bu "tut ve bekle" süresi kilitlenme penceresini genişletir (Deney 3). */
            if (i == 0 && is->girdi_sayisi > 1 && s->bekletme_ms > 0) {
                gunluk_yaz(GL_KILIT, "KILIT", "%s, %c kilidini tutarken %d ms çalışıyor",
                           is->ad, s->tamponlar[is->girdiler[0]].ad, s->bekletme_ms);
                uyku_ms(s->bekletme_ms);
            }
        }

        /* 2) Tüm kilitler bizde: her tamponda öğe var mı? */
        for (i = 0; i < is->girdi_sayisi; i++) {
            if (tampon_bos_mu(&s->tamponlar[is->girdiler[i]])) {
                ilk_bos = is->girdiler[i];
                break;
            }
        }

        if (ilk_bos < 0) {
            for (i = 0; i < is->girdi_sayisi; i++) {
                tampon_t *t = &s->tamponlar[is->girdiler[i]];
                halka_cikar(t, &ogeler[i]);
                pthread_cond_signal(&t->dolu_degil);
                gunluk_yaz(GL_VERI, "TUKETIM", "%s <- %c : %4d  (çoklu alım %d/%d, doluluk %d/%d)",
                           is->ad, t->ad, ogeler[i].deger, i + 1, is->girdi_sayisi,
                           atomic_load(&t->adet), t->kapasite);
            }
            kilitleri_birak(is, alinan);
            return ISLEM_TAMAM;
        }

        /* 3) En az bir tampon boş. Kilitleri tutarak beklemek diğer herkesi kilitlerdi;
         *    bunun yerine hepsini bırak, kısa süre uyu ve yeniden dene (geri çekilme). */
        kilitleri_birak(is, alinan);
        if (sistem_durdu_mu(s))
            return ISLEM_DURDU;

        t0 = zaman_ns();
        durum_ayarla(is, D_BOS_BEKLIYOR, ilk_bos);
        uyku_ms(COKLU_YENIDEN_DENEME_MS);
        is->bos_bekleme_ns += zaman_ns() - t0;
        durum_ayarla(is, D_CALISIYOR, -1);
    }
}
