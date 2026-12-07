// ============================= BANK TRANSFERS (shared body) =============================
// tellers move money between accounts chosen with iw_rand; each account is a mutex. With
// LOCK_BY_ID the two account locks are taken in increasing id order (the fix); without it they
// are taken in (from, to) order, so two opposite transfers can deadlock.
// SMALL: 2 accounts, iw_main and one spawned teller, 1 transfer each (2 threads).
// FULL: 3 accounts, 3 spawned tellers, 2 transfers each, iw_main joins them (4 threads).

#ifdef IW_SMALL
#define ACCOUNTS 2
#define TELLERS 2
#define TRANSFERS 1
#else
#define ACCOUNTS 3
#define TELLERS 3
#define TRANSFERS 2
#endif

static iw_mutex_t account_lock[ACCOUNTS];
static int balance[ACCOUNTS];

// move one unit between two different random accounts
static void transfer() {
    int from = iw_rand(ACCOUNTS);
    int to = (from + 1 + iw_rand(ACCOUNTS - 1)) % ACCOUNTS;
#ifdef LOCK_BY_ID
    int first = from < to ? from : to;
    int second = from < to ? to : from;
#else
    int first = from;
    int second = to;
#endif
    iw_lock(account_lock[first]);
    iw_lock(account_lock[second]);
    balance[from]--;
    balance[to]++;
    iw_unlock(account_lock[second]);
    iw_unlock(account_lock[first]);
}

// do this teller's transfers
static void teller(void*) {
    for (int i = 0; i < TRANSFERS; i++) transfer();
}

// open the accounts, run the tellers, check that money is conserved
void iw_main() {
    for (int i = 0; i < ACCOUNTS; i++) {
        account_lock[i] = iw_mutex_create();
        balance[i] = 100;
    }
#ifdef IW_SMALL
    iw_tid_t t = iw_spawn(teller, nullptr);
    teller(nullptr);
    iw_join(t);
#else
    iw_tid_t t[TELLERS];
    for (int i = 0; i < TELLERS; i++) t[i] = iw_spawn(teller, nullptr);
    for (int i = 0; i < TELLERS; i++) iw_join(t[i]);
#endif
    int total = 0;
    for (int i = 0; i < ACCOUNTS; i++) total += balance[i];
    iw_check(total == 100 * ACCOUNTS, "money is conserved");
}
