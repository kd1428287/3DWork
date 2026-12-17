// EnemyReactionQueue.h
#pragma once
#include <string>
#include "Application/Components/GamePlay/Character/Judge/ActionTicketSlot.h"

// 割り込み演出の保留と優先度の解決(ホスト側)。再生はEnemyReactionStateが行う。
class EnemyReactionQueue
{
public:
	// 保留へ登録する。保留中でそちらの優先度が高ければ上書きしない。
	void Push(const std::string& key, ReactionPriority priority)
	{
		const int value = static_cast<int>(priority);
		if (!hasPending_ || value < pending_.priority) {
			pending_ = { key, value };
			hasPending_ = true;
		}
	}
	void Clear() { hasPending_ = false; }
	const ReactionRequest* Pending() const { return hasPending_ ? &pending_ : nullptr; }

	// playingKeyの再生中に、別の反応へ差し替わっているか。
	bool IsSupersededFor(const std::string& playingKey) const { return hasPending_ && pending_.key != playingKey; }
	// keyの反応が完了した。保留が同じkeyなら消す。
	void Consume(const std::string& key) { if (hasPending_ && pending_.key == key) hasPending_ = false; }

private:
	ReactionRequest pending_;
	bool hasPending_ = false;
};
