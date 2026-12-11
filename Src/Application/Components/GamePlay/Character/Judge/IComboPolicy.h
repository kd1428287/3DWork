#pragma once
#include <string>

// 実行側がコンボの繋ぎ先を判断層へ問い合わせる口。
class IComboPolicy
{
public:
	virtual ~IComboPolicy() = default;

	// 繋がる次の技のidを返す。繋がらなければ空。
	virtual std::string ResolveComboNext(const std::string& currentAttackId) = 0;
};
