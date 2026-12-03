// 戦闘演出(Feedback)コンポーネントの登録。

#include "Application/Factories/ComponentRegistry.h"
#include "Application/Factories/Registrations/RegisterFunctions.h"
#include "Application/Factories/Registrations/RegistrationHelpers.h"
#include "Application/Definitions/Json/KdJson.h"
#include "Application/main.h"

// パスは配置に合わせて調整する
#include "Application/Components/GamePlay/Character/Common/CombatFeedbackComponent.h"

using namespace Registration;

namespace
{
	// 被弾側の演出。actionsの各要素は { trigger, type, 種類ごとの項目 }。同じtrigger内は並び順が登録順
	struct FeedbackParams
	{
		std::vector<nlohmann::json> actions;
	};
	COMPONENT_PARAMS_DEFINE_TYPE(FeedbackParams, actions)

	void BuildFeedback(BuildContext& ctx, const FeedbackParams& p)
	{
		ctx.Add<CombatFeedbackComponent>()->SetActions(p.actions);
	}
}

void RegisterFeedbackComponents(ComponentRegistry& registry)
{
	registry.AddWithParams<FeedbackParams>("Feedback", BuildFeedback);
}
