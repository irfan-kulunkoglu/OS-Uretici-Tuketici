/*
 * metrics.c - Performans ölçümleri, sonuç raporu ve tutarlılık kontrolü
 *
 * Bu fonksiyonlar TÜM iş parçacıkları sonlandıktan (pthread_join) sonra çağrılır;
 * bu yüzden istatistik alanları kilit almadan güvenle okunabilir.
 */
#include "metrics.h"
#include "logger.h"

#include <stdio.h>
#include <string.h>

void ozet_hesapla(sistem_t *s, double gecen_sn, double cpu_sn, ozet_t *o)
{
    unsigned long long bekleme_sayisi = 0, uctan_uca_adet = 0;
    uint64_t           tampon_bekleme_ns = 0, kilit_bekleme_ns = 0, bloke_ns = 0, uctan_uca_ns = 0;
    int                i;

    memset(o, 0, sizeof *o);
    o->gecen_sn = gecen_sn;
    o->cpu_sn   = cpu_sn;

    for (i = 0; i < s->is_sayisi; i++) {
        is_parcacigi_t    *is = &s->isler[i];
        unsigned long long u  = atomic_load(&is->uretilen);

        if (is->rol == ROL_URETICI)
            o->kaynak_uretim += u;
        else
            o->aktarim += u;
        o->tuketim += atomic_load(&is->tuketilen);
        if (is->rol == ROL_TUKETICI)
            o->cikis += atomic_load(&is->tuketilen);

        o->dusurulen      += is->dusurulen;
        o->iptal          += is->iptal_sayisi;
        o->kilit_alim     += is->kilit_alim;
        o->cekismeli_alim += is->cekismeli_alim;
        kilit_bekleme_ns  += is->kilit_bekleme_ns;
        bloke_ns          += is->kilit_bekleme_ns + is->dolu_bekleme_ns + is->bos_bekleme_ns;
        uctan_uca_ns      += is->uctan_uca_ns;
        uctan_uca_adet    += is->uctan_uca_adet;
    }
    for (i = 0; i < s->tampon_sayisi; i++) {
        tampon_bekleme_ns += s->tamponlar[i].bekleme_toplam_ns;
        bekleme_sayisi    += s->tamponlar[i].cikarilan;
    }

    if (gecen_sn > 0) {
        o->verim_tuketim      = (double)o->tuketim / gecen_sn;
        o->verim_cikis        = (double)o->cikis / gecen_sn;
        o->cpu_yuzde          = 100.0 * cpu_sn / gecen_sn;
        o->cpu_cekirdek_yuzde = o->cpu_yuzde / cekirdek_sayisi();
        o->kilitlenme_dk      = (double)s->kilitlenme_sayisi * 60.0 / gecen_sn;
    }
    o->ort_tampon_bekleme_ms = bekleme_sayisi ? ns_ms(tampon_bekleme_ns) / (double)bekleme_sayisi : 0.0;
    o->ort_kilit_bekleme_ms  = o->cekismeli_alim ? ns_ms(kilit_bekleme_ns) / (double)o->cekismeli_alim : 0.0;
    o->ort_bloke_ms          = s->is_sayisi ? ns_ms(bloke_ns) / s->is_sayisi : 0.0;
    o->bloke_orani           = gecen_sn > 0 ? 100.0 * (o->ort_bloke_ms / 1000.0) / gecen_sn : 0.0;
    o->ort_uctan_uca_ms      = uctan_uca_adet ? ns_ms(uctan_uca_ns) / (double)uctan_uca_adet : 0.0;
    o->cekisme_orani         = o->kilit_alim ? 100.0 * (double)o->cekismeli_alim / (double)o->kilit_alim : 0.0;
    o->ort_tespit_ms         = s->kilitlenme_sayisi ? s->toplam_tespit_ms / (double)s->kilitlenme_sayisi : 0.0;
}

