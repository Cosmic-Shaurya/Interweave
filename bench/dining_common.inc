// ============================= DINING PHILOSOPHERS (shared body) =============================
// PHILOSOPHERS forks (mutexes) around a table; philosopher i uses forks i and (i+1) % N.
// STRATEGY picks the fork order:
//   NAIVE       left (i) then right (i+1): every philosopher can hold its left fork and wait
//   ASYMMETRIC  even philosophers left first, odd philosophers right first
//   ORDERED     lower-numbered fork first (a global lock order)
//   WAITER      naive order, but a semaphore admits at most N-1 philosophers at once
// SMALL: iw_main is philosopher 0 and spawns the rest, 1 meal each (N threads).
// FULL: iw_main spawns all N philosophers and joins them, ROUNDS meals each (N+1 threads).

#define NAIVE 0
#define ASYMMETRIC 1
#define ORDERED 2
#define WAITER 3

#ifdef IW_SMALL
#define ROUNDS 1
#elif !defined(ROUNDS)
#define ROUNDS 2
#endif

static iw_mutex_t fork_lock[PHILOSOPHERS];
static iw_sem_t seats;
static int meals[PHILOSOPHERS];

// philosopher i eats ROUNDS times
static void philosopher(void* arg) {
    int i = (int)(long)arg;
    int left = i;
    int right = (i + 1) % PHILOSOPHERS;
    int first = left, second = right;
    if (STRATEGY == ASYMMETRIC && i % 2 == 1) {
        first = right;
        second = left;
    }
    if (STRATEGY == ORDERED && right < left) {
        first = right;
        second = left;
    }

    for (int r = 0; r < ROUNDS; r++) {
        if (STRATEGY == WAITER) iw_sem_wait(seats);
        iw_lock(fork_lock[first]);
        iw_lock(fork_lock[second]);
        meals[i]++;
        iw_unlock(fork_lock[second]);
        iw_unlock(fork_lock[first]);
        if (STRATEGY == WAITER) iw_sem_post(seats);
    }
}

// lay the table and seat the philosophers
void iw_main() {
    for (int i = 0; i < PHILOSOPHERS; i++) fork_lock[i] = iw_mutex_create();
    if (STRATEGY == WAITER) seats = iw_sem_init(PHILOSOPHERS - 1);
#ifdef IW_SMALL
    for (int i = 1; i < PHILOSOPHERS; i++) iw_spawn(philosopher, (void*)(long)i);
    philosopher((void*)0L);
#else
    iw_tid_t t[PHILOSOPHERS];
    for (int i = 0; i < PHILOSOPHERS; i++) t[i] = iw_spawn(philosopher, (void*)(long)i);
    for (int i = 0; i < PHILOSOPHERS; i++) iw_join(t[i]);
    for (int i = 0; i < PHILOSOPHERS; i++) iw_check(meals[i] == ROUNDS, "every philosopher ate");
#endif
}
