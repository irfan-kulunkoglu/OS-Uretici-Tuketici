/*
 * utils.h - Projenin tüm modüllerince kullanılan küçük yardımcı fonksiyonlar
 *
 * Bu dosyada iş parçacıklarından bağımsız, "saf" yardımcılar bulunur:
 *   - zaman ölçümü (monoton saat, nanosaniye çözünürlük)
 *   - milisaniye cinsinden uyutma (sleep ailesi)
 *   - zaman aşımlı bekleme fonksiyonları için mutlak zaman hesabı
 *   - iş parçacığına özel rastgele sayı üreteci
 *   - metin kırpma, işlemci süresi ve çekirdek sayısı sorgulama
 */
#ifndef ORTAK_UTILS_H
#define ORTAK_UTILS_H

#include <pthread.h>   /* bazı platformlarda struct timespec / clock_gettime buradan gelir */
#include <stdint.h>
#include <time.h>

/* Monoton saate göre şu anki zaman (nanosaniye). Duvar saati değişse bile geri gitmez,
 * bu yüzden süre ölçümleri için güvenlidir. */
uint64_t zaman_ns(void);

/* Nanosaniyeyi milisaniyeye çevirir (raporlarda okunabilirlik için). */
double ns_ms(uint64_t ns);

/* Çağıran iş parçacığını 'ms' milisaniye uyutur.
 * sleep() saniye çözünürlüklü olduğundan nanosleep() kullanılır; bir sinyal uykuyu
 * yarıda keserse kalan süre tamamlanır. */
void uyku_ms(int ms);

/* pthread_mutex_timedlock / pthread_cond_timedwait gibi fonksiyonlar "şu andan X ms sonra"
 * değil, MUTLAK bir zaman ister (CLOCK_REALTIME). Bu fonksiyon o değeri hesaplar. */
void mutlak_zaman_hesapla(struct timespec *ts, int ms_sonra);

/* rand() tüm iş parçacıklarının paylaştığı gizli bir durum kullanır ve iş parçacığı
 * güvenli değildir. Her iş parçacığı kendi xorshift32 üretecini taşır. */
typedef struct {
    uint32_t durum;
} rastgele_t;

void     rastgele_tohumla(rastgele_t *r, uint32_t tohum);
uint32_t rastgele_sayi(rastgele_t *r);
int      rastgele_aralik(rastgele_t *r, int alt, int ust);   /* [alt, ust] kapalı aralık */

/* Metnin başındaki ve sonundaki boşlukları atar. Yeni başlangıç adresini döndürür
 * (metnin sonu yerinde '\0' ile kısaltılır). */
char *bosluk_kirp(char *s);

/* Sürecin şimdiye kadar harcadığı toplam işlemci süresi (kullanıcı + çekirdek), saniye. */
double islemci_suresi_sn(void);

/* Çevrimiçi işlemci çekirdeği sayısı (CPU kullanımını normalize etmek için). */
int cekirdek_sayisi(void);

#endif /* ORTAK_UTILS_H */
