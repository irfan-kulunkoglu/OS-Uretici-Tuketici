/*
 * sync.h - İzlenen (tracked) senkronizasyon katmanı
 *
 * Projedeki tüm kilit işlemleri bu katmandan geçer. Katman, POSIX mutex ve koşul
 * değişkenlerinin (pthread_mutex_t, pthread_cond_t) üzerine üç şey ekler:
 *
 *   1. KAYIT    : kim hangi kilidi tutuyor / neyi bekliyor bilgisi kayıt defterine yazılır
 *                 (kilitlenme dedektörü bekleme grafiğini bundan çıkarır).
 *   2. GÜNLÜK   : "P1, A kilidini aldı / bıraktı / bekliyor" olayları loglanır.
 *   3. İPTAL    : beklemeler zaman aşımlıdır; böylece kilitlenme çözümü için
 *                 kurban seçilen bir iş parçacığı beklemesini bırakabilir.
 */
#ifndef SYNC_H
#define SYNC_H

#include "core.h"

typedef enum {
    ISLEM_TAMAM = 0,    /* işlem gerçekleşti                                       */
    ISLEM_IPTAL,        /* kilitlenme çözümü için kurban seçildi, işlem yapılmadı  */
    ISLEM_DURDU         /* sistem kapanıyor                                        */
} islem_sonucu_t;

/* İş parçacığının kayıt defterindeki durumunu günceller (ör. UYUYOR / CALISIYOR). */
void durum_ayarla(is_parcacigi_t *is, is_durumu_t yeni, int bekledigi);

/* Tamponun kilidini alır. Kilit boşsa hemen, doluysa zaman aşımlı denemelerle
 * bekler; her denemede iptal ve durdurma isteklerini kontrol eder. */
islem_sonucu_t izlenen_kilit_al(is_parcacigi_t *is, tampon_t *t);

/* Tamponun kilidini bırakır ve kayıt defterini günceller. */
void izlenen_kilit_birak(is_parcacigi_t *is, tampon_t *t);

/* Çağıran t->kilit'i TUTARKEN kullanılır. kosul(t) doğru olduğu sürece
 * kv koşul değişkeninde bekler (bekleme sırasında mutex serbest bırakılır).
 * Dönüşte kilit her durumda yeniden çağıranın elindedir. */
islem_sonucu_t izlenen_kosul_bekle(is_parcacigi_t *is, tampon_t *t, pthread_cond_t *kv,
                                   int (*kosul)(tampon_t *), is_durumu_t neden,
                                   uint64_t *sure_sayaci);

#endif /* SYNC_H */
