/*
 * deadlock.c - Kilitlenme tespit ve izleme modülünün gerçekleştirimi
 *
 * 1) BEKLEME GRAFİĞİ (wait-for graph)
 * -----------------------------------
 * Düğümler iş parçacıklarıdır. Bloke olmuş bir T iş parçacığından, T'yi
 * UYANDIRABİLECEK her iş parçacığına bir kenar çizilir:
 *
 *   T, X kilidini bekliyor        -> X'in sahibi                (tek kenar, AND modeli)
 *   T, X dolu diye bekliyor       -> X'ten tüketen herkes       (çok kenar, OR modeli)
 *   T, X boş diye bekliyor        -> X'e üreten herkes          (çok kenar, OR modeli)
 *
 * 2) İLERLEYEBİLİRLİK ANALİZİ
 * ---------------------------
 * Yalnızca döngü aramak OR modelinde yanlış alarm verir: C1 dolu B'yi bekliyor olabilir,
 * B'den tüketen iki kişiden biri döngüdeyken diğeri hâlâ çalışıyorsa C1 kurtulacaktır.
 * Bu yüzden önce "kim ilerleyebilir?" sorusu sabit nokta (fixed point) yöntemiyle
 * yanıtlanır:
 *     - bloke olmayan (çalışan / uyuyan) her iş parçacığı ilerleyebilir;
 *     - bloke bir iş parçacığı, beklediği koşul zaten sağlanmışsa ya da onu
 *       uyandırabilecek EN AZ BİR iş parçacığı ilerleyebiliyorsa ilerleyebilir;
 *     - değişiklik kalmayana kadar tekrarla.
 * Sonunda ilerleyemeyen bloke iş parçacıkları "takılı küme"yi oluşturur. Bu küme
 * boş değilse sistemde bir kilitlenme (ya da kaynağı olmayan kalıcı bekleme) vardır.
 * AND modelindeki mutex döngüleri de aynı analizle yakalanır (tek uyandırıcı = sahip).
 *
 * 3) DOĞRULAMA (yanlış alarmı önleme)
 * -----------------------------------
 * Anlık görüntü, bir iş parçacığının tam uyanmak üzere olduğu ana denk gelebilir.
 * Bunu elemek için her iş parçacığının "ilerleme" sayacı kullanılır (her durum
 * değişikliğinde artar). Takılı küme art arda iki taramada AYNI çıkarsa VE kümedeki
 * hiçbir iş parçacığının sayacı arada değişmemişse kilitlenme kesinleşir.
 *
 * 4) KURTARMA
 * -----------
 * Döngüdeki iş parçacıklarından biri kurban seçilir; iptal bayrağı kurulur. Kurban
 * zaman aşımlı beklemesinden çıkar, tuttuğu kilitleri bırakır (ya da elindeki öğeyi
 * düşürür) ve böylece döngü kırılır. Bu sayede 60 saniyelik deneyde kilitlenme
 * "sıklığı" ölçülebilir.
 */
#include "deadlock.h"
#include "core.h"
#include "logger.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define DURUM_RAPOR_ARALIGI_MS 5000

/* Kayıt defterinin belli bir andaki kopyası */
typedef struct {
    is_durumu_t durum[AZAMI_IS];
    int         bekledigi[AZAMI_IS];
    uint32_t    tutulan[AZAMI_IS];
    uint64_t    ilerleme[AZAMI_IS];
    uint64_t    blok_bas[AZAMI_IS];
    int         sahip[AZAMI_TAMPON];
    int         adet[AZAMI_TAMPON];
    uint64_t    zaman;
} goruntu_t;

/* Çok satırlı raporları tek parça halinde günlüğe vermek için büyüyen metin */
typedef struct {
    char   yazi[16384];
    size_t uzunluk;
} metin_t;

static void metin_ekle(metin_t *m, const char *bicim, ...)
{
    va_list ap;
    int     n;
    size_t  kalan = sizeof m->yazi - m->uzunluk;

    if (kalan <= 1)
        return;
    va_start(ap, bicim);
    n = vsnprintf(m->yazi + m->uzunluk, kalan, bicim, ap);
    va_end(ap);
    if (n > 0)
        m->uzunluk += ((size_t)n < kalan) ? (size_t)n : kalan - 1;
}

