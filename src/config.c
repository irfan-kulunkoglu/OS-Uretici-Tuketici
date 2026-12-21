/*
 * config.c - Yapılandırma dosyası ayrıştırıcısının gerçekleştirimi
 *
 * Ayrıştırma üç geçişte yapılır:
 *   1. geçiş: tampon bildirimleri  (A[22])
 *   2. geçiş: bağlantılar          (P1>A, A>C1, B>C3>A, A&B>C1)
 *   3. geçiş: anahtar:değer        (t:20, bekletme:2, P1:2)
 * Böylece kullanıcı satırları istediği sırada yazabilir. Her hata, dosya adı ve
 * satır numarasıyla birlikte raporlanır.
 */
#include "config.h"
#include "logger.h"
#include "common/utils.h"

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SATIR_UZUNLUGU        512
#define AZAMI_SATIR          2048
#define VARSAYILAN_SURE_SN     20
#define VARSAYILAN_ARALIK_MS   10

/* Satır türleri (1. geçişte belirlenir) */
enum { SATIR_TAMPON = 1, SATIR_BAGLANTI, SATIR_ANAHTAR };

typedef struct {
    int  no;                        /* dosyadaki gerçek satır numarası */
    int  tur;
    char metin[SATIR_UZUNLUGU];     /* yorumları atılmış, kırpılmış metin */
} satir_t;

/* Hata ayıklamayı kolaylaştırmak için ayrıştırılan dosyanın adı */
static const char *g_yol = "";

static void hata(int satir, const char *bicim, ...)
{
    va_list ap;
    if (satir > 0)
        fprintf(stderr, "Yapılandırma hatası (%s:%d): ", g_yol, satir);
    else
        fprintf(stderr, "Yapılandırma hatası (%s): ", g_yol);
    va_start(ap, bicim);
    vfprintf(stderr, bicim, ap);
    va_end(ap);
    fputc('\n', stderr);
}

static void uyari(int satir, const char *bicim, ...)
{
    va_list ap;
    if (satir > 0)
        fprintf(stderr, "Uyarı (%s:%d): ", g_yol, satir);
    else
        fprintf(stderr, "Uyarı (%s): ", g_yol);
    va_start(ap, bicim);
    vfprintf(stderr, bicim, ap);
    va_end(ap);
    fputc('\n', stderr);
}

int tampon_tanimi_bul(const yapilandirma_t *y, char ad)
{
    int i;
    for (i = 0; i < y->tampon_sayisi; i++)
        if (y->tamponlar[i].ad == ad)
            return i;
    return -1;
}

static int is_tanimi_bul(const yapilandirma_t *y, const char *ad)
{
    int i;
    for (i = 0; i < y->is_sayisi; i++)
        if (strcmp(y->isler[i].ad, ad) == 0)
            return i;
    return -1;
}

/* Metnin TAMAMI bir tam sayı ise 1 döner ve değeri yazar. "12abc" gibi girdiler reddedilir. */
static int tam_sayi_coz(const char *s, long *deger)
{
    char *son;
    long  v;

    errno = 0;
    v = strtol(s, &son, 10);
    if (son == s || errno != 0)
        return 0;
    while (isspace((unsigned char)*son))
        son++;
    if (*son != '\0')
        return 0;
    *deger = v;
    return 1;
}

/* İş parçacığı kimliği: harfle başlar, harf/rakam/alt çizgi içerir. */
static int is_adi_gecerli(const char *ad)
{
    size_t n = strlen(ad), i;

    if (n == 0 || n >= AD_UZUNLUGU || !isalpha((unsigned char)ad[0]))
        return 0;
    for (i = 1; i < n; i++)
        if (!isalnum((unsigned char)ad[i]) && ad[i] != '_')
            return 0;
    return 1;
}

/* ---------------------------------------------------------------------------
 * 1. GEÇİŞ: "A[22]" biçimindeki tampon bildirimi
 * ------------------------------------------------------------------------- */
