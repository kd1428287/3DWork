
// PlayerJudge.cpp
#include "PlayerJudge.h"
#include "../../Player/PlayerInputComponent.h"

namespace
{
	enum class Pick { Evade, Charge, Fatality, Attack, Guard };

	struct Rule
	{
		PlayerInputCommand command;
		Pick pick;
	};

	// 同フレームに複数成立した場合の優先順。変更はここだけ。
	// 同じコマンドを複数行に書ける。上の行のRequestが拒否されれば次の行へ落ちる。
	constexpr Rule kPriority[] = {
		{ PlayerInputCommand::Evade,  Pick::Evade },
		{ PlayerInputCommand::Charge, Pick::Charge },
		{ PlayerInputCommand::Attack, Pick::Fatality },	// 致命できなければ通常攻撃へ
		{ PlayerInputCommand::Attack, Pick::Attack },
		{ PlayerInputCommand::Guard,  Pick::Guard },
	};

	ActionTicket Issue(IActionHost& host, Pick pick, const Math::Vector3& direction)
	{
		switch (pick) {
		case Pick::Evade:    return host.Request(EvadeRequest{ direction });
		case Pick::Charge:   return host.Request(AttackRequest{ std::string(), AttackVariant::Charge });
		case Pick::Fatality: return host.Request(FatalityRequest{});
		case Pick::Attack:   return host.Request(AttackRequest{});
		case Pick::Guard:    return host.Request(GuardRequest{});
		}
		return ActionTicket();
	}
}

void PlayerJudge::Tick(IActionHost& host, const IJudgeSensors& /*sensors*/, float /*deltaTime*/)
{
	if (input_ == nullptr) return;
	InputBuffer<PlayerInputCommand>& buffer = input_->GetBuffer();

	// 成功した時だけバッファを消費する。
	for (const Rule& rule : kPriority) {
		Math::Vector3 direction = Math::Vector3::Zero;
		if (!buffer.Peek(rule.command, &direction)) continue;
		if (!Issue(host, rule.pick, direction).IsValid()) continue;

		buffer.Consume(rule.command);
		return;
	}

	// ガード解放。状態と解放可否の判定はホスト側。
	if (!input_->GetIntent().guardHeld) {
		host.Release(ActionKind::Guard);
	}
}
