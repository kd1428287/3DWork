#pragma once
#include <memory>
#include <string>
#include <vector>
#include "HitResolution.h"

class EventBus;

// 演出を出すきっかけ。JSON上は名前(Hit/Block/Parry)で書く
enum class FeedbackTrigger { Hit, Block, Parry, Count };

inline constexpr const char* kFeedbackTriggerNames[] = { "Hit", "Block", "Parry" };
static_assert(sizeof(kFeedbackTriggerNames) / sizeof(kFeedbackTriggerNames[0]) == static_cast<size_t>(FeedbackTrigger::Count));

inline bool TryParseFeedbackTrigger(const std::string& name, FeedbackTrigger& out)
{
	for (size_t i = 0; i < static_cast<size_t>(FeedbackTrigger::Count); ++i) {
		if (name == kFeedbackTriggerNames[i]) { out = static_cast<FeedbackTrigger>(i); return true; }
	}
	return false;
}

// 再生時の入力。被弾の事実と、演出の発行先
struct FeedbackContext
{
	const HitResolved& hit;
	EventBus& sceneBus;		// エフェクト
	EventBus& contextBus;	// カメラシェイク/ヒットストップ
};

// 同じ種類の演出が重なった時の扱い
enum class FeedbackPolicy
{
	Layer,		// 重ねる(全て再生する)
	Replace,	// 後勝ち(同じ種類は最後の1つだけ再生する)
};

// 演出アクション1件。生成後は読み取り専用で、複数の持ち主から共有してよい
class IFeedbackAction
{
public:
	virtual ~IFeedbackAction() = default;

	virtual void Play(const FeedbackContext& ctx) const = 0;
	virtual FeedbackPolicy Policy() const = 0;
	virtual int Order() const = 0;	// 実行順(小さいほど先)。同じ種類は同じ値
};

using FeedbackActionPtr = std::shared_ptr<const IFeedbackAction>;
