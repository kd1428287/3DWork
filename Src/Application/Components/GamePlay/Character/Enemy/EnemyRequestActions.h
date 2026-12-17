
#pragma once
#include <functional>
#include "EnemyJudge.h"

// 攻撃要求のリーフ。技を選んでidで要求し、チケットが終わるまでRunningを返す。
class EnemyAttackRequestAction : public IBTNode<EnemyJudge>
{
public:
	using ChooseFn = std::function<const EnemyAttackSelection*(EnemyJudge*)>;

	explicit EnemyAttackRequestAction(ChooseFn choose) : choose_(std::move(choose)) {}

	BTNodeStatus Tick(EnemyJudge* judge, float deltaTime) override;
	// 親に打ち切られたら実行中の攻撃をキャンセルする。
	void Reset() override;

private:
	ChooseFn choose_;
	ActionTicket ticket_;
	EnemyJudge* lastJudge_ = nullptr;
};

// 保留中の反応要求を再生させるリーフ。保留がより優先度の高いものに替わったら要求し直す。
class EnemyReactionRequestAction : public IBTNode<EnemyJudge>
{
public:
	BTNodeStatus Tick(EnemyJudge* judge, float deltaTime) override;
	void Reset() override;

private:
	ActionTicket ticket_;
	std::string requestedKey_;
	EnemyJudge* lastJudge_ = nullptr;
};


