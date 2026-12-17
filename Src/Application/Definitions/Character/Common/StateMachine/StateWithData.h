#pragma once

// 自分用のデータ構造体を持つStateの共通基底。TBaseはIPlayerState/IEnemyStateなど。
// データはSetData()で注入し、Stateはdata_を直接参照する。
template<class TBase, class TData>
class StateWithData : public TBase {
public:
	void SetData(const TData& data) { data_ = data; }
	const TData& GetData() const { return data_; }

protected:
	TData data_;
};