static int bit_say(uint64_t x)
{
    int n = 0;
    while (x) {
        x &= x - 1;
        n++;
    }
    return n;
}

/* ------------------------------------------------------------------------- */
/* Anlık görüntü                                                             */
/* ------------------------------------------------------------------------- */

static void goruntu_al(sistem_t *s, goruntu_t *g)
{
    int i;

    pthread_mutex_lock(&s->kayit_kilidi);
    for (i = 0; i < s->is_sayisi; i++) {
        g->durum[i]     = s->isler[i].durum;
        g->bekledigi[i] = s->isler[i].bekledigi;
        g->tutulan[i]   = s->isler[i].tutulan_kilitler;
        g->ilerleme[i]  = s->isler[i].ilerleme;
        g->blok_bas[i]  = s->isler[i].blok_bas_ns;
    }
    for (i = 0; i < s->tampon_sayisi; i++) {
        g->sahip[i] = s->tamponlar[i].sahip;
        g->adet[i]  = atomic_load(&s->tamponlar[i].adet);
    }
    g->zaman = zaman_ns();
    pthread_mutex_unlock(&s->kayit_kilidi);
}

/* ------------------------------------------------------------------------- */
/* Bekleme grafiği                                                           */
/* ------------------------------------------------------------------------- */

/* i numaralı iş parçacığını kim uyandırabilir? (grafikteki çıkan kenarlar)
 * Beklenen koşul anlık görüntüde zaten sağlanmışsa *serbest = 1 olur. */
static uint64_t uyandiricilar(const sistem_t *s, const goruntu_t *g, int i, int *serbest)
{
    int             b = g->bekledigi[i];
    const tampon_t *t;

    *serbest = 0;
    if (b < 0) {
        *serbest = 1;
        return 0;
    }
    t = &s->tamponlar[b];

    switch (g->durum[i]) {
    case D_KILIT_BEKLIYOR:
        if (g->sahip[b] < 0 || g->sahip[b] == i) {
            *serbest = 1;           /* kilidin görünür sahibi yok: alınmak üzere */
            return 0;
        }
        return BIT(g->sahip[b]);
    case D_DOLU_BEKLIYOR:
        if (g->adet[b] < t->kapasite) {
            *serbest = 1;
            return 0;
        }
        return t->tuketiciler & ~BIT(i);
    case D_BOS_BEKLIYOR:
        if (g->adet[b] > 0) {
            *serbest = 1;
            return 0;
        }
        return t->ureticiler & ~BIT(i);
    default:
        *serbest = 1;
        return 0;
    }
}

/* İlerleyebilirlik analizi: hiçbir şekilde uyanamayacak bloke iş parçacıklarının kümesi */
static uint64_t takili_kume_bul(const sistem_t *s, const goruntu_t *g)
{
    uint64_t ilerleyebilir = 0, bloke = 0;
    int      i, degisti;

    for (i = 0; i < s->is_sayisi; i++) {
        if (bloke_durum_mu(g->durum[i]))
            bloke |= BIT(i);
        else if (g->durum[i] != D_BITTI)
            ilerleyebilir |= BIT(i);
    }

    do {
        degisti = 0;
        for (i = 0; i < s->is_sayisi; i++) {
            int      serbest;
            uint64_t w;

            if (!(bloke & BIT(i)) || (ilerleyebilir & BIT(i)))
                continue;
            w = uyandiricilar(s, g, i, &serbest);
            if (serbest || (w & ilerleyebilir)) {
                ilerleyebilir |= BIT(i);
                degisti = 1;
            }
        }
    } while (degisti);

    return bloke & ~ilerleyebilir;
}

/* Döngü arama (derinlik öncelikli arama, üç renk yöntemi) */
typedef struct {
    const sistem_t  *s;
    const goruntu_t *g;
    uint64_t         kume;
    int              renk[AZAMI_IS];      /* 0 beyaz, 1 gri (yığında), 2 siyah */
    int              ebeveyn[AZAMI_IS];
    int             *dongu;
    int             *uzunluk;
} dfs_t;

