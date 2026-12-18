// 見た目(モデル・アニメーション・描画Mod)とカメラまわりのコンポーネント登録。エフェクト系はRegisterEffect.cpp。

#include "Application/Factories/ComponentRegistry.h"
#include "Application/Factories/Registrations/RegisterFunctions.h"
#include "Application/Factories/Registrations/RegistrationHelpers.h"
#include "Application/Definitions/Json/KdJson.h"
#include "Application/Definitions/Loaders/DefinitionJson.h"
#include "Application/Factories/Json/GraphicsConfigJson.h"
#include "Application/Definitions/Prefab/BitFlags.h"

#include "Application/Components/Graphics/Render/ModelRenderComponent.h"
#include "Application/Components/Graphics/Render/OutlineRenderComponent.h"
#include "Application/Components/Graphics/Render/AuraRenderComponent.h"
#include "Application/Components/Graphics/Render/GroundRenderComponent.h"
#include "Application/Components/Graphics/Render/Mod/RasterizerStateComponent.h"
#include "Application/Components/Graphics/Render/Mod/InkStyleComponent.h"
#include "Application/Components/Graphics/Render/Mod/DissolveComponent.h"
#include "Application/Components/Graphics/Animation/SkeletonComponent.h"
#include "Application/Components/Graphics/Animation/ModelAnimatorComponent.h"
#include "Application/Components/Graphics/Animation/RootMotionApplierComponent.h"
#include "Application/Components/Graphics/Animation/FacingDirectionComponent.h"

#include "Application/Components/Physics/Movement/FollowCameraComponent.h"
#include "Application/Components/GamePlay/Camera/CameraTargetComponent.h"

using namespace Registration;

// 接続を伴う型のparams。ODR違反を避けるため、マクロも含めて無名名前空間に入れる。
namespace
{
	// 描画中だけラスタライザステートを切り替えるMod。
	struct RasterizerStateParams
	{
		KdRasterizerState state = KdRasterizerState::CullNone;
	};
	COMPONENT_PARAMS_DEFINE_TYPE(RasterizerStateParams, state)

		// 墨の濃淡変換のMod。JSONではプリセット名("Bright"/"Dark")を指定する。
		struct InkStyleParams
	{
		KdInkPreset preset = KdInkPreset::None;
	};
	COMPONENT_PARAMS_DEFINE_TYPE(InkStyleParams, preset)

		struct ModelRenderConfig
	{
		SkeletonConfig skeleton;
		BitFlags<RenderLayer> layer = []() {
			BitFlags<RenderLayer> f;
			f.add(RenderLayer::DrawLit);
			f.add(RenderLayer::GenerateDepthMapFromLight);
			//f.add(RenderLayer::DrawCharaShadow);
			return f;
			}();
	};
	COMPONENT_PARAMS_DEFINE_TYPE(ModelRenderConfig, skeleton, layer)

}  // namespace

void RegisterGraphicsComponents(ComponentRegistry& registry)
{
	registry.AddWithParams<ModelRenderConfig>("ModelRender", [](BuildContext& ctx, const ModelRenderConfig& config) {
		auto* skeleton = ctx.Add<SkeletonComponent>();
		skeleton->SetConfig(config.skeleton);
		ctx.Add<ModelRenderComponent>()->SetLayer(static_cast<RenderLayer>(config.layer.raw()));
		});
	registry.AddWithParams<ModelAnimatorConfig>("ModelAnimator", [](BuildContext& ctx, const ModelAnimatorConfig& config) {
		// ルートモーションの移動量をモデルの拡大率(水平)に合わせる。
		ModelAnimatorConfig scaled = config;
		scaled.rootMotion.unitScale *= HorizontalScale(ctx);
		ctx.Add<ModelAnimatorComponent>()->SetConfig(scaled);
		});
	registry.Add<RootMotionApplierComponent>("RootMotionApplier");
	registry.Add<FacingDirectionComponent>("FacingDirection");
	registry.Add<FollowCameraComponent>("FollowCamera");
	registry.AddWithParams<CameraTargetConfig>("CameraTarget", [](BuildContext& ctx, const CameraTargetConfig& config) {
		// 注視点のオフセットはscale=1基準。モデルの拡大率に合わせる。
		CameraTargetConfig scaled = config;
		scaled.offset *= ctx.OwnerScale();
		ctx.Add<CameraTargetComponent>()->SetConfig(scaled);
		});
	registry.Add<OutlineRenderComponent>("Outline");
	registry.Add<AuraRenderComponent>("Aura");
	registry.AddWithParams<RasterizerStateParams>("RasterizerState", [](BuildContext& ctx, const RasterizerStateParams& p) {
		ctx.Add<RasterizerStateComponent>(p.state);
		});
	registry.AddWithParams<InkStyleParams>("InkStyle", [](BuildContext& ctx, const InkStyleParams& p) {
		ctx.Add<InkStyleComponent>(KdInkStyle::FromPreset(p.preset));
		});
	// ディゾルブ(消滅/出現)。ModelRender/Outline/Auraより前に並べること(Awakeで収集・参照されるため)
	registry.AddWithParams<DissolveConfig>("Dissolve", [](BuildContext& ctx, const DissolveConfig& config) {
		ctx.Add<DissolveComponent>()->SetConfig(config);
		});
	registry.AddRaw("WireFrame", [](BuildContext& ctx, const nlohmann::json&) { AddWireFrameOnce(ctx.self); });
	registry.Add<GroundRenderComponent>("GroundRender");
	registry.AddWithParams<FluidFloorConfig>("FluidFloor", [](BuildContext& ctx, const FluidFloorConfig& config) {
		ctx.Add<FluidFloorComponent>(config);
		});
}
