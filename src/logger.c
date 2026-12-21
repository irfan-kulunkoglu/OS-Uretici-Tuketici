/*
 * logger.c - İş parçacığı güvenli günlük modülünün gerçekleştirimi
 *
 * Satır biçimi:
 *     [   12.345 s] ETIKET     mesaj
 * Zaman damgası, gunluk_baslat() çağrısından bu yana geçen süredir. Damga, günlük
 * kilidi ALINDIKTAN SONRA hesaplanır; böylece dosyadaki satırlar zaman sırasına göre
 * dizilir ve olayların sırası (ör. "kilidi bıraktı" -> "kilidi aldı") doğru okunur.
 */
#include "logger.h"
#include "common/utils.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>

static pthread_mutex_t    g_kilit      = PTHREAD_MUTEX_INITIALIZER;
static FILE              *g_dosya      = NULL;
static int                g_ekran_sev  = GL_OLAY;
static int                g_dosya_sev  = GL_KILIT;
static uint64_t           g_baslangic  = 0;
static unsigned long long g_satir      = 0;

int gunluk_baslat(const char *dosya_yolu, int ekran_seviyesi, int dosya_seviyesi)
{
    g_baslangic = zaman_ns();
    g_ekran_sev = ekran_seviyesi;
    g_dosya_sev = dosya_seviyesi;

    if (dosya_yolu != NULL && dosya_yolu[0] != '\0') {
        g_dosya = fopen(dosya_yolu, "w");
        if (g_dosya == NULL) {
            perror("Günlük dosyası açılamadı");
            return -1;
        }
        /* Çok sayıda küçük yazma yapılacağı için büyük bir tampon kullan */
        setvbuf(g_dosya, NULL, _IOFBF, 1 << 16);
    }
    return 0;
}

int gunluk_ekranda_mi(gunluk_seviyesi_t seviye)
{
    return (int)seviye <= g_ekran_sev;
}

void gunluk_yaz(gunluk_seviyesi_t seviye, const char *etiket, const char *bicim, ...)
{
    char    mesaj[640];
    va_list ap;
    int     ekrana  = (int)seviye <= g_ekran_sev;
    int     dosyaya = g_dosya != NULL && (int)seviye <= g_dosya_sev;
    double  saniye;

    /* Hiçbir yere yazılmayacaksa biçimlendirme maliyetine hiç girme */
    if (!ekrana && !dosyaya)
        return;

    va_start(ap, bicim);
    vsnprintf(mesaj, sizeof mesaj, bicim, ap);
    va_end(ap);

    pthread_mutex_lock(&g_kilit);
    saniye = (double)(zaman_ns() - g_baslangic) / 1e9;
    if (ekrana)
        printf("[%9.3f s] %-10s %s\n", saniye, etiket, mesaj);
    if (dosyaya)
        fprintf(g_dosya, "[%9.3f s] %-10s %s\n", saniye, etiket, mesaj);
    g_satir++;
    pthread_mutex_unlock(&g_kilit);
}

void gunluk_ham(gunluk_seviyesi_t seviye, const char *metin)
{
    int ekrana  = (int)seviye <= g_ekran_sev;
    int dosyaya = g_dosya != NULL && (int)seviye <= g_dosya_sev;

    if (!ekrana && !dosyaya)
        return;

    pthread_mutex_lock(&g_kilit);
    if (ekrana) {
        fputs(metin, stdout);
        fflush(stdout);
    }
    if (dosyaya)
        fputs(metin, g_dosya);
    g_satir++;
    pthread_mutex_unlock(&g_kilit);
}

unsigned long long gunluk_satir_sayisi(void)
{
    unsigned long long n;
    pthread_mutex_lock(&g_kilit);
    n = g_satir;
    pthread_mutex_unlock(&g_kilit);
    return n;
}

void gunluk_kapat(void)
{
    pthread_mutex_lock(&g_kilit);
    fflush(stdout);
    if (g_dosya != NULL) {
        fclose(g_dosya);
        g_dosya = NULL;
    }
    pthread_mutex_unlock(&g_kilit);
}
