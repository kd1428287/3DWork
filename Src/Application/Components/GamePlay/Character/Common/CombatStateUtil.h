#pragma once
#include "Application/Definitions/Character/Common/CombatState.h"
#include "Application/Components/GamePlay/Character/Judge/ActionContract.h"

// CombatState→ActionKind。判断層のCurrentPhase用で、変換はここ1箇所に統一する。
inline ActionKind ToActionKind(CombatState state)
{
	switch (state) {
	case CombatState::None: return ActionKind::None;
	case CombatState::AttackWindup:
	case CombatState::AttackActive:
	case CombatState::AttackRecovery: return ActionKind::Attack;
	case CombatState::AttackCharge: return ActionKind::Charge;
	case CombatState::Evade:
	case CombatState::EvadeRecovery: return ActionKind::Evade;
	case CombatState::Guard: return ActionKind::Guard;
	case CombatState::StaggerSmall:
	case CombatState::StaggerLarge:
	case CombatState::Reaction: return ActionKind::Reaction;
	case CombatState::Fatality: return ActionKind::Fatality;
	default: return ActionKind::Other;
	}
}

// 崩れ/致命/死亡。判断層を止め、新しい要求も受け付けない状態。
inline bool IsDownState(CombatState state)
{
	return state == CombatState::Broken || state == CombatState::Fatalized || state == CombatState::Dead;
}
