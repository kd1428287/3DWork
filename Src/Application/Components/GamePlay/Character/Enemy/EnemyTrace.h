#pragma once

// 前後比較用のトレース出力。有効時のみ、1行1イベントで書き出す。
// 敵ごとの連番idとフレーム番号は呼び出し側のポインタから採番する。
namespace EnemyTrace
{
	void Enable(const char* path);
	void Disable();
	bool IsEnabled();

	// 敵ごとのフレーム番号を進める(Updateの先頭で呼ぶ)。
	void Tick(const void* who);
	void Write(const void* who, const char* fmt, ...);
}
