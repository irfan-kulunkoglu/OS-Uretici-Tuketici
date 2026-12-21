/*
 * main.c - Uygulamanın giriş noktası
 *
 * Akış:
 *   1. Komut satırı argümanlarını ve yapılandırma dosyasını oku
 *   2. Tamponları ve iş parçacığı kayıtlarını kur
 *   3. Kilitlenme izleyicisini, ardından üretici/tüketici iş parçacıklarını başlat
 *   4. t saniye (ya da Ctrl+C gelene kadar) bekle
 *   5. Durdurma bayrağını kur, bekleyen herkesi uyandır, tüm iş parçacıklarını join et
 *   6. Performans raporunu, tutarlılık kontrolünü ve CSV satırını üret
 *
 * Kullanım:
 *   ./bin/uretici_tuketici <yapilandirma> [-v 0..3] [-l gunluk.log] [-c sonuc.csv]
 *                                        [-t saniye] [-m tarama_ms] [-g grafik.dot]
 */
#include "config.h"
#include "consumer.h"
#include "core.h"
#include "deadlock.h"
#include "logger.h"
#include "metrics.h"
#include "producer.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Ctrl+C ile erken ve düzgün sonlandırma için (sinyal işleyicide yalnızca bayrak kurulur) */
static volatile sig_atomic_t g_kesme = 0;

static void kesme_isleyici(int sinyal)
{
    (void)sinyal;
    g_kesme = 1;
}

typedef struct {
    const char *yapilandirma;
    const char *gunluk;
    const char *csv;
    const char *dot;
    int         ekran_seviyesi;
    int         sure_sn;        /* 0: yapılandırmadaki t değeri */
    int         tarama_ms;
} secenekler_t;

static void kullanim(const char *program)
{
    fprintf(stderr,
            "Kullanım: %s <yapılandırma dosyası> [seçenekler]\n"
            "  -v N   ekran ayrıntı düzeyi (varsayılan 1)\n"
            "           0: yalnızca özet   1: + kilitlenmeler ve periyodik durum\n"
            "           2: + üretim/tüketim   3: + kilit al/bırak/bekle olayları\n"
            "  -l D   günlük dosyası (her olay yazılır; varsayılan: gunluk.log, '-' kapatır)\n"
            "  -c D   sonuçları CSV dosyasına ekle (ör. sonuclar/ozet.csv)\n"
            "  -t N   çalışma süresini N saniye yap (yapılandırmadaki t'yi ezer)\n"
            "  -m N   kilitlenme izleyicisinin tarama aralığı, ms (varsayılan 50)\n"
            "  -g D   ilk kilitlenmenin bekleme grafiğini Graphviz .dot dosyasına yaz\n",
            program);
}

static int tam_sayi_al(const char *s, int alt, int ust, int *deger)
{
    char *son;
    long  v = strtol(s, &son, 10);
    if (*s == '\0' || *son != '\0' || v < alt || v > ust)
        return -1;
    *deger = (int)v;
    return 0;
}

static int argumanlari_coz(int argc, char **argv, secenekler_t *o)
{
    int i;

    memset(o, 0, sizeof *o);
    o->gunluk         = "gunluk.log";
    o->ekran_seviyesi = GL_OLAY;
    o->tarama_ms      = 50;

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];

        if (a[0] == '-' && a[1] != '\0' && a[2] == '\0') {
            const char *deger;
            if (a[1] == 'h') {
                kullanim(argv[0]);
                exit(0);
            }
            if (i + 1 >= argc) {
                fprintf(stderr, "'%s' seçeneği bir değer bekliyor\n", a);
                return -1;
            }
            deger = argv[++i];
            switch (a[1]) {
            case 'v':
                if (tam_sayi_al(deger, 0, 3, &o->ekran_seviyesi)) goto gecersiz;
                break;
            case 't':
                if (tam_sayi_al(deger, 1, 86400, &o->sure_sn)) goto gecersiz;
                break;
            case 'm':
                if (tam_sayi_al(deger, 10, 10000, &o->tarama_ms)) goto gecersiz;
                break;
            case 'l': o->gunluk = strcmp(deger, "-") == 0 ? NULL : deger; break;
            case 'c': o->csv = deger; break;
            case 'g': o->dot = deger; break;
            default:
                fprintf(stderr, "Bilinmeyen seçenek: %s\n", a);
                return -1;
            }
            continue;
        gecersiz:
            fprintf(stderr, "'%s' seçeneği için geçersiz değer: %s\n", a, deger);
            return -1;
        }
        if (o->yapilandirma != NULL) {
            fprintf(stderr, "Birden fazla yapılandırma dosyası verildi: %s\n", a);
            return -1;
        }
        o->yapilandirma = a;
    }
    if (o->yapilandirma == NULL) {
        kullanim(argv[0]);
        return -1;
    }
    return 0;
}

