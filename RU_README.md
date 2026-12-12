# co

stb-style библиотека: корутины на `ucontext` и асинхронный I/O через `io_uring`.

> in english: [README.md](README.md)

## Что есть

**Корутины**
- `co_init` / `co_resume` / `co_yield` — ручное управление: resume/yield с передачей значения в обе стороны (`co_resume_v` / `co_yield_v`, `co_resumed_value` / `co_yielded_value`).
- состояние корутины (`co_state`), `co_exit`, `co_destroy` (безопасное освобождение, в т.ч. из самой корутины).

**Планировщик** (`co_sched_*`)
- `co_sched_spawn` / `co_sched_run` / `co_sched_stop` — много корутин, один поток; корутина останавливается на `co_yield()` и возвращается в очередь.
- `co_suspend` / `co_sched_wake` — корутина спит до внешнего пробуждения (можно с значением).

**Ожидание завершения**
- `co_join`, `co_join_all`, `co_join_any` — ждать одну/все/любую из корутин.

**Асинхронный I/O** — выглядит блокирующим, на самом деле `io_uring`, корутина спит до готовности:
- файлы: `co_read`, `co_write`, `co_pread`, `co_pwrite`, `co_readv`, `co_writev`, `co_close`, `co_fsync`.
- сеть: `co_socket`, `co_accept`, `co_connect`, `co_send`, `co_recv`, `co_sendmsg`, `co_recvmsg`, `co_shutdown`.
- ожидание: `co_poll` (с таймаутом), `co_sleep_ms`.
- `co_cancel` — отменить незавершённые I/O корутины.

**Синхронизация**
- `co_mutex_t`: `co_mutex_lock`, `co_mutex_unlock`, `co_mutex_try_lock` — мьютекс между корутинами одного планировщика.

**Настройка**
- размер стека корутины и guard-страница (`CORO_DEFAULT_STACK`, `co_init_opt`), глубина очереди io_uring (`co_sched_init`).

**Примеры в `examples/`**
- `generator` — корутина-генератор без планировщика.
- `loop` — две корутины по очереди уступают друг другу через yield.
- `asyncio` — две корутины параллельно читают файлы.
- `echo_server` / `echo_client` — TCP-сервер (клиент на соединение в своей корутине) и клиент с чтением сокета и stdin в разных корутинах.

пример генератора:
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

Примеры лежат в `examples/` и запускаются так: `make example E=<name>`. <br/>
Тесты — `make test`. <br/>
Настройки сборки — в `config.mk`.

Ограничения: только Linux и ядро с `io_uring` (5.19+). Планировщик однопоточный.