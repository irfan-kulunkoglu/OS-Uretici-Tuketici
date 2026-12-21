/*
 * producer.h - Üretici iş parçacığı
 */
#ifndef PRODUCER_H
#define PRODUCER_H

/* pthread_create ile başlatılır; arg bir is_parcacigi_t* olmalıdır. */
void *uretici_calistir(void *arg);

#endif /* PRODUCER_H */
