#include "stdafx.h"
#include "StreamerAudio.h"

#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_stdinc.h>

namespace StreamerAudio
{
	constexpr u32 MaxRulesSize = 1024 * 1024;

	static xr_string_view Trim(xr_string_view Text)
	{
		const auto First = Text.find_first_not_of(" \t\r");
		if (First == Text.npos)
		{
			return {};
		}
		return Text.substr(First, Text.find_last_not_of(" \t\r") - First + 1);
	}

	static bool ValidIdentifier(xr_string_view Value)
	{
		return !Value.empty() && Value.size() <= 63 &&
			Value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == Value.npos;
	}

	static bool ValidUtf8(xr_string_view Text)
	{
		const char* Cursor = Text.data();
		size_t Left = Text.size();
		while (Left)
		{
			const auto Symbol = SDL_StepUTF8(&Cursor, &Left);
			if (Symbol == 0 || Symbol == SDL_INVALID_UNICODE_CODEPOINT)
			{
				return false;
			}
		}
		return true;
	}

	static xr_string ToUtf8(const char* Name)
	{
		return ValidUtf8(Name) ? xr_string(Name) : Platform::ANSI_TO_UTF8(Name);
	}

	// The normal loose-file reader asserts on open or short read. Use the file chosen by
	// the VFS, including addon redirection, but tolerate a missing or unreadable pack.
	static bool ReadLooseRules(const CLocatorAPI::file& File, xr_string& Text)
	{
		const xr_string Path = ToUtf8(Platform::ValidPath(File.wrap ? File.wrap : File.name));
		SDL_IOStream* Input = SDL_IOFromFile(Path.c_str(), "rb");
		if (!Input)
		{
			return false;
		}
		xr_scope_exit Close([Input] { SDL_CloseIO(Input); });
		const auto Size = SDL_GetIOSize(Input);
		if (Size <= 0 || Size > MaxRulesSize)
		{
			return false;
		}
		Text.resize(static_cast<size_t>(Size));
		return SDL_ReadIO(Input, Text.data(), Text.size()) == Text.size();
	}

	static void NormalizePath(xr_string& Path, bool Directory)
	{
		std::replace(Path.begin(), Path.end(), '\\', '/');
		if (!Directory && Path.size() >= 4 && SDL_strcasecmp(Path.c_str() + Path.size() - 4, ".ogg") == 0)
		{
			Path.resize(Path.size() - 4);
		}
	}

	static bool ValidRelativePath(xr_string_view Path)
	{
		if (Path.find_first_of(":*?\"<>|") != Path.npos ||
			std::any_of(Path.begin(), Path.end(), [](unsigned char C) { return C < 32; }))
		{
			return false;
		}
		for (;;)
		{
			const auto End = Path.find('/');
			const auto Part = Path.substr(0, End);
			if (Part.empty() || Part == "." || Part == "..")
			{
				return false;
			}
			if (End == Path.npos)
			{
				return true;
			}
			Path.remove_prefix(End + 1);
		}
	}

	static bool FromAddonArchive(u32 ArchiveIndex)
	{
		if (ArchiveIndex >= FS.m_archives.size() || !FS.path_exist("$arch_dir_addons$"))
		{
			return false;
		}

		// FS_Path includes the trailing separator. A stock resources.db is not an addon.
		const char* Archive = FS.m_archives[ArchiveIndex].path.c_str();
		if (!Archive)
		{
			return false;
		}
		xr_string Root = ToUtf8(FS.get_path("$arch_dir_addons$")->m_Path);
		xr_string Path = ToUtf8(Archive);
		NormalizePath(Root, true);
		NormalizePath(Path, true);
		return !Root.empty() && SDL_strncasecmp(Path.c_str(), Root.c_str(), Root.size()) == 0;
	}
}

bool StreamerAudio::Rules::PathLess::operator()(const xr_string& Left, const xr_string& Right) const
{
	return SDL_strcasecmp(Left.c_str(), Right.c_str()) < 0;
}

bool StreamerAudio::Rules::Matches(const char* Name, bool Wrapped, u32 ArchiveIndex) const
{
	if (Id.empty())
	{
		return false;
	}

	xr_string Path = ToUtf8(Platform::ValidPath(Name));
	NormalizePath(Path, false);
	if (Files.contains(Path) || (AddonFiles.contains(Path) && (Wrapped || FromAddonArchive(ArchiveIndex))))
	{
		return true;
	}

	for (auto End = Path.rfind('/'); End != Path.npos; End = Path.rfind('/'))
	{
		Path.resize(End);
		if (Directories.contains(Path))
		{
			return true;
		}
	}
	return false;
}

