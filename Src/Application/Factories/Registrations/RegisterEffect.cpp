// エフェクト系(ShapeEffect・SlashTrail・WindShell・FootDust)のコンポーネント登録。

#include "Application/Factories/ComponentRegistry.h"
#include "Application/Factories/Registrations/RegisterFunctions.h"
#include "Application/Factories/Registrations/RegistrationHelpers.h"
#include "Application/Definitions/Json/KdJson.h"
#include "Application/Definitions/Loaders/DefinitionJson.h"
#include "Application/Factories/Json/GraphicsConfigJson.h"

#include "Application/Components/Core/BoneSocketComponent.h"
#include "Application/Components/Graphics/Animation/SkeletonComponent.h"
#include "Application/Components/Graphics/Effect/ShapeEffectComponent.h"
#include "Application/Components/Graphics/Effect/SlashTrailComponent.h"
#include "Application/Components/Graphics/Effect/FootDustComponent.h"
#include "Application/Components/Graphics/Effect/WindShellComponent.h"
#include "Application/Components/GamePlay/Character/Common/FootstepEventComponent.h"

using namespace Registration;

// 接続を伴う型のparams。ODR違反を避けるため、マクロも含めて無名名前空間に入れる。
namespace
{
	// Prefabに直接書くShapeEffect(再生中の追従先はイベント経由でのみ指定できるので、followは含めない)
	struct ShapeEffectBuildParams : ShapeEffectComponent::Config {};
	COMPONENT_PARAMS_DEFINE_TYPE(ShapeEffectBuildParams, name, autoPlay, loop, destroyOnFinish, maxDuration, scale)

	// 1クリップ分の接地phase定義。clipはアニメーションクリップ名
	// (ModelAnimatorComponentが再生する名前と一致させる)。
	struct FootstepClipParams
	{
		std::string clip;
		std::vector<FootstepTrigger> triggers;
	};
	COMPONENT_PARAMS_DEFINE_TYPE(FootstepClipParams, clip, triggers)

	// 足音ダスト用のパラメータ。左右の足ボーンにBoneSocketComponentを生成し、
	// FootstepEventComponent(接地検知)とFootDustComponent(エフェクト発行)を組み立てる。
	struct FootDustParams
	{
		std::string leftFootBone = "mixamorig:LeftFoot";
		std::string rightFootBone = "mixamorig:RightFoot";
		std::string effectId = "FootDust";
		std::vector<FootstepClipParams> clips;
	};
	COMPONENT_PARAMS_DEFINE_TYPE(FootDustParams, leftFootBone, rightFootBone, effectId, clips)

	// 左右の足ボーンにBoneSocketComponentを生成し、FootstepEventComponent(クリップごとの
	// 接地phase監視)とFootDustComponent(エフェクト発行)を組み立てる。
	void BuildFootDust(BuildContext& ctx, const FootDustParams& p)
	{
		SkeletonComponent* skeleton = RequireSkeleton(&ctx.self, "FootDust");

		GameObject* leftSocketObj = CreateBoneSocket(ctx.objectManager, skeleton, p.leftFootBone);
		GameObject* rightSocketObj = CreateBoneSocket(ctx.objectManager, skeleton, p.rightFootBone);

		auto* footstepEvents = ctx.Add<FootstepEventComponent>();
		for (const FootstepClipParams& clip : p.clips) {
			footstepEvents->RegisterClip(clip.clip, clip.triggers);
		}

		auto* footDust = ctx.Add<FootDustComponent>();
		auto left = Handle<BoneSocketComponent>(leftSocketObj->GetComponent<BoneSocketComponent>());
		auto right = Handle<BoneSocketComponent>(rightSocketObj->GetComponent<BoneSocketComponent>());
		footDust->SetFootSockets(left, right);
		footDust->SetEffectId(p.effectId);
	}
}  // namespace

void RegisterEffectComponents(ComponentRegistry& registry)
{
	registry.AddWithParams<ShapeEffectBuildParams>("ShapeEffect", [](BuildContext& ctx, const ShapeEffectBuildParams& p) {
		ctx.Add<ShapeEffectComponent>()->SetConfig(p);
		});

	registry.AddWithParams<SlashTrailConfig>("SlashTrail", [](BuildContext& ctx, const SlashTrailConfig& p) {
		SlashTrailConfig params = p;
		SlashTrailShape shape;
		shape.base = { 0,0,0 };
		shape.tip = { 1,1,1 };
		params.shapes.insert({ "default", shape });
		ctx.Add<SlashTrailComponent>()->SetConfig(params);
		});

	registry.AddWithParams<WindShellConfig>("WindShell", [](BuildContext& ctx, const WindShellConfig& config) {
		ctx.Add<WindShellComponent>()->SetConfig(config);
		});

	registry.AddWithParams<FootDustParams>("FootDust", BuildFootDust);
}
