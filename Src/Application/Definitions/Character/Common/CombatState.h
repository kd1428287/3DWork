#pragma once

// 敵味方共通の戦闘状態。外部からの問い合わせ(GetCombatState)に使う。
// Reaction / Broken / Fatalized は敵側で使う。
enum class CombatState
{
	None = 0,
	AttackCharge,
	AttackWindup,
	AttackActive,
	AttackRecovery,
	Evade,
	EvadeRecovery,
	Guard,
	StaggerSmall,
	StaggerLarge,
	Dead,
	Fatality,
	Reaction,
	Broken,
	Fatalized,
};
