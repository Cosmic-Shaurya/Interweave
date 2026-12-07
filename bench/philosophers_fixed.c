/* the fixed version of philosophers.c: every philosopher picks up the lower-numbered fork first,
   so a circular wait is impossible.
   Build: gcc -pthread philosophers_fixed.c -o philosophers_fixed   (no Interweave headers) */
#include <pthread.h>
#include <stdio.h>

#define N 3

static pthread_mutex_t forks[N];
static int meals[N];

/* philosopher i eats once with forks i and (i+1) % N, lower-numbered fork first */
static void* philosopher(void* arg) {
    int i = (int)(long)arg;
    int first = i < (i + 1) % N ? i : (i + 1) % N;
    int second = i < (i + 1) % N ? (i + 1) % N : i;
    pthread_mutex_lock(&forks[first]);
    pthread_mutex_lock(&forks[second]);
    meals[i]++;
    pthread_mutex_unlock(&forks[second]);
    pthread_mutex_unlock(&forks[first]);
    return NULL;
}

/* lay the table, seat everyone, wait for them */
int main(void) {
    pthread_t t[N];
    for (int i = 0; i < N; i++) pthread_mutex_init(&forks[i], NULL);
    for (int i = 0; i < N; i++) pthread_create(&t[i], NULL, philosopher, (void*)(long)i);
    for (int i = 0; i < N; i++) pthread_join(t[i], NULL);
    printf("philosophers_fixed: everyone ate (%d %d %d)\n", meals[0], meals[1], meals[2]);
    return 0;
}
