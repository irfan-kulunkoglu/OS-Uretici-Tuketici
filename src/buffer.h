/*
 * buffer.h - Paylaşılan sınırlı tampon (bounded buffer) sistemi
 *
 * Tampon, sabit kapasiteli dairesel bir dizidir (FIFO). İşlemleri:
 *   tampon_dolu_mu / tampon_bos_mu : dolu-boş kontrolleri
 *   tampon_koy                     : ekleme  (doluysa boş yer açılana kadar bekler)
 *   tampon_al                      : çıkarma (boşsa öğe gelene kadar bekler)
 *   tampon_coklu_al                : birden fazla tampondan aynı anda birer öğe alma
 *
 * Bekleyen işlemler mutex + koşul değişkeni (monitor deseni) ile gerçekleştirilir.
 */
#ifndef BUFFER_H
#define BUFFER_H

#include "core.h"
#include "sync.h"

int  tampon_baslat(tampon_t *t, int no, char ad, int kapasite);
void tampon_yik(tampon_t *t);

/* Kontroller çağıran tamponun kilidini tutarken anlamlıdır (aksi halde anlık bir tahmin) */
int  tampon_dolu_mu(tampon_t *t);
int  tampon_bos_mu(tampon_t *t);

islem_sonucu_t tampon_koy(is_parcacigi_t *is, tampon_t *t, const oge_t *oge);
islem_sonucu_t tampon_al(is_parcacigi_t *is, tampon_t *t, oge_t *oge);

/* is->girdiler[] dizisindeki tüm tamponlardan birer öğe alır (ogeler[] doldurulur).
 * Kilitleri girdilerin YAZILDIĞI SIRAYLA alır; tüm tamponlarda öğe yoksa kilitleri
 * bırakır, kısa süre bekler ve yeniden dener (tut-ve-bekle yapmaz). */
islem_sonucu_t tampon_coklu_al(is_parcacigi_t *is, oge_t *ogeler);

#endif /* BUFFER_H */
