#pragma once
// Заглушка для ПК-тестів: лише те, що потрібно core/events.h.
#include <stdint.h>
typedef uint32_t TickType_t;
#define portMAX_DELAY 0xFFFFFFFFu

#define HEAP_DIAGF(...) ((void)0)
