/* three dining philosophers with plain pthreads: each picks up the left fork, then the right.
   Build: gcc -pthread philosophers.c -o philosophers   (no Interweave headers) */
#include <pthread.h>
#include <stdio.h>

#define N 3

static pthread_mutex_t forks[N];
static int meals[N];

/* philosopher i eats once with forks i and (i+1) % N */
static void* philosopher(void* arg) {
    int i = (int)(long)arg;
    pthread_mutex_lock(&forks[i]);
    pthread_mutex_lock(&forks[(i + 1) % N]);
    meals[i]++;
    pthread_mutex_unlock(&forks[(i + 1) % N]);
    pthread_mutex_unlock(&forks[i]);
    return NULL;
}

/* lay the table, seat everyone, wait for them */
int main(void) {
    pthread_t t[N];
    for (int i = 0; i < N; i++) pthread_mutex_init(&forks[i], NULL);
    for (int i = 0; i < N; i++) pthread_create(&t[i], NULL, philosopher, (void*)(long)i);
    for (int i = 0; i < N; i++) pthread_join(t[i], NULL);
    printf("philosophers: everyone ate (%d %d %d)\n", meals[0], meals[1], meals[2]);
    return 0;
}
