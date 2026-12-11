#pragma once
#include "EnemyJudge.h"

// 移動系のBTリーフ(待機/巡回/追跡/間合い維持)。移動はMoveIntentで出し、アニメ選択はホストが行う。

// 現在地でidleDuration秒止まる。巡回地点が無ければ時間で終了せず待機し続ける。
class EnemyActionIdle : public IBTNode<EnemyJudge>
{
public:
	BTNodeStatus Tick(EnemyJudge* judge, float deltaTime) override;
	void Reset() override { elapsed_ = 0.0f; }

private:
	float elapsed_ = 0.0f;
};

// 巡回地点へ歩く。到達でSuccess、地点が無ければFailure。
class EnemyActionPatrol : public IBTNode<EnemyJudge>
{
public:
	BTNodeStatus Tick(EnemyJudge* judge, float deltaTime) override;

private:
	static constexpr float kArriveThreshold = 0.25f;	// 到達判定の許容誤差(m)
};

// ターゲットへ走り続ける。ターゲットを見失えばFailure。
class EnemyActionChase : public IBTNode<EnemyJudge>
{
public:
	BTNodeStatus Tick(EnemyJudge* judge, float deltaTime) override;
};

// maintainDistanceまで近づいたら止まる(後退はしない)。
class EnemyActionMaintainDistance : public IBTNode<EnemyJudge>
{
public:
	BTNodeStatus Tick(EnemyJudge* judge, float deltaTime) override;
};