/* Bekleyen herkesi uyandır: koşul değişkenlerinde uyuyanlar durdurma bayrağını görsün */
static void herkesi_uyandir(sistem_t *s)
{
    int i;
    for (i = 0; i < s->tampon_sayisi; i++) {
        pthread_cond_broadcast(&s->tamponlar[i].dolu_degil);
        pthread_cond_broadcast(&s->tamponlar[i].bos_degil);
    }
}

int main(int argc, char **argv)
{
    static yapilandirma_t yap;          /* büyük yapılar: yığın yerine statik bellek */
    static sistem_t       sis;
    secenekler_t          sec;
    pthread_t             izleyici;
    int                   i, baslatilan = 0, cikis_kodu = 0;
    uint64_t              t_bas;
    double                cpu_bas, gecen_sn;
    ozet_t                ozet;

    /* Çıktıyı satır satır gönder: terminal çıktısı yönlendirildiğinde de sıra korunur */
    setvbuf(stdout, NULL, _IOLBF, 0);

    if (argumanlari_coz(argc, argv, &sec) != 0)
        return 2;
    if (yapilandirma_oku(sec.yapilandirma, &yap) != 0)
        return 1;
    if (sec.sure_sn > 0)
        yap.sure_sn = sec.sure_sn;

    if (gunluk_baslat(sec.gunluk, sec.ekran_seviyesi, GL_KILIT) != 0)
        return 1;
    yapilandirma_ozeti(&yap, sec.yapilandirma);
    if (sec.gunluk != NULL)
        gunluk_yaz(GL_OZET, "AYAR", "Tüm olaylar '%s' dosyasına yazılıyor (ekran düzeyi %d)", sec.gunluk,
                   sec.ekran_seviyesi);

    if (sistem_kur(&sis, &yap, sec.tarama_ms, sec.dot) != 0) {
        fprintf(stderr, "Sistem kurulamadı (bellek ya da pthread kaynağı yetersiz)\n");
        return 1;
    }
    signal(SIGINT, kesme_isleyici);

    t_bas   = zaman_ns();
    cpu_bas = islemci_suresi_sn();

    /* İzleyici iş parçacığı */
    if (pthread_create(&izleyici, NULL, izleyici_calistir, &sis) != 0) {
        fprintf(stderr, "İzleyici iş parçacığı oluşturulamadı\n");
        return 1;
    }

    /* Üretici / tüketici iş parçacıkları */
    for (i = 0; i < sis.is_sayisi; i++) {
        is_parcacigi_t *is   = &sis.isler[i];
        void *(*fonk)(void *) = is->rol == ROL_URETICI ? uretici_calistir : tuketici_calistir;

        if (pthread_create(&is->kimlik, NULL, fonk, is) != 0) {
            fprintf(stderr, "%s iş parçacığı oluşturulamadı; sistem durduruluyor\n", is->ad);
            atomic_store(&sis.durdur, 1);
            cikis_kodu = 1;
            break;
        }
        baslatilan++;
    }

    /* Ana iş parçacığı: süre dolana ya da Ctrl+C gelene kadar bekle */
    while (!atomic_load(&sis.durdur) && !g_kesme &&
           zaman_ns() - t_bas < (uint64_t)yap.sure_sn * 1000000000ULL)
        uyku_ms(50);

    if (g_kesme)
        gunluk_yaz(GL_OZET, "SISTEM", "Ctrl+C alındı, sistem erken durduruluyor");
    else
        gunluk_yaz(GL_OZET, "SISTEM", "Çalışma süresi (%d sn) doldu, iş parçacıkları durduruluyor",
                   yap.sure_sn);

    atomic_store(&sis.durdur, 1);
    herkesi_uyandir(&sis);

    for (i = 0; i < baslatilan; i++)
        pthread_join(sis.isler[i].kimlik, NULL);
    pthread_join(izleyici, NULL);

    gecen_sn = (double)(zaman_ns() - t_bas) / 1e9;
    ozet_hesapla(&sis, gecen_sn, islemci_suresi_sn() - cpu_bas, &ozet);
    sonuc_raporu_yazdir(&sis, &ozet);
    if (tutarlilik_kontrolu(&sis) != 0)
        cikis_kodu = 3;
    if (sec.csv != NULL && csv_satiri_ekle(sec.csv, &sis, &ozet) == 0)
        gunluk_yaz(GL_OZET, "SISTEM", "Sonuçlar '%s' dosyasına eklendi", sec.csv);

    sistem_yik(&sis);
    gunluk_kapat();
    return cikis_kodu;
}
