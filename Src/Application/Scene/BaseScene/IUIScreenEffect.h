#pragma once
#include <vector>

// UI画面の表示・非表示の演出。画面の全要素へ、表示の度合いを反映する
class IUIScreenEffect
{
public:
	virtual ~IUIScreenEffect() = default;

	// visibilityは0(非表示)～1(表示)。毎フレーム、度合いが変わった時に呼ばれる
	virtual void Apply(const std::vector<Handle<GameObject>>& elements, float visibility) = 0;
};
