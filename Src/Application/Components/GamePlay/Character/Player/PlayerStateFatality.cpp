#include "PlayerStateFatality.h"
#include "PlayerFatalityComponent.h"
#include "PlayerStateContext.h"

void StateFatality::Update(PlayerStateContext* ctx, float /*deltaTime*/)
{
	// 演出が終わった(または中断された)らNoneへ戻る
	if (fatality_ == nullptr || !fatality_->IsRunning()) {
		ctx->requester->ChangeStateToNone();
	}
}

void StateFatality::Exit(PlayerStateContext* /*ctx*/)
{
	// 割り込みで抜ける場合に備えて演出を止める(完了済みなら何もしない)
	if (fatality_ != nullptr) fatality_->Abort();
}
