/*
 * deadlock.h - Kilitlenme (deadlock) tespit ve izleme modülü
 *
 * Ayrı bir izleyici iş parçacığı belirli aralıklarla kayıt defterinin anlık
 * görüntüsünü alır, bir BEKLEME GRAFİĞİ (wait-for graph) kurar ve şunları arar:
 *
 *   - bloke olmuş iş parçacıkları   (kilit / dolu tampon / boş tampon bekleyenler)
 *   - kaynak çekişmesi              (hangi kilidi kim tutuyor, kaç kişi bekliyor)
 *   - döngüsel bekleme              (grafikte döngü) ve kalıcı ilerleyememe
 *
 * Kilitlenme doğrulanınca kullanıcıya ayrıntılı bir rapor gösterilir, bir kurban
 * seçilir ve kurbandan beklemesini bırakması istenir (kurtarma / recovery).
 */
#ifndef DEADLOCK_H
#define DEADLOCK_H

/* pthread_create ile başlatılır; arg bir sistem_t* olmalıdır. */
void *izleyici_calistir(void *arg);

#endif /* DEADLOCK_H */
