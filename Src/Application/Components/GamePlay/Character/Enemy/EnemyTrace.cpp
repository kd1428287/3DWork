#include "EnemyTrace.h"
#include <cstdarg>
#include <cstdio>
#include <unordered_map>

namespace
{
	struct Entry { unsigned id = 0; unsigned frame = 0; };

	FILE* g_file = nullptr;
	std::unordered_map<const void*, Entry> g_entries;
	unsigned g_nextId = 0;

	Entry& EntryOf(const void* who)
	{
		auto it = g_entries.find(who);
		if (it == g_entries.end()) it = g_entries.emplace(who, Entry{ g_nextId++, 0 }).first;
		return it->second;
	}
}

namespace EnemyTrace
{
	void Enable(const char* path)
	{
		Disable();
		g_file = std::fopen(path, "w");
		g_entries.clear();
		g_nextId = 0;
	}

	void Disable()
	{
		if (g_file != nullptr) std::fclose(g_file);
		g_file = nullptr;
	}

	bool IsEnabled() { return g_file != nullptr; }

	void Tick(const void* who)
	{
		if (g_file == nullptr) return;
		++EntryOf(who).frame;
	}

	void Write(const void* who, const char* fmt, ...)
	{
		if (g_file == nullptr) return;
		const Entry& e = EntryOf(who);
		std::fprintf(g_file, "F=%u E=%u ", e.frame, e.id);

		va_list args;
		va_start(args, fmt);
		std::vfprintf(g_file, fmt, args);
		va_end(args);
		std::fputc('\n', g_file);
	}
}
