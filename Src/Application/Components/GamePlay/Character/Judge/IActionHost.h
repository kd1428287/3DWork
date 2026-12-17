
#pragma once
#include "ActionContract.h"

// 判断層から見える実行側の窓口。未対応の要求は既定でRejected(無効チケット)を返す。
class IActionHost
{
public:
	virtual ~IActionHost() = default;

	virtual ActionTicket Request(const AttackRequest&) { return {}; }
	virtual ActionTicket Request(const EvadeRequest&) { return {}; }
	virtual ActionTicket Request(const GuardRequest&) { return {}; }
	virtual ActionTicket Request(const FatalityRequest&) { return {}; }
	virtual ActionTicket Request(const ReactionRequest&) { return {}; }

	// 先行入力などの事前判定用。副作用なし。
	virtual bool CanRequest(const AttackRequest&) const { return false; }

	// 判断層が行動を打ち切る時に呼ぶ。終了済みのチケットなら何もしない。
	virtual void Cancel(ActionTicket) = 0;

	// 保持型の行動(Guard/Charge)の解放。
	virtual void Release(ActionKind) {}

	virtual ActionResult Query(ActionTicket) const = 0;
	virtual ActionPhaseInfo CurrentPhase() const = 0;
	virtual void SetMoveIntent(const MoveIntent&) = 0;
};


