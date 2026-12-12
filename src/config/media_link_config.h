#pragma once

// [P1] Налаштування UART-лінка з media-модулем (ESP32-WROOM) — core/media_link*.*, core/media_protocol.*.
// Джерело значень — docs/UART_CONTRACT.md репозиторію media_esp32 (proto_ver = 6, P8f-b; було 5 у P8a, 4 до нього); у коментарях
// «розд. N» = розділ контракту. Файл без залежностей від Arduino (його включає й чистий код для тестів на ПК).
// Прапорці MEDIA_LINK / MEDIA_LINK_DEBUG / MEDIA_LINK_TEST — у config/features.h.

#include <stddef.h>
#include <stdint.h>

namespace media_link_cfg {

// --- Фізичний рівень і протокол ---
constexpr uint32_t kBaud = 921600;       // розд. 1: 8N1, без flow control
constexpr uint8_t kProtoVer = 6;         // розд. 7: підтримувана версія протоколу [P8f-b: 5 -> 6; P8a: 4 -> 5; з модулем proto 5 (fw 1.1.x) / proto 4 — Incompatible]
constexpr size_t kMaxFrameBytes = 255;   // розд. 2: максимум на кадр разом зі службовими ($, *, XX, LF)
// Службові байти кадру: '$' + '*' + 2 hex + LF = 5.
constexpr size_t kFrameOverheadBytes = 5;
constexpr size_t kMaxBodyBytes = kMaxFrameBytes - kFrameOverheadBytes;  // 250
constexpr size_t kMaxArgs = 8;           // найбільше полів у кадрі (разом з ім'ям — не рахується)
constexpr size_t kMaxNameBytes = 15;     // довше ім'я команди / події = невідома

// --- Час (розд. 3) ---
constexpr uint32_t kHbPeriodMs = 1000;       // HB в обидва боки
constexpr uint32_t kLinkTimeoutMs = 3000;    // немає валідного кадру -> партнер недоступний (Offline)
constexpr uint32_t kHelloRetryMs = 1000;     // повтор HELLO у стані Handshake
constexpr uint32_t kHelloMinGapMs = 200;     // не частіше (відповідь на «чужий» READY)
constexpr uint32_t kHelloReplyWindowMs = 1500;  // READY у цьому вікні після HELLO = відповідь на нього
// Резерв: якщо після READY не прийшов жоден STATE — просимо повний стан командою GET.
constexpr uint32_t kStateWaitMs = 1000;
constexpr uint32_t kGetRetryMs = 1000;
constexpr uint8_t kGetMaxAttempts = 3;

// --- Черга команд ---
constexpr size_t kCmdFrameMax = 48;    // буфер кадру команди на стеку (найдовший кадр ≈ 20 Б)
constexpr uint8_t kCmdQueueLen = 16;   // не менше за початковий набір (7 команд)

// --- Діапазони (розд. 4) ---
constexpr int kLvlMinDb = -40;
constexpr int kLvlMaxDb = 0;
constexpr uint8_t kRepeatMax = 2;

// --- Розміри текстових полів дзеркала (байт разом з '\0'; UTF-8, довші обрізаються по межі символу) ---
constexpr size_t kFwTextMax = 24;
constexpr size_t kArtistMax = 96;
constexpr size_t kTitleMax = 128;   // як AppStateData::trackTitle
constexpr size_t kAlbumMax = 96;
constexpr size_t kFolderMax = 96;
constexpr size_t kBtNameMax = 48;
constexpr size_t kErrCodeMax = 24;
constexpr size_t kErrDetailMax = 32;
constexpr size_t kEventTextMax = 128;  // буфер тексту події після розбору (>= усіх полів вище)

// --- UART1 на S3 ---
// Буфери мінімальні: внутрішня RAM на радіо вже на межі (≈ 26 КБ вільно, пороги погоди 20 КБ).
constexpr size_t kRxBufferBytes = 1024;   // повний стан (STATE..TIME) ≈ 9 кадрів, у гіршому випадку ≈ 600 Б
constexpr size_t kTxBufferBytes = 256;    // наші кадри короткі (≤ ≈ 25 Б); 255 Б — межа контракту
constexpr size_t kRxChunk = 64;           // скільки байтів обробляємо за одне взяття м'ютекса

// --- Задача (ядро 0; ядро 1 — лише аудіо; на рівні async_tcp (2) і UI (2), нижче за AppController (3)) ---
constexpr const char* kTaskName = "media_link";
// Виміряно (з консолею MEDIA_LINK_TEST): 4096 -> вільний мінімум 316 Б, 6144 -> 2172 Б. Після виносу буферів кадру зі стека
// (Frame / Message / Event — члени ядра в PSRAM) і MediaState консолі в static цього вистачає на 3072; перевірити media.stats.
constexpr uint32_t kTaskStackBytes = 3072;
constexpr uint8_t kTaskPriority = 2;        // 2, а не 1: при 1 веб / UI могли б затримати читання UART понад 10 мс
constexpr int kTaskCore = 0;
constexpr uint32_t kTaskPeriodMs = 5;       // 5 мс ≈ 460 Б на 921600 бод < kRxBufferBytes
constexpr uint32_t kLockTimeoutMs = 3;      // очікування м'ютекса зі сторони інших задач
constexpr uint32_t kTaskLockMs = 20;        // очікування м'ютекса самою задачею (байти лишаються в буфері UART)

// --- Лог / діагностика ---
constexpr uint32_t kDebugFrameLogCount = 24;   // перші N кадрів (rx і tx разом) друкуються в лог
constexpr uint32_t kBadLogPeriodMs = 5000;     // зведення «погані кадри» — не частіше за цей період
constexpr size_t kTestConsoleLineMax = 160;    // MEDIA_LINK_TEST: довжина рядка консолі
constexpr uint8_t kLogQueueLen = 16;            // рядки логу з-під м'ютекса друкуються вже поза ним
constexpr size_t kLogLineMax = 128;

static_assert(kMaxFrameBytes <= 255, "contract: frame <= 255 bytes");
static_assert(kMaxBodyBytes == 250, "body = frame - 5 service bytes");
static_assert(kCmdQueueLen >= 8, "queue must hold the initial value set (7 commands) plus one");
static_assert(kEventTextMax >= kTitleMax && kEventTextMax >= kArtistMax &&
                  kEventTextMax >= kAlbumMax && kEventTextMax >= kFolderMax,
              "event text buffer must hold every mirrored text field");
static_assert(kTaskCore == 0, "media_link runs on core 0 (core 1 is audio only)");
static_assert(kTaskPriority >= 1 && kTaskPriority <= 2, "media_link priority 1..2");
static_assert(kCmdFrameMax >= 24 && kCmdFrameMax <= kMaxFrameBytes, "command frame buffer");
static_assert(kRxBufferBytes >= 1024, "rx buffer must absorb a full state burst");

}  // namespace media_link_cfg

