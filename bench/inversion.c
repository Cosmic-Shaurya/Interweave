/* two-lock inversion with plain pthreads: one thread takes a then b, the other b then a.
   Usually finishes; deadlocks only if each thread gets its first lock before the other's second.
   Build: gcc -pthread inversion.c -o inversion   (no Interweave headers) */
#include <pthread.h>
#include <stdio.h>

static pthread_mutex_t a = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t b = PTHREAD_MUTEX_INITIALIZER;
static int balance = 0;

/* take a, then b */
static void* transfer_ab(void* arg) {
    (void)arg;
    pthread_mutex_lock(&a);
    pthread_mutex_lock(&b);
    balance++;
    pthread_mutex_unlock(&b);
    pthread_mutex_unlock(&a);
    return NULL;
}

/* take b, then a */
static void* transfer_ba(void* arg) {
    (void)arg;
    pthread_mutex_lock(&b);
    pthread_mutex_lock(&a);
    balance--;
    pthread_mutex_unlock(&a);
    pthread_mutex_unlock(&b);
    return NULL;
}

/* start both transfers and wait for them */
int main(void) {
    pthread_t t1, t2;
    pthread_create(&t1, NULL, transfer_ab, NULL);
    pthread_create(&t2, NULL, transfer_ba, NULL);
    pthread_join(t1, NULL);
    pthread_join(t2, NULL);
    printf("inversion: done, balance %d\n", balance);
    return 0;
}
