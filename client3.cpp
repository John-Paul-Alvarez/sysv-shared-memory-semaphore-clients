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
constexpr unsigned short CLIENT_NO = 3;
volatile sig_atomic_t isRunning = 1;

void signalHandler(int signalNumber) {
    if (signalNumber == SIGINT || signalNumber == SIGTERM) {
        isRunning = 0;
    }
}

unsigned short nextDestination() {
    return 1; // Continue the ring: Client 3 -> Client 1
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

    // Client 3 owns initialization and cleanup. Remove a stale segment from a
    // previous interrupted run before creating a fresh one.
    const int staleId = shmget(key, sizeof(Memory), 0666);
    if (staleId >= 0) {
        shmctl(staleId, IPC_RMID, nullptr);
    }

    const int sharedMemoryId = shmget(key, sizeof(Memory), IPC_CREAT | IPC_EXCL | 0666);
    if (sharedMemoryId < 0) {
        std::perror("shmget");
        return 1;
    }

    auto* memory = static_cast<Memory*>(shmat(sharedMemoryId, nullptr, 0));
    if (memory == reinterpret_cast<void*>(-1)) {
        std::perror("shmat");
        shmctl(sharedMemoryId, IPC_RMID, nullptr);
        return 1;
    }

    if (sem_init(&memory->sem_sync, 1, 0) < 0 ||
        sem_init(&memory->sem_access, 1, 1) < 0) {
        std::perror("sem_init");
        shmdt(memory);
        shmctl(sharedMemoryId, IPC_RMID, nullptr);
        return 1;
    }

    memory->packet_no = 0;
    memory->srcClientNo = CLIENT_NO;
    memory->destClientNo = 1;
    std::memset(memory->message, 0, BUF_LEN);
    std::snprintf(memory->message, BUF_LEN, "This is message 0 from client 3");

    std::cout << "Client 3 initialized shared memory. Waiting for Clients 1 and 2...\n";

    // Clients 1 and 2 each post once after they attach.
    if (!waitForSemaphore(&memory->sem_sync) ||
        !waitForSemaphore(&memory->sem_sync)) {
        isRunning = 0;
    }

    if (isRunning) {
        std::cout << "All clients are ready. Starting message exchange.\n";
    }

    while (isRunning) {
        if (!waitForSemaphore(&memory->sem_access)) {
            break;
        }

        if (memory->packet_no >= NUM_MESSAGES) {
            sem_post(&memory->sem_access);
            break;
        }

        if (memory->destClientNo == CLIENT_NO) {
            std::cout << "Client 3 received packet " << memory->packet_no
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
        std::snprintf(memory->message, BUF_LEN, "Shutdown requested by Client 3.");
        sem_post(&memory->sem_access);
    }

    // Clients 1 and 2 post once more immediately before detaching.
    waitForSemaphore(&memory->sem_sync);
    waitForSemaphore(&memory->sem_sync);

    sem_destroy(&memory->sem_access);
    sem_destroy(&memory->sem_sync);
    shmdt(memory);
    shmctl(sharedMemoryId, IPC_RMID, nullptr);

    std::cout << "Client 3 removed the shared memory segment.\n";
    std::cout << "Client 3: DONE\n";
    return 0;
}
