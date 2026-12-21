/*
 * sync.c - İzlenen senkronizasyon katmanının gerçekleştirimi
 *
 * KAYIT SIRASI HAKKINDA ÖNEMLİ NOT
 * --------------------------------
 * Kayıt defterindeki "sahip" alanı ile gerçek mutex durumu arasında kısa anlar için
 * fark olabilir (ör. mutex alındı ama kayıt henüz güncellenmedi). Bu farklar BİLİNÇLİ
 * olarak hep "güvenli" yöndedir:
 *   - alırken : önce mutex alınır, SONRA sahip yazılır
 *   - bırakırken: önce sahip silinir, SONRA mutex bırakılır
 * Yani dedektör bir kilidi gerçekte olduğundan daha az süre "tutulmuş" görür. Sahibi
 * görünmeyen bir kilidi bekleyen iş parçacığı "ilerleyebilir" sayılır. Bu sayede
 * yanlış kilitlenme alarmı (false positive) üretilmez; gerçek bir kilitlenme ise
 * kalıcı olduğundan bir sonraki taramada mutlaka görülür.
 */
#include "sync.h"
#include "logger.h"

#include <errno.h>
#include <string.h>

void durum_ayarla(is_parcacigi_t *is, is_durumu_t yeni, int bekledigi)
{
    sistem_t *s = is->sis;

    pthread_mutex_lock(&s->kayit_kilidi);
    is->durum     = yeni;
    is->bekledigi = bekledigi;
    if (bloke_durum_mu(yeni))
        is->blok_bas_ns = zaman_ns();
    is->ilerleme++;
    pthread_mutex_unlock(&s->kayit_kilidi);
}

/* Kilit alındıktan hemen sonra çağrılır: sahipliği kayda geçirir ve istatistik tutar. */
static void kilidi_sahiplen(is_parcacigi_t *is, tampon_t *t, int cekismeli)
{
    sistem_t *s = is->sis;

    pthread_mutex_lock(&s->kayit_kilidi);
    t->sahip              = is->no;
    is->tutulan_kilitler |= 1u << t->no;
    is->durum             = D_CALISIYOR;
    is->bekledigi         = -1;
    is->ilerleme++;
    /* Beklemeden başarıyla çıktık; varsa eskimiş bir iptal isteğini temizle */
    atomic_store(&is->iptal_istegi, 0);
    pthread_mutex_unlock(&s->kayit_kilidi);

    is->kilit_alim++;
    atomic_fetch_add(&t->kilit_alim, 1);
    if (cekismeli) {
        is->cekismeli_alim++;
        atomic_fetch_add(&t->cekismeli_alim, 1);
    }
    gunluk_yaz(GL_KILIT, "KILIT", "%s, %c kilidini aldı%s", is->ad, t->ad,
               cekismeli ? " (bekledikten sonra)" : "");
}

islem_sonucu_t izlenen_kilit_al(is_parcacigi_t *is, tampon_t *t)
{
    sistem_t *s = is->sis;
    uint64_t  t0;
    int       sahip, sonuc;

    /* 1) HIZLI YOL: kilit boştaysa beklemeden al (çekişme yok) */
    if (pthread_mutex_trylock(&t->kilit) == 0) {
        kilidi_sahiplen(is, t, 0);
        return ISLEM_TAMAM;
    }

    /* 2) YAVAŞ YOL: kilit başka bir iş parçacığında -> KAYNAK ÇEKİŞMESİ.
     *    Önce beklediğimizi kayda geçir ki dedektör bekleme grafiğine bu kenarı eklesin. */
    t0 = zaman_ns();
    pthread_mutex_lock(&s->kayit_kilidi);
    sahip           = t->sahip;
    is->durum       = D_KILIT_BEKLIYOR;
    is->bekledigi   = t->no;
    is->blok_bas_ns = t0;
    is->ilerleme++;
    pthread_mutex_unlock(&s->kayit_kilidi);

    gunluk_yaz(GL_KILIT, "BEKLEME", "%s, %c kilidini bekliyor (sahibi: %s)", is->ad, t->ad,
               sahip >= 0 ? s->isler[sahip].ad : "-");

    /* Zaman aşımlı denemeler: her KILIT_YOKLAMA_MS'de bir uyanıp durdurma ve
     * iptal (kurban seçilme) isteklerini kontrol ederiz. Düz pthread_mutex_lock
     * kullansaydık kilitlenen iş parçacığı sonsuza dek orada kalırdı. */
    for (;;) {
        struct timespec son;

        mutlak_zaman_hesapla(&son, KILIT_YOKLAMA_MS);
        sonuc = pthread_mutex_timedlock(&t->kilit, &son);
        if (sonuc == 0)
            break;

        if (sonuc != ETIMEDOUT) {
            gunluk_yaz(GL_OLAY, "HATA", "%s: pthread_mutex_timedlock başarısız: %s", is->ad,
                       strerror(sonuc));
            is->kilit_bekleme_ns += zaman_ns() - t0;
            durum_ayarla(is, D_CALISIYOR, -1);
            return ISLEM_DURDU;
        }
        if (sistem_durdu_mu(s)) {
            is->kilit_bekleme_ns += zaman_ns() - t0;
            durum_ayarla(is, D_CALISIYOR, -1);
            return ISLEM_DURDU;
        }
        if (atomic_exchange(&is->iptal_istegi, 0)) {
            is->kilit_bekleme_ns += zaman_ns() - t0;
            durum_ayarla(is, D_CALISIYOR, -1);
            gunluk_yaz(GL_OLAY, "KURBAN", "%s, %c kilidini beklemeyi bıraktı (kilitlenme çözümü)",
                       is->ad, t->ad);
            return ISLEM_IPTAL;
        }
    }

    is->kilit_bekleme_ns += zaman_ns() - t0;
    kilidi_sahiplen(is, t, 1);
    return ISLEM_TAMAM;
}