static int tampon_bildirimi_isle(yapilandirma_t *y, int satir, char *metin)
{
    char *ac   = strchr(metin, '[');
    char *kapa = strchr(metin, ']');
    char *isim;
    long  kapasite;

    if (ac == NULL || kapa == NULL || kapa < ac) {
        hata(satir, "tampon bildirimi 'A[boyut]' biçiminde olmalı: '%s'", metin);
        return -1;
    }
    if (*bosluk_kirp(kapa + 1) != '\0') {
        hata(satir, "']' sonrasında beklenmeyen karakterler var");
        return -1;
    }
    *ac   = '\0';
    *kapa = '\0';
    isim  = bosluk_kirp(metin);

    if (strlen(isim) != 1 || !isalpha((unsigned char)isim[0])) {
        hata(satir, "tampon adı tek bir harf olmalı (ör. A, B): '%s'", isim);
        return -1;
    }
    if (!tam_sayi_coz(ac + 1, &kapasite) || kapasite < 1 || kapasite > 100000) {
        hata(satir, "tampon boyutu 1..100000 arasında bir tam sayı olmalı");
        return -1;
    }
    if (tampon_tanimi_bul(y, isim[0]) >= 0) {
        hata(satir, "%c tamponu birden fazla kez tanımlanmış", isim[0]);
        return -1;
    }
    if (y->tampon_sayisi >= AZAMI_TAMPON) {
        hata(satir, "en fazla %d tampon tanımlanabilir", AZAMI_TAMPON);
        return -1;
    }
    y->tamponlar[y->tampon_sayisi].ad       = isim[0];
    y->tamponlar[y->tampon_sayisi].kapasite = (int)kapasite;
    y->tampon_sayisi++;
    return 0;
}

/* ---------------------------------------------------------------------------
 * 2. GEÇİŞ: bağlantılar
 * ------------------------------------------------------------------------- */

/* "A" ya da "A&B" gibi bir belirteci tampon grubu olarak çözmeye çalışır.
 *   1  : tüm parçalar tanımlı tampon adı  (dizi/adet doldurulur)
 *   0  : bu bir tampon grubu değil (iş parçacığı kimliği olabilir)
 *  -1  : tampon grubu ama geçersiz (aynı tampon iki kez ya da çok fazla parça) */
static int tampon_grubu_coz(const yapilandirma_t *y, const char *belirtec, int *dizi, int *adet)
{
    char  kopya[SATIR_UZUNLUGU];
    char *parca;

    strncpy(kopya, belirtec, sizeof kopya - 1);
    kopya[sizeof kopya - 1] = '\0';
    *adet = 0;
    parca = kopya;

    for (;;) {
        char *ampersan = strchr(parca, '&');
        char *p;
        int   no, j;

        if (ampersan != NULL)
            *ampersan = '\0';
        p = bosluk_kirp(parca);

        if (strlen(p) != 1 || (no = tampon_tanimi_bul(y, p[0])) < 0)
            return 0;
        if (*adet >= AZAMI_GIRDI)
            return -1;
        for (j = 0; j < *adet; j++)
            if (dizi[j] == no)
                return -1;
        dizi[(*adet)++] = no;

        if (ampersan == NULL)
            break;
        parca = ampersan + 1;
    }
    return 1;
}

/* İş parçacığını kimliğiyle bulur, yoksa yeni bir kayıt açar. */
static is_tanimi_t *is_bul_veya_ekle(yapilandirma_t *y, const char *ad, int satir)
{
    int          i = is_tanimi_bul(y, ad);
    is_tanimi_t *is;

    if (i >= 0)
        return &y->isler[i];
    if (y->is_sayisi >= AZAMI_IS) {
        hata(satir, "en fazla %d iş parçacığı tanımlanabilir", AZAMI_IS);
        return NULL;
    }
    is = &y->isler[y->is_sayisi++];
    memset(is, 0, sizeof *is);
    strcpy(is->ad, ad);
    is->cikti     = -1;
    is->aralik_ms = -1;   /* "henüz verilmedi" işareti */
    return is;
}

