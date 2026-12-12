#pragma once

// [P8a] Константи клієнта списку файлів media-модуля (UART-контракт v6: LIST / FLIST / LISTID / PLAYFILE) і веб-API
// списку (GET /api/player/list, /api/player/folders, POST /api/player/playfile).
// Джерело значень — docs/UART_CONTRACT.md репозиторію media_esp32 (proto_ver = 6), розд. 4–6; «розд. N» = розділ контракту.
// Файл без залежностей від Arduino (його включає й чистий код для тестів на ПК).

#include <stddef.h>
#include <stdint.h>

namespace media_list_cfg {

// --- Кеш списку в PSRAM (один блок; виділяє core/media_link.cpp через ps_malloc) ---
// Розкладка блока (core/media_list.cpp): [uint16 зсув імені] x kMaxTracks | [FolderRec 6 Б] x kMaxFolders |
// [uint8 глибина] x kMaxFolders (P8f-b) | пул імен.
// Контракт (розд. 6): арена списку модуля 16 КБ вміщає ≈ 380 треків при іменах по 40 Б (≈ 710 при 20 Б); далі модуль
// відсікає список (LISTID.обрізано = 1).
// [P8a2] Виміряно на USB власника: LISTID,2,1235,9,1 (модуль сам віддав 1235 і позначив обрізання). З kMaxTracks = 1024
// S3 відсікала ще ≈ 211 треків (localOverflow). Тепер 2048 треків і 256 папок; пул імен = 65535 Б (межа uint16-зсувів):
// 2 * 2048 + 6 * 256 + 65535 = 71167 Б ≈ 69,5 КБ у PSRAM (було 40 КБ). Внутрішня RAM не змінюється.
// [P8f-b] Proto 6: запис папки має глибину (1 байт на папку, окремий масив — без вирівнювання FolderRec до 8 Б): +256 Б,
// 2 * 2048 + 7 * 256 + 65535 = 71423 Б (було 71167). Внутрішня RAM не змінюється. Корінь і проміжні папки (count = 0) теж
// займають слоти таблиці папок, тож kMaxFolders = 256 тепер лімітує ЗАПИСИ дерева, а не лише папки з файлами.
// Пул лімітує і за довжиною імен: 65535 Б / 2048 = ≈ 32 Б на трек (імʼя + NUL); для 1235 треків — до ≈ 53 Б.
constexpr uint16_t kMaxTracks = 2048;
constexpr uint16_t kMaxFolders = 256;
// [P8f-b] Глибина в кадрі FLIST (розд. 4): 0 = корінь «/», 1..15; поточний скан модуля дає ≤ 5, глибші затиснуті модулем.
constexpr uint8_t kMaxFolderDepth = 15;
constexpr size_t kNamePoolBytes = 65535;
constexpr size_t kMaxCacheBytes =
    static_cast<size_t>(kMaxTracks) * 2 + static_cast<size_t>(kMaxFolders) * (6 + 1) + kNamePoolBytes;

// --- Тексти (розд. 2): ім'я треку ≤ 96 Б (межа UTF-8-символу, до екранування), ім'я папки ≤ 48 Б ---
constexpr size_t kTrackNameMax = 96;
constexpr size_t kFolderNameMax = 48;
// Буфер декодування одного поля (%XX -> байт) у завантажувачі. Поле довше за це обрізається ДО перевірки
// UTF-8 (контракт не дозволяє більше kTrackNameMax, тож запас лише на «чужі» кадри).
constexpr size_t kRawNameBytes = 128;

// --- Запити (розд. 4, 6 «Потік списку») ---
constexpr uint16_t kMaxCount = 32;           // LIST / FLIST: кількість у запиті 1..32
constexpr uint32_t kStartDelayMs = 300;      // пауза між LISTID (новий id) і першим запитом: не заважати старту треку
constexpr uint32_t kReqTimeoutMs = 500;      // розд. 6: таймаут відповіді
constexpr uint8_t kMaxRetries = 2;           // розд. 6: до 2 повторів (разом 3 відправки одного запиту)
constexpr uint32_t kPageGapMs = 2;           // мінімальна пауза між відповіддю й наступним запитом
constexpr uint32_t kFailRestartMs = 3000;    // після вичерпання повторів: пауза до повного перезапуску збору
constexpr uint8_t kMaxRestarts = 3;          // скільки разів перезапускати збір для одного id, далі — тиша до нового LISTID
constexpr uint32_t kResyncMinGapMs = 1000;   // GET (повний стан) для пересинхронізації id — не частіше

// --- PLAYFILE ---
constexpr uint32_t kPlayFileMinGapMs = 300;  // розд. 6: «не частіше 1 PLAYFILE на 300 мс» (кожен старт пише резюме в NVS)

// --- Доступ ззовні ---
constexpr uint32_t kReadLockMs = 20;         // очікування м'ютекса лінка читачем списку (JSON збирається під ним)

// --- Веб-API (net/media_list_json, net/web_api_media_list) ---
constexpr uint32_t kWebMaxLimit = 50;
constexpr uint32_t kWebDefaultLimit = 50;
// Буфер JSON сторінки на стеку async_tcp (мінімум вільного 15524 Б до відкриття сторінок). 50 імен по ≤ 40 Б із службовими
// полями ≈ 3,3 КБ; імена по 96 Б (кирилиця 48 символів) вміщають ≈ 32 записи — сторінка тоді коротша за limit
// (клієнт має продовжувати з offset + items.length). Більше — не потрібно: це оцінка за розміром, не вимір.
constexpr size_t kWebJsonBufBytes = 4096;
// Розбір тіла POST /api/player/playfile: ключі «index» й «id», числа до 5 цифр.
constexpr size_t kWebKeyBytes = 16;
constexpr uint8_t kWebMaxNestDepth = 4;

static_assert(kMaxCount == 32, "contract: LIST/FLIST count 1..32");
static_assert(kMaxRetries == 2, "contract: up to 2 retries");
static_assert(kReqTimeoutMs == 500, "contract: request timeout 500 ms");
static_assert(kMaxCacheBytes <= 65535 + (size_t)kMaxTracks * 2 + (size_t)kMaxFolders * 7,
              "name pool offsets are uint16_t: the pool must stay <= 65535 bytes");
static_assert(kMaxCacheBytes > (size_t)kMaxTracks * 2 + (size_t)kMaxFolders * 7 + 4096, "cache block: pool too small");
static_assert(kMaxCacheBytes == 71423, "P8f-b: 2*2048 + 7*256 + 65535");
static_assert(kMaxFolderDepth == 15, "contract v6: depth 0..15");
static_assert(kNamePoolBytes <= 65535, "name pool offsets are uint16_t");
static_assert(kMaxTracks >= 1235, "P8a2: must hold the owner's USB catalog (1235 tracks)");
static_assert(kTrackNameMax == 96 && kFolderNameMax == 48, "contract: name limits");
static_assert(kRawNameBytes > kTrackNameMax, "raw buffer must hold the longest allowed name");
static_assert(kWebMaxLimit >= 1 && kWebDefaultLimit <= kWebMaxLimit, "web limits");

}  // namespace media_list_cfg

