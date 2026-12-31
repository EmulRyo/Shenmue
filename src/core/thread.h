#ifndef __THREAD_H__
#define __THREAD_H__

#include <stdbool.h>
#ifndef _WIN32
#include <pthread.h>
#endif

// Threads and atomic counters, on Win32 or POSIX threads

// A static variable with a value for each thread
#ifdef _MSC_VER
#define THREAD_LOCAL __declspec(thread)
#else
#define THREAD_LOCAL _Thread_local
#endif

typedef struct ThreadInstance* Thread;
typedef void (*ThreadFunc)(void* arg);

// Starts running func(arg) in a new thread. NULL if it can't be created
Thread Thread_Create(ThreadFunc func, void* arg);
// Waits for the thread to end and frees it
void   Thread_Join(Thread thread);
// Stops this thread for at least a time
void   Thread_Sleep(unsigned int milliseconds);

// A lock that only one thread has at a time, not twice the same one. Static and zeroed, it is ready
typedef struct {
#ifdef _WIN32
    void*           lock;   // SRWLOCK
#else
    pthread_mutex_t lock;
#endif
} Mutex;

void Mutex_Lock(Mutex* mutex);
void Mutex_Unlock(Mutex* mutex);

typedef struct { volatile long value; } AtomicInt;

long Atomic_Load(AtomicInt* atomic);
void Atomic_Store(AtomicInt* atomic, long value);
// Adds 1 and returns the value before
long Atomic_FetchIncrement(AtomicInt* atomic);
// Adds value and returns the value before
long Atomic_FetchAdd(AtomicInt* atomic, long value);

#endif
