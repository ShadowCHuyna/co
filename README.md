# co

stb-style library: coroutines on `ucontext` and async I/O via `io_uring`.

> на русском: [RU_README.md](RU_README.md)

## What's inside

**Coroutines**
- `co_init` / `co_resume` / `co_yield` — manual control: resume/yield with values passed both ways (`co_resume_v` / `co_yield_v`, `co_resumed_value` / `co_yielded_value`).
- coroutine state (`co_state`), `co_exit`, `co_destroy` (safe freeing, including from the coroutine itself).

**Scheduler** (`co_sched_*`)
- `co_sched_spawn` / `co_sched_run` / `co_sched_stop` — many coroutines, one thread; a coroutine stops at `co_yield()` and goes back into the queue.
- `co_suspend` / `co_sched_wake` — a coroutine sleeps until woken from outside (optionally with a value).

**Joining**
- `co_join`, `co_join_all`, `co_join_any` — wait for one / all / any of the coroutines.

**Async I/O** — looks blocking, actually `io_uring`; the coroutine sleeps until ready:
- files: `co_read`, `co_write`, `co_pread`, `co_pwrite`, `co_readv`, `co_writev`, `co_close`, `co_fsync`.
- network: `co_socket`, `co_accept`, `co_connect`, `co_send`, `co_recv`, `co_sendmsg`, `co_recvmsg`, `co_shutdown`.
- waiting: `co_poll` (with timeout), `co_sleep_ms`.
- `co_cancel` — cancel a coroutine's pending I/O.

**Synchronization**
- `co_mutex_t`: `co_mutex_lock`, `co_mutex_unlock`, `co_mutex_try_lock` — mutex between coroutines of one scheduler.

**Configuration**
- coroutine stack size and guard page (`CORO_DEFAULT_STACK`, `co_init_opt`), io_uring queue depth (`co_sched_init`).

**Examples in `examples/`**
- `generator` — coroutine-generator without a scheduler.
- `loop` — two coroutines taking turns via yield.
- `asyncio` — two coroutines reading files in parallel.
- `echo_server` / `echo_client` — TCP server (one coroutine per connection) and a client reading socket and stdin in separate coroutines.

generator example:
```c
#define CO_IMPLEMENTATION
#include "co.h"
#include <stdio.h>

void generator(int count) {
    for (int i = 0; i < count; i++)
        co_yield_v((void*)i);
}

int main() {
    co_t coro; 
    co_init(&coro, (co_fn)generator, (void*)5);
    
    while (co_resume(&coro) == CORO_YIELDED)
        printf("generated out: %d\n", (int)co_yielded_value(&coro));

    return 0;
}
```

Examples are in `examples/` and run with: `make example E=<name>`. <br/>
Tests — `make test`. <br/>
Build settings — in `config.mk`.

Limitations: Linux only, kernel with `io_uring` (5.19+). The scheduler is single-threaded.