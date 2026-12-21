/*
 * logger.h - İş parçacığı güvenli günlük (log) modülü
 *
 * Tüm iş parçacıkları aynı anda log yazabileceği için satırlar kendi mutex'imizle
 * korunur; böylece iki iş parçacığının mesajı aynı satırda birbirine karışmaz.
 *
 * Her mesajın bir "seviyesi" vardır. Ekrana ve dosyaya hangi seviyeye kadar
 * yazılacağı ayrı ayrı seçilebilir (ör. ekranda yalnızca kilitlenmeler, dosyada her şey).
 */
#ifndef LOGGER_H
#define LOGGER_H

typedef enum {
    GL_OZET  = 0,   /* başlangıç bilgisi ve sonuç raporu                      */
    GL_OLAY  = 1,   /* kilitlenmeler, kurban seçimleri, periyodik durum       */
    GL_VERI  = 2,   /* üretim / tüketim / aktarım olayları                    */
    GL_KILIT = 3    /* kilit alma, bırakma ve bekleme (senkronizasyon) olayları */
} gunluk_seviyesi_t;

/* dosya_yolu NULL ise yalnızca ekrana yazılır. Başarıda 0, hatada -1 döner. */
int gunluk_baslat(const char *dosya_yolu, int ekran_seviyesi, int dosya_seviyesi);

/* printf biçiminde, zaman damgalı ve etiketli tek satırlık kayıt. */
void gunluk_yaz(gunluk_seviyesi_t seviye, const char *etiket, const char *bicim, ...)
#if defined(__MINGW32__)
    __attribute__((format(gnu_printf, 3, 4)))   /* Windows/MinGW: C99 biçimleri (%llu) */
#elif defined(__GNUC__)
    __attribute__((format(printf, 3, 4)))       /* derleyici biçim hatalarını yakalasın */
#endif
    ;

/* Çok satırlı bir metni (ör. kilitlenme raporu) bölünmeden, olduğu gibi yazar. */
void gunluk_ham(gunluk_seviyesi_t seviye, const char *metin);

/* Ekranın ilgili seviyeyi gösterip göstermeyeceği (pahalı metin hazırlığını atlamak için). */
int gunluk_ekranda_mi(gunluk_seviyesi_t seviye);

unsigned long long gunluk_satir_sayisi(void);
void gunluk_kapat(void);

#endif /* LOGGER_H */