void sonuc_raporu_yazdir(sistem_t *s, const ozet_t *o)
{
    char satir[256];
    int  i;

    gunluk_ham(GL_OZET, "\n############################## SONUÇ RAPORU ##############################\n");
    snprintf(satir, sizeof satir, " Deney: %s   Süre: %.2f sn   İş parçacığı: %d   Tampon: %d\n\n",
             s->yap->deney_adi, o->gecen_sn, s->is_sayisi, s->tampon_sayisi);
    gunluk_ham(GL_OZET, satir);

    /* İş parçacığı tablosu */
    gunluk_ham(GL_OZET, " İş parç. Rol            Üretilen Tüketilen Düşür. İptal  Kilit bkl.  Dolu bkl.   Boş bkl.  Bloke\n");
    gunluk_ham(GL_OZET, "                         (eklenen)   (öğe)                    (ms)       (ms)       (ms)     (%)\n");
    for (i = 0; i < s->is_sayisi; i++) {
        is_parcacigi_t *is    = &s->isler[i];
        uint64_t        bloke = is->kilit_bekleme_ns + is->dolu_bekleme_ns + is->bos_bekleme_ns;

        snprintf(satir, sizeof satir, " %-8s %-13s %9llu %9llu %6llu %5llu %10.1f %10.1f %10.1f %6.1f\n",
                 is->ad, rol_adi(is->rol), (unsigned long long)atomic_load(&is->uretilen),
                 (unsigned long long)atomic_load(&is->tuketilen), is->dusurulen, is->iptal_sayisi,
                 ns_ms(is->kilit_bekleme_ns), ns_ms(is->dolu_bekleme_ns), ns_ms(is->bos_bekleme_ns),
                 o->gecen_sn > 0 ? 100.0 * ns_ms(bloke) / 1000.0 / o->gecen_sn : 0.0);
        gunluk_ham(GL_OZET, satir);
    }

    /* Tampon tablosu */
    gunluk_ham(GL_OZET, "\n Tampon Kapasite  Eklenen Çıkarılan Kalan  En yüksek  Ort. bekleme(ms)  Çekişme(%)\n");
    for (i = 0; i < s->tampon_sayisi; i++) {
        tampon_t          *t    = &s->tamponlar[i];
        unsigned long long alim = atomic_load(&t->kilit_alim);
        unsigned long long cek  = atomic_load(&t->cekismeli_alim);

        snprintf(satir, sizeof satir, "   %c    %8d %8llu %9llu %5d %10d %17.3f %11.2f\n", t->ad,
                 t->kapasite, t->eklenen, t->cikarilan, atomic_load(&t->adet), t->en_yuksek_adet,
                 t->cikarilan ? ns_ms(t->bekleme_toplam_ns) / (double)t->cikarilan : 0.0,
                 alim ? 100.0 * (double)cek / (double)alim : 0.0);
        gunluk_ham(GL_OZET, satir);
    }

    /* Genel metrikler */
    gunluk_ham(GL_OZET, "\n Performans metrikleri\n");
    snprintf(satir, sizeof satir, "   Verim (tüketim)                  : %10.2f öğe/sn  (%llu öğe)\n",
             o->verim_tuketim, o->tuketim);
    gunluk_ham(GL_OZET, satir);
    snprintf(satir, sizeof satir, "   Verim (sistemden çıkış)          : %10.2f öğe/sn  (%llu öğe)\n",
             o->verim_cikis, o->cikis);
    gunluk_ham(GL_OZET, satir);
    snprintf(satir, sizeof satir, "   Üretilen / aktarılan / düşürülen : %llu / %llu / %llu\n", o->kaynak_uretim,
             o->aktarim, o->dusurulen);
    gunluk_ham(GL_OZET, satir);
    snprintf(satir, sizeof satir, "   Ort. tamponda bekleme süresi     : %10.3f ms\n", o->ort_tampon_bekleme_ms);
    gunluk_ham(GL_OZET, satir);
    snprintf(satir, sizeof satir, "   Ort. uçtan uca gecikme           : %10.3f ms\n", o->ort_uctan_uca_ms);
    gunluk_ham(GL_OZET, satir);
    snprintf(satir, sizeof satir, "   Ort. kilit bekleme (çekişmede)   : %10.3f ms  (çekişme oranı %%%.2f)\n",
             o->ort_kilit_bekleme_ms, o->cekisme_orani);
    gunluk_ham(GL_OZET, satir);
    snprintf(satir, sizeof satir, "   Ort. bloke süresi / iş parçacığı : %10.1f ms  (çalışma süresinin %%%.1f'i)\n",
             o->ort_bloke_ms, o->bloke_orani);
    gunluk_ham(GL_OZET, satir);
    snprintf(satir, sizeof satir, "   CPU kullanımı                    : %10.2f %%  (%d çekirdeğe göre %%%.2f, %.2f sn CPU)\n",
             o->cpu_yuzde, cekirdek_sayisi(), o->cpu_cekirdek_yuzde, o->cpu_sn);
    gunluk_ham(GL_OZET, satir);
    snprintf(satir, sizeof satir, "   Kilitlenme sayısı                : %10lu  (kilit sırası: %lu, tampon: %lu)\n",
             s->kilitlenme_sayisi, s->kilit_sirasi_kilitlenmesi, s->tampon_kilitlenmesi);
    gunluk_ham(GL_OZET, satir);
    snprintf(satir, sizeof satir, "   Kilitlenme sıklığı               : %10.2f / dakika  (ort. tespit %.1f ms)\n",
             o->kilitlenme_dk, o->ort_tespit_ms);
    gunluk_ham(GL_OZET, satir);
    if (s->kalici_bekleme) {
        snprintf(satir, sizeof satir, "   Döngüsüz kalıcı bekleme          : %10lu kez\n", s->kalici_bekleme);
        gunluk_ham(GL_OZET, satir);
    }
}

