// IEnemyState.h
#pragma once
#include "Application/Definitions/Character/Common/StateMachine/StateMachine.h"
#include "Application/Components/GamePlay/Character/Judge/ActionContract.h"

class EnemyAIController;

// 敵の行動ステート。共通StateMachine基盤(IState)に、判断層のCurrentPhase用の問い合わせを足したもの。
class IEnemyState : public IState<EnemyAIController>
{
public:
	virtual ActionKind Kind() const { return ActionKind::None; }
	virtual int PhaseIndex() const { return 0; }
	virtual float Elapsed() const { return 0.0f; }
};

// 行動していない状態。
class EnemyStateNone : public IEnemyState
{
};
