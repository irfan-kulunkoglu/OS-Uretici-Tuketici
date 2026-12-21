/*
 * core.h - Sistemin ortak veri yapıları
 *
 *   oge_t           : tamponlarda taşınan veri öğesi (tamsayı + izleme bilgisi)
 *   tampon_t        : sınırlı (bounded) dairesel tampon + mutex + koşul değişkenleri
 *   is_parcacigi_t  : bir üretici / tüketici / dönüştürücü iş parçacığının tüm bilgisi
 *   sistem_t        : hepsini bir araya getiren ve izleyici ile paylaşılan durum
 *
 * KAYIT DEFTERİ
 * -------------
 * Kilitlenme dedektörü, iş parçacıklarının "ne yaptığını" bilmek zorundadır: kim hangi
 * kilidi tutuyor, kim neyi bekliyor? Bu bilgiyi pthread kütüphanesi dışarıya vermez.
 * Bu yüzden her iş parçacığı, kilit aldığında / bıraktığında / beklemeye girdiğinde
 * durumunu "kayıt defterine" yazar. Kayıt defterinin alanları (aşağıda [K] ile
 * işaretli) TEK bir mutex ile (sistem_t.kayit_kilidi) korunur; izleyici aynı mutex'i
 * alarak tüm sistemin tutarlı bir anlık görüntüsünü (snapshot) çıkarabilir.
 *
 * [K] = kayit_kilidi ile korunur
 * [T] = ilgili tamponun kendi kilidi ile korunur
 * [A] = atomik değişken (kilitsiz okunabilir)
 * [S] = yalnızca sahibi olan iş parçacığı yazar; diğerleri ancak iş parçacığı bitince okur
 */
#ifndef CORE_H
#define CORE_H

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>

#include "config.h"
#include "common/utils.h"

/* Zaman aşımlı beklemelerin "uyanıp kontrol etme" aralıkları. Bir iş parçacığı
 * kilitlenmenin kurbanı seçildiğinde ya da sistem durdurulduğunda en geç bu süre
 * içinde bunu fark eder. */
#define KILIT_YOKLAMA_MS        10
#define KOSUL_YOKLAMA_MS        20
#define COKLU_YENIDEN_DENEME_MS  5

#define BIT(i) (1ULL << (i))

typedef enum {
    ROL_URETICI,        /* P1>A     */
    ROL_TUKETICI,       /* A>C1     */
    ROL_DONUSTURUCU     /* B>C3>A   */
} rol_t;

typedef enum {
    D_HAZIRLANIYOR = 0, /* oluşturuldu, henüz döngüye girmedi              */
    D_CALISIYOR,        /* kritik bölgede ya da hesaplama yapıyor          */
    D_UYUYOR,           /* aralık / işlem süresi kadar uyuyor              */
    D_KILIT_BEKLIYOR,   /* bir tamponun kilidini (mutex) bekliyor          */
    D_DOLU_BEKLIYOR,    /* tampon dolu, boş yer açılmasını bekliyor        */
    D_BOS_BEKLIYOR,     /* tampon boş, öğe gelmesini bekliyor              */
    D_BITTI             /* döngüden çıktı                                  */
} is_durumu_t;

typedef struct {
    int      deger;             /* üretilen tamsayı                                   */
    int      kaynak;            /* ilk üreten iş parçacığının numarası                */
    int      adim;              /* kaç dönüştürücüden geçti (veri hattı derinliği)    */
    uint64_t olusma_ns;         /* ilk üretildiği an (uçtan uca gecikme için)         */
    uint64_t tampona_giris_ns;  /* bu tampona girdiği an (tamponda bekleme için)      */
} oge_t;

typedef struct sistem sistem_t;

typedef struct {
    int             no;
    char            ad;
    int             kapasite;

    /* Dairesel (halka) dizi: bas -> ilk dolu hücre, kuyruk -> ilk boş hücre */
    oge_t          *halka;          /* [T] */
    int             bas, kuyruk;    /* [T] */
    atomic_int      adet;           /* [T] yazılır, [A] izleyici kilitsiz okur */

    pthread_mutex_t kilit;          /* karşılıklı dışlama: tampona tek seferde bir iş parçacığı */
    pthread_cond_t  dolu_degil;     /* "boş yer açıldı" sinyali (üreticiler bekler) */
    pthread_cond_t  bos_degil;      /* "öğe geldi" sinyali (tüketiciler bekler)     */

    uint64_t        ureticiler;     /* bu tampona yazan iş parçacıklarının bit maskesi  */
    uint64_t        tuketiciler;    /* bu tampondan okuyan iş parçacıklarının maskesi   */

    int             sahip;          /* [K] kilidi şu an tutan iş parçacığı, yoksa -1 */

    /* İstatistikler [T] */
    unsigned long long eklenen, cikarilan;
    long long          giren_toplam, cikan_toplam;   /* tutarlılık (doğruluk) kontrolü için */
    uint64_t           bekleme_toplam_ns;            /* öğelerin tamponda bekleme süreleri  */
    int                en_yuksek_adet;
    atomic_ullong      kilit_alim;                   /* [A] toplam kilit alma sayısı        */
    atomic_ullong      cekismeli_alim;               /* [A] beklemek zorunda kalınan alımlar */
} tampon_t;