void StreamerAudio::Rules::Load()
{
	// Publish only a complete set. An invalid or missing replacement also clears old matches.
	const u32 NextRevision = Revision + 1;
	*this = {};
	Revision = NextRevision;

	if (!FS.path_exist("$game_config$"))
	{
		return;
	}
	const auto* File = FS.exist("$game_config$", "streamer_audio.ltx");
	if (!File)
	{
		return;
	}

	xr_string Text;
	if (File->vfs == u32(-1))
	{
		if (!ReadLooseRules(*File, Text))
		{
#ifdef DEBUG
			Msg("! SOUND: streamer_audio.ltx is unreadable, empty or exceeds 1 MiB");
#endif
			return;
		}
	}
	else
	{
		if (!File->size_real || !File->size_compressed || File->size_real > MaxRulesSize || File->vfs >= FS.m_archives.size())
		{
#ifdef DEBUG
			Msg("! SOUND: invalid archive entry for streamer_audio.ltx (expected 1 byte to 1 MiB)");
#endif
			return;
		}
		auto Reader = FS.rg_open(File->name);
		if (!Reader || Reader->length() <= 0 || Reader->length() > MaxRulesSize)
		{
#ifdef DEBUG
			Msg("! SOUND: cannot read archived streamer_audio.ltx");
#endif
			return;
		}
		Text.assign(static_cast<const char*>(Reader->pointer()), static_cast<size_t>(Reader->length()));
	}

	Rules Candidate;
	if (!Candidate.Parse(Text))
	{
		return;
	}
	Candidate.Revision = NextRevision;
	*this = std::move(Candidate);
}

// CInifile asserts on malformed sections. A broken optional pack must leave audio usable.
bool StreamerAudio::Rules::Parse(xr_string_view Text)
{
#ifdef DEBUG
	u32 LineNumber = 0;
#	define STREAMER_RULE_ERROR(Reason) (Msg("! SOUND: streamer_audio.ltx rejected at line %u (%s)", LineNumber, Reason), false)
#else
#	define STREAMER_RULE_ERROR(Reason) false
#endif

	if (Text.starts_with("\xEF\xBB\xBF"))
	{
		Text.remove_prefix(3);
	}

	bool HasVersion = false;
	xr_hash_set<xr_string_view> Sections;
	xr_hash_set<xr_string_view> Keys;
	PathSet* Paths = nullptr;
	while (!Text.empty())
	{
#ifdef DEBUG
		++LineNumber;
#endif
		const auto End = Text.find('\n');
		auto Line = Text.substr(0, End);
		Text.remove_prefix(End == Text.npos ? Text.size() : End + 1);
		if (!ValidUtf8(Line))
		{
			return STREAMER_RULE_ERROR("invalid UTF-8 or embedded NUL");
		}
		Line = Trim(Line.substr(0, Line.find(';')));
		if (Line.empty())
		{
			continue;
		}
		if (Line.front() == '[')
		{
			if (!Sections.insert(Line).second)
			{
				return STREAMER_RULE_ERROR("duplicate section");
			}
			Keys.clear();
			if (Line == "[streamer]")
			{
				Paths = nullptr;
			}
			else if (Line == "[files]")
			{
				Paths = &Files;
			}
			else if (Line == "[directories]")
			{
				Paths = &Directories;
			}
			else if (Line == "[addon_files]")
			{
				Paths = &AddonFiles;
			}
			else
			{
				return STREAMER_RULE_ERROR("unknown section");
			}
			continue;
		}

		const auto Equals = Line.find('=');
		if (Sections.empty() || Equals == Line.npos)
		{
			return STREAMER_RULE_ERROR("expected a section and key = value");
		}
		const auto Key = Trim(Line.substr(0, Equals));
		const auto Value = Trim(Line.substr(Equals + 1));
		if (!ValidIdentifier(Key) || !Keys.insert(Key).second)
		{
			return STREAMER_RULE_ERROR("invalid or duplicate key");
		}
		if (!Paths)
		{
			if (Key == "version" && Value == "1")
			{
				HasVersion = true;
			}
			else if (Key == "id" && ValidIdentifier(Value) && Value != "none")
			{
				Id.assign(Value.data(), Value.size());
			}
			else
			{
				return STREAMER_RULE_ERROR("expected version = 1 and a valid id in [streamer]");
			}
			continue;
		}

		if (Value.empty() || Value.size() >= sizeof(string_path))
		{
			return STREAMER_RULE_ERROR("missing or oversized sound path");
		}
		xr_string Path(Value.data(), static_cast<u32>(Value.size()));
		NormalizePath(Path, Paths == &Directories);
		if (!ValidRelativePath(Path))
		{
			return STREAMER_RULE_ERROR("invalid relative sound path");
		}
		Paths->insert(std::move(Path));
	}

	if (!HasVersion || Id.empty())
	{
		return STREAMER_RULE_ERROR("missing [streamer] version or id");
	}
	if (Files.empty() && Directories.empty() && AddonFiles.empty())
	{
		return STREAMER_RULE_ERROR("no sound rules");
	}
#undef STREAMER_RULE_ERROR
	return true;
}
