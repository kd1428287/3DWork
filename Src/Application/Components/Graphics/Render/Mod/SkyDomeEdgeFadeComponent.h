
#pragma once
#include "../../../Tags/IRenderStateModifier.h"

// ============================================================
// スカイドーム(半球)の下端(フチ)を、下るにつれて透明にするための
// 描画パラメータをKdStandardShaderへ渡す。
//
// bottomY/topYは「カメラから見た視線方向の仰角のsin値」(水平=0、真上=1、
// 真下=-1)。bottomY以下は完全に透明、topY以上は完全に不透明になるよう、
// PS側でアルファへ線形補間する(減衰計算はシェーダー側。このコンポーネントは
// パラメータを渡すだけ)。ForceMaxDepthの空は無限遠扱いのため、ドームの半径や
// カメラに追従する高さに左右されない仰角で指定する。
//
// このコンポーネントを持たないGameObjectは一切コストを払わない
// (Apply()自体が呼ばれない)。
//
// ※ このフェードはアルファブレンドが有効な状態(KdBlendState::Alpha)
//   でなければ画面に反映されない点に注意。ブレンドステートの
//   切り替えはこのコンポーネントの責務外。
// ============================================================
class SkyDomeEdgeFadeComponent : public ComponentBase, public IRenderStateModifier
{
public:
	explicit SkyDomeEdgeFadeComponent(GameObject* owner);

	// bottomY : この仰角sin以下で完全に透明(0=水平線)
	// topY    : この仰角sin以上で完全に不透明
	void SetFadeRange(float bottomY, float topY);

	void Apply(KdStandardShader& shader) const override;

private:
	float bottomY_ = 0.0f;
	float topY_ = 0.0f;
};
