# System V Shared Memory & Semaphore Clients

A Linux C++ inter-process communication project that demonstrates **System V shared memory** combined with **process-shared POSIX semaphores** to coordinate three independent client processes.

Instead of sending data through sockets, pipes, or message queues, all three processes attach to the same shared-memory region. A small shared structure acts as the communication area, while unnamed POSIX semaphores protect access to that shared data and coordinate process startup and shutdown.

The cleaned project uses a deterministic message ring:

```text
Client 3 -> Client 1 -> Client 2 -> Client 3 -> ...
```

Thirty messages are passed through the shared segment. Each client receives ten messages, updates the shared packet, and forwards ownership to the next client. Client 3 owns shared-memory initialization and final cleanup.

---

## Features

- Three independent Linux client processes
- System V shared-memory segment
- `ftok()` key generation
- `shmget()` segment creation/opening
- `shmat()` and `shmdt()` process attachment management
- `shmctl(..., IPC_RMID, ...)` cleanup
- Process-shared unnamed POSIX semaphores
- Mutual exclusion around the shared communication structure
- Startup synchronization
- Deterministic three-process message routing
- Shared packet counter
- Graceful automatic completion after 30 messages
- Signal-aware shutdown path
- Removal of stale shared memory before a new run
- Convenience start and stop scripts
- Strict compiler warnings

---

## Architecture

All three processes map the same `Memory` structure into their virtual address spaces.

```text
                       System V Shared Memory
                +--------------------------------+
                | packet_no                      |
                | srcClientNo                    |
                | destClientNo                   |
                | message[1024]                  |
                | sem_sync                       |
                | sem_access                     |
                +--------------------------------+
                     ^          ^          ^
                     |          |          |
               +----------+ +----------+ +----------+
               | Client 1 | | Client 2 | | Client 3 |
               +----------+ +----------+ +----------+
```

The shared-memory area is not copied between the processes. Each process is accessing the same underlying kernel-managed memory segment.

That makes shared memory extremely fast, but it also creates an important problem: multiple processes could modify the same bytes at the same time.

The project uses semaphores to prevent that race.

---

## Message Flow

Client 3 initializes the first packet:

```text
packet_no     = 0
source        = Client 3
destination   = Client 1
```

The clients then pass the packet around a ring:

```text
          +----------+
          | Client 1 |
          +----------+
               |
               v
          +----------+
          | Client 2 |
          +----------+
               |
               v
          +----------+
          | Client 3 |
          +----------+
               |
               +----------> back to Client 1
```

Example packet sequence:

```text
Packet 0  : Client 3 -> Client 1
Packet 1  : Client 1 -> Client 2
Packet 2  : Client 2 -> Client 3
Packet 3  : Client 3 -> Client 1
Packet 4  : Client 1 -> Client 2
Packet 5  : Client 2 -> Client 3
...
Packet 29 : Client 2 -> Client 3
```

With 30 packets total, every client receives exactly ten messages during a normal run.

---

## Project Structure

```text
sysv-shared-memory-semaphore-clients/
├── client.h
├── client1.cpp
├── client2.cpp
├── client3.cpp
├── MemDispatch
├── Makefile
├── start.sh
├── stop.sh
├── README.md
└── .gitignore
```

### `client.h`

Defines constants and the shared-memory structure used by every process.

### `client1.cpp`

Attaches to the existing segment, announces readiness, receives packets addressed to Client 1, and forwards them to Client 2.

### `client2.cpp`

Attaches to the existing segment, announces readiness, receives packets addressed to Client 2, and forwards them to Client 3.

### `client3.cpp`

Acts as the lifecycle owner of the IPC resources. It:

- creates the shared-memory segment
- initializes the process-shared semaphores
- initializes the first packet
- waits for Clients 1 and 2 to attach
- participates in the message ring
- waits for Clients 1 and 2 to detach
- destroys the semaphores
- removes the shared-memory segment

### `MemDispatch`

An intentionally empty file used by `ftok()` to generate a stable System V IPC key.

It should remain in the repository.

### `start.sh`

Starts Client 3 first because Client 3 owns IPC initialization, then starts Clients 1 and 2.

### `stop.sh`

Sends `SIGINT` to the client processes if a manual shutdown is needed.

---

## Shared Data Structure

The core structure is:

```cpp
struct Memory {
    int packet_no;
    unsigned short srcClientNo;
    unsigned short destClientNo;
    char message[BUF_LEN];
    sem_t sem_sync;
    sem_t sem_access;
};
```

### `packet_no`

Tracks the current message number and is also used to determine when the demonstration is complete.

### `srcClientNo`

Identifies which client generated the current message.

### `destClientNo`

Identifies which client should process the current packet.

### `message`

Stores the payload text.

### `sem_sync`

Coordinates lifecycle events:

- Clients 1 and 2 notify Client 3 when they have attached.
- Clients 1 and 2 notify Client 3 again before they detach.

### `sem_access`

Provides mutual exclusion for the shared packet data so only one process reads/modifies the packet at a time.

---

## System V Shared Memory

The project uses the System V shared-memory API.

Important calls include:

