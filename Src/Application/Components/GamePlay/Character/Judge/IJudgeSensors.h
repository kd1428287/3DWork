#pragma once
#include "ActionContract.h"

// 判断層が読んでよい情報。乱数もここを経由する(シード固定で再現できる)。
class IJudgeSensors
{
public:
	virtual ~IJudgeSensors() = default;

	virtual Math::Vector3 SelfPosition() const = 0;
	virtual bool TryGetTargetPosition(Math::Vector3& out) const = 0;

	// 入力ロックや攻撃許可など、その種別を今始めてよいか。
	virtual bool IsActionPermitted(ActionKind kind) const = 0;

	// ホストが保留中の反応要求。無ければnullptr。
	virtual const ReactionRequest* PendingReaction() const = 0;

	// 0以上1未満。
	virtual float Random01() const = 0;
};