typedef struct {
    int             no;
    char            ad[AD_UZUNLUGU];
    rol_t           rol;
    int             girdiler[AZAMI_GIRDI];
    int             girdi_sayisi;
    int             cikti;
    int             aralik_ms;
    pthread_t       kimlik;
    rastgele_t      rng;
    sistem_t       *sis;

    /* Kayıt defteri [K] */
    is_durumu_t     durum;
    int             bekledigi;          /* beklenen tamponun indisi, yoksa -1         */
    uint32_t        tutulan_kilitler;   /* tutulan tampon kilitlerinin bit maskesi    */
    uint64_t        ilerleme;           /* her durum değişikliğinde artan sayaç       */
    uint64_t        blok_bas_ns;        /* son bekleme başlangıcı                     */

    /* İzleyici bu bayrağı 1 yaparak iş parçacığından beklemesini bırakmasını ister */
    atomic_int      iptal_istegi;       /* [A] */

    /* İstatistikler */
    atomic_ullong   uretilen;           /* [A] tampona başarıyla eklenen öğe          */
    atomic_ullong   tuketilen;          /* [A] tampondan alınan öğe                   */
    unsigned long long dusurulen;       /* [S] kurban seçildiği için atılan öğe       */
    unsigned long long iptal_sayisi;    /* [S] kaç kez kurban seçildi                 */
    unsigned long long kilit_alim;      /* [S] */
    unsigned long long cekismeli_alim;  /* [S] */
    unsigned long long bloke_olay;      /* [S] kaç kez koşul beklemesine girdi        */
    uint64_t        kilit_bekleme_ns;   /* [S] mutex beklerken geçen süre             */
    uint64_t        dolu_bekleme_ns;    /* [S] tampon dolu diye beklenen süre         */
    uint64_t        bos_bekleme_ns;     /* [S] tampon boş diye beklenen süre          */
    uint64_t        uctan_uca_ns;       /* [S] saf tüketicide: öğenin ilk üretimden   */
    unsigned long long uctan_uca_adet;  /* [S]   tüketilmesine kadar geçen süre       */
} is_parcacigi_t;

struct sistem {
    const yapilandirma_t *yap;

    tampon_t        tamponlar[AZAMI_TAMPON];
    int             tampon_sayisi;
    is_parcacigi_t  isler[AZAMI_IS];
    int             is_sayisi;

    pthread_mutex_t kayit_kilidi;   /* kayıt defterini koruyan tek mutex */
    atomic_int      durdur;         /* 1 olunca tüm iş parçacıkları döngüden çıkar */

    int             bekletme_ms;
    int             tarama_ms;      /* izleyicinin tarama aralığı */
    const char     *dot_yolu;       /* bekleme grafiğinin yazılacağı .dot dosyası (NULL: yazma) */
    uint64_t        baslangic_ns;

    /* Kilitlenme istatistikleri (yalnızca izleyici yazar, sonda okunur) */
    unsigned long   kilitlenme_sayisi;
    unsigned long   kilit_sirasi_kilitlenmesi;   /* AND modeli: mutex döngüsü          */
    unsigned long   tampon_kilitlenmesi;         /* OR modeli: dolu/boş tampon döngüsü  */
    unsigned long   kalici_bekleme;              /* döngüsüz, kaynaksız sonsuz bekleme  */
    double          toplam_tespit_ms;            /* oluşma -> tespit gecikmeleri toplamı */
    int             grafik_yazildi;
    unsigned long   kurban_secilme[AZAMI_IS];    /* yaşlandırma: kim kaç kez kurban oldu */
};

int         sistem_kur(sistem_t *s, const yapilandirma_t *y, int tarama_ms, const char *dot_yolu);
void        sistem_yik(sistem_t *s);
int         sistem_durdu_mu(sistem_t *s);

const char *durum_adi(is_durumu_t d);
const char *rol_adi(rol_t r);
int         bloke_durum_mu(is_durumu_t d);

#endif /* CORE_H */
