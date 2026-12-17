#pragma once
#include "Application/Definitions/Character/Common/StateMachine/StateMachine.h"
#include "Application/Definitions/Character/Common/StateMachine/StateWithData.h"
#include "Application/Components/GamePlay/Character/Common/CombatStateUtil.h"
#include "EnemyStateContext.h"

// 敵の行動ステート。IPlayerStateと対になる問い合わせを持つ。
class IEnemyState : public IState<EnemyStateContext>
{
public:
	virtual CombatState GetDetailedState() const { return CombatState::None; }
	virtual float GetElapsed() const { return 0.0f; }
	virtual int PhaseIndex() const { return 0; }

	// 判断層のCurrentPhase用。既定はCombatStateから導出し、敵の攻撃だけ上書きする。
	virtual ActionKind Kind() const { return ToActionKind(GetDetailedState()); }
};

template<class TData>
using EnemyDataState = StateWithData<IEnemyState, TData>;

// 行動していない状態。
class EnemyStateNone : public IEnemyState
{
};