```text
ftok()
shmget()
shmat()
shmdt()
shmctl()
```

### `ftok()`

```cpp
ftok("MemDispatch", 65)
```

generates the key used to identify the shared-memory segment.

`ftok()` requires the referenced filesystem path to exist, which is why the empty `MemDispatch` file is tracked in the repository.

### `shmget()`

Client 3 creates the segment with:

```text
IPC_CREAT | IPC_EXCL | 0666
```

Clients 1 and 2 open the already-created segment rather than creating their own.

### `shmat()`

Attaches the shared segment to the current process and returns a pointer to the shared memory.

### `shmdt()`

Detaches the current process from the segment.

### `IPC_RMID`

Client 3 removes the shared segment with:

```cpp
shmctl(sharedMemoryId, IPC_RMID, nullptr)
```

after the other clients have finished.

---

## POSIX Semaphores in Shared Memory

The semaphore objects themselves are stored inside the shared-memory structure.

They are initialized with:

```cpp
sem_init(&memory->sem_access, 1, 1);
```

The second argument is `1`, meaning the semaphore is intended to be shared between processes rather than only between threads in one process.

### Access semaphore

`sem_access` behaves like a process-shared mutex.

Before examining or modifying the shared packet:

```text
sem_wait(sem_access)
```

After finishing:

```text
sem_post(sem_access)
```

This creates a critical section around the shared state.

Without it, two clients could simultaneously update fields such as `srcClientNo`, `destClientNo`, `packet_no`, and `message`, producing corrupted or inconsistent data.

---

## Startup Synchronization

IPC initialization must happen before other processes use the semaphore objects.

The startup sequence is therefore deliberate:

```text
start.sh
   |
   v
Start Client 3
   |
   v
Create shared memory
   |
   v
Initialize semaphores
   |
   v
Start Client 1 and Client 2
   |
   v
Client 1 posts sem_sync
Client 2 posts sem_sync
   |
   v
Client 3 receives both readiness notifications
   |
   v
Message exchange begins
```

This avoids attempting `sem_wait()` on uninitialized memory.

---

## Shutdown Synchronization

Client 3 is the owner of the shared-memory lifecycle, but it must not destroy the semaphores while Clients 1 and 2 are still using them.

The normal shutdown sequence is:

```text
30 packets processed
        |
        v
Clients detect completion
        |
        +--> Client 1 posts completion notification
        |
        +--> Client 2 posts completion notification
        |
        v
Client 3 waits for both notifications
        |
        v
Client 1 and Client 2 detach
        |
        v
Client 3 destroys semaphores
        |
        v
Client 3 detaches
        |
        v
Client 3 removes shared memory
```

This prevents one process from destroying synchronization objects while another process still depends on them.

---

## Requirements

Recommended environment:

- Linux
- Ubuntu / Debian / similar distribution
- WSL2 on Windows
- GCC / G++
- GNU Make
- Bash
- POSIX semaphore support
- System V IPC support

Install build tools on Ubuntu/WSL:

```bash
sudo apt update
sudo apt install build-essential
```

---

## Windows Note

This is a Linux/POSIX IPC project.

It uses headers and APIs such as:

```text
sys/ipc.h
sys/shm.h
unistd.h
semaphore.h
ftok()
shmget()
shmat()
```

These APIs are not native Windows IPC APIs.

If working from Windows, use WSL2 rather than trying to run the executables directly from Windows Command Prompt.

Git commands can still be run from Windows normally; only building/running this source requires a compatible Unix-like environment.

---

## Build

From the repository directory:

```bash
make
```

or:

```bash
make all
```

This creates:

```text
client1
client2
client3
```

Compiler options include:

```text
-std=c++17
-Wall
-Wextra
-Wpedantic
-pthread
```

Remove generated binaries with:

```bash
make clean
```

---

## Run

The simplest way to run the complete example is:

```bash
./start.sh
```

The script starts Client 3 first, waits briefly for IPC initialization, and then starts Clients 1 and 2.

All processes run in the background and the script waits for them to complete.

A normal execution ends automatically after 30 packets.

---

## Example Output

Output ordering can vary slightly because the programs are independent processes, but a normal run includes messages such as:

```text
Client 3 initialized shared memory. Waiting for Clients 1 and 2...
All clients are ready. Starting message exchange.

Client 1 received packet 0 from Client 3:
This is message 0 from client 3

Client 2 received packet 1 from Client 1:
This is message 1 from client 1

Client 3 received packet 2 from Client 2:
This is message 2 from client 2
```

The sequence continues until packet 29.

Normal completion includes:

```text
Client 1: DONE
Client 2: DONE
Client 3 removed the shared memory segment.
Client 3: DONE
```

---

## Manual Process Start

If you want to see the initialization order directly, use separate terminals.

### Terminal 1

```bash
./client3
```

### Terminal 2

```bash
./client1
```

### Terminal 3

```bash
./client2
```

Client 3 must be started first.

---

## Manual Shutdown

To signal all three clients:

```bash
./stop.sh
```

The normal automatic 30-message completion is preferred for testing the full workflow.

---

