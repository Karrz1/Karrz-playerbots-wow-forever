// SPDX-License-Identifier: GPL-2.0-or-later
// The process-wide bot-to-bot hand-over arms (RemoteInventoryRules.h TransferArms). Armed on the world thread by the panel's
// INV_ACT give (Session/AddonRemote.cpp), read by BotAI on the bot workers.

#include "RemoteInventoryRules.h"

#include <mutex>

namespace Playerbot::V2::RemoteInventory {

namespace {
std::mutex g_mtx;
TransferArms g_arms;
}

void ArmTransfer(std::uint64_t giver, std::uint64_t taker, std::uint32_t now_ms)
{
    std::lock_guard lk(g_mtx);
    g_arms.Arm(giver, taker, now_ms);
}

bool TransferExpected(std::uint64_t self, std::uint64_t partner, std::uint32_t now_ms)
{
    std::lock_guard lk(g_mtx);
    return g_arms.Expects(self, partner, now_ms);
}

void DisarmTransfer(std::uint64_t bot)
{
    std::lock_guard lk(g_mtx);
    g_arms.Disarm(bot);
}

} // namespace Playerbot::V2::RemoteInventory
