/*
 * utils.c - Ortak yardımcı fonksiyonların gerçekleştirimi
 *
 * Proje Linux (POSIX) hedeflenerek yazılmıştır. Yalnızca işlemci süresi ve çekirdek
 * sayısı gibi işletim sistemine özgü iki sorgu için küçük bir _WIN32 dalı vardır;
 * böylece kod Windows'ta MinGW-w64 (winpthreads) ile de denenebilir.
 */
#include "utils.h"

#include <ctype.h>
#include <errno.h>
#include <string.h>

#ifdef _WIN32
#  include <windows.h>
#else
#  include <sys/resource.h>
#  include <unistd.h>
#endif

uint64_t zaman_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

double ns_ms(uint64_t ns)
{
    return (double)ns / 1000000.0;
}

void uyku_ms(int ms)
{
    struct timespec istek, kalan;

    if (ms <= 0)
        return;

    istek.tv_sec  = ms / 1000;
    istek.tv_nsec = (long)(ms % 1000) * 1000000L;

    /* EINTR: uyku bir sinyal tarafından bölündü; kalan süre kadar tekrar uyu */
    while (nanosleep(&istek, &kalan) == -1 && errno == EINTR)
        istek = kalan;
}

void mutlak_zaman_hesapla(struct timespec *ts, int ms_sonra)
{
    clock_gettime(CLOCK_REALTIME, ts);
    ts->tv_sec  += ms_sonra / 1000;
    ts->tv_nsec += (long)(ms_sonra % 1000) * 1000000L;

    /* nanosaniye alanı 1 saniyeyi aştıysa taşmayı saniyeye aktar */
    if (ts->tv_nsec >= 1000000000L) {
        ts->tv_sec  += 1;
        ts->tv_nsec -= 1000000000L;
    }
}

void rastgele_tohumla(rastgele_t *r, uint32_t tohum)
{
    /* xorshift sıfır durumunda hep sıfır üretir; bunu engelle */
    r->durum = tohum ? tohum : 0x9E3779B9u;
}

uint32_t rastgele_sayi(rastgele_t *r)
{
    /* Marsaglia xorshift32: hızlı, küçük ve iş parçacığına özel durumla güvenli */
    uint32_t x = r->durum;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    r->durum = x;
    return x;
}

int rastgele_aralik(rastgele_t *r, int alt, int ust)
{
    if (ust <= alt)
        return alt;
    return alt + (int)(rastgele_sayi(r) % (uint32_t)(ust - alt + 1));
}

char *bosluk_kirp(char *s)
{
    char *son;

    while (*s && isspace((unsigned char)*s))
        s++;
    if (*s == '\0')
        return s;

    son = s + strlen(s) - 1;
    while (son > s && isspace((unsigned char)*son))
        *son-- = '\0';
    return s;
}

double islemci_suresi_sn(void)
{
#ifdef _WIN32
    FILETIME olusma, cikis, cekirdek, kullanici;
    ULARGE_INTEGER k, u;

    if (!GetProcessTimes(GetCurrentProcess(), &olusma, &cikis, &cekirdek, &kullanici))
        return 0.0;
    k.LowPart  = cekirdek.dwLowDateTime;
    k.HighPart = cekirdek.dwHighDateTime;
    u.LowPart  = kullanici.dwLowDateTime;
    u.HighPart = kullanici.dwHighDateTime;
    return (double)(k.QuadPart + u.QuadPart) / 1e7;   /* 100 ns birimlerinden saniyeye */
#else
    struct rusage kullanim;

    if (getrusage(RUSAGE_SELF, &kullanim) != 0)
        return 0.0;
    return (double)kullanim.ru_utime.tv_sec + kullanim.ru_utime.tv_usec / 1e6 +
           (double)kullanim.ru_stime.tv_sec + kullanim.ru_stime.tv_usec / 1e6;
#endif
}

int cekirdek_sayisi(void)
{
#ifdef _WIN32
    SYSTEM_INFO bilgi;
    GetSystemInfo(&bilgi);
    return (int)bilgi.dwNumberOfProcessors;
#else
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? (int)n : 1;
#endif
}