static int baglanti_isle(yapilandirma_t *y, int satir, char *metin)
{
    char        *belirtec[4];
    int          n = 0, i;
    char        *p = metin;
    int          sol[AZAMI_GIRDI], sol_n = 0, sag[AZAMI_GIRDI], sag_n = 0;
    int          sol_tampon, sag_tampon;
    const char  *is_adi;
    const int   *girdi   = NULL;
    int          girdi_n = 0, cikti = -1;
    is_tanimi_t *is;

    /* '>' karakterlerinden böl: "B>C3>A" -> {"B", "C3", "A"} */
    belirtec[n++] = p;
    while ((p = strchr(p, '>')) != NULL) {
        if (n == 4) {
            hata(satir, "bir satırda en fazla iki '>' olabilir (ör. B>C3>A)");
            return -1;
        }
        *p++ = '\0';
        belirtec[n++] = p;
    }
    for (i = 0; i < n; i++) {
        belirtec[i] = bosluk_kirp(belirtec[i]);
        if (belirtec[i][0] == '\0') {
            hata(satir, "'>' işaretinin iki yanında da bir ad olmalı");
            return -1;
        }
    }

    sol_tampon = tampon_grubu_coz(y, belirtec[0], sol, &sol_n);
    sag_tampon = tampon_grubu_coz(y, belirtec[n - 1], sag, &sag_n);
    if (sol_tampon < 0 || sag_tampon < 0) {
        hata(satir, "tampon grubu geçersiz (aynı tampon iki kez yazılmış ya da tampon sayısı %d sınırını aşıyor)", AZAMI_GIRDI);
        return -1;
    }

    if (n == 2) {
        if (sol_tampon && !sag_tampon) {            /* A>C1  : tüketici */
            is_adi  = belirtec[1];
            girdi   = sol;
            girdi_n = sol_n;
        } else if (!sol_tampon && sag_tampon) {     /* P1>A  : üretici  */
            if (sag_n != 1) {
                hata(satir, "bir iş parçacığı yalnızca tek bir tampona üretebilir");
                return -1;
            }
            is_adi = belirtec[0];
            cikti  = sag[0];
        } else {
            hata(satir, "'%s>%s': bir taraf tanımlı bir tampon, diğer taraf iş parçacığı kimliği olmalı "
                        "(tamponu bağlantıdan önce ya da sonra A[boyut] ile tanımladınız mı?)",
                 belirtec[0], belirtec[1]);
            return -1;
        }
    } else {                                        /* B>C3>A : dönüştürücü */
        int orta_n, orta[AZAMI_GIRDI];
        if (!sol_tampon || !sag_tampon || sag_n != 1) {
            hata(satir, "'X>ID>Y' biçiminde X ve Y tanımlı tampon olmalı (Y tek tampon)");
            return -1;
        }
        if (tampon_grubu_coz(y, belirtec[1], orta, &orta_n) != 0) {
            hata(satir, "ortadaki öğe bir iş parçacığı kimliği olmalı, tampon değil");
            return -1;
        }
        is_adi  = belirtec[1];
        girdi   = sol;
        girdi_n = sol_n;
        cikti   = sag[0];
    }

    if (!is_adi_gecerli(is_adi)) {
        hata(satir, "geçersiz iş parçacığı kimliği '%s' (harfle başlamalı, en fazla %d karakter)",
             is_adi, AD_UZUNLUGU - 1);
        return -1;
    }
    if (strcmp(is_adi, "t") == 0 || strcmp(is_adi, "bekletme") == 0) {
        hata(satir, "'%s' ayrılmış bir anahtar kelimedir, iş parçacığı kimliği olamaz", is_adi);
        return -1;
    }

    if ((is = is_bul_veya_ekle(y, is_adi, satir)) == NULL)
        return -1;

    if (girdi_n > 0) {
        if (is->girdi_sayisi > 0) {
            hata(satir, "%s için girdi tamponu zaten tanımlanmış", is->ad);
            return -1;
        }
        memcpy(is->girdiler, girdi, sizeof(int) * (size_t)girdi_n);
        is->girdi_sayisi = girdi_n;
    }
    if (cikti >= 0) {
        if (is->cikti >= 0) {
            hata(satir, "%s için çıktı tamponu zaten tanımlanmış", is->ad);
            return -1;
        }
        is->cikti = cikti;
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * 3. GEÇİŞ: anahtar:değer satırları
 * ------------------------------------------------------------------------- */
static int anahtar_deger_isle(yapilandirma_t *y, int satir, char *metin)
{
    char *iki_nokta = strchr(metin, ':');
    char *anahtar, *deger_metni;
    long  deger;
    int   i;

    *iki_nokta  = '\0';
    anahtar     = bosluk_kirp(metin);
    deger_metni = bosluk_kirp(iki_nokta + 1);

    if (!tam_sayi_coz(deger_metni, &deger)) {
        hata(satir, "'%s:' sonrasında tam sayı bekleniyordu, '%s' bulundu", anahtar, deger_metni);
        return -1;
    }

    if (strcmp(anahtar, "t") == 0) {
        if (deger < 1 || deger > 86400) {
            hata(satir, "çalışma süresi (t) 1..86400 saniye olmalı");
            return -1;
        }
        y->sure_sn = (int)deger;
        return 0;
    }
    if (strcmp(anahtar, "bekletme") == 0) {
        if (deger < 0 || deger > 1000) {
            hata(satir, "bekletme 0..1000 ms olmalı");
            return -1;
        }
        y->bekletme_ms = (int)deger;
        return 0;
    }

    i = is_tanimi_bul(y, anahtar);
    if (i < 0) {
        hata(satir, "'%s' kimlikli iş parçacığı hiçbir bağlantı satırında (ör. %s>A) geçmiyor",
             anahtar, anahtar);
        return -1;
    }
    if (deger < 1 || deger > 60000) {
        hata(satir, "%s için süre 1..60000 ms olmalı", anahtar);
        return -1;
    }
    if (y->isler[i].aralik_ms > 0)
        uyari(satir, "%s zamanlaması ikinci kez verilmiş; son değer (%ld ms) kullanılacak", anahtar, deger);
    y->isler[i].aralik_ms = (int)deger;
    return 0;
}

/* ---------------------------------------------------------------------------
 * Bütünsel doğrulama
 * ------------------------------------------------------------------------- */
static int dogrula(yapilandirma_t *y)
{
    int i, j;

    if (y->tampon_sayisi == 0) {
        hata(0, "en az bir tampon tanımlanmalı (ör. A[10])");
        return -1;
    }
    if (y->is_sayisi < 3) {
        hata(0, "yapılandırmada en az 3 iş parçacığı bulunmalı (şu an %d)", y->is_sayisi);
        return -1;
    }
    if (y->sure_sn <= 0) {
        uyari(0, "çalışma süresi (t:) verilmemiş; varsayılan %d sn kullanılacak", VARSAYILAN_SURE_SN);
        y->sure_sn = VARSAYILAN_SURE_SN;
    }
    for (i = 0; i < y->is_sayisi; i++) {
        if (y->isler[i].aralik_ms <= 0) {
            uyari(0, "%s için zamanlama (%s:ms) verilmemiş; varsayılan %d ms kullanılacak",
                  y->isler[i].ad, y->isler[i].ad, VARSAYILAN_ARALIK_MS);
            y->isler[i].aralik_ms = VARSAYILAN_ARALIK_MS;
        }
    }
    /* Her tamponun hem yazanı hem okuyanı olmalı; aksi halde iş parçacıkları sonsuza dek bekler */
    for (j = 0; j < y->tampon_sayisi; j++) {
        int yazan = 0, okuyan = 0, k;
        for (i = 0; i < y->is_sayisi; i++) {
            if (y->isler[i].cikti == j)
                yazan++;
            for (k = 0; k < y->isler[i].girdi_sayisi; k++)
                if (y->isler[i].girdiler[k] == j)
                    okuyan++;
        }
        if (yazan == 0 && okuyan == 0)
            uyari(0, "%c tamponu hiçbir iş parçacığı tarafından kullanılmıyor", y->tamponlar[j].ad);
        else if (yazan == 0)
            uyari(0, "%c tamponuna hiç kimse üretmiyor; okuyanlar sürekli bekleyecek", y->tamponlar[j].ad);
        else if (okuyan == 0)
            uyari(0, "%c tamponunu hiç kimse tüketmiyor; dolduktan sonra yazanlar bekleyecek",
                  y->tamponlar[j].ad);
    }
    return 0;
}

/* Yapılandırma dosyasının adından deney adı türetir: "configs/deney3.txt" -> "deney3" */
static void deney_adi_belirle(yapilandirma_t *y, const char *yol)
{
    const char *bas = yol, *p;
    char       *nokta;

    for (p = yol; *p; p++)
        if (*p == '/' || *p == '\\')
            bas = p + 1;
    strncpy(y->deney_adi, bas, sizeof y->deney_adi - 1);
    y->deney_adi[sizeof y->deney_adi - 1] = '\0';
    nokta = strrchr(y->deney_adi, '.');
    if (nokta != NULL && nokta != y->deney_adi)
        *nokta = '\0';
}

int yapilandirma_oku(const char *yol, yapilandirma_t *y)
{
    static satir_t satirlar[AZAMI_SATIR];   /* yığını şişirmemek için static */
    char           okunan[SATIR_UZUNLUGU];
    char           calisma[SATIR_UZUNLUGU];
    FILE          *f;
    int            n = 0, no = 0, i, gecis;

    g_yol = yol;
    memset(y, 0, sizeof *y);
    y->sure_sn     = -1;
    y->bekletme_ms = 0;
    deney_adi_belirle(y, yol);

    f = fopen(yol, "r");
    if (f == NULL) {
        fprintf(stderr, "Yapılandırma dosyası açılamadı '%s': %s\n", yol, strerror(errno));
        return -1;
    }

    /* Dosyayı satır satır oku: yorumları at, boşlukları kırp, türünü belirle */
    while (fgets(okunan, sizeof okunan, f) != NULL) {
        char *p = okunan, *yorum;

        no++;
        if (strchr(okunan, '\n') == NULL && !feof(f)) {
            hata(no, "satır %d karakterden uzun", SATIR_UZUNLUGU - 1);
            fclose(f);
            return -1;
        }
        /* Windows'ta kaydedilmiş UTF-8 dosyaların başındaki BOM'u atla */
        if (no == 1 && (unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB &&
            (unsigned char)p[2] == 0xBF)
            p += 3;
        if ((yorum = strstr(p, "//")) != NULL)
            *yorum = '\0';
        if ((yorum = strchr(p, '#')) != NULL)
            *yorum = '\0';
        p = bosluk_kirp(p);
        if (*p == '\0')
            continue;

        if (n >= AZAMI_SATIR) {
            hata(no, "dosyada en fazla %d anlamlı satır olabilir", AZAMI_SATIR);
            fclose(f);
            return -1;
        }
        satirlar[n].no = no;
        strcpy(satirlar[n].metin, p);
        if (strchr(p, '>') != NULL)
            satirlar[n].tur = SATIR_BAGLANTI;
        else if (strchr(p, ':') != NULL)
            satirlar[n].tur = SATIR_ANAHTAR;
        else if (strchr(p, '[') != NULL)
            satirlar[n].tur = SATIR_TAMPON;
        else {
            hata(no, "satır tanınmadı: '%s'", p);
            fclose(f);
            return -1;
        }
        n++;
    }
    fclose(f);

    /* Üç geçiş: önce tamponlar, sonra bağlantılar, en son zamanlamalar */
    for (gecis = SATIR_TAMPON; gecis <= SATIR_ANAHTAR; gecis++) {
        for (i = 0; i < n; i++) {
            int sonuc = 0;
            if (satirlar[i].tur != gecis)
                continue;
            strcpy(calisma, satirlar[i].metin);   /* işleyiciler metni yerinde böler */
            switch (gecis) {
            case SATIR_TAMPON:   sonuc = tampon_bildirimi_isle(y, satirlar[i].no, calisma); break;
            case SATIR_BAGLANTI: sonuc = baglanti_isle(y, satirlar[i].no, calisma);         break;
            case SATIR_ANAHTAR:  sonuc = anahtar_deger_isle(y, satirlar[i].no, calisma);    break;
            }
            if (sonuc != 0)
                return -1;
        }
    }

    return dogrula(y);
}

void yapilandirma_ozeti(const yapilandirma_t *y, const char *yol)
{
    char satir[256];
    int  i, k, uzunluk;

    gunluk_yaz(GL_OZET, "AYAR", "Yapılandırma: %s  (deney: %s, süre: %d sn, bekletme: %d ms)",
               yol, y->deney_adi, y->sure_sn, y->bekletme_ms);

    uzunluk = 0;
    for (i = 0; i < y->tampon_sayisi; i++)
        uzunluk += snprintf(satir + uzunluk, sizeof satir - (size_t)uzunluk, "%c[%d] ",
                            y->tamponlar[i].ad, y->tamponlar[i].kapasite);
    gunluk_yaz(GL_OZET, "AYAR", "Tamponlar: %s", satir);

    for (i = 0; i < y->is_sayisi; i++) {
        const is_tanimi_t *is = &y->isler[i];
        const char        *rol;
        char               girdi[32] = "", cikti[8] = "";

        for (k = 0, uzunluk = 0; k < is->girdi_sayisi; k++)
            uzunluk += snprintf(girdi + uzunluk, sizeof girdi - (size_t)uzunluk, "%s%c",
                                k ? "&" : "", y->tamponlar[is->girdiler[k]].ad);
        if (is->cikti >= 0)
            snprintf(cikti, sizeof cikti, "%c", y->tamponlar[is->cikti].ad);

        if (is->girdi_sayisi == 0)
            rol = "üretici";
        else if (is->cikti < 0)
            rol = is->girdi_sayisi > 1 ? "çoklu tüketici" : "tüketici";
        else
            rol = "dönüştürücü";

        gunluk_yaz(GL_OZET, "AYAR", "  %-6s %-15s %4s -> %-4s her %d ms", is->ad, rol,
                   girdi[0] ? girdi : "-", cikti[0] ? cikti : "-", is->aralik_ms);
    }
}
