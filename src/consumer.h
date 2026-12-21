/*
 * consumer.h - Tüketici iş parçacığı (saf tüketici, dönüştürücü ve çoklu tüketici)
 */
#ifndef CONSUMER_H
#define CONSUMER_H

/* pthread_create ile başlatılır; arg bir is_parcacigi_t* olmalıdır. */
void *tuketici_calistir(void *arg);

#endif /* CONSUMER_H */
