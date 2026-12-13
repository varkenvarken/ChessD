#define _POSIX_C_SOURCE 200809L

#include <inttypes.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

enum { COUNTER_CAPACITY = 8192 };

typedef struct {
    uintptr_t function;
    uintptr_t call_site;
    uint64_t count;
} CallCount;

typedef struct ThreadCounts {
    CallCount entries[COUNTER_CAPACITY];
    struct ThreadCounts *next;
} ThreadCounts;

static _Thread_local ThreadCounts *thread_counts;
static ThreadCounts *all_thread_counts;
static pthread_mutex_t thread_counts_mutex = PTHREAD_MUTEX_INITIALIZER;
static atomic_bool collection_failed;

static void mark_failure(void) {
    atomic_store_explicit(&collection_failed, true, memory_order_relaxed);
}

static void write_counts(void) {
    if (atomic_load_explicit(&collection_failed, memory_order_relaxed)) {
        fputs("callgraph: instrumentation counter allocation or capacity failed\n", stderr);
        _Exit(EXIT_FAILURE);
    }

    const char *path = getenv("CHESSD_CALLGRAPH_COUNTS");
    if (!path || !*path) path = "build/callgraph-counts.csv";
    FILE *file = fopen(path, "w");
    if (!file) {
        perror("callgraph: cannot open count output");
        _Exit(EXIT_FAILURE);
    }
    if (fprintf(file, "function,call_site,count\n") < 0) {
        fclose(file);
        _Exit(EXIT_FAILURE);
    }

    for (ThreadCounts *thread = all_thread_counts; thread; thread = thread->next) {
        for (size_t i = 0; i < COUNTER_CAPACITY; ++i) {
            const CallCount *entry = &thread->entries[i];
            if (entry->count &&
                fprintf(file, "%" PRIxPTR ",%" PRIxPTR ",%" PRIu64 "\n",
                        entry->function, entry->call_site, entry->count) < 0) {
                fclose(file);
                _Exit(EXIT_FAILURE);
            }
        }
    }
    if (fclose(file) != 0) {
        perror("callgraph: cannot finish count output");
        _Exit(EXIT_FAILURE);
    }
}

static void initialize_call_counts(void) __attribute__((constructor, no_instrument_function));
static void initialize_call_counts(void) {
    if (atexit(write_counts) != 0) _Exit(EXIT_FAILURE);
}

void __cyg_profile_func_enter(void *function, void *call_site)
    __attribute__((no_instrument_function));
void __cyg_profile_func_exit(void *function, void *call_site)
    __attribute__((no_instrument_function));

void __cyg_profile_func_enter(void *function, void *call_site) {
    if (!thread_counts) {
        ThreadCounts *created = calloc(1, sizeof(*created));
        if (!created) {
            mark_failure();
            return;
        }
        if (pthread_mutex_lock(&thread_counts_mutex) != 0) {
            free(created);
            mark_failure();
            return;
        }
        created->next = all_thread_counts;
        all_thread_counts = created;
        thread_counts = created;
        if (pthread_mutex_unlock(&thread_counts_mutex) != 0) mark_failure();
    }

    uintptr_t function_address = (uintptr_t)function;
    uintptr_t call_site_address = (uintptr_t)call_site;
    size_t index = (size_t)((function_address >> 4) ^
                            (call_site_address >> 4) ^
                            (function_address >> 17)) & (COUNTER_CAPACITY - 1);
    for (size_t probed = 0; probed < COUNTER_CAPACITY; ++probed) {
        CallCount *entry = &thread_counts->entries[index];
        if (!entry->count) {
            entry->function = function_address;
            entry->call_site = call_site_address;
            entry->count = 1;
            return;
        }
        if (entry->function == function_address &&
            entry->call_site == call_site_address) {
            if (entry->count == UINT64_MAX) mark_failure();
            else ++entry->count;
            return;
        }
        index = (index + 1) & (COUNTER_CAPACITY - 1);
    }
    mark_failure();
}

void __cyg_profile_func_exit(void *function, void *call_site) {
    (void)function;
    (void)call_site;
}