void izlenen_kilit_birak(is_parcacigi_t *is, tampon_t *t)
{
    sistem_t *s = is->sis;

    /* Günlüğü mutex'i bırakmadan ÖNCE yaz: böylece günlükte "bıraktı" satırı,
     * kilidi bir sonraki alanın "aldı" satırından her zaman önce gelir. */
    gunluk_yaz(GL_KILIT, "KILIT", "%s, %c kilidini bıraktı", is->ad, t->ad);

    pthread_mutex_lock(&s->kayit_kilidi);
    t->sahip              = -1;
    is->tutulan_kilitler &= ~(1u << t->no);
    is->ilerleme++;
    pthread_mutex_unlock(&s->kayit_kilidi);

    pthread_mutex_unlock(&t->kilit);
}

islem_sonucu_t izlenen_kosul_bekle(is_parcacigi_t *is, tampon_t *t, pthread_cond_t *kv,
                                   int (*kosul)(tampon_t *), is_durumu_t neden,
                                   uint64_t *sure_sayaci)
{
    sistem_t      *s     = is->sis;
    islem_sonucu_t sonuc = ISLEM_TAMAM;
    uint64_t       t0;

    if (!kosul(t))
        return ISLEM_TAMAM;     /* beklemeye gerek yok */

    t0 = zaman_ns();
    gunluk_yaz(GL_KILIT, "BEKLEME", "%s: %c tamponu %s, %c kilidini bırakıp koşul değişkeninde bekliyor",
               is->ad, t->ad, neden == D_DOLU_BEKLIYOR ? "DOLU" : "BOŞ", t->ad);

    /* pthread_cond_timedwait mutex'i atomik olarak bırakır: kayıtta da sahipliği kaldır */
    pthread_mutex_lock(&s->kayit_kilidi);
    t->sahip              = -1;
    is->tutulan_kilitler &= ~(1u << t->no);
    is->durum             = neden;
    is->bekledigi         = t->no;
    is->blok_bas_ns       = t0;
    is->ilerleme++;
    pthread_mutex_unlock(&s->kayit_kilidi);

    /* Koşul değişkenlerinde "sahte uyanma" (spurious wakeup) olabileceğinden koşul
     * her uyanışta bir döngü içinde yeniden kontrol edilir. */
    while (kosul(t)) {
        struct timespec son;

        if (sistem_durdu_mu(s)) {
            sonuc = ISLEM_DURDU;
            break;
        }
        if (atomic_exchange(&is->iptal_istegi, 0)) {
            sonuc = ISLEM_IPTAL;
            break;
        }
        mutlak_zaman_hesapla(&son, KOSUL_YOKLAMA_MS);
        pthread_cond_timedwait(kv, &t->kilit, &son);
    }

    *sure_sayaci += zaman_ns() - t0;
    is->bloke_olay++;

    /* Buraya gelindiğinde mutex yeniden bizde: sahipliği kayda geri yaz */
    pthread_mutex_lock(&s->kayit_kilidi);
    t->sahip              = is->no;
    is->tutulan_kilitler |= 1u << t->no;
    is->durum             = D_CALISIYOR;
    is->bekledigi         = -1;
    is->ilerleme++;
    if (sonuc == ISLEM_TAMAM)
        atomic_store(&is->iptal_istegi, 0);
    pthread_mutex_unlock(&s->kayit_kilidi);

    if (sonuc == ISLEM_IPTAL)
        gunluk_yaz(GL_OLAY, "KURBAN", "%s, %c tamponundaki beklemeyi bıraktı (kilitlenme çözümü)",
                   is->ad, t->ad);
    else
        gunluk_yaz(GL_KILIT, "KILIT", "%s uyandı, %c kilidini yeniden aldı", is->ad, t->ad);
    return sonuc;
}
