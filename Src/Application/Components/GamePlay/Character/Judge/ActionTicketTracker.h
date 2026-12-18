
#pragma once
#include <cstdint>
#include <optional>
#include "Application/Components/GamePlay/Character/Judge/ActionTicketSlot.h"

// 直近1枚のチケットを持ち、発行したStateを離れた時点で結果を確定する(敵味方共通)。
// 古いチケットのidはQueryでInterruptedを返す(結果は保持しない)。
template<class TState>
class ActionTicketTracker
{
public:
	// 確定したチケット。ログは呼び出し側が出す。
	struct Finished
	{
		uint32_t id;
		ActionResult result;
		const char* label;
	};

	// 次に発行されるid。Begin()前にトレースへ出す用。
	uint32_t NextId() const { return nextId_; }

	// 遷移の後に呼ぶ。stateを離れた時に結果が確定する。
	ActionTicket Begin(const TState* state, const char* label = "")
	{
		slot_.Begin(nextId_);
		state_ = state;
		label_ = label;
		return ActionTicket{ nextId_++ };
	}

	// 遷移の直後に呼ぶ。発行Stateを離れていたら確定して返す。
	std::optional<Finished> OnStateChanged(const TState* next)
	{
		if (!slot_.IsRunning() || next == state_) return std::nullopt;
		slot_.Finish(leaveResult_);
		return Finished{ slot_.id, slot_.result, label_ };
	}

	// 実行中で、かつ発行Stateにいる時だけ打ち切れる。
	bool CanCancel(ActionTicket ticket, const TState* current) const
	{
		return ticket.IsValid() && ticket.id == slot_.id && slot_.IsRunning() && current == state_;
	}

	ActionResult Query(ActionTicket ticket) const
	{
		if (!ticket.IsValid()) return ActionResult::Rejected;
		return ticket.id == slot_.id ? slot_.result : ActionResult::Interrupted;
	}

	// 次の遷移で確定させる結果(自然終了=Completed、それ以外=Interrupted)。
	void SetLeaveResult(ActionResult result) { leaveResult_ = result; }

private:
	ActionTicketSlot slot_;
	const TState* state_ = nullptr;
	const char* label_ = "";
	uint32_t nextId_ = 1;
	ActionResult leaveResult_ = ActionResult::Interrupted;
};
