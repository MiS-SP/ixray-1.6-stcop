#pragma once

namespace StreamerAudio
{
	class Rules
	{
	public:
		void Load();
		const char* GetId() const { return Id.empty() ? "none" : Id.c_str(); }
		bool Matches(const char* Name, bool Wrapped, u32 ArchiveIndex) const;

		u32 Revision = 0;
		bool Empty() const { return Id.empty(); }

	private:
		struct PathLess
		{
			bool operator()(const xr_string& Left, const xr_string& Right) const;
		};

		using PathSet = xr_set<xr_string, PathLess>;
		PathSet Files;
		PathSet Directories;
		PathSet AddonFiles;
		xr_string Id;

		bool Parse(xr_string_view Text);
	};
}
