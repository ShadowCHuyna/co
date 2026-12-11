# co

stb-like библиотека: корутины на `ucontext` и асинхронный I/O через `io_uring`.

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

Ограничения: только Linux и ядро с `io_uring` (5.4+; отдельные операции, например `co_socket`, требуют 5.19+). Планировщик однопоточный.