
#pragma once
#include <cstdint>
#include "Application/Components/GamePlay/Character/Judge/ActionContract.h"

// チケット1枚分の状態。実行部品が自分の行動の結果を持つ。
struct ActionTicketSlot
{
	uint32_t id = 0;
	ActionResult result = ActionResult::Interrupted;

	void Begin(uint32_t newId) { id = newId; result = ActionResult::Running; }
	bool IsRunning() const { return id != 0 && result == ActionResult::Running; }
	void Finish(ActionResult r) { if (IsRunning()) result = r; }
};


