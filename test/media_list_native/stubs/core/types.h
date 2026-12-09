#pragma once
// Заглушка core/types.h репозиторію media_esp32 (лише enum-и, потрібні list_codec.h). Не частина прошивки S3.
#include <stdint.h>
enum class SrcId : uint8_t { Off = 0, BT, SD, USB };
enum class PlayState : uint8_t { Idle = 0, Scan, Play, Pause, Stop };
