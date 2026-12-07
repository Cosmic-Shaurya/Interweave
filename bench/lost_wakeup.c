/* lost wake-up with plain pthreads: the consumer waits on a condvar without checking a flag, so a
   signal sent before it starts waiting is lost and it sleeps forever.
   Build: gcc -pthread lost_wakeup.c -o lost_wakeup   (no Interweave headers) */
#include <pthread.h>
#include <stdio.h>

static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t ready = PTHREAD_COND_INITIALIZER;
static int item = 0;

/* wait once for the item (bug: no "while (!item)" loop) */
static void* consumer(void* arg) {
    (void)arg;
    pthread_mutex_lock(&m);
    pthread_cond_wait(&ready, &m);
    item--;
    pthread_mutex_unlock(&m);
    return NULL;
}

/* produce one item and signal */
static void* producer(void* arg) {
    (void)arg;
    pthread_mutex_lock(&m);
    item++;
    pthread_cond_signal(&ready);
    pthread_mutex_unlock(&m);
    return NULL;
}

/* start consumer and producer and wait for both */
int main(void) {
    pthread_t c, p;
    pthread_create(&c, NULL, consumer, NULL);
    pthread_create(&p, NULL, producer, NULL);
    pthread_join(c, NULL);
    pthread_join(p, NULL);
    printf("lost_wakeup: done, item %d\n", item);
    return 0;
}
