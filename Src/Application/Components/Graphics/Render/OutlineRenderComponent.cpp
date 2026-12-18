#include "OutlineRenderComponent.h"

OutlineRenderComponent::OutlineRenderComponent(GameObject* owner)
	: ComponentBase(owner)
{
	// 個体ごとに1〜255を割り当てる(隣接するキャラの輪郭が互いに消えないように)
	static UINT counter = 0;
	stencilRef_ = (counter++ % 255) + 1;
}

// 同一GameObjectのTransformとモデル供給者を収集する(ModelRenderComponentと同じ方式)
void OutlineRenderComponent::Awake()
{
	transform_ = GetOwner()->GetComponent<TransformComponent>();

	auto sources = GetOwner()->GetTagged<IModelRenderSource>();
	modelSource_ = sources.empty() ? nullptr : sources.front();
	dissolve_ = GetOwner()->GetComponent<DissolveComponent>();
}

// ①シルエットをステンシルに書く ②膨らませた裏面を、シルエット外だけに描く(輪郭は墨一色)
void OutlineRenderComponent::DrawLit()
{
	if (width_ <= 0.0f || !transform_ || !modelSource_) { return; }
	if (!modelSource_->IsModelDrawable()) { return; }

	KdModelWork* model = modelSource_->GetModel();
	if (!model) { return; }
	// 本体が完全に消えたら輪郭線も出さない
	if (dissolve_ && dissolve_->IsFullyDissolved()) { return; }

	KdShaderManager& manager = KdShaderManager::Instance();
	KdStandardShader& shader = manager.m_StandardShader;

	const Math::Matrix& world = transform_->GetWorldMatrix();

	// ①通常サイズで色なしの描画をし、シルエットにstencilRef_を書く
	manager.ChangeBlendState(KdBlendState::NoColorWrite);
	manager.ChangeDepthStencilState(KdDepthStencilState::StencilWrite, stencilRef_);
	// ディゾルブ中は本体と同じマスクで削る(シルエットも本体と一致させる)
	if (dissolve_) { dissolve_->ApplyMaskOnly(shader); }
	shader.DrawModel(*model, world);
	if (dissolve_) { dissolve_->Restore(shader); }
	manager.UndoDepthStencilState();
	manager.UndoBlendState();

	// ②シルエット外だけに、前面カリングの膨らませた描画をする(深度も書き、DoF等で背景扱いにならないようにする)
	manager.ChangeDepthStencilState(KdDepthStencilState::StencilOutlineZWrite, stencilRef_);
	manager.ChangeRasterizerState(KdRasterizerState::CullFront);

	// 線幅は描画後にDrawModel側で自動的に0へ戻る
	shader.SetOutlineWidth(width_);
	// 縁の発光なし(輪郭線が光らないように)でマスクだけ適用
	if (dissolve_) { dissolve_->ApplyMaskOnly(shader); }
	shader.DrawModel(*model, world);
	if (dissolve_) { dissolve_->Restore(shader); }

	manager.UndoRasterizerState();
	manager.UndoDepthStencilState();
}
