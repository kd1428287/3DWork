#include "EnemyTrees.h"
#include "EnemyActions.h"
#include "EnemyRequestActions.h"
#include "Application/Definitions/Character/Common/BehaviorTree/BTComposite.h"
#include "Application/Definitions/Character/Common/BehaviorTree/BTCommittedSelector.h"
#include "Application/Definitions/Character/Common/BehaviorTree/BTBlackboardConditions.h"

namespace
{
	using Node = std::unique_ptr<IBTNode<EnemyJudge>>;
	using BoolCondition = BTCompareBoolCondition<EnemyJudge>;
	namespace Keys = EnemyBlackboardKeys;

	// 条件はBlackboardのキーだけで判定する(エディタのノードグラフでも表現できるように)。
	Node ReactionSeq()
	{
		auto seq = std::make_unique<BTSequence<EnemyJudge>>();
		seq->AddChild(std::make_unique<BoolCondition>(Keys::HasPendingReaction, true));
		seq->AddChild(std::make_unique<EnemyReactionRequestAction>());
		return seq;
	}

	// rangeKeyが真で、攻撃が許可されクールダウン中でなければ、chooserが選んだ技を要求する。
	Node AttackSeq(const char* rangeKey, EnemyAttackRequestAction::ChooseFn chooser)
	{
		auto seq = std::make_unique<BTSequence<EnemyJudge>>();
		seq->AddChild(std::make_unique<BoolCondition>(rangeKey, true));
		seq->AddChild(std::make_unique<BoolCondition>(Keys::IsAttackAllowed, true));
		seq->AddChild(std::make_unique<BoolCondition>(Keys::IsAttackOnCooldown, false));
		seq->AddChild(std::make_unique<EnemyAttackRequestAction>(std::move(chooser)));
		return seq;
	}

	Node ChaseSeq()
	{
		auto seq = std::make_unique<BTSequence<EnemyJudge>>();
		seq->AddChild(std::make_unique<BoolCondition>(Keys::HasTarget, true));
		seq->AddChild(std::make_unique<EnemyActionMaintainDistance>());
		return seq;
	}

	// 優先度順: 反応 > 攻撃 > 追跡 > 待機。攻撃を中断できるのは反応だけ。
	Node Root(Node attackGroup)
	{
		auto root = std::make_unique<BTSelector<EnemyJudge>>();
		root->AddChild(ReactionSeq());
		root->AddChild(std::move(attackGroup));
		root->AddChild(ChaseSeq());
		root->AddChild(std::make_unique<EnemyActionIdle>());
		return root;
	}
}

namespace EnemyTrees
{
	// 間合い詰め(近接プール外)と通常攻撃。開始したら終了まで他の行動に遮られない。
	Node BuildWarrock()
	{
		auto attackGroup = std::make_unique<BTCommittedSelector<EnemyJudge>>();
		attackGroup->AddChild(AttackSeq(Keys::IsTargetInGapCloserRange,
			[](EnemyJudge* j) { return j->ChooseGapCloserAttack(); }));
		attackGroup->AddChild(AttackSeq(Keys::IsTargetInAttackRange,
			[](EnemyJudge* j) { return j->ChooseAttack(); }));
		return Root(std::move(attackGroup));
	}

	// 攻撃テーブルがSwipeのみ。近づいて振るだけ。
	Node BuildMutant()
	{
		auto attackGroup = std::make_unique<BTCommittedSelector<EnemyJudge>>();
		attackGroup->AddChild(AttackSeq(Keys::IsTargetInAttackRange,
			[](EnemyJudge* j) { return j->ChooseAttack(); }));
		return Root(std::move(attackGroup));
	}
}
