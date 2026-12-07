/* a deadlock hidden among heavy contention: three workers fight over one hot lock many times
   while two other threads take locks a and b in opposite order. The deadlock needs just one
   thread switch, but a full search must also try every ordering of the hot-lock sections.
   Build: gcc -pthread hot_contention.c -o hot_contention   (no Interweave headers) */
#include <pthread.h>
#include <stdio.h>

#define WORKERS 2
#define ROUNDS 12

static pthread_mutex_t hot = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t a = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t b = PTHREAD_MUTEX_INITIALIZER;
static int counter = 0;

/* take the hot lock ROUNDS times */
static void* worker(void* arg) {
    (void)arg;
    for (int i = 0; i < ROUNDS; i++) {
        pthread_mutex_lock(&hot);
        counter++;
        pthread_mutex_unlock(&hot);
    }
    return NULL;
}

/* take a, then b */
static void* order_ab(void* arg) {
    (void)arg;
    pthread_mutex_lock(&a);
    pthread_mutex_lock(&b);
    pthread_mutex_unlock(&b);
    pthread_mutex_unlock(&a);
    return NULL;
}

/* take b, then a */
static void* order_ba(void* arg) {
    (void)arg;
    pthread_mutex_lock(&b);
    pthread_mutex_lock(&a);
    pthread_mutex_unlock(&a);
    pthread_mutex_unlock(&b);
    return NULL;
}

/* start every thread and wait for all of them */
int main(void) {
    pthread_t w[WORKERS], t1, t2;
    for (int i = 0; i < WORKERS; i++) pthread_create(&w[i], NULL, worker, NULL);
    pthread_create(&t1, NULL, order_ab, NULL);
    pthread_create(&t2, NULL, order_ba, NULL);
    for (int i = 0; i < WORKERS; i++) pthread_join(w[i], NULL);
    pthread_join(t1, NULL);
    pthread_join(t2, NULL);
    printf("hot_contention: done, counter %d\n", counter);
    return 0;
}