int tutarlilik_kontrolu(sistem_t *s)
{
    int  i, hata = 0;
    char satir[256];

    gunluk_ham(GL_OZET, "\n Senkronizasyon doğruluk kontrolü (her tampon için korunum yasası)\n");
    for (i = 0; i < s->tampon_sayisi; i++) {
        tampon_t  *t        = &s->tamponlar[i];
        int        kalan    = atomic_load(&t->adet);
        long long  kalan_top = 0;
        int        k, gecti;

        for (k = 0; k < kalan; k++)
            kalan_top += t->halka[(t->bas + k) % t->kapasite].deger;

        /* Eklenen her öğe ya çıkarılmış ya da hâlâ tamponda olmalı; değer toplamları da
         * eşleşmeli. Bir yarış durumu öğe kaybettirir ya da çoğaltırsa bu eşitlik bozulur. */
        gecti = (t->eklenen == t->cikarilan + (unsigned long long)kalan) &&
                (t->giren_toplam == t->cikan_toplam + kalan_top) && kalan >= 0 && kalan <= t->kapasite;
        snprintf(satir, sizeof satir,
                 "   %c: eklenen %llu = çıkarılan %llu + kalan %d ; değer toplamı %lld = %lld + %lld  -> %s\n",
                 t->ad, t->eklenen, t->cikarilan, kalan, t->giren_toplam, t->cikan_toplam, kalan_top,
                 gecti ? "GEÇTİ" : "BAŞARISIZ");
        gunluk_ham(GL_OZET, satir);
        if (!gecti)
            hata = 1;
    }
    gunluk_ham(GL_OZET, "##########################################################################\n");
    return hata;
}

int csv_satiri_ekle(const char *yol, sistem_t *s, const ozet_t *o)
{
    FILE *f;
    int   yeni;

    f    = fopen(yol, "r");
    yeni = (f == NULL);
    if (f != NULL)
        fclose(f);

    f = fopen(yol, "a");
    if (f == NULL) {
        perror("CSV dosyası açılamadı");
        return -1;
    }
    if (yeni)
        fprintf(f, "deney,sure_sn,is_parcacigi,uretilen,aktarilan,tuketilen,cikis,dusurulen,"
                   "verim_tuketim_sn,verim_cikis_sn,ort_tampon_bekleme_ms,ort_uctan_uca_ms,"
                   "ort_kilit_bekleme_ms,cekisme_yuzde,ort_bloke_ms,bloke_yuzde,cpu_yuzde,"
                   "kilitlenme,kilitlenme_dk,ort_tespit_ms\n");
    fprintf(f, "%s,%.2f,%d,%llu,%llu,%llu,%llu,%llu,%.2f,%.2f,%.3f,%.3f,%.3f,%.2f,%.1f,%.2f,%.2f,%lu,%.2f,%.1f\n",
            s->yap->deney_adi, o->gecen_sn, s->is_sayisi, o->kaynak_uretim, o->aktarim, o->tuketim, o->cikis,
            o->dusurulen, o->verim_tuketim, o->verim_cikis, o->ort_tampon_bekleme_ms, o->ort_uctan_uca_ms,
            o->ort_kilit_bekleme_ms, o->cekisme_orani, o->ort_bloke_ms, o->bloke_orani, o->cpu_yuzde,
            s->kilitlenme_sayisi, o->kilitlenme_dk, o->ort_tespit_ms);
    fclose(f);
    return 0;
}
