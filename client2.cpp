#include "client.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <unistd.h>

namespace {
constexpr unsigned short CLIENT_NO = 2;
volatile sig_atomic_t isRunning = 1;

void signalHandler(int signalNumber) {
    if (signalNumber == SIGINT || signalNumber == SIGTERM) {
        isRunning = 0;
    }
}

unsigned short nextDestination() {
    return 3; // Continue the ring: Client 2 -> Client 3
}

bool waitForSemaphore(sem_t* semaphore) {
    while (sem_wait(semaphore) < 0) {
        if (errno == EINTR) {
            if (!isRunning) {
                return false;
            }
            continue;
        }
        std::perror("sem_wait");
        return false;
    }
    return true;
}
} // namespace

int main() {
    std::signal(SIGINT, signalHandler);
    std::signal(SIGTERM, signalHandler);

    const key_t key = ftok(MEMNAME, 65);
    if (key == -1) {
        std::perror("ftok");
        return 1;
    }

    const int sharedMemoryId = shmget(key, sizeof(Memory), 0666);
    if (sharedMemoryId < 0) {
        std::cerr << "Client 2 could not find the shared memory segment. Start Client 3 first.\n";
        std::perror("shmget");
        return 1;
    }

    auto* memory = static_cast<Memory*>(shmat(sharedMemoryId, nullptr, 0));
    if (memory == reinterpret_cast<void*>(-1)) {
        std::perror("shmat");
        return 1;
    }

    std::cout << "Client 2 attached to shared memory.\n";
    sem_post(&memory->sem_sync); // Tell Client 3 this client is ready.

    while (isRunning) {
        if (!waitForSemaphore(&memory->sem_access)) {
            break;
        }

        if (memory->packet_no >= NUM_MESSAGES) {
            sem_post(&memory->sem_access);
            break;
        }

        if (memory->destClientNo == CLIENT_NO) {
            std::cout << "Client 2 received packet " << memory->packet_no
                      << " from Client " << memory->srcClientNo << ":\n"
                      << memory->message << '\n';

            ++memory->packet_no;

            if (memory->packet_no >= NUM_MESSAGES) {
                memory->destClientNo = 0;
                std::snprintf(memory->message, BUF_LEN, "Message exchange complete.");
            } else {
                memory->srcClientNo = CLIENT_NO;
                memory->destClientNo = nextDestination();
                std::snprintf(memory->message,
                              BUF_LEN,
                              "This is message %d from client %d",
                              memory->packet_no,
                              CLIENT_NO);
            }
        }

        sem_post(&memory->sem_access);
        usleep(10000);
    }

    if (!isRunning && waitForSemaphore(&memory->sem_access)) {
        memory->packet_no = NUM_MESSAGES;
        memory->destClientNo = 0;
        std::snprintf(memory->message, BUF_LEN, "Shutdown requested by Client 2.");
        sem_post(&memory->sem_access);
    }

    sem_post(&memory->sem_sync); // Tell Client 3 this client is finished.
    shmdt(memory);
    std::cout << "Client 2: DONE\n";
    return 0;
}