## Inspecting Shared Memory

Linux provides `ipcs` for viewing active System V IPC resources.

While the application is running:

```bash
ipcs -m
```

You should see a shared-memory segment owned by your user.

After a successful normal run, the project removes its segment and it should no longer appear.

---

## Removing a Stale Segment Manually

The cleaned Client 3 automatically removes a stale segment associated with this project before creating a fresh one.

For general System V IPC troubleshooting, you can inspect segment IDs with:

```bash
ipcs -m
```

and remove a specific abandoned segment using:

```bash
ipcrm -m <shmid>
```

Be careful not to remove IPC segments belonging to unrelated programs.

---

## Reliability Improvements Made for the Public Version

The original project contained the main shared-memory and semaphore concepts but also several lifecycle issues that could cause undefined behavior or prevent all three clients from participating reliably.

The public version keeps the same core technology and three-client concept while fixing those problems.

### Shared semaphores were used before initialization

The original startup script launched Clients 1 and 2 first. Those processes attached to shared memory and immediately called `sem_wait()`.

Client 3, however, was responsible for calling `sem_init()` and was launched later.

That means Clients 1 and 2 could operate on uninitialized semaphore memory.

The cleaned version establishes a clear ownership rule:

```text
Client 3 initializes first
then Clients 1 and 2 attach
```

### Semaphore destruction after `shmdt()`

The original Client 3 detached from shared memory and then attempted to call `sem_destroy()` through the detached pointer.

After `shmdt()`, that shared-memory pointer is no longer valid.

The cleaned version destroys the semaphores **before** detaching.

### Shared-memory removal race

The original Client 3 could remove the segment while other clients were still active.

The cleaned version uses lifecycle synchronization so Client 3 waits for Clients 1 and 2 to signal completion before destroying the synchronization objects and removing the segment.

### Loop completion did not represent messages processed

The original clients used fixed `for` loops that incremented even when a packet was addressed to a different client. A process could therefore finish its loop without actually receiving the intended number of messages.

The cleaned version uses the shared packet number as the completion condition.

### Client 2 could route to itself

The original Client 2 destination expression could choose Client 2 as its own next destination.

The cleaned public demo uses a deterministic ring:

```text
1 -> 2 -> 3 -> 1
```

This gives every client equal participation and makes the IPC behavior easier to verify.

### Busy-loop pressure

Processes that do not currently own the packet sleep briefly after releasing the semaphore, reducing unnecessary CPU usage while preserving the simple polling design.

---

## Verification Results

The cleaned project was compiled with strict warnings and tested as a complete three-process system.

During the verification run:

- all three clients attached successfully
- all 30 packets were processed
- Client 1 received 10 packets
- Client 2 received 10 packets
- Client 3 received 10 packets
- all clients exited normally
- Client 3 removed the shared-memory segment
- no project shared-memory segment remained afterward

This confirms both the message-routing path and the IPC cleanup path.

---

## Current Limitations

This project is an IPC demonstration rather than a general-purpose messaging framework.

Current limitations include:

- fixed number of three clients
- one shared message slot
- only one packet can be in transit at a time
- polling between packet checks
- fixed message count
- no dynamic client registration
- no persistent messages
- no crash recovery if a process dies while holding the semaphore
- filesystem key generation through `ftok()`
- no robust semaphore support for owner-death recovery

Because a standard POSIX semaphore does not automatically recover ownership if a process terminates at the wrong moment, a production design would need more extensive failure handling.

---

## Possible Future Improvements

Possible extensions include:

- configurable number of clients
- circular buffer in shared memory
- multiple message slots
- producer/consumer design
- sequence acknowledgements
- per-client semaphores
- event-driven notification instead of polling
- stronger crash recovery
- process registration table
- timestamps
- binary message structures
- shared-memory metrics
- a coordinator process separate from the clients
- POSIX `shm_open()` comparison implementation
- System V semaphore comparison implementation

---

## Shared Memory vs Other IPC Methods

This project is useful alongside socket, pipe, and message-queue examples because shared memory has a different communication model.

### Socket / pipe / message queue

Data is normally sent through a kernel-managed communication channel:

```text
Process A -> send/write -> kernel -> receive/read -> Process B
```

### Shared memory

Both processes access the same memory:

```text
Process A ----+
              |
              v
          Shared Data
              ^
              |
Process B ----+
```

This can reduce copying and provide very high performance, but synchronization becomes the programmer's responsibility.

That is why the semaphore portion of this project is just as important as the shared-memory portion.

---

## What This Project Demonstrates

Key systems-programming concepts shown in this repository include:

- inter-process communication
- System V shared memory
- shared addressable data between processes
- IPC key generation
- process-shared POSIX semaphores
- critical sections
- mutual exclusion
- race-condition prevention
- process startup ordering
- IPC resource ownership
- lifecycle synchronization
- signal handling
- shared-state message routing
- kernel IPC inspection and cleanup

The central lesson is that sharing memory between processes is only half of the problem. Once multiple processes can access the same memory, they also need a reliable protocol for deciding **who may access it, when it is initialized, when work is complete, and who is responsible for cleanup**.
