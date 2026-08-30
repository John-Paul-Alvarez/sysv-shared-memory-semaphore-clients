#ifndef CLIENT_H
#define CLIENT_H

#include <semaphore.h>

constexpr char MEMNAME[] = "MemDispatch";
constexpr int BUF_LEN = 1024;
constexpr int NUM_MESSAGES = 30;

struct Memory {
    int packet_no;
    unsigned short srcClientNo;
    unsigned short destClientNo;
    char message[BUF_LEN];
    sem_t sem_sync;
    sem_t sem_access;
};

#endif
