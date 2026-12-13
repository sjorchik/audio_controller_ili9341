#pragma once

// [P13a] ЧИСТА логіка сну / пробудження media-модуля (без Arduino / FreeRTOS) — тестується на ПК (test/module_sleep_test.cpp).
// Рішення «спати / будити / пауза / нічого» за знімком: лінк, активний вхід, standby, дзеркало модуля (джерело, стан).
// Виконує рішення core/module_sleep.* (відправка команд і NVS «останнього джерела»).
//
// Правила:
//  * Player активний і S3 не в standby  -> ніколи SRC,off. Якщо модуль у src=off і є запамʼятоване джерело — ОДИН SRC,<останнє> за візит.
//  * Інший вхід або standby, модуль має джерело -> через kSleepDelayMs (standby: kSleepOnStandbyMs) SRC,off.
//  * Автозапуск S3 вимкнено (явне false): після пробудження, щойно модуль у play, ОДИН PAUSE (у межах вікна).
//  * «Останнє джерело» запамʼятовується, коли дзеркало показує sd / usb / bt (off не перезаписує).

#include <stdint.h>

#include "core/media_protocol.h"

namespace module_sleep {

enum class Action : uint8_t { None, SrcOff, SrcWake, Pause };

// Код «останнього джерела» в NVS: 0 = немає, 1 = sd, 2 = usb, 3 = bt.
uint8_t codeFromSource(media_proto::Source s);
media_proto::Source sourceFromCode(uint8_t code);   // 0 / невідомий -> Off

struct Config {
    uint32_t sleepDelayMs;
    uint32_t sleepOnStandbyMs;
    uint32_t offRetryMs;
    uint32_t wakePauseWindowMs;
};

struct Inputs {
    uint32_t nowMs;
    bool online;                         // лінк модуля Online
    bool onPlayer;                       // активний вхід = Player І пристрій не в standby
    bool standby;                        // логічний standby
    media_proto::Source mirrorSrc;       // джерело за дзеркалом модуля
    media_proto::PlayState mirrorPlay;   // стан за дзеркалом модуля
    uint8_t lastSrc;                     // збережене «останнє джерело» (код)
};

struct State {
    bool armed;
    uint32_t armedAt;
    uint32_t armedDelayMs;
    bool offSent;
    uint32_t offSentAt;
    bool wakeSent;                       // за поточний візит на Player пробудження вже надіслано
    uint32_t wakeSentAt;
    bool wakePausePending;
};

struct Result {
    Action action;
    media_proto::Source src;             // для SrcWake / SrcOff
    bool saveLast;                       // треба зберегти newLast
    uint8_t newLast;
};

void init(State& s);
Result step(State& s, const Inputs& in, const Config& cfg);
// Викликати після спроби відправки команди; ok = команду поставлено в чергу лінка. autostartOn — для SrcWake.
void noteSent(State& s, Action a, bool ok, uint32_t nowMs, bool autostartOn);

}  // namespace module_sleep