static int dfs_ziyaret(dfs_t *d, int u)
{
    int      v, serbest;
    uint64_t kenarlar = uyandiricilar(d->s, d->g, u, &serbest) & d->kume;

    d->renk[u] = 1;
    for (v = 0; v < d->s->is_sayisi; v++) {
        if (!(kenarlar & BIT(v)))
            continue;
        if (d->renk[v] == 1) {
            /* Geri kenar (u -> v), v yığında: v ... u yolu bir döngüdür */
            int yol[AZAMI_IS], k = 0, x = u, j;
            yol[k++] = u;
            while (x != v) {
                x        = d->ebeveyn[x];
                yol[k++] = x;
            }
            for (j = 0; j < k; j++)             /* v'den u'ya doğru sırala */
                d->dongu[j] = yol[k - 1 - j];
            *d->uzunluk = k;
            return 1;
        }
        if (d->renk[v] == 0) {
            d->ebeveyn[v] = u;
            if (dfs_ziyaret(d, v))
                return 1;
        }
    }
    d->renk[u] = 2;
    return 0;
}

static int dongu_bul(const sistem_t *s, const goruntu_t *g, uint64_t kume, int *dongu, int *uzunluk)
{
    dfs_t d;
    int   i;

    memset(&d, 0, sizeof d);
    d.s       = s;
    d.g       = g;
    d.kume    = kume;
    d.dongu   = dongu;
    d.uzunluk = uzunluk;
    for (i = 0; i < s->is_sayisi; i++)
        if ((kume & BIT(i)) && d.renk[i] == 0 && dfs_ziyaret(&d, i))
            return 1;
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Metin yardımcıları                                                        */
/* ------------------------------------------------------------------------- */

static void kenar_etiketi(const sistem_t *s, const goruntu_t *g, int i, char *cikti, size_t boyut)
{
    int  b  = g->bekledigi[i];
    char ad = b >= 0 ? s->tamponlar[b].ad : '?';

    switch (g->durum[i]) {
    case D_KILIT_BEKLIYOR: snprintf(cikti, boyut, "%c kilidi", ad);     break;
    case D_DOLU_BEKLIYOR:  snprintf(cikti, boyut, "%c dolu", ad);       break;
    case D_BOS_BEKLIYOR:   snprintf(cikti, boyut, "%c boş", ad);        break;
    default:               snprintf(cikti, boyut, "-");                 break;
    }
}

static void kilit_listesi(const sistem_t *s, uint32_t maske, char *cikti, size_t boyut)
{
    size_t n = 0;
    int    b, ilk = 1;

    n += (size_t)snprintf(cikti + n, boyut - n, "{");
    for (b = 0; b < s->tampon_sayisi && n < boyut; b++) {
        if (maske & (1u << b)) {
            n += (size_t)snprintf(cikti + n, boyut - n, "%s%c", ilk ? "" : ",", s->tamponlar[b].ad);
            ilk = 0;
        }
    }
    if (n < boyut)
        snprintf(cikti + n, boyut - n, "}");
}

static void bekleme_aciklamasi(const sistem_t *s, const goruntu_t *g, int i, char *cikti, size_t boyut)
{
    int b = g->bekledigi[i];

    if (b < 0) {
        snprintf(cikti, boyut, "-");
        return;
    }
    switch (g->durum[i]) {
    case D_KILIT_BEKLIYOR:
        snprintf(cikti, boyut, "%c kilidi (sahibi %s)", s->tamponlar[b].ad,
                 g->sahip[b] >= 0 ? s->isler[g->sahip[b]].ad : "yok");
        break;
    case D_DOLU_BEKLIYOR:
        snprintf(cikti, boyut, "%c tamponunda boş yer (%d/%d dolu)", s->tamponlar[b].ad, g->adet[b],
                 s->tamponlar[b].kapasite);
        break;
    case D_BOS_BEKLIYOR:
        snprintf(cikti, boyut, "%c tamponunda öğe (tampon boş)", s->tamponlar[b].ad);
        break;
    default:
        snprintf(cikti, boyut, "-");
    }
}

/* ------------------------------------------------------------------------- */
/* Kurban seçimi ve kurtarma                                                 */
/* ------------------------------------------------------------------------- */

/* Kurban önceliği (küçük puan seçilir):
 *   1. kilit tutan iş parçacığı  -> iptal edilince kilit(ler) serbest kalır
 *   2. dolu tampon bekleyen      -> elindeki öğeyi düşürünce girdisini tüketmeye döner
 *   3. eşitlikte: maliyet = ilerleme + 8 x (daha önce kurban seçilme sayısı)
 *      Az ilerlemiş olan seçilir (boşa giden iş az olur). "Yaşlandırma" terimi
 *      sayesinde aynı iş parçacığı her seferinde kurban seçilip AÇLIĞA (starvation)
 *      mahkûm edilmez: sık kurban olanın puanı yükselir, sıra diğerine geçer. */
static int kurban_sec(sistem_t *s, const goruntu_t *g, const int *dongu, int uzunluk)
{
    int      k, secilen = dongu[0];
    uint64_t en_iyi     = UINT64_MAX;

    for (k = 0; k < uzunluk; k++) {
        int             i  = dongu[k];
        is_parcacigi_t *is = &s->isler[i];
        uint64_t        puan, maliyet;

        maliyet = (uint64_t)atomic_load(&is->uretilen) + (uint64_t)atomic_load(&is->tuketilen) +
                  8ULL * s->kurban_secilme[i];
        if (maliyet > 0xFFFFFFFFFFFFULL)
            maliyet = 0xFFFFFFFFFFFFULL;
        puan = ((uint64_t)((g->tutulan[i] ? 0 : 2) + (g->durum[i] == D_DOLU_BEKLIYOR ? 0 : 1)) << 48) |
               maliyet;
        if (puan < en_iyi) {
            en_iyi  = puan;
            secilen = i;
        }
    }
    return secilen;
}

/* Kurbana iptal isteğini, takılı kümenin HÂLÂ değişmediğini doğrulayarak gönderir.
 * Doğrulama ve bayrak kurma aynı kayıt kilidi altında yapılır; böylece arada
 * uyanmış bir iş parçacığı yanlışlıkla iptal edilmez. */
static int kurbani_isaretle(sistem_t *s, const goruntu_t *g, uint64_t kume, int kurban)
{
    int i;

    pthread_mutex_lock(&s->kayit_kilidi);
    for (i = 0; i < s->is_sayisi; i++) {
        if ((kume & BIT(i)) && s->isler[i].ilerleme != g->ilerleme[i]) {
            pthread_mutex_unlock(&s->kayit_kilidi);
            return 0;
        }
    }
    atomic_store(&s->isler[kurban].iptal_istegi, 1);
    pthread_mutex_unlock(&s->kayit_kilidi);
    s->kurban_secilme[kurban]++;
    return 1;
}

/* İlk kilitlenmenin bekleme grafiğini Graphviz (.dot) biçiminde yazar.
 * Görüntülemek için:  dot -Tpng grafik.dot -o grafik.png */
static void grafik_yaz(sistem_t *s, const goruntu_t *g, uint64_t kume, const int *dongu, int uzunluk)
{
    FILE *f;
    int   i, v, k;

    if (s->dot_yolu == NULL || s->grafik_yazildi)
        return;
    f = fopen(s->dot_yolu, "w");
    if (f == NULL) {
        gunluk_yaz(GL_OLAY, "UYARI", "Bekleme grafiği dosyası açılamadı: %s", s->dot_yolu);
        return;
    }
    fprintf(f, "// Bekleme grafiği (wait-for graph): ilk tespit edilen kilitlenme anı\n");
    fprintf(f, "// Görüntülemek için: dot -Tpng %s -o bekleme_grafigi.png\n", s->dot_yolu);
    fprintf(f, "digraph bekleme_grafigi {\n  rankdir=LR;\n  node [shape=ellipse, fontname=\"Helvetica\"];\n");

    for (i = 0; i < s->is_sayisi; i++) {
        if (!bloke_durum_mu(g->durum[i]) && !(kume & BIT(i)))
            continue;
        fprintf(f, "  \"%s\" [style=filled, fillcolor=\"%s\"];\n", s->isler[i].ad,
                (kume & BIT(i)) ? "#f4b6b6" : "#f6e7a8");
    }
    for (i = 0; i < s->is_sayisi; i++) {
        int      serbest;
        uint64_t w;
        char     etiket[48];

        if (!bloke_durum_mu(g->durum[i]))
            continue;
        w = uyandiricilar(s, g, i, &serbest);
        kenar_etiketi(s, g, i, etiket, sizeof etiket);
        for (v = 0; v < s->is_sayisi; v++) {
            int dongude = 0;
            if (!(w & BIT(v)))
                continue;
            for (k = 0; k < uzunluk; k++)
                if (dongu[k] == i && dongu[(k + 1) % uzunluk] == v)
                    dongude = 1;
            fprintf(f, "  \"%s\" -> \"%s\" [label=\"%s\"%s];\n", s->isler[i].ad, s->isler[v].ad,
                    etiket, dongude ? ", color=red, penwidth=2" : "");
        }
    }
    fprintf(f, "}\n");
    fclose(f);
    s->grafik_yazildi = 1;
    gunluk_yaz(GL_OLAY, "GRAFIK", "Bekleme grafiği '%s' dosyasına yazıldı", s->dot_yolu);
}

/* ------------------------------------------------------------------------- */
/* Kilitlenme raporu                                                         */
/* ------------------------------------------------------------------------- */

static int kilitlenmeyi_isle(sistem_t *s, const goruntu_t *g, uint64_t kume)
{
    static metin_t m;
    int            dongu[AZAMI_IS], uzunluk = 0, kurban, k, i, b;
    int            hepsi_kilit = 1;
    uint64_t       olusma = 0;
    double         gecikme_ms;
    char           a[96], c[48];

    if (!dongu_bul(s, g, kume, dongu, &uzunluk)) {
        /* Döngü yok ama ilerleme de yok: ör. hiç üreticisi kalmamış bir tampon */
        gunluk_yaz(GL_OLAY, "UYARI",
                   "Kalıcı bekleme: %d iş parçacığı ilerleyemiyor ancak döngüsel bekleme yok "
                   "(tamponun hiç üreticisi/tüketicisi olmayabilir)", bit_say(kume));
        s->kalici_bekleme++;
        return 1;
    }

    kurban = kurban_sec(s, g, dongu, uzunluk);
    if (!kurbani_isaretle(s, g, kume, kurban))
        return 0;           /* arada ilerleme olmuş: yanlış alarm, raporlama */

    for (k = 0; k < uzunluk; k++) {
        if (g->durum[dongu[k]] != D_KILIT_BEKLIYOR)
            hepsi_kilit = 0;
        if (g->blok_bas[dongu[k]] > olusma)
            olusma = g->blok_bas[dongu[k]];     /* döngü, son üyesi bloke olunca oluştu */
    }
    gecikme_ms = olusma && g->zaman > olusma ? ns_ms(g->zaman - olusma) : 0.0;

    s->kilitlenme_sayisi++;
    if (hepsi_kilit)
        s->kilit_sirasi_kilitlenmesi++;
    else
        s->tampon_kilitlenmesi++;
    s->toplam_tespit_ms += gecikme_ms;

    /* ---- Raporu hazırla ---- */
    m.uzunluk = 0;
    m.yazi[0] = '\0';
    metin_ekle(&m, "\n================== KİLİTLENME TESPİT EDİLDİ (#%lu, t=%.3f s) ==================\n",
               s->kilitlenme_sayisi, (double)(g->zaman - s->baslangic_ns) / 1e9);
    metin_ekle(&m, " Tür           : %s\n",
               hepsi_kilit ? "Kilit sırası kilitlenmesi (mutex'ler üzerinde döngüsel bekleme)"
                           : "Tampon kilitlenmesi (dolu/boş tamponlar üzerinden döngüsel bağımlılık)");

    metin_ekle(&m, " Döngü         : ");
    for (k = 0; k < uzunluk; k++) {
        kenar_etiketi(s, g, dongu[k], c, sizeof c);
        metin_ekle(&m, "%s --[%s]--> ", s->isler[dongu[k]].ad, c);
    }
    metin_ekle(&m, "%s\n", s->isler[dongu[0]].ad);
    metin_ekle(&m, " Tespit süresi : döngü oluştuktan ~%.1f ms sonra\n", gecikme_ms);

    metin_ekle(&m, " Döngüdeki iş parçacıkları:\n");
    for (k = 0; k < uzunluk; k++) {
        i = dongu[k];
        kilit_listesi(s, g->tutulan[i], c, sizeof c);
        bekleme_aciklamasi(s, g, i, a, sizeof a);
        metin_ekle(&m, "   %-6s tutuyor %-7s bekliyor: %-38s bloke: %.1f ms\n", s->isler[i].ad, c, a,
                   ns_ms(g->zaman - g->blok_bas[i]));
    }

    /* Takılı ama döngüde olmayanlar: kilitlenmeden dolayı bloke kalanlar */
    {
        int baslik = 0;
        for (i = 0; i < s->is_sayisi; i++) {
            int dongude = 0;
            if (!(kume & BIT(i)))
                continue;
            for (k = 0; k < uzunluk; k++)
                if (dongu[k] == i)
                    dongude = 1;
            if (dongude)
                continue;
            if (!baslik) {
                metin_ekle(&m, " Kilitlenme yüzünden bloke kalan diğer iş parçacıkları:\n");
                baslik = 1;
            }
            bekleme_aciklamasi(s, g, i, a, sizeof a);
            metin_ekle(&m, "   %-6s bekliyor: %s\n", s->isler[i].ad, a);
        }
    }

    /* Kaynak çekişmesi: ilgili her tampon için sahip ve bekleyenler */
    metin_ekle(&m, " Kaynak çekişmesi:\n");
    for (b = 0; b < s->tampon_sayisi; b++) {
        char     liste[256];
        size_t   n = 0;
        int      bekleyen = 0, ilgili = 0;
        uint64_t tum      = atomic_load(&s->tamponlar[b].kilit_alim);
        uint64_t cekisme  = atomic_load(&s->tamponlar[b].cekismeli_alim);

        liste[0] = '\0';
        for (i = 0; i < s->is_sayisi; i++) {
            if (g->bekledigi[i] == b && bloke_durum_mu(g->durum[i])) {
                bekleyen++;
                if (n < sizeof liste)
                    n += (size_t)snprintf(liste + n, sizeof liste - n, "%s%s", bekleyen > 1 ? "," : "",
                                          s->isler[i].ad);
                if (kume & BIT(i))
                    ilgili = 1;
            }
        }
        if (g->sahip[b] >= 0 && (kume & BIT(g->sahip[b])))
            ilgili = 1;
        if (!ilgili)
            continue;
        metin_ekle(&m, "   %c: sahibi %-6s doluluk %d/%d, bekleyen %d [%s], şimdiye dek çekişme oranı %%%.1f\n",
                   s->tamponlar[b].ad, g->sahip[b] >= 0 ? s->isler[g->sahip[b]].ad : "-", g->adet[b],
                   s->tamponlar[b].kapasite, bekleyen, liste,
                   tum ? 100.0 * (double)cekisme / (double)tum : 0.0);
    }

    /* Bekleme grafiğinin kenarları (bloke olan herkes) */
    metin_ekle(&m, " Bekleme grafiği (T -> T'yi uyandırabilecek olan):\n  ");
    for (i = 0; i < s->is_sayisi; i++) {
        int      serbest, v;
        uint64_t w;
        if (!bloke_durum_mu(g->durum[i]))
            continue;
        w = uyandiricilar(s, g, i, &serbest);
        for (v = 0; v < s->is_sayisi; v++)
            if (w & BIT(v))
                metin_ekle(&m, " %s->%s", s->isler[i].ad, s->isler[v].ad);
    }
    metin_ekle(&m, "\n");

    kilit_listesi(s, g->tutulan[kurban], c, sizeof c);
    metin_ekle(&m, " Çözüm         : kurban = %s (tutuyor %s, %s) -> beklemesini bırakacak, %s\n",
               s->isler[kurban].ad, c, durum_adi(g->durum[kurban]),
               g->durum[kurban] == D_KILIT_BEKLIYOR ? "kilitlerini geri verip yeniden deneyecek"
                                                    : "elindeki öğeyi düşürecek");
    metin_ekle(&m, "==================================================================================\n");

    gunluk_ham(GL_OLAY, m.yazi);
    grafik_yaz(s, g, kume, dongu, uzunluk);
    return 1;
}

/* ------------------------------------------------------------------------- */
/* Periyodik durum raporu                                                    */
/* ------------------------------------------------------------------------- */

static void durum_raporu(sistem_t *s, const goruntu_t *g, unsigned long long *onceki_alim,
                         unsigned long long *onceki_cekisme)
{
    metin_t *m = NULL;
    static metin_t durum_metni;
    int      i, b, calisan = 0, uyuyan = 0, bloke = 0;
    char     a[32];

    m          = &durum_metni;
    m->uzunluk = 0;
    m->yazi[0] = '\0';

    for (i = 0; i < s->is_sayisi; i++) {
        if (bloke_durum_mu(g->durum[i]))
            bloke++;
        else if (g->durum[i] == D_UYUYOR)
            uyuyan++;
        else if (g->durum[i] == D_CALISIYOR)
            calisan++;
    }

    metin_ekle(m, "---- DURUM t=%5.1f s ----------------------------------------------------\n",
               (double)(g->zaman - s->baslangic_ns) / 1e9);
    metin_ekle(m, "  Tamponlar :");
    for (b = 0; b < s->tampon_sayisi; b++) {
        unsigned long long alim    = atomic_load(&s->tamponlar[b].kilit_alim);
        unsigned long long cekisme = atomic_load(&s->tamponlar[b].cekismeli_alim);
        unsigned long long da      = alim - onceki_alim[b];
        unsigned long long dc      = cekisme - onceki_cekisme[b];

        metin_ekle(m, "  %c %d/%d (son 5 sn çekişme %%%.1f)", s->tamponlar[b].ad, g->adet[b],
                   s->tamponlar[b].kapasite, da ? 100.0 * (double)dc / (double)da : 0.0);
        onceki_alim[b]    = alim;
        onceki_cekisme[b] = cekisme;
    }
    metin_ekle(m, "\n  İş parç.  : çalışan %d, uyuyan %d, bloke %d", calisan, uyuyan, bloke);
    if (bloke) {
        metin_ekle(m, " ->");
        for (i = 0; i < s->is_sayisi; i++) {
            if (!bloke_durum_mu(g->durum[i]))
                continue;
            kenar_etiketi(s, g, i, a, sizeof a);
            metin_ekle(m, " %s[%s]", s->isler[i].ad, a);
        }
    }
    metin_ekle(m, "\n  Kilitlenme: şimdiye dek %lu tespit\n", s->kilitlenme_sayisi);
    gunluk_ham(GL_OLAY, m->yazi);
}

/* ------------------------------------------------------------------------- */
/* İzleyici iş parçacığı                                                     */
/* ------------------------------------------------------------------------- */

void *izleyici_calistir(void *arg)
{
    sistem_t          *s = arg;
    static goruntu_t   g;                       /* büyük yapı: yığında değil */
    uint64_t           onceki_kume = 0;
    uint64_t           onceki_ilerleme[AZAMI_IS];
    unsigned long long onceki_alim[AZAMI_TAMPON]    = {0};
    unsigned long long onceki_cekisme[AZAMI_TAMPON] = {0};
    int                olay_islendi = 0;
    uint64_t           son_durum_ns = zaman_ns();

    memset(onceki_ilerleme, 0, sizeof onceki_ilerleme);
    gunluk_yaz(GL_OLAY, "IZLEYICI",
               "Kilitlenme izleyicisi başladı (tarama aralığı %d ms, art arda 2 taramada doğrulama)",
               s->tarama_ms);

    while (!sistem_durdu_mu(s)) {
        uint64_t kume;
        int      i, ayni;

        uyku_ms(s->tarama_ms);
        if (sistem_durdu_mu(s))
            break;

        goruntu_al(s, &g);
        kume = takili_kume_bul(s, &g);

        /* Önceki taramayla aynı küme mi ve kimse kıpırdamadı mı? */
        ayni = (kume != 0 && kume == onceki_kume);
        for (i = 0; ayni && i < s->is_sayisi; i++)
            if ((kume & BIT(i)) && g.ilerleme[i] != onceki_ilerleme[i])
                ayni = 0;

        if (kume == 0)
            olay_islendi = 0;
        else if (ayni) {
            if (!olay_islendi)
                olay_islendi = kilitlenmeyi_isle(s, &g, kume);
        } else
            olay_islendi = 0;

        onceki_kume = kume;
        memcpy(onceki_ilerleme, g.ilerleme, sizeof onceki_ilerleme);

        if (g.zaman - son_durum_ns >= (uint64_t)DURUM_RAPOR_ARALIGI_MS * 1000000ULL) {
            durum_raporu(s, &g, onceki_alim, onceki_cekisme);
            son_durum_ns = g.zaman;
        }
    }

    gunluk_yaz(GL_OLAY, "IZLEYICI", "Kilitlenme izleyicisi sonlandı (%lu kilitlenme tespit edildi)",
               s->kilitlenme_sayisi);
    return NULL;
}
