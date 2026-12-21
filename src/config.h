/*
 * config.h - Yapılandırma dosyası ayrıştırıcısı (configuration parser)
 *
 * Desteklenen satır türleri (ödevdeki örnekle birebir uyumlu):
 *
 *   A[22]        -> A adlı paylaşılan tamponun kapasitesi 22 öğe
 *   t:20         -> uygulama 20 saniye çalışıp sonlanır
 *   P1>A         -> P1 kimlikli üretici A tamponuna üretir
 *   A>C1         -> C1 kimlikli tüketici A tamponundan tüketir
 *   B>C3>A       -> C3, B'den tüketir, öğeyi işler ve A'ya ekler (dönüştürücü)
 *   P1:2         -> P1'in zamanlaması: her 2 ms'de bir öğe üretir / işler
 *   // ve #      -> satırın geri kalanı yorumdur
 *
 * Projeye özgü iki genişletme (kilitlenme deneyi için):
 *
 *   A&B>C1       -> C1 her tüketimde A'dan VE B'den birer öğe alır. Kilitleri YAZILDIĞI
 *                   SIRADA alır (önce A, sonra B). B&A yazılırsa sıra terstir; iki
 *                   iş parçacığı zıt sırada kilit alırsa döngüsel bekleme oluşabilir.
 *   bekletme:2   -> çoklu girdili tüketiciler ilk kilidi aldıktan sonra kritik bölgede
 *                   2 ms "çalışır". Bu, kilitlenme penceresini genişletir.
 *
 * Satırların sırası önemli değildir: önce tamponlar, sonra bağlantılar, en son
 * zamanlamalar işlenir (üç geçişli ayrıştırma).
 */
#ifndef CONFIG_H
#define CONFIG_H

#define AZAMI_TAMPON  26    /* tampon adları tek harf: A..Z                      */
#define AZAMI_IS      64    /* iş parçacığı kümeleri 64 bitlik maskelerle tutulur */
#define AZAMI_GIRDI    4    /* bir tüketicinin en fazla kaç tampondan okuyacağı   */
#define AD_UZUNLUGU   16    /* iş parçacığı kimliği için en fazla karakter (+1)   */

typedef struct {
    char ad;          /* 'A', 'B', ... */
    int  kapasite;
} tampon_tanimi_t;

typedef struct {
    char ad[AD_UZUNLUGU];          /* "P1", "C3", ...                         */
    int  girdiler[AZAMI_GIRDI];    /* okunacak tamponların indisleri          */
    int  girdi_sayisi;             /* 0 ise saf üretici                       */
    int  cikti;                    /* yazılacak tampon indisi; -1 ise yok     */
    int  aralik_ms;                /* üretim aralığı ya da işlem süresi (ms)  */
} is_tanimi_t;

typedef struct {
    tampon_tanimi_t tamponlar[AZAMI_TAMPON];
    int             tampon_sayisi;
    is_tanimi_t     isler[AZAMI_IS];
    int             is_sayisi;
    int             sure_sn;        /* t: değeri                                  */
    int             bekletme_ms;    /* bekletme: değeri (varsayılan 0)            */
    char            deney_adi[64];  /* dosya adından türetilir (rapor/CSV için)   */
} yapilandirma_t;

/* Dosyayı okur ve doğrular. Başarıda 0, hatada -1 döner (hata stderr'e yazılır). */
int yapilandirma_oku(const char *yol, yapilandirma_t *y);

/* Adı verilen tamponun indisini döndürür; yoksa -1. */
int tampon_tanimi_bul(const yapilandirma_t *y, char ad);

/* Okunan yapılandırmanın insan tarafından okunabilir özetini günlüğe yazar. */
void yapilandirma_ozeti(const yapilandirma_t *y, const char *yol);

#endif /* CONFIG_H */
