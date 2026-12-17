// PlayerActionTarget.h
#pragma once
#include "Application/Definitions/Character/Player/PlayerInputTypes.h"

// PlayerMovementDriverが戦闘状態を問い合わせ・中断するための口(PlayerStatusControllerが実装)。
class IPlayerActionTarget
{
public:
	virtual ~IPlayerActionTarget() = default;

	virtual CombatState GetCombatState() const = 0;
	virtual bool Allows(PlayerAction action) const = 0;
	// 移動入力などによる中断(自然終了のChangeStateToNoneとは区別する)。
	virtual void CancelToNone() = 0;
};
