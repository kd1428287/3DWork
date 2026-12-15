#pragma once

struct EnvironmentData;

namespace EnvironmentApplier
{
	// ライト・フォグ・ポストプロセスを、データの全項目で上書きする
	void Apply(const EnvironmentData& env);
}
