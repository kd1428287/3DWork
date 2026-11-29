#pragma once
#include <string>

namespace Events
{
	// UI画面の表示・非表示の要求(シーンのlocalBus_)。effectが空ならフェード
	struct UIScreenRequest : public Event
	{
		std::string	screen;
		bool		visible = true;
		float		duration = 0.25f;	// 秒。0以下なら即時
		std::string	effect;
	};

	// 表示・非表示の完了通知。すでに要求どおりの状態でも発行される
	struct UIScreenChanged : public Event
	{
		std::string	screen;
		bool		visible = true;
	};
}